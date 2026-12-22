#include "playback_output.hpp"
#include "playback/output/audio_output.hpp"

#include <atomic>
#include <stdexcept>

namespace {
std::atomic<std::int64_t> clock_frames{0};
std::atomic<bool> output_finished{false};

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
  bool finished() override { return output_finished.load(); }
private:
  playset::BufferedPlayback &playback_;
  std::int64_t frame_ = 0, started_ = 0;
  bool running_ = false;
};
}

namespace playset {
std::unique_ptr<PlaybackOutput> make_audio_output(BufferedPlayback &playback, double) {
  return std::make_unique<SilentOutput>(playback);
}
namespace test {
void advance_native_output(std::int64_t frames) { clock_frames.fetch_add(frames); }
void finish_native_output() { output_finished = true; }
}
}
