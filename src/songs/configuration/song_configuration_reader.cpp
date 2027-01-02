#include "song_configuration.hpp"

#include "song_configuration_validation.hpp"
#include "songs/artwork/song_configuration_artwork.hpp"

#include <nlohmann/json.hpp>

#include <initializer_list>
#include <limits>
#include <set>
#include <stdexcept>

namespace playset {
namespace {
using Json = nlohmann::json;

void require_fields(const Json &value, std::initializer_list<const char *> fields,
                    std::initializer_list<const char *> optional_fields = {}) {
  if (!value.is_object())
    throw std::invalid_argument("Song configuration fields are missing or unsupported.");
  for (const auto *field : fields)
    if (!value.contains(field))
      throw std::invalid_argument(std::string("Missing song configuration field: ") + field);
  auto expected = fields.size();
  for (const auto *field : optional_fields)
    if (value.contains(field)) ++expected;
  if (value.size() != expected)
    throw std::invalid_argument("Song configuration fields are missing or unsupported.");
}

std::uint32_t unsigned_integer(const Json &value) {
  if (!value.is_number_unsigned() || value.get<std::uint64_t>() > std::numeric_limits<std::uint32_t>::max())
    throw std::invalid_argument("Song versions and counts must be unsigned 32-bit integers.");
  return value.get<std::uint32_t>();
}

std::string text_field(const Json &value) {
  if (!value.is_string()) throw std::invalid_argument("Song text fields must be strings.");
  return value.get<std::string>();
}

double volume_field(const Json &value) {
  if (!value.is_number()) throw std::invalid_argument("Song volumes must be numbers.");
  return value.get<double>();
}

bool boolean_field(const Json &value) {
  if (!value.is_boolean()) throw std::invalid_argument("Song mute and solo fields must be booleans.");
  return value.get<bool>();
}

Sha256Digest digest_field(const Json &value) {
  const auto text = text_field(value);
  if (text.size() != 64) throw std::invalid_argument("Fingerprint digests require 64 lowercase hexadecimal characters.");
  const auto nibble = [](char c) -> std::uint8_t {
    if (c >= '0' && c <= '9') return static_cast<std::uint8_t>(c - '0');
    if (c >= 'a' && c <= 'f') return static_cast<std::uint8_t>(c - 'a' + 10);
    throw std::invalid_argument("Fingerprint digests require 64 lowercase hexadecimal characters.");
  };
  Sha256Digest result{};
  for (std::size_t i = 0; i < result.size(); ++i)
    result[i] = static_cast<std::uint8_t>((nibble(text[i * 2]) << 4) | nibble(text[i * 2 + 1]));
  return result;
}

StemFingerprint individual_fingerprint(const Json &value) {
  require_fields(value, {"version", "digest"});
  return {unsigned_integer(value.at("version")), digest_field(value.at("digest"))};
}

double timing_number(const Json &value) {
  if (!value.is_number()) throw std::invalid_argument("Song timing values must be numbers.");
  return value.get<double>();
}

void require_timing_array(const Json &value) {
  if (!value.is_array() || value.size() > maximum_timing_points)
    throw std::invalid_argument("Song timing collections must be arrays with at most 100000 entries.");
}

SongConfigurationTiming read_timing(const Json &value) {
  require_fields(value, {}, {"tempoMap", "timeSignatures", "sections"});
  if (value.empty()) throw std::invalid_argument("Song timing requires at least one timing collection.");
  SongConfigurationTiming timing;
  if (value.contains("tempoMap")) {
    const auto &points = value.at("tempoMap");
    require_timing_array(points);
    timing.tempo_map.emplace();
    for (const auto &point : points) {
      require_fields(point, {"beat", "bpm", "interpolation"});
      const auto interpolation = text_field(point.at("interpolation"));
      if (interpolation != "step" && interpolation != "linear")
        throw std::invalid_argument("Song tempo interpolation must be step or linear.");
      timing.tempo_map->push_back({timing_number(point.at("beat")), timing_number(point.at("bpm")),
                                  interpolation == "step" ? TempoInterpolation::step : TempoInterpolation::linear});
    }
  }
  if (value.contains("timeSignatures")) {
    const auto &points = value.at("timeSignatures");
    require_timing_array(points);
    timing.time_signatures.emplace();
    for (const auto &point : points) {
      require_fields(point, {"beat", "numerator", "denominator"});
      timing.time_signatures->push_back({timing_number(point.at("beat")),
                                         unsigned_integer(point.at("numerator")),
                                         unsigned_integer(point.at("denominator"))});
    }
  }
  if (value.contains("sections")) {
    const auto &sections = value.at("sections");
    require_timing_array(sections);
    timing.sections.emplace();
    for (const auto &section : sections) {
      require_fields(section, {"id", "name", "startSeconds", "endSeconds"});
      timing.sections->push_back({text_field(section.at("id")), text_field(section.at("name")),
                                  timing_number(section.at("startSeconds")), timing_number(section.at("endSeconds"))});
    }
  }
  return timing;
}

Json read_json(std::string_view text) {
  if (text.empty() || text.size() > maximum_song_configuration_bytes || text.find('\0') != text.npos)
    throw std::invalid_argument("Song JSON must be nonempty, at most 2 MiB, and contain no raw null bytes.");
  std::vector<std::set<std::string>> object_keys;
  const auto check = [&](int depth, Json::parse_event_t event, Json &parsed) {
    if (depth > 16) throw std::invalid_argument("Song JSON is nested too deeply.");
    if (event == Json::parse_event_t::object_start) object_keys.emplace_back();
    else if (event == Json::parse_event_t::object_end) object_keys.pop_back();
    else if (event == Json::parse_event_t::key &&
             !object_keys.back().insert(parsed.get<std::string>()).second)
      throw std::invalid_argument("Duplicate JSON keys are not allowed in song configurations.");
    return true;
  };
  return Json::parse(text.begin(), text.end(), check);
}
}

SongConfiguration parse_song_configuration(std::string_view text) {
  try {
    const auto document = read_json(text);
    require_fields(document, {"schemaVersion", "id", "stemFolder", "fingerprint", "tracks", "master"},
                    {"timing", "artwork", "name", "key"});
    SongConfiguration song;
    song.schema_version = unsigned_integer(document.at("schemaVersion"));
    if (song.schema_version < 1 || song.schema_version > song_schema_version)
      throw std::invalid_argument("Unsupported song configuration schema version.");
    if (document.contains("name")) song.name = text_field(document.at("name"));
    if (document.contains("key")) song.key = text_field(document.at("key"));
    if (document.contains("timing")) {
      if (song.schema_version == 1)
        throw std::invalid_argument("Timing metadata requires song schema version 2.");
      song.timing = read_timing(document.at("timing"));
    }
    if (document.contains("artwork")) {
      if (song.schema_version < 3)
        throw std::invalid_argument("Embedded artwork requires song schema version 3.");
      const auto &artwork = document.at("artwork");
      require_fields(artwork, {"format", "width", "height", "data"});
      if (text_field(artwork.at("format")) != "png")
        throw std::invalid_argument("Embedded artwork must use PNG format.");
      song.artwork = SongArtwork{detail::decode_artwork_png(text_field(artwork.at("data"))),
          unsigned_integer(artwork.at("width")), unsigned_integer(artwork.at("height"))};
    }
    song.id = text_field(document.at("id"));
    song.stem_folder = text_field(document.at("stemFolder"));
    const auto &collection = document.at("fingerprint");
    require_fields(collection, {"version", "stemCount", "digest"});
    song.fingerprint = {unsigned_integer(collection.at("version")),
                         unsigned_integer(collection.at("stemCount")), digest_field(collection.at("digest"))};
    const auto &tracks = document.at("tracks");
    if (!tracks.is_array() || tracks.empty() || tracks.size() > maximum_fingerprint_stems)
      throw std::invalid_argument("Song tracks must be an array containing 1 through 256 tracks.");
    song.tracks.reserve(tracks.size());
    for (const auto &track : tracks) {
      require_fields(track, {"id", "file", "fingerprint", "volume", "mute", "solo"});
      song.tracks.push_back({text_field(track.at("id")), text_field(track.at("file")),
                             track.at("fingerprint").is_null() ? std::nullopt :
                                 std::optional{individual_fingerprint(track.at("fingerprint"))},
                             volume_field(track.at("volume")), boolean_field(track.at("mute")),
                             boolean_field(track.at("solo"))});
    }
    const auto &master = document.at("master");
    require_fields(master, {"volume", "mute"});
    song.master = {volume_field(master.at("volume")), boolean_field(master.at("mute"))};
    detail::validate_song_configuration(song);
    return song;
  } catch (const Json::exception &) {
    throw std::invalid_argument("Invalid song configuration JSON.");
  }
}

} // namespace playset
