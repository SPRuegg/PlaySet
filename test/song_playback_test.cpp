#include "fixture_support.hpp"
#include "importing/artwork_fixture.hpp"
#include "songs/playback/song_configuration_capture.hpp"
#include "songs/playback/song_configuration_playback.hpp"
#include "songs/relinking/song_configuration_relink_playback.hpp"
#include "songs/files/song_file.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <fstream>
#include <iostream>
#include <iterator>
#include <stdexcept>
#include <string>
#include <string_view>

namespace {
using namespace playset;
using namespace playset::test;

void require(bool condition, const char *message) {
  if (!condition) throw std::runtime_error(message);
}
template <class Action> void rejects(Action action) {
  try { action(); } catch (const std::exception &) { return; }
  throw std::runtime_error("Invalid song restoration was accepted");
}

struct SilentOutput final : PlaybackOutput {
  BufferedPlayback &playback;
  bool running = false;
  std::int64_t position = 0;
  explicit SilentOutput(BufferedPlayback &source) : playback(source) {}
  void play() override { playback.settle_volumes(); running = true; }
  void pause() override { running = false; }
  void seek(std::int64_t frame) override {
    playback.prepare_seek(frame);
    const auto origin = playback.apply_pending_seek();
    require(origin.has_value(), "Seek was not ready");
    position = *origin;
    playback.acknowledge_seek();
  }
  std::int64_t position_frames() const override { return position; }
  bool finished() override { return playback.exhausted(); }
  std::array<float, 128> advance() {
    std::array<float, 128> samples{};
    if (running) position += playback.render(samples);
    return samples;
  }
};

struct OutputProbe {
  SilentOutput *output = nullptr;
  unsigned created = 0;
  double sample_rate = 0;
  Transport::OutputFactory factory() {
    return [this](BufferedPlayback &playback, double rate) {
      ++created;
      sample_rate = rate;
      auto device = std::make_unique<SilentOutput>(playback);
      output = device.get();
      return device;
    };
  }
};

struct Fixture {
  TempFolder folder;
  SongConfiguration song;
  Fixture() {
    write_pcm_wav(folder.path / "Bass.wav", 8000, 1, 16, 8000);
    write_pcm_wav(folder.path / "Piano.wav", 8000, 2, 16, 16000);
    write_pcm_wav(folder.path / "Guide.wav", 8000, 1, 16, 8000);
    OutputProbe probe;
    Transport transport(prepare_stems(folder.path), probe.factory());
    SongConfigurationCapture capture(transport, folder.path);
    song = capture.capture();
    std::reverse(song.tracks.begin(), song.tracks.end());
    song.tracks[0].volume = 0.4;
    song.tracks[0].solo = true;
    song.tracks[1].volume = 0;
    song.tracks[1].muted = true;
    song.tracks[2].volume = 0.7;
    song.tracks[2].muted = true;
    song.tracks[2].solo = true;
    song.master = {0.3, true};
    song.name = "  Saved Song Ω  ";
    song.key = "D♭ major";
    const auto cover = folder.path / "Album.png";
    song.artwork = make_song_artwork(cover, 32, 16);
    fs::remove(cover);
    song.timing.tempo_map = std::vector<TempoPoint>{{0, 120, TempoInterpolation::linear}, {2, 90}, {2, 100}};
    song.timing.time_signatures = std::vector<TimeSignaturePoint>{{0, 4, 4}, {2, 7, 8}};
    song.timing.sections = std::vector<SongSection>{{"section-7", "Verse", 0.125, 1}, {"section-3", "Verse", 1, 2}};
  }
};

void settings() {
  Fixture fixture;
  TempFolder files;
  const auto file = files.path / "Example.plsong";
  save_song_configuration(file, fixture.song);
  const auto saved = read_song_configuration(file);
  OutputProbe probe;
  auto transport = restore_song_configuration(saved, probe.factory());
  SongConfigurationCapture continuing(*transport, saved);
  require(serialize_song_configuration(continuing.capture()) == serialize_song_configuration(saved),
          "Reopening and capturing changed timing, section IDs, or saved settings");
  const auto state = transport->snapshot();
  require(state.status == TransportStatus::stopped && state.position_seconds == 0 &&
              state.duration_seconds == 2 && state.master_volume == 0.3 && state.master_muted &&
              !probe.output->running && probe.created == 1 && probe.sample_rate == 8000,
          "Restoration changed transport defaults, source rate, or master settings");
  const auto tracks = transport->tracks();
  for (std::size_t i = 0; i < tracks.size(); ++i) {
    const auto &expected = saved.tracks[i];
    require(tracks[i].id == i && tracks[i].name == expected.file.stem().string() &&
                tracks[i].volume == expected.volume && tracks[i].muted == expected.muted &&
                tracks[i].solo == expected.solo && transport->stems()[i].path.filename() == expected.file,
            "Settings were assigned to the wrong source or additive solos were lost");
  }
  transport->play();
  const auto muted = probe.output->advance();
  require(std::all_of(muted.begin(), muted.end(), [](float sample) { return sample == 0; }),
          "Restored master mute was not applied before playback");
  transport->stop();
  transport->set_master_muted(false);
  transport->play();
  const auto audible = probe.output->advance();
  require(std::abs(audible.front() - 0.03F) < 0.00001F,
          "Restored track/master levels, muted solo, or initial reader position were incorrect");
  transport->pause();
  transport->seek(0.5);
  transport->stop();
  require(transport->tracks()[2].muted && transport->tracks()[2].solo &&
              transport->snapshot().master_volume == 0.3,
          "Transport operations lost restored settings");
  require(serialize_song_configuration(saved) == serialize_song_configuration(fixture.song),
          "Restoration changed the caller's song or persistent IDs");
}

void verification() {
  Fixture fixture;
  OutputProbe probe;
  auto wrong = fixture.song;
  wrong.fingerprint.digest[0] ^= 1;
  rejects([&] { (void)restore_song_configuration(wrong, probe.factory()); });
  wrong = fixture.song;
  wrong.tracks[0].fingerprint->digest[0] ^= 1;
  rejects([&] { (void)restore_song_configuration(wrong, probe.factory()); });
  // The collection stays identical when filenames swap, but per-track associations differ.
  wrong = fixture.song;
  std::swap(wrong.tracks[0].file, wrong.tracks[2].file);
  rejects([&] { (void)restore_song_configuration(wrong, probe.factory()); });
  wrong = fixture.song;
  wrong.tracks[1].fingerprint = wrong.tracks[0].fingerprint;
  wrong.tracks[0].fingerprint.reset();
  rejects([&] { (void)restore_song_configuration(wrong, probe.factory()); });
  require(probe.created == 0, "Verification failures opened playback output");

  write_pcm_wav(fixture.folder.path / "Guide.wav", 8000, 2, 16, 4000);
  auto references = restore_song_configuration(fixture.song, probe.factory());
  require(references->stems()[1].frames == 4000, "A replaced valid reference was not loaded");
  TempFolder relocated;
  for (const auto &entry : fs::directory_iterator(fixture.folder.path))
    fs::copy_file(entry.path(), relocated.path / entry.path().filename());
  wrong = fixture.song;
  wrong.stem_folder = relocated.path;
  auto moved = restore_song_configuration(wrong, probe.factory());
  require(moved->stems()[0].path.parent_path() == fs::canonical(relocated.path),
          "Matching relocated stems could not be restored");
  TempFolder aliases;
  fs::create_directory_symlink(relocated.path, aliases.path / "stems");
  wrong.stem_folder = aliases.path / "stems";
  (void)restore_song_configuration(wrong, probe.factory());
}

void failures() {
  Fixture fixture;
  OutputProbe current_probe;
  auto current = restore_song_configuration(fixture.song, current_probe.factory());
  current->play();
  (void)current_probe.output->advance();
  auto *original = current.get();
  const auto before = current->snapshot();
  OutputProbe candidate;
  auto wrong = fixture.song;
  wrong.stem_folder /= "missing";
  rejects([&] { current = restore_song_configuration(wrong, candidate.factory()); });
  wrong = fixture.song;
  wrong.master.volume = 2;
  rejects([&] { current = restore_song_configuration(wrong, candidate.factory()); });
  wrong = fixture.song;
  wrong.timing.tempo_map->back().beat = -1;
  rejects([&] { current = restore_song_configuration(wrong, candidate.factory()); });
  wrong = fixture.song;
  wrong.timing.sections->back().id = wrong.timing.sections->front().id;
  rejects([&] { current = restore_song_configuration(wrong, candidate.factory()); });
  wrong = fixture.song;
  wrong.artwork->png.clear();
  rejects([&] { current = restore_song_configuration(wrong, candidate.factory()); });
  const auto guide = fixture.folder.path / "Guide.wav";
  const auto held = fixture.folder.path / "held";
  fs::rename(guide, held);
  rejects([&] { current = restore_song_configuration(fixture.song, candidate.factory()); });
  std::ofstream(guide) << "not audio";
  rejects([&] { current = restore_song_configuration(fixture.song, candidate.factory()); });
  fs::rename(held, guide);
  write_pcm_wav(fixture.folder.path / "Extra.wav", 8000, 1, 16, 8000);
  rejects([&] { current = restore_song_configuration(fixture.song, candidate.factory()); });
  fs::remove(fixture.folder.path / "Extra.wav");
  write_pcm_wav(guide, 44100, 1, 16, 8000);
  rejects([&] { current = restore_song_configuration(fixture.song, candidate.factory()); });
  write_pcm_wav(guide, 8000, 1, 16, 8000);
  write_pcm_wav(fixture.folder.path / "Bass.wav", 8000, 1, 16, 4000);
  rejects([&] { current = restore_song_configuration(fixture.song, candidate.factory()); });
  write_pcm_wav(fixture.folder.path / "Bass.wav", 8000, 1, 16, 8000);
  rejects([&] {
    current = restore_song_configuration(fixture.song, [](BufferedPlayback &, double)
        -> std::unique_ptr<PlaybackOutput> { throw std::runtime_error("Unavailable output"); });
  });
  const auto after = current->snapshot();
  require(candidate.created == 0 && current.get() == original && current_probe.output->running &&
              after.status == before.status && after.position_seconds == before.position_seconds &&
              after.master_volume == before.master_volume && current->tracks()[2].solo,
          "Failed restoration changed the current song, position, settings, or output");
  (void)current_probe.output->advance();
  require(current->snapshot().position_seconds > after.position_seconds,
          "Existing playback did not continue after a failed load");
}

std::string contents(const fs::path &file) {
  std::ifstream input(file, std::ios::binary);
  return {std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>()};
}

void relink_settings() {
  Fixture fixture;
  TempFolder replacement, files;
  const auto file = files.path / "Saved.plsong";
  save_song_configuration(file, fixture.song);
  const auto before = contents(file);
  fs::copy_file(fixture.folder.path / "Piano.wav", replacement.path / "Zebra.wav");
  fs::copy_file(fixture.folder.path / "Bass.wav", replacement.path / "Apple.wav");
  write_pcm_wav(replacement.path / "MD Cues.wav", 8000, 2, 16, 4000);
  fs::remove_all(fixture.folder.path);

  OutputProbe probe;
  auto relinked = restore_relinked_song_configuration(read_song_configuration(file), replacement.path, probe.factory());
  auto expected = fixture.song;
  expected.stem_folder = fs::canonical(replacement.path);
  expected.tracks[0].file = "Zebra.wav";
  expected.tracks[1].file = "MD Cues.wav";
  expected.tracks[2].file = "Apple.wav";
  require(serialize_song_configuration(relinked.configuration) == serialize_song_configuration(expected),
      "Relinking changed saved identities, order, or mixer settings");
  const auto state = relinked.transport->snapshot();
  require(state.status == TransportStatus::stopped && state.position_seconds == 0 && state.duration_seconds == 2 &&
      state.master_volume == fixture.song.master.volume && state.master_muted && !probe.output->running &&
      probe.created == 1 && probe.sample_rate == 8000, "Relinked playback did not start stopped with saved settings");
  const auto tracks = relinked.transport->tracks();
  for (std::size_t index = 0; index < expected.tracks.size(); ++index) {
    const auto &track = expected.tracks[index];
    require(relinked.transport->stems()[index].path.filename() == track.file && tracks[index].id == index &&
        tracks[index].volume == track.volume && tracks[index].muted == track.muted && tracks[index].solo == track.solo,
        "Relinked playback assigned settings to the wrong source");
  }
  relinked.transport->play();
  const auto muted = probe.output->advance();
  require(std::all_of(muted.begin(), muted.end(), [](float sample) { return sample == 0; }),
      "Relinked master mute was not applied before playback");
  relinked.transport->stop();
  relinked.transport->set_master_muted(false);
  relinked.transport->play();
  require(std::abs(probe.output->advance().front() - 0.03F) < 0.00001F,
      "Relinked playback used the wrong readers, position, or mixer settings");
  relinked.transport->stop();
  relinked.transport->set_master_muted(true);
  require(contents(file) == before, "Relinking wrote to the saved configuration");
  SongConfigurationCapture capture(*relinked.transport, relinked.configuration);
  save_song_configuration(file, capture.capture());
  const auto reopened = read_song_configuration(file);
  require(serialize_song_configuration(reopened) == serialize_song_configuration(expected),
      "Saving relinked playback regenerated IDs, lost settings, or saved old source locations");
  OutputProbe reopened_probe;
  auto restored = restore_song_configuration(reopened, reopened_probe.factory());
  require(restored->snapshot().status == TransportStatus::stopped && restored->tracks()[0].volume == 0.4 &&
      restored->stems()[1].frames == 4000, "Saved relinked playback could not be reopened");
}

void relink_duplicates(const fs::path &source = {}) {
  TempFolder original, replacement;
  const auto extension = source.empty() ? ".wav" : ".m4a";
  const auto first = std::string("First") + extension, second = std::string("Second") + extension;
  const auto renamed = std::string("Renamed") + extension;
  if (source.empty()) write_pcm_wav(original.path / first, 8000, 1, 16, 8000);
  else fs::copy_file(source, original.path / first);
  fs::copy_file(original.path / first, original.path / second);
  OutputProbe initial;
  Transport transport(prepare_stems(original.path), initial.factory());
  SongConfigurationCapture capture(transport, original.path);
  auto song = capture.capture();
  std::reverse(song.tracks.begin(), song.tracks.end());
  song.tracks[0].volume = 0.125;
  song.tracks[0].muted = true;
  song.tracks[0].solo = true;
  song.tracks[1].volume = 0.75;
  song.tracks[1].solo = true;
  song.master = {0.5, false};
  fs::copy_file(original.path / first, replacement.path / first);
  fs::copy_file(original.path / second, replacement.path / renamed);
  fs::remove_all(original.path);
  OutputProbe probe;
  auto result = restore_relinked_song_configuration(song, replacement.path, probe.factory(), VolumeSmoothing::linear);
  auto expected = song;
  expected.stem_folder = fs::canonical(replacement.path);
  expected.tracks[0].file = renamed;
  require(serialize_song_configuration(result.configuration) == serialize_song_configuration(expected) &&
      result.transport->stems()[0].path.filename() == renamed &&
      result.transport->stems()[1].path.filename() == first && result.transport->tracks()[0].volume == 0.125 &&
      result.transport->tracks()[0].muted && result.transport->tracks()[0].solo &&
      result.transport->tracks()[1].volume == 0.75 && result.transport->tracks()[1].solo &&
      result.transport->snapshot().status == TransportStatus::stopped && !probe.output->running,
      "Duplicate replacement sources lost identity, order, mute, solo, or volume settings");
}

void relink_failures() {
  Fixture fixture;
  OutputProbe original_probe;
  auto current = restore_relinked_song_configuration(fixture.song, fixture.folder.path, original_probe.factory());
  current.transport->play();
  (void)original_probe.output->advance();
  auto *original = current.transport.get();
  const auto before = current.transport->snapshot();
  const auto saved = serialize_song_configuration(current.configuration);
  TempFolder replacement;
  for (const auto &entry : fs::directory_iterator(fixture.folder.path))
    fs::copy_file(entry.path(), replacement.path / entry.path().filename());
  OutputProbe candidate;
  auto invalid = fixture.song;
  invalid.fingerprint.digest[0] ^= 1;
  rejects([&] { current = restore_relinked_song_configuration(invalid, replacement.path, candidate.factory()); });
  rejects([&] { current = restore_relinked_song_configuration(fixture.song, replacement.path / "Missing", candidate.factory()); });
  write_pcm_wav(replacement.path / "Extra.wav", 8000, 1, 16, 8000);
  rejects([&] { current = restore_relinked_song_configuration(fixture.song, replacement.path, candidate.factory()); });
  fs::remove(replacement.path / "Extra.wav");
  require(candidate.created == 0, "An invalid replacement created playback output");
  rejects([&] {
    current = restore_relinked_song_configuration(fixture.song, replacement.path,
        [](BufferedPlayback &, double) -> std::unique_ptr<PlaybackOutput> {
          throw std::runtime_error("Unavailable output");
        });
  });
  for (const auto *name : {"Bass.wav", "Guide.wav"}) {
    rejects([&] {
      current = restore_relinked_song_configuration(fixture.song, replacement.path,
          [&](BufferedPlayback &audio, double rate) {
            auto output = candidate.factory()(audio, rate);
            const auto temporary = replacement.path / "temporary";
            fs::copy_file(replacement.path / name, temporary);
            fs::rename(temporary, replacement.path / name);
            return output;
          });
    });
  }
  const auto after = current.transport->snapshot();
  require(current.transport.get() == original && original_probe.output->running &&
      after.status == before.status && after.position_seconds == before.position_seconds &&
      after.master_volume == before.master_volume && after.master_muted == before.master_muted &&
      serialize_song_configuration(current.configuration) == saved,
      "Failed relinking changed the current playback or configuration");
  (void)original_probe.output->advance();
  require(current.transport->snapshot().position_seconds > after.position_seconds,
      "Playback did not continue after failed relinking");
}

void compressed(const fs::path &fixture) {
  TempFolder folder;
  fs::copy_file(fixture, folder.path / "Bass.m4a");
  fs::copy_file(fixture, folder.path / "Piano.m4a");
  OutputProbe initial;
  Transport original(prepare_stems(folder.path), initial.factory());
  SongConfigurationCapture capture(original, folder.path);
  auto song = capture.capture();
  song.tracks[0].volume = 0.125;
  std::reverse(song.tracks.begin(), song.tracks.end());
  OutputProbe restored;
  auto transport = restore_song_configuration(song, restored.factory());
  require(transport->snapshot().status == TransportStatus::stopped &&
              transport->tracks()[1].volume == 0.125 && transport->tracks()[0].name == "Piano" &&
              song.tracks[0].fingerprint == song.tracks[1].fingerprint,
          "Compressed duplicate stems lost track association or mixer settings");
}
}

int main(int argc, char *argv[]) {
  try {
    if (argc < 2) throw std::runtime_error("Supply a song playback test case");
    const std::string_view test(argv[1]);
    if (test == "settings") settings();
    else if (test == "verification") verification();
    else if (test == "failures") failures();
    else if (test == "compressed" && argc == 3) compressed(argv[2]);
    else if (test == "relink_settings") relink_settings();
    else if (test == "relink_failures") relink_failures();
    else if (test == "relink_duplicates") relink_duplicates();
    else if (test == "relink_compressed" && argc == 3) relink_duplicates(argv[2]);
    else throw std::runtime_error("Unknown song playback test case");
  } catch (const std::exception &error) {
    std::cerr << error.what() << '\n';
    return 1;
  }
}
