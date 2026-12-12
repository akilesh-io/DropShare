# Resumable uploads for Active Storage, over the tus protocol (https://tus.io).
#
# A direct upload sends a whole file in one request, so a connection that drops at 90%
# starts again at 0%. With tus a client creates an upload (POST), sends it a chunk at a time
# (PATCH), and asks how many bytes are held whenever it needs to pick up again (HEAD). When
# the last byte lands the file becomes an ActiveStorage::Blob, and its signed ID comes back
# in the Active-Storage-Signed-Id header -- the same signed ID a direct upload gives, usable
# wherever that one is.
#
# The protocol is libtus, in C++. This only feeds it Rack requests and hands what it
# finishes to Active Storage. Served at /rails/active_storage/tus by
# ActiveStorage::TusUploadsController.
#
#   # Gemfile
#   gem "libtus", require: "libtus/active_storage"
#
#   # config/initializers/libtus.rb -- all optional
#   ActiveStorage::Tus.max_size = 5.gigabytes
#   ActiveStorage::Tus.expire_in = 1.day
#   ActiveStorage::Tus.storage_path = Rails.root.join("storage/tus")
#
#   # config/recurring.yml
#   ActiveStorage::Tus.purge_expired
module ActiveStorage
  module Tus
    SIGNED_ID_HEADER = "Active-Storage-Signed-Id"

    # The headers libtus reads. Nothing else of a request reaches it.
    REQUEST_HEADERS = %w[ Tus-Resumable Upload-Length Upload-Offset Upload-Metadata Upload-Checksum Content-Type ].freeze

    BUFFER_SIZE = 5 * 1024 * 1024

    # Where uploads are staged while in flight. Keep it on the same volume as the Disk
    # service's root, so a finished upload is moved into place rather than copied.
    mattr_accessor :storage_path

    # The largest upload accepted, in bytes. nil for no limit.
    mattr_accessor :max_size

    # How long an upload can sit untouched before it expires and Tus.purge_expired sweeps it
    # up. nil for never.
    mattr_accessor :expire_in, default: 1.day

    class << self
      def server
        config = Libtus::Config.new
        config.storage_path = storage_path.to_s
        config.base_path = "#{ActiveStorage.routes_prefix}/tus"
        config.max_size = max_size.to_i
        config.expire_in = expire_in.to_i
        Libtus::Server.new(config)
      end

      # Answers a Rack request for a tus endpoint. Returns [ status, headers ].
      def call(request, token: nil)
        native = native_request(request, token)

        if native.method == "PATCH"
          patch native, request.body
        else
          response = server.handle(native)
          blob = complete(response) { |completed_as| server.complete(response.upload_id, completed_as) }
          respond_with response, blob
        end
      end

      # Sweeps up the uploads nobody came back to finish, and returns how many went.
      def purge_expired
        server.purge_expired
      end

      private
        def native_request(request, token)
          method = request.head? ? "HEAD" : request.request_method
          Libtus::Request.new(method, token.to_s).tap do |native|
            REQUEST_HEADERS.each do |name|
              value = request.headers[name]
              native.set_header(name, value) unless value.nil?
            end
          end
        end

        # The body is read here and written in C++, a buffer at a time; the upload is locked
        # from the first byte until the blob is made.
        def patch(native, body)
          patch = Libtus::Patch.new(server, native)

          begin
            each_chunk(body) { |chunk| patch.write(chunk) } if patch.accepted?

            response = patch.finish
            blob = complete(response) { |completed_as| patch.complete(completed_as) }
            respond_with response, blob
          ensure
            patch.close
          end
        end

        # Makes a blob of an upload that holds every byte, and tells libtus so -- which is
        # what every later request about the upload answers with. Returns the blob.
        def complete(response)
          return unless response.needs_completion?

          Completion.new(response).blob.tap { |blob| yield blob.id.to_s }
        end

        def respond_with(response, blob = nil)
          headers = response.header_count.times.to_h { |index| [ response.header_name(index), response.header_value(index) ] }

          blob ||= ActiveStorage::Blob.find_by(id: response.completed_as) if response.completed_as.present?
          headers[SIGNED_ID_HEADER] = blob.signed_id if blob

          if response.error.present?
            ActiveStorage.logger&.info "[tus] #{response.status}: #{response.error.force_encoding(Encoding::UTF_8).scrub}"
          end

          [ response.status, headers ]
        end

        # Stops at the first failed read: a connection that drops mid-chunk still leaves
        # behind the bytes that did arrive, which is the entire point of the protocol.
        def each_chunk(io)
          buffer = "".b

          while (chunk = read_chunk(io, buffer))
            yield chunk
          end
        end

        def read_chunk(io, buffer)
          io&.read BUFFER_SIZE, buffer
        rescue IOError, SystemCallError
          nil
        end
    end
  end
end
