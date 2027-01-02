#pragma once

#include "songs/playback/song_configuration_playback.hpp"

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <variant>
#include <vector>

namespace playset {

using SetEntryId = std::uint64_t;
using SetEntrySource = std::variant<std::filesystem::path, std::vector<std::filesystem::path>>;

struct SetAudioTrack {
  StemInfo source;
  double volume = 1;
  bool muted = false;
  bool solo = false;
};

struct SetAudioConfiguration {
  std::vector<SetAudioTrack> tracks;
  SongMasterConfiguration master;
  SongConfigurationTiming timing;
  std::optional<SongArtwork> artwork;
};

using SetEntryConfiguration = std::variant<SongConfiguration, SetAudioConfiguration>;

struct SetEntry {
  SetEntryId id;
  SetEntrySource source;
  SetEntryConfiguration configuration;
};

// Owned by one control thread; never call from an audio callback.
class SongSet {
public:
  using BeforeActivation = std::function<void(Transport &)>;
  explicit SongSet(Transport::OutputFactory output = make_audio_output,
                   VolumeSmoothing smoothing = VolumeSmoothing::exponential);
  SongSet(const SongSet &) = delete;
  SongSet &operator=(const SongSet &) = delete;
  [[nodiscard]] SetEntryId add(SetEntrySource source, SongConfiguration configuration);
  [[nodiscard]] SetEntryId add_and_activate(SetEntrySource source, SongConfiguration configuration,
                                           BeforeActivation before_activation = {},
                                           SongSourceScope scope = SongSourceScope::configured_tracks);
  [[nodiscard]] SetEntryId add_and_activate(SetEntrySource source, PreparedSong audio,
                                           SongConfigurationTiming timing = {},
                                           std::optional<SongArtwork> artwork = std::nullopt,
                                           BeforeActivation before_activation = {});
  [[nodiscard]] std::span<const SetEntry> entries() const noexcept;
  [[nodiscard]] const SetEntry &entry(SetEntryId id) const;
  void move(SetEntryId id, std::size_t position);
  void remove(SetEntryId id);
  void activate(SetEntryId id, BeforeActivation before_activation = {});
  [[nodiscard]] std::optional<SetEntryId> active_entry() const noexcept;
  [[nodiscard]] Transport *transport() noexcept;
  [[nodiscard]] const Transport *transport() const noexcept;

private:
  static void validate_source(const SetEntrySource &source);
  [[nodiscard]] SetEntryId append(SetEntrySource source, SetEntryConfiguration configuration);
  void commit_activation(SetEntryId id, std::unique_ptr<Transport> replacement,
                         std::optional<SetEntryConfiguration> retained) noexcept;
  Transport::OutputFactory output_;
  VolumeSmoothing smoothing_;
  std::vector<SetEntry> entries_;
  SetEntryId next_id_ = 1;
  std::optional<SetEntryId> active_id_;
  std::unique_ptr<Transport> transport_;
};

} // namespace playset
