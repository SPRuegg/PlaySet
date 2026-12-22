#include "ableton_timing.hpp"

#include "ableton_xml.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <optional>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace playset::detail {
namespace {

const xmlNode &master_track(const xmlNode &live_set) {
  const auto *master = xml_child(live_set, "MasterTrack");
  const auto *main = xml_child(live_set, "MainTrack");
  if (master && main) throw std::invalid_argument("Ambiguous Ableton main track.");
  if (!master && !main) throw std::invalid_argument("Ableton set tempo and time signature are missing.");
  return master ? *master : *main;
}

const xmlNode &master_mixer(const xmlNode &master) {
  const auto *device = xml_child(master, "DeviceChain");
  const auto *chain = xml_child(master, "MasterChain");
  if (device && chain) throw std::invalid_argument("Ambiguous Ableton main mixer.");
  if (!device && !chain) throw std::invalid_argument("Ableton main mixer is missing.");
  return xml_required_child(device ? *device : *chain, "Mixer");
}

std::vector<const xmlNode *> automation_events(
    const xmlNode &master, const xmlNode &parameter, const char *event_name) {
  const xmlNode *events = nullptr;
  if (const auto *direct = xml_child(parameter, "ArrangerAutomation")) events = xml_child(*direct, "Events");
  const auto *target = xml_child(parameter, "AutomationTarget");
  const auto *envelopes = xml_child(master, "AutomationEnvelopes");
  const auto *list = envelopes ? xml_child(*envelopes, "Envelopes") : nullptr;
  bool matched = false;
  if (target && list) {
    const auto id = xml_attribute(*target, "Id");
    if (id.empty()) throw std::invalid_argument("Empty Ableton automation target.");
    for (const auto *envelope = list->children; envelope; envelope = envelope->next) {
      if (!xml_named(envelope, "AutomationEnvelope")) continue;
      const auto &reference = xml_required_child(xml_required_child(*envelope, "EnvelopeTarget"), "PointeeId");
      if (xml_attribute(reference, "Value") != id) continue;
      if (matched || events) throw std::invalid_argument("Multiple Ableton envelopes target one timing parameter.");
      matched = true;
      events = &xml_required_child(xml_required_child(*envelope, "Automation"), "Events");
    }
  }
  std::vector<const xmlNode *> result;
  if (events) {
    for (const auto *event = events->children; event; event = event->next) {
      if (event->type != XML_ELEMENT_NODE) continue;
      if (!xml_named(event, event_name)) throw std::invalid_argument("Unsupported Ableton timing event.");
      if (result.size() == maximum_timing_points)
        throw std::invalid_argument("Ableton timing exceeds the event limit.");
      result.push_back(event);
    }
  }
  return result;
}

template <class Point> std::vector<Point> normalize(std::vector<Point> points) {
  std::stable_sort(points.begin(), points.end(), [](const Point &a, const Point &b) { return a.beat < b.beat; });
  const auto first = std::lower_bound(points.begin(), points.end(), 0.0,
      [](const Point &point, double beat) { return point.beat < beat; });
  std::optional<Point> initial;
  if (first != points.begin() && (first == points.end() || first->beat != 0)) initial = *(first - 1);
  points.erase(points.begin(), first);
  if (initial) {
    initial->beat = 0;
    points.insert(points.begin(), *initial);
  }
  if (points.empty() || points.front().beat != 0)
    throw std::invalid_argument("Ableton timing must define a value at arrangement beat zero.");
  return points;
}

TempoMap read_tempo(const xmlNode &master, const xmlNode &parameter) {
  const auto events = automation_events(master, parameter, "FloatEvent");
  std::vector<TempoPoint> points;
  for (const auto *event : events) {
    for (const auto *attribute = event->properties; attribute; attribute = attribute->next)
      if (std::string(reinterpret_cast<const char *>(attribute->name)).starts_with("CurveControl"))
        throw std::invalid_argument("Curved Ableton tempo automation is unsupported.");
    const auto bpm = xml_number(*event, "Value");
    if (bpm <= 0) throw std::invalid_argument("Ableton tempo must be positive.");
    points.push_back({xml_number(*event, "Time"), bpm, TempoInterpolation::linear});
  }
  if (points.empty()) points.push_back({0, xml_number(xml_required_child(parameter, "Manual"), "Value")});
  return TempoMap(normalize(std::move(points)));
}

TimeSignaturePoint meter(double beat, double encoded) {
  constexpr std::array<std::uint32_t, 5> denominators{1, 2, 4, 8, 16};
  if (encoded < 0 || std::floor(encoded) != encoded || encoded >= 99 * denominators.size())
    throw std::invalid_argument("Unsupported Ableton time signature.");
  const auto value = static_cast<std::uint32_t>(encoded);
  return {beat, value % 99 + 1, denominators[value / 99]};
}

std::vector<TimeSignaturePoint> read_meters(const xmlNode &master, const xmlNode &parameter) {
  const auto events = automation_events(master, parameter, "EnumEvent");
  std::vector<TimeSignaturePoint> points;
  for (const auto *event : events)
    points.push_back(meter(xml_number(*event, "Time"), xml_number(*event, "Value")));
  if (points.empty()) points.push_back(meter(0, xml_number(xml_required_child(parameter, "Manual"), "Value")));
  return normalize(std::move(points));
}

SongTiming crop(const TempoMap &tempo, const std::vector<TimeSignaturePoint> &meters, double start, double end) {
  SongTiming song;
  song.tempo_map.push_back({0, tempo.bpm_at(start), tempo.interpolation_at(start)});
  for (const auto &point : tempo.points()) {
    if (point.beat > start && point.beat <= end)
      song.tempo_map.push_back({point.beat - start, point.bpm, point.interpolation_to_next});
  }
  // A ramp ending beyond the audio still determines tempo inside the audio range.
  if (tempo.interpolation_at(end) == TempoInterpolation::linear && song.tempo_map.back().beat < end - start)
    song.tempo_map.push_back({end - start, tempo.bpm_at(end), TempoInterpolation::step});
  song.tempo_map.back().interpolation_to_next = TempoInterpolation::step;
  const auto active = std::upper_bound(meters.begin(), meters.end(), start,
      [](double beat, const TimeSignaturePoint &point) { return beat < point.beat; });
  auto initial = *(active - 1);
  initial.beat = 0;
  song.time_signatures.push_back(initial);
  for (const auto &point : meters) {
    if (point.beat <= start || point.beat > end) continue;
    auto relative = point;
    relative.beat -= start;
    if (song.time_signatures.back().beat == relative.beat) song.time_signatures.back() = relative;
    else song.time_signatures.push_back(relative);
  }
  return song;
}

} // namespace

TempoMap read_ableton_tempo(const AbletonDocument &document) {
  const auto &master = master_track(ableton_live_set(document));
  return read_tempo(master, xml_required_child(master_mixer(master), "Tempo"));
}

AbletonTiming read_ableton_timing(const AbletonDocument &document, TempoMap tempo,
    double audio_start_seconds, double audio_end_seconds) {
  if (!std::isfinite(audio_start_seconds) || !std::isfinite(audio_end_seconds) ||
      audio_start_seconds < 0 || audio_end_seconds <= audio_start_seconds)
    throw std::invalid_argument("Audio timing requires a finite, positive arrangement range.");
  const auto &master = master_track(ableton_live_set(document));
  const auto &mixer = master_mixer(master);
  const auto meters = read_meters(master, xml_required_child(mixer, "TimeSignature"));
  const auto start = tempo.beat_at(audio_start_seconds);
  const auto end = tempo.beat_at(audio_end_seconds);
  if (end <= start) throw std::invalid_argument("Audio range is too short to distinguish in beats.");
  auto song = crop(tempo, meters, start, end);
  (void)TempoMap(song.tempo_map);
  return {std::move(song), std::move(tempo), start, end};
}

} // namespace playset::detail
