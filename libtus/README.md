# libtus

A [tus](https://tus.io) 1.0.0 resumable upload server, written once in C++ and usable from
any language [SWIG](https://www.swig.org) speaks. Ruby comes first, as a gem, with optional
Active Storage integration.

Supported: the core protocol and the **creation**, **expiration**, **checksum** (`sha1`,
`sha256`, `md5`) and **termination** extensions.

```
cpp/            the library: C++17 + POSIX, no other dependencies
  include/tus/  public API: tus.hpp, server.hpp, digest.hpp, error.hpp
  src/          implementation (src/detail/ is private)
  tests/        C++ tests
swig/libtus.i   the one interface every language binding is generated from
ext/, lib/      the Ruby gem (binding + optional Rails engine)
app/, config/   the Rails engine's controller and routes
bindings/       other languages, as they come
```

## The C++ library

libtus speaks the protocol and nothing else: it never opens a socket. The host turns
each HTTP request into a `tus::Request` and writes back the status and headers of the
`tus::Response` it gets.

```cpp
#include <tus/tus.hpp>

tus::Config config;
config.storage_path = "/var/lib/uploads";
config.base_path = "/files";          // uploads live at /files/<id>
config.max_size = 5LL << 30;          // 0: no limit
config.expire_in = 86400;             // seconds; 0: never

tus::Server server(config);

// OPTIONS, POST, HEAD, DELETE
tus::Response response = server.handle(request);

// PATCH: the body is streamed in, never held whole
tus::Patch patch(server, request);
if (patch.accepted()) while (read(buffer)) patch.write(buffer.data(), buffer.size());
tus::Response response = patch.finish();

// Once every byte is in, do something with the file -- then say what it became
if (response.needs_completion()) {
  store(response.data_path(), response.filename(), response.content_type(), response.md5());
  patch.complete("whatever-you-call-it-now");   // echoed back in completed_as()
}
patch.close();

server.purge_expired();   // run now and then
```

The MD5 of every upload is kept running across requests, so finishing one never
re-reads the file. Uploads are staged as plain files with `flock()` locks, safe across
threads and processes.

```sh
cmake -S cpp -B build && cmake --build build && ctest --test-dir build
```

## Ruby

```ruby
gem "libtus"                                       # the binding
gem "libtus", require: "libtus/active_storage"     # ...and the Rails engine
```

Building needs a C++17 compiler, plus SWIG 4 unless the gem ships a pre-generated wrapper
(`rake swig`). Working in this repo: `rake compile`, `rake test`.

### Plain Ruby

```ruby
config = Libtus::Config.new
config.storage_path = "/var/lib/uploads"
server = Libtus::Server.new(config)

request = Libtus::Request.new("POST")
request.set_header "Tus-Resumable", "1.0.0"
request.set_header "Upload-Length", "11"
response = server.handle(request)
response.status              # => 201
response.header("Location")  # => "/files/abc..."
```

C++ exceptions arrive as Ruby ones (`Errno::*`, `ArgumentError`, `IOError`), and the calls
that move bytes release the GVL.

### Rails and Active Storage

With `require: "libtus/active_storage"` the app gets a tus endpoint at
`/rails/active_storage/tus`, beside Active Storage's direct uploads. A finished upload
becomes an `ActiveStorage::Blob` -- moved into place on the Disk service, not copied --
and its signed ID comes back in the `Active-Storage-Signed-Id` header, usable anywhere a
direct upload's is.

```ruby
# config/initializers/libtus.rb -- all optional
ActiveStorage::Tus.max_size = 5.gigabytes
ActiveStorage::Tus.expire_in = 1.day                         # nil: never
ActiveStorage::Tus.storage_path = Rails.root.join("storage/tus")

# config/recurring.yml, or any scheduler
ActiveStorage::Tus.purge_expired
```

Creating an upload keeps Rails' CSRF protection; the requests after it are authorized by
the upload's unguessable URL.

## Another language

Everything a binding needs is in `swig/libtus.i`. Generate a wrapper, compile it together
with `cpp/src/*.cpp`, and add the language's idioms on top:

```sh
swig -c++ -python -Icpp/include -o libtus_wrap.cxx swig/libtus.i
```

The Ruby-specific parts sit under `#ifdef SWIGRUBY`: finer exception mapping
(`LIBTUS_RAISE`) and releasing the GVL around byte-heavy calls (`LIBTUS_WITHOUT_GVL`).
Other languages get a generic mapping -- `std::invalid_argument` to a value error,
anything else to a runtime error -- and may want their own equivalents. The Python
wrapper builds and runs from this file as it is; before chunks can be written from
Python it needs a `bytes` typemap for `Patch::write(const char* data, size_t size)`. Put
each binding in `bindings/<language>/`.
