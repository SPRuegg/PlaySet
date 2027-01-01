#include "song_set.hpp"

#include <algorithm>
#include <stdexcept>
#include <type_traits>
#include <utility>

namespace playset {
namespace {

void validate_path(const std::filesystem::path &path) {
  if (!path.is_absolute() || path.native().find('\0') != std::filesystem::path::string_type::npos)
    throw std::invalid_argument("A set entry source requires an absolute path without null characters.");
}

static_assert(std::is_nothrow_move_constructible_v<SetEntry> &&
              std::is_nothrow_move_assignable_v<SetEntry>);

} // namespace

void SongSet::validate_source(const SetEntrySource &source) {
  if (const auto *path = std::get_if<std::filesystem::path>(&source)) {
    validate_path(*path);
  } else {
    const auto &files = std::get<std::vector<std::filesystem::path>>(source);
    if (files.empty() || files.size() > maximum_fingerprint_stems)
      throw std::invalid_argument("A set entry audio selection requires between 1 and 256 files.");
    for (const auto &file : files) validate_path(file);
  }
}

SongSet::SongSet(Transport::OutputFactory output, VolumeSmoothing smoothing)
    : output_(std::move(output)), smoothing_(smoothing) {
  if (!output_) throw std::invalid_argument("A song set requires a playback output factory.");
}

SetEntryId SongSet::add(SetEntrySource source, SongConfiguration configuration) {
  validate_source(source);
  (void)serialize_song_configuration(configuration);
  return append(std::move(source), std::move(configuration));
}

SetEntryId SongSet::append(SetEntrySource source, SetEntryConfiguration configuration) {
  if (next_id_ == 0) throw std::overflow_error("Set entry identities have been exhausted.");
  const auto id = next_id_;
  entries_.push_back({id, std::move(source), std::move(configuration)});
  ++next_id_;
  return id;
}

std::span<const SetEntry> SongSet::entries() const noexcept { return entries_; }

const SetEntry &SongSet::entry(SetEntryId id) const {
  const auto found = std::find_if(entries_.begin(), entries_.end(),
                                  [id](const auto &entry) { return entry.id == id; });
  if (found == entries_.end()) throw std::out_of_range("The set entry does not exist.");
  return *found;
}

void SongSet::move(SetEntryId id, std::size_t position) {
  if (position >= entries_.size()) throw std::out_of_range("The set position is outside the song order.");
  const auto found = std::find_if(entries_.begin(), entries_.end(),
                                  [id](const auto &entry) { return entry.id == id; });
  if (found == entries_.end()) throw std::out_of_range("The set entry does not exist.");
  const auto destination = entries_.begin() + static_cast<std::ptrdiff_t>(position);
  if (found < destination) std::rotate(found, found + 1, destination + 1);
  else if (found > destination) std::rotate(destination, found, found + 1);
}

} // namespace playset
