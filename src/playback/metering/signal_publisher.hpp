#pragma once

#include "signal_levels.hpp"

#include <atomic>

namespace playset {

struct SignalSnapshot {
  SignalReadings readings{};
  std::uint64_t generation = 0;
  std::int64_t first_frame = 0;
  std::int64_t end_frame = 0;
};

// One rendering thread publishes; readers use their own destination objects.
class SignalPublisher {
public:
  explicit SignalPublisher(std::size_t track_count);
  [[nodiscard]] std::size_t track_count() const noexcept { return track_count_; }
  void publish(const SignalSnapshot &snapshot) noexcept;
  // One attempt. False leaves the destination unchanged.
  [[nodiscard]] bool try_read(SignalSnapshot &snapshot) const noexcept;

private:
  struct AtomicLevel {
    std::atomic<double> peak{0};
    std::atomic<double> rms{0};
    void store(const SignalLevel &level) noexcept;
    [[nodiscard]] SignalLevel load() const noexcept;
  };
  struct AtomicTrack {
    std::array<AtomicLevel, 2> pre_fader{};
    std::array<AtomicLevel, 2> post_fader{};
  };

  const std::size_t track_count_;
  std::atomic<std::uint64_t> revision_{0};
  std::atomic<std::uint64_t> frames_{0};
  std::atomic<std::uint64_t> clipped_samples_{0};
  std::atomic<std::uint64_t> generation_{0};
  std::atomic<std::int64_t> first_frame_{0};
  std::atomic<std::int64_t> end_frame_{0};
  std::array<AtomicTrack, maximum_tracks> tracks_{};
  std::array<AtomicLevel, 2> output_{};
};

} // namespace playset
