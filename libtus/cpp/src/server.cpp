#include "tus/server.hpp"

#include <cerrno>
#include <cstring>
#include <ctime>
#include <sys/stat.h>
#include <unistd.h>
#include <optional>

#include "detail/appender.hpp"
#include "detail/file_digest.hpp"
#include "detail/metadata.hpp"
#include "detail/store.hpp"
#include "detail/text.hpp"
#include "tus/digest.hpp"
#include "tus/error.hpp"

namespace tus {

namespace {

constexpr const char* kVersion = "1.0.0";
constexpr const char* kExtensions = "creation,expiration,checksum,termination";
constexpr const char* kChecksumAlgorithms = "sha1,sha256,md5";
constexpr const char* kOffsetContentType = "application/offset+octet-stream";

// The statuses the protocol prescribes. 460 is the checksum extension's own.
enum Status {
  kOk = 200,
  kCreated = 201,
  kNoContent = 204,
  kBadRequest = 400,
  kNotFound = 404,
  kMethodNotAllowed = 405,
  kConflict = 409,
  kGone = 410,
  kPreconditionFailed = 412,
  kTooLarge = 413,
  kUnsupportedMediaType = 415,
  kServerError = 500,
  kChecksumMismatch = 460,
};

// Thrown inside the engine, and turned into a response before anything leaves it.
struct Refusal {
  int status;
  std::string message;
};

std::int64_t now() { return static_cast<std::int64_t>(std::time(nullptr)); }

Response base_response() {
  Response response;
  response.set_header("Tus-Resumable", kVersion);
  return response;
}

Response refused(const Refusal& refusal) {
  Response response = base_response();
  response.set_status(refusal.status);
  response.set_error(refusal.message);
  if (refusal.status == kPreconditionFailed) response.set_header("Tus-Version", kVersion);
  return response;
}

void require_version(const Request& request) {
  if (request.header("Tus-Resumable") != kVersion) {
    throw Refusal{kPreconditionFailed, "Unsupported Tus-Resumable \"" + request.header("Tus-Resumable") + "\""};
  }
}

std::optional<std::int64_t> count_header(const Request& request, const char* name) {
  std::string value(trim(request.header(name)));
  if (value.empty()) return std::nullopt;

  auto count = parse_count(value);
  if (!count) throw Refusal{kBadRequest, std::string(name) + " must be a non-negative integer"};
  return count;
}

std::int64_t required_count_header(const Request& request, const char* name) {
  auto count = count_header(request, name);
  if (!count) throw Refusal{kBadRequest, std::string(name) + " is required"};
  return *count;
}

std::string media_type(const Request& request) {
  std::string type = request.header("Content-Type");
  return lowercase(trim(std::string_view(type).substr(0, type.find(';'))));
}

Upload find_live(const Store& store, const std::string& id) {
  auto upload = store.find(id);
  if (!upload) throw Refusal{kNotFound, "No upload \"" + id + "\""};
  if (upload->expired(now())) throw Refusal{kGone, "Upload " + id + " has expired"};
  return *upload;
}

std::int64_t expiry(const Config& config) { return config.expire_in > 0 ? now() + config.expire_in : 0; }

void write_upload_headers(Response& response, const Upload& upload) {
  response.set_header("Upload-Offset", std::to_string(upload.offset));
  if (upload.expires_at) response.set_header("Upload-Expires", http_date(upload.expires_at));
  if (!upload.completed_as.empty()) response.set_completed_as(upload.completed_as);
}

// The MD5 of the whole file: the one kept running as the chunks came in if there is one,
// or read from the staged file if not.
std::string whole_md5(const Store& store, const Upload& upload) {
  if (!upload.md5_state.empty()) {
    try {
      Digest md5 = Digest::restore(upload.md5_state);
      if (md5.byte_count() == static_cast<std::uint64_t>(upload.length)) return base64_encode(md5.digest());
    } catch (const std::invalid_argument&) {
      // fall through to reading the file
    }
  }

  try {
    return base64_encode(file_digest(store.data_path(upload.id), "md5"));
  } catch (const SystemError& error) {
    if (error.code() == ENOENT) throw Refusal{kNotFound, "Upload " + upload.id + " has no staged data"};
    throw;
  }
}

void offer_completion(Response& response, const Store& store, const Upload& upload) {
  if (!upload.complete() || !upload.completed_as.empty()) return;

  response.set_completion(upload.id, store.data_path(upload.id), upload.filename(), upload.content_type(),
                          upload.length, whole_md5(store, upload));
}

// The MD5 of the first offset bytes, or nothing if it can't be had: a running MD5 can't
// be started part-way through a file.
std::optional<Digest> running_md5(const Upload& upload) {
  if (!upload.md5_state.empty()) {
    try {
      Digest md5 = Digest::restore(upload.md5_state);
      if (md5.byte_count() == static_cast<std::uint64_t>(upload.offset)) return md5;
    } catch (const std::invalid_argument&) {
    }
    return std::nullopt;
  }
  if (upload.offset == 0) return Digest("md5");
  return std::nullopt;
}

// A record nobody can read -- left half written, or by something else entirely -- is
// swept up once it has sat untouched for as long as an upload may.
bool abandoned(const Config& config, const Store& store, const std::string& id, std::int64_t now) {
  if (config.expire_in <= 0) return false;

  struct stat info;
  if (::stat(store.path(id, ".info").c_str(), &info) != 0) return false;
  return static_cast<std::int64_t>(info.st_mtime) + config.expire_in < now;
}

}  // namespace

const char* protocol_version() { return kVersion; }

// ---------------------------------------------------------------------------------------
// Request and Response

Request::Request(const std::string& method, const std::string& token) : method_(method), token_(token) {
  for (char& c : method_) {
    if (c >= 'a' && c <= 'z') c = char(c - 'a' + 'A');
  }
}

void Request::set_header(const std::string& name, const std::string& value) {
  std::string key = lowercase(name);
  for (auto& header : headers_) {
    if (header.first == key) {
      header.second = value;
      return;
    }
  }
  headers_.emplace_back(key, value);
}

std::string Request::header(const std::string& name) const {
  std::string key = lowercase(name);
  for (const auto& header : headers_) {
    if (header.first == key) return header.second;
  }
  return "";
}

bool Request::has_header(const std::string& name) const {
  std::string key = lowercase(name);
  for (const auto& header : headers_) {
    if (header.first == key) return true;
  }
  return false;
}

Response::Response() : status_(kServerError), needs_completion_(false), length_(0) {}

std::string Response::header_name(size_t index) const {
  return index < headers_.size() ? headers_[index].first : "";
}

std::string Response::header_value(size_t index) const {
  return index < headers_.size() ? headers_[index].second : "";
}

std::string Response::header(const std::string& name) const {
  std::string key = lowercase(name);
  for (const auto& header : headers_) {
    if (lowercase(header.first) == key) return header.second;
  }
  return "";
}

void Response::set_header(const std::string& name, const std::string& value) {
  for (auto& header : headers_) {
    if (header.first == name) {
      header.second = value;
      return;
    }
  }
  headers_.emplace_back(name, value);
}

void Response::set_completion(const std::string& id, const std::string& data_path, const std::string& filename,
                              const std::string& content_type, int64_t length, const std::string& md5) {
  needs_completion_ = true;
  upload_id_ = id;
  data_path_ = data_path;
  filename_ = filename;
  content_type_ = content_type;
  length_ = length;
  md5_ = md5;
}

// ---------------------------------------------------------------------------------------
// Server

Server::Server(const Config& config) : config_(config) {}

Response Server::handle(const Request& request) const {
  const std::string& method = request.method();
  Store store(config_.storage_path);

  try {
    if (method == "OPTIONS") {
      Response response = base_response();
      response.set_status(kNoContent);
      response.set_header("Tus-Version", kVersion);
      response.set_header("Tus-Extension", kExtensions);
      response.set_header("Tus-Checksum-Algorithm", kChecksumAlgorithms);
      if (config_.max_size > 0) response.set_header("Tus-Max-Size", std::to_string(config_.max_size));
      return response;
    }

    require_version(request);

    if (method == "POST") {
      std::int64_t length = required_count_header(request, "Upload-Length");
      if (config_.max_size > 0 && length > config_.max_size) {
        throw Refusal{kTooLarge, std::to_string(length) + " exceeds the maximum of " + std::to_string(config_.max_size)};
      }

      std::string error;
      auto metadata = decode_metadata(request.header("Upload-Metadata"), error);
      if (!metadata) throw Refusal{kBadRequest, error};

      Upload upload;
      upload.id = random_id(Upload::kIdLength);
      upload.length = length;
      upload.created_at = now();
      upload.expires_at = expiry(config_);
      upload.metadata = std::move(*metadata);
      store.create(upload);

      Response response = base_response();
      response.set_status(kCreated);
      response.set_header("Location", config_.base_path + "/" + upload.id);
      write_upload_headers(response, upload);
      offer_completion(response, store, upload);  // an empty file has nothing to send
      return response;
    }

    if (method == "HEAD" || method == "GET") {
      Upload upload = find_live(store, request.token());

      Response response = base_response();
      response.set_status(kOk);
      response.set_header("Cache-Control", "no-store");
      response.set_header("Upload-Length", std::to_string(upload.length));
      if (!upload.metadata.empty()) response.set_header("Upload-Metadata", encode_metadata(upload.metadata));
      write_upload_headers(response, upload);
      return response;
    }

    if (method == "DELETE") {
      Upload upload = find_live(store, request.token());
      store.remove(upload.id);

      Response response = base_response();
      response.set_status(kNoContent);
      return response;
    }

    if (method == "PATCH") throw Refusal{kServerError, "PATCH is handled by tus::Patch"};

    throw Refusal{kMethodNotAllowed, "Unsupported method " + method};
  } catch (const Refusal& refusal) {
    return refused(refusal);
  }
}

bool Server::complete(const std::string& upload_id, const std::string& completed_as) const {
  Store store(config_.storage_path);
  if (!Store::valid_id(upload_id)) return false;

  Lock lock;
  if (lock.acquire(store.path(upload_id, ".lock")) != Lock::Result::acquired) return false;

  auto upload = store.find(upload_id);
  if (!upload) return false;

  upload->completed_as = completed_as;
  store.save(*upload);
  return true;
}

size_t Server::purge_expired() const {
  Store store(config_.storage_path);
  std::int64_t time = now();
  size_t purged = 0;

  for (const std::string& id : store.ids()) {
    auto upload = store.find(id);
    bool expired = upload ? upload->expired(time) : abandoned(config_, store, id, time);
    if (expired) {
      store.remove(id);
      purged++;
    }
  }

  return purged;
}

// ---------------------------------------------------------------------------------------
// Patch

struct Patch::State {
  enum class Phase { refused, writing, at_end, failed, finished, closed };

