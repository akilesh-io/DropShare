// libtus's own tests: no framework, no dependencies. Run by ctest, or directly.
#include <sys/file.h>
#include <sys/stat.h>
#include <fcntl.h>
#include <unistd.h>

#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

#include "detail/metadata.hpp"
#include "detail/store.hpp"
#include "detail/text.hpp"
#include "tus/tus.hpp"

namespace fs = std::filesystem;

namespace {

int failures = 0;
std::vector<std::pair<std::string, std::function<void()>>>& tests() {
  static std::vector<std::pair<std::string, std::function<void()>>> all;
  return all;
}

struct Register {
  Register(const char* name, std::function<void()> body) { tests().emplace_back(name, std::move(body)); }
};

#define TEST(name)                                     \
  void name();                                         \
  const Register register_##name(#name, name);         \
  void name()

#define CHECK(condition)                                                                       \
  do {                                                                                         \
    if (!(condition)) {                                                                        \
      std::cerr << "  " << __FILE__ << ":" << __LINE__ << ": CHECK(" #condition ") failed\n"; \
      failures++;                                                                              \
    }                                                                                          \
  } while (0)

#define CHECK_EQ(expected, actual)                                                                     \
  do {                                                                                                 \
    auto expected_ = (expected);                                                                       \
    auto actual_ = (actual);                                                                           \
    if (!(expected_ == actual_)) {                                                                     \
      std::cerr << "  " << __FILE__ << ":" << __LINE__ << ": expected " << expected_ << ", got " << actual_ << "\n"; \
      failures++;                                                                                      \
    }                                                                                                  \
  } while (0)

std::string hex(const std::string& bytes) {
  static const char digits[] = "0123456789abcdef";
  std::string out;
  for (unsigned char c : bytes) {
    out += digits[c >> 4];
    out += digits[c & 15];
  }
  return out;
}

std::string hex_digest(const std::string& algorithm, const std::string& data) {
  tus::Digest digest(algorithm);
  digest.update(data.data(), data.size());
  return hex(digest.digest());
}

std::string b64_digest(const std::string& algorithm, const std::string& data) {
  tus::Digest digest(algorithm);
  digest.update(data.data(), data.size());
  return tus::base64_encode(digest.digest());
}

std::string read_file(const std::string& path) {
  std::ifstream in(path, std::ios::binary);
  std::stringstream out;
  out << in.rdbuf();
  return out.str();
}

// A server over a fresh directory, and the requests a client would send it.
struct Fixture {
  std::string root;
  tus::Config config;

  Fixture() {
    char pattern[] = "/tmp/libtus-test-XXXXXX";
    root = mkdtemp(pattern);
    config.storage_path = root;
    config.base_path = "/files";
    config.max_size = 1000;
  }
  ~Fixture() { fs::remove_all(root); }

  tus::Server server() const { return tus::Server(config); }

  static tus::Request request(const std::string& method, const std::string& token = "") {
    tus::Request request(method, token);
    request.set_header("Tus-Resumable", "1.0.0");
    return request;
  }

  std::string create(int64_t length, const std::string& metadata = "") const {
    tus::Request post = request("POST");
    post.set_header("Upload-Length", std::to_string(length));
    if (!metadata.empty()) post.set_header("Upload-Metadata", metadata);
    tus::Response response = server().handle(post);
    CHECK_EQ(201, response.status());
    return response.header("Location").substr(std::string("/files/").size());
  }

  tus::Response patch(const std::string& id, int64_t offset, const std::string& body, const std::string& checksum = "",
                      std::string* completed_as = nullptr) const {
    tus::Request request = Fixture::request("PATCH", id);
    request.set_header("Upload-Offset", std::to_string(offset));
    request.set_header("Content-Type", "application/offset+octet-stream");
    if (!checksum.empty()) request.set_header("Upload-Checksum", checksum);

    tus::Server server = this->server();
    tus::Patch patch(server, request);
    if (patch.accepted()) patch.write(body.data(), body.size());
    tus::Response response = patch.finish();
    if (completed_as && response.needs_completion()) patch.complete(*completed_as);
    patch.close();
    return response;
  }

  tus::Response head(const std::string& id) const { return server().handle(request("HEAD", id)); }

