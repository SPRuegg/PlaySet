#pragma once

#include "ableton_document.hpp"
#include "audio/loading/stem_loader.hpp"
#include "importing/timing/tempo_map.hpp"

#include <filesystem>

namespace playset::detail {

struct AbletonAudio {
  PreparedSong song;
  double start_seconds;
  double end_seconds;
};

[[nodiscard]] AbletonAudio read_ableton_audio(
    const AbletonDocument &document, const std::filesystem::path &set_file, const TempoMap &source_tempo);

} // namespace playset::detail
