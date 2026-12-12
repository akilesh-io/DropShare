#include "detail/metadata.hpp"

#include <cstdint>

#include "detail/text.hpp"

namespace tus {

namespace {

bool valid_key(std::string_view key) {
  if (key.empty()) return false;
  for (char c : key) {
    bool ok = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_' || c == '.' || c == '-';
    if (!ok) return false;
  }
  return true;
}

bool blank(char c) { return c == ' ' || c == '\t' || c == '\n' || c == '\v' || c == '\f' || c == '\r'; }

// The length of the valid UTF-8 sequence starting at text[i], or 0 if there isn't one.
std::size_t utf8_sequence(std::string_view text, std::size_t i, std::uint32_t& codepoint) {
  auto byte = [&](std::size_t k) { return static_cast<std::uint8_t>(text[k]); };
  std::uint8_t lead = byte(i);

  std::size_t length;
  std::uint32_t min;
  if (lead < 0x80) {
    codepoint = lead;
    return 1;
  } else if ((lead & 0xe0) == 0xc0) {
    length = 2, min = 0x80, codepoint = lead & 0x1f;
  } else if ((lead & 0xf0) == 0xe0) {
    length = 3, min = 0x800, codepoint = lead & 0x0f;
  } else if ((lead & 0xf8) == 0xf0) {
    length = 4, min = 0x10000, codepoint = lead & 0x07;
  } else {
    return 0;
  }

  if (i + length > text.size()) return 0;
  for (std::size_t k = 1; k < length; k++) {
    if ((byte(i + k) & 0xc0) != 0x80) return 0;
    codepoint = codepoint << 6 | (byte(i + k) & 0x3f);
  }

  if (codepoint < min || codepoint > 0x10ffff || (codepoint >= 0xd800 && codepoint <= 0xdfff)) return 0;
  return length;
}

}  // namespace

std::string sanitize_metadata_value(std::string_view value) {
  // Scrub, and drop control characters (Unicode's Cc: U+0000-001F and U+007F-009F).
  std::string clean;
  clean.reserve(value.size());

  for (std::size_t i = 0; i < value.size();) {
    std::uint32_t codepoint;
    std::size_t length = utf8_sequence(value, i, codepoint);

    if (length == 0) {
      clean += "\xef\xbf\xbd";
      i++;
      continue;
    }

    bool control = codepoint < 0x20 || (codepoint >= 0x7f && codepoint <= 0x9f);
    if (!control) clean.append(value.substr(i, length));
    i += length;
  }

  std::size_t start = 0, end = clean.size();
  while (start < end && blank(clean[start])) start++;
  while (end > start && blank(clean[end - 1])) end--;
  clean = clean.substr(start, end - start);

  if (clean.size() > kMaxMetadataValueLength) {
    std::size_t cut = kMaxMetadataValueLength;
    while (cut > 0 && (static_cast<std::uint8_t>(clean[cut]) & 0xc0) == 0x80) cut--;
    clean.resize(cut);
  }

  return clean;
}

void set_metadata(Metadata& metadata, const std::string& key, const std::string& value) {
  for (auto& pair : metadata) {
    if (pair.first == key) {
      pair.second = value;
      return;
    }
  }
  metadata.emplace_back(key, value);
}

std::optional<Metadata> decode_metadata(std::string_view header, std::string& error) {
  Metadata metadata;
  if (trim(header).empty()) return metadata;

  std::size_t start = 0;
  for (;;) {
    std::size_t comma = header.find(',', start);
    std::string_view pair = trim(header.substr(start, comma == std::string_view::npos ? std::string_view::npos : comma - start));

    std::size_t space = 0;
    while (space < pair.size() && !blank(pair[space])) space++;
    std::string_view key = pair.substr(0, space);
    std::string_view encoded = trim(pair.substr(space));

    if (!valid_key(key)) {
      error = "Invalid Upload-Metadata key \"" + std::string(key) + "\"";
      return std::nullopt;
    }

    auto decoded = base64_decode(encoded);
    if (!decoded) {
      error = "Invalid Base64 in Upload-Metadata";
      return std::nullopt;
    }
    set_metadata(metadata, std::string(key), sanitize_metadata_value(*decoded));

    if (comma == std::string_view::npos) break;
    start = comma + 1;
  }

  return metadata;
}

std::string encode_metadata(const Metadata& metadata) {
  std::string header;
  for (const auto& [key, value] : metadata) {
    if (!header.empty()) header += ',';
    header += key;
    if (!value.empty()) header += ' ' + base64_encode(value);
  }
  return header;
}

std::string first_metadata_value(const Metadata& metadata, std::initializer_list<std::string_view> keys) {
  for (std::string_view key : keys) {
    for (const auto& pair : metadata) {
      if (pair.first == key && !pair.second.empty()) return pair.second;
    }
  }
  return "";
}

}  // namespace tus
