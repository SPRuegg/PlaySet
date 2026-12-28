#include "fixture_support.hpp"
#include "artwork_fixture.hpp"
#include "importing/ableton/ableton_project.hpp"

#include <array>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>
#include <string_view>

namespace {
using namespace playset;
using playset::test::TempFolder;
namespace fs = std::filesystem;

void require(bool condition, const char *message) {
  if (!condition) throw std::runtime_error(message);
}

template <class Action> void rejects(Action action) {
  try { action(); }
  catch (const std::exception &) { return; }
  throw std::runtime_error("Invalid project selection was accepted");
}

void write(const fs::path &file, std::string_view text) {
  std::ofstream output(file);
  output << text;
  if (!output) throw std::runtime_error("Could not write project fixture");
}

void write_set(const fs::path &file) {
  write(file,
      "<Ableton><LiveSet><Tracks><AudioTrack><DeviceChain><MainSequencer><Sample>"
      "<ArrangerAutomation><Events><AudioClip><CurrentStart Value=\"0\"/>"
      "<CurrentEnd Value=\"1\"/><IsWarped Value=\"false\"/>"
      "<Loop><LoopStart Value=\"0\"/><StartRelative Value=\"0\"/>"
      "<LoopEnd Value=\"1\"/><LoopOn Value=\"false\"/></Loop>"
      "<SampleRef><FileRef><RelativePathType Value=\"3\"/>"
      "<RelativePath Value=\"Stems/Bass.wav\"/></FileRef></SampleRef>"
      "</AudioClip></Events></ArrangerAutomation></Sample></MainSequencer></DeviceChain>"
      "</AudioTrack></Tracks><MasterTrack><MasterChain><Mixer>"
      "<Tempo><Manual Value=\"120\"/></Tempo><TimeSignature><Manual Value=\"201\"/>"
      "</TimeSignature></Mixer></MasterChain></MasterTrack></LiveSet></Ableton>");
}

void write_stems(const fs::path &folder) {
  fs::create_directory(folder / "Stems");
  playset::test::write_pcm_wav(folder / "Stems/Bass.wav", 8000, 1, 16, 8000);
}

void discovery() {
  TempFolder folder;
  write(folder.path / "z.als", "not parsed during discovery");
  write(folder.path / "A.ALS", "not parsed during discovery");
  write(folder.path / "Song.als.bak", "ignored");
  write(folder.path / "Album.jpg", "ignored");
  fs::create_directory(folder.path / "Directory.als");
  fs::create_directory(folder.path / "Backup");
  write(folder.path / "Backup/Old.als", "ignored");
  fs::create_symlink(folder.path / "z.als", folder.path / "Linked.als");
  fs::create_directory_symlink(folder.path / "Backup", folder.path / "Other.als");
  const auto candidates = discover_ableton_sets(folder.path);
  require(candidates.size() == 2 && candidates[0] == fs::canonical(folder.path / "A.ALS") &&
      candidates[1] == fs::canonical(folder.path / "z.als"), "Discovery scanned extra files or changed order");
  require(discover_ableton_sets(folder.path / "Directory.als").empty(), "Empty folder had candidates");
}

void single() {
  TempFolder folder;
  write_stems(folder.path);
  const auto file = folder.path / "Example Set Ω.AlS";
  write_set(file);
  auto imported = import_ableton_project(folder.path);
  require(imported.source_file == fs::canonical(file), "Single-set discovery chose a different source");
  require(imported.audio.stems.size() == 1 && imported.audio.sample_rate == 8000 &&
      imported.audio.duration_seconds == 1, "Discovered set did not use the existing audio importer");
  require(imported.timing.tempo_map.front().bpm == 120 &&
      imported.timing.time_signatures.front().numerator == 4 && imported.warnings.empty(),
      "Discovered set lost its timing");
  std::array<float, 2> samples{};
  require(imported.audio.stems.front().read(samples) == 1 && samples[0] == 0.25f,
      "Project discovery altered the source position or audio");
  const auto selected = import_ableton_project(folder.path, file.filename());
  require(selected.source_file == fs::canonical(file), "Explicit single-set selection failed");
  require(fs::exists(file) && fs::exists(folder.path / "Stems/Bass.wav"), "Import removed source files");
}

void selection() {
  TempFolder folder;
  write_stems(folder.path);
  const auto first = folder.path / "A.als";
  const auto second = folder.path / "Second Ω.als";
  write(first, "invalid set must not be picked automatically");
  write_set(second);
  bool requested = false;
  try { (void)import_ableton_project(folder.path); }
  catch (const AbletonSetSelectionRequired &error) {
    requested = true;
    require(error.candidates().size() == 2 && error.candidates()[0] == fs::canonical(first) &&
        error.candidates()[1] == fs::canonical(second), "Selection request omitted or reordered candidates");
  }
  require(requested, "Multiple sets did not require an explicit selection");
  auto imported = import_ableton_project(folder.path, second.filename());
  require(imported.source_file == fs::canonical(second), "Relative selection did not import the chosen set");
  require(import_ableton_project(folder.path, fs::canonical(second)).source_file == imported.source_file,
      "Absolute selection did not import the chosen set");
  rejects([&] { (void)import_ableton_project(folder.path, first); });
  fs::remove(second);
  rejects([&] { (void)import_ableton_project(folder.path, second.filename()); });
  std::array<float, 2> samples{};
  require(imported.audio.stems.front().read(samples) == 1 && samples[0] == 0.25f &&
      imported.timing.tempo_map.front().bpm == 120, "A rejected selection altered an earlier result");
}

void failures() {
  TempFolder folder;
  TempFolder outside;
  require(discover_ableton_sets(folder.path).empty(), "Empty project returned candidates");
  rejects([&] { (void)import_ableton_project(folder.path); });
  rejects([&] { (void)discover_ableton_sets(folder.path / "Missing"); });
  const auto file = folder.path / "Only.als";
  write_set(file);
  rejects([&] { (void)discover_ableton_sets(file); });
  rejects([&] { (void)import_ableton_project(folder.path); });
  write_stems(folder.path);
  const auto other = outside.path / "Other.als";
  write_set(other);
  rejects([&] { (void)import_ableton_project(folder.path, other); });
  rejects([&] { (void)import_ableton_project(folder.path, fs::path{}); });
  fs::create_directory(folder.path / "Backup");
  write_set(folder.path / "Backup/Older.als");
  rejects([&] { (void)import_ableton_project(folder.path, fs::path("Backup/Older.als")); });
  rejects([&] { (void)import_ableton_project(folder.path, fs::path("Missing.als")); });
  require(import_ableton_project(folder.path).source_file == fs::canonical(file),
      "Rejected selections changed later discovery");
}

void artwork() {
  TempFolder folder;
  write_stems(folder.path);
  write_set(folder.path / "Song.als");
  const auto image = folder.path / "Album.png";
  playset::test::write_artwork(image, 512, 256);
  auto imported = import_ableton_project(folder.path);
  require(imported.artwork && imported.artwork->width == 256 && imported.artwork->height == 128 &&
      !imported.artwork->png.empty(), "Project artwork was not attached to the imported song");
  const auto bytes = imported.artwork->png;
  fs::remove(image);
  require(imported.artwork->png == bytes, "Artwork still depended on the original image file");
  require(!import_ableton_project(folder.path).artwork, "Missing artwork prevented importing or retained an old image");
  write(image, "invalid image");
  require(!import_ableton_project(folder.path).artwork, "Invalid artwork prevented importing");
  require(imported.audio.stems.size() == 1 && imported.timing.tempo_map.front().bpm == 120,
      "Artwork handling changed prepared audio or timing");
}

} // namespace

int main(int argc, char **argv) {
  try {
    if (argc != 2) throw std::invalid_argument("Choose a project test case");
    const std::string_view name = argv[1];
    if (name == "discovery") discovery();
    else if (name == "single") single();
    else if (name == "selection") selection();
    else if (name == "failures") failures();
    else if (name == "artwork") artwork();
    else throw std::invalid_argument("Unknown project test case");
  } catch (const std::exception &error) {
    std::cerr << error.what() << '\n';
    return 1;
  }
}
