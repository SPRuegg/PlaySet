#include "fixture_support.hpp"
#include "importing/ableton/ableton_locators.hpp"
#include "importing/timing/song_sections.hpp"

#include <algorithm>
#include <cmath>
#include <fstream>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>

namespace {
using namespace playset;
using namespace playset::detail;
using playset::test::TempFolder;

void require(bool condition, const char *message) {
  if (!condition) throw std::runtime_error(message);
}

void near(double actual, double expected) {
  require(std::isfinite(actual) && std::abs(actual - expected) <= 1e-10 * std::max(1.0, std::abs(expected)),
      "Locator timing differs from expected timing");
}

template <class Action> void rejects(Action action) {
  try { action(); }
  catch (const std::exception &) { return; }
  throw std::runtime_error("Invalid locator range was accepted");
}

AbletonLocators read(std::string content, const TempoMap &tempo, double start = 2, double end = 8) {
  TempFolder folder;
  const auto file = folder.path / "Locators.als";
  {
    std::ofstream output(file);
    output << "<Ableton><LiveSet><Tracks/>" << content << "</LiveSet></Ableton>";
    if (!output) throw std::runtime_error("Could not write locator fixture");
  }
  const auto document = read_ableton_document(file);
  return read_ableton_locators(document, tempo, start, end);
}

std::string collection(std::string locators) {
  return "<Locators><Locators>" + locators + "</Locators></Locators>";
}

std::string locator(const char *beat, const char *name) {
  return "<Locator><Time Value=\"" + std::string(beat) + "\"/><Name Value=\"" + name + "\"/></Locator>";
}

void positions() {
  const TempoMap tempo({{0, 120}});
  const auto result = read(collection(locator("0", "Before") + locator("8", "Chorus &amp; Ω") +
      locator("4", "Verse") + locator("8", "Chorus") + locator("16", "End") +
      locator("17", "After") + locator("5", " ")), tempo);
  require(result.locators.size() == 5 && result.warnings.empty(), "Locator range filtering failed");
  require(result.locators[0].id == "locator-1" && result.locators[1].id == "locator-2",
      "Source order or generated IDs changed");
  require(result.locators[0].name == "Chorus & Ω", "Locator text was not decoded correctly");
  near(result.locators[0].beat, 4);
  near(result.locators[0].position_seconds, 2);
  near(result.locators[1].beat, 0);
  near(result.locators[1].position_seconds, 0);
  near(result.locators[3].position_seconds, 6);
  const auto sections = build_song_sections(result.locators, 6);
  require(sections.size() == 2 && sections[0].name == "Verse" && sections[1].name == "Chorus & Ω",
      "Section derivation lost a name or included a zero-length section");
  near(sections.back().end_seconds, 6);
}

void ramps() {
  const TempoMap tempo({{0, 60, TempoInterpolation::linear}, {4, 120},
      {4, 90, TempoInterpolation::linear}, {8, 180}});
  const double start = tempo.seconds_at(2);
  const double end = tempo.seconds_at(6);
  const auto result = read(collection(locator("2", "Start") + locator("3", "Ramp") +
      locator("4", "Jump") + locator("6", "End")), tempo, start, end);
  require(result.locators.size() == 4 && result.warnings.empty(), "Ramp locator range changed");
  near(result.locators[0].position_seconds, 0);
  near(result.locators[1].position_seconds, tempo.seconds_at(3) - start);
  near(result.locators[2].position_seconds, tempo.seconds_at(4) - start);
  const auto sections = build_song_sections(result.locators, end - start);
  require(sections.size() == 3, "An end locator created a zero-length section");
  near(sections.back().end_seconds, end - start);
}

void optional() {
  const TempoMap tempo({{0, 120}});
  for (const auto content : {"", "<Locators/>", "<Locators><Locators/></Locators>"}) {
    const auto result = read(content, tempo);
    require(result.locators.empty() && result.warnings.empty(), "Missing optional locators caused a warning");
  }
  const auto invalid = collection(locator("nan", "Bad") + locator("-1", "Negative") +
      "<Locator><Name Value=\"Missing time\"/></Locator>"
      "<Locator><Time Value=\"4\"/><Name/></Locator>"
      "<Locator><Time Value=\"4\"/><Time Value=\"5\"/></Locator>" +
      locator("6", "Valid") + "<Locator><Time Value=\"8\"/></Locator>");
  const auto result = read(invalid, tempo);
  require(result.locators.size() == 2 && result.warnings.size() == 5,
      "Malformed optional locators discarded valid locators or lost warnings");
  require(result.locators[0].id == "locator-5" && result.locators[1].name.empty(),
      "Skipped or unnamed locators changed source identity");
  const auto ambiguous = read("<Locators/><Locators/>", tempo);
  require(ambiguous.locators.empty() && ambiguous.warnings.size() == 1,
      "An ambiguous optional locator collection was silently selected");
  const auto duplicate_list = read("<Locators><Locators/><Locators/></Locators>", tempo);
  require(duplicate_list.locators.empty() && duplicate_list.warnings.size() == 1,
      "Duplicate locator lists were silently selected");
}

void limits() {
  const TempoMap tempo({{0, 120}});
  std::string locators;
  for (std::size_t i = 0; i <= maximum_timing_points; ++i) locators += locator("4", "Verse");
  const auto result = read(collection(locators), tempo);
  require(result.locators.empty() && result.warnings.size() == 1,
      "An oversized locator collection was partially accepted");
  for (const auto range : {std::pair{-1.0, 8.0}, std::pair{2.0, 2.0},
      std::pair{2.0, std::numeric_limits<double>::infinity()}})
    rejects([&] { (void)read("", tempo, range.first, range.second); });
}

} // namespace

int main(int argc, char **argv) {
  try {
    if (argc != 2) throw std::invalid_argument("Choose a locator test case");
    const std::string_view name = argv[1];
    if (name == "positions") positions();
    else if (name == "ramps") ramps();
    else if (name == "optional") optional();
    else if (name == "limits") limits();
    else throw std::invalid_argument("Unknown locator test case");
  } catch (const std::exception &error) {
    std::cerr << error.what() << '\n';
    return 1;
  }
}
