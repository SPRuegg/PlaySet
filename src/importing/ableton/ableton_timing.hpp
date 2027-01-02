#pragma once

#include "ableton_document.hpp"
#include "importing/timing/tempo_map.hpp"
#include "songs/timing/song_timing.hpp"

namespace playset::detail {

struct AbletonTiming {
  SongTiming song;
  TempoMap source_tempo;
  double start_beat;
  double end_beat;
};

[[nodiscard]] TempoMap read_ableton_tempo(const AbletonDocument &document);

[[nodiscard]] AbletonTiming read_ableton_timing(const AbletonDocument &document,
    TempoMap source_tempo, double audio_start_seconds, double audio_end_seconds);

} // namespace playset::detail
