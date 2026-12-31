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
  const auto selected = std::find_if(entries_.begin(), entries_.end(),
                                    [id](const auto &entry) { return entry.id == id; });
  if (selected == entries_.end()) throw std::out_of_range("The set entry does not exist.");

  const auto current = std::find_if(entries_.begin(), entries_.end(),
                                   [this](const auto &entry) { return active_id_ == entry.id; });
  std::optional<SongConfiguration> retained;
  if (transport_) retained = retain_mixer(current->configuration, *transport_);
  const auto &configuration = current == selected && retained ? *retained : selected->configuration;
  auto replacement = restore_song_configuration(configuration, output_, smoothing_);

  if (retained) current->configuration = std::move(*retained);
  transport_.swap(replacement);
  active_id_ = id;
}

std::optional<SetEntryId> SongSet::active_entry() const noexcept { return active_id_; }
Transport *SongSet::transport() noexcept { return transport_.get(); }
const Transport *SongSet::transport() const noexcept { return transport_.get(); }

} // namespace playset
