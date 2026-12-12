#include "tus/digest.hpp"

#include <cstring>
#include <stdexcept>

namespace tus {

namespace {

constexpr std::uint8_t kStateMagic = 'T';
constexpr std::uint8_t kStateVersion = 1;

inline std::uint32_t rotl(std::uint32_t x, int n) { return (x << n) | (x >> (32 - n)); }
inline std::uint32_t rotr(std::uint32_t x, int n) { return (x >> n) | (x << (32 - n)); }

inline std::uint32_t load_le32(const std::uint8_t* p) {
  return std::uint32_t(p[0]) | std::uint32_t(p[1]) << 8 | std::uint32_t(p[2]) << 16 |
         std::uint32_t(p[3]) << 24;
}

inline std::uint32_t load_be32(const std::uint8_t* p) {
  return std::uint32_t(p[0]) << 24 | std::uint32_t(p[1]) << 16 | std::uint32_t(p[2]) << 8 |
         std::uint32_t(p[3]);
}

inline void store_le32(std::uint8_t* p, std::uint32_t v) {
  for (int i = 0; i < 4; i++) p[i] = std::uint8_t(v >> (8 * i));
}

inline void store_be32(std::uint8_t* p, std::uint32_t v) {
  for (int i = 0; i < 4; i++) p[i] = std::uint8_t(v >> (24 - 8 * i));
}

inline void store_le64(std::uint8_t* p, std::uint64_t v) {
  for (int i = 0; i < 8; i++) p[i] = std::uint8_t(v >> (8 * i));
}

inline void store_be64(std::uint8_t* p, std::uint64_t v) {
  for (int i = 0; i < 8; i++) p[i] = std::uint8_t(v >> (56 - 8 * i));
}

inline std::uint64_t load_le64(const std::uint8_t* p) {
  std::uint64_t v = 0;
  for (int i = 0; i < 8; i++) v |= std::uint64_t(p[i]) << (8 * i);
  return v;
}

constexpr std::uint32_t kMd5K[64] = {
    0xd76aa478, 0xe8c7b756, 0x242070db, 0xc1bdceee, 0xf57c0faf, 0x4787c62a, 0xa8304613,
    0xfd469501, 0x698098d8, 0x8b44f7af, 0xffff5bb1, 0x895cd7be, 0x6b901122, 0xfd987193,
    0xa679438e, 0x49b40821, 0xf61e2562, 0xc040b340, 0x265e5a51, 0xe9b6c7aa, 0xd62f105d,
    0x02441453, 0xd8a1e681, 0xe7d3fbc8, 0x21e1cde6, 0xc33707d6, 0xf4d50d87, 0x455a14ed,
    0xa9e3e905, 0xfcefa3f8, 0x676f02d9, 0x8d2a4c8a, 0xfffa3942, 0x8771f681, 0x6d9d6122,
    0xfde5380c, 0xa4beea44, 0x4bdecfa9, 0xf6bb4b60, 0xbebfbc70, 0x289b7ec6, 0xeaa127fa,
    0xd4ef3085, 0x04881d05, 0xd9d4d039, 0xe6db99e5, 0x1fa27cf8, 0xc4ac5665, 0xf4292244,
    0x432aff97, 0xab9423a7, 0xfc93a039, 0x655b59c3, 0x8f0ccc92, 0xffeff47d, 0x85845dd1,
    0x6fa87e4f, 0xfe2ce6e0, 0xa3014314, 0x4e0811a1, 0xf7537e82, 0xbd3af235, 0x2ad7d2bb,
    0xeb86d391};

constexpr int kMd5S[64] = {7, 12, 17, 22, 7, 12, 17, 22, 7, 12, 17, 22, 7, 12, 17, 22,
                           5, 9,  14, 20, 5, 9,  14, 20, 5, 9,  14, 20, 5, 9,  14, 20,
                           4, 11, 16, 23, 4, 11, 16, 23, 4, 11, 16, 23, 4, 11, 16, 23,
                           6, 10, 15, 21, 6, 10, 15, 21, 6, 10, 15, 21, 6, 10, 15, 21};

constexpr std::uint32_t kSha256K[64] = {
    0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4,
    0xab1c5ed5, 0xd807aa98, 0x12835b01, 0x243185be, 0x550c7dc3, 0x72be5d74, 0x80deb1fe,
    0x9bdc06a7, 0xc19bf174, 0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc, 0x2de92c6f,
    0x4a7484aa, 0x5cb0a9dc, 0x76f988da, 0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7,
    0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967, 0x27b70a85, 0x2e1b2138, 0x4d2c6dfc,
    0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85, 0xa2bfe8a1, 0xa81a664b,
    0xc24b8b70, 0xc76c51a3, 0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070, 0x19a4c116,
    0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f, 0x682e6ff3,
    0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208, 0x90befffa, 0xa4506ceb, 0xbef9a3f7,
    0xc67178f2};

}  // namespace

Digest::Digest(const std::string& algorithm) : Digest(Algorithm::md5) {
  if (algorithm == "md5") return;
  if (algorithm == "sha1") {
    *this = Digest(Algorithm::sha1);
  } else if (algorithm == "sha256") {
    *this = Digest(Algorithm::sha256);
  } else {
    throw std::invalid_argument("Unsupported digest algorithm \"" + algorithm + "\"");
  }
}

std::string Digest::algorithm() const {
  switch (algorithm_) {
    case Algorithm::md5: return "md5";
    case Algorithm::sha1: return "sha1";
    case Algorithm::sha256: return "sha256";
  }
  return "unknown";
}

Digest::Digest(Algorithm algorithm) : algorithm_(algorithm), h_{}, length_(0), buffer_{} {
  switch (algorithm) {
    case Algorithm::md5: {
      const std::uint32_t init[] = {0x67452301, 0xefcdab89, 0x98badcfe, 0x10325476};
      std::memcpy(h_, init, sizeof init);
      break;
    }
    case Algorithm::sha1: {
      const std::uint32_t init[] = {0x67452301, 0xefcdab89, 0x98badcfe, 0x10325476, 0xc3d2e1f0};
      std::memcpy(h_, init, sizeof init);
      break;
    }
    case Algorithm::sha256: {
      const std::uint32_t init[] = {0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a,
                                    0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19};
      std::memcpy(h_, init, sizeof init);
      break;
    }
  }
}

std::size_t Digest::word_count() const {
  switch (algorithm_) {
    case Algorithm::md5: return 4;
    case Algorithm::sha1: return 5;
    case Algorithm::sha256: return 8;
  }
  return 0;
}

void Digest::update(const char* data, size_t size) {
  absorb(reinterpret_cast<const std::uint8_t*>(data), size);
}

void Digest::absorb(const std::uint8_t* data, std::size_t size) {
  std::size_t buffered = length_ % kBlockSize;
  length_ += size;

  if (buffered) {
    std::size_t take = kBlockSize - buffered;
    if (take > size) take = size;
    std::memcpy(buffer_ + buffered, data, take);
    data += take;
    size -= take;
    if (buffered + take < kBlockSize) return;
    compress(buffer_);
  }

  for (; size >= kBlockSize; data += kBlockSize, size -= kBlockSize) compress(data);

  if (size) std::memcpy(buffer_, data, size);
}

std::string Digest::digest() const {
  Digest copy = *this;
  const std::uint64_t bits = length_ * 8;

  std::uint8_t pad[kBlockSize * 2] = {0x80};
  std::size_t buffered = length_ % kBlockSize;
  std::size_t pad_size = (buffered < 56 ? 56 : 120) - buffered;

  if (algorithm_ == Algorithm::md5) {
    store_le64(pad + pad_size, bits);
  } else {
    store_be64(pad + pad_size, bits);
  }
  copy.absorb(pad, pad_size + 8);

  std::uint8_t out[32];
  for (std::size_t i = 0; i < word_count(); i++) {
    if (algorithm_ == Algorithm::md5) {
      store_le32(out + 4 * i, copy.h_[i]);
    } else {
      store_be32(out + 4 * i, copy.h_[i]);
    }
  }

  return std::string(reinterpret_cast<const char*>(out), word_count() * 4);
}

// magic, version, algorithm, byte count (LE64), chaining words (LE32 each), then whatever
// part of a block hasn't been compressed yet -- byte count % 64 bytes of it.
std::string Digest::state() const {
  std::uint8_t out[3 + 8 + 8 * 4 + kBlockSize];
  std::uint8_t* p = out;
  *p++ = kStateMagic;
  *p++ = kStateVersion;
  *p++ = static_cast<std::uint8_t>(algorithm_);
  store_le64(p, length_);
  p += 8;
  for (std::size_t i = 0; i < word_count(); i++, p += 4) store_le32(p, h_[i]);

  std::size_t buffered = length_ % kBlockSize;
  std::memcpy(p, buffer_, buffered);
  p += buffered;

  return std::string(reinterpret_cast<const char*>(out), static_cast<std::size_t>(p - out));
}

Digest Digest::restore(const std::string& state) {
  const auto* data = reinterpret_cast<const std::uint8_t*>(state.data());
  const std::size_t size = state.size();
  const std::invalid_argument invalid("Not a saved digest state");

  if (size < 3 || data[0] != kStateMagic || data[1] != kStateVersion) throw invalid;

  std::uint8_t algorithm = data[2];
  if (algorithm < 1 || algorithm > 3) throw invalid;

  Digest digest(static_cast<Algorithm>(algorithm));
  std::size_t words = digest.word_count();
  if (size < 3 + 8 + 4 * words) throw invalid;

  const std::uint8_t* p = data + 3;
  digest.length_ = load_le64(p);
  p += 8;
  for (std::size_t i = 0; i < words; i++, p += 4) digest.h_[i] = load_le32(p);

  std::size_t buffered = digest.length_ % kBlockSize;
  if (size != 3 + 8 + 4 * words + buffered) throw invalid;
  std::memcpy(digest.buffer_, p, buffered);

  return digest;
}

void Digest::compress(const std::uint8_t* block) {
  switch (algorithm_) {
    case Algorithm::md5: compress_md5(block); break;
    case Algorithm::sha1: compress_sha1(block); break;
    case Algorithm::sha256: compress_sha256(block); break;
  }
}

void Digest::compress_md5(const std::uint8_t* block) {
  std::uint32_t m[16];
  for (int i = 0; i < 16; i++) m[i] = load_le32(block + 4 * i);

  std::uint32_t a = h_[0], b = h_[1], c = h_[2], d = h_[3];

  for (int i = 0; i < 64; i++) {
    std::uint32_t f;
    int g;
    if (i < 16) {
      f = (b & c) | (~b & d);
      g = i;
    } else if (i < 32) {
      f = (d & b) | (~d & c);
      g = (5 * i + 1) % 16;
    } else if (i < 48) {
      f = b ^ c ^ d;
      g = (3 * i + 5) % 16;
    } else {
      f = c ^ (b | ~d);
      g = (7 * i) % 16;
    }

    f += a + kMd5K[i] + m[g];
    a = d;
    d = c;
    c = b;
    b += rotl(f, kMd5S[i]);
  }

  h_[0] += a;
  h_[1] += b;
  h_[2] += c;
  h_[3] += d;
}

void Digest::compress_sha1(const std::uint8_t* block) {
  std::uint32_t w[80];
  for (int i = 0; i < 16; i++) w[i] = load_be32(block + 4 * i);
  for (int i = 16; i < 80; i++) w[i] = rotl(w[i - 3] ^ w[i - 8] ^ w[i - 14] ^ w[i - 16], 1);

  std::uint32_t a = h_[0], b = h_[1], c = h_[2], d = h_[3], e = h_[4];

  for (int i = 0; i < 80; i++) {
    std::uint32_t f, k;
    if (i < 20) {
      f = (b & c) | (~b & d);
      k = 0x5a827999;
    } else if (i < 40) {
      f = b ^ c ^ d;
      k = 0x6ed9eba1;
    } else if (i < 60) {
      f = (b & c) | (b & d) | (c & d);
      k = 0x8f1bbcdc;
    } else {
      f = b ^ c ^ d;
      k = 0xca62c1d6;
    }

    std::uint32_t temp = rotl(a, 5) + f + e + k + w[i];
    e = d;
    d = c;
    c = rotl(b, 30);
    b = a;
    a = temp;
  }

  h_[0] += a;
  h_[1] += b;
  h_[2] += c;
  h_[3] += d;
  h_[4] += e;
}

void Digest::compress_sha256(const std::uint8_t* block) {
  std::uint32_t w[64];
  for (int i = 0; i < 16; i++) w[i] = load_be32(block + 4 * i);
  for (int i = 16; i < 64; i++) {
    std::uint32_t s0 = rotr(w[i - 15], 7) ^ rotr(w[i - 15], 18) ^ (w[i - 15] >> 3);
    std::uint32_t s1 = rotr(w[i - 2], 17) ^ rotr(w[i - 2], 19) ^ (w[i - 2] >> 10);
    w[i] = w[i - 16] + s0 + w[i - 7] + s1;
  }

  std::uint32_t a = h_[0], b = h_[1], c = h_[2], d = h_[3];
  std::uint32_t e = h_[4], f = h_[5], g = h_[6], h = h_[7];

  for (int i = 0; i < 64; i++) {
    std::uint32_t s1 = rotr(e, 6) ^ rotr(e, 11) ^ rotr(e, 25);
    std::uint32_t ch = (e & f) ^ (~e & g);
    std::uint32_t t1 = h + s1 + ch + kSha256K[i] + w[i];
    std::uint32_t s0 = rotr(a, 2) ^ rotr(a, 13) ^ rotr(a, 22);
    std::uint32_t maj = (a & b) ^ (a & c) ^ (b & c);
    std::uint32_t t2 = s0 + maj;

    h = g;
    g = f;
    f = e;
    e = d + t1;
    d = c;
    c = b;
    b = a;
    a = t1 + t2;
  }

  h_[0] += a;
  h_[1] += b;
  h_[2] += c;
  h_[3] += d;
  h_[4] += e;
  h_[5] += f;
  h_[6] += g;
  h_[7] += h;
}

}  // namespace tus
