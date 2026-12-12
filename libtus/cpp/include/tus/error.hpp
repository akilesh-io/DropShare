// What libtus throws. Bindings map each to their own language's errors -- see
// swig/tus_native.i for Ruby: SystemError becomes Errno::*, ClosedError IOError, and
// std::invalid_argument ArgumentError.
#pragma once

#include <stdexcept>
#include <string>

namespace tus {

// A system call failed. code() is the errno it failed with.
class SystemError : public std::runtime_error {
 public:
  SystemError(int code, const std::string& what) : std::runtime_error(what), code_(code) {}
  int code() const noexcept { return code_; }

 private:
  int code_;
};

// Something was asked of an Appender that has been closed.
class ClosedError : public std::logic_error {
 public:
  using std::logic_error::logic_error;
};

}  // namespace tus
