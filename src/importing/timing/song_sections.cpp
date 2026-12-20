#include "song_sections.hpp"

#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>

namespace playset {
namespace {

std::string section_name(std::string_view name) {
  constexpr std::string_view whitespace = " \t\n\r\f\v";
  const auto start = name.find_first_not_of(whitespace);
  if (start == std::string_view::npos) return {};
  return std::string(name.substr(start, name.find_last_not_of(whitespace) - start + 1));
}

} // namespace

std::vector<SongSection> build_song_sections(std::span<const SongLocator> locators, double duration_seconds) {
  if (!std::isfinite(duration_seconds) || duration_seconds <= 0)
    throw std::invalid_argument("Section building requires a finite, positive song duration.");
  if (locators.size() > maximum_timing_points)
    throw std::invalid_argument("Section building supports at most 100000 locators.");
  std::vector<SongSection> sections;
  for (const auto &locator : locators) {
    if (!std::isfinite(locator.position_seconds) || locator.position_seconds < 0)
      throw std::invalid_argument("Locator positions must be finite and nonnegative.");
    if (locator.position_seconds >= duration_seconds) continue;
    auto name = section_name(locator.name);
    if (!name.empty()) sections.push_back({{}, std::move(name), locator.position_seconds, 0});
  }
  std::stable_sort(sections.begin(), sections.end(), [](const SongSection &a, const SongSection &b) {
    return a.start_seconds < b.start_seconds;
  });
  sections.erase(std::unique(sections.begin(), sections.end(), [](const SongSection &a, const SongSection &b) {
    return a.start_seconds == b.start_seconds;
  }), sections.end());
  for (std::size_t i = 0; i < sections.size(); ++i) {
    sections[i].id = "section-" + std::to_string(i);
    sections[i].end_seconds = i + 1 < sections.size() ? sections[i + 1].start_seconds : duration_seconds;
  }
  return sections;
}

} // namespace playset
