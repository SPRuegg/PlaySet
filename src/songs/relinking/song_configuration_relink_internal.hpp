#pragma once

#include "songs/configuration/song_configuration.hpp"
#include "audio/loading/stem_loader.hpp"
#include "audio/fingerprinting/macos/fingerprint_source.hpp"

#include <vector>

namespace playset::detail {

struct RelinkedSongSources {
  SongConfiguration configuration;
  PreparedSong audio;
  std::vector<FingerprintSourceVersion> versions;

  void verify_unchanged() const;
};

[[nodiscard]] RelinkedSongSources prepare_relinked_sources(
    const SongConfiguration &song, const std::filesystem::path &replacement_folder);

} // namespace playset::detail
