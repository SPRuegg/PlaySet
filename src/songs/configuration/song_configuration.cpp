#include "song_configuration.hpp"

#include "song_configuration_validation.hpp"
#include "songs/artwork/song_configuration_artwork.hpp"

#include <nlohmann/json.hpp>

#include <stdexcept>
#include <utility>

namespace playset {
namespace {
using Json = nlohmann::ordered_json;

Json encode(const StemFingerprint &fingerprint) {
  return {{"version", fingerprint.version}, {"digest", fingerprint.hex_digest()}};
}
}

std::string serialize_song_configuration(const SongConfiguration &song) {
  detail::validate_song_configuration(song);
  Json tracks = Json::array();
  for (const auto &track : song.tracks) {
    tracks.push_back({{"id", track.id}, {"file", track.file.generic_string()},
                      {"fingerprint", track.fingerprint ? encode(*track.fingerprint) : Json(nullptr)},
                      {"volume", track.volume}, {"mute", track.muted}, {"solo", track.solo}});
  }
  Json document{
      {"schemaVersion", song.schema_version}, {"id", song.id},
      {"stemFolder", song.stem_folder.generic_string()},
      {"fingerprint", {{"version", song.fingerprint.version},
                       {"stemCount", song.fingerprint.stem_count},
                       {"digest", song.fingerprint.hex_digest()}}},
      {"tracks", std::move(tracks)},
      {"master", {{"volume", song.master.volume}, {"mute", song.master.muted}}}};
  if (song.name) document["name"] = *song.name;
  if (song.key) document["key"] = *song.key;
  Json timing = Json::object();
  if (song.timing.tempo_map) {
    auto &points = timing["tempoMap"] = Json::array();
    for (const auto &point : *song.timing.tempo_map)
      points.push_back({{"beat", point.beat}, {"bpm", point.bpm},
                        {"interpolation", point.interpolation_to_next == TempoInterpolation::step ? "step" : "linear"}});
  }
  if (song.timing.time_signatures) {
    auto &points = timing["timeSignatures"] = Json::array();
    for (const auto &point : *song.timing.time_signatures)
      points.push_back({{"beat", point.beat}, {"numerator", point.numerator}, {"denominator", point.denominator}});
  }
  if (song.timing.sections) {
    auto &sections = timing["sections"] = Json::array();
    for (const auto &section : *song.timing.sections)
      sections.push_back({{"id", section.id}, {"name", section.name},
                          {"startSeconds", section.start_seconds}, {"endSeconds", section.end_seconds}});
  }
  if (!timing.empty()) document["timing"] = std::move(timing);
  if (song.artwork)
    document["artwork"] = {{"format", "png"}, {"width", song.artwork->width},
                            {"height", song.artwork->height}, {"data", detail::encode_artwork_png(song.artwork->png)}};
  try {
    auto text = document.dump(2) + '\n';
    if (text.size() > maximum_song_configuration_bytes)
      throw std::invalid_argument("Song configuration exceeds the 2 MiB size limit.");
    return text;
  } catch (const Json::type_error &) {
    throw std::invalid_argument("Song configuration text must use valid UTF-8.");
  }
}

} // namespace playset
