#include "fixture_support.hpp"
#include "songs/files/song_file.hpp"

#include <nlohmann/json.hpp>

#include <iostream>
#include <stdexcept>
#include <string>
#include <string_view>

namespace {
using namespace playset;
using Json = nlohmann::json;

void require(bool condition, const char *message) {
  if (!condition) throw std::runtime_error(message);
}

template <class Action> void rejects(Action action) {
  try { action(); } catch (const std::invalid_argument &) { return; }
  throw std::runtime_error("Invalid song name or key was accepted");
}

SongConfiguration configuration() {
  SongConfiguration song;
  song.id = "song-42";
  song.stem_folder = "/Missing/Stems";
  song.fingerprint.stem_count = 1;
  song.tracks = {{"bass-7", "Bass.wav", StemFingerprint{}, 0.25, true, true},
                 {"guide-9", "Guide.wav", std::nullopt, 0, false, false}};
  song.master = {0.375, true};
  return song;
}

void roundtrip() {
  const auto baseline = Json::parse(serialize_song_configuration(configuration()));
  for (const auto *key : {"C", "C#", "D♭", "F♯ minor", "B-flat major", " D dorian "}) {
    auto song = configuration();
    song.name = "  Song \"One\" — 日本語 🎵  ";
    song.key = key;
    const auto text = serialize_song_configuration(song);
    const auto restored = parse_song_configuration(text);
    require(restored.name == song.name && restored.key == song.key &&
                serialize_song_configuration(restored) == text && !restored.timing.tempo_map && !restored.artwork,
            "Round trip changed supplied text or invented timing or artwork");
    auto document = Json::parse(text);
    document.erase("name");
    document.erase("key");
    require(document == baseline, "Name or key changed song identity, fingerprints, order, or mixer settings");
  }
  for (const bool name_only : {true, false}) {
    auto song = configuration();
    if (name_only) song.name = "Independent name";
    else song.key = "A minor";
    const auto restored = parse_song_configuration(serialize_song_configuration(song));
    require(restored.name == song.name && restored.key == song.key,
            "An optional field required or invented its companion");
  }
  auto song = configuration();
  song.name = "Saved song";
  song.key = "E♭ major";
  test::TempFolder folder;
  const auto file = folder.path / "Song.plsong";
  save_song_configuration(file, song);
  require(serialize_song_configuration(read_song_configuration(file)) == serialize_song_configuration(song),
          "Saving or reading the document lost metadata");
  song.name.reset();
  song.key.reset();
  const auto absent = Json::parse(serialize_song_configuration(song));
  require(!absent.contains("name") && !absent.contains("key"), "Absent fields were serialized as placeholders");
}

void compatibility() {
  for (std::uint32_t version = 1; version <= song_schema_version; ++version) {
    auto song = configuration();
    song.schema_version = version;
    const auto text = serialize_song_configuration(song);
    const auto restored = parse_song_configuration(text);
    require(!restored.name && !restored.key && restored.schema_version == version &&
                serialize_song_configuration(restored) == text,
            "Reading an older configuration invented metadata or upgraded its version");
    if (version < 4) {
      for (const auto *field : {"name", "key"}) {
        auto document = Json::parse(text);
        document[field] = "C";
        rejects([&] { (void)parse_song_configuration(document.dump()); });
        auto supplied = song;
        if (std::string_view(field) == "name") supplied.name = "Name";
        else supplied.key = "C";
        rejects([&] { (void)serialize_song_configuration(supplied); });
      }
    }
  }
  auto upgraded = configuration();
  upgraded.schema_version = 1;
  upgraded = parse_song_configuration(serialize_song_configuration(upgraded));
  upgraded.schema_version = song_schema_version;
  upgraded.name = "Supplied later";
  upgraded.key = "F minor";
  const auto restored = parse_song_configuration(serialize_song_configuration(upgraded));
  require(restored.name == upgraded.name && restored.key == upgraded.key, "Explicit schema upgrade lost metadata");
}

void validation() {
  const auto baseline = Json::parse(serialize_song_configuration(configuration()));
  for (const auto *field : {"name", "key"}) {
    for (const auto &value : {Json(nullptr), Json(true), Json(123), Json(0.5), Json::array(), Json::object()}) {
      auto document = baseline;
      document[field] = value;
      rejects([&] { (void)parse_song_configuration(document.dump()); });
    }
    for (const auto &value : {std::string{}, std::string("   "), std::string("\xc2\xa0\xe3\x80\x80"),
                              std::string("Line\nBreak"), std::string("Tab\tText"), std::string("Carriage\rReturn"),
                              std::string("Null\0Text", 9), std::string("Delete\x7f"), std::string("\xc2\x85"),
                              std::string("A\xe2\x80\xa8" "B"), std::string("A\xe2\x80\xa9" "B")}) {
      auto document = baseline;
      document[field] = value;
      rejects([&] { (void)parse_song_configuration(document.dump()); });
      auto song = configuration();
      if (std::string_view(field) == "name") song.name = value;
      else song.key = value;
      rejects([&] { (void)serialize_song_configuration(song); });
    }
    for (const auto &invalid : {std::string("\xff"), std::string("\xc0\xaf"), std::string("\xe2\x82"),
                                std::string("\xed\xa0\x80"), std::string("\xf4\x90\x80\x80")}) {
      auto song = configuration();
      if (std::string_view(field) == "name") song.name = invalid;
      else song.key = invalid;
      rejects([&] { (void)serialize_song_configuration(song); });
      auto text = baseline.dump();
      text.pop_back();
      text += ",\"" + std::string(field) + "\":\"" + invalid + "\"}";
      rejects([&] { (void)parse_song_configuration(text); });
    }
    auto duplicate = baseline.dump();
    duplicate.pop_back();
    duplicate += ",\"" + std::string(field) + "\":\"One\",\"" + field + "\":\"Two\"}";
    rejects([&] { (void)parse_song_configuration(duplicate); });
  }
}

void limits() {
  for (const bool name : {true, false}) {
    const auto maximum = name ? maximum_song_name_bytes : maximum_song_key_bytes;
    auto song = configuration();
    auto &field = name ? song.name : song.key;
    field = std::string(maximum, 'A');
    const auto restored = parse_song_configuration(serialize_song_configuration(song));
    require((name ? restored.name : restored.key) == field, "Exact byte limit was rejected");
    field->push_back('A');
    rejects([&] { (void)serialize_song_configuration(song); });
    auto document = Json::parse(serialize_song_configuration(configuration()));
    document[name ? "name" : "key"] = *field;
    rejects([&] { (void)parse_song_configuration(document.dump()); });
    field = std::string(maximum - 3, 'A') + "♯";
    (void)serialize_song_configuration(song);
    field->push_back('A');
    rejects([&] { (void)serialize_song_configuration(song); });
  }
}

} // namespace

int main(int argc, char **argv) {
  try {
    if (argc != 2) throw std::runtime_error("Expected a song metadata test case");
    const std::string_view test = argv[1];
    if (test == "roundtrip") roundtrip();
    else if (test == "compatibility") compatibility();
    else if (test == "validation") validation();
    else if (test == "limits") limits();
    else throw std::runtime_error("Unknown song metadata test case");
    return 0;
  } catch (const std::exception &error) {
    std::cerr << error.what() << '\n';
    return 1;
  }
}
