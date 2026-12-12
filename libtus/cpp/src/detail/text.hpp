// Small string helpers the protocol needs: Base64, header parsing, HTTP dates, IDs.
#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace tus {

std::string base64_encode(std::string_view bytes);

// Strict, as Ruby's Base64.strict_decode64: no whitespace, padding required.
std::optional<std::string> base64_decode(std::string_view text);

std::string lowercase(std::string_view text);

// Leading and trailing ASCII whitespace and NULs dropped.
std::string_view trim(std::string_view text);

// A non-negative decimal integer and nothing else, or nullopt.
std::optional<std::int64_t> parse_count(std::string_view text);

// RFC 7231's IMF-fixdate, always in English whatever the locale.
std::string http_date(std::int64_t unix_seconds);

// length characters of [a-z0-9], from the kernel's random number generator.
std::string random_id(std::size_t length);

// Compares without leaking where two strings first differ.
bool secure_equal(std::string_view a, std::string_view b);

}  // namespace tus
