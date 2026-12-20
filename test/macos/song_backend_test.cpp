#include "song_backend.h"
#include "fixture_support.hpp"
#include "importing/artwork_fixture.hpp"
#include "songs/song_configuration_capture.hpp"
#include "songs/song_file.hpp"
#include "playback/transport/transport.hpp"

#include <chrono>
#include <fstream>
#include <future>
#include <iostream>
#include <memory>
#include <string>
#include <thread>
#include <vector>

namespace {
namespace fs = std::filesystem;
using namespace playset;
using namespace playset::test;
using namespace std::chrono_literals;

void require(bool condition, const char *message) {
  if (!condition) throw std::runtime_error(message);
}

struct Snapshot {
  PSLoadStatus status;
  std::string source, error;
  std::vector<std::string> names, candidates, warnings;
  std::vector<double> volumes;
  std::vector<bool> muted, solo;
  double sample_rate = 0, duration = 0, master_volume = 0;
  bool master_muted = false, stopped = false;
  std::vector<uint8_t> artwork;
  uint32_t width = 0, height = 0;
  size_t tempos = 0, meters = 0;
  std::thread::id thread;

  explicit Snapshot(const PSLoadResult &result) : status(result.status), thread(std::this_thread::get_id()) {
    if (result.error) error = result.error;
    for (size_t i = 0; i < result.candidate_count; ++i) candidates.emplace_back(result.candidates[i]);
    for (size_t i = 0; i < result.warning_count; ++i) warnings.emplace_back(result.warnings[i]);
    if (!result.song) return;
    const auto &song = *result.song;
    source = song.source;
    sample_rate = song.sample_rate;
    duration = song.duration_seconds;
    master_volume = song.master_volume;
    master_muted = song.master_muted;
    stopped = song.stopped;
    for (size_t i = 0; i < song.track_count; ++i) {
      require(song.tracks[i].id == i, "Track IDs changed order");
      names.emplace_back(song.tracks[i].name);
      volumes.push_back(song.tracks[i].volume);
      muted.push_back(song.tracks[i].muted);
      solo.push_back(song.tracks[i].solo);
    }
    if (song.artwork_size) artwork.assign(song.artwork_png, song.artwork_png + song.artwork_size);
    width = song.artwork_width;
    height = song.artwork_height;
    tempos = song.tempo_point_count;
    meters = song.time_signature_count;
  }
};

struct Completion {
  std::promise<Snapshot> promise;
  static void receive(void *context, const PSLoadResult *result) {
    std::unique_ptr<Completion> completion(static_cast<Completion *>(context));
    auto &promise = completion->promise;
    try { promise.set_value(Snapshot(*result)); }
    catch (...) { promise.set_exception(std::current_exception()); }
  }
  static Snapshot wait(std::future<Snapshot> future) {
    require(future.wait_for(10s) == std::future_status::ready, "Backend did not complete the request");
    return future.get();
  }
};

using Backend = std::unique_ptr<PSBackend, decltype(&ps_backend_destroy)>;
Backend backend() {
  Backend value(ps_backend_create(), ps_backend_destroy);
  require(bool(value), "Backend could not be created");
  return value;
}
Snapshot open(PSBackend *backend, const std::vector<fs::path> &paths, const fs::path *selection = nullptr) {
  std::vector<std::string> strings;
  std::vector<const char *> pointers;
  for (const auto &path : paths) strings.push_back(path.string());
  for (const auto &path : strings) pointers.push_back(path.c_str());
  const auto selected = selection ? selection->string() : std::string{};
  auto completion = std::make_unique<Completion>();
  auto future = completion->promise.get_future();
  require(ps_backend_open(backend, pointers.data(), pointers.size(), selection ? selected.c_str() : nullptr,
      Completion::receive, completion.get()), "Valid request was not accepted");
  completion.release();
  return Completion::wait(std::move(future));
}
Snapshot inspect(PSBackend *backend) {
  auto completion = std::make_unique<Completion>();
  auto future = completion->promise.get_future();
  require(ps_backend_inspect(backend, Completion::receive, completion.get()), "Inspection was not accepted");
  completion.release();
  return Completion::wait(std::move(future));
}

void collections(const fs::path &fixtures) {
  auto session = backend();
  require(inspect(session.get()).status == PSLoadStatusEmpty, "New backend already had a song");
  TempFolder folder;
  const auto bass = folder.path / "Bass.wav", piano = folder.path / "Piano.WAV";
  write_pcm_wav(bass, 8000, 1, 16, 8000);
  write_pcm_wav(piano, 8000, 2, 16, 16000);
  auto song = open(session.get(), {folder.path});
  require(song.status == PSLoadStatusLoaded && song.stopped && song.duration == 2 &&
      song.sample_rate == 8000 && song.names == std::vector<std::string>{"Bass", "Piano"}, "Folder failed");
  require(song.thread != std::this_thread::get_id(), "Loading ran on the caller thread");
  auto selected = open(session.get(), {piano, bass});
  require(selected.status == PSLoadStatusLoaded && selected.names.front() == "Piano" &&
      selected.thread == song.thread && selected.master_volume == 1 && !selected.master_muted,
      "Selected files lost order, defaults, or worker ownership");
  const auto bad = folder.path / "Wrong.wav";
  write_pcm_wav(bad, 44100, 1, 16, 100);
  require(open(session.get(), {bass, bad}).status == PSLoadStatusFailed, "Mismatched rates were accepted");
  require(open(session.get(), {bass, fixtures / "tone.m4a"}).status == PSLoadStatusFailed,
      "Mixed formats were accepted");
  require(open(session.get(), {folder.path, bass}).status == PSLoadStatusFailed,
      "Mixed folder and file selection was accepted");
  require(inspect(session.get()).names == selected.names, "A failed load replaced the current song");
  for (const auto *name : {"tone.m4a", "tone-alac.m4a"}) {
    const auto compressed = open(session.get(), {fixtures / name});
    require(compressed.status == PSLoadStatusLoaded && compressed.stopped && compressed.sample_rate == 44100,
        "Compressed selection failed");
  }
}

void configuration() {
  TempFolder folder;
  write_pcm_wav(folder.path / "Bass.wav", 8000, 1, 16, 8000);
  Transport original(prepare_stems(folder.path));
  original.set_track_volume(0, 0.25);
  original.set_track_muted(0, true);
  original.set_track_solo(0, true);
  original.set_master_volume(0.375);
  original.set_master_muted(true);
  SongConfigurationCapture capture(original, folder.path);
  const auto file = folder.path / "Saved.PLSong";
  save_song_configuration(file, capture.capture());
  auto session = backend();
  const auto saved = open(session.get(), {file});
  require(saved.status == PSLoadStatusLoaded && saved.stopped && saved.volumes.front() == 0.25 &&
      saved.muted.front() && saved.solo.front() && saved.master_volume == 0.375 && saved.master_muted,
      "Saved settings were not restored");
  fs::remove(folder.path / "Bass.wav");
  require(open(session.get(), {file}).status == PSLoadStatusFailed, "Missing saved stems were accepted");
  require(inspect(session.get()).volumes == saved.volumes && fs::exists(file),
      "Failed restoration lost the current settings or source file");
}

void write_set(const fs::path &file) {
  std::ofstream(file) <<
      "<Ableton><LiveSet><Tracks><AudioTrack><DeviceChain><MainSequencer><Sample>"
      "<ArrangerAutomation><Events><AudioClip><CurrentStart Value=\"0\"/>"
      "<CurrentEnd Value=\"1\"/><IsWarped Value=\"false\"/>"
      "<Loop><LoopStart Value=\"0\"/><StartRelative Value=\"0\"/>"
      "<LoopEnd Value=\"1\"/><LoopOn Value=\"false\"/></Loop>"
      "<SampleRef><FileRef><RelativePathType Value=\"3\"/>"
      "<RelativePath Value=\"Bass.wav\"/></FileRef></SampleRef>"
      "</AudioClip></Events></ArrangerAutomation></Sample></MainSequencer></DeviceChain>"
      "</AudioTrack></Tracks><MasterTrack><MasterChain><Mixer>"
      "<Tempo><Manual Value=\"120\"/></Tempo><TimeSignature><Manual Value=\"201\"/>"
      "</TimeSignature></Mixer></MasterChain></MasterTrack></LiveSet></Ableton>";
}

void projects() {
  TempFolder folder;
  write_pcm_wav(folder.path / "Bass.wav", 8000, 1, 16, 8000);
  const auto set = folder.path / "First.als";
  write_set(set);
  write_artwork(folder.path / "Album.png", 32, 16);
  auto session = backend();
  const auto project = open(session.get(), {folder.path});
  require(project.status == PSLoadStatusLoaded && project.tempos == 1 && project.meters == 1 &&
      !project.artwork.empty() && project.width == 32 && project.height == 16 && project.stopped,
      "Project lost timing or artwork");
  write_set(folder.path / "Second.ALS");
  const auto ambiguous = open(session.get(), {folder.path});
  require(ambiguous.status == PSLoadStatusSelectionRequired && ambiguous.candidates.size() == 2,
      "Multiple sets did not require selection");
  require(inspect(session.get()).artwork == project.artwork, "Selection request discarded the current song");
  require(open(session.get(), {folder.path}, &set).status == PSLoadStatusLoaded, "Explicit choice failed");
  const auto outside = folder.path.parent_path() / "Outside.als";
  require(open(session.get(), {folder.path}, &outside).status == PSLoadStatusFailed, "Outside choice accepted");
  fs::remove(folder.path / "Album.png");
  require(inspect(session.get()).artwork == project.artwork, "Artwork depended on the source file");
  const auto direct = open(session.get(), {set});
  require(direct.status == PSLoadStatusLoaded && direct.tempos == 1 && direct.artwork.empty(),
      "Direct set import failed or inherited artwork");
  std::ofstream(folder.path / "Album.png") << "invalid";
  require(open(session.get(), {folder.path}, &set).status == PSLoadStatusLoaded,
      "Invalid optional artwork prevented importing");
}

void admission() {
  auto session = backend();
  Completion unused;
  const char *empty = "";
  require(!ps_backend_open(session.get(), &empty, 1, nullptr, Completion::receive, &unused) &&
      !ps_backend_open(session.get(), &empty, 257, nullptr, Completion::receive, &unused) &&
      !ps_backend_inspect(nullptr, Completion::receive, &unused) &&
      !ps_backend_inspect(session.get(), nullptr, nullptr), "Invalid API request was accepted");
  struct Gate {
    std::promise<void> entered;
    std::shared_future<void> release;
  };
  std::promise<void> release;
  Gate gate{{}, release.get_future().share()};
  auto entered = gate.entered.get_future();
  require(ps_backend_inspect(session.get(), [](void *context, const PSLoadResult *) {
    auto &gate = *static_cast<Gate *>(context);
    gate.entered.set_value();
    gate.release.wait_for(10s);
  }, &gate), "Gate request failed");
  require(entered.wait_for(10s) == std::future_status::ready, "Worker did not reach the gate");
  TempFolder folder;
  write_pcm_wav(folder.path / "Bass.wav", 8000, 1, 16, 8000);
  auto queued = std::make_unique<Completion>();
  auto future = queued->promise.get_future();
  bool accepted;
  {
    const auto source = folder.path.string();
    const char *path = source.c_str();
    accepted = ps_backend_open(session.get(), &path, 1, nullptr, Completion::receive, queued.get());
  }
  if (accepted) queued.release();
  const bool overlapped = ps_backend_inspect(session.get(), Completion::receive, &unused);
  release.set_value();
  require(accepted && !overlapped, "Overlapping request was not rejected");
  const auto copied = Completion::wait(std::move(future));
  require(copied.status == PSLoadStatusLoaded && copied.names.front() == "Bass",
      "Queued request did not own its input paths");
}
} // namespace

int main(int argc, char **argv) {
  try {
    require(argc == 3, "Choose a test case and fixture folder");
    const std::string name = argv[1];
    if (name == "collections") collections(argv[2]);
    else if (name == "configuration") configuration();
    else if (name == "projects") projects();
    else if (name == "admission") admission();
    else throw std::invalid_argument("Unknown backend test case");
  } catch (const std::exception &error) {
    std::cerr << error.what() << '\n';
    return 1;
  }
}
