#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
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

struct SongLocator {
  std::string id;
  std::string name;
  double beat;
  double position_seconds;
};

struct SongSection {
  std::string id;
  std::string name;
  double start_seconds;
  double end_seconds;
};

struct SongTiming {
  std::vector<TempoPoint> tempo_map;
  std::vector<TimeSignaturePoint> time_signatures;
  std::vector<SongLocator> locators;
  std::vector<SongSection> sections;
};

} // namespace playset
