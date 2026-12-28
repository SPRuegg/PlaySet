#include "fixture_support.hpp"
#include "importing/ableton/ableton_audio.hpp"

#include <array>
#include <cmath>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {
using namespace playset;
using namespace playset::detail;
using playset::test::TempFolder;
using playset::test::write_pcm_wav;
namespace fs = std::filesystem;

void require(bool condition, const char *message) {
  if (!condition) throw std::runtime_error(message);
}

template <class Action> void rejects(Action action) {
  try { action(); }
  catch (const std::exception &) { return; }
  throw std::runtime_error("Unsupported audio layout was accepted");
}

std::string escaped(std::string_view value) {
  std::string result;
  for (const char c : value) {
    if (c == '&') result += "&amp;";
    else if (c == '"') result += "&quot;";
    else if (c == '<') result += "&lt;";
    else result += c;
  }
  return result;
}

std::string absolute_reference(const fs::path &file) {
  return "<FileRef><Path Value=\"" + escaped(file.string()) + "\"/></FileRef>";
}

std::string clip(std::string reference, double duration = 1, double start = 30) {
  return "<AudioClip><CurrentStart Value=\"" + std::to_string(start) +
      "\"/><CurrentEnd Value=\"" + std::to_string(start + duration) +
      "\"/><IsWarped Value=\"false\"/><Loop><LoopStart Value=\"0\"/>"
      "<StartRelative Value=\"0\"/><LoopOn Value=\"false\"/><LoopEnd Value=\"" +
      std::to_string(duration) + "\"/></Loop><SampleRef>" + reference +
      "</SampleRef><PitchCoarse Value=\"0\"/><PitchFine Value=\"0\"/>"
      "<SampleVolume Value=\"1\"/></AudioClip>";
}

std::string track(std::string clips, std::string_view container = "Sample") {
  return "<AudioTrack><DeviceChain><MainSequencer><" + std::string(container) +
      "><ArrangerAutomation><Events>" + clips + "</Events></ArrangerAutomation></" +
      std::string(container) + "></MainSequencer></DeviceChain></AudioTrack>";
}

AbletonAudio read(const fs::path &folder, std::string tracks, const TempoMap &tempo = TempoMap({{0, 60}})) {
  const auto file = folder / "Song.als";
  {
    std::ofstream output(file);
    output << "<Ableton><LiveSet><Tracks>" << tracks << "</Tracks></LiveSet></Ableton>";
    if (!output) throw std::runtime_error("Could not write audio layout fixture");
  }
  const auto document = read_ableton_document(file);
  return read_ableton_audio(document, file, tempo);
}

void references() {
  TempFolder folder;
  fs::create_directory(folder.path / "MultiTracks");
  const auto first = folder.path / "MultiTracks/Piano & Guide Ω.wav";
  const auto second = folder.path / "MultiTracks/Bass.wav";
  write_pcm_wav(first, 44100, 1, 16, 44100);
  write_pcm_wav(second, 44100, 2, 16, 22050);
  const std::array references{
      absolute_reference(first),
      std::string("<FileRef><RelativePathType Value=\"3\"/><RelativePath "
          "Value=\"MultiTracks/Piano &amp; Guide Ω.wav\"/></FileRef>"),
      std::string("<FileRef><RelativePathType Value=\"1\"/><RelativePath>"
          "<RelativePathElement Dir=\"MultiTracks\"/></RelativePath>"
          "<Name Value=\"Piano &amp; Guide Ω.wav\"/></FileRef>")};
  // Unreferenced files must not become stems or invalidate a selected collection.
  std::ofstream(folder.path / "MultiTracks/Unrelated.m4a") << "not audio";
  for (const auto &reference : references) {
    auto result = read(folder.path, track(clip(reference)) + track(clip(absolute_reference(second), 0.5), "ClipTimeable"));
    require(result.start_seconds == 30 && result.end_seconds == 31, "Audio bounds changed");
    require(result.song.stems.size() == 2 && result.song.sample_rate == 44100 &&
        result.song.duration_seconds == 1, "Collection timing or count changed");
    require(result.song.stems[0].info().path == fs::canonical(first) &&
        result.song.stems[1].info().path == fs::canonical(second), "Track order or canonical paths changed");
    std::array<float, 2> samples{};
    require(result.song.stems[0].read(samples) == 1 && samples[0] == 0.25f,
        "Preparing audio changed the source position or samples");
  }
}

