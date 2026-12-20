#pragma once

#include "songs/song_artwork.hpp"

#include <cstddef>
#include <filesystem>
#include <optional>

namespace playset {

inline constexpr std::size_t maximum_artwork_file_bytes = 8 * 1024 * 1024;
inline constexpr std::size_t maximum_artwork_png_bytes = 512 * 1024;
inline constexpr std::size_t maximum_artwork_source_pixels = 64 * 1024 * 1024;
inline constexpr std::uint32_t maximum_artwork_pixels = 256;

[[nodiscard]] std::optional<SongArtwork> load_song_artwork(const std::filesystem::path &folder);

} // namespace playset
