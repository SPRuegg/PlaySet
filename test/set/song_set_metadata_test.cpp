#include "../fixture_support.hpp"
#include "../importing/artwork_fixture.hpp"
#include "importing/ableton/ableton_project.hpp"
#include "set/song_set.hpp"
#include "songs/playback/song_configuration_capture.hpp"
#include "songs/playback/song_configuration_playback.hpp"
#include "songs/files/song_file.hpp"

#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string_view>
#include <utility>

namespace {
using namespace playset;
using namespace playset::test;

const SongConfiguration &saved_song(const SetEntry &entry) {
  return std::get<SongConfiguration>(entry.configuration);
}

void require(bool condition, const char *message) {
  if (!condition) throw std::runtime_error(message);
}

template <class Exception, class Action> void rejects(Action action) {
  try { action(); } catch (const Exception &) { return; }
  throw std::runtime_error("Invalid set metadata operation was accepted");
}

struct SilentOutput final : PlaybackOutput {
  BufferedPlayback &playback;
  std::int64_t position = 0;
  explicit SilentOutput(BufferedPlayback &source) : playback(source) {}
  void play() override { playback.settle_volumes(); }
  void pause() override {}
  void seek(std::int64_t frame) override {
    playback.prepare_seek(frame);
    const auto origin = playback.apply_pending_seek();
    require(origin.has_value(), "Seek was not ready");
    position = *origin;
    playback.acknowledge_seek();
  }
  std::int64_t position_frames() const override { return position; }
  bool finished() override { return playback.exhausted(); }
};

std::unique_ptr<PlaybackOutput> output(BufferedPlayback &playback, double) {
  return std::make_unique<SilentOutput>(playback);
}

SongConfiguration capture(PreparedSong audio, SongConfigurationTiming timing = {},
                          std::optional<SongArtwork> artwork = std::nullopt) {
  const auto folder = audio.stems.front().info().path.parent_path();
  Transport transport(std::move(audio), output);
  SongConfigurationCapture capture(transport, folder, std::move(timing), std::move(artwork));
  return capture.capture();
}

void same(const SetEntry &entry, const SongConfiguration &expected) {
  require(serialize_song_configuration(saved_song(entry)) == serialize_song_configuration(expected),
          "An entry changed song identities, source associations, timing, artwork, or mixer settings");
}

SongConfigurationTiming timing() {
  SongConfigurationTiming value;
  value.tempo_map = {{0, 120, TempoInterpolation::linear}, {2, 90}, {2, 100}};
  value.time_signatures = {{0, 4, 4}, {2, 7, 8}};
  value.sections = {{"section-42", "Verse", 0, 0.5}, {"section-7", "Chorus", 0.5, 1},
                     {"section-19", "Verse", 1, 2}};
  return value;
}

void audio_metadata() {
  TempFolder folder;
  write_pcm_wav(folder.path / "Bass.wav", 8000, 1, 16, 16000);
  auto supplied = timing();
  auto artwork = make_song_artwork(folder.path / "Album.png", 32, 16);
  const auto original_png = artwork.png;
  SongSet set(output);
  const auto first = set.add_and_activate(folder.path, prepare_stems(folder.path), supplied, artwork);
  supplied.tempo_map->front().bpm = 80;
  supplied.sections->front().name = "Different Verse";
  artwork.png.clear();
  std::filesystem::remove(folder.path / "Album.png");
  const auto second = set.add_and_activate(folder.path, prepare_stems(folder.path), supplied);
  const auto &retained = std::get<SetAudioConfiguration>(set.entry(first).configuration);
  const auto &other = std::get<SetAudioConfiguration>(set.entry(second).configuration);
  const auto restored = restore_song_timing(retained.timing);
  require(restored && restored->tempo_map.front().bpm == 120 &&
              restored->tempo_map.front().interpolation_to_next == TempoInterpolation::linear &&
              restored->time_signatures[1].numerator == 7 && restored->sections.size() == 3 &&
              restored->sections[0].id == "section-42" && restored->sections[2].name == "Verse" &&
              retained.artwork && retained.artwork->png == original_png &&
              other.timing.tempo_map->front().bpm == 80 && !other.artwork,
          "Audio entries shared metadata or lost imported timing and owned artwork");
  set.move(first, 1);
  set.activate(first);
  require(std::get<SetAudioConfiguration>(set.entry(first).configuration).artwork->png == original_png,
          "Switching an audio entry discarded its artwork");
  const auto empty = set.add_and_activate(folder.path, prepare_stems(folder.path));
  const auto &absent = std::get<SetAudioConfiguration>(set.entry(empty).configuration);
  require(!restore_song_timing(absent.timing) && !absent.artwork,
          "An audio entry inherited another entry's optional metadata");
}

void retention() {
  TempFolder folder;
  write_pcm_wav(folder.path / "Bass.wav", 8000, 1, 16, 16000);
  auto song = capture(prepare_stems(folder.path), timing(),
                      make_song_artwork(folder.path / "Album.png", 32, 16));
  song.name = "First entry Ω";
  song.key = "F♯ minor";
  const auto original = song;
  SongSet set(output);
  const auto first = set.add(folder.path, song);
  song.timing.tempo_map->front().bpm = 80;
  song.timing.sections->front().name = "Different Verse";
  song.artwork.reset();
  song.name = "Second entry Ω";
  song.key = "A major";
  const auto second = set.add(folder.path, song);
  const auto second_original = song;
  song.timing.sections->clear();
  song.tracks[0].volume = 0;
  std::filesystem::remove(folder.path / "Album.png");
  same(set.entry(first), original);
  same(set.entry(second), second_original);

  set.activate(first);
  set.transport()->set_track_volume(0, 0.25);
  set.transport()->set_track_muted(0, true);
  set.transport()->set_track_solo(0, true);
  set.transport()->set_master_volume(0.5);
  set.transport()->set_master_muted(true);
  auto *const active = set.transport();
  set.activate(first);
  require(set.transport() == active, "Reselecting an entry with artwork replaced its transport");
  same(set.entry(first), original);
  set.activate(second);
  auto edited = original;
  edited.tracks[0].volume = 0.25;
  edited.tracks[0].muted = true;
  edited.tracks[0].solo = true;
  edited.master = {0.5, true};
  same(set.entry(first), edited);
  same(set.entry(second), second_original);
  set.move(first, 1);
  set.activate(first);
  require(set.transport()->tracks()[0].muted && set.transport()->snapshot().master_muted,
          "Restoring metadata lost independent mixer settings");
  same(set.entry(first), edited);
  set.remove(second);
  same(set.entry(first), edited);

  for (auto partial : {SongConfigurationTiming{}, SongConfigurationTiming{std::nullopt, std::nullopt,
                                                                        std::vector<SongSection>{}}}) {
    auto plain = original;
    plain.timing = std::move(partial);
    plain.artwork.reset();
    plain.name.reset();
    plain.key.reset();
    const auto id = set.add(folder.path, plain);
    set.activate(id);
    same(set.entry(id), plain);
    const auto restored = restore_song_timing(saved_song(set.entry(id)).timing);
    require(!saved_song(set.entry(id)).name && !saved_song(set.entry(id)).key &&
                !saved_song(set.entry(id)).artwork &&
                (!restored || (restored->tempo_map.empty() && restored->time_signatures.empty() &&
                               restored->sections.empty())),
            "A song without metadata inherited another entry's information");
  }
}

void sources() {
  TempFolder folder;
  write_pcm_wav(folder.path / "Bass.wav", 8000, 1, 16, 16000);
  write_pcm_wav(folder.path / "Piano.wav", 8000, 2, 16, 16000);
  const auto collection = capture(prepare_stems(folder.path));
  std::vector<std::filesystem::path> files{folder.path / "Piano.wav"};
  const auto selected = capture(prepare_stems(files));
  SongSet set(output);
  const auto full = set.add(folder.path, collection);
  const auto subset = set.add(files, selected);
  files.clear();
  const auto saved = folder.path / "Song.plsong";
  save_song_configuration(saved, collection);
  const auto restored = read_song_configuration(saved);
  const auto saved_id = set.add(saved, restored);
  rejects<std::invalid_argument>([&] {
    (void)restore_song_configuration(restored, output, VolumeSmoothing::exponential,
                                      static_cast<SongSourceScope>(-1));
  });
  std::ofstream(folder.path / "Unselected.m4a") << "invalid audio";
  rejects<SongSourceError>([&] { (void)restore_song_configuration(restored, output); });
  for (const auto id : {full, subset, saved_id}) {
    set.activate(id);
    const auto expected = id == subset ? selected : collection;
    same(set.entry(id), expected);
    require(set.transport()->stems().size() == expected.tracks.size(),
            "Activation discovered unselected audio in the source folder");
  }
  require(std::get<std::vector<std::filesystem::path>>(set.entry(subset).source) ==
              std::vector<std::filesystem::path>{folder.path / "Piano.wav"} &&
              std::get<std::filesystem::path>(set.entry(saved_id).source) == saved,
          "An entry lost its original source selection");
  set.activate(subset);
  auto *const current = set.transport();
  std::filesystem::remove(folder.path / "Piano.wav");
  set.activate(subset);
  same(set.entry(subset), selected);
  rejects<SongSourceError>([&] { set.activate(full); });
  require(set.transport() == current && set.active_entry() == subset,
          "A missing selected source replaced current playback");
}

void write_set(const std::filesystem::path &file) {
  std::ofstream stream(file);
  stream << "<Ableton><LiveSet><Tracks><AudioTrack><DeviceChain><MainSequencer><Sample>"
      "<ArrangerAutomation><Events><AudioClip><CurrentStart Value=\"0\"/>"
      "<CurrentEnd Value=\"1\"/><IsWarped Value=\"false\"/>"
      "<Loop><LoopStart Value=\"0\"/><StartRelative Value=\"0\"/>"
      "<LoopEnd Value=\"1\"/><LoopOn Value=\"false\"/></Loop>"
      "<SampleRef><FileRef><RelativePathType Value=\"3\"/>"
      "<RelativePath Value=\"Stems/Bass.wav\"/></FileRef></SampleRef>"
      "</AudioClip></Events></ArrangerAutomation></Sample></MainSequencer></DeviceChain>"
      "</AudioTrack></Tracks><MasterTrack><MasterChain><Mixer>"
      "<Tempo><Manual Value=\"120\"/></Tempo><TimeSignature><Manual Value=\"201\"/>"
      "</TimeSignature></Mixer></MasterChain></MasterTrack>"
      "<Locators><Locators><Locator><Time Value=\"0\"/><Name Value=\"Verse\"/></Locator>"
      "<Locator><Time Value=\"1\"/><Name Value=\"Verse\"/></Locator></Locators></Locators>"
      "</LiveSet></Ableton>";
  if (!stream) throw std::runtime_error("Could not write set fixture");
}

void imported() {
  TempFolder folder;
  std::filesystem::create_directory(folder.path / "Stems");
  write_pcm_wav(folder.path / "Stems/Bass.wav", 8000, 1, 16, 8000);
  write_pcm_wav(folder.path / "Stems/Unselected.wav", 8000, 2, 16, 8000);
  write_set(folder.path / "Song.als");
  write_artwork(folder.path / "Album.png", 32, 16);
  auto project = import_ableton_project(folder.path);
  const auto project_config = capture(std::move(project.audio), capture_song_timing(project.timing), project.artwork);
  require(project_config.artwork && project_config.timing.sections->size() == 2 &&
              project_config.timing.sections->front().name == project_config.timing.sections->back().name,
          "Imported fixture lacks repeated sections or artwork");
  auto live_set = import_song(folder.path / "Song.als");
  const auto set_config = capture(std::move(live_set.audio), capture_song_timing(live_set.timing), live_set.artwork);
  SongSet set(output);
  const auto project_id = set.add(folder.path, project_config);
  const auto set_id = set.add(folder.path / "Song.als", set_config);
  const auto file = folder.path / "Saved.plsong";
  save_song_configuration(file, project_config);
  const auto saved_id = set.add(file, read_song_configuration(file));
  std::filesystem::remove(folder.path / "Song.als");
  std::filesystem::remove(folder.path / "Album.png");
  std::filesystem::remove(file);
  for (const auto id : {project_id, set_id, saved_id, project_id}) {
    set.activate(id);
    same(set.entry(id), id == set_id ? set_config : project_config);
    require(set.transport()->snapshot().status == TransportStatus::stopped &&
                set.transport()->snapshot().position_seconds == 0 && set.transport()->stems().size() == 1,
            "Imported entries did not restore their captured source selection stopped");
  }
  require(!saved_song(set.entry(set_id)).artwork && saved_song(set.entry(saved_id)).artwork,
          "Artwork leaked between direct and project imports");
}

void failures() {
  TempFolder folder;
  write_pcm_wav(folder.path / "Bass.wav", 8000, 1, 16, 16000);
  const auto song = capture(prepare_stems(folder.path), timing(),
                            make_song_artwork(folder.path / "Album.png", 32, 16));
  SongSet set(output);
  const auto id = set.add(folder.path, song);
  auto invalid = song;
  invalid.fingerprint.digest[0] ^= 1;
  const auto other = set.add(folder.path, invalid);
  auto wrong_track = song;
  wrong_track.tracks[0].fingerprint->digest[0] ^= 1;
  const auto wrong_track_id = set.add(folder.path, wrong_track);
  set.activate(id);
  set.transport()->play();
  auto *const current = set.transport();
  auto bad_timing = song;
  bad_timing.timing.tempo_map->front().bpm = 0;
  rejects<std::invalid_argument>([&] { (void)set.add(folder.path, bad_timing); });
  auto bad_artwork = song;
  bad_artwork.artwork->png.clear();
  rejects<std::invalid_argument>([&] { (void)set.add(folder.path, bad_artwork); });
  rejects<SongSourceError>([&] { set.activate(other); });
  rejects<SongSourceError>([&] { set.activate(wrong_track_id); });
  rejects<std::logic_error>([&] { set.remove(id); });
  same(set.entry(id), song);
  same(set.entry(other), invalid);
  same(set.entry(wrong_track_id), wrong_track);
  require(set.entries().size() == 3 && set.transport() == current && set.active_entry() == id &&
              current->snapshot().status == TransportStatus::playing,
          "A failed operation changed the active song or metadata");
}

void compressed(const std::filesystem::path &fixture) {
  TempFolder folder;
  const auto file = folder.path / "Bass.m4a";
  std::filesystem::copy_file(fixture, file);
  const std::vector<std::filesystem::path> files{file};
  const auto song = capture(prepare_stems(files));
  SongSet set(output);
  const auto first = set.add(files, song);
  const auto second = set.add(files, song);
  std::ofstream(folder.path / "Unselected.wav") << "invalid audio";
  set.activate(first);
  set.transport()->set_track_volume(0, 0.25);
  set.activate(second);
  same(set.entry(second), song);
  set.activate(first);
  require(set.transport()->tracks()[0].volume == 0.25 &&
              set.transport()->stems()[0].format == StemFormat::m4a,
          "Compressed sources lost their independent settings or format");
}

} // namespace

int main(int argc, char **argv) {
  try {
    if (argc < 2) throw std::runtime_error("Expected a set metadata test case");
    const std::string_view test = argv[1];
    if (test == "audio") audio_metadata();
    else if (test == "retention") retention();
    else if (test == "sources") sources();
    else if (test == "imported") imported();
    else if (test == "failures") failures();
    else if (test == "compressed" && argc == 3) compressed(argv[2]);
    else throw std::runtime_error("Unknown set metadata test case");
    return 0;
  } catch (const std::exception &error) {
    std::cerr << error.what() << '\n';
    return 1;
  }
}
