#include "fixture_support.hpp"
#include "audio/loading/stem_loader.hpp"
#include "songs/relinking/song_configuration_relink.hpp"

#include <algorithm>
#include <array>
#include <iostream>
#include <stdexcept>
#include <string>

namespace {
using namespace playset;
using namespace playset::test;
fs::path replacement_source, replacement_target;
}

namespace playset {
// Replaces an inspected source after its playback reader opens, before fingerprinting.
PreparedSong prepare_stems(std::span<const fs::path> files) {
  PreparedSong prepared{8000, 0, {}};
  for (const auto &file : files) {
    prepared.stems.push_back(StemReader::open(file));
    prepared.duration_seconds = std::max(prepared.duration_seconds, prepared.stems.back().info().duration_seconds());
  }
  const auto temporary = replacement_target.parent_path() / "replacement";
  fs::copy_file(replacement_source, temporary);
  fs::rename(temporary, replacement_target);
  return prepared;
}
}

int main() {
  try {
    for (const auto *changed : {"Bass.wav", "Click.wav"}) {
      TempFolder root;
      const auto original = root.path / "Original", replacement = root.path / "Replacement";
      fs::create_directory(original);
      fs::create_directory(replacement);
      for (const auto *name : {"Bass.wav", "Click.wav"}) {
        write_pcm_wav(original / name, 8000, 1, 16, 8000);
        fs::copy_file(original / name, replacement / name);
      }
      const std::array paths{original / "Bass.wav", original / "Click.wav"};
      const auto expected = fingerprint_stems(paths);
      SongConfiguration song;
      song.id = "changing-source";
      song.stem_folder = fs::canonical(original);
      song.fingerprint = expected.fingerprint;
      song.tracks = {{"bass", "Bass.wav", expected.stems.front().fingerprint}, {"click", "Click.wav", std::nullopt}};
      replacement_source = original / changed;
      replacement_target = replacement / changed;
      {
        std::ofstream edited(replacement_target, std::ios::binary | std::ios::in | std::ios::out);
        edited.seekp(44);
        write_little_endian(edited, 4096, 2);
        if (!edited.good()) throw std::runtime_error("Could not change source fixture");
      }
      bool rejected = false;
      try { (void)relink_song_configuration(song, replacement); }
      catch (const std::runtime_error &) { rejected = true; }
      if (!rejected) throw std::runtime_error("A source replaced after inspection was accepted");
      const std::array current{replacement / "Bass.wav", replacement / "Click.wav"};
      if (fingerprint_stems(current).fingerprint != song.fingerprint)
        throw std::runtime_error("Replacement fixture did not match the expected musical fingerprint");
    }
  } catch (const std::exception &error) {
    std::cerr << error.what() << '\n';
    return 1;
  }
}
