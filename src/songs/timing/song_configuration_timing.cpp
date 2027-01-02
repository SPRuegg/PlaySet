#include "songs/configuration/song_configuration.hpp"

#include "songs/configuration/song_configuration_validation.hpp"

namespace playset {

SongConfigurationTiming capture_song_timing(const SongTiming &timing) {
  SongConfigurationTiming result;
  if (!timing.tempo_map.empty()) result.tempo_map = timing.tempo_map;
  if (!timing.time_signatures.empty()) result.time_signatures = timing.time_signatures;
  if (!timing.sections.empty()) result.sections = timing.sections;
  detail::validate_song_configuration_timing(result);
  return result;
}

std::optional<SongTiming> restore_song_timing(const SongConfigurationTiming &timing) {
  detail::validate_song_configuration_timing(timing);
  if (!timing.tempo_map && !timing.time_signatures && !timing.sections) return std::nullopt;
  SongTiming result;
  if (timing.tempo_map) result.tempo_map = *timing.tempo_map;
  if (timing.time_signatures) result.time_signatures = *timing.time_signatures;
  if (timing.sections) result.sections = *timing.sections;
  return result;
}

} // namespace playset
