#pragma once

#include "songs/configuration/song_configuration.hpp"
#include "playback/transport/transport.hpp"

#include <memory>
#include <stdexcept>

namespace playset {

// The saved configuration is valid, but its stem sources could not be verified.
class SongSourceError : public std::runtime_error {
public:
  using std::runtime_error::runtime_error;
};

enum class SongSourceScope { complete_folder, configured_tracks };

// Blocking preparation and verification. Returns stopped playback at frame zero.
[[nodiscard]] std::unique_ptr<Transport> restore_song_configuration(
    const SongConfiguration &song, Transport::OutputFactory output = make_audio_output,
    VolumeSmoothing smoothing = VolumeSmoothing::exponential,
    SongSourceScope scope = SongSourceScope::complete_folder);

} // namespace playset
