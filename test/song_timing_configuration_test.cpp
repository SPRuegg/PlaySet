#include "songs/configuration/song_configuration.hpp"

#include <nlohmann/json.hpp>

#include <iostream>
#include <limits>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace {
using namespace playset;
using Json = nlohmann::json;

void require(bool condition, const char *message) {
  if (!condition) throw std::runtime_error(message);
}

SongConfiguration configuration() {
  SongConfiguration song;
  song.id = "song-7";
  song.stem_folder = "/Music/Song/Stems";
  song.fingerprint.stem_count = 1;
  song.fingerprint.digest.fill(0x17);
  song.tracks = {{"track-9", "Piano.wav", StemFingerprint{}, 0.25, true, true},
                 {"track-2", "Click.wav", std::nullopt, 0, false, false}};
  song.master = {0.75, true};
  song.timing.tempo_map = std::vector<TempoPoint>{{0, 120, TempoInterpolation::linear},
      {16, 90}, {16, 100}, {40.125, 135.1234567890123}};
  song.timing.time_signatures = std::vector<TimeSignaturePoint>{{0, 4, 4}, {16, 7, 8}, {40.125, 3, 4}};
  song.timing.sections = std::vector<SongSection>{{"section-8", "Verse", 1.125, 8.75},
      {"section-3", "Chorus Ω", 8.75, 20}, {"section-4", "Verse", 20, 30.1234567890123}};
  return song;
}

template <class Action> void rejects(Action action) {
  try { action(); }
  catch (const std::invalid_argument &) { return; }
  throw std::runtime_error("Invalid song timing was accepted");
}

template <class Change> void rejects_model(Change change) {
  auto song = configuration();
  change(song.timing);
  rejects([&] { (void)serialize_song_configuration(song); });
}

template <class Change> void rejects_json(Change change) {
  auto document = Json::parse(serialize_song_configuration(configuration()));
  change(document["timing"]);
  rejects([&] { (void)parse_song_configuration(document.dump()); });
}

void roundtrip() {
  const auto song = configuration();
  const auto text = serialize_song_configuration(song);
  const auto restored = parse_song_configuration(text);
  require(serialize_song_configuration(restored) == text,
          "Timing round trip changed identity, order, precision, fingerprints, or mixer settings");
  const auto &tempo = *restored.timing.tempo_map;
  require(tempo.size() == 4 && tempo[0].beat == 0 && tempo[0].bpm == 120 &&
              tempo[0].interpolation_to_next == TempoInterpolation::linear &&
              tempo[1].beat == tempo[2].beat && tempo[1].bpm == 90 && tempo[2].bpm == 100 &&
              tempo.back().bpm == song.timing.tempo_map->back().bpm,
          "Tempo ramp, simultaneous tempo points, or precision changed");
  const auto &signatures = *restored.timing.time_signatures;
  require(signatures.size() == 3 && signatures[1].beat == 16 && signatures[1].numerator == 7 &&
              signatures[1].denominator == 8, "Time-signature changes changed");
  const auto &sections = *restored.timing.sections;
  require(sections.size() == 3 && sections[0].id == "section-8" && sections[1].id == "section-3" &&
              sections[0].name == sections[2].name && sections[1].name == "Chorus Ω" &&
              sections[0].start_seconds == 1.125 && sections.back().end_seconds == 30.1234567890123,
          "Section IDs, repeated names, order, or playback-relative boundaries changed");
  auto shuffled = Json::parse(text);
  require(serialize_song_configuration(parse_song_configuration(shuffled.dump())) == text,
          "Timing reading depends on object key order");
}

