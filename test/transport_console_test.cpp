#include "console/transport_console.hpp"
#include "fixture_support.hpp"
#include "playback/transport/transport.hpp"

#include <array>
#include <exception>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <string>

namespace {
void require(bool condition, const char *message) {
  if (!condition) throw std::runtime_error(message);
}
class MeterOutput final : public playset::PlaybackOutput {
public:
  explicit MeterOutput(playset::BufferedPlayback &playback) : playback_(playback) {}
  void play() override { playback_.settle_volumes(); }
  void pause() override { playback_.silence_signals(); }
  void seek(std::int64_t frame) override {
    playback_.prepare_seek(frame);
    const auto origin = playback_.apply_pending_seek();
    require(origin.has_value(), "Meter test could not apply seek");
    frame_ = *origin;
    playback_.acknowledge_seek();
  }
  std::int64_t position_frames() const override { return frame_; }
  bool finished() override { return playback_.exhausted(); }
  void advance() {
    std::array<float, 800> output{};
    frame_ += playback_.render(output);
  }
private:
  playset::BufferedPlayback &playback_;
  std::int64_t frame_ = 0;
};

void check_meters() {
  playset::test::TempFolder folder;
  for (unsigned id = 0; id < 5; ++id)
    playset::test::write_pcm_wav(folder.path / (std::to_string(id) + ".wav"), 8000, 1, 16, 4000);
  MeterOutput *device = nullptr;
  auto current = std::make_unique<playset::Transport>(playset::prepare_stems(folder.path),
      [&](playset::BufferedPlayback &playback, double) {
        auto output = std::make_unique<MeterOutput>(playback);
        device = output.get();
        return output;
      });
  auto &transport = *current;
  auto inspect = [&] {
    std::istringstream commands("meters\nquit\n");
    std::ostringstream output, errors;
    const auto before = transport.snapshot();
    playset::run_transport_console(current, commands, output, errors);
    const auto after = transport.snapshot();
    require(errors.str().empty(), "Valid meters command failed");
    require(before.position_seconds == after.position_seconds && before.status == after.status &&
                before.master_volume == after.master_volume && before.master_muted == after.master_muted,
            "Meter inspection changed transport state");
    return output.str();
  };
  const std::string zero = "output: peak=[0, 0] rms=[0, 0] clipped-samples=0";
  require(inspect().find(zero) != std::string::npos, "Stopped console meters were active");
  transport.play();
  device->advance();
  const auto active = inspect();
  require(active.find("frames=400 source=[0, 400)") != std::string::npos,
          "Meter command omitted its source range or measured frame count");
  require(active.find("track 4: pre-fader peak=[0.25, 0.25] rms=[0.25, 0.25] post-fader peak=[0.25, 0.25] rms=[0.25, 0.25]") != std::string::npos,
          "Meter command omitted a track or confused measurement points");
  require(active.find("output: peak=[1.25, 1.25] rms=[1.25, 1.25] clipped-samples=800") != std::string::npos,
          "Console hid output clipping or reported limited levels");
  require(inspect() == active, "Repeated meter inspection consumed a reading");
  transport.pause();
  require(inspect().find(zero) != std::string::npos, "Paused console meters were active");
  transport.set_track_volume(0, 0);
  transport.set_track_muted(1, true);
  transport.set_track_solo(2, true);
  transport.set_master_volume(0.5);
  transport.play();
  device->advance();
  const auto adjusted = inspect();
  for (unsigned id : {0, 1, 3, 4}) {
    require(adjusted.find("track " + std::to_string(id) +
                ": pre-fader peak=[0.25, 0.25] rms=[0.25, 0.25] post-fader peak=[0, 0] rms=[0, 0]")
                != std::string::npos,
            "Console lost pre-fader signal when volume, mute, or solo silenced a track");
  }
  require(adjusted.find("output: peak=[0.125, 0.125] rms=[0.125, 0.125] clipped-samples=0") != std::string::npos,
          "Console readings did not follow track and master controls");
  const auto tracks = transport.tracks();
  require(tracks[0].volume == 0 && tracks[1].muted && tracks[2].solo,
          "Meter inspection changed track settings");
  transport.stop();
  require(inspect().find(zero) != std::string::npos, "Stop retained console signal levels");
}
}

int main() {
  try {
    check_meters();
    playset::test::TempFolder folder;
    playset::test::write_pcm_wav(folder.path / "Bass.wav", 48000, 1, 16, 48000);
    auto transport = std::make_unique<playset::Transport>(playset::prepare_stems(folder.path));
    std::istringstream commands("mute 0 maybe\nvolume 0 0.5\nmute 0 on\ntracks\n");
    std::ostringstream output, errors;
    playset::run_transport_console(transport, commands, output, errors);
    require(commands.eof(), "Console did not return when input ended");
    require(errors.str() == "PlaySet: Choose on or off.\n", "Command error used the wrong stream");
    require(output.str().find("PlaySet:") == std::string::npos, "Error leaked into normal output");
    require(output.str().find("0: Bass volume=0.5 mute=on solo=off") != std::string::npos,
            "Console did not continue after a rejected command");
    require(transport->tracks()[0].muted, "Console did not update the supplied transport");

    std::istringstream next_commands("mute 0 off\nquit\nvolume 0 1\n");
    std::ostringstream next_output, next_errors;
    playset::run_transport_console(transport, next_commands, next_output, next_errors);
    require(next_errors.str().empty(), "Second console invocation failed");
    const auto track = transport->tracks()[0];
    require(!track.muted && track.volume == 0.5, "Quit reset settings or ran a later command");
    std::string remaining;
    std::getline(next_commands, remaining);
    require(remaining == "volume 0 1", "Quit consumed commands beyond its own line");
    require(next_output.str().find("Commands:") != std::string::npos,
            "Second invocation did not write help to its supplied output");

    std::istringstream master_commands(
        "master-volume 0\nmaster-mute on\nmaster-volume 1\nmaster-volume 0.25\n"
        "master-mute off\nmaster-mute off\nstatus\nquit\n");
    std::ostringstream master_output, master_errors;
    playset::run_transport_console(transport, master_commands, master_output, master_errors);
    const auto master = transport->snapshot();
    require(master_errors.str().empty() && master.master_volume == 0.25 && !master.master_muted,
            "Master commands failed or toggled instead of setting a state");
    require(master_output.str().find("master-volume=0.25 master-mute=off") != std::string::npos,
            "Status omitted requested master settings");
    require(transport->tracks()[0].volume == 0.5 && !transport->tracks()[0].muted,
            "Master console commands changed track settings");
  } catch (const std::exception &error) {
    std::cerr << error.what() << '\n';
    return 1;
  }
}
