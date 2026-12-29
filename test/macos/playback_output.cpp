#include "playback_output.hpp"
#include "playback/output/audio_output.hpp"

#include <atomic>
#include <algorithm>
#include <array>
#include <chrono>
#include <stdexcept>
#include <thread>

namespace {
std::atomic<std::int64_t> clock_frames{0};
std::atomic<bool> output_finished{false};
std::atomic<bool> fail_output{false};
std::atomic<std::size_t> requested_render_frames{0};

class SilentOutput final : public playset::PlaybackOutput {
public:
  explicit SilentOutput(playset::BufferedPlayback &playback) : playback_(playback) {}
  void play() override {
    playback_.settle_volumes();
    if (running_) return;
    started_ = clock_frames.load();
    output_finished = false;
    running_ = true;
  }
  void pause() override {
    frame_ = position_frames();
    running_ = false;
  }
  void seek(std::int64_t frame) override {
    playback_.prepare_seek(frame);
    const auto origin = playback_.apply_pending_seek();
    if (!origin) throw std::runtime_error("Seek bank missing.");
    frame_ = *origin;
    started_ = clock_frames.load();
    output_finished = false;
    playback_.acknowledge_seek();
  }
  std::int64_t position_frames() const override {
    return frame_ + (running_ ? clock_frames.load() - started_ : 0);
  }
  bool finished() override {
    auto remaining = requested_render_frames.exchange(0);
    if (running_ && remaining > 0) {
      std::array<float, 1024> output{};
      const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
      while (remaining > 0) {
        const auto frames = std::min(remaining, output.size() / 2);
        const auto rendered = playback_.render(std::span(output).first(frames * 2));
        remaining -= rendered;
        clock_frames.fetch_add(static_cast<std::int64_t>(rendered));
        if (rendered == 0) {
          playback_.rethrow_if_failed();
          if (std::chrono::steady_clock::now() >= deadline)
            throw std::runtime_error("Offline output could not render the requested frames.");
          std::this_thread::yield();
        }
      }
    }
    return output_finished.load();
  }
private:
  playset::BufferedPlayback &playback_;
  std::int64_t frame_ = 0, started_ = 0;
  bool running_ = false;
};
}

namespace playset {
std::unique_ptr<PlaybackOutput> make_audio_output(BufferedPlayback &playback, double) {
  if (fail_output.exchange(false)) throw std::runtime_error("Test output unavailable.");
  return std::make_unique<SilentOutput>(playback);
}
namespace test {
void advance_native_output(std::int64_t frames) { clock_frames.fetch_add(frames); }
void finish_native_output() { output_finished = true; }
void fail_next_native_output() { fail_output = true; }
void render_native_output(std::size_t frames) { requested_render_frames = frames; }
}
}
