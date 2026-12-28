#include "tempo_map.hpp"

#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <utility>

namespace playset {
namespace {

void validate_position(double position) {
  if (!std::isfinite(position) || position < 0)
    throw std::invalid_argument("Timing positions must be finite and nonnegative.");
}

double checked(long double value) {
  const auto result = static_cast<double>(value);
  if (!std::isfinite(result) || result < 0)
    throw std::invalid_argument("Tempo conversion exceeds supported numeric precision.");
  return result;
}

double interval_seconds(const TempoPoint &start, const TempoPoint *end, double beats) {
  const long double constant = static_cast<long double>(beats) * 60 / start.bpm;
  if (!end || start.interpolation_to_next == TempoInterpolation::step) return checked(constant);
  const long double ratio = (static_cast<long double>(end->bpm) - start.bpm) / start.bpm *
      (static_cast<long double>(beats) / (end->beat - start.beat));
  return checked(ratio == 0 ? constant : constant * std::log1p(ratio) / ratio);
}

double interval_beats(const TempoPoint &start, const TempoPoint *end, double seconds) {
  const long double constant = static_cast<long double>(seconds) * start.bpm / 60;
  if (!end || start.interpolation_to_next == TempoInterpolation::step) return checked(constant);
  const long double exponent = (static_cast<long double>(end->bpm) - start.bpm) /
      (end->beat - start.beat) * seconds / 60;
  return checked(exponent == 0 ? constant : constant * std::expm1(exponent) / exponent);
}

} // namespace

TempoMap::TempoMap(std::vector<TempoPoint> points) : points_(std::move(points)) {
  if (points_.empty() || points_.size() > maximum_timing_points || points_.front().beat != 0)
    throw std::invalid_argument("Tempo maps require an initial point at beat zero and at most 100000 points.");
  seconds_.reserve(points_.size());
  for (std::size_t i = 0; i < points_.size(); ++i) {
    const auto &point = points_[i];
    validate_position(point.beat);
    if (!std::isfinite(point.bpm) || point.bpm <= 0 ||
        (point.interpolation_to_next != TempoInterpolation::step &&
         point.interpolation_to_next != TempoInterpolation::linear))
      throw std::invalid_argument("Tempo points require positive BPM and supported interpolation.");
    if (i == 0) {
      seconds_.push_back(0);
      continue;
    }
    const auto &previous = points_[i - 1];
    if (point.beat < previous.beat) throw std::invalid_argument("Tempo points must be ordered by beat.");
    const auto interval = point.beat == previous.beat ? 0 :
        interval_seconds(previous, &point, point.beat - previous.beat);
    const auto elapsed = checked(static_cast<long double>(seconds_.back()) + interval);
    if (point.beat > previous.beat && elapsed <= seconds_.back())
      throw std::invalid_argument("Tempo points are too close to distinguish in seconds.");
    seconds_.push_back(elapsed);
  }
}

std::size_t TempoMap::index_at(double beat) const {
  validate_position(beat);
  const auto after = std::upper_bound(points_.begin(), points_.end(), beat,
      [](double value, const TempoPoint &point) { return value < point.beat; });
  return static_cast<std::size_t>(after - points_.begin() - 1);
}

double TempoMap::seconds_at(double beat) const {
  const auto index = index_at(beat);
  const auto &point = points_[index];
  const auto *next = index + 1 < points_.size() ? &points_[index + 1] : nullptr;
  return checked(static_cast<long double>(seconds_[index]) + interval_seconds(point, next, beat - point.beat));
}

double TempoMap::beat_at(double seconds) const {
  validate_position(seconds);
  const auto after = std::upper_bound(seconds_.begin(), seconds_.end(), seconds);
  const auto index = static_cast<std::size_t>(after - seconds_.begin() - 1);
  const auto &point = points_[index];
  const auto *next = index + 1 < points_.size() ? &points_[index + 1] : nullptr;
  return checked(static_cast<long double>(point.beat) + interval_beats(point, next, seconds - seconds_[index]));
}

double TempoMap::bpm_at(double beat) const {
  const auto index = index_at(beat);
  const auto &point = points_[index];
  if (index + 1 == points_.size() || point.interpolation_to_next == TempoInterpolation::step)
    return point.bpm;
  const auto &next = points_[index + 1];
  return checked(point.bpm + (static_cast<long double>(next.bpm) - point.bpm) *
      ((static_cast<long double>(beat) - point.beat) / (next.beat - point.beat)));
}

TempoInterpolation TempoMap::interpolation_at(double beat) const {
  const auto index = index_at(beat);
  return index + 1 == points_.size() ? TempoInterpolation::step : points_[index].interpolation_to_next;
}

} // namespace playset
