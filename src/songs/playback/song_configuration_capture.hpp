#pragma once

#include "songs/configuration/song_configuration.hpp"

#include <cstddef>

namespace playset {
class Transport;

class SongConfigurationCapture {
public:
  SongConfigurationCapture(Transport &transport, const std::filesystem::path &stem_folder,
                           SongConfigurationTiming timing = {}, std::optional<SongArtwork> artwork = std::nullopt);
  SongConfigurationCapture(Transport &transport, const SongConfiguration &song);
  SongConfigurationCapture(const SongConfigurationCapture &) = delete;
  SongConfigurationCapture &operator=(const SongConfigurationCapture &) = delete;
  [[nodiscard]] SongConfiguration capture();

private:
  struct Source {
    std::size_t track_id;
    std::string id;
    std::filesystem::path path;
    std::optional<StemFingerprint> fingerprint;
  };

  void bind_sources(const SongConfiguration *song);

  Transport &transport_;
  std::string id_;
  std::filesystem::path stem_folder_;
  SongConfigurationTiming timing_;
  std::optional<SongArtwork> artwork_;
  std::optional<std::string> name_;
  std::optional<std::string> key_;
  std::vector<Source> sources_;
  std::optional<StemCollectionFingerprint> expected_;
};

} // namespace playset
