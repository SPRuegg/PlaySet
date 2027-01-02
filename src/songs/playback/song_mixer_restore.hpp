#pragma once

#include "songs/configuration/song_configuration.hpp"

namespace playset {
class Transport;

namespace detail {
void restore_song_mixer(Transport &transport, const SongConfiguration &song);
}

} // namespace playset
