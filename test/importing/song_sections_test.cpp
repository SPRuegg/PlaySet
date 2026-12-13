#include "importing/timing/song_sections.hpp"

#include <cmath>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace {
using namespace playset;

void require(bool condition, const char *message) {
  if (!condition) throw std::runtime_error(message);
}

template <class Action> void rejects(Action action) {
  try { action(); }
  catch (const std::exception &) { return; }
  throw std::runtime_error("Invalid section timing was accepted");
}

void sections() {
  const std::vector<SongLocator> locators{
      {"locator-0", "Chorus", 20, 10}, {"locator-1", " Intro \t", 0, 0},
      {"locator-2", "Chorus", 40, 20}, {"locator-3", "Ending Ω", 60, 30}};
  const auto result = build_song_sections(locators, 40);
  require(result.size() == 4, "Repeated section names were merged");
  for (std::size_t i = 0; i < result.size(); ++i) {
    require(result[i].id == "section-" + std::to_string(i), "Section IDs are not distinct");
    require(result[i].start_seconds == i * 10 && result[i].end_seconds == (i + 1) * 10,
        "Section boundaries do not follow chronological locators");
  }
  require(result[0].name == "Intro" && result[1].name == "Chorus" &&
      result[2].name == "Chorus" && result[3].name == "Ending Ω", "Names changed unexpectedly");
  require(locators[0].position_seconds == 10 && locators[1].name == " Intro \t",
      "Building sections changed the input locators");
}

void boundaries() {
  const std::vector<SongLocator> locators{
      {"a", "", 0, 0}, {"b", " \t\r\n", 2, 1}, {"c", "Verse", 4, 2},
      {"d", "", 6, 3}, {"e", "First Chorus", 8, 4}, {"f", "Second Chorus", 8, 4},
      {"g", "End", 12, 6}, {"h", "After", 14, 7}};
  const auto result = build_song_sections(locators, 6);
  require(result.size() == 2, "Unnamed, shared, or ending positions created extra sections");
  require(result[0].start_seconds == 2 && result[0].end_seconds == 4 &&
      result[1].start_seconds == 4 && result[1].end_seconds == 6,
      "Section boundaries or final duration changed");
  require(result[1].name == "First Chorus", "The first named locator at a shared position did not win");
  require(build_song_sections({}, 6).empty(), "Missing locators created invented sections");
  const std::vector<SongLocator> unnamed{{"a", " ", 0, 0}, {"b", "", 2, 1}};
  require(build_song_sections(unnamed, 6).empty(), "Unnamed locators created invented sections");
}

void invalid() {
  for (const auto duration : {0.0, -1.0, std::numeric_limits<double>::infinity(),
      std::numeric_limits<double>::quiet_NaN()})
    rejects([&] { (void)build_song_sections({}, duration); });
  for (const auto position : {-1.0, std::numeric_limits<double>::infinity(),
      std::numeric_limits<double>::quiet_NaN()}) {
    const std::vector<SongLocator> locators{{"a", "Verse", 0, position}};
    rejects([&] { (void)build_song_sections(locators, 10); });
  }
  const std::vector<SongLocator> oversized(maximum_timing_points + 1);
  rejects([&] { (void)build_song_sections(oversized, 10); });
}

} // namespace

int main(int argc, char **argv) {
  try {
    if (argc != 2) throw std::invalid_argument("Choose a section test case");
    const std::string_view name = argv[1];
    if (name == "sections") sections();
    else if (name == "boundaries") boundaries();
    else if (name == "invalid") invalid();
    else throw std::invalid_argument("Unknown section test case");
  } catch (const std::exception &error) {
    std::cerr << error.what() << '\n';
    return 1;
  }
}
