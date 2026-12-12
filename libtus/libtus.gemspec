require_relative "lib/libtus/version"

Gem::Specification.new do |spec|
  spec.name = "libtus"
  spec.version = Libtus::VERSION
  spec.summary = "A tus resumable upload server in C++, for Ruby -- with optional Active Storage integration"
  spec.description = <<~TEXT
    libtus implements the tus 1.0.0 resumable upload protocol (creation, expiration,
    checksum and termination extensions) in dependency-free C++17. This gem binds it to Ruby
    with SWIG, and optionally serves it from Rails, turning finished uploads into Active
    Storage blobs.
  TEXT
  spec.authors = [ "Akilesh" ]
  spec.homepage = "https://tus.io"
  spec.license = "MIT"
  spec.required_ruby_version = ">= 3.3"

  spec.files = Dir["{app,config,lib}/**/*.rb", "cpp/CMakeLists.txt", "cpp/{include,src}/**/*.{hpp,cpp}",
    "swig/*.i", "ext/**/*.{rb,cxx}", "README.md"]
  spec.require_paths = [ "lib" ]
  spec.extensions = [ "ext/libtus/extconf.rb" ]

  # Only for require "libtus/active_storage".
  spec.add_development_dependency "activestorage", ">= 7.1"
  spec.add_development_dependency "minitest", ">= 5"
  spec.add_development_dependency "rake", ">= 13"
end
