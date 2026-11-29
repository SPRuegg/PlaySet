#include "song_configuration.hpp"

#include "song_configuration_validation.hpp"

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
  const Json document{
      {"schemaVersion", song.schema_version}, {"id", song.id},
      {"stemFolder", song.stem_folder.generic_string()},
      {"fingerprint", {{"version", song.fingerprint.version},
                       {"stemCount", song.fingerprint.stem_count},
                       {"digest", song.fingerprint.hex_digest()}}},
      {"tracks", std::move(tracks)},
      {"master", {{"volume", song.master.volume}, {"mute", song.master.muted}}}};
  try {
    auto text = document.dump(2) + '\n';
    if (text.size() > maximum_song_configuration_bytes)
      throw std::invalid_argument("Song configuration exceeds the 1 MiB size limit.");
    return text;
  } catch (const Json::type_error &) {
    throw std::invalid_argument("Song configuration text must use valid UTF-8.");
  }
}

} // namespace playset
