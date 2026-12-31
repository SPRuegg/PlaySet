#include "song_configuration_validation.hpp"

#include <nlohmann/json.hpp>

#include <cstdint>
#include <stdexcept>
#include <string_view>

namespace playset::detail {
namespace {

bool whitespace(std::uint32_t codepoint) {
  return codepoint == 0x20 || codepoint == 0x85 || codepoint == 0xa0 || codepoint == 0x1680 ||
      (codepoint >= 0x2000 && codepoint <= 0x200a) || codepoint == 0x2028 || codepoint == 0x2029 ||
      codepoint == 0x202f || codepoint == 0x205f || codepoint == 0x3000;
}

void validate_text(const std::optional<std::string> &value, std::size_t maximum, std::string_view field) {
  if (!value) return;
  if (value->size() > maximum)
    throw std::invalid_argument(std::string(field) + " exceeds the " + std::to_string(maximum) + "-byte limit.");
  try {
    (void)nlohmann::json(*value).dump();
  } catch (const nlohmann::json::type_error &) {
    throw std::invalid_argument(std::string(field) + " must use valid UTF-8.");
  }

  bool nonblank = false;
  // JSON has validated UTF-8; decode its code points to check controls and whitespace.
  for (std::size_t i = 0; i < value->size();) {
    const auto first = static_cast<unsigned char>((*value)[i++]);
    std::uint32_t codepoint = first;
    unsigned remaining = 0;
    if (first >= 0xf0) { codepoint &= 0x07; remaining = 3; }
    else if (first >= 0xe0) { codepoint &= 0x0f; remaining = 2; }
    else if (first >= 0xc0) { codepoint &= 0x1f; remaining = 1; }
    for (unsigned byte = 0; byte < remaining; ++byte)
      codepoint = (codepoint << 6) | (static_cast<unsigned char>((*value)[i++]) & 0x3f);
    if (codepoint < 0x20 || (codepoint >= 0x7f && codepoint <= 0x9f) ||
        codepoint == 0x2028 || codepoint == 0x2029)
      throw std::invalid_argument(std::string(field) + " must be a single line without control characters.");
    nonblank = nonblank || !whitespace(codepoint);
  }
  if (!nonblank) throw std::invalid_argument(std::string(field) + " must not be blank.");
}

} // namespace

void validate_song_metadata(const std::optional<std::string> &name, const std::optional<std::string> &key) {
  validate_text(name, maximum_song_name_bytes, "Song name");
  validate_text(key, maximum_song_key_bytes, "Musical key");
}

} // namespace playset::detail
