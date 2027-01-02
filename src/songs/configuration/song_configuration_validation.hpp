#pragma once

#include "song_configuration.hpp"

namespace playset::detail {

void validate_song_configuration(const SongConfiguration &song);
void validate_song_configuration_timing(const SongConfigurationTiming &timing);
void validate_song_metadata(const std::optional<std::string> &name, const std::optional<std::string> &key);

} // namespace playset::detail
