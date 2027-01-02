#include "timing_grid.hpp"

#include <algorithm>
#include <cmath>
#include <future>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <string_view>
#include <vector>

namespace {
using namespace playset;
using namespace playset::native;

void require(bool condition, const char *message) {
  if (!condition) throw std::runtime_error(message);
}

void near(double actual, double expected) {
  require(std::isfinite(actual) && std::abs(actual - expected) < 1e-10, "Incorrect tick timestamp");
}

SongConfigurationTiming timing() {
  SongConfigurationTiming value;
  value.tempo_map = {{0, 120}};
  value.time_signatures = {{0, 4, 4}};
  return value;
}

std::vector<PSTimingTick> ticks(const TimingGridHandle &grid, double from, double to) {
  std::vector<PSTimingTick> result(PS_TIMING_GRID_MAX_TICKS);
  const auto count = ps_timing_grid_ticks(grid.get(), from, to, result.data(), result.size());
  result.resize(count);
  return result;
}

void constant() {
  const auto grid = make_timing_grid(timing(), 4);
  const auto result = ticks(grid, 0, 4);
  require(result.size() == 9, "Constant tempo lost boundary beats");
  for (std::size_t i = 0; i < result.size(); ++i) {
    near(result[i].seconds, static_cast<double>(i) / 2);
    require(result[i].measure == (i % 4 == 0), "Measure marks did not follow supplied 4/4");
  }
  const auto visible = ticks(grid, 1.01, 2);
  require(visible.size() == 2, "Visible range returned extra or missing ticks");
  near(visible[0].seconds, 1.5);
  near(visible[1].seconds, 2);
  require(!visible[0].measure && visible[1].measure, "Panning changed measure phase");
}

void changes() {
  auto values = timing();
  values.tempo_map = {{0, 120}, {4, 60}};
  values.time_signatures = {{0, 4, 4}, {3, 3, 8}};
  const auto grid = make_timing_grid(values, 5);
  const auto result = ticks(grid, 0, 4);
  const std::vector<double> expected{0, 0.5, 1, 1.5, 1.75, 2, 2.5, 3, 3.5, 4};
  require(result.size() == expected.size(), "Tempo or denominator changes lost beats");
  for (std::size_t i = 0; i < result.size(); ++i) {
    near(result[i].seconds, expected[i]);
    require(result[i].measure == (i == 0 || i == 3 || i == 6 || i == 9),
            "A meter change did not restart its supplied measure phase");
  }
}

void ramps() {
  auto values = timing();
  values.tempo_map = {{0, 120, TempoInterpolation::linear}, {8, 240}};
  const auto grid = make_timing_grid(values, 10);
  const auto result = ticks(grid, 0, 4 * std::log(2) + 1e-8);
  require(result.size() == 9, "Tempo ramp lost beats");
  for (std::size_t i = 0; i < result.size(); ++i) {
    near(result[i].seconds, 4 * std::log1p(static_cast<double>(i) / 8));
    require(result[i].measure == (i % 4 == 0), "Tempo ramp changed measure membership");
  }
  values.tempo_map = {{0, 60}, {0, 120}, {4, 120}, {4, 60}};
  const auto duplicate = make_timing_grid(values, 10);
  const auto held = ticks(duplicate, 0, 4);
  require(held.size() == 7, "Coincident tempo events did not use their final values");
  near(held[4].seconds, 2);
  near(held[5].seconds, 3);
  near(held[6].seconds, 4);
}

void missing() {
  SongConfigurationTiming none;
  require(!make_timing_grid(none, 4), "Missing timing invented a grid");
  none.tempo_map = {{0, 120}};
  require(!make_timing_grid(none, 4), "Missing meter invented quarter-note beats");
  none.tempo_map.reset();
  none.time_signatures = {{0, 7, 8}};
  require(!make_timing_grid(none, 4), "Missing tempo invented timestamps");
  require(bool(make_timing_grid(timing(), 4)), "Section-free timing did not produce a grid");
}

void limits() {
  const auto grid = make_timing_grid(timing(), 4);
  std::vector<PSTimingTick> output(PS_TIMING_GRID_MAX_TICKS + 2, {-1, false});
  require(ps_timing_grid_ticks(grid.get(), 0, 4, output.data(), 2) == 2 && output[2].seconds == -1,
          "Timing query exceeded caller capacity");
  const auto nan = std::numeric_limits<double>::quiet_NaN();
  const auto infinity = std::numeric_limits<double>::infinity();
  for (const auto value : {nan, infinity}) {
    require(ps_timing_grid_ticks(grid.get(), value, 4, output.data(), output.size()) == 0 &&
            ps_timing_grid_ticks(grid.get(), 0, value, output.data(), output.size()) == 0,
            "Non-finite timing query was accepted");
  }
  require(ps_timing_grid_ticks(nullptr, 0, 4, output.data(), output.size()) == 0 &&
          ps_timing_grid_ticks(grid.get(), 0, 4, nullptr, 1) == 0 &&
          ps_timing_grid_ticks(grid.get(), 0, 4, output.data(), 0) == 0 &&
          ticks(grid, 3, 2).empty() && ticks(grid, -3, -1).empty() && ticks(grid, 5, 6).empty(),
          "Invalid or out-of-song query returned ticks");
  const auto clipped = ticks(grid, -1, 0.5);
  require(clipped.size() == 2 && clipped.front().seconds == 0, "Negative viewport range was not clipped to playback zero");
  auto dense = timing();
  dense.tempo_map = {{0, 600000}};
  const auto dense_grid = make_timing_grid(dense, 100);
  require(ps_timing_grid_ticks(dense_grid.get(), 0, 100, output.data(), output.size()) == PS_TIMING_GRID_MAX_TICKS &&
          output[PS_TIMING_GRID_MAX_TICKS].seconds == -1, "Dense range exceeded the fixed tick limit");
}

void lifetime() {
  auto original = make_timing_grid(timing(), 4);
  TimingGridHandle copy{ps_timing_grid_copy(original.get()), ps_timing_grid_destroy};
  original.reset();
  require(bool(copy), "Could not retain timing data");
  const auto result = ticks(copy, 1, 2);
  require(result.size() == 3, "Copied grid depended on callback storage");
  std::vector<std::future<void>> jobs;
  for (unsigned i = 0; i < 8; ++i) {
    jobs.push_back(std::async(std::launch::async, [&copy] {
      for (unsigned request = 0; request < 50; ++request) {
        const auto values = ticks(copy, 0, 4);
        require(values.size() == 9 && values.back().seconds == 4, "Concurrent timing queries interfered");
      }
    }));
  }
  for (auto &job : jobs) job.get();
  require(ps_timing_grid_copy(nullptr) == nullptr, "Copying an absent grid invented timing");
  ps_timing_grid_destroy(nullptr);
}
}

int main(int argc, char **argv) {
  try {
    if (argc != 2) throw std::invalid_argument("Choose a timing grid test case");
    const std::string_view name = argv[1];
    if (name == "constant") constant();
    else if (name == "changes") changes();
    else if (name == "ramps") ramps();
    else if (name == "missing") missing();
    else if (name == "limits") limits();
    else if (name == "lifetime") lifetime();
    else throw std::invalid_argument("Unknown timing grid test case");
  } catch (const std::exception &error) {
    std::cerr << error.what() << '\n';
    return 1;
  }
}
