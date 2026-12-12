require "fileutils"

module ActiveStorage
  module Tus
    # Turns an upload libtus holds every byte of into an ActiveStorage::Blob.
    class Completion
      def initialize(response)
        @path = response.data_path
        @filename = utf8(response.filename)
        @content_type = utf8(response.content_type).presence
        @byte_size = response.length
        @checksum = response.md5
      end

      def blob
        @blob ||= movable? ? move_into_storage : upload_into_storage
      end

      private
        def movable?
          ActiveStorage::Blob.service.is_a?(ActiveStorage::Service::DiskService)
        end

        # The Disk service keeps its files on the volume the upload was staged on, so the file
        # is moved into the blob's place rather than streamed into it: a rename, instead of a
        # read and a write whose cost grows with the file. The checksum was kept running as
        # the chunks arrived, so the file isn't read again for it either.
        def move_into_storage
          blob = ActiveStorage::Blob.create_before_direct_upload!(
            filename: @filename, byte_size: @byte_size, checksum: @checksum, content_type: @content_type)

          destination = blob.service.path_for(blob.key)
          FileUtils.mkdir_p File.dirname(destination)
          FileUtils.mv @path, destination

          # Sniffing the first bytes only works once the file is in place, and is only wanted
          # when the client didn't say what the file is.
          @content_type ? blob.update!(identified: true) : blob.identify

          blob
        end

        # Every other service has to be handed the bytes.
        def upload_into_storage
          blob = File.open(@path, "rb") do |file|
            ActiveStorage::Blob.create_and_upload! io: file, filename: @filename, content_type: @content_type,
              identify: @content_type.nil?
          end

          FileUtils.rm_f @path
          blob
        end

        # libtus has already made these valid UTF-8; SWIG just hands them over as bytes.
        def utf8(string) = string.dup.force_encoding(Encoding::UTF_8)
    end
  end
end