void replace(std::string &xml, std::string_view from, std::string_view to) {
  const auto position = xml.find(from);
  if (position == std::string::npos) throw std::runtime_error("Missing fixture field");
  xml.replace(position, from.size(), to);
}

std::string beat_clip(std::string reference, double duration, const TempoMap &tempo, double start = 0) {
  auto xml = clip(std::move(reference), duration, start);
  replace(xml, "CurrentStart Value=\"" + std::to_string(start) + "\"",
      "CurrentStart Value=\"" + std::to_string(tempo.beat_at(start)) + "\"");
  replace(xml, "CurrentEnd Value=\"" + std::to_string(start + duration) + "\"",
      "CurrentEnd Value=\"" + std::to_string(tempo.beat_at(start + duration)) + "\"");
  return xml;
}

void layout() {
  TempFolder folder;
  const auto file = folder.path / "Piano.wav";
  write_pcm_wav(file, 44100, 1, 16, 44100);
  const auto original = clip(absolute_reference(file));
  const std::vector<std::pair<std::string, std::string>> changes{
      {"IsWarped Value=\"false\"", "IsWarped Value=\"true\""},
      {"LoopOn Value=\"false\"", "LoopOn Value=\"true\""},
      {"LoopStart Value=\"0\"", "LoopStart Value=\"1\""},
      {"StartRelative Value=\"0\"", "StartRelative Value=\"0.5\""},
      {"PitchCoarse Value=\"0\"", "PitchCoarse Value=\"12\""},
      {"PitchFine Value=\"0\"", "PitchFine Value=\"1\""},
      {"SampleVolume Value=\"1\"", "SampleVolume Value=\"0.5\""},
      {"CurrentStart Value=\"30.000000\"", "CurrentStart Value=\"nan\""},
      {"CurrentStart Value=\"30.000000\"", "CurrentStart Value=\"-1\""},
      {"CurrentEnd Value=\"31.000000\"", "CurrentEnd Value=\"30\""},
      {"LoopEnd Value=\"1.000000\"", "LoopEnd Value=\"0.5\""},
      {"</AudioClip>", "<Reverse Value=\"true\"/></AudioClip>"},
      {"</AudioClip>", "<Disabled Value=\"true\"/></AudioClip>"},
      {"</AudioClip>", "<Fades><FadeInLength Value=\"0.01\"/></Fades></AudioClip>"},
      {"</AudioClip>", "<IsSongTempoMaster Value=\"true\"/></AudioClip>"},
      {"</AudioClip>", "<IsSongTempoLeader Value=\"true\"/></AudioClip>"},
      {"</AudioClip>", "<CurrentStart Value=\"30\"/></AudioClip>"},
      {"IsWarped Value=\"false\"", "IsWarped Value=\"0\""}};
  for (const auto &[from, to] : changes) {
    auto xml = original;
    replace(xml, from, to);
    rejects([&] { (void)read(folder.path, track(xml)); });
  }
  rejects([&] { (void)read(folder.path, track(original + original)); });
  rejects([&] { (void)read(folder.path, track(clip(absolute_reference(file), 0.5))); });
  const auto second = folder.path / "Bass.wav";
  write_pcm_wav(second, 44100, 1, 16, 44100);
  rejects([&] { (void)read(folder.path, track(original) + track(clip(absolute_reference(second), 1, 31))); });
  rejects([&] { (void)read(folder.path, track("<Unexpected/>")); });
  // Session clips and take lanes do not count as arrangement audio.
  rejects([&] { (void)read(folder.path, "<AudioTrack><DeviceChain><MainSequencer/>"
      "</DeviceChain><TakeLanes>" + original + "</TakeLanes></AudioTrack>"); });
}

