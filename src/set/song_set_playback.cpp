#include "song_set.hpp"

#include "songs/song_configuration_playback.hpp"

#include <algorithm>
#include <stdexcept>
#include <type_traits>
#include <utility>

namespace playset {
namespace {

SongConfiguration retain_mixer(const SongConfiguration &configuration, Transport &transport) {
  auto retained = configuration;
  const auto tracks = transport.tracks();
  const auto state = transport.snapshot();
  for (std::size_t i = 0; i < tracks.size(); ++i) {
    auto &track = retained.tracks.at(i);
    track.volume = tracks[i].volume;
    track.muted = tracks[i].muted;
    track.solo = tracks[i].solo;
  }
  retained.master = {state.master_volume, state.master_muted};
  return retained;
}

static_assert(std::is_nothrow_move_assignable_v<SongConfiguration>);

} // namespace

void SongSet::activate(SetEntryId id) {
  if (active_id_ == id) return;
  const auto selected = std::find_if(entries_.begin(), entries_.end(),
                                    [id](const auto &entry) { return entry.id == id; });
  if (selected == entries_.end()) throw std::out_of_range("The set entry does not exist.");

  const auto current = std::find_if(entries_.begin(), entries_.end(),
                                   [this](const auto &entry) { return active_id_ == entry.id; });
  std::optional<SongConfiguration> retained;
  if (transport_) retained = retain_mixer(current->configuration, *transport_);
  auto replacement = restore_song_configuration(selected->configuration, output_, smoothing_,
                                                 SongSourceScope::configured_tracks);

  commit_activation(id, std::move(replacement), std::move(retained));
}

SetEntryId SongSet::add_and_activate(SetEntrySource source, SongConfiguration configuration) {
  validate_source(source);
  std::optional<SongConfiguration> retained;
  if (transport_) retained = retain_mixer(entry(*active_id_).configuration, *transport_);
  auto replacement = restore_song_configuration(configuration, output_, smoothing_,
                                                 SongSourceScope::configured_tracks);
  const auto id = add(std::move(source), std::move(configuration));
  commit_activation(id, std::move(replacement), std::move(retained));
  return id;
}

void SongSet::commit_activation(SetEntryId id, std::unique_ptr<Transport> replacement,
                                std::optional<SongConfiguration> retained) noexcept {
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
