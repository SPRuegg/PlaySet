#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

namespace playset {

inline constexpr std::size_t maximum_timing_points = 100000;

enum class TempoInterpolation { step, linear };

struct TempoPoint {
  double beat;
  double bpm;
  TempoInterpolation interpolation_to_next = TempoInterpolation::step;
};

struct TimeSignaturePoint {
  double beat;
  std::uint32_t numerator;
  std::uint32_t denominator;
};

struct SongTiming {
  std::vector<TempoPoint> tempo_map;
  std::vector<TimeSignaturePoint> time_signatures;
};

} // namespace playset
