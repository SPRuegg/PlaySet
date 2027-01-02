#include "fixture_support.hpp"
#include "songs/relinking/song_configuration_relink.hpp"
#include "songs/files/song_file.hpp"

#include <fstream>
#include <iostream>
#include <iterator>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace {
using namespace playset;
using namespace playset::test;

void require(bool condition, const char *message) {
  if (!condition) throw std::runtime_error(message);
}

template <typename Action>
void rejects(Action action, std::string_view expected = {}) {
  try { action(); }
  catch (const std::exception &error) {
    require(expected.empty() || std::string_view(error.what()).find(expected) != std::string_view::npos,
        "Unexpected relinking failure");
    return;
  }
  throw std::runtime_error("Invalid replacement stems were accepted");
}

SongConfiguration configuration(const fs::path &folder, const std::vector<std::string> &names) {
  std::vector<fs::path> paths;
  for (const auto &name : names) paths.push_back(fs::canonical(folder / name));
  const auto identified = fingerprint_stems(paths);
  SongConfiguration song;
  song.id = "saved-song";
  song.stem_folder = fs::canonical(folder);
  song.fingerprint = identified.fingerprint;
  song.master = {0.375, true};
  for (std::size_t index = 0; index < names.size(); ++index) {
    std::optional<StemFingerprint> fingerprint;
    for (const auto &stem : identified.stems) if (stem.path == paths[index]) fingerprint = stem.fingerprint;
    song.tracks.push_back({"persistent-" + std::to_string(index), names[index], fingerprint,
        static_cast<double>(index + 1) / names.size(), index % 2 == 0, index % 3 != 0});
  }
  return song;
}

void expect_locations(const SongConfiguration &original, const SongConfiguration &actual,
                       const fs::path &folder, const std::vector<std::string> &names) {
  auto expected = original;
  expected.stem_folder = fs::canonical(folder);
  require(names.size() == expected.tracks.size(), "Invalid expected track count");
  for (std::size_t index = 0; index < names.size(); ++index) expected.tracks[index].file = names[index];
  require(serialize_song_configuration(actual) == serialize_song_configuration(expected),
      "Relinking changed saved identity, track order, fingerprints, or mixer settings");
}

std::string contents(const fs::path &file) {
  std::ifstream input(file, std::ios::binary);
  return {std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>()};
}

void moved() {
  TempFolder root;
  const auto original = root.path / "Original", replacement = root.path / "Moved";
  fs::create_directory(original);
  write_pcm_wav(original / "Bass.wav", 8000, 1, 16, 8000);
  write_pcm_wav(original / "Piano.wav", 8000, 2, 16, 16000);
  const auto song = configuration(original, {"Piano.wav", "Bass.wav"});
  const auto file = root.path / "Saved.plsong";
  save_song_configuration(file, song);
  const auto before = contents(file);
  fs::rename(original, replacement);
  const auto relinked = relink_song_configuration(read_song_configuration(file), replacement);
  expect_locations(song, relinked, replacement, {"Piano.wav", "Bass.wav"});
  require(!fs::exists(original) && contents(file) == before, "Relinking required old sources or wrote the saved file");
  const auto alias = root.path / "Folder Alias";
  fs::create_directory_symlink(replacement, alias);
  expect_locations(song, relink_song_configuration(song, alias), replacement, {"Piano.wav", "Bass.wav"});
}

void renamed() {
  TempFolder root;
  const auto original = root.path / "Original", replacement = root.path / "Replacement";
  fs::create_directory(original);
  fs::create_directory(replacement);
  write_pcm_wav(original / "Bass.wav", 8000, 1, 16, 8000);
  write_pcm_wav(original / "Piano.wav", 8000, 2, 16, 16000);
  const auto song = configuration(original, {"Piano.wav", "Bass.wav"});
  const auto unchanged = serialize_song_configuration(song);
  fs::copy_file(original / "Piano.wav", replacement / "Zebra.WAV");
  fs::copy_file(original / "Bass.wav", replacement / "Apple.wav");
  expect_locations(song, relink_song_configuration(song, replacement), replacement, {"Zebra.WAV", "Apple.wav"});
  fs::rename(replacement / "Zebra.WAV", replacement / "Bass.wav");
  fs::rename(replacement / "Apple.wav", replacement / "Piano.wav");
  expect_locations(song, relink_song_configuration(song, replacement), replacement, {"Bass.wav", "Piano.wav"});
  require(serialize_song_configuration(song) == unchanged, "Relinking modified its input configuration");
}

void duplicates() {
  TempFolder root;
  const auto original = root.path / "Original", replacement = root.path / "Replacement";
  fs::create_directory(original);
  fs::create_directory(replacement);
  write_pcm_wav(original / "A.wav", 8000, 1, 16, 8000);
  fs::copy_file(original / "A.wav", original / "B.wav");
  const auto song = configuration(original, {"B.wav", "A.wav"});
  fs::copy_file(original / "A.wav", replacement / "A.wav");
  fs::copy_file(original / "B.wav", replacement / "Renamed.wav");
  expect_locations(song, relink_song_configuration(song, replacement), replacement, {"Renamed.wav", "A.wav"});
  fs::rename(replacement / "A.wav", replacement / "Other.wav");
  rejects([&] { (void)relink_song_configuration(song, replacement); }, "Ambiguous");
  fs::remove(replacement / "Other.wav");
  write_pcm_wav(replacement / "Other.wav", 8000, 2, 16, 8000);
  rejects([&] { (void)relink_song_configuration(song, replacement); }, "collection fingerprint");
}