void sources() {
  TempFolder folder;
  const auto first = folder.path / "Piano.wav";
  write_pcm_wav(first, 44100, 1, 16, 44100);
  const auto original = track(clip(absolute_reference(first)));
  rejects([&] { (void)read(folder.path, ""); });
  rejects([&] { (void)read(folder.path, original + original); });
  rejects([&] { (void)read(folder.path, track(clip(absolute_reference(folder.path / "Missing.wav")))); });
  rejects([&] { (void)read(folder.path, track(clip(absolute_reference(folder.path)))); });
  const auto second = folder.path / "Bass.wav";
  write_pcm_wav(second, 48000, 1, 16, 48000);
  rejects([&] { (void)read(folder.path, original + track(clip(absolute_reference(second)))); });
  const auto unsupported = folder.path / "Audio.aiff";
  fs::copy_file(first, unsupported);
  rejects([&] { (void)read(folder.path, track(clip(absolute_reference(unsupported)))); });
  rejects([&] { (void)read(folder.path, track(clip("<FileRef><Path Value=\"relative.wav\"/></FileRef>"))); });
  for (const auto base : {"0", "2", "99"}) {
    rejects([&] { (void)read(folder.path, track(clip(std::string("<FileRef><RelativePathType Value=\"") +
        base + "\"/><RelativePath Value=\"Piano.wav\"/></FileRef>"))); });
  }
  std::vector<fs::path> too_many(257, first);
  rejects([&] { (void)prepare_stems(std::span<const fs::path>(too_many)); });
}

void timing() {
  TempFolder folder;
  const auto first = folder.path / "Piano.wav";
  const auto second = folder.path / "Bass.wav";
  write_pcm_wav(first, 44100, 1, 16, 44100);
  write_pcm_wav(second, 44100, 1, 16, 22050);
  const TempoMap tempo({{0, 120}, {4, 60}});
  const auto stems = track(beat_clip(absolute_reference(first), 1, tempo, 1)) +
      track(beat_clip(absolute_reference(second), 0.5, tempo, 1), "ClipTimeable");
  const auto audio = read(folder.path, stems, tempo);
  require(audio.start_seconds == 1 && audio.end_seconds == 2 && audio.song.duration_seconds == 1,
      "Beat-based clip ranges were not converted to seconds");
  const auto seconds = read(folder.path, track(clip(absolute_reference(first), 1, 2)) +
      track(clip(absolute_reference(second), 0.5, 2)), tempo);
  require(seconds.start_seconds == 2 && seconds.end_seconds == 3,
      "Second-based clip ranges were incorrectly converted");

  const TempoMap ramp({{0, 60, TempoInterpolation::linear}, {4, 120}});
  const auto ramp_clip = beat_clip(absolute_reference(first), 1, ramp, 1);
  const auto ramp_audio = read(folder.path, track(ramp_clip), ramp);
  require(std::abs(ramp_audio.start_seconds - 1) < 1.0 / 44100 &&
      std::abs(ramp_audio.end_seconds - 2) < 1.0 / 44100,
      "Clip ranges did not follow tempo ramps");

  // The beat endpoint includes several tempo changes and rounded serialization.
  const auto automated_file = folder.path / "Automated.wav";
  write_pcm_wav(automated_file, 44100, 1, 16, 19630695);
  const TempoMap automated({{0, 132}, {926, 126}, {927, 115.5}, {929.5, 47}, {930, 132}});
  auto automated_clip = clip(absolute_reference(automated_file), 19630695.0 / 44100, 0);
  replace(automated_clip, "CurrentEnd Value=\"445.140476\"", "CurrentEnd Value=\"978.00003043831168\"");
  const auto automated_audio = read(folder.path, track(automated_clip), automated);
  require(automated_audio.start_seconds == 0 &&
      std::abs(automated_audio.end_seconds - automated_audio.song.duration_seconds) < 1.0 / 44100,
      "Automated arrangement endpoint did not match the complete source");
}

