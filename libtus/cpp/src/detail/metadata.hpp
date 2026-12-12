// The Upload-Metadata header: comma separated pairs of a key and its Base64 encoded value.
//
//   Upload-Metadata: filename aG9saWRheS5tcDQ=,filetype dmlkZW8vbXA0
//
// Values are decoded, stripped of anything that has no business being in a filename or a
// response header, and re-encoded before they are echoed back, so a value can't smuggle a
// header of its own.
#pragma once

#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace tus {

// In the order the client sent them. A key sent twice keeps its last value.
using Metadata = std::vector<std::pair<std::string, std::string>>;

constexpr std::size_t kMaxMetadataValueLength = 1024;

// nullopt, with why in error, for a header that isn't valid.
std::optional<Metadata> decode_metadata(std::string_view header, std::string& error);
std::string encode_metadata(const Metadata& metadata);

// Valid UTF-8 (anything that isn't becomes U+FFFD), no control characters, no surrounding
// whitespace, and at most kMaxMetadataValueLength bytes, cut between characters.
std::string sanitize_metadata_value(std::string_view value);

void set_metadata(Metadata& metadata, const std::string& key, const std::string& value);

// The first of keys with a value that isn't empty, or empty.
std::string first_metadata_value(const Metadata& metadata, std::initializer_list<std::string_view> keys);

}  // namespace tus
