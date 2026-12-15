#pragma once

#include <cstdint>
#include <vector>

namespace playset {

struct SongArtwork {
  std::vector<std::uint8_t> png;
  std::uint32_t width;
  std::uint32_t height;
};

} // namespace playset
