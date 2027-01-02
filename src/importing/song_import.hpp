#pragma once

#include "audio/loading/stem_loader.hpp"
#include "songs/artwork/song_artwork.hpp"
#include "songs/timing/song_timing.hpp"

#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace playset {

struct ImportedSong {
  std::filesystem::path source_file;
  PreparedSong audio;
  SongTiming timing;
  std::vector<std::string> warnings;
  std::optional<SongArtwork> artwork;
};

[[nodiscard]] ImportedSong import_song(const std::filesystem::path &file);

} // namespace playset
