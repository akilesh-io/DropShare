#include "detail/store.hpp"

#include <cerrno>
#include <cstdio>
#include <fcntl.h>
#include <filesystem>
#include <sstream>
#include <sys/file.h>
#include <unistd.h>

#include "detail/text.hpp"
#include "tus/error.hpp"

namespace fs = std::filesystem;

namespace tus {

namespace {

constexpr const char* kRecordHeader = "tus-upload 1";

bool valid_content_type(const std::string& type) {
  auto token = [](char c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_' || c == '-' ||
           c == '.' || c == '+';
  };

  std::size_t slash = type.find('/');
  if (slash == std::string::npos || slash == 0 || slash + 1 == type.size()) return false;
  for (std::size_t i = 0; i < type.size(); i++) {
    if (i != slash && !token(type[i])) return false;
  }
  return true;
}

void touch(const std::string& path) {
  int fd = ::open(path.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0600);
  if (fd < 0) throw SystemError(errno, path);
  ::close(fd);
}

std::optional<std::int64_t> signed_count(const std::string& text) {
  if (!text.empty() && text[0] == '-') {
    auto value = parse_count(std::string_view(text).substr(1));
    if (value) return -*value;
    return std::nullopt;
  }
  return parse_count(text);
}

}  // namespace

std::string Upload::filename() const {
  std::string name = first_metadata_value(metadata, {"filename", "name"});
  return name.empty() ? "file" : name;
}

std::string Upload::content_type() const {
  std::string type = first_metadata_value(metadata, {"filetype", "content_type", "type"});
  return valid_content_type(type) ? type : "";
}

bool Store::valid_id(const std::string& id) {
  if (id.size() != Upload::kIdLength) return false;
  for (char c : id) {
    if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9'))) return false;
  }
  return true;
}

std::string Store::path(const std::string& id, const char* suffix) const {
  if (!valid_id(id)) throw std::invalid_argument("invalid upload ID");
  return root_ + "/" + id.substr(0, 2) + "/" + id.substr(2, 2) + "/" + id + suffix;
}

void Store::create(const Upload& upload) const {
  std::error_code error;
  fs::create_directories(fs::path(data_path(upload.id)).parent_path(), error);
  if (error) throw SystemError(error.value(), "creating " + root_);

  touch(data_path(upload.id));
  touch(path(upload.id, ".lock"));
  save(upload);
}

std::optional<Upload> Store::find(const std::string& id) const {
  if (!valid_id(id)) return std::nullopt;

  FILE* file = std::fopen(path(id, ".info").c_str(), "rbe");
  if (!file) return std::nullopt;

  std::string text;
  char buffer[4096];
  std::size_t n;
  while ((n = std::fread(buffer, 1, sizeof buffer, file)) > 0) text.append(buffer, n);
  std::fclose(file);

  std::istringstream lines(text);
  std::string line;
  if (!std::getline(lines, line) || line != kRecordHeader) return std::nullopt;

  Upload upload;
  upload.id = id;
  bool has_length = false;

  while (std::getline(lines, line)) {
    if (line.empty()) continue;

    std::size_t space = line.find(' ');
    std::string key = line.substr(0, space);
    std::string value = space == std::string::npos ? "" : line.substr(space + 1);

    if (key == "meta") {
      std::size_t gap = value.find(' ');
      auto decoded = base64_decode(gap == std::string::npos ? "" : std::string_view(value).substr(gap + 1));
      if (!decoded) return std::nullopt;
      set_metadata(upload.metadata, value.substr(0, gap), *decoded);
    } else if (key == "md5" || key == "completed-as") {
      auto decoded = base64_decode(value);
      if (!decoded) return std::nullopt;
      (key == "md5" ? upload.md5_state : upload.completed_as) = *decoded;
    } else {
      auto number = signed_count(value);
      if (!number) return std::nullopt;
      if (key == "length") upload.length = *number, has_length = true;
      else if (key == "offset") upload.offset = *number;
      else if (key == "created") upload.created_at = *number;
      else if (key == "expires") upload.expires_at = *number;
    }
  }

  if (!has_length || upload.length < 0 || upload.offset < 0) return std::nullopt;
  return upload;
}

void Store::save(const Upload& upload) const {
  std::string text = std::string(kRecordHeader) + "\n";
  text += "length " + std::to_string(upload.length) + "\n";
  text += "offset " + std::to_string(upload.offset) + "\n";
  text += "created " + std::to_string(upload.created_at) + "\n";
  text += "expires " + std::to_string(upload.expires_at) + "\n";
  if (!upload.md5_state.empty()) text += "md5 " + base64_encode(upload.md5_state) + "\n";
  if (!upload.completed_as.empty()) text += "completed-as " + base64_encode(upload.completed_as) + "\n";
  for (const auto& [key, value] : upload.metadata) text += "meta " + key + " " + base64_encode(value) + "\n";

  std::string final_path = path(upload.id, ".info");
  std::string temporary_path = final_path + "." + random_id(16) + ".tmp";

  int fd = ::open(temporary_path.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0600);
  if (fd < 0) throw SystemError(errno, temporary_path);

  std::size_t written = 0;
  while (written < text.size()) {
    ssize_t n = ::write(fd, text.data() + written, text.size() - written);
    if (n < 0) {
      if (errno == EINTR) continue;
      int error = errno;
      ::close(fd);
      ::unlink(temporary_path.c_str());
      throw SystemError(error, temporary_path);
    }
    written += static_cast<std::size_t>(n);
  }
  ::close(fd);

  if (std::rename(temporary_path.c_str(), final_path.c_str()) != 0) {
    int error = errno;
    ::unlink(temporary_path.c_str());
    throw SystemError(error, final_path);
  }
}

void Store::remove(const std::string& id) const {
  for (const char* suffix : {"", ".info", ".lock"}) ::unlink(path(id, suffix).c_str());
}

std::vector<std::string> Store::ids() const {
  std::vector<std::string> ids;
  std::error_code error;

  for (fs::recursive_directory_iterator it(root_, error), end; !error && it != end; it.increment(error)) {
    if (it.depth() > 2) {
      it.disable_recursion_pending();
      continue;
    }
    const fs::path& path = it->path();
    if (it.depth() == 2 && path.extension() == ".info") {
      std::string id = path.stem().string();
      if (valid_id(id)) ids.push_back(id);
    }
  }

  return ids;
}

Lock::Result Lock::acquire(const std::string& path) {
  release();

  fd_ = ::open(path.c_str(), O_RDWR | O_CREAT | O_CLOEXEC, 0600);
  if (fd_ < 0) return errno == ENOENT ? Result::gone : throw SystemError(errno, path);

  while (::flock(fd_, LOCK_EX | LOCK_NB) != 0) {
    if (errno == EINTR) continue;
    int error = errno;
    release();
    if (error == EWOULDBLOCK) return Result::busy;
    throw SystemError(error, path);
  }

  return Result::acquired;
}

void Lock::release() {
  if (fd_ >= 0) {
    ::close(fd_);  // closing drops the flock
    fd_ = -1;
  }
}

}  // namespace tus
