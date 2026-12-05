#pragma once

#include "signal_accumulator.hpp"
#include "signal_publisher.hpp"

namespace playset {
inline constexpr double signal_window_seconds = 0.05;

// One audio consumer owns mixing and resets. Other threads only try_read().
class SignalMeter {
public:
  SignalMeter(std::size_t tracks, double sample_rate, std::int64_t start_frame = 0);
  std::uint64_t mix(const StemBlock &block, std::size_t first_frame, std::span<float> output,
                    VolumeSmoother *volume = nullptr) noexcept;
  void reset(std::int64_t position, std::uint64_t generation) noexcept;
  void flush() noexcept;
  void silence() noexcept;
  [[nodiscard]] std::int64_t position() const noexcept { return position_; }
  [[nodiscard]] std::uint64_t generation() const noexcept { return snapshot_.generation; }
  [[nodiscard]] bool try_read(SignalSnapshot &snapshot) const noexcept;

private:
  SignalAccumulator accumulator_;
  SignalPublisher publisher_;
  SignalSnapshot snapshot_;
  const std::size_t window_frames_;
  std::size_t pending_frames_ = 0;
  std::int64_t position_ = 0;
  std::int64_t first_frame_ = 0;
};

} // namespace playset
