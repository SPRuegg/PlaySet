#pragma once

#include "song_configuration.hpp"
#include "playback/transport/transport.hpp"

#include <memory>

namespace playset {

// Blocking preparation and verification. Returns stopped playback at frame zero.
[[nodiscard]] std::unique_ptr<Transport> restore_song_configuration(
    const SongConfiguration &song, Transport::OutputFactory output = make_audio_output,
    VolumeSmoothing smoothing = VolumeSmoothing::exponential);

} // namespace playset