void compatibility() {
  for (unsigned selection = 0; selection < 8; ++selection) {
    auto song = configuration();
    if (!(selection & 1)) song.timing.tempo_map.reset();
    if (!(selection & 2)) song.timing.time_signatures.reset();
    if (!(selection & 4)) song.timing.sections.reset();
    const auto text = serialize_song_configuration(song);
    const auto restored = parse_song_configuration(text);
    require(restored.timing.tempo_map.has_value() == bool(selection & 1) &&
                restored.timing.time_signatures.has_value() == bool(selection & 2) &&
                restored.timing.sections.has_value() == bool(selection & 4) &&
                serialize_song_configuration(restored) == text,
            "Optional timing was invented or discarded");
    require(Json::parse(text).contains("timing") == (selection != 0),
            "Absent timing was written as an empty object");
  }
  auto legacy = configuration();
  legacy.schema_version = 1;
  legacy.timing = {};
  const auto text = serialize_song_configuration(legacy);
  const auto restored = parse_song_configuration(text);
  require(restored.schema_version == 1 && serialize_song_configuration(restored) == text &&
              !restored.timing.tempo_map && !restored.timing.time_signatures && !restored.timing.sections,
          "Reading an existing version 1 configuration changed it or invented timing");
  auto invalid_legacy = configuration();
  invalid_legacy.schema_version = 1;
  rejects([&] { (void)serialize_song_configuration(invalid_legacy); });
  auto document = Json::parse(serialize_song_configuration(configuration()));
  document["schemaVersion"] = 1;
  rejects([&] { (void)parse_song_configuration(document.dump()); });
  auto no_sections = configuration();
  no_sections.timing.sections->clear();
  require(parse_song_configuration(serialize_song_configuration(no_sections)).timing.sections->empty(),
          "An explicitly empty section collection was lost");
}

void validation() {
  for (const double value : {-1.0, std::numeric_limits<double>::infinity(),
                             std::numeric_limits<double>::quiet_NaN()}) {
    rejects_model([&](auto &t) { t.tempo_map->at(1).beat = value; });
    rejects_model([&](auto &t) { t.tempo_map->at(0).bpm = value; });
    rejects_model([&](auto &t) { t.time_signatures->at(1).beat = value; });
    rejects_model([&](auto &t) { t.sections->at(0).start_seconds = value; });
    rejects_model([&](auto &t) { t.sections->back().end_seconds = value; });
  }
  rejects_model([](auto &t) { t.tempo_map->clear(); });
  rejects_model([](auto &t) { t.time_signatures->clear(); });
  rejects_model([](auto &t) { t.tempo_map->front().beat = 1; });
  rejects_model([](auto &t) { t.time_signatures->front().beat = 1; });
  rejects_model([](auto &t) { t.tempo_map->back().beat = 15; });
  rejects_model([](auto &t) { t.time_signatures->back().beat = 15; });
  rejects_model([](auto &t) { t.time_signatures->back().beat = 16; });
  rejects_model([](auto &t) { t.tempo_map->front().bpm = 0; });
  rejects_model([](auto &t) { t.tempo_map->front().interpolation_to_next = static_cast<TempoInterpolation>(99); });
  rejects_model([](auto &t) { t.tempo_map->back().interpolation_to_next = TempoInterpolation::linear; });
  for (const auto value : {0U, 100U})
    rejects_model([&](auto &t) { t.time_signatures->front().numerator = value; });
  for (const auto value : {0U, 3U, 32U})
    rejects_model([&](auto &t) { t.time_signatures->front().denominator = value; });
  rejects_model([](auto &t) { t.sections->at(0).end_seconds = t.sections->at(0).start_seconds; });
  rejects_model([](auto &t) { t.sections->at(1).start_seconds = 8; });
  rejects_model([](auto &t) { t.sections->at(1).id = t.sections->at(0).id; });
  for (const auto &text : {std::string{}, std::string(" \t"), std::string("name\0x", 6)}) {
    rejects_model([&](auto &t) { t.sections->front().id = text; });
    rejects_model([&](auto &t) { t.sections->front().name = text; });
  }
  rejects_model([](auto &t) { t.tempo_map->resize(maximum_timing_points + 1); });
  rejects_model([](auto &t) { t.time_signatures->resize(maximum_timing_points + 1); });
  rejects_model([](auto &t) { t.sections->resize(maximum_timing_points + 1); });
  rejects_json([](auto &t) { t = Json::object(); });
  rejects_json([](auto &t) { t = nullptr; });
  rejects_json([](auto &t) { t["locators"] = Json::array(); });
  for (const auto *key : {"tempoMap", "timeSignatures", "sections"}) {
    rejects_json([&](auto &t) { t[key] = nullptr; });
    rejects_json([&](auto &t) { t[key] = Json::object(); });
    rejects_json([&](auto &t) { t[key][0]["unknown"] = true; });
    rejects_json([&](auto &t) { auto &point = t[key][0]; point.erase(point.begin()); });
    rejects_json([&](Json &t) {
      t[key] = Json::array_t(maximum_timing_points + 1);
    });
  }
  for (const auto *path : {"/tempoMap/0/beat", "/tempoMap/0/bpm", "/timeSignatures/0/beat",
                          "/sections/0/startSeconds", "/sections/0/endSeconds"}) {
    for (const auto &value : {Json(true), Json("1"), Json(nullptr), Json(-1)})
      rejects_json([&](auto &t) { t[Json::json_pointer(path)] = value; });
  }
  rejects_json([](auto &t) { t["tempoMap"][0]["interpolation"] = "curve"; });
  for (const auto *field : {"numerator", "denominator"})
    for (const auto &value : {Json(0), Json(-1), Json(4.0), Json(true), Json("4"), Json(4294967296ULL)})
      rejects_json([&](auto &t) { t["timeSignatures"][0][field] = value; });
  rejects_json([](auto &t) { t["sections"][0]["id"] = 42; });
  rejects_json([](auto &t) { t["sections"][0]["name"] = false; });
  rejects_json([](auto &t) { t["sections"][1]["id"] = t["sections"][0]["id"]; });
  auto duplicate = serialize_song_configuration(configuration());
  duplicate.insert(duplicate.find("\"tempoMap\""), "\"tempoMap\":[],");
  rejects([&] { (void)parse_song_configuration(duplicate); });
}

