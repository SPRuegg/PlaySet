#include "song_import.hpp"

#include "ableton/ableton_audio.hpp"
#include "ableton/ableton_document.hpp"
#include "ableton/ableton_locators.hpp"
#include "ableton/ableton_timing.hpp"
#include "timing/song_sections.hpp"

#include <utility>

namespace playset {

ImportedSong import_song(const std::filesystem::path &file) {
  const auto source = std::filesystem::canonical(file);
  const auto document = detail::read_ableton_document(source);
  auto tempo = detail::read_ableton_tempo(document);
  auto audio = detail::read_ableton_audio(document, source, tempo);
  auto timing = detail::read_ableton_timing(document, std::move(tempo), audio.start_seconds, audio.end_seconds);
  auto locators = detail::read_ableton_locators(document, timing.source_tempo,
      audio.start_seconds, audio.end_seconds);
  timing.song.locators = std::move(locators.locators);
  timing.song.sections = build_song_sections(timing.song.locators, audio.song.duration_seconds);
  return {source, std::move(audio.song), std::move(timing.song), std::move(locators.warnings), std::nullopt};
}

} // namespace playset
