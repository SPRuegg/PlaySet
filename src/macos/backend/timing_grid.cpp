#include "timing_grid.hpp"

#include "importing/timing/tempo_map.hpp"
#include "songs/configuration/song_configuration_validation.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <memory>
#include <span>
#include <stdexcept>
#include <utility>
#include <vector>

namespace {
using namespace playset;
constexpr double maximum_exact_integer = 9007199254740991.0;

struct GridData {
  TempoMap tempo;
  std::vector<TimeSignaturePoint> meters;
  double duration;

  GridData(const SongConfigurationTiming &timing, double length)
      : tempo(*timing.tempo_map), meters(*timing.time_signatures), duration(length) {}

  std::size_t ticks(double from, double to, std::span<PSTimingTick> output) const {
    from = std::max(0.0, from);
    to = std::min(duration, to);
    const auto first_beat = tempo.beat_at(from);
    const auto after = std::upper_bound(meters.begin(), meters.end(), first_beat,
        [](double beat, const TimeSignaturePoint &meter) { return beat < meter.beat; });
    std::size_t count = 0;
    for (auto meter = after - 1; meter != meters.end() && count < output.size(); ++meter) {
      if (tempo.seconds_at(meter->beat) > to) break;
      const auto next = meter + 1;
      const double step = 4.0 / meter->denominator;
      const double start = std::max(0.0, std::floor((first_beat - meter->beat) / step) - 1);
      if (start > maximum_exact_integer || meter->beat + step <= meter->beat) return count;
      double previous_beat = -1;
      for (auto index = static_cast<std::uint64_t>(start);
           static_cast<double>(index) <= maximum_exact_integer && count < output.size(); ++index) {
        const double beat = meter->beat + static_cast<double>(index) * step;
        if (next != meters.end() && beat >= next->beat) break;
        if (beat <= previous_beat) return count;
        previous_beat = beat;
        const auto seconds = tempo.seconds_at(beat);
        if (seconds > to) break;
        if (seconds < from) continue;
        if (count != 0 && seconds <= output[count - 1].seconds) return count;
        output[count++] = {seconds, index % meter->numerator == 0};
      }
    }
    return count;
  }
};
}

struct PSTimingGrid {
  std::shared_ptr<const GridData> data;
};

namespace playset::native {

TimingGridHandle make_timing_grid(const SongConfigurationTiming &timing, double duration) {
  if (!timing.tempo_map || !timing.time_signatures) return {nullptr, ps_timing_grid_destroy};
  detail::validate_song_configuration_timing(timing);
  if (!std::isfinite(duration) || duration <= 0)
    throw std::invalid_argument("Timing grids require a finite, positive duration.");
  auto data = std::make_shared<const GridData>(timing, duration);
  return {new PSTimingGrid{std::move(data)}, ps_timing_grid_destroy};
}

} // namespace playset::native

PSTimingGrid *ps_timing_grid_copy(const PSTimingGrid *grid) {
  if (!grid) return nullptr;
  try { return new PSTimingGrid{grid->data}; }
  catch (...) { return nullptr; }
}

void ps_timing_grid_destroy(PSTimingGrid *grid) { delete grid; }

size_t ps_timing_grid_ticks(const PSTimingGrid *grid, double from_seconds, double to_seconds,
                            PSTimingTick *output, size_t capacity) {
  if (!grid || !output || capacity == 0 || !std::isfinite(from_seconds) || !std::isfinite(to_seconds) ||
      to_seconds < from_seconds || to_seconds < 0 || from_seconds > grid->data->duration) return 0;
  try {
    const auto count = std::min(capacity, static_cast<size_t>(PS_TIMING_GRID_MAX_TICKS));
    return grid->data->ticks(from_seconds, to_seconds, std::span(output, count));
  } catch (...) { return 0; }
}
