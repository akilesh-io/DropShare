# libtus: a tus (https://tus.io) resumable upload server written in C++ (cpp/), bound to
# Ruby by SWIG (swig/libtus.i). This is the plain binding -- Libtus::Server, Patch, Request,
# Response, Config and Digest -- usable from any Ruby program or Rack app.
#
# For Rails, require "libtus/active_storage" instead: it serves the protocol at
# /rails/active_storage/tus and turns finished uploads into Active Storage blobs.
require_relative "libtus/version"

begin
  require_relative "libtus/libtus"
rescue LoadError => error
  raise LoadError, "#{error.message} -- the libtus extension isn't built. Run `rake compile` in #{File.expand_path("..", __dir__)}"
end

module Libtus
  class Digest
    def base64digest = [ digest ].pack("m0")
  end
end
