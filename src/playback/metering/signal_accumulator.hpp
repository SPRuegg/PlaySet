#pragma once

#include "signal_levels.hpp"

#include <algorithm>
#include <cmath>
#include <span>

namespace playset {
class StemBlock;

// One rendering thread owns accumulation, reading, and reset; no shared publication.
class SignalAccumulator {
public:
  explicit SignalAccumulator(std::size_t track_count);
  [[nodiscard]] std::size_t track_count() const noexcept { return track_count_; }
  void reset() noexcept;
  void read(SignalReadings &readings) const noexcept;

private:
  friend std::uint64_t mix_stem_block(const StemBlock &, std::size_t, std::span<float>,
                                      VolumeSmoother *, SignalAccumulator *) noexcept;
  struct LevelSum {
    double peak = 0;
    double squares = 0;
    void add(double sample) noexcept {
      peak = std::max(peak, std::abs(sample));
      squares += sample * sample;
    }
    [[nodiscard]] SignalLevel read(std::uint64_t frames) const noexcept;
  };
  struct TrackSums {
    std::array<LevelSum, 2> pre_fader{};
    std::array<LevelSum, 2> post_fader{};
  };

  void record_track(std::size_t track, std::size_t channel, double source, double contribution) noexcept {
    tracks_[track].pre_fader[channel].add(source);
    tracks_[track].post_fader[channel].add(contribution);
  }
  void record_output(std::size_t channel, double sample, bool clipped) noexcept {
    output_[channel].add(sample);
    clipped_samples_ += clipped;
  }

  std::size_t track_count_;
  std::uint64_t frames_ = 0;
  std::array<TrackSums, maximum_tracks> tracks_{};
  std::array<LevelSum, 2> output_{};
  std::uint64_t clipped_samples_ = 0;
};

} // namespace playset
