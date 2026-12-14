#pragma once

#include "audio/loading/stem_loader.hpp"
#include "songs/song_timing.hpp"

#include <filesystem>
#include <string>
#include <vector>

namespace playset {

struct ImportedSong {
  std::filesystem::path source_file;
  PreparedSong audio;
  SongTiming timing;
  std::vector<std::string> warnings;
};

[[nodiscard]] ImportedSong import_song(const std::filesystem::path &file);

} // namespace playset
