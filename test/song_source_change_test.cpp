#include "fixture_support.hpp"
#include "songs/playback/song_configuration_playback.hpp"

#include <array>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <utility>

namespace {
using namespace playset;
using namespace playset::test;
bool replace_during_preparation = false;

void replace_source(const fs::path &folder) {
  const auto replacement = folder / "replacement";
  write_pcm_wav(replacement, 8000, 1, 16, 8000);
  {
    std::ofstream edited(replacement, std::ios::binary | std::ios::in | std::ios::out);
    edited.seekp(44);
    write_little_endian(edited, 4096, 2);
  }
  fs::rename(replacement, folder / "Bass.wav");
}

struct SilentOutput final : PlaybackOutput {
  void play() override {}
  void pause() override {}
  void seek(std::int64_t) override {}
  std::int64_t position_frames() const override { return 0; }
  bool finished() override { return false; }
};
}

namespace playset {
// This test executable supplies the preparation boundary so replacement is deterministic.
PreparedSong prepare_stems(std::span<const std::filesystem::path> files) {
  PreparedSong prepared{8000, 1, {}};
  prepared.stems.push_back(StemReader::open(files.front()));
  if (replace_during_preparation) replace_source(files.front().parent_path());
  return prepared;
}

PreparedSong prepare_stems(const std::filesystem::path &folder) {
  const std::array paths{folder / "Bass.wav"};
  return prepare_stems(paths);
}
}

namespace {
void check_source_change(SongSourceScope scope) {
  replace_during_preparation = false;
  TempFolder folder;
  const auto path = folder.path / "Bass.wav";
  replace_source(folder.path);
  const std::array paths{path};
  const auto expected = fingerprint_stems(paths);
  SongConfiguration song;
  song.id = "source-change";
  song.stem_folder = fs::canonical(folder.path);
  song.fingerprint = expected.fingerprint;
  song.tracks = {{"track-0", "Bass.wav", expected.stems.front().fingerprint}};
  write_pcm_wav(path, 8000, 1, 16, 8000);
  auto current = std::make_unique<Transport>(prepare_stems(folder.path),
      [](BufferedPlayback &, double) { return std::make_unique<SilentOutput>(); });
  auto *original = current.get();
  bool output_created = false;
  replace_during_preparation = true;
  bool rejected = false;
  try {
    current = restore_song_configuration(song, [&](BufferedPlayback &, double) {
      output_created = true;
      return std::make_unique<SilentOutput>();
    }, VolumeSmoothing::exponential, scope);
  } catch (const std::runtime_error &) { rejected = true; }
  if (!rejected || output_created || current.get() != original)
    throw std::runtime_error("Replacement between preparation and verification was accepted");
  // The replacement genuinely matches the saved fingerprint; metadata must close the gap.
  if (fingerprint_stems(paths).fingerprint != song.fingerprint)
    throw std::runtime_error("Replacement fixture did not match the saved configuration");
}
} // namespace

int main() {
  try {
    check_source_change(playset::SongSourceScope::complete_folder);
    check_source_change(playset::SongSourceScope::configured_tracks);
  } catch (const std::exception &error) {
    std::cerr << error.what() << '\n';
    return 1;
  }
}
