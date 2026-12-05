#include "fixture_support.hpp"
#include "playback/metering/signal_meter.hpp"
#include "playback/transport/transport.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <fstream>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <string_view>
#include <thread>

namespace {
using namespace playset;
using namespace playset::test;
using namespace std::chrono_literals;

void require(bool condition, const char *message) {
  if (!condition) throw std::runtime_error(message);
}
void near(double actual, double expected) {
  require(std::abs(actual - expected) < 1e-12, "Unexpected playback signal level");
}
void fill(StemBlock &block, float value) {
  block.frames = playback_block_frames;
  for (std::size_t track = 0; track < block.track_count(); ++track)
    std::fill(block.track(track).begin(), block.track(track).end(), value);
}
void silent(const SignalSnapshot &value, std::size_t count) {
  require(value.readings.track_count == count && value.readings.frames == 0 &&
              value.readings.clipped_samples == 0 && value.first_frame == value.end_frame,
          "Silent meter retained measured frames, clipping, or source range");
  for (std::size_t channel = 0; channel < 2; ++channel) {
    near(value.readings.output[channel].peak, 0);
    near(value.readings.output[channel].rms, 0);
    for (std::size_t track = 0; track < count; ++track) {
      near(value.readings.tracks[track].pre_fader[channel].peak, 0);
      near(value.readings.tracks[track].post_fader[channel].rms, 0);
    }
  }
}

void timing() {
  for (const double rate : {8000, 44100, 48000, 192000}) {
    SignalMeter meter(1, rate, 123);
    StemBlock block(1);
    fill(block, 0.25F);
    std::array<float, 256> output{};
    SignalSnapshot snapshot;
    require(meter.try_read(snapshot), "Meter did not publish its initial state");
    silent(snapshot, 1);
    const auto window = static_cast<std::size_t>(std::llround(rate * signal_window_seconds));
    std::size_t rendered = 0;
    while (rendered + 1 < window) {
      const auto count = std::min(window - rendered - 1, output.size() / 2);
      (void)meter.mix(block, 0, std::span(output).first(count * 2));
      rendered += count;
    }
    require(meter.try_read(snapshot), "Partial window could not read the initial snapshot");
    silent(snapshot, 1);
    (void)meter.mix(block, 0, std::span(output).first(2));
    require(meter.try_read(snapshot) && snapshot.readings.frames == window && snapshot.first_frame == 123 &&
                snapshot.end_frame == 123 + static_cast<std::int64_t>(window),
            "Measurement window depends on callback size or uses the wrong sample rate");
    near(snapshot.readings.tracks[0].pre_fader[0].peak, 0.25);
    near(snapshot.readings.output[1].rms, 0.25);
    (void)meter.mix(block, 0, std::span(output).first(20));
    meter.flush();
    require(meter.try_read(snapshot) && snapshot.readings.frames == 10 &&
                snapshot.first_frame == 123 + static_cast<std::int64_t>(window) &&
                snapshot.end_frame == snapshot.first_frame + 10,
            "Flushing lost the final partial measurement window");
    meter.reset(9000, 12);
    require(meter.try_read(snapshot) && snapshot.generation == 12 && snapshot.end_frame == 9000,
            "Reset lost the source position or generation");
    silent(snapshot, 1);
    (void)meter.mix(block, 0, std::span(output).first(10));
    meter.silence();
    require(meter.try_read(snapshot) && snapshot.end_frame == 9005, "Silence moved the source position");
    silent(snapshot, 1);
  }
  for (const double rate : {0.0, 7999.0, 192001.0, std::numeric_limits<double>::quiet_NaN()}) {
    bool rejected = false;
    try { SignalMeter invalid(1, rate); }
    catch (const std::invalid_argument &) { rejected = true; }
    require(rejected, "Invalid meter sample rate was accepted");
  }
}

void underruns() {
  StemBlockQueue queue(1);
  SignalMeter meter(1, 8000, 100);
  auto *block = queue.begin_write();
  require(block != nullptr, "Empty test queue was full");
  fill(*block, 0.25F);
  queue.commit_write();
  std::array<float, 2048> output{};
  require(queue.render(output, nullptr, false, &meter).frames == 0 && queue.ready_blocks() == 1,
          "Metering changed whole-callback underrun behavior");
  SignalSnapshot snapshot;
  require(meter.try_read(snapshot) && snapshot.end_frame == 100, "Underrun advanced meter position");
  silent(snapshot, 1);
  require(queue.render(std::span(output).first(800), nullptr, false, &meter).frames == 400,
          "Underrun discarded queued audio");
  require(meter.try_read(snapshot) && snapshot.first_frame == 100 && snapshot.end_frame == 500,
          "First resumed window has the wrong source range");
  require(queue.render(std::span(output).first(800), nullptr, false, &meter).frames == 0,
          "Shortage consumed a partial callback");
  require(meter.try_read(snapshot) && snapshot.end_frame == 500, "Shortage moved the source position");
  silent(snapshot, 1);
  block = queue.begin_write();
  require(block != nullptr, "Queue could not accept replacement test data");
  fill(*block, 0.5F);
  queue.commit_write();
  require(queue.render(std::span(output).first(800), nullptr, false, &meter).frames == 400,
          "Rendering did not recover from underrun");
  require(meter.try_read(snapshot) && snapshot.first_frame == 500 && snapshot.end_frame == 900,
          "Recovery skipped or repeated source positions");
  near(snapshot.readings.output[0].peak, 0.5);
  near(snapshot.readings.output[0].rms, std::sqrt((112 * 0.0625 + 288 * 0.25) / 400));
}

struct OfflineOutput final : PlaybackOutput {
  BufferedPlayback &playback;
  bool running = false;
  std::int64_t frame = 0;
  explicit OfflineOutput(BufferedPlayback &source) : playback(source) {}
  void play() override { playback.settle_volumes(); running = true; }
  void pause() override { running = false; }
  void seek(std::int64_t target) override {
    playback.prepare_seek(target);
    const auto origin = playback.apply_pending_seek();
    require(origin.has_value(), "Seek did not prepare a bank");
    frame = *origin;
    playback.acknowledge_seek();
  }
  std::int64_t position_frames() const override { return frame; }
  bool finished() override { return playback.exhausted(); }
  void advance(std::size_t count) {
    std::array<float, 2048> output{};
    if (running) frame += playback.render(std::span(output).first(count * 2));
    else playback.silence_signals();
  }
};

void transport() {
  TempFolder folder;
  const auto source = folder.path / "Bass.wav";
  write_pcm_wav(source, 8000, 1, 16, 4000);
  {
    std::ofstream edit(source, std::ios::binary | std::ios::in);
    edit.seekp(44 + 2000 * 2);
    for (unsigned i = 0; i < 2000; ++i) write_little_endian(edit, 16384, 2);
  }
  fs::copy_file(source, folder.path / "Guide.wav");
  OfflineOutput *device = nullptr;
  Transport player(prepare_stems(folder.path), [&](BufferedPlayback &playback, double) {
    auto output = std::make_unique<OfflineOutput>(playback);
    device = output.get();
    return output;
  });
  silent(player.signal_levels(), 2);
  player.set_track_volume(0, 0);
  player.set_master_volume(0.5);
  player.play();
  silent(player.signal_levels(), 2);
  device->advance(100);
  silent(player.signal_levels(), 2);
  device->advance(300);
  auto levels = player.signal_levels();
  require(levels.readings.frames == 400 && levels.first_frame == 0 && levels.end_frame == 400,
          "Transport did not expose rendered source-frame readings");
  near(levels.readings.tracks[0].pre_fader[0].peak, 0.25);
  near(levels.readings.tracks[0].post_fader[0].peak, 0);
  near(levels.readings.tracks[1].pre_fader[0].peak, 0.25);
  near(levels.readings.output[0].peak, 0.125);
  const auto first_generation = levels.generation;
  player.pause();
  silent(player.signal_levels(), 2);
  require(player.snapshot().position_seconds == 0.05, "Meter read changed the paused position");
  player.play();
  silent(player.signal_levels(), 2);
  device->advance(200);
  player.seek(2500.0 / 8000);
  silent(player.signal_levels(), 2);
  device->advance(400);
  levels = player.signal_levels();
  require(levels.generation != first_generation && levels.first_frame == 2500 && levels.end_frame == 2900 &&
              levels.readings.frames == 400,
          "Seek retained stale levels or a partial window from the previous position");
  near(levels.readings.tracks[0].pre_fader[0].rms, 0.5);
  near(levels.readings.output[0].peak, 0.25);
  player.pause();
  player.seek(1500.0 / 8000);
  silent(player.signal_levels(), 2);
  player.stop();
  silent(player.signal_levels(), 2);
  require(player.signal_levels().end_frame == 0, "Stopped meter retained an old position");
  player.play();
  silent(player.signal_levels(), 2);
  device->advance(400);
  levels = player.signal_levels();
  require(levels.first_frame == 0 && levels.end_frame == 400, "Replay retained old source-frame metadata");
  near(levels.readings.output[0].peak, 0.125);
}

void ending() {
  TempFolder folder;
  write_pcm_wav(folder.path / "short.wav", 8000, 2, 16, 200);
  OfflineOutput *device = nullptr;
  Transport player(prepare_stems(folder.path), [&](BufferedPlayback &playback, double) {
    auto output = std::make_unique<OfflineOutput>(playback);
    device = output.get();
    return output;
  });
  player.set_master_volume(0.5);
  player.play();
  device->advance(512);
  const auto final = player.signal_levels();
  require(final.readings.frames == 200 && final.first_frame == 0 && final.end_frame == 200,
          "Final partial callback did not flush its measured frames");
  near(final.readings.output[0].rms, 0.125);
  near(final.readings.output[1].rms, 0.25);
  device->advance(512);
  require(player.snapshot().status == TransportStatus::ended, "Playback did not reach ended state");
  silent(player.signal_levels(), 1);
  player.play();
  silent(player.signal_levels(), 1);
  device->advance(512);
  const auto replay = player.signal_levels();
  require(replay.generation != final.generation && replay.readings.frames == 200 && replay.first_frame == 0,
          "Replay used the previous end-of-song reading");
}

void concurrent() {
  TempFolder folder;
  write_pcm_wav(folder.path / "Bass.wav", 8000, 1, 16, 16000);
  BufferedPlayback playback(prepare_stems(folder.path));
  playback.wait_until_ready();
  std::atomic<bool> done{false};
  std::jthread audio([&](std::stop_token stop) {
    std::array<float, 256> output{};
    while (!stop.stop_requested() && !playback.exhausted()) {
      playback.render(output);
      std::this_thread::sleep_for(50us);
    }
    done.store(true);
  });
  const auto deadline = std::chrono::steady_clock::now() + 5s;
  bool coherent = true;
  unsigned attempts = 0;
  while (!done.load() && std::chrono::steady_clock::now() < deadline) {
    SignalSnapshot levels;
    if (playback.try_read_signal_levels(levels) && levels.readings.frames != 0) {
      coherent = coherent && levels.end_frame - levels.first_frame == static_cast<std::int64_t>(levels.readings.frames) &&
          levels.readings.output[0].peak == 0.25 && levels.readings.output[0].rms == 0.25;
    }
    if (++attempts % 20 == 0) playback.invalidate_signal_levels();
    std::this_thread::yield();
  }
  audio.request_stop();
  audio.join();
  playback.rethrow_if_failed();
  require(coherent && playback.exhausted(), "Concurrent render, invalidation, and reads lost coherent meter data");
}
}

int main(int argc, char *argv[]) {
  try {
    if (argc != 2) throw std::runtime_error("Supply a signal playback test case");
    const std::string_view test(argv[1]);
    if (test == "timing") timing();
    else if (test == "underruns") underruns();
    else if (test == "transport") transport();
    else if (test == "ending") ending();
    else if (test == "concurrent") concurrent();
    else throw std::runtime_error("Unknown signal playback test case");
  } catch (const std::exception &error) {
    std::cerr << error.what() << '\n';
    return 1;
  }
}
