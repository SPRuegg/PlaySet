#include "ableton_locators.hpp"

#include "ableton_xml.hpp"

#include <cmath>
#include <stdexcept>
#include <utility>

namespace playset::detail {

AbletonLocators read_ableton_locators(const AbletonDocument &document,
    const TempoMap &source_tempo, double audio_start_seconds, double audio_end_seconds) {
  if (!std::isfinite(audio_start_seconds) || !std::isfinite(audio_end_seconds) ||
      audio_start_seconds < 0 || audio_end_seconds <= audio_start_seconds)
    throw std::invalid_argument("Locator timing requires a finite, positive audio range.");
  const auto &live_set = ableton_live_set(document);
  const auto start_beat = source_tempo.beat_at(audio_start_seconds);
  AbletonLocators result;
  try {
    const auto *outer = xml_child(live_set, "Locators");
    const auto *list = outer ? xml_child(*outer, "Locators") : nullptr;
    if (!list) return result;
    std::size_t index = 0;
    for (const auto *locator = list->children; locator; locator = locator->next) {
      if (!xml_named(locator, "Locator")) continue;
      if (index == maximum_timing_points)
        throw std::invalid_argument("Locator collection exceeds the 100000-point limit.");
      const auto id = index++;
      try {
        const auto beat = xml_number(xml_required_child(*locator, "Time"), "Value");
        if (beat < 0) throw std::invalid_argument("Locator beat must be nonnegative.");
        const auto seconds = source_tempo.seconds_at(beat);
        if (seconds < audio_start_seconds || seconds > audio_end_seconds) continue;
        const auto relative_beat = seconds == audio_start_seconds ? 0 : beat - start_beat;
        if (relative_beat < 0)
          throw std::invalid_argument("Locator alignment exceeds supported numeric precision.");
        const auto *name_node = xml_child(*locator, "Name");
        auto name = name_node ? xml_attribute(*name_node, "Value") : std::string{};
        result.locators.push_back({"locator-" + std::to_string(id), std::move(name),
            relative_beat, seconds - audio_start_seconds});
      } catch (const std::invalid_argument &error) {
        result.warnings.push_back("Ableton locator " + std::to_string(id + 1) + ": " + error.what());
      }
    }
  } catch (const std::invalid_argument &error) {
    result.locators.clear();
    result.warnings.push_back(std::string("Ableton locators: ") + error.what());
  }
  return result;
}

} // namespace playset::detail