void conversion() {
  const auto song = configuration();
  for (unsigned selection = 0; selection < 8; ++selection) {
    auto partial = song.timing;
    if (!(selection & 1)) partial.tempo_map.reset();
    if (!(selection & 2)) partial.time_signatures.reset();
    if (!(selection & 4)) partial.sections.reset();
    auto timing = restore_song_timing(partial);
    require(timing.has_value() == (selection != 0), "Restoration invented or discarded timing");
    if (!timing) continue;
    require(timing->locators.empty(), "Restoration invented raw locators");
    auto roundtrip = song;
    roundtrip.timing = capture_song_timing(*timing);
    auto expected = song;
    expected.timing = partial;
    require(serialize_song_configuration(roundtrip) == serialize_song_configuration(expected),
            "Timing conversion changed supplied values or invented missing collections");
    timing->sections.clear();
    require(song.timing.sections->size() == 3, "Restored timing shares mutable state with its source");
  }
  require(!restore_song_timing(capture_song_timing(SongTiming{})), "Empty runtime timing invented metadata");
  SongTiming locators_only;
  locators_only.locators.push_back({"locator-0", "Verse", 0, 0});
  require(!restore_song_timing(capture_song_timing(locators_only)), "Raw locators became saved timing");
  auto empty_sections = SongConfigurationTiming{};
  empty_sections.sections.emplace();
  const auto empty = restore_song_timing(empty_sections);
  require(empty && empty->tempo_map.empty() && empty->time_signatures.empty() && empty->sections.empty(),
          "Explicit empty sections invented a tempo or time signature");
  auto invalid = song.timing;
  invalid.sections->back().start_seconds = 0;
  rejects([&] { (void)restore_song_timing(invalid); });
  auto runtime = *restore_song_timing(song.timing);
  runtime.tempo_map.front().bpm = 0;
  rejects([&] { (void)capture_song_timing(runtime); });
}

} // namespace

int main(int argc, char *argv[]) {
  try {
    if (argc != 2) throw std::runtime_error("Supply a song timing configuration test case");
    const std::string_view name(argv[1]);
    if (name == "roundtrip") roundtrip();
    else if (name == "compatibility") compatibility();
    else if (name == "validation") validation();
    else if (name == "conversion") conversion();
    else throw std::runtime_error("Unknown song timing configuration test case");
  } catch (const std::exception &error) {
    std::cerr << error.what() << '\n';
    return 1;
  }
}
