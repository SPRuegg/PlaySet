#pragma once

#include "playback/mixing/mixer_controls.hpp"

#include <array>
#include <cstddef>
#include <cstdint>

namespace playset {

struct SignalLevel {
  double peak = 0;
  double rms = 0;
};

using StereoSignalLevels = std::array<SignalLevel, 2>;

struct TrackSignalLevels {
  StereoSignalLevels pre_fader{};
  StereoSignalLevels post_fader{};
};

struct SignalReadings {
  std::size_t track_count = 0;
  std::uint64_t frames = 0;
  std::array<TrackSignalLevels, maximum_tracks> tracks{};
  StereoSignalLevels output{};
  std::uint64_t clipped_samples = 0;
};

} // namespace playset
