// Writes the chunks of an upload to its staged file, one after another from an offset,
// feeding each to up to two digests as it lands.
//
//   tus::Appender file(path, offset);   // truncates to offset: anything past it is dropped
//   file.write(data, size, &md5, &checksum);
//   file.close();                        // or let it go out of scope
//
// The file must already exist; an Appender never creates one.
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>

#include "tus/digest.hpp"

namespace tus {

class Appender {
 public:
  // Throws SystemError if the file can't be opened or truncated, and std::invalid_argument
  // for a negative offset.
  Appender(const std::string& path, std::int64_t offset);
  ~Appender();

  Appender(const Appender&) = delete;
  Appender& operator=(const Appender&) = delete;

  // Writes all of data at the current position and returns how many bytes landed. Only
  // what reached the file is hashed, so a digest always describes the file as it is -- even
  // when a write fails part-way, in which case the position moves past what landed and
  // SystemError is thrown. Throws ClosedError once closed.
  std::size_t write(const char* data, std::size_t size, Digest* digest = nullptr,
                    Digest* other = nullptr);

  std::int64_t position() const { return position_; }

  void close();
  bool closed() const { return fd_ < 0; }

 private:
  int fd_;
  std::int64_t position_;
};

}  // namespace tus
