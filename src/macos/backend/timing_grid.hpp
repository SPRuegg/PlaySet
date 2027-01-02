#pragma once

#include "song_backend.h"
#include "songs/configuration/song_configuration.hpp"

#include <memory>

namespace playset::native {

using TimingGridHandle = std::unique_ptr<PSTimingGrid, decltype(&ps_timing_grid_destroy)>;

[[nodiscard]] TimingGridHandle make_timing_grid(const SongConfigurationTiming &timing, double duration);

} // namespace playset::native
