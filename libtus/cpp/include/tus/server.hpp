// A tus 1.0.0 (https://tus.io) upload server, with the creation, expiration, checksum and
// termination extensions -- everything but the HTTP socket and what becomes of a finished
// file, which belong to whoever embeds it.
//
// The host turns each HTTP request into a tus::Request and writes back the tus::Response it
// gets: status and headers. PATCH, which carries a body, goes through tus::Patch so the
// body can be fed in a piece at a time without ever being held whole:
//
//   tus::Server server(config);
//   tus::Response response = server.handle(request);          // OPTIONS POST HEAD DELETE
//
//   tus::Patch patch(server, request);                         // PATCH
//   if (patch.accepted()) while (read(chunk)) patch.write(chunk.data(), chunk.size());
//   tus::Response response = patch.finish();
//
// When a response says needs_completion(), the upload holds every byte: the host takes the
// file at data_path() (moving it is fine) and calls complete() with whatever it now knows
// the file as -- a database ID, say. Every later response about the upload carries that
// back in completed_as(). A Patch keeps the upload locked until it is closed, so two
// requests can never both complete the same upload.
//
// Uploads are staged as plain files under Config::storage_path:
//
//   ab/cd/abcd...        the bytes received so far
//   ab/cd/abcd....info   the upload's record
//   ab/cd/abcd....lock   flock()ed while a request appends
//
// All of it is safe to use from many threads, and from many processes sharing the
// directory, at once. None of it needs anything beyond C++17 and POSIX.
#pragma once

#include <stddef.h>
#include <stdint.h>

#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace tus {

const char* protocol_version();

struct Config {
  // Where uploads are staged. Created when the first upload is.
  std::string storage_path;

  // The URL uploads are created at. An upload's own URL is this, a slash and its ID.
  std::string base_path = "/files";

  // The largest upload accepted, in bytes. 0 for no limit.
  int64_t max_size = 0;

  // How long an upload may sit untouched before it expires, in seconds. Each chunk
  // received starts the clock again. 0 for never.
  int64_t expire_in = 86400;
};

class Request {
 public:
  explicit Request(const std::string& method, const std::string& token = "");

  // Names are case-insensitive. Setting a header twice keeps the last value.
  void set_header(const std::string& name, const std::string& value);
  std::string header(const std::string& name) const;
  bool has_header(const std::string& name) const;

  std::string method() const { return method_; }
  std::string token() const { return token_; }

 private:
  std::string method_;
  std::string token_;
  std::vector<std::pair<std::string, std::string>> headers_;
};

class Response {
 public:
  Response();

  int status() const { return status_; }

  size_t header_count() const { return headers_.size(); }
  std::string header_name(size_t index) const;
  std::string header_value(size_t index) const;
  std::string header(const std::string& name) const;

  // Why the request was refused, for a log. Empty when it wasn't.
  std::string error() const { return error_; }

  // The upload holds every byte and hasn't been completed yet. The rest describe it.
  bool needs_completion() const { return needs_completion_; }
  std::string upload_id() const { return upload_id_; }
  std::string data_path() const { return data_path_; }
  std::string filename() const { return filename_; }
  std::string content_type() const { return content_type_; }
  int64_t length() const { return length_; }
  std::string md5() const { return md5_; }  // Base64, as Active Storage keeps it

  // What complete() was told, once it has been. Empty until then.
  std::string completed_as() const { return completed_as_; }

  // For libtus itself.
  void set_status(int status) { status_ = status; }
  void set_header(const std::string& name, const std::string& value);
  void set_error(const std::string& error) { error_ = error; }
  void set_completion(const std::string& id, const std::string& data_path, const std::string& filename,
                      const std::string& content_type, int64_t length, const std::string& md5);
  void set_completed_as(const std::string& completed_as) { completed_as_ = completed_as; }

 private:
  int status_;
  std::vector<std::pair<std::string, std::string>> headers_;
  std::string error_;
  bool needs_completion_;
  std::string upload_id_;
  std::string data_path_;
  std::string filename_;
  std::string content_type_;
  int64_t length_;
  std::string md5_;
  std::string completed_as_;
};

class Server {
 public:
  explicit Server(const Config& config);

  const Config& config() const { return config_; }

  // OPTIONS, POST, HEAD (or GET) and DELETE. A PATCH is answered with a 500: it goes
  // through Patch.
  Response handle(const Request& request) const;

  // Completes an upload that needed it without a Patch: an empty one, finished as soon as
  // it was created. Returns false if it's gone or locked.
  bool complete(const std::string& upload_id, const std::string& completed_as) const;

  // Deletes every upload that has expired, and returns how many went.
  size_t purge_expired() const;

 private:
  Config config_;
};

// One PATCH request, from its headers to the last byte of its body.
class Patch {
 public:
  Patch(const Server& server, const Request& request);
  ~Patch();

  Patch(const Patch&) = delete;
  Patch& operator=(const Patch&) = delete;

  // false when the request was refused on its headers alone: send finish()'s response
  // without reading the body.
  bool accepted() const;

  // Appends the next piece of the body. A piece that would overrun the upload, or can't be
  // written, refuses the request: everything this request wrote is rolled back and the
  // rest of the body is ignored. So is a body sent to an upload that's already whole.
  void write(const char* data, size_t size);

  // Ends the body -- whether it all arrived or the connection dropped, in which case the
  // bytes that did arrive are kept -- and returns the response. A chunk whose checksum
  // doesn't match is rolled back here. Call once.
  Response finish();

  // See needs_completion(). Only after finish(), and only while the patch is open.
  void complete(const std::string& completed_as);

  // Releases the upload's lock. Also done on destruction.
  void close();

 private:
  struct State;
  std::unique_ptr<State> state_;
};

}  // namespace tus
