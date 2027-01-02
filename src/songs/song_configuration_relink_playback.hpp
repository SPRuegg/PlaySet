#pragma once

#include "songs/playback/song_configuration_playback.hpp"

namespace playset {

struct RelinkedSongConfiguration {
  SongConfiguration configuration;
  std::unique_ptr<Transport> transport;
};

// Returns the updated configuration and verified playback together, stopped at zero.
// Does not write a file or change an existing configuration or transport.
[[nodiscard]] RelinkedSongConfiguration restore_relinked_song_configuration(
    const SongConfiguration &song, const std::filesystem::path &replacement_folder,
    Transport::OutputFactory output = make_audio_output,
    VolumeSmoothing smoothing = VolumeSmoothing::exponential);

} // namespace playset
