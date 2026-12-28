#include "importing/timing/tempo_map.hpp"

#include <algorithm>
#include <cmath>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <string_view>
#include <vector>

namespace {
using namespace playset;

void near(double actual, double expected) {
  if (!std::isfinite(actual) || std::abs(actual - expected) > 1e-10 * std::max(1.0, std::abs(expected)))
    throw std::runtime_error("Tempo conversion returned an incorrect value");
}

template <class Action> void rejects(Action action) {
  try { action(); }
  catch (const std::exception &) { return; }
  throw std::runtime_error("Invalid timing was accepted");
}

void constant() {
  const TempoMap map({{0, 120}, {4, 60}});
  near(map.seconds_at(2), 1);
  near(map.seconds_at(4), 2);
  near(map.seconds_at(8), 6);
  near(map.beat_at(6), 8);
  near(map.bpm_at(3), 120);
  near(map.bpm_at(4), 60);
  const TempoMap duplicate({{0, 60}, {0, 120}, {4, 90}, {4, 60}});
  near(duplicate.bpm_at(0), 120);
  near(duplicate.bpm_at(4), 60);
  near(duplicate.beat_at(2), 4);
  near(duplicate.seconds_at(5), 3);
}

void ramps() {
  for (const double end : {60.0, 240.0, 120.0, 120.0 + 1e-12}) {
    const TempoMap map({{0, 120, TempoInterpolation::linear}, {8, end}});
    near(map.bpm_at(4), (120 + end) / 2);
    const double expected = end == 120 ? 4 : 480 * std::log(end / 120) / (end - 120);
    if (std::abs(end - 120) > 1e-8) near(map.seconds_at(8), expected);
    else near(map.seconds_at(8), 4);
    for (const double beat : {0.0, 0.1, 2.0, 7.9, 8.0, 9.0, 1000.0})
      near(map.beat_at(map.seconds_at(beat)), beat);
  }
  const TempoMap jump({{0, 60, TempoInterpolation::linear}, {4, 120},
      {4, 90, TempoInterpolation::linear}, {8, 180}});
  near(jump.seconds_at(4), 4 * std::log(2));
  near(jump.bpm_at(4), 90);
  for (int i = 0; i <= 200; ++i) {
    const double beat = i / 10.0;
    near(jump.beat_at(jump.seconds_at(beat)), beat);
  }
}

void invalid() {
  const auto nan = std::numeric_limits<double>::quiet_NaN();
  const auto infinity = std::numeric_limits<double>::infinity();
  const std::vector<std::vector<TempoPoint>> invalid_maps{
      {}, {{1, 120}}, {{0, 0}}, {{0, -1}}, {{0, nan}}, {{0, infinity}},
      {{0, 120}, {-1, 120}}, {{0, 120}, {nan, 120}}, {{0, 120}, {infinity, 120}},
      {{0, 120}, {2, 120}, {1, 120}}, {{0, 120, static_cast<TempoInterpolation>(99)}}};
  for (const auto &points : invalid_maps) rejects([&] { (void)TempoMap(points); });
  rejects([&] { (void)TempoMap(std::vector<TempoPoint>(maximum_timing_points + 1, {0, 120})); });
  const TempoMap map({{0, 120}});
  for (const double position : {-1.0, nan, infinity}) {
    rejects([&] { (void)map.seconds_at(position); });
    rejects([&] { (void)map.beat_at(position); });
    rejects([&] { (void)map.bpm_at(position); });
    rejects([&] { (void)map.interpolation_at(position); });
  }
  const TempoMap tiny({{0, 1e-300}});
  rejects([&] { (void)tiny.seconds_at(1e300); });
  const TempoMap huge({{0, 1e300}});
  rejects([&] { (void)huge.beat_at(1e300); });
}

} // namespace

int main(int argc, char **argv) {
  try {
    if (argc != 2) throw std::invalid_argument("Choose a tempo map test case");
    const std::string_view name = argv[1];
    if (name == "constant") constant();
    else if (name == "ramps") ramps();
    else if (name == "invalid") invalid();
    else throw std::invalid_argument("Unknown tempo map test case");
  } catch (const std::exception &error) {
    std::cerr << error.what() << '\n';
    return 1;
  }
}
