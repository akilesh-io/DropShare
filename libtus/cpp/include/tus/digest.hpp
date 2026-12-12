// MD5, SHA-1 and SHA-256, written out by hand rather than borrowed from OpenSSL for one
// reason: the state of a digest part-way through a file can be saved and picked up again.
//
// A tus upload arrives over many requests, often minutes or days apart. Keeping the MD5
// that Active Storage wants for the blob running across them -- saved with the upload's
// record after every chunk -- means the finished file never has to be read again to work it
// out. OpenSSL keeps its contexts opaque, so its state can't be written down.
//
//   tus::Digest md5("md5");                       // or "sha1", "sha256"
//   md5.update(data, size);
//   std::string saved = md5.state();              // later, perhaps in another process:
//   tus::Digest resumed = tus::Digest::restore(saved);
//   std::string raw = resumed.digest();           // 16, 20 or 32 raw bytes
//
// Digest holds no pointers and owns no resources: copying one copies the digest so far.
#pragma once

#include <stddef.h>
#include <stdint.h>

#include <cstdint>
#include <string>

namespace tus {

class Digest {
 public:
  static constexpr size_t kBlockSize = 64;

  // Throws std::invalid_argument for an algorithm it doesn't know.
  explicit Digest(const std::string& algorithm = "md5");

  // Picks up a digest from state(). Throws std::invalid_argument for anything state()
  // didn't write.
  static Digest restore(const std::string& state);

  void update(const char* data, size_t size);

  // The digest of everything so far, as raw bytes. The digest itself is left as it was, so
  // more can be added after.
  std::string digest() const;

  // A versioned, endian-independent snapshot, for restore().
  std::string state() const;

  std::string algorithm() const;
  uint64_t byte_count() const { return length_; }

 private:
  enum class Algorithm : std::uint8_t { md5 = 1, sha1 = 2, sha256 = 3 };

  explicit Digest(Algorithm algorithm);

  std::size_t word_count() const;
  void absorb(const std::uint8_t* data, std::size_t size);
  void compress(const std::uint8_t* block);
  void compress_md5(const std::uint8_t* block);
  void compress_sha1(const std::uint8_t* block);
  void compress_sha256(const std::uint8_t* block);

  Algorithm algorithm_;
  std::uint32_t h_[8];
  std::uint64_t length_;
  std::uint8_t buffer_[kBlockSize];
};

}  // namespace tus
