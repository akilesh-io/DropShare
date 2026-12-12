#include "detail/appender.hpp"

#include <cerrno>
#include <fcntl.h>
#include <stdexcept>
#include <unistd.h>

#include "tus/error.hpp"

namespace tus {

Appender::Appender(const std::string& path, std::int64_t offset) : fd_(-1), position_(offset) {
  if (offset < 0) throw std::invalid_argument("negative offset");

  fd_ = ::open(path.c_str(), O_WRONLY | O_CLOEXEC);
  if (fd_ < 0) throw SystemError(errno, path);

  if (::ftruncate(fd_, static_cast<off_t>(offset)) != 0) {
    int error = errno;
    ::close(fd_);
    fd_ = -1;
    throw SystemError(error, path);
  }
}

Appender::~Appender() {
  if (fd_ >= 0) ::close(fd_);
}

std::size_t Appender::write(const char* data, std::size_t size, Digest* digest, Digest* other) {
  if (fd_ < 0) throw ClosedError("closed appender");

  std::size_t written = 0;
  int error = 0;

  while (written < size) {
    ssize_t n = ::pwrite(fd_, data + written, size - written, static_cast<off_t>(position_) + static_cast<off_t>(written));
    if (n < 0) {
      if (errno == EINTR) continue;
      error = errno;
      break;
    }
    written += static_cast<std::size_t>(n);
  }

  // Only what reached the file is hashed, so a digest always describes the file as it is.
  if (digest) digest->update(data, written);
  if (other) other->update(data, written);
  position_ += static_cast<std::int64_t>(written);

  if (error) throw SystemError(error, "writing upload chunk");
  return written;
}

void Appender::close() {
  if (fd_ < 0) return;
  int fd = fd_;
  fd_ = -1;
  if (::close(fd) != 0 && errno != EINTR) throw SystemError(errno, "closing upload");
}

}  // namespace tus
