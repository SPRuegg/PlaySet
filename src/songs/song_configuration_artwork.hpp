#pragma once

#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace playset::detail {

[[nodiscard]] std::string encode_artwork_png(std::span<const std::uint8_t> bytes);
[[nodiscard]] std::vector<std::uint8_t> decode_artwork_png(std::string_view text);

} // namespace playset::detail
