#include "song_configuration_relink_playback.hpp"

#include "song_configuration_relink_internal.hpp"
#include "songs/playback/song_mixer_restore.hpp"

#include <utility>

namespace playset {

RelinkedSongConfiguration restore_relinked_song_configuration(
    const SongConfiguration &song, const std::filesystem::path &replacement_folder,
    Transport::OutputFactory output, VolumeSmoothing smoothing) {
  auto sources = detail::prepare_relinked_sources(song, replacement_folder);
  auto transport = std::make_unique<Transport>(std::move(sources.audio), std::move(output), smoothing);
  detail::restore_song_mixer(*transport, sources.configuration);
  sources.verify_unchanged();
  return {std::move(sources.configuration), std::move(transport)};
}

} // namespace playset