void references() {
  TempFolder root;
  const auto original = root.path / "Original", replacement = root.path / "Replacement";
  fs::create_directory(original);
  fs::create_directory(replacement);
  for (const auto *name : {"Bass.wav", "Click 1.wav", "Click 2.wav", "Guide.wav"})
    write_pcm_wav(original / name, 8000, 1, 16, 8000);
  const auto song = configuration(original, {"Guide.wav", "Click 2.wav", "Bass.wav", "Click 1.wav"});
  fs::copy_file(original / "Bass.wav", replacement / "Music.wav");
  write_pcm_wav(replacement / "Click 1.wav", 8000, 2, 16, 4000);
  write_pcm_wav(replacement / "CLICK TRACK 3.wav", 8000, 1, 16, 24000);
  write_pcm_wav(replacement / "MD My Voice 7.wav", 8000, 2, 16, 32000);
  expect_locations(song, relink_song_configuration(song, replacement), replacement,
      {"MD My Voice 7.wav", "CLICK TRACK 3.wav", "Music.wav", "Click 1.wav"});
  auto invalid = song;
  invalid.tracks[0].file = "Unrecognized.wav";
  rejects([&] { (void)relink_song_configuration(invalid, replacement); }, "recognizable reference filename");
  invalid = song;
  invalid.tracks[2].file = "Click 99.wav";
  rejects([&] { (void)relink_song_configuration(invalid, replacement); }, "must not have a musical fingerprint");
  fs::rename(replacement / "Click 1.wav", replacement / "Click 4.wav");
  rejects([&] { (void)relink_song_configuration(song, replacement); }, "Ambiguous");
  fs::rename(replacement / "Click 4.wav", replacement / "Click 1.wav");
  fs::rename(replacement / "MD My Voice 7.wav", replacement / "Click 9.wav");
  rejects([&] { (void)relink_song_configuration(song, replacement); }, "Click or Guide track count");
  fs::rename(replacement / "Click 9.wav", replacement / "Guide.wav");
  std::ofstream(replacement / "Guide.wav", std::ios::trunc) << "invalid reference";
  rejects([&] { (void)relink_song_configuration(song, replacement); });
  require(stem_reference(" CLICK\tGROUP 42.WAV") == StemReference::click &&
      stem_reference("MD CUES 1.m4a") == StemReference::guide && !stem_reference("Click Claps.wav"),
      "Reference classification differs from the fingerprint exclusion policy");
}

void mismatches(const fs::path &fixtures) {
  TempFolder root;
  const auto original = root.path / "Original", replacement = root.path / "Replacement";
  fs::create_directory(original);
  fs::create_directory(replacement);
  write_pcm_wav(original / "Bass.wav", 8000, 1, 16, 8000);
  const auto song = configuration(original, {"Bass.wav"});
  rejects([&] { (void)relink_song_configuration(song, replacement); }, "track count");
  std::ofstream(replacement / "Bad.wav") << "invalid audio";
  std::ofstream(replacement / "Extra.wav") << "invalid audio";
  rejects([&] { (void)relink_song_configuration(song, replacement); }, "more tracks");
  fs::remove(replacement / "Extra.wav");
  rejects([&] { (void)relink_song_configuration(song, replacement); });
  fs::remove(replacement / "Bad.wav");
  write_pcm_wav(replacement / "Other.wav", 8000, 1, 16, 16000);
  rejects([&] { (void)relink_song_configuration(song, replacement); }, "collection fingerprint");
  fs::remove(replacement / "Other.wav");
  fs::create_symlink(original / "Bass.wav", replacement / "Bass.wav");
  rejects([&] { (void)relink_song_configuration(song, replacement); }, "own filenames");
  fs::remove(replacement / "Bass.wav");
  auto invalid = song;
  invalid.master.volume = 2;
  rejects([&] { (void)relink_song_configuration(invalid, replacement); }, "volumes");
  rejects([&] { (void)relink_song_configuration(song, root.path / "Missing"); });

  write_pcm_wav(original / "Piano.wav", 8000, 2, 16, 8000);
  const auto pair = configuration(original, {"Bass.wav", "Piano.wav"});
  fs::copy_file(original / "Bass.wav", replacement / "Bass.wav");
  write_pcm_wav(replacement / "Piano.wav", 44100, 2, 16, 8000);
  rejects([&] { (void)relink_song_configuration(pair, replacement); }, "same sample rate");
  fs::remove(replacement / "Piano.wav");
  fs::copy_file(fixtures / "tone.m4a", replacement / "Piano.m4a");
  rejects([&] { (void)relink_song_configuration(pair, replacement); }, "not both");
}

void compressed(const fs::path &fixture) {
  TempFolder root;
  const auto original = root.path / "Original", replacement = root.path / "Replacement";
  fs::create_directory(original);
  fs::create_directory(replacement);
  fs::copy_file(fixture, original / "Bass.m4a");
  fs::copy_file(fixture, replacement / "Renamed.M4A");
  const auto song = configuration(original, {"Bass.m4a"});
  fs::remove_all(original);
  expect_locations(song, relink_song_configuration(song, replacement), replacement, {"Renamed.M4A"});
}
}

int main(int argc, char **argv) {
  try {
    require(argc == 3, "Choose a test case and fixture path");
    const std::string_view name = argv[1];
    if (name == "moved") moved();
    else if (name == "renamed") renamed();
    else if (name == "duplicates") duplicates();
    else if (name == "references") references();
    else if (name == "mismatches") mismatches(argv[2]);
    else if (name == "compressed") compressed(argv[2]);
    else throw std::invalid_argument("Unknown relinking test case");
  } catch (const std::exception &error) {
    std::cerr << error.what() << '\n';
    return 1;
  }
}
