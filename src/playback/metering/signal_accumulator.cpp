#include "signal_accumulator.hpp"

#include <stdexcept>

namespace playset {

SignalAccumulator::SignalAccumulator(std::size_t track_count) : track_count_(track_count) {
  if (track_count == 0 || track_count > maximum_tracks)
    throw std::invalid_argument("Signal measurement requires between 1 and 256 tracks.");
}

SignalLevel SignalAccumulator::LevelSum::read(std::uint64_t frames) const noexcept {
  return frames == 0 ? SignalLevel{} : SignalLevel{peak, std::sqrt(squares / static_cast<double>(frames))};
}

void SignalAccumulator::reset() noexcept {
  std::fill_n(tracks_.begin(), track_count_, TrackSums{});
  output_ = {};
  frames_ = 0;
  clipped_samples_ = 0;
}

void SignalAccumulator::read(SignalReadings &readings) const noexcept {
  readings.track_count = track_count_;
  readings.frames = frames_;
  for (std::size_t channel = 0; channel < output_.size(); ++channel) {
    readings.output[channel] = output_[channel].read(frames_);
    for (std::size_t track = 0; track < track_count_; ++track) {
      readings.tracks[track].pre_fader[channel] = tracks_[track].pre_fader[channel].read(frames_);
      readings.tracks[track].post_fader[channel] = tracks_[track].post_fader[channel].read(frames_);
    }
  }
  readings.clipped_samples = clipped_samples_;
}

} // namespace playset
