#include "signal_publisher.hpp"

#include <cassert>
#include <stdexcept>

namespace playset {
static_assert(std::atomic<double>::is_always_lock_free);
static_assert(std::atomic<std::uint64_t>::is_always_lock_free);
static_assert(std::atomic<std::int64_t>::is_always_lock_free);

SignalPublisher::SignalPublisher(std::size_t track_count) : track_count_(track_count) {
  if (track_count == 0 || track_count > maximum_tracks)
    throw std::invalid_argument("Signal publication requires between 1 and 256 tracks.");
}

void SignalPublisher::AtomicLevel::store(const SignalLevel &level) noexcept {
  peak.store(level.peak);
  rms.store(level.rms);
}

SignalLevel SignalPublisher::AtomicLevel::load() const noexcept {
  return {peak.load(), rms.load()};
}

void SignalPublisher::publish(const SignalSnapshot &snapshot) noexcept {
  assert(snapshot.readings.track_count == track_count_);
  const auto revision = revision_.load();
  revision_.store(revision + 1);
  frames_.store(snapshot.readings.frames);
  clipped_samples_.store(snapshot.readings.clipped_samples);
  generation_.store(snapshot.generation);
  first_frame_.store(snapshot.first_frame);
  end_frame_.store(snapshot.end_frame);
  for (std::size_t channel = 0; channel < output_.size(); ++channel) {
    output_[channel].store(snapshot.readings.output[channel]);
    for (std::size_t track = 0; track < track_count_; ++track) {
      tracks_[track].pre_fader[channel].store(snapshot.readings.tracks[track].pre_fader[channel]);
      tracks_[track].post_fader[channel].store(snapshot.readings.tracks[track].post_fader[channel]);
    }
  }
  revision_.store(revision + 2);
}

bool SignalPublisher::try_read(SignalSnapshot &snapshot) const noexcept {
  const auto revision = revision_.load();
  if (revision == 0 || (revision & 1)) return false;
  SignalSnapshot candidate;
  candidate.readings.track_count = track_count_;
  candidate.readings.frames = frames_.load();
  candidate.readings.clipped_samples = clipped_samples_.load();
  candidate.generation = generation_.load();
  candidate.first_frame = first_frame_.load();
  candidate.end_frame = end_frame_.load();
  for (std::size_t channel = 0; channel < output_.size(); ++channel) {
    candidate.readings.output[channel] = output_[channel].load();
    for (std::size_t track = 0; track < track_count_; ++track) {
      candidate.readings.tracks[track].pre_fader[channel] = tracks_[track].pre_fader[channel].load();
      candidate.readings.tracks[track].post_fader[channel] = tracks_[track].post_fader[channel].load();
    }
  }
  // Sequentially consistent fields and revisions reject any overlapping publication.
  if (revision != revision_.load()) return false;
  snapshot = candidate;
  return true;
}

} // namespace playset
