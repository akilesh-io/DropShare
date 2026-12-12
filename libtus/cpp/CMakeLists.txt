# libtus, standalone: a static library and its tests.
#
#   cmake -S gems/active_storage_tus/cpp -B build/libtus && cmake --build build/libtus && ctest --test-dir build/libtus
#
# The Ruby gem doesn't use this: its extconf.rb compiles the same sources into the SWIG
# extension. Any other host can link libtus.a and include tus/tus.hpp.
cmake_minimum_required(VERSION 3.16)
project(libtus LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)

file(GLOB LIBTUS_SOURCES CONFIGURE_DEPENDS src/*.cpp)
add_library(tus STATIC ${LIBTUS_SOURCES})
target_include_directories(tus PUBLIC include PRIVATE src)
target_compile_options(tus PRIVATE -Wall -Wextra -Wpedantic)

include(CTest)
if(BUILD_TESTING)
  add_executable(tus_test tests/tus_test.cpp)
  target_link_libraries(tus_test PRIVATE tus)
  target_include_directories(tus_test PRIVATE src)
  target_compile_options(tus_test PRIVATE -Wall -Wextra)
  add_test(NAME tus_test COMMAND tus_test)
endif()

install(TARGETS tus ARCHIVE DESTINATION lib)
install(DIRECTORY include/tus DESTINATION include)