void timing_failures() {
  TempFolder folder;
  const auto first = folder.path / "Piano.wav";
  const auto second = folder.path / "Bass.wav";
  write_pcm_wav(first, 44100, 1, 16, 44100);
  write_pcm_wav(second, 44100, 1, 16, 44100);
  const TempoMap tempo({{0, 120}});
  const auto complete = beat_clip(absolute_reference(first), 1, tempo);
  auto trimmed = complete;
  replace(trimmed, "CurrentEnd Value=\"2.000000\"", "CurrentEnd Value=\"1.500000\"");
  rejects([&] { (void)read(folder.path, track(trimmed), tempo); });
  auto trimmed_source = complete;
  replace(trimmed_source, "LoopEnd Value=\"1.000000\"", "LoopEnd Value=\"0.5\"");
  rejects([&] { (void)read(folder.path, track(trimmed_source), tempo); });
  const auto legacy = clip(absolute_reference(second), 1, 0);
  rejects([&] { (void)read(folder.path, track(complete) + track(legacy), tempo); });

  const TempoMap ambiguous({{0, 120}, {4, 60}});
  bool ambiguity_reported = false;
  try { (void)read(folder.path, track(clip(absolute_reference(first), 1, 30)), ambiguous); }
  catch (const std::invalid_argument &error) {
    ambiguity_reported = std::string_view(error.what()).starts_with("Ambiguous Ableton arrangement clip timing:");
  }
  require(ambiguity_reported, "Conflicting interpretations did not report ambiguous timing");
  auto invalid_end = complete;
  replace(invalid_end, "CurrentEnd Value=\"2.000000\"", "CurrentEnd Value=\"inf\"");
  rejects([&] { (void)read(folder.path, track(invalid_end), tempo); });

  auto rounded = complete;
  replace(rounded, "CurrentEnd Value=\"2.000000\"", "CurrentEnd Value=\"2.00003\"");
  (void)read(folder.path, track(rounded), tempo);
  replace(rounded, "CurrentEnd Value=\"2.00003\"", "CurrentEnd Value=\"2.0001\"");
  rejects([&] { (void)read(folder.path, track(rounded), tempo); });
}

void compressed(const fs::path &aac, const fs::path &alac) {
  TempFolder folder;
  for (const auto &source : {aac, alac}) {
    const auto path = folder.path / "Piano.m4a";
    fs::copy_file(source, path, fs::copy_options::overwrite_existing);
    const auto reader = StemReader::open(path);
    auto result = read(folder.path, track(clip(absolute_reference(path), reader.info().duration_seconds())));
    require(result.song.stems.front().info().format == StemFormat::m4a, "M4A source was not prepared");
    const TempoMap tempo({{0, 120}});
    auto beat_result = read(folder.path,
        track(beat_clip(absolute_reference(path), reader.info().duration_seconds(), tempo)), tempo);
    require(std::abs(beat_result.end_seconds - reader.info().duration_seconds()) < 1.0 / 44100,
        "Beat-based M4A clip duration changed");
    const auto wav = folder.path / "Bass.wav";
    write_pcm_wav(wav, 44100, 1, 16, 44100);
    rejects([&] { (void)read(folder.path, track(clip(absolute_reference(path), reader.info().duration_seconds())) +
        track(clip(absolute_reference(wav)))); });
  }
}

} // namespace

int main(int argc, char **argv) {
  try {
    if (argc != 4) throw std::invalid_argument("Choose an audio test case and M4A fixtures");
    const std::string_view name = argv[1];
    if (name == "references") references();
    else if (name == "layout") layout();
    else if (name == "sources") sources();
    else if (name == "compressed") compressed(argv[2], argv[3]);
    else if (name == "timing") timing();
    else if (name == "timing_failures") timing_failures();
    else throw std::invalid_argument("Unknown audio test case");
  } catch (const std::exception &error) {
    std::cerr << error.what() << '\n';
    return 1;
  }
}
