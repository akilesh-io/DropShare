#include "detail/file_digest.hpp"

#include <cerrno>
#include <fcntl.h>
#include <unistd.h>
#include <vector>

#include "tus/digest.hpp"
#include "tus/error.hpp"

namespace tus {

std::string file_digest(const std::string& path, const std::string& algorithm) {
  Digest digest(algorithm);

  int fd = ::open(path.c_str(), O_RDONLY | O_CLOEXEC);
  if (fd < 0) throw SystemError(errno, path);

  std::vector<char> buffer(1 << 20);
  for (;;) {
    ssize_t n = ::read(fd, buffer.data(), buffer.size());
    if (n < 0) {
      if (errno == EINTR) continue;
      int error = errno;
      ::close(fd);
      throw SystemError(error, path);
    }
    if (n == 0) break;
    digest.update(buffer.data(), static_cast<std::size_t>(n));
  }

  ::close(fd);
  return digest.digest();
}

}  // namespace tus
