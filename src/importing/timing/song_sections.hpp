#pragma once

#include "songs/timing/song_timing.hpp"

#include <span>
#include <vector>

namespace playset {

[[nodiscard]] std::vector<SongSection> build_song_sections(
    std::span<const SongLocator> locators, double duration_seconds);

} // namespace playset
