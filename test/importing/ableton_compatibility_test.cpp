#include "importing/song_import.hpp"
#include "importing/timing/tempo_map.hpp"
#include "playback/transport/transport.hpp"

#include <array>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <string>
#include <utility>

namespace {
using namespace playset;
namespace fs = std::filesystem;

void require(bool condition, const char *message) {
  if (!condition) throw std::runtime_error(message);
}

void near(double actual, double expected) {
  require(std::isfinite(actual) && std::abs(actual - expected) < 1e-9,
      "Imported timing does not match the fixture's expected position");
}

class StoppedOutput final : public PlaybackOutput {
public:
  void play() override { throw std::runtime_error("Imported playback must not start automatically"); }
  void pause() override {}
  void seek(std::int64_t) override { throw std::runtime_error("Imported playback must begin at frame zero"); }
  std::int64_t position_frames() const override { return 0; }
  bool finished() override { return false; }
};

void verify(const fs::path &file, unsigned features) {
  auto imported = import_song(file);
  const bool locators = features & 1;
  const bool tempo_changes = features & 2;
  const bool meter_changes = features & 4;
  require(imported.warnings.empty(), "Valid structural fixture produced warnings");
  require(imported.audio.stems.size() == 2 && imported.audio.sample_rate == 8000,
      "Import lost stems or changed their sample rate");
  near(imported.audio.duration_seconds, 4);
  const std::array<std::int64_t, 2> frames{32000, 24000};
  const std::array<std::uint32_t, 2> channels{1, 2};
  for (std::size_t i = 0; i < imported.audio.stems.size(); ++i) {
    auto &stem = imported.audio.stems[i];
    require(stem.info().frames == frames[i] && stem.info().channels == channels[i],
        "Import changed source order, length, or channels");
    std::array<float, 2> samples{};
    require(stem.read(samples) == 1, "Imported stem did not decode");
    near(samples[0], 0.25);
    near(samples[1], i == 0 ? 0.25 : -0.5);
    stem.seek(0);
  }

  const auto &timing = imported.timing;
  require(timing.tempo_map.size() == (tempo_changes ? 4 : 1), "Tempo map changes or crop boundaries differ");
  near(timing.tempo_map.front().beat, 0);
  near(timing.tempo_map.front().bpm, 120);
  if (tempo_changes) {
    near(timing.tempo_map[1].beat, 2);
    near(timing.tempo_map[1].bpm, 120);
    near(timing.tempo_map[2].beat, 2);
    near(timing.tempo_map[2].bpm, 60);
    near(timing.tempo_map[3].beat, 5);
    near(timing.tempo_map[3].bpm, 60);
  }
  const TempoMap tempo(timing.tempo_map);
  near(tempo.seconds_at(tempo_changes ? 5 : 8), 4);
  near(tempo.bpm_at(3), tempo_changes ? 60 : 120);

  require(timing.time_signatures.size() == (meter_changes ? 3 : 1),
      "Time-signature changes were missed or invented");
  const auto &initial_meter = timing.time_signatures.front();
  near(initial_meter.beat, 0);
  require(initial_meter.numerator == 4 && initial_meter.denominator == 4, "Initial meter changed");
  if (meter_changes) {
    near(timing.time_signatures[1].beat, 2);
    near(timing.time_signatures[2].beat, 4);
    require(timing.time_signatures[1].numerator == 3 && timing.time_signatures[1].denominator == 4 &&
        timing.time_signatures[2].numerator == 7 && timing.time_signatures[2].denominator == 8,
        "Changed meters were decoded incorrectly");
  }

  require(timing.locators.size() == (locators ? 5 : 0), "Locators were missed, invented, or not filtered");
  require(timing.sections.size() == (locators ? 3 : 0), "Section derivation lost or invented sections");
  if (locators) {
    const std::array<std::string, 5> names{"Chorus", "Start & Ω", "Chorus", "End", " "};
    const std::array<double, 5> beats{3, 0, 1, tempo_changes ? 5.0 : 8.0, 0.5};
    const std::array<double, 5> seconds{tempo_changes ? 2.0 : 1.5, 0, 0.5, 4, 0.25};
    for (std::size_t i = 0; i < names.size(); ++i) {
      require(timing.locators[i].name == names[i], "Locator names or source order changed");
      near(timing.locators[i].beat, beats[i]);
      near(timing.locators[i].position_seconds, seconds[i]);
    }
    const auto &sections = timing.sections;
    require(sections[0].name == "Start & Ω" && sections[1].name == "Chorus" && sections[2].name == "Chorus",
        "Section sorting or repeated names changed");
    near(sections[0].start_seconds, 0);
    near(sections[0].end_seconds, 0.5);
    near(sections[1].start_seconds, 0.5);
    near(sections[1].end_seconds, seconds[0]);
    near(sections[2].start_seconds, seconds[0]);
    near(sections[2].end_seconds, 4);
  }

  Transport transport(std::move(imported.audio), [](BufferedPlayback &, double) -> std::unique_ptr<PlaybackOutput> {
    return std::make_unique<StoppedOutput>();
  });
  const auto state = transport.snapshot();
  require(state.status == TransportStatus::stopped, "Imported playback was not stopped");
  near(state.position_seconds, 0);
  near(state.duration_seconds, 4);
}

} // namespace

int main(int argc, char **argv) {
  fs::path current;
  try {
    if (argc != 2) throw std::invalid_argument("Choose a generated layout fixture folder");
    const fs::path folder = argv[1];
    for (unsigned features = 0; features < 8; ++features) {
      current = folder / ("case-" + std::to_string(features) + ".als");
      verify(current, features);
    }
    for (const auto &[file, features] : std::array{
        std::pair{"manual.als", 0U}, std::pair{"without-locators.als", 0U},
        std::pair{"plain-xml.als", 7U}, std::pair{"without-version.als", 7U}}) {
      current = folder / file;
      verify(current, features);
    }
  } catch (const std::exception &error) {
    std::cerr << current << ": " << error.what() << '\n';
    return 1;
  }
}