  Config config;
  Store store;
  Phase phase = Phase::refused;
  Refusal refusal{kServerError, ""};

  Lock lock;
  Upload upload;
  std::unique_ptr<Appender> appender;
  std::optional<Digest> md5;
  std::optional<Digest> checksum;
  std::string expected_checksum;
  std::int64_t written = 0;
  bool needs_completion = false;

  explicit State(const Config& config) : config(config), store(config.storage_path) {}

  void refuse(Refusal why) {
    rollback();
    refusal = std::move(why);
    phase = Phase::failed;
  }

  // Puts the file back the way this request found it.
  void rollback() {
    appender.reset();
    if (phase == Phase::writing || phase == Phase::failed) {
      ::truncate(store.data_path(upload.id).c_str(), static_cast<off_t>(upload.offset));
    }
  }
};

Patch::Patch(const Server& server, const Request& request) : state_(std::make_unique<State>(server.config())) {
  State& s = *state_;

  try {
    require_version(request);

    Upload upload = find_live(s.store, request.token());

    if (media_type(request) != kOffsetContentType) {
      throw Refusal{kUnsupportedMediaType, "Content-Type must be " + std::string(kOffsetContentType)};
    }

    std::int64_t offset = required_count_header(request, "Upload-Offset");
    if (offset != upload.offset) {
      throw Refusal{kConflict, "Expected offset " + std::to_string(upload.offset) + ", got " + std::to_string(offset)};
    }

    std::string checksum = request.header("Upload-Checksum");
    if (!trim(checksum).empty()) {
      std::string_view header = trim(checksum);
      std::size_t space = header.find(' ');
      std::string algorithm = lowercase(header.substr(0, space));
      if (algorithm != "sha1" && algorithm != "sha256" && algorithm != "md5") {
        throw Refusal{kBadRequest, "Unsupported checksum algorithm \"" + algorithm + "\""};
      }
      s.checksum.emplace(algorithm);
      s.expected_checksum = space == std::string_view::npos ? "" : std::string(header.substr(space + 1));
    }

    // Everything from here on is checked again with the lock held, so two requests can't
    // both think they are writing at the end.
    switch (s.lock.acquire(s.store.path(upload.id, ".lock"))) {
      case Lock::Result::busy: throw Refusal{kConflict, "Another request is writing to upload " + upload.id};
      case Lock::Result::gone: throw Refusal{kNotFound, "Upload " + upload.id + " is gone"};
      case Lock::Result::acquired: break;
    }

    s.upload = find_live(s.store, upload.id);
    if (s.upload.offset != offset) {
      throw Refusal{kConflict, "Expected offset " + std::to_string(s.upload.offset) + ", got " + std::to_string(offset)};
    }

    // An upload already holding every byte has nothing left to append, so a PATCH arriving
    // at the end of one is answered from where it stands. That is how an upload whose bytes
    // landed but which was never completed gets finished rather than refused.
    if (s.upload.complete()) {
      s.phase = State::Phase::at_end;
      return;
    }

    try {
      s.appender = std::make_unique<Appender>(s.store.data_path(s.upload.id), s.upload.offset);
    } catch (const SystemError& error) {
      if (error.code() == ENOENT) throw Refusal{kNotFound, "Upload " + s.upload.id + " has no staged data"};
      throw;
    }
    s.md5 = running_md5(s.upload);
    s.phase = State::Phase::writing;
  } catch (const Refusal& refusal) {
    s.lock.release();
    s.refusal = refusal;
    s.phase = State::Phase::refused;
  }
}

Patch::~Patch() = default;

bool Patch::accepted() const {
  return state_->phase != State::Phase::refused;
}

void Patch::write(const char* data, size_t size) {
  State& s = *state_;
  if (s.phase != State::Phase::writing || size == 0) return;

  if (s.upload.offset + s.written + static_cast<std::int64_t>(size) > s.upload.length) {
    s.refuse({kTooLarge, "Upload " + s.upload.id + " would exceed its length of " + std::to_string(s.upload.length)});
    return;
  }

  try {
    s.written += static_cast<std::int64_t>(
        s.appender->write(data, size, s.md5 ? &*s.md5 : nullptr, s.checksum ? &*s.checksum : nullptr));
  } catch (const SystemError& error) {
    s.refuse({kServerError, std::string("Writing upload ") + s.upload.id + ": " + std::strerror(error.code())});
  }
}

Response Patch::finish() {
  State& s = *state_;

  try {
    switch (s.phase) {
      case State::Phase::refused:
      case State::Phase::failed:
        s.phase = s.phase == State::Phase::failed ? State::Phase::finished : s.phase;
        return refused(s.refusal);

      case State::Phase::finished:
      case State::Phase::closed:
        throw Refusal{kServerError, "finish() called twice"};

      case State::Phase::writing: {
        s.appender->close();
        s.appender.reset();

        if (s.checksum) {
          std::string actual = base64_encode(s.checksum->digest());
          if (!secure_equal(actual, s.expected_checksum)) {
            std::string algorithm = s.checksum->algorithm();
            s.refuse({kChecksumMismatch, "Expected " + algorithm + " \"" + s.expected_checksum + "\", got \"" + actual + "\""});
            s.phase = State::Phase::finished;
            return refused(s.refusal);
          }
        }

        s.upload.offset += s.written;
        s.upload.md5_state = s.md5 ? s.md5->state() : "";
        s.upload.expires_at = expiry(s.config);
        s.store.save(s.upload);
        break;
      }

      case State::Phase::at_end:
        break;
    }

    s.phase = State::Phase::finished;

    Response response = base_response();
    response.set_status(kNoContent);
    write_upload_headers(response, s.upload);
    offer_completion(response, s.store, s.upload);
    s.needs_completion = response.needs_completion();
    return response;
  } catch (const Refusal& refusal) {
    s.phase = State::Phase::finished;
    return refused(refusal);
  }
}

void Patch::complete(const std::string& completed_as) {
  State& s = *state_;
  if (s.phase != State::Phase::finished || !s.needs_completion || !s.lock.held()) {
    throw std::logic_error("complete() needs a finished, open patch whose upload needs completing");
  }

  s.upload.completed_as = completed_as;
  s.store.save(s.upload);
}

void Patch::close() {
  State& s = *state_;
  s.appender.reset();
  s.lock.release();
  if (s.phase != State::Phase::refused) s.phase = State::Phase::closed;
}

}  // namespace tus
