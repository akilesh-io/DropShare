#pragma once

#include <string>

namespace tus {

// The digest of a whole file, as raw bytes, read a megabyte at a time. Throws SystemError
// if it can't be read, and std::invalid_argument for an algorithm Digest doesn't know.
std::string file_digest(const std::string& path, const std::string& algorithm);

}  // namespace tus
