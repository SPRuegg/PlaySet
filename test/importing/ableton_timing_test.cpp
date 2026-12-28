#include "fixture_support.hpp"
#include "importing/ableton/ableton_timing.hpp"

#include <algorithm>
#include <cmath>
#include <fstream>
#include <iostream>
#include <limits>
#include <locale>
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
  require(std::abs(actual - expected) <= 1e-10 * std::max(1.0, std::abs(expected)),
      "Imported timing differs from expected timing");
}

template <class Action> void rejects(Action action) {
  try { action(); }
  catch (const std::exception &) { return; }
  throw std::runtime_error("Invalid Ableton timing was accepted");
}

AbletonTiming read_master(std::string master, double start = 0, double end = 10) {
  TempFolder folder;
  const auto file = folder.path / "Timing.als";
  {
    std::ofstream output(file);
    output << "<Ableton><LiveSet>" << master << "</LiveSet></Ableton>";
    if (!output) throw std::runtime_error("Could not write timing fixture");
  }
  const auto document = read_ableton_document(file);
  return read_ableton_timing(document, read_ableton_tempo(document), start, end);
}

std::string manual(std::string_view tempo = "120", std::string_view meter = "201") {
  return "<MasterTrack><MasterChain><Mixer><Tempo><Manual Value=\"" + std::string(tempo) +
      "\"/></Tempo><TimeSignature><Manual Value=\"" + std::string(meter) +
      "\"/></TimeSignature></Mixer></MasterChain></MasterTrack>";
}

std::string direct(std::string tempo, std::string meters) {
  return "<MasterTrack><DeviceChain><Mixer><Tempo><ArrangerAutomation><Events>" + tempo +
      "</Events></ArrangerAutomation></Tempo><TimeSignature><ArrangerAutomation><Events>" + meters +
      "</Events></ArrangerAutomation></TimeSignature></Mixer></DeviceChain></MasterTrack>";
}

std::string event(const char *type, const char *beat, const char *value) {
  return "<" + std::string(type) + " Time=\"" + beat + "\" Value=\"" + value + "\"/>";
}

constexpr auto initial_tempo = "<FloatEvent Time=\"-63072000\" Value=\"60\"/>";
constexpr auto initial_meter = "<EnumEvent Time=\"-63072000\" Value=\"201\"/>";

void manual_timing() {
  const auto timing = read_master(manual(), 10, 20);
  near(timing.start_beat, 20);
  near(timing.end_beat, 40);
  require(timing.song.tempo_map.size() == 1 && timing.song.time_signatures.size() == 1,
      "Constant timing acquired extra changes");
  near(timing.song.tempo_map.front().beat, 0);
  near(timing.song.tempo_map.front().bpm, 120);
  require(timing.song.time_signatures.front().numerator == 4 &&
      timing.song.time_signatures.front().denominator == 4, "4/4 was decoded incorrectly");
  const auto meters = read_master(manual("68", "303"));
  require(meters.song.time_signatures.front().numerator == 7 &&
      meters.song.time_signatures.front().denominator == 8, "7/8 was decoded incorrectly");
  near(read_master(manual("1.2e2")).song.tempo_map.front().bpm, 120);
}

class CommaPunctuation : public std::numpunct<char> {
  char do_decimal_point() const override { return ','; }
};

void locale_independence() {
  const auto original = std::locale();
  std::locale::global(std::locale(original, new CommaPunctuation));
  try {
    near(read_master(manual("120.5")).song.tempo_map.front().bpm, 120.5);
    rejects([&] { (void)read_master(manual("120,5")); });
  } catch (...) {
    std::locale::global(original);
    throw;
  }
  std::locale::global(original);
}

void automation() {
  const std::string tempo = std::string(initial_tempo) + event("FloatEvent", "4", "120") +
      event("FloatEvent", "4", "90") + event("FloatEvent", "20", "90");
  const std::string meters = std::string(initial_meter) + event("EnumEvent", "1", "303") +
      event("EnumEvent", "4", "200") + event("EnumEvent", "4", "201") + event("EnumEvent", "20", "302");
  const TempoMap source({{0, 60, TempoInterpolation::linear}, {4, 120}, {4, 90}, {20, 90}});
  const double start_seconds = source.seconds_at(2);
  const double end_seconds = source.seconds_at(6);
  const auto timing = read_master(direct(tempo, meters), start_seconds, end_seconds);
  near(timing.start_beat, 2);
  near(timing.end_beat, 6);
  near(timing.song.tempo_map.front().bpm, 90);
  require(timing.song.tempo_map.size() == 4, "Ramp or jump boundary was lost");
  near(timing.song.tempo_map[1].beat, 2);
  near(timing.song.tempo_map[1].bpm, 120);
  near(timing.song.tempo_map[2].bpm, 90);
  const TempoMap relative(timing.song.tempo_map);
  near(relative.seconds_at(4), end_seconds - start_seconds);
  require(timing.song.time_signatures.size() == 2, "Out-of-range or duplicate meter was retained");
  require(timing.song.time_signatures.front().numerator == 7 &&
      timing.song.time_signatures.front().denominator == 8, "Initial meter did not carry forward");
  near(timing.song.time_signatures[1].beat, 2);
  require(timing.song.time_signatures[1].numerator == 4, "Last meter at a shared beat did not win");

  const auto cropped = read_master(direct(tempo, meters), start_seconds, source.seconds_at(3));
  require(cropped.song.tempo_map.size() == 2, "Ramp ending outside audio was not clipped");
  near(cropped.song.tempo_map.back().bpm, 105);
  near(TempoMap(cropped.song.tempo_map).seconds_at(1), source.seconds_at(3) - start_seconds);

  const auto jump_start = read_master(direct(tempo, meters), source.seconds_at(4), source.seconds_at(6));
  near(jump_start.song.tempo_map.front().bpm, 90);
  const auto unsorted = read_master(direct(event("FloatEvent", "4", "120") + std::string(initial_tempo),
      event("EnumEvent", "4", "303") + std::string(initial_meter)));
  near(unsorted.source_tempo.bpm_at(0), 60);
}

