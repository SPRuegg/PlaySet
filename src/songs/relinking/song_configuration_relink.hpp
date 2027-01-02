#pragma once

#include "songs/configuration/song_configuration.hpp"

namespace playset {

// Verifies replacement sources and returns a copy with updated folder and filenames.
// Does not require the original sources, create playback, or write a configuration.
[[nodiscard]] SongConfiguration relink_song_configuration(
    const SongConfiguration &song, const std::filesystem::path &replacement_folder);

} // namespace playset
