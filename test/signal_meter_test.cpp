#include "playback/buffering/stem_block.hpp"
#include "playback/metering/signal_accumulator.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <iostream>
#include <stdexcept>
#include <string_view>

namespace {
using namespace playset;

void require(bool condition, const char *message) {
  if (!condition) throw std::runtime_error(message);
}
void near(double actual, double expected) {
  require(std::abs(actual - expected) < 1e-12, "Unexpected measured signal level");
}
void level(const SignalLevel &actual, double peak, double rms) {
  near(actual.peak, peak);
  near(actual.rms, rms);
}
void fill(StemBlock &block, float left, float right) {
  for (std::size_t track = 0; track < block.track_count(); ++track)
    for (std::size_t frame = 0; frame < block.frames; ++frame) {
      block.track(track)[frame * 2] = left;
      block.track(track)[frame * 2 + 1] = right;
    }
}

void known_levels() {
  StemBlock block(2);
  block.frames = 4;
  const std::array<float, 8> samples{1, 0.25F, -0.5F, -0.25F, 0, 0.25F, 0.5F, -0.25F};
  std::copy(samples.begin(), samples.end(), block.track(0).begin());
  SignalAccumulator meter(2);
  SignalReadings readings;
  meter.read(readings);
  require(readings.frames == 0 && readings.track_count == 2 && readings.clipped_samples == 0,
          "New accumulator is not empty");
  level(readings.output[0], 0, 0);
  std::array<float, 8> measured{}, plain{};
  require(mix_stem_block(block, 0, measured, nullptr, &meter) == 0, "Unity endpoints clipped");
  (void)mix_stem_block(block, 0, plain);
  require(measured == plain && measured == samples &&
              std::equal(samples.begin(), samples.end(), block.track(0).begin()),
          "Measurement changed output or source samples");
  meter.read(readings);
  require(readings.frames == 4 && readings.clipped_samples == 0, "Wrong measured frame count");
  level(readings.tracks[0].pre_fader[0], 1, std::sqrt(0.375));
  level(readings.tracks[0].pre_fader[1], 0.25, 0.25);
  level(readings.tracks[0].post_fader[0], 1, std::sqrt(0.375));
  level(readings.tracks[1].pre_fader[0], 0, 0);
  level(readings.tracks[1].post_fader[1], 0, 0);
  level(readings.output[0], 1, std::sqrt(0.375));
  level(readings.output[1], 0.25, 0.25);
  meter.read(readings);
  require(readings.frames == 4, "Reading reset accumulated frames");
  meter.reset();
  meter.read(readings);
  require(readings.frames == 0, "Reset retained measured frames");
  level(readings.tracks[0].pre_fader[0], 0, 0);
  level(readings.tracks[0].post_fader[1], 0, 0);
  level(readings.output[1], 0, 0);
  std::fill(block.track(0).begin(), block.track(0).end(), 0);
  (void)mix_stem_block(block, 0, measured, nullptr, &meter);
  meter.read(readings);
  level(readings.output[0], 0, 0);
}

void portions() {
  StemBlock block(2);
  block.frames = 8;
  fill(block, 0.25F, -0.5F);
  block.track(0)[0] = 10;
  block.track(0)[14] = 10;
  // A shorter track has already ended; its remaining song frames are silent.
  for (std::size_t i = 4; i < 8; ++i) {
    block.track(1)[i * 2] = 0;
    block.track(1)[i * 2 + 1] = 0;
  }
  SignalAccumulator whole(2), split(2);
  std::array<float, 8> output{}, pieces{};
  (void)mix_stem_block(block, 2, output, nullptr, &whole);
  (void)mix_stem_block(block, 2, std::span(pieces).first(2), nullptr, &split);
  (void)mix_stem_block(block, 3, std::span(pieces).subspan(2), nullptr, &split);
  require(output == pieces, "Split mixing changed the output");
  SignalReadings a, b;
  whole.read(a);
  split.read(b);
  require(a.frames == 4 && b.frames == 4 && a.clipped_samples == 0 && b.clipped_samples == 0,
          "Partial blocks counted unused frames or clipped outside the requested range");
  level(a.tracks[0].pre_fader[0], 0.25, 0.25);
  level(a.tracks[1].pre_fader[0], 0.25, std::sqrt(0.03125));
  for (std::size_t channel = 0; channel < 2; ++channel) {
    level(b.output[channel], a.output[channel].peak, a.output[channel].rms);
    level(b.tracks[1].pre_fader[channel], a.tracks[1].pre_fader[channel].peak,
          a.tracks[1].pre_fader[channel].rms);
  }
  const std::array<float, 2> last{0.25F, -0.5F};
  StemBlock tail(2);
  tail.frames = 1;
  std::copy(last.begin(), last.end(), tail.track(0).begin());
  std::array<float, 2> final{};
  (void)mix_stem_block(tail, 0, final, nullptr, &split);
  split.read(b);
  require(b.frames == 5, "Accumulation across blocks lost the final partial frame");
  (void)mix_stem_block(tail, 1, std::span<float>{}, nullptr, &split);
  split.read(b);
  require(b.frames == 5, "Empty mixing changed measurements");
}

void controls_and_clipping() {
  StemBlock block(2);
  block.frames = 3;
  fill(block, 1, -1);
  MixerControls controls(2);
  VolumeSmoother smoother(controls, 8000);
  SignalAccumulator meter(2);
  SignalReadings readings;
  std::array<float, 6> output{};
  const auto render = [&] {
    meter.reset();
    smoother.settle();
    const auto clipped = mix_stem_block(block, 0, output, &smoother, &meter);
    meter.read(readings);
    require(readings.clipped_samples == clipped, "Meter clipping disagrees with rendering");
  };
  render();
  require(readings.clipped_samples == 6 && output[0] == 1 && output[1] == -1,
          "Output clipping did not count left and right independently");
  level(readings.output[0], 2, 2);
  level(readings.output[1], 2, 2);
  controls.set_master_volume(0.25);
  render();
  level(readings.output[0], 0.5, 0.5);
  level(readings.tracks[0].post_fader[0], 1, 1);
  require(readings.clipped_samples == 0, "Master attenuation did not prevent clipping");
  controls.set_master_muted(true);
  render();
  level(readings.output[0], 0, 0);
  level(readings.tracks[0].pre_fader[0], 1, 1);
  level(readings.tracks[0].post_fader[0], 1, 1);
  controls.set_master_muted(false);
  controls.set_master_volume(1);
  controls.set(0, 0);
  controls.set_muted(1, true);
  render();
  level(readings.tracks[0].pre_fader[0], 1, 1);
  level(readings.tracks[1].pre_fader[1], 1, 1);
  level(readings.tracks[0].post_fader[0], 0, 0);
  level(readings.tracks[1].post_fader[1], 0, 0);
  level(readings.output[0], 0, 0);
  controls.set(0, 0.25);
  controls.set(1, 0.5);
  controls.set_muted(1, false);
  controls.set_solo(0, true);
  render();
  level(readings.tracks[0].post_fader[0], 0.25, 0.25);
  level(readings.tracks[1].pre_fader[1], 1, 1);
  level(readings.tracks[1].post_fader[1], 0, 0);
  const std::array<TrackId, 1> additional{1};
  controls.set_soli(additional, true);
  render();
  level(readings.output[0], 0.75, 0.75);
  controls.set_muted(0, true);
  render();
  level(readings.tracks[0].post_fader[0], 0, 0);
  level(readings.output[0], 0.5, 0.5);

  controls.set_muted(0, false);
  controls.set_all(std::array{1.0, 1.0});
  for (std::size_t frame = 0; frame < block.frames; ++frame) {
    block.track(1)[frame * 2] = -1;
    block.track(1)[frame * 2 + 1] = 1;
  }
  render();
  level(readings.output[0], 0, 0);
  level(readings.tracks[0].post_fader[0], 1, 1);
  require(readings.clipped_samples == 0, "Cancellation was measured before tracks were summed");
}

void smoothing_and_limits() {
  for (const auto mode : {VolumeSmoothing::exponential, VolumeSmoothing::linear}) {
    StemBlock block(1);
    block.frames = 16;
    fill(block, 0.5F, -0.25F);
    MixerControls controls(1);
    VolumeSmoother measured_smoother(controls, 8000, mode), plain_smoother(controls, 8000, mode);
    measured_smoother.settle();
    plain_smoother.settle();
    controls.set(0, 0.25);
    measured_smoother.begin_render();
    plain_smoother.begin_render();
    SignalAccumulator meter(1);
    std::array<float, 32> measured{}, plain{};
    (void)mix_stem_block(block, 0, measured, &measured_smoother, &meter);
    (void)mix_stem_block(block, 0, plain, &plain_smoother);
    require(measured == plain, "Metering changed smoothing or advanced it twice");
    SignalReadings readings;
    meter.read(readings);
    require(readings.tracks[0].post_fader[0].peak > 0.125 &&
                readings.tracks[0].post_fader[0].peak < 0.5,
            "Post-fader metering used the requested target instead of the smoothed gain");
    // Rendered float samples round the double contribution; allow that rounding here.
    for (std::size_t channel = 0; channel < 2; ++channel) {
      double peak = 0, squares = 0;
      for (std::size_t frame = 0; frame < block.frames; ++frame) {
        const double sample = measured[frame * 2 + channel];
        peak = std::max(peak, std::abs(sample));
        squares += sample * sample;
      }
      require(std::abs(readings.output[channel].peak - peak) < 1e-7 &&
                  std::abs(readings.output[channel].rms - std::sqrt(squares / block.frames)) < 1e-7,
              "Smoothed output meter differs from the rendered audio");
    }
    level(readings.tracks[0].pre_fader[0], 0.5, 0.5);
  }
  for (const auto count : {std::size_t{0}, maximum_tracks + 1}) {
    bool rejected = false;
    try { SignalAccumulator invalid(count); }
    catch (const std::invalid_argument &) { rejected = true; }
    require(rejected, "Unsupported meter track count was accepted");
  }
  SignalAccumulator maximum(maximum_tracks);
  StemBlock block(maximum_tracks);
  block.frames = 1;
  fill(block, 0.25F, 0);
  std::array<float, 2> output{};
  (void)mix_stem_block(block, 0, output, nullptr, &maximum);
  SignalReadings readings;
  maximum.read(readings);
  require(readings.track_count == maximum_tracks && readings.frames == 1 && readings.clipped_samples == 1,
          "Maximum track measurement lost tracks, frames, or clipping");
  level(readings.tracks.back().pre_fader[0], 0.25, 0.25);
  level(readings.output[0], 64, 64);
}
}

int main(int argc, char *argv[]) {
  try {
    if (argc != 2) throw std::runtime_error("Supply a signal meter test case");
    const std::string_view name(argv[1]);
    if (name == "levels") known_levels();
    else if (name == "portions") portions();
    else if (name == "controls") controls_and_clipping();
    else if (name == "smoothing") smoothing_and_limits();
    else throw std::runtime_error("Unknown signal meter test case");
  } catch (const std::exception &error) {
    std::cerr << error.what() << '\n';
    return 1;
  }
}
