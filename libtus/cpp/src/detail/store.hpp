// Uploads on disk: each one's bytes, its record, and its lock, sharded by the first four
// characters of its ID the way Active Storage shards blob keys. See tus/server.hpp.
//
// The record is a few lines of text, rewritten whole and renamed into place, so a reader
// sees either the old record or the new one, never half of each:
//
//   tus-upload 1
//   length 11
//   offset 5
//   created 1765500000
//   expires 1765586400
//   md5 VAEBAgMEBQYHCAkKCwwNDg8Q...
//   completed-as MTIz
//   meta filename aGVsbG8udHh0
#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "detail/metadata.hpp"

namespace tus {

struct Upload {
  static constexpr std::size_t kIdLength = 32;

  std::string id;
  std::int64_t length = 0;
  std::int64_t offset = 0;
  std::int64_t created_at = 0;
  std::int64_t expires_at = 0;  // 0 for never
  Metadata metadata;
  std::string md5_state;        // a saved Digest of the first offset bytes; may be empty
  std::string completed_as;     // what the host made of it; empty until complete

  bool complete() const { return offset >= length; }
  bool expired(std::int64_t now) const { return expires_at != 0 && expires_at < now; }

  std::string filename() const;      // "file" when the client didn't say
  std::string content_type() const;  // empty when the client didn't say, or said nonsense
};

class Store {
 public:
  explicit Store(std::string root) : root_(std::move(root)) {}

  // The only check standing between a URL and the filesystem: an ID is exactly
  // kIdLength characters of [a-z0-9], so it can never climb out of root.
  static bool valid_id(const std::string& id);

  std::string path(const std::string& id, const char* suffix) const;
  std::string data_path(const std::string& id) const { return path(id, ""); }

  // Makes the record, an empty data file and a lock file for a new upload.
  void create(const Upload& upload) const;
  std::optional<Upload> find(const std::string& id) const;
  void save(const Upload& upload) const;
  void remove(const std::string& id) const;

  std::vector<std::string> ids() const;

 private:
  std::string root_;
};

// An exclusive flock() on an upload's lock file, held for as long as this lives. Never
// waits: if someone else has it, acquire() says so.
class Lock {
 public:
  enum class Result { acquired, busy, gone };

  Lock() = default;
  ~Lock() { release(); }
  Lock(const Lock&) = delete;
  Lock& operator=(const Lock&) = delete;

  Result acquire(const std::string& path);
  void release();
  bool held() const { return fd_ >= 0; }

 private:
  int fd_ = -1;
};

}  // namespace tus
