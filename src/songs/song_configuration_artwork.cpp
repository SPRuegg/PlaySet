#include "song_configuration_artwork.hpp"

#include "song_artwork.hpp"

#include <stdexcept>

namespace playset::detail {
namespace {
constexpr std::string_view alphabet = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";

unsigned digit(char value) {
  const auto position = alphabet.find(value);
  if (position == alphabet.npos)
    throw std::invalid_argument("Artwork data must use canonical Base64 encoding.");
  return static_cast<unsigned>(position);
}
}

std::string encode_artwork_png(std::span<const std::uint8_t> bytes) {
  if (bytes.empty() || bytes.size() > maximum_artwork_png_bytes)
    throw std::invalid_argument("Artwork PNG data must contain 1 through 524288 bytes.");
  std::string result;
  result.reserve(4 * ((bytes.size() + 2) / 3));
  for (std::size_t i = 0; i < bytes.size(); i += 3) {
    const unsigned value = (unsigned(bytes[i]) << 16) |
        (i + 1 < bytes.size() ? unsigned(bytes[i + 1]) << 8 : 0) |
        (i + 2 < bytes.size() ? unsigned(bytes[i + 2]) : 0);
    result.push_back(alphabet[(value >> 18) & 63]);
    result.push_back(alphabet[(value >> 12) & 63]);
    result.push_back(i + 1 < bytes.size() ? alphabet[(value >> 6) & 63] : '=');
    result.push_back(i + 2 < bytes.size() ? alphabet[value & 63] : '=');
  }
  return result;
}

std::vector<std::uint8_t> decode_artwork_png(std::string_view text) {
  if (text.empty() || text.size() % 4 || text.size() > 4 * ((maximum_artwork_png_bytes + 2) / 3))
    throw std::invalid_argument("Artwork Base64 data is empty, oversized, or incomplete.");
  std::vector<std::uint8_t> bytes;
  bytes.reserve(text.size() / 4 * 3);
  for (std::size_t i = 0; i < text.size(); i += 4) {
    const bool last = i + 4 == text.size();
    const auto a = digit(text[i]), b = digit(text[i + 1]);
    const auto c = last && text[i + 2] == '=' ? 0 : digit(text[i + 2]);
    const auto d = last && text[i + 3] == '=' ? 0 : digit(text[i + 3]);
    const unsigned value = (a << 18) | (b << 12) | (c << 6) | d;
    bytes.push_back(static_cast<std::uint8_t>(value >> 16));
    if (text[i + 2] != '=') bytes.push_back(static_cast<std::uint8_t>(value >> 8));
    if (text[i + 3] != '=') bytes.push_back(static_cast<std::uint8_t>(value));
  }
  if (bytes.size() > maximum_artwork_png_bytes || encode_artwork_png(bytes) != text)
    throw std::invalid_argument("Artwork data must use canonical Base64 encoding within the PNG size limit.");
  return bytes;
}

} // namespace playset::detail
