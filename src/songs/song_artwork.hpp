#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

namespace playset {

inline constexpr std::size_t maximum_artwork_png_bytes = 512 * 1024;
inline constexpr std::uint32_t maximum_artwork_pixels = 256;

struct SongArtwork {
  std::vector<std::uint8_t> png;
  std::uint32_t width;
  std::uint32_t height;
};

void validate_song_artwork(const SongArtwork &artwork);

} // namespace playset
