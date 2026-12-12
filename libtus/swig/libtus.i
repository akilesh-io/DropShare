// SWIG interface for libtus (cpp/include/tus): one file for every language.
//
//   swig -c++ -ruby   -Icpp/include -o libtus_wrap.cxx swig/libtus.i
//   swig -c++ -python -Icpp/include -o libtus_wrap.cxx swig/libtus.i
//
// Everything is mechanical except, under SWIGRUBY, two things Ruby needs that C++ doesn't:
//   * C++ exceptions become Ruby ones: tus::SystemError -> Errno::*, std::invalid_argument
//     -> ArgumentError, tus::ClosedError and std::logic_error -> IOError, anything else ->
//     RuntimeError.
//   * The calls that move or hash a lot of bytes run with the GVL released, so a Puma
//     worker's other threads keep serving while an upload is written.
%module libtus

%{
#ifdef SWIGRUBY
#include <ruby/thread.h>
#endif

#include <cstdio>
#include <exception>
#include <functional>

#include "tus/tus.hpp"

#ifdef SWIGRUBY
namespace {

struct LibtusCall {
  std::function<void()> body;
  std::exception_ptr error;
};

void* libtus_run_without_gvl(void* data) {
  auto* call = static_cast<LibtusCall*>(data);
  try {
    call->body();
  } catch (...) {
    call->error = std::current_exception();
  }
  return nullptr;
}

}  // namespace
#endif
%}

%include <std_string.i>
%include <stdint.i>

// A string's bytes, as they are, without a copy. Binary-safe in Ruby; a language whose
// strings are text (Python 3) needs a bytes typemap here instead.
%apply (char *STRING, size_t LENGTH) { (const char* data, size_t size) };

#ifdef SWIGRUBY
// rb_raise unwinds with longjmp, which C++ destructors don't survive, so the message is
// copied out and the exception left behind before anything is raised.
%define LIBTUS_RAISE(CALL)
  int libtus_errno = 0;
  VALUE libtus_class = Qnil;
  char libtus_message[512] = "";
  try {
    CALL
  } catch (const tus::SystemError& e) {
    libtus_errno = e.code();
    std::snprintf(libtus_message, sizeof libtus_message, "%s", e.what());
  } catch (const tus::ClosedError& e) {
    libtus_class = rb_eIOError;
    std::snprintf(libtus_message, sizeof libtus_message, "%s", e.what());
  } catch (const std::invalid_argument& e) {
    libtus_class = rb_eArgError;
    std::snprintf(libtus_message, sizeof libtus_message, "%s", e.what());
  } catch (const std::logic_error& e) {
    libtus_class = rb_eIOError;
    std::snprintf(libtus_message, sizeof libtus_message, "%s", e.what());
  } catch (const std::exception& e) {
    libtus_class = rb_eRuntimeError;
    std::snprintf(libtus_message, sizeof libtus_message, "%s", e.what());
  }
  if (libtus_errno) rb_syserr_fail(libtus_errno, libtus_message);
  if (!NIL_P(libtus_class)) rb_raise(libtus_class, "%s", libtus_message);
%enddef

%define LIBTUS_WITHOUT_GVL(METHOD)
%exception METHOD {
  LIBTUS_RAISE({
    LibtusCall libtus_call;
    libtus_call.body = [&]() { $action };
    rb_thread_call_without_gvl(libtus_run_without_gvl, &libtus_call, nullptr, nullptr);
    if (libtus_call.error) std::rethrow_exception(libtus_call.error);
  })
}
%enddef

LIBTUS_WITHOUT_GVL(tus::Patch::write)
LIBTUS_WITHOUT_GVL(tus::Patch::finish)
LIBTUS_WITHOUT_GVL(tus::Patch::Patch)
LIBTUS_WITHOUT_GVL(tus::Server::handle)
LIBTUS_WITHOUT_GVL(tus::Server::purge_expired)
LIBTUS_WITHOUT_GVL(tus::Digest::update)

%exception {
  LIBTUS_RAISE($action)
}

// Ruby spelling.
%rename("accepted?") tus::Patch::accepted;
%rename("needs_completion?") tus::Response::needs_completion;
%rename("header?") tus::Request::has_header;
#else
// Other languages: C++ exceptions become the language's runtime errors. Map them more
// finely, and release the language's lock around Patch::write if it has one, as the Ruby
// section above does.
%include <exception.i>
%exception {
  try {
    $action
  } catch (const std::invalid_argument& e) {
    SWIG_exception(SWIG_ValueError, e.what());
  } catch (const std::exception& e) {
    SWIG_exception(SWIG_RuntimeError, e.what());
  }
}
#endif

// libtus's own business.
%ignore tus::Response::set_status;
%ignore tus::Response::set_header;
%ignore tus::Response::set_error;
%ignore tus::Response::set_completion;
%ignore tus::Response::set_completed_as;
%ignore tus::Digest::kBlockSize;

%include "tus/digest.hpp"
%include "tus/server.hpp"