std::string envelope(const char *id, std::string events) {
  return "<AutomationEnvelope><EnvelopeTarget><PointeeId Value=\"" + std::string(id) +
      "\"/></EnvelopeTarget><Automation><Events>" + events +
      "</Events></Automation></AutomationEnvelope>";
}

std::string targeted(std::string envelopes) {
  return "<MainTrack><DeviceChain><Mixer><Tempo><Manual Value=\"120\"/>"
      "<AutomationTarget Id=\"8\"/></Tempo><TimeSignature><Manual Value=\"201\"/>"
      "<AutomationTarget Id=\"10\"/></TimeSignature></Mixer></DeviceChain>"
      "<AutomationEnvelopes><Envelopes>" + envelopes + "</Envelopes></AutomationEnvelopes></MainTrack>";
}

void targets() {
  const auto timing = read_master(targeted(envelope("8", initial_tempo) + envelope("10",
      event("EnumEvent", "-63072000", "303")) + envelope("77", "<OtherEvent/>")));
  near(timing.song.tempo_map.front().bpm, 60);
  require(timing.song.time_signatures.front().numerator == 7, "Targeted meter was ignored");
  const auto fallback = read_master(targeted(""));
  near(fallback.song.tempo_map.front().bpm, 120);
  rejects([&] { (void)read_master(targeted(envelope("8", initial_tempo) + envelope("8", initial_tempo))); });
}

void invalid() {
  for (const auto value : {"0", "-1", "nan", "inf", "120junk", " 120", "120 ",
      "+120", "0x1p2", "1,5", "1e9999"})
    rejects([&] { (void)read_master(manual(value)); });
  for (const auto value : {"-1", "495", "2.5", "nan"})
    rejects([&] { (void)read_master(manual("120", value)); });
  rejects([&] { (void)read_master("<Tracks/>"); });
  rejects([&] { (void)read_master("<MasterTrack><MasterChain><Mixer><Tempo>"
      "<Manual Value=\"120\"/></Tempo></Mixer></MasterChain></MasterTrack>"); });
  rejects([&] { (void)read_master(direct("", initial_meter)); });
  rejects([&] { (void)read_master(direct(initial_tempo, "")); });
  rejects([&] { (void)read_master(direct(event("FloatEvent", "4", "120"), initial_meter)); });
  rejects([&] { (void)read_master(direct(initial_tempo, event("EnumEvent", "4", "201"))); });
  rejects([&] { (void)read_master(direct(event("EnumEvent", "0", "120"), initial_meter)); });
  rejects([&] { (void)read_master(direct("<FloatEvent Time=\"0\" Value=\"120\" CurveControl1X=\"0.5\"/>", initial_meter)); });
  rejects([&] { (void)read_master(direct(event("FloatEvent", "nan", "120"), initial_meter)); });
  rejects([&] { (void)read_master(manual() + manual()); });
  std::string many;
  for (std::size_t i = 0; i <= maximum_timing_points; ++i)
    many += "<EnumEvent Time=\"0\" Value=\"201\"/>";
  rejects([&] { (void)read_master(direct(initial_tempo, many)); });
  for (const auto range : {std::pair{-1.0, 10.0}, std::pair{0.0, 0.0}, std::pair{5.0, 4.0},
      std::pair{0.0, std::numeric_limits<double>::infinity()}})
    rejects([&] { (void)read_master(manual(), range.first, range.second); });
}

} // namespace

int main(int argc, char **argv) {
  try {
    if (argc != 2) throw std::invalid_argument("Choose a timing test case");
    const std::string_view name = argv[1];
    if (name == "manual") manual_timing();
    else if (name == "locale") locale_independence();
    else if (name == "automation") automation();
    else if (name == "targets") targets();
    else if (name == "invalid") invalid();
    else throw std::invalid_argument("Unknown timing test case");
  } catch (const std::exception &error) {
    std::cerr << error.what() << '\n';
    return 1;
  }
}
