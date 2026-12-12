require "minitest/autorun"
require "openssl"
require "tmpdir"
require "libtus"

# The Ruby binding, without Rails: what SWIG generates from swig/libtus.i. The protocol
# itself is tested in C++ (cpp/tests); this is about what crosses into Ruby.
class LibtusTest < Minitest::Test
  def setup
    @root = Dir.mktmpdir
    config = Libtus::Config.new
    config.storage_path = @root
    config.base_path = "/files"
    config.max_size = 10 * 1024 * 1024
    @server = Libtus::Server.new(config)
  end

  def teardown
    FileUtils.rm_rf @root
  end

  def test_digests_agree_with_openssl
    %w[ md5 sha1 sha256 ].product([ 0, 1, 55, 56, 64, 65, 1000, 70_000 ]).each do |algorithm, size|
      data = Random.bytes(size)
      digest = Libtus::Digest.new(algorithm)
      digest.update data

      assert_equal OpenSSL::Digest.base64digest(algorithm, data), digest.base64digest, "#{algorithm} of #{size} bytes"
    end
  end

  def test_a_digest_saved_part_way_through_carries_on
    data = Random.bytes(100_000)
    digest = Libtus::Digest.new("md5")

    data.bytes.each_slice(7_919).map { |bytes| bytes.pack("C*") }.each do |piece|
      digest = Libtus::Digest.restore(digest.state)
      digest.update piece
    end

    assert_equal OpenSSL::Digest::MD5.base64digest(data), digest.base64digest
    assert_equal data.bytesize, digest.byte_count
  end

  def test_cpp_exceptions_become_ruby_ones
    assert_raises(ArgumentError) { Libtus::Digest.new("crc32") }
    assert_raises(ArgumentError) { Libtus::Digest.restore("nonsense") }
  end

  def test_an_upload_from_creation_to_completion
    created = @server.handle(request("POST", "Upload-Length" => "11",
      "Upload-Metadata" => "filename #{[ "café.txt" ].pack("m0")}"))
    assert_equal 201, created.status
    id = created.header("Location").delete_prefix("/files/")

    first = patch(id, 0, "hello")
    assert_equal 204, first.status
    assert_equal "5", first.header("Upload-Offset")
    refute first.needs_completion?

    patch = Libtus::Patch.new(@server, request("PATCH", id, "Upload-Offset" => "5",
      "Content-Type" => "application/offset+octet-stream"))
    assert patch.accepted?
    patch.write " world"
    last = patch.finish

    assert last.needs_completion?
    assert_equal "café.txt", last.filename.force_encoding(Encoding::UTF_8)
    assert_equal OpenSSL::Digest::MD5.base64digest("hello world"), last.md5
    assert_equal "hello world", File.binread(last.data_path)

    patch.complete "blob-1"
    patch.close

    assert_equal "blob-1", @server.handle(request("HEAD", id)).completed_as
  end

  def test_headers_come_back_in_order
    response = @server.handle(Libtus::Request.new("OPTIONS"))
    headers = response.header_count.times.map { |index| response.header_name(index) }

    assert_equal %w[ Tus-Resumable Tus-Version Tus-Extension Tus-Checksum-Algorithm Tus-Max-Size ], headers
  end

  def test_a_body_with_any_bytes_survives_the_crossing
    data = (0..255).map(&:chr).join.b * 64
    id = @server.handle(request("POST", "Upload-Length" => data.bytesize.to_s)).header("Location").delete_prefix("/files/")

    assert patch(id, 0, data).needs_completion?
    assert_equal data, File.binread(File.join(@root, id[0, 2], id[2, 2], id))
  end

  def test_other_threads_run_while_a_chunk_is_written
    data = Random.bytes(8 * 1024 * 1024)
    id = @server.handle(request("POST", "Upload-Length" => data.bytesize.to_s)).header("Location").delete_prefix("/files/")

    ticks = 0
    ticker = Thread.new { loop { ticks += 1; Thread.pass } }
    patch(id, 0, data)
    ticker.kill

    assert_operator ticks, :>, 0
  end

  private
    def request(method, token = "", headers = {})
      headers, token = token, "" if token.is_a?(Hash)

      Libtus::Request.new(method, token).tap do |request|
        request.set_header "Tus-Resumable", "1.0.0"
        headers.each { |name, value| request.set_header name, value }
      end
    end

    def patch(id, offset, body)
      patch = Libtus::Patch.new(@server, request("PATCH", id, "Upload-Offset" => offset.to_s,
        "Content-Type" => "application/offset+octet-stream"))
      patch.write body if patch.accepted?
      patch.finish
    ensure
      patch&.close
    end
end
