# Builds the Ruby extension libtus/libtus: SWIG's wrapper for swig/libtus.i and the C++
# library itself (cpp/src), linked into one shared object.
#
# Needs a C++17 compiler. Needs SWIG 4 too, unless the wrapper was generated ahead of time
# (`rake swig`, which a packaged gem ships) -- point $SWIG at it if it isn't on PATH.
require "mkmf"

root = File.expand_path("../..", __dir__)
cpp_src = File.join(root, "cpp/src")
cpp_include = File.join(root, "cpp/include")
wrapper = "libtus_wrap.cxx"

unless File.exist?(File.join(__dir__, wrapper))
  swig = ENV.fetch("SWIG", "swig")
  abort "SWIG 4 is needed to build libtus: install swig, or set $SWIG" unless find_executable(swig)

  system(swig, "-c++", "-ruby", "-I#{cpp_include}", "-o", wrapper, File.join(root, "swig/libtus.i"), exception: true)
end

$INCFLAGS << " -I#{cpp_include} -I#{cpp_src}"
$CXXFLAGS << " -std=c++17 -O2 -Wall -Wno-unused-parameter -Wno-maybe-uninitialized -fvisibility=hidden"

# SWIG's wrapper declares Init_libtus without a visibility attribute.
$defs << "-DSWIGEXPORT=__attribute__\\(\\(visibility\\(\\\"default\\\"\\)\\)\\)"

abort "ruby/thread.h is required" unless have_header("ruby/thread.h")

$srcs = [ wrapper, *Dir[File.join(cpp_src, "*.cpp")].map { |path| File.basename(path) } ]
$VPATH << cpp_src

create_makefile("libtus/libtus")
