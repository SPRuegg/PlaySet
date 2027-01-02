#include "song_set.hpp"

#include "songs/playback/song_configuration_playback.hpp"
#include "songs/configuration/song_configuration_validation.hpp"
#include "audio/fingerprinting/macos/fingerprint_source.hpp"

#include <algorithm>
#include <stdexcept>
#include <type_traits>
#include <utility>

namespace playset {
namespace {

SetEntryConfiguration retain_mixer(const SetEntryConfiguration &configuration, Transport &transport) {
  auto retained = configuration;
  const auto tracks = transport.tracks();
  const auto state = transport.snapshot();
  std::visit([&](auto &song) {
    for (std::size_t i = 0; i < tracks.size(); ++i) {
      auto &track = song.tracks.at(i);
      track.volume = tracks[i].volume;
      track.muted = tracks[i].muted;
      track.solo = tracks[i].solo;
    }
    song.master = {state.master_volume, state.master_muted};
  }, retained);
  return retained;
}

std::vector<detail::FingerprintSourceVersion> source_versions(const PreparedSong &audio) {
  std::vector<detail::FingerprintSourceVersion> versions;
  versions.reserve(audio.stems.size());
  for (const auto &stem : audio.stems)
    versions.push_back(detail::FingerprintSource(stem.info().path).version());
  return versions;
}

void verify_sources(const std::vector<detail::FingerprintSourceVersion> &versions) {
  for (const auto &version : versions) version.verify_unchanged();
}

std::unique_ptr<Transport> restore_entry(const SongConfiguration &song,
                                       const Transport::OutputFactory &output,
                                       VolumeSmoothing smoothing) {
  return restore_song_configuration(song, output, smoothing, SongSourceScope::configured_tracks);
}

std::unique_ptr<Transport> restore_entry(const SetAudioConfiguration &song,
                                       const Transport::OutputFactory &output,
                                       VolumeSmoothing smoothing) {
  std::vector<std::filesystem::path> paths;
  paths.reserve(song.tracks.size());
  std::vector<detail::FingerprintSourceVersion> versions;
  versions.reserve(song.tracks.size());
  for (const auto &track : song.tracks) {
    paths.push_back(track.source.path);
    versions.push_back(detail::FingerprintSource(track.source.path).version());
  }
  auto audio = prepare_stems(std::span<const std::filesystem::path>(paths));
  for (std::size_t i = 0; i < song.tracks.size(); ++i) {
    const auto &expected = song.tracks[i].source;
    const auto &actual = audio.stems[i].info();
    if (actual.path != expected.path || actual.format != expected.format ||
        actual.sample_rate != expected.sample_rate || actual.channels != expected.channels ||
        actual.frames != expected.frames)
      throw std::runtime_error("A set entry's audio attributes have changed: " + expected.path.string());
  }
  auto transport = std::make_unique<Transport>(std::move(audio), output, smoothing);
  std::vector<TrackId> solos;
  for (TrackId id = 0; id < song.tracks.size(); ++id) {
    const auto &track = song.tracks[id];
    transport->set_track_volume(id, track.volume);
    transport->set_track_muted(id, track.muted);
    if (track.solo) solos.push_back(id);
  }
  if (!solos.empty()) transport->set_tracks_soli(solos, true);
  transport->set_master_volume(song.master.volume);
  transport->set_master_muted(song.master.muted);
  verify_sources(versions);
  return transport;
}

static_assert(std::is_nothrow_move_assignable_v<SetEntryConfiguration>);

} // namespace

void SongSet::activate(SetEntryId id, BeforeActivation before_activation) {
  if (active_id_ == id) return;
  const auto selected = std::find_if(entries_.begin(), entries_.end(),
                                    [id](const auto &entry) { return entry.id == id; });
  if (selected == entries_.end()) throw std::out_of_range("The set entry does not exist.");

  const auto current = std::find_if(entries_.begin(), entries_.end(),
                                   [this](const auto &entry) { return active_id_ == entry.id; });
  std::optional<SetEntryConfiguration> retained;
  if (transport_) retained = retain_mixer(current->configuration, *transport_);
  auto replacement = std::visit([this](const auto &configuration) {
    return restore_entry(configuration, output_, smoothing_);
  }, selected->configuration);

  if (before_activation) before_activation(*replacement);
  commit_activation(id, std::move(replacement), std::move(retained));
}

SetEntryId SongSet::add_and_activate(SetEntrySource source, SongConfiguration configuration,
                                     BeforeActivation before_activation, SongSourceScope scope) {
  validate_source(source);
  std::optional<SetEntryConfiguration> retained;
  if (transport_) retained = retain_mixer(entry(*active_id_).configuration, *transport_);
  auto replacement = restore_song_configuration(configuration, output_, smoothing_,
                                                 scope);
  if (before_activation) before_activation(*replacement);
  const auto id = add(std::move(source), std::move(configuration));
  commit_activation(id, std::move(replacement), std::move(retained));
  return id;
}

SetEntryId SongSet::add_and_activate(SetEntrySource source, PreparedSong audio,
                                     SongConfigurationTiming timing, std::optional<SongArtwork> artwork,
                                     BeforeActivation before_activation) {
  validate_source(source);
  detail::validate_song_configuration_timing(timing);
  if (artwork) validate_song_artwork(*artwork);
  SetAudioConfiguration configuration;
  configuration.timing = std::move(timing);
  configuration.artwork = std::move(artwork);
  configuration.tracks.reserve(audio.stems.size());
  for (const auto &stem : audio.stems) configuration.tracks.push_back({stem.info()});
  const auto versions = source_versions(audio);
  std::optional<SetEntryConfiguration> retained;
  if (transport_) retained = retain_mixer(entry(*active_id_).configuration, *transport_);
  auto replacement = std::make_unique<Transport>(std::move(audio), output_, smoothing_);
  if (before_activation) before_activation(*replacement);
  verify_sources(versions);
  const auto id = append(std::move(source), std::move(configuration));
  commit_activation(id, std::move(replacement), std::move(retained));
  return id;
}

void SongSet::commit_activation(SetEntryId id, std::unique_ptr<Transport> replacement,
                                std::optional<SetEntryConfiguration> retained) noexcept {
  if (retained) {
    const auto current = std::find_if(entries_.begin(), entries_.end(),
                                     [this](const auto &entry) { return active_id_ == entry.id; });
    current->configuration = std::move(*retained);
  }
  transport_.swap(replacement);
  active_id_ = id;
}

void SongSet::remove(SetEntryId id) {
  const auto found = std::find_if(entries_.begin(), entries_.end(),
                                 [id](const auto &entry) { return entry.id == id; });
  if (found == entries_.end()) throw std::out_of_range("The set entry does not exist.");
  if (active_id_ == id) {
    if (transport_->snapshot().status != TransportStatus::stopped)
      throw std::logic_error("Stop the active song before removing it from the set.");
    transport_.reset();
    active_id_.reset();
  }
  entries_.erase(found);
}

std::optional<SetEntryId> SongSet::active_entry() const noexcept { return active_id_; }
Transport *SongSet::transport() noexcept { return transport_.get(); }
const Transport *SongSet::transport() const noexcept { return transport_.get(); }

} // namespace playset
