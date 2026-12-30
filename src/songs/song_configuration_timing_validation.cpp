#include "song_configuration_validation.hpp"

#include <cmath>
#include <set>
#include <stdexcept>
#include <string_view>

namespace playset::detail {
namespace {

void validate_position(double position) {
  if (!std::isfinite(position) || position < 0)
    throw std::invalid_argument("Song timing positions must be finite and nonnegative.");
}

template <class Point> void validate_map(const std::vector<Point> &points) {
  if (points.empty() || points.size() > maximum_timing_points || points.front().beat != 0)
    throw std::invalid_argument("Song timing maps require a point at beat zero and at most 100000 points.");
  double previous = 0;
  for (const auto &point : points) {
    validate_position(point.beat);
    if (point.beat < previous)
      throw std::invalid_argument("Song timing points must be ordered by beat.");
    previous = point.beat;
  }
}

bool valid_text(std::string_view text) {
  return text.find_first_not_of(" \t\n\r\f\v") != text.npos && text.find('\0') == text.npos;
}

} // namespace

void validate_song_configuration_timing(const SongConfiguration &song) {
  const auto &timing = song.timing;
  if (song.schema_version == 1 && (timing.tempo_map || timing.time_signatures || timing.sections))
    throw std::invalid_argument("Timing metadata requires song schema version 2.");
  if (timing.tempo_map) {
    const auto &points = *timing.tempo_map;
    validate_map(points);
    for (const auto &point : points)
      if (!std::isfinite(point.bpm) || point.bpm <= 0 ||
          (point.interpolation_to_next != TempoInterpolation::step &&
           point.interpolation_to_next != TempoInterpolation::linear))
        throw std::invalid_argument("Song tempo points require finite, positive BPM and supported interpolation.");
    if (points.back().interpolation_to_next != TempoInterpolation::step)
      throw std::invalid_argument("The final song tempo point must hold its BPM.");
  }
  if (timing.time_signatures) {
    const auto &points = *timing.time_signatures;
    validate_map(points);
    for (std::size_t i = 0; i < points.size(); ++i) {
      const auto &point = points[i];
      if (point.numerator == 0 || point.numerator > 99 || point.denominator == 0 ||
          point.denominator > 16 || (point.denominator & (point.denominator - 1)) != 0)
        throw std::invalid_argument("Song time signatures require a numerator from 1 through 99 and denominator 1, 2, 4, 8, or 16.");
      if (i != 0 && point.beat == points[i - 1].beat)
        throw std::invalid_argument("Song time-signature changes must use distinct beats.");
    }
  }
  if (timing.sections) {
    if (timing.sections->size() > maximum_timing_points)
      throw std::invalid_argument("A song supports at most 100000 sections.");
    std::set<std::string_view> ids;
    double previous_end = 0;
    for (const auto &section : *timing.sections) {
      validate_position(section.start_seconds);
      validate_position(section.end_seconds);
      if (section.end_seconds <= section.start_seconds || section.start_seconds < previous_end)
        throw std::invalid_argument("Song sections must be ordered, nonoverlapping ranges with positive durations.");
      if (!valid_text(section.id) || !ids.insert(section.id).second || !valid_text(section.name))
        throw std::invalid_argument("Song sections require unique nonempty IDs and nonempty names without null characters.");
      previous_end = section.end_seconds;
    }
  }
}

} // namespace playset::detail
