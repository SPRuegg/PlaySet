#include "ableton_audio.hpp"

#include "ableton_xml.hpp"

#include <algorithm>
#include <cmath>
#include <set>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace playset::detail {
namespace {

struct Clip {
  std::filesystem::path file;
  double start;
  double end;
  double source_end;
};

double number(const xmlNode &parent, const char *name) {
  return xml_number(xml_required_child(parent, name), "Value");
}

void require_default_number(const xmlNode &parent, const char *name, double expected) {
  if (const auto *node = xml_child(parent, name); node && xml_number(*node, "Value") != expected)
    throw std::invalid_argument(std::string("Unsupported Ableton clip setting: ") + name);
}

void require_false(const xmlNode &parent, const char *name, bool required = false) {
  const auto *node = required ? &xml_required_child(parent, name) : xml_child(parent, name);
  if (node && xml_boolean(*node, "Value"))
    throw std::invalid_argument(std::string("Unsupported Ableton clip setting: ") + name);
}

std::filesystem::path resolve_file(const xmlNode &clip, const std::filesystem::path &folder) {
  const auto &reference = xml_required_child(xml_required_child(clip, "SampleRef"), "FileRef");
  if (const auto *path = xml_child(reference, "Path")) {
    const std::filesystem::path absolute(xml_attribute(*path, "Value"));
    if (!absolute.empty()) {
      if (!absolute.is_absolute()) throw std::invalid_argument("Ableton Path must be absolute.");
      return std::filesystem::canonical(absolute);
    }
  }
  const auto &relative = xml_required_child(reference, "RelativePath");
  const auto type = number(reference, "RelativePathType");
  if (type != 1 && type != 3)
    throw std::invalid_argument("Unsupported Ableton relative path base.");
  std::filesystem::path path;
  if (xmlHasProp(&relative, BAD_CAST "Value")) {
    path = xml_attribute(relative, "Value");
  } else {
    for (const auto *part = relative.children; part; part = part->next) {
      if (!xml_named(part, "RelativePathElement")) continue;
      const std::filesystem::path directory(xml_attribute(*part, "Dir"));
      if (directory.empty() || directory.has_parent_path())
        throw std::invalid_argument("Invalid Ableton relative directory.");
      path /= directory;
    }
    const std::filesystem::path name(xml_attribute(xml_required_child(reference, "Name"), "Value"));
    if (name.empty() || name.has_parent_path())
      throw std::invalid_argument("Invalid Ableton source filename.");
    path /= name;
  }
  if (path.empty() || path.is_absolute())
    throw std::invalid_argument("Invalid Ableton relative source path.");
  return std::filesystem::canonical(folder / path);
}

Clip read_clip(const xmlNode &clip, const std::filesystem::path &folder) {
  require_false(clip, "IsWarped", true);
  require_false(clip, "Disabled");
  require_false(clip, "Reverse");
  require_false(clip, "IsSongTempoMaster");
  require_false(clip, "IsSongTempoLeader");
  require_default_number(clip, "PitchCoarse", 0);
  require_default_number(clip, "PitchFine", 0);
  require_default_number(clip, "SampleVolume", 1);
  const auto &loop = xml_required_child(clip, "Loop");
  require_false(loop, "LoopOn", true);
  if (number(loop, "LoopStart") != 0 || number(loop, "StartRelative") != 0)
    throw std::invalid_argument("Ableton clips must start at the beginning of their source audio.");
  if (const auto *fades = xml_child(clip, "Fades")) {
    require_default_number(*fades, "FadeInLength", 0);
    require_default_number(*fades, "FadeOutLength", 0);
    require_default_number(*fades, "CrossfadeInState", 0);
  }
  const auto start = number(clip, "CurrentStart");
  const auto end = number(clip, "CurrentEnd");
  if (start < 0 || end <= start)
    throw std::invalid_argument("Invalid or trimmed Ableton audio clip range.");
  return {resolve_file(clip, folder), start, end, number(loop, "LoopEnd")};
}

const xmlNode *arrangement_events(const xmlNode &track) {
  const auto &sequencer = xml_required_child(xml_required_child(track, "DeviceChain"), "MainSequencer");
  const auto *sample = xml_child(sequencer, "Sample");
  const auto *clip_timeable = xml_child(sequencer, "ClipTimeable");
  if (sample && clip_timeable) throw std::invalid_argument("Ambiguous Ableton arrangement clip layout.");
  const auto *container = sample ? sample : clip_timeable;
  if (!container) return nullptr;
  const auto *automation = xml_child(*container, "ArrangerAutomation");
  return automation ? xml_child(*automation, "Events") : nullptr;
}

} // namespace