  std::string data(const std::string& id) const { return read_file(tus::Store(root).data_path(id)); }
};

// --- digests ------------------------------------------------------------------------------

TEST(digests_match_the_published_test_vectors) {
  CHECK_EQ(std::string("d41d8cd98f00b204e9800998ecf8427e"), hex_digest("md5", ""));
  CHECK_EQ(std::string("900150983cd24fb0d6963f7d28e17f72"), hex_digest("md5", "abc"));
  CHECK_EQ(std::string("7707d6ae4e027c70eea2a935c2296f21"), hex_digest("md5", std::string(1000000, 'a')));

  CHECK_EQ(std::string("da39a3ee5e6b4b0d3255bfef95601890afd80709"), hex_digest("sha1", ""));
  CHECK_EQ(std::string("a9993e364706816aba3e25717850c26c9cd0d89d"), hex_digest("sha1", "abc"));
  CHECK_EQ(std::string("34aa973cd4c4daa4f61eeb2bdbad27316534016f"), hex_digest("sha1", std::string(1000000, 'a')));

  CHECK_EQ(std::string("e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855"), hex_digest("sha256", ""));
  CHECK_EQ(std::string("ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad"), hex_digest("sha256", "abc"));
  CHECK_EQ(std::string("cdc76e5c9914fb9281a1c7e284d73e67f1809a48a497200e046d39ccc7112cd0"),
           hex_digest("sha256", std::string(1000000, 'a')));
}

TEST(a_digest_saved_part_way_through_carries_on) {
  std::string data;
  for (int i = 0; i < 5000; i++) data += char(i * 7 + 3);

  for (const char* algorithm : {"md5", "sha1", "sha256"}) {
    tus::Digest digest(algorithm);
    std::size_t cuts[] = {0, 1, 63, 64, 65, 200, 1000, 4095, data.size()};
    for (std::size_t i = 0; i + 1 < sizeof cuts / sizeof *cuts; i++) {
      digest = tus::Digest::restore(digest.state());
      digest.update(data.data() + cuts[i], cuts[i + 1] - cuts[i]);
    }
    CHECK_EQ(hex_digest(algorithm, data), hex(digest.digest()));
    CHECK_EQ(std::string(algorithm), digest.algorithm());
    CHECK_EQ(uint64_t(data.size()), digest.byte_count());
  }
}

TEST(a_state_it_did_not_save_is_refused) {
  tus::Digest digest("sha256");
  digest.update("hello", 5);
  std::string state = digest.state();

  for (std::string bad : {std::string(""), std::string("nonsense"), state.substr(0, state.size() - 1), state + "x"}) {
    bool threw = false;
    try {
      tus::Digest::restore(bad);
    } catch (const std::invalid_argument&) {
      threw = true;
    }
    CHECK(threw);
  }

  bool threw = false;
  try {
    tus::Digest("crc32");
  } catch (const std::invalid_argument&) {
    threw = true;
  }
  CHECK(threw);
}

// --- text ---------------------------------------------------------------------------------

TEST(base64_round_trips_and_is_strict) {
  for (std::string text : {"", "f", "fo", "foo", "foob", "fooba", "foobar"}) {
    CHECK_EQ(text, *tus::base64_decode(tus::base64_encode(text)));
  }
  CHECK_EQ(std::string("Zm9vYmFy"), tus::base64_encode("foobar"));
  CHECK(!tus::base64_decode("Zm9v YmFy"));
  CHECK(!tus::base64_decode("Zm9"));
  CHECK(!tus::base64_decode("Zm9=Zm9v"));
  CHECK(!tus::base64_decode("Zh=="));  // non-zero leftover bits
}

TEST(http_dates_are_in_english_and_gmt) {
  CHECK_EQ(std::string("Thu, 01 Jan 1970 00:00:00 GMT"), tus::http_date(0));
  CHECK_EQ(std::string("Fri, 12 Dec 2025 00:00:00 GMT"), tus::http_date(1765497600));
}

TEST(ids_are_long_lowercase_and_alphanumeric) {
  std::string id = tus::random_id(32);
  CHECK_EQ(std::size_t(32), id.size());
  CHECK(tus::Store::valid_id(id));
  CHECK(id != tus::random_id(32));
  CHECK(!tus::Store::valid_id("../../etc/passwd"));
  CHECK(!tus::Store::valid_id(std::string(32, 'A')));
}

// --- metadata -----------------------------------------------------------------------------

TEST(metadata_is_decoded_and_encoded_back) {
  std::string error;
  auto metadata = tus::decode_metadata("filename aGVsbG8udHh0, filetype dGV4dC9wbGFpbg==,empty", error);
  CHECK(metadata.has_value());
  CHECK_EQ(std::size_t(3), metadata->size());
  CHECK_EQ(std::string("hello.txt"), (*metadata)[0].second);
  CHECK_EQ(std::string("text/plain"), (*metadata)[1].second);
  CHECK_EQ(std::string(""), (*metadata)[2].second);
  CHECK_EQ(std::string("filename aGVsbG8udHh0,filetype dGV4dC9wbGFpbg==,empty"), tus::encode_metadata(*metadata));
}

TEST(metadata_that_is_not_valid_is_refused) {
  std::string error;
  CHECK(!tus::decode_metadata("file/name aGVsbG8=", error));
  CHECK(!tus::decode_metadata("filename not-base64!", error));
  CHECK(!tus::decode_metadata("filename aGVsbG8=,", error));
  CHECK(tus::decode_metadata("", error).has_value());
}

TEST(metadata_values_cannot_smuggle_anything) {
  CHECK_EQ(std::string("evil.txtSet-Cookie: x"), tus::sanitize_metadata_value("  evil.txt\r\nSet-Cookie: x\x7f  "));
  CHECK_EQ(std::string("a\xef\xbf\xbd" "b"), tus::sanitize_metadata_value("a\xff" "b"));
  CHECK_EQ(std::string("caf\xc3\xa9"), tus::sanitize_metadata_value("caf\xc3\xa9"));

  std::string long_value(1023, 'a');
  long_value += "\xc3\xa9";  // a two-byte character straddling the limit
  CHECK_EQ(std::string(1023, 'a'), tus::sanitize_metadata_value(long_value));
}

// --- the protocol -------------------------------------------------------------------------

TEST(advertising_what_the_server_supports) {
  Fixture f;
  tus::Response response = f.server().handle(tus::Request("OPTIONS"));
  CHECK_EQ(204, response.status());
  CHECK_EQ(std::string("1.0.0"), response.header("Tus-Version"));
  CHECK_EQ(std::string("creation,expiration,checksum,termination"), response.header("Tus-Extension"));
  CHECK_EQ(std::string("1000"), response.header("Tus-Max-Size"));
}

TEST(refusing_a_version_it_does_not_speak) {
  Fixture f;
  tus::Request request("POST");
  request.set_header("Upload-Length", "5");
  tus::Response response = f.server().handle(request);
  CHECK_EQ(412, response.status());
  CHECK_EQ(std::string("1.0.0"), response.header("Tus-Version"));
}

TEST(creating_an_upload) {
  Fixture f;
  tus::Request request = Fixture::request("POST");
  request.set_header("Upload-Length", "11");
  tus::Response response = f.server().handle(request);

  CHECK_EQ(201, response.status());
  CHECK_EQ(std::string("0"), response.header("Upload-Offset"));
  CHECK(!response.header("Upload-Expires").empty());
  std::string location = response.header("Location");
  CHECK(location.rfind("/files/", 0) == 0);
  CHECK(tus::Store::valid_id(location.substr(7)));
  CHECK(!response.needs_completion());
}

TEST(refusing_uploads_without_a_length_or_too_large) {
  Fixture f;
  CHECK_EQ(400, f.server().handle(Fixture::request("POST")).status());

  tus::Request request = Fixture::request("POST");
  request.set_header("Upload-Length", "-1");
  CHECK_EQ(400, f.server().handle(request).status());

  request.set_header("Upload-Length", "1001");
  CHECK_EQ(413, f.server().handle(request).status());
}

TEST(reporting_how_much_of_an_upload_it_holds) {
  Fixture f;
  std::string id = f.create(11, "filename aGVsbG8udHh0");
  tus::Response response = f.head(id);
  CHECK_EQ(200, response.status());
  CHECK_EQ(std::string("0"), response.header("Upload-Offset"));
  CHECK_EQ(std::string("11"), response.header("Upload-Length"));
  CHECK_EQ(std::string("no-store"), response.header("Cache-Control"));
  CHECK_EQ(std::string("filename aGVsbG8udHh0"), response.header("Upload-Metadata"));

  CHECK_EQ(404, f.head(std::string(32, 'a')).status());
  CHECK_EQ(404, f.head("../../etc/passwd").status());
}

TEST(uploading_in_chunks_and_completing) {
  Fixture f;
  std::string id = f.create(11, "filename aGVsbG8udHh0,filetype dGV4dC9wbGFpbg==");

  tus::Response first = f.patch(id, 0, "hello");
  CHECK_EQ(204, first.status());
  CHECK_EQ(std::string("5"), first.header("Upload-Offset"));
  CHECK(!first.needs_completion());

  std::string blob = "blob-42";
  tus::Response last = f.patch(id, 5, " world", "", &blob);
  CHECK_EQ(204, last.status());
  CHECK_EQ(std::string("11"), last.header("Upload-Offset"));
  CHECK(last.needs_completion());
  CHECK_EQ(id, last.upload_id());
  CHECK_EQ(std::string("hello.txt"), last.filename());
  CHECK_EQ(std::string("text/plain"), last.content_type());
  CHECK_EQ(int64_t(11), last.length());
  CHECK_EQ(b64_digest("md5", "hello world"), last.md5());
  CHECK_EQ(std::string("hello world"), read_file(last.data_path()));

  tus::Response after = f.head(id);
  CHECK_EQ(blob, after.completed_as());
  CHECK(!f.patch(id, 11, "").needs_completion());
  CHECK_EQ(blob, f.patch(id, 11, "").completed_as());
}

TEST(an_upload_that_was_never_completed_is_offered_again) {
  Fixture f;
  std::string id = f.create(5);
  CHECK(f.patch(id, 0, "hello").needs_completion());

  tus::Response again = f.patch(id, 5, "");
  CHECK_EQ(204, again.status());
  CHECK(again.needs_completion());
}

TEST(a_file_the_client_never_named_or_typed) {
  Fixture f;
  std::string id = f.create(5, "filetype bm90IGEgdHlwZQ==");
  tus::Response response = f.patch(id, 0, "hello");
  CHECK_EQ(std::string("file"), response.filename());
  CHECK_EQ(std::string(""), response.content_type());
}

TEST(refusing_chunks_at_the_wrong_offset_or_of_the_wrong_type) {
  Fixture f;
  std::string id = f.create(11);
  CHECK_EQ(409, f.patch(id, 3, "hello").status());

  tus::Request request = Fixture::request("PATCH", id);
  request.set_header("Upload-Offset", "0");
  request.set_header("Content-Type", "text/plain");
  tus::Server server = f.server();
  tus::Patch patch(server, request);
  CHECK(!patch.accepted());
  CHECK_EQ(415, patch.finish().status());

  CHECK_EQ(std::string("0"), f.head(id).header("Upload-Offset"));
}

TEST(a_chunk_that_would_overrun_is_rolled_back_whole) {
  Fixture f;
  std::string id = f.create(5);
  CHECK_EQ(413, f.patch(id, 0, "hello world").status());
  CHECK_EQ(std::string("0"), f.head(id).header("Upload-Offset"));
  CHECK_EQ(std::string(""), f.data(id));
}

TEST(a_chunk_split_over_writes_that_overruns_is_rolled_back_whole) {
  Fixture f;
  std::string id = f.create(8);
  tus::Request request = Fixture::request("PATCH", id);
  request.set_header("Upload-Offset", "0");
  request.set_header("Content-Type", "application/offset+octet-stream");

  tus::Server server = f.server();
  tus::Patch patch(server, request);
  patch.write("hello", 5);
  patch.write(" world", 6);
  CHECK_EQ(413, patch.finish().status());
  patch.close();

  CHECK_EQ(std::string(""), f.data(id));
}

TEST(verifying_checksums) {
  Fixture f;
  std::string id = f.create(11);

  CHECK_EQ(460, f.patch(id, 0, "hello world", "sha256 " + b64_digest("sha256", "hello mars")).status());
  CHECK_EQ(std::string("0"), f.head(id).header("Upload-Offset"));
  CHECK_EQ(std::string(""), f.data(id));

  CHECK_EQ(400, f.patch(id, 0, "hello world", "crc32 AAAA").status());

  tus::Response good = f.patch(id, 0, "hello world", "SHA1 " + b64_digest("sha1", "hello world"));
  CHECK_EQ(204, good.status());
  CHECK_EQ(std::string("11"), good.header("Upload-Offset"));
}

TEST(a_dropped_connection_keeps_what_arrived) {
  Fixture f;
  std::string id = f.create(11);
  tus::Request request = Fixture::request("PATCH", id);
  request.set_header("Upload-Offset", "0");
  request.set_header("Content-Type", "application/offset+octet-stream");

  tus::Server server = f.server();
  {
    tus::Patch patch(server, request);
    patch.write("hel", 3);
    CHECK_EQ(std::string("3"), patch.finish().header("Upload-Offset"));
  }

  CHECK_EQ(b64_digest("md5", "hello world"), f.patch(id, 3, "lo world").md5());
}

TEST(the_running_md5_survives_a_rejected_chunk) {
  Fixture f;
  std::string id = f.create(11);
  f.patch(id, 0, "hello");
  CHECK_EQ(460, f.patch(id, 5, " mars!", "md5 " + b64_digest("md5", "nope")).status());
  CHECK_EQ(b64_digest("md5", "hello world"), f.patch(id, 5, " world").md5());
}

TEST(an_upload_without_a_running_md5_is_hashed_at_the_end) {
  Fixture f;
  std::string id = f.create(11);
  f.patch(id, 0, "hello");

  tus::Store store(f.root);
  tus::Upload upload = *store.find(id);
  upload.md5_state.clear();
  store.save(upload);

  CHECK_EQ(b64_digest("md5", "hello world"), f.patch(id, 5, " world").md5());
}

TEST(two_requests_cannot_append_at_once) {
  Fixture f;
  std::string id = f.create(11);
  tus::Store store(f.root);

  int fd = ::open(store.path(id, ".lock").c_str(), O_RDWR);
  ::flock(fd, LOCK_EX);
  CHECK_EQ(409, f.patch(id, 0, "hello").status());
  ::close(fd);

  CHECK_EQ(204, f.patch(id, 0, "hello").status());
}

TEST(an_empty_file_is_complete_as_soon_as_it_is_created) {
  Fixture f;
  tus::Request request = Fixture::request("POST");
  request.set_header("Upload-Length", "0");
  tus::Response response = f.server().handle(request);

  CHECK_EQ(201, response.status());
  CHECK(response.needs_completion());
  CHECK_EQ(b64_digest("md5", ""), response.md5());
  CHECK(f.server().complete(response.upload_id(), "empty"));
  CHECK_EQ(std::string("empty"), f.head(response.upload_id()).completed_as());
}

TEST(terminating_an_upload) {
  Fixture f;
  std::string id = f.create(5);
  CHECK_EQ(204, f.server().handle(Fixture::request("DELETE", id)).status());
  CHECK_EQ(404, f.head(id).status());
  CHECK(!fs::exists(tus::Store(f.root).data_path(id)));
}

TEST(expired_uploads_are_gone_and_purged) {
  Fixture f;
  std::string stale = f.create(5);
  std::string live = f.create(5);

  tus::Store store(f.root);
  tus::Upload upload = *store.find(stale);
  upload.expires_at = 1;
  store.save(upload);

  CHECK_EQ(410, f.head(stale).status());
  CHECK_EQ(410, f.patch(stale, 0, "hello").status());
  CHECK_EQ(std::size_t(1), f.server().purge_expired());
  CHECK_EQ(404, f.head(stale).status());
  CHECK_EQ(200, f.head(live).status());
  CHECK_EQ(std::size_t(0), f.server().purge_expired());
}

TEST(a_record_nobody_can_read_is_purged_once_it_is_old) {
  Fixture f;
  std::string id = f.create(5);
  tus::Store store(f.root);
  std::ofstream(store.path(id, ".info")) << "{\"id\":\"from an older version\"}";

  CHECK_EQ(std::size_t(0), f.server().purge_expired());

  std::string info = store.path(id, ".info");
  struct timespec old[2] = {{1, 0}, {1, 0}};
  ::utimensat(AT_FDCWD, info.c_str(), old, 0);
  CHECK_EQ(std::size_t(1), f.server().purge_expired());
  CHECK(!fs::exists(store.data_path(id)));
}

TEST(a_record_left_half_written_is_not_found) {
  Fixture f;
  std::string id = f.create(5);
  std::ofstream(tus::Store(f.root).path(id, ".info")) << "{ not a record";
  CHECK_EQ(404, f.head(id).status());
}

}  // namespace

int main() {
  for (auto& [name, body] : tests()) {
    int before = failures;
    body();
    std::cout << (failures == before ? "ok   " : "FAIL ") << name << "\n";
  }
  std::cout << tests().size() << " tests, " << failures << " failures\n";
  return failures ? EXIT_FAILURE : EXIT_SUCCESS;
}
