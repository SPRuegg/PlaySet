#pragma once

#include "ableton_document.hpp"
#include "importing/timing/tempo_map.hpp"
#include "songs/timing/song_timing.hpp"

#include <string>
#include <vector>

namespace playset::detail {

struct AbletonLocators {
  std::vector<SongLocator> locators;
  std::vector<std::string> warnings;
};

[[nodiscard]] AbletonLocators read_ableton_locators(const AbletonDocument &document,
    const TempoMap &source_tempo, double audio_start_seconds, double audio_end_seconds);

} // namespace playset::detail
