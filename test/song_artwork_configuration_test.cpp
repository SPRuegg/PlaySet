#include "songs/configuration/song_configuration.hpp"
#include "songs/artwork/song_configuration_artwork.hpp"
#include "songs/files/song_file.hpp"
#include "fixture_support.hpp"
#include "importing/artwork_fixture.hpp"

#include <nlohmann/json.hpp>
#include <zlib.h>

#include <fstream>
#include <iostream>
#include <iterator>
#include <stdexcept>
#include <string_view>

namespace {
using namespace playset;
using namespace playset::test;
using Json = nlohmann::json;

void require(bool condition, const char *message) {
  if (!condition) throw std::runtime_error(message);
}
template <class Action> void rejects(Action action) {
  try { action(); } catch (const std::invalid_argument &) { return; }
  throw std::runtime_error("Invalid artwork was accepted");
}

SongArtwork artwork(unsigned width = 2, unsigned height = 1) {
  TempFolder folder;
  const auto file = folder.path / "Album.png";
  write_artwork(file, width, height);
  std::ifstream input(file, std::ios::binary);
  return {{std::istreambuf_iterator<char>(input), {}}, width, height};
}

SongConfiguration configuration() {
  SongConfiguration song;
  song.id = "song-7";
  song.stem_folder = "/Missing/Stems";
  song.fingerprint.stem_count = 1;
  song.tracks = {{"track-42", "Piano.wav", StemFingerprint{}, 0.25, true, true},
                 {"reference-9", "Guide.wav", std::nullopt, 0, false, false}};
  song.master = {0.375, true};
  song.timing.tempo_map = std::vector<TempoPoint>{{0, 120, TempoInterpolation::linear}, {16, 90}};
  song.artwork = artwork();
  return song;
}

void roundtrip() {
  auto song = configuration();
  song.name = "Named cover";
  song.key = "C♯ minor";
  const auto text = serialize_song_configuration(song);
  const auto document = Json::parse(text);
  require(document["artwork"].size() == 4 && document["artwork"]["format"] == "png" &&
      document["artwork"]["data"].get<std::string>().starts_with("iVBORw0KGgo"), "Unexpected artwork encoding");
  const auto restored = parse_song_configuration(text);
  require(restored.artwork && restored.artwork->png == song.artwork->png && restored.artwork->width == 2 &&
      restored.artwork->height == 1 && serialize_song_configuration(restored) == text,
      "Artwork round trip changed PNG bytes, dimensions, timing, identity, or mixer settings");
  song.artwork.reset();
  auto without_artwork = document;
  without_artwork.erase("artwork");
  require(Json::parse(serialize_song_configuration(song)) == without_artwork,
      "Artwork affected fingerprints, identity, timing, or mixer settings");
  TempFolder folder;
  const auto file = folder.path / "Saved.plsong";
  save_song_configuration(file, restored);
  require(serialize_song_configuration(read_song_configuration(file)) == text,
      "Saved artwork depended on its original file or audio folder");
}

void compatibility() {
  for (const auto version : {1U, 2U, 3U}) {
    auto song = configuration();
    song.schema_version = version;
    song.artwork.reset();
    if (version == 1) song.timing = {};
    const auto text = serialize_song_configuration(song);
    require(!Json::parse(text).contains("artwork") && serialize_song_configuration(parse_song_configuration(text)) == text,
        "A configuration without artwork was changed or rejected");
    if (version < 3) {
      song.artwork = artwork();
      rejects([&] { (void)serialize_song_configuration(song); });
      auto document = Json::parse(serialize_song_configuration(configuration()));
      document["schemaVersion"] = version;
      if (version == 1) document.erase("timing");
      rejects([&] { (void)parse_song_configuration(document.dump()); });
    }
  }
}

void encoding() {
  for (const auto &[plain, encoded] : {std::pair{"f", "Zg=="}, {"fo", "Zm8="}, {"foo", "Zm9v"},
                                      {"foob", "Zm9vYg=="}, {"fooba", "Zm9vYmE="}, {"foobar", "Zm9vYmFy"}}) {
    const std::string_view bytes(plain);
    require(detail::encode_artwork_png({reinterpret_cast<const std::uint8_t *>(bytes.data()), bytes.size()}) == encoded,
        "Base64 output differs from standard encoding");
    const auto decoded = detail::decode_artwork_png(encoded);
    require(std::string(decoded.begin(), decoded.end()) == plain, "Base64 decoding changed bytes");
  }
  for (const auto *text : {"", "Zg", "Zg=", "Zg===", "Zh==", "Zm9=", "Zg==\n", " Zg==", "Zg==Zg==", "=g==", "Zg=A", "Zg-_"})
    rejects([&] { (void)detail::decode_artwork_png(text); });
}

void invalid() {
  const auto original = configuration();
  for (const auto *key : {"format", "width", "height", "data"}) {
    auto document = Json::parse(serialize_song_configuration(original));
    document["artwork"].erase(key);
    rejects([&] { (void)parse_song_configuration(document.dump()); });
  }
  for (const auto &value : {Json(nullptr), Json("file.png"), Json::array(), Json::object()}) {
    auto document = Json::parse(serialize_song_configuration(original));
    document["artwork"] = value;
    rejects([&] { (void)parse_song_configuration(document.dump()); });
  }
  for (const auto &field : {"width", "height"})
    for (const auto &value : {Json(0), Json(257), Json(-1), Json(1.0), Json("1"), Json(true)}) {
      auto document = Json::parse(serialize_song_configuration(original));
      document["artwork"][field] = value;
      rejects([&] { (void)parse_song_configuration(document.dump()); });
    }
  for (const auto &field : {"path", "unknown"}) {
    auto document = Json::parse(serialize_song_configuration(original));
    document["artwork"][field] = "Album.png";
    rejects([&] { (void)parse_song_configuration(document.dump()); });
  }
  auto document = Json::parse(serialize_song_configuration(original));
  document["artwork"]["format"] = "jpeg";
  rejects([&] { (void)parse_song_configuration(document.dump()); });
  auto damaged = original;
  damaged.artwork->width = 1;
  rejects([&] { (void)serialize_song_configuration(damaged); });
  for (const auto size : {0U, 8U, 32U, static_cast<unsigned>(original.artwork->png.size() - 1)}) {
    damaged = original;
    damaged.artwork->png.resize(size);
    rejects([&] { (void)serialize_song_configuration(damaged); });
    document = Json::parse(serialize_song_configuration(original));
    document["artwork"]["data"] = size ? detail::encode_artwork_png(damaged.artwork->png) : "";
    rejects([&] { (void)parse_song_configuration(document.dump()); });
  }
  damaged = original;
  damaged.artwork->png[0] ^= 1;
  rejects([&] { (void)serialize_song_configuration(damaged); });
  damaged = original;
  damaged.artwork->png[32] ^= 1;
  rejects([&] { (void)serialize_song_configuration(damaged); });
  damaged = original;
  damaged.artwork->png.push_back(0);
  rejects([&] { (void)serialize_song_configuration(damaged); });
  damaged = original;
  auto &bytes = damaged.artwork->png;
  const auto type = std::string(bytes.begin(), bytes.end()).find("IDAT");
  require(type != std::string::npos && type >= 4, "Fixture has no image data");
  const auto length = (std::uint32_t(bytes[type - 4]) << 24) | (std::uint32_t(bytes[type - 3]) << 16) |
      (std::uint32_t(bytes[type - 2]) << 8) | bytes[type - 1];
  bytes[type + 4] = 0;
  const auto checksum = crc32(0, bytes.data() + type, length + 4);
  for (unsigned i = 0; i < 4; ++i)
    bytes[type + 4 + length + i] = static_cast<std::uint8_t>(checksum >> (24 - i * 8));
  rejects([&] { (void)serialize_song_configuration(damaged); });
  document = Json::parse(serialize_song_configuration(original));
  document["artwork"]["data"] = detail::encode_artwork_png(bytes);
  auto current = original;
  rejects([&] { current = parse_song_configuration(document.dump()); });
  require(serialize_song_configuration(current) == serialize_song_configuration(original),
      "Invalid embedded artwork replaced the caller's configuration");
}

void append_number(std::vector<std::uint8_t> &bytes, std::uint32_t number) {
  for (const auto shift : {24, 16, 8, 0}) bytes.push_back(static_cast<std::uint8_t>(number >> shift));
}

void limits() {
  auto song = configuration();
  song.artwork = artwork(256, 256);
  (void)serialize_song_configuration(song);
  song.artwork = artwork(257, 1);
  rejects([&] { (void)serialize_song_configuration(song); });
  song.artwork = artwork();
  const auto padding = maximum_artwork_png_bytes - song.artwork->png.size() - 12;
  std::vector<std::uint8_t> chunk;
  append_number(chunk, static_cast<std::uint32_t>(padding));
  chunk.insert(chunk.end(), {'t', 'E', 'X', 't'});
  chunk.insert(chunk.end(), {'n', 0});
  chunk.resize(padding + 8, 'x');
  append_number(chunk, static_cast<std::uint32_t>(crc32(0, chunk.data() + 4, static_cast<uInt>(padding + 4))));
  song.artwork->png.insert(song.artwork->png.end() - 12, chunk.begin(), chunk.end());
  require(song.artwork->png.size() == maximum_artwork_png_bytes, "Incorrect limit fixture");
  song.stem_folder = "/" + std::string(1024 * 1024, 'a');
  const auto text = serialize_song_configuration(song);
  require(text.size() > 1024 * 1024 && parse_song_configuration(text).artwork->png == song.artwork->png,
      "Maximum-size artwork with existing configuration data did not fit the document limit");
  song.artwork->png.push_back(0);
  rejects([&] { (void)serialize_song_configuration(song); });
  rejects([&] { (void)detail::decode_artwork_png(std::string(4 * ((maximum_artwork_png_bytes + 2) / 3) + 4, 'A')); });
  song.artwork.reset();
  song.stem_folder = "/" + std::string(maximum_song_configuration_bytes, 'a');
  rejects([&] { (void)serialize_song_configuration(song); });
}
}

int main(int argc, char **argv) {
  try {
    if (argc != 2) throw std::runtime_error("Choose an artwork configuration test case");
    const std::string_view name(argv[1]);
    if (name == "roundtrip") roundtrip();
    else if (name == "compatibility") compatibility();
    else if (name == "encoding") encoding();
    else if (name == "invalid") invalid();
    else if (name == "limits") limits();
    else throw std::runtime_error("Unknown artwork test case");
  } catch (const std::exception &error) {
    std::cerr << error.what() << '\n';
    return 1;
  }
}
