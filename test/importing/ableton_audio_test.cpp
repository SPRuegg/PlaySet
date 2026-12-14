#include "fixture_support.hpp"
#include "importing/ableton/ableton_audio.hpp"

#include <array>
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

AbletonAudio read(const fs::path &folder, std::string tracks) {
  const auto file = folder / "Song.als";
  {
    std::ofstream output(file);
    output << "<Ableton><LiveSet><Tracks>" << tracks << "</Tracks></LiveSet></Ableton>";
    if (!output) throw std::runtime_error("Could not write audio layout fixture");
  }
  const auto document = read_ableton_document(file);
  return read_ableton_audio(document, file);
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

void compressed(const fs::path &aac, const fs::path &alac) {
  TempFolder folder;
  for (const auto &source : {aac, alac}) {
    const auto path = folder.path / "Piano.m4a";
    fs::copy_file(source, path, fs::copy_options::overwrite_existing);
    const auto reader = StemReader::open(path);
    auto result = read(folder.path, track(clip(absolute_reference(path), reader.info().duration_seconds())));
    require(result.song.stems.front().info().format == StemFormat::m4a, "M4A source was not prepared");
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
    else throw std::invalid_argument("Unknown audio test case");
  } catch (const std::exception &error) {
    std::cerr << error.what() << '\n';
    return 1;
  }
}
