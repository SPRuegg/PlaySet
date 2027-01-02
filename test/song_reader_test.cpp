#include "fixture_support.hpp"
#include "songs/files/song_file.hpp"

#include <nlohmann/json.hpp>

#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <sys/stat.h>
#include <unistd.h>

namespace {
using namespace playset;
using Json = nlohmann::json;
namespace fs = std::filesystem;

void require(bool condition, const char *message) {
  if (!condition) throw std::runtime_error(message);
}

template <class Action> void rejects(Action action) {
  try { action(); }
  catch (const std::exception &) { return; }
  throw std::runtime_error("Invalid song configuration was accepted");
}

SongConfiguration configuration() {
  SongConfiguration song;
  song.id = "example-song";
  song.stem_folder = "/Missing/Example \"Song\"/Ω\nMultiTracks";
  song.fingerprint.stem_count = 2;
  song.fingerprint.digest.fill(0xef);
  StemFingerprint fingerprint;
  fingerprint.digest.fill(0xab);
  song.tracks = {{"track-7", "Piano Ω.wav", fingerprint, 0.123456789012345, true, true},
                 {"track-0", "Bass.WAV", fingerprint, 1, false, true},
                 {"track-9", "Guide.m4a", std::nullopt, 0, true, false}};
  song.master = {0.375, true};
  return song;
}

Json document() { return Json::parse(serialize_song_configuration(configuration())); }

template <class Change> void rejects_change(Change change) {
  auto json = document();
  change(json);
  rejects([&] { (void)parse_song_configuration(json.dump()); });
}

void roundtrip() {
  const auto original = serialize_song_configuration(configuration());
  const auto restored = parse_song_configuration(original);
  require(serialize_song_configuration(restored) == original,
          "Reading changed settings, identity, track order, duplicates, or escaped paths");
  // dump() sorts object keys and changes whitespace; neither changes the configuration.
  require(serialize_song_configuration(parse_song_configuration(document().dump())) == original,
          "Reading depends on object field order or formatting");
  auto json = document();
  json["tracks"][0]["volume"] = 0;
  json["master"]["volume"] = 1;
  const auto integers = parse_song_configuration(json.dump());
  require(integers.tracks[0].volume == 0 && integers.master.volume == 1,
          "Integer volume endpoints were rejected");
}

void validation() {
  for (const auto *pointer : {"", "/master", "/fingerprint", "/tracks/0", "/tracks/0/fingerprint"}) {
    const Json::json_pointer location(pointer);
    rejects_change([&](auto &json) { json.at(location)["unknown"] = true; });
    rejects_change([&](auto &json) { auto &value = json.at(location); value.erase(value.begin()); });
    rejects_change([&](auto &json) { json.at(location) = nullptr; });
  }
  for (const auto *pointer : {"/schemaVersion", "/fingerprint/version", "/tracks/0/fingerprint/version"}) {
    const auto unsupported = std::string_view(pointer) == "/schemaVersion" ? song_schema_version + 1 : 2;
    for (const auto &value : {Json(0), Json(unsupported), Json(-1), Json(1.0), Json(true), Json("1"),
                              Json(4294967296ULL), Json(18446744073709551615ULL)})
      rejects_change([&](auto &json) { json[Json::json_pointer(pointer)] = value; });
  }
  for (const auto &value : {Json(0), Json(1), Json(3), Json(-2), Json(2.0), Json("2"), Json(true)})
    rejects_change([&](auto &json) { json["fingerprint"]["stemCount"] = value; });
  for (const auto *pointer : {"/master/volume", "/tracks/0/volume"})
    for (const auto &value : {Json(-0.01), Json(1.01), Json("0.5"), Json(true), Json(nullptr)})
      rejects_change([&](auto &json) { json[Json::json_pointer(pointer)] = value; });
  for (const auto *pointer : {"/master/mute", "/tracks/0/mute", "/tracks/0/solo"})
    for (const auto &value : {Json(0), Json("false"), Json(nullptr)})
      rejects_change([&](auto &json) { json[Json::json_pointer(pointer)] = value; });
  for (const auto *pointer : {"/fingerprint/digest", "/tracks/0/fingerprint/digest"})
    for (const auto &value : {Json(""), Json(std::string(63, 'a')), Json(std::string(65, 'a')),
                              Json(std::string(64, 'A')), Json(std::string(64, 'g')), Json(123)})
      rejects_change([&](auto &json) { json[Json::json_pointer(pointer)] = value; });
  rejects_change([](auto &j) { j["tracks"][1]["id"] = j["tracks"][0]["id"]; });
  rejects_change([](auto &j) { j["tracks"][1]["file"] = j["tracks"][0]["file"]; });
  for (const auto *id : {"", "track 1", "../track", "Ω"})
    rejects_change([&](auto &j) { j["id"] = id; });
  rejects_change([](auto &j) { j["tracks"][0]["id"] = std::string(129, 'a'); });
  for (const auto *file : {"../Bass.wav", "nested/Bass.wav", "/Bass.wav", "Bass.mp3", ""})
    rejects_change([&](auto &j) { j["tracks"][0]["file"] = file; });
  rejects_change([](auto &j) { j["stemFolder"] = "relative"; });
  rejects_change([](auto &j) { j["stemFolder"] = std::string("/Music\0hidden", 13); });
  rejects_change([](auto &j) { j["tracks"][0]["file"] = std::string("Bass\0.wav", 9); });
  rejects_change([](auto &j) { j["id"] = 10; });
  rejects_change([](auto &j) { j["tracks"] = Json::object(); });
  rejects_change([](auto &j) { j["tracks"] = Json::array(); });
  rejects_change([](auto &j) { j["tracks"] = Json::array(); for (int i=0; i<257; ++i) j["tracks"].push_back(nullptr); });
  rejects_change([](auto &j) { for (auto &track : j["tracks"]) track["fingerprint"] = nullptr; j["fingerprint"]["stemCount"] = 0; });
}

void malformed() {
  const auto valid = serialize_song_configuration(configuration());
  for (const auto &text : {std::string{}, std::string("[]"), valid.substr(0, valid.size()/2),
                            valid + "{}", valid + "//comment", std::string("{\"x\":NaN}"),
                            std::string("{\"x\":1e999}"), valid + std::string("\0garbage", 8),
                            std::string("{\"x\":\"\xff\"}"), std::string(32, '[') + "0" + std::string(32, ']')})
    rejects([&] { (void)parse_song_configuration(text); });
  auto duplicate = valid;
  duplicate.insert(duplicate.find('{') + 1, "\"id\":\"other\",");
  rejects([&] { (void)parse_song_configuration(duplicate); });
  duplicate = valid;
  duplicate.insert(duplicate.find("\"volume\""), "\"volum\\u0065\":0,");
  rejects([&] { (void)parse_song_configuration(duplicate); });
  auto padded = valid;
  padded.resize(maximum_song_configuration_bytes, ' ');
  (void)parse_song_configuration(padded);
  padded.push_back(' ');
  rejects([&] { (void)parse_song_configuration(padded); });
  auto oversized = configuration();
  oversized.stem_folder = "/" + std::string(maximum_song_configuration_bytes, 'a');
  rejects([&] { (void)serialize_song_configuration(oversized); });
}

void files() {
  test::TempFolder folder;
  const auto path = folder.path / "Example.PLSONG";
  const auto expected = serialize_song_configuration(configuration());
  save_song_configuration(path, configuration());
  require(serialize_song_configuration(read_song_configuration(path)) == expected,
          "Save/read round trip changed the configuration");
  const auto alias = folder.path / "Alias.plsong";
  fs::create_symlink(path, alias);
  (void)read_song_configuration(alias);
  (void)read_song_configuration(fs::relative(path));
  rejects([&] { (void)read_song_configuration(folder.path / "missing.plsong"); });
  const auto directory = folder.path / "directory.plsong";
  fs::create_directory(directory);
  rejects([&] { (void)read_song_configuration(directory); });
  const auto wrong_extension = folder.path / "Example.json";
  fs::copy_file(path, wrong_extension);
  rejects([&] { (void)read_song_configuration(wrong_extension); });
  const auto empty = folder.path / "empty.plsong";
  std::ofstream(empty).close();
  rejects([&] { (void)read_song_configuration(empty); });
  fs::resize_file(empty, maximum_song_configuration_bytes + 1);
  rejects([&] { (void)read_song_configuration(empty); });
  const auto pipe = folder.path / "pipe.plsong";
  require(mkfifo(pipe.c_str(), 0600) == 0, "Could not create test pipe");
  rejects([&] { (void)read_song_configuration(pipe); });
  if (geteuid() != 0) {
    fs::permissions(path, fs::perms::none);
    rejects([&] { (void)read_song_configuration(path); });
    fs::permissions(path, fs::perms::owner_read | fs::perms::owner_write);
  }
  auto current = configuration();
  std::ofstream(path) << "invalid";
  rejects([&] { current = read_song_configuration(path); });
  require(serialize_song_configuration(current) == expected, "Failed read changed caller's existing configuration");
}
}

int main(int argc, char *argv[]) {
  try {
    if (argc != 2) throw std::runtime_error("Supply a song reader test case");
    const std::string_view name(argv[1]);
    if (name == "roundtrip") roundtrip();
    else if (name == "validation") validation();
    else if (name == "malformed") malformed();
    else if (name == "files") files();
    else throw std::runtime_error("Unknown song reader test case");
  } catch (const std::exception &error) {
    std::cerr << error.what() << '\n';
    return 1;
  }
}
