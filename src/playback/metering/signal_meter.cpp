#include "signal_meter.hpp"

#include "playback/buffering/stem_block.hpp"

#include <algorithm>
#include <cassert>
#include <cmath>
#include <stdexcept>

namespace playset {
namespace {
std::size_t window_frames(double sample_rate) {
  if (!std::isfinite(sample_rate) || sample_rate < 8000 || sample_rate > 192000)
    throw std::invalid_argument("Invalid signal measurement sample rate.");
  return static_cast<std::size_t>(std::llround(sample_rate * signal_window_seconds));
}
}

SignalMeter::SignalMeter(std::size_t tracks, double sample_rate, std::int64_t start_frame)
    : accumulator_(tracks), publisher_(tracks), window_frames_(window_frames(sample_rate)) {
  if (start_frame < 0) throw std::invalid_argument("Signal measurement position cannot be negative.");
  reset(start_frame, 0);
}

void SignalMeter::reset(std::int64_t position, std::uint64_t generation) noexcept {
  assert(position >= 0);
  accumulator_.reset();
  pending_frames_ = 0;
  position_ = first_frame_ = position;
  accumulator_.read(snapshot_.readings);
  snapshot_.generation = generation;
  snapshot_.first_frame = snapshot_.end_frame = position;
  publisher_.publish(snapshot_);
}

std::uint64_t SignalMeter::mix(const StemBlock &block, std::size_t first_frame,
                               std::span<float> output, VolumeSmoother *volume) noexcept {
  assert(output.size() % output_channels == 0);
  assert(first_frame <= block.frames);
  assert(output.size() / output_channels <= block.frames - first_frame);
  std::uint64_t clipped = 0;
  std::size_t consumed = 0;
  const auto frames = output.size() / output_channels;
  while (consumed < frames) {
    const auto count = std::min(frames - consumed, window_frames_ - pending_frames_);
    clipped += mix_stem_block(block, first_frame + consumed,
        output.subspan(consumed * output_channels, count * output_channels), volume, &accumulator_);
    consumed += count;
    pending_frames_ += count;
    position_ += static_cast<std::int64_t>(count);
    if (pending_frames_ == window_frames_) flush();
  }
  return clipped;
}

void SignalMeter::flush() noexcept {
  if (pending_frames_ == 0) return;
  accumulator_.read(snapshot_.readings);
  snapshot_.first_frame = first_frame_;
  snapshot_.end_frame = position_;
  publisher_.publish(snapshot_);
  accumulator_.reset();
  pending_frames_ = 0;
  first_frame_ = position_;
}

void SignalMeter::silence() noexcept {
  if (pending_frames_ != 0 || snapshot_.readings.frames != 0)
    reset(position_, snapshot_.generation);
}

bool SignalMeter::try_read(SignalSnapshot &snapshot) const noexcept {
  return publisher_.try_read(snapshot);
}

} // namespace playset
