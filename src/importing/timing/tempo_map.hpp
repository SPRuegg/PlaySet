#pragma once

#include "songs/timing/song_timing.hpp"

#include <span>
#include <vector>

namespace playset {

class TempoMap {
public:
  explicit TempoMap(std::vector<TempoPoint> points);

  [[nodiscard]] double seconds_at(double beat) const;
  [[nodiscard]] double beat_at(double seconds) const;
  [[nodiscard]] double bpm_at(double beat) const;
  [[nodiscard]] TempoInterpolation interpolation_at(double beat) const;
  [[nodiscard]] std::span<const TempoPoint> points() const noexcept { return points_; }

private:
  [[nodiscard]] std::size_t index_at(double beat) const;
  std::vector<TempoPoint> points_;
  std::vector<double> seconds_;
};

} // namespace playset
