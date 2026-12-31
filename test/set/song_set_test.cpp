#include "set/song_set.hpp"

#include <array>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>

namespace {
using namespace playset;

const SongConfiguration &saved_song(const SetEntry &entry) {
  return std::get<SongConfiguration>(entry.configuration);
}

void require(bool condition, const char *message) {
  if (!condition) throw std::runtime_error(message);
}

template <class Exception, class Operation> void rejects(Operation operation) {
  try {
    operation();
  } catch (const Exception &) {
    return;
  }
  throw std::runtime_error("Invalid set operation was accepted");
}

SongConfiguration configuration() {
  SongConfiguration song;
  song.id = "song-1";
  song.stem_folder = "/Music/Song/Stems";
  song.fingerprint.stem_count = 1;
  song.tracks = {{"bass", "Bass.wav", StemFingerprint{}, 0.5, true, true},
                 {"guide", "Guide.wav", std::nullopt, 0, false, false}};
  song.master = {0.75, true};
  return song;
}

std::vector<SetEntryId> order(const SongSet &set) {
  std::vector<SetEntryId> result;
  for (const auto &entry : set.entries()) result.push_back(entry.id);
  return result;
}

void entries() {
  SongSet set;
  require(set.entries().empty(), "A new set contains entries");
  auto song = configuration();
  const auto original = serialize_song_configuration(song);
  const auto first = set.add(song.stem_folder, song);
  song.tracks[0].volume = 0.2;
  song.tracks[0].muted = false;
  song.tracks[0].solo = false;
  song.master = {0.25, false};
  const auto second_settings = serialize_song_configuration(song);
  const auto second = set.add(std::filesystem::path("/Music/Song.plsong"), song);
  require(first != second && first != 0 && second != 0, "Repeated songs share an entry identity");
  require(saved_song(set.entry(first)).id == saved_song(set.entry(second)).id,
          "Adding a repeated song changed its song identity");
  require(serialize_song_configuration(saved_song(set.entry(first))) == original &&
              serialize_song_configuration(saved_song(set.entry(second))) == second_settings,
          "Repeated entries share settings or lost configuration fields");
  song.tracks.clear();
  song.master.volume = 1;
  require(serialize_song_configuration(saved_song(set.entry(second))) == second_settings,
          "An entry retained references to the caller's configuration");

  std::vector<std::filesystem::path> files{"/Music/Song/Stems/Guide.wav", "/Music/Song/Stems/Bass.wav"};
  const auto selection = set.add(files, configuration());
  files.clear();
  require(std::get<std::vector<std::filesystem::path>>(set.entry(selection).source) ==
              std::vector<std::filesystem::path>{"/Music/Song/Stems/Guide.wav", "/Music/Song/Stems/Bass.wav"},
          "An entry lost its explicit source selection or source order");
  for (const auto *path : {"/Music/Song.als", "/Music/Project"}) {
    const auto id = set.add(std::filesystem::path(path), configuration());
    require(std::get<std::filesystem::path>(set.entry(id).source) == path,
            "An entry lost its source path");
  }
  require(order(set)[0] == first && order(set)[1] == second, "Adding songs changed the existing order");
}

void ordering() {
  SongSet set;
  std::array<SetEntryId, 4> ids{};
  std::array<std::string, 4> settings{};
  std::array<std::filesystem::path, 4> sources{};
  for (std::size_t i = 0; i < ids.size(); ++i) {
    auto song = configuration();
    song.id = "song-" + std::to_string(i);
    song.master.volume = static_cast<double>(i) / 4;
    settings[i] = serialize_song_configuration(song);
    sources[i] = "/Music/Song-" + std::to_string(i) + ".plsong";
    ids[i] = set.add(sources[i], std::move(song));
  }
  const auto original = serialize_song_configuration(saved_song(set.entry(ids[0])));
  set.move(ids[0], 3);
  require(order(set) == std::vector<SetEntryId>{ids[1], ids[2], ids[3], ids[0]},
          "Moving forward did not use the final zero-based position");
  set.move(ids[0], 0);
  require(order(set) == std::vector<SetEntryId>(ids.begin(), ids.end()), "Moving backward lost the song order");
  set.move(ids[3], 1);
  require(order(set) == std::vector<SetEntryId>{ids[0], ids[3], ids[1], ids[2]},
          "Moving to a middle position changed the wrong entries");
  const auto before = order(set);
  set.move(ids[3], 1);
  require(order(set) == before, "Moving to the current position changed the order");
  require(serialize_song_configuration(saved_song(set.entry(ids[0]))) == original,
          "Reordering changed a song's configuration");
  for (std::size_t i = 0; i < ids.size(); ++i) {
    require(serialize_song_configuration(saved_song(set.entry(ids[i]))) == settings[i] &&
                std::get<std::filesystem::path>(set.entry(ids[i]).source) == sources[i],
            "Reordering detached settings or sources from their entries");
  }
  for (int i = 0; i < 100; ++i) (void)set.add(configuration().stem_folder, configuration());
  require(set.entry(ids[0]).id == ids[0] && set.entries()[1].id == ids[3],
          "Entry identities or positions changed as storage grew");
}

void failures() {
  SongSet set;
  rejects<std::out_of_range>([&] { (void)set.entry(1); });
  rejects<std::out_of_range>([&] { set.move(1, 0); });
  const auto first = set.add(configuration().stem_folder, configuration());
  const auto original = serialize_song_configuration(saved_song(set.entry(first)));
  const auto before = order(set);
  for (const auto *path : {"", "relative.wav"})
    rejects<std::invalid_argument>([&] { (void)set.add(std::filesystem::path(path), configuration()); });
  rejects<std::invalid_argument>([&] {
    (void)set.add(std::filesystem::path(std::string("/Music/\0hidden", 14)), configuration());
  });
  for (const auto &files : {std::vector<std::filesystem::path>{},
                          std::vector<std::filesystem::path>{"/Music/Bass.wav", "relative.wav"},
                          std::vector<std::filesystem::path>(maximum_fingerprint_stems + 1, "/Music/Bass.wav")})
    rejects<std::invalid_argument>([&] { (void)set.add(files, configuration()); });
  auto song = configuration();
  song.master.volume = std::numeric_limits<double>::quiet_NaN();
  rejects<std::invalid_argument>([&] { (void)set.add(song.stem_folder, song); });
  song = configuration();
  song.tracks[1].id = song.tracks[0].id;
  rejects<std::invalid_argument>([&] { (void)set.add(song.stem_folder, song); });
  rejects<std::out_of_range>([&] { (void)set.entry(0); });
  rejects<std::out_of_range>([&] { (void)set.entry(first + 1); });
  rejects<std::out_of_range>([&] { set.move(first + 1, 0); });
  rejects<std::out_of_range>([&] { set.move(first, set.entries().size()); });
  rejects<std::out_of_range>([&] { set.move(first, std::numeric_limits<std::size_t>::max()); });
  require(order(set) == before && serialize_song_configuration(saved_song(set.entry(first))) == original,
          "A failed operation changed the set");
  const auto second = set.add(configuration().stem_folder, configuration());
  require(second == first + 1, "A failed addition consumed an entry identity");
}

void removal() {
  SongSet set;
  rejects<std::out_of_range>([&] { set.remove(1); });
  std::array<SetEntryId, 4> ids{};
  for (auto &id : ids) id = set.add(configuration().stem_folder, configuration());
  const auto original = serialize_song_configuration(saved_song(set.entry(ids[2])));
  set.remove(ids[1]);
  require(order(set) == std::vector<SetEntryId>{ids[0], ids[2], ids[3]},
          "Removing a middle entry changed the remaining order");
  rejects<std::out_of_range>([&] { (void)set.entry(ids[1]); });
  rejects<std::out_of_range>([&] { set.remove(ids[1]); });
  rejects<std::out_of_range>([&] { set.activate(ids[1]); });
  rejects<std::out_of_range>([&] { set.move(ids[1], 0); });
  require(order(set) == std::vector<SetEntryId>{ids[0], ids[2], ids[3]},
          "Using a removed identity changed the set");
  set.remove(ids[0]);
  set.remove(ids[3]);
  require(order(set) == std::vector<SetEntryId>{ids[2]} &&
              serialize_song_configuration(saved_song(set.entry(ids[2]))) == original &&
              std::get<std::filesystem::path>(set.entry(ids[2]).source) == configuration().stem_folder,
          "Removing boundary entries changed a remaining song");
  set.remove(ids[2]);
  require(set.entries().empty() && !set.active_entry() && !set.transport(),
          "Removing all inactive entries left set state behind");
  const auto added = set.add(configuration().stem_folder, configuration());
  require(added > ids.back(), "Adding after removal reused an entry identity");
}

} // namespace

int main(int argc, char **argv) {
  try {
    if (argc != 2) throw std::runtime_error("Expected a set test case");
    const std::string_view test = argv[1];
    if (test == "entries") entries();
    else if (test == "ordering") ordering();
    else if (test == "failures") failures();
    else if (test == "removal") removal();
    else throw std::runtime_error("Unknown set test case");
    return 0;
  } catch (const std::exception &error) {
    std::cerr << error.what() << '\n';
    return 1;
  }
}
