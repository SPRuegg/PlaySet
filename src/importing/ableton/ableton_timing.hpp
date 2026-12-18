#pragma once

#include "ableton_document.hpp"
#include "importing/timing/tempo_map.hpp"
#include "songs/song_timing.hpp"

namespace playset::detail {

struct AbletonTiming {
  SongTiming song;
  TempoMap source_tempo;
  double start_beat;
  double end_beat;
};

[[nodiscard]] AbletonTiming read_ableton_timing(
    const AbletonDocument &document, double audio_start_seconds, double audio_end_seconds);

} // namespace playset::detail
