#pragma once

#include "audio/fingerprinting/stem_collection.hpp"

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace playset {

inline constexpr std::uint32_t song_schema_version = 1;
inline constexpr std::size_t maximum_song_configuration_bytes = 1024 * 1024;

struct SongTrackConfiguration {
  std::string id;
  std::filesystem::path file;
  std::optional<StemFingerprint> fingerprint;
  double volume = 1;
  bool muted = false;
  bool solo = false;
};

struct SongMasterConfiguration {
  double volume = 1;
  bool muted = false;
};

struct SongConfiguration {
  std::uint32_t schema_version = song_schema_version;
  std::string id;
  std::filesystem::path stem_folder;
  StemCollectionFingerprint fingerprint;
  std::vector<SongTrackConfiguration> tracks;
  SongMasterConfiguration master;
};

// Validates and returns JSON without accessing source audio or writing a file.
[[nodiscard]] std::string serialize_song_configuration(const SongConfiguration &song);
[[nodiscard]] SongConfiguration parse_song_configuration(std::string_view text);

} // namespace playset