AbletonAudio read_ableton_audio(const AbletonDocument &document,
    const std::filesystem::path &set_file, const TempoMap &source_tempo) {
  const auto folder = std::filesystem::canonical(set_file).parent_path();
  const auto &tracks = xml_required_child(ableton_live_set(document), "Tracks");
  std::vector<Clip> clips;
  std::vector<std::filesystem::path> paths;
  std::set<std::filesystem::path> sources;
  for (const auto *track = tracks.children; track; track = track->next) {
    if (!xml_named(track, "AudioTrack")) continue;
    const auto *events = arrangement_events(*track);
    if (!events) continue;
    const xmlNode *audio_clip = nullptr;
    for (const auto *event = events->children; event; event = event->next) {
      if (event->type != XML_ELEMENT_NODE) continue;
      if (!xml_named(event, "AudioClip"))
        throw std::invalid_argument("Unsupported Ableton arrangement audio event.");
      if (audio_clip) throw std::invalid_argument("Only one arrangement clip per audio track is supported.");
      audio_clip = event;
    }
    if (!audio_clip) continue;
    if (clips.size() == 256) throw std::invalid_argument("A song supports at most 256 stems.");
    auto clip = read_clip(*audio_clip, folder);
    if (!sources.insert(clip.file).second)
      throw std::invalid_argument("Multiple Ableton tracks reference the same source audio.");
    paths.push_back(clip.file);
    clips.push_back(std::move(clip));
  }
  auto song = prepare_stems(std::span<const std::filesystem::path>(paths));
  const auto start = clips.front().start;
  double end = start;
  const auto beat_start_seconds = source_tempo.seconds_at(start);
  double beat_end_seconds = beat_start_seconds;
  bool seconds_match = true;
  bool beats_match = true;
  for (std::size_t i = 0; i < clips.size(); ++i) {
    if (clips[i].start != start)
      throw std::invalid_argument("Ableton audio clips must share a start position.");
    // Serialized clip endpoints can be rounded; allow at most one source frame.
    const auto &info = song.stems[i].info();
    const auto tolerance = 1 / info.sample_rate;
    const auto beat_end = source_tempo.seconds_at(clips[i].end);
    seconds_match &= std::abs((clips[i].end - start) - info.duration_seconds()) <= tolerance;
    beats_match &= beat_end > beat_start_seconds &&
        std::abs((beat_end - beat_start_seconds) - info.duration_seconds()) <= tolerance;
    if (std::abs(clips[i].source_end - info.duration_seconds()) > tolerance)
      throw std::invalid_argument("Ableton clips must contain their complete source audio: " + clips[i].file.string());
    end = std::max(end, clips[i].end);
    beat_end_seconds = std::max(beat_end_seconds, beat_end);
  }
  if (!seconds_match && !beats_match)
    throw std::invalid_argument("Ableton clip ranges do not consistently match their complete source audio.");
  const auto tolerance = 1 / song.sample_rate;
  if (seconds_match && beats_match &&
      (std::abs(start - beat_start_seconds) > tolerance || std::abs(end - beat_end_seconds) > tolerance))
    throw std::invalid_argument("Ambiguous Ableton arrangement clip timing: both seconds and beats match the source audio.");
  return {std::move(song), seconds_match ? start : beat_start_seconds, seconds_match ? end : beat_end_seconds};
}

} // namespace playset::detail
