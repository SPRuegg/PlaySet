#pragma once

#include "songs/song_configuration.hpp"

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <span>
#include <variant>
#include <vector>

namespace playset {

using SetEntryId = std::uint64_t;
using SetEntrySource = std::variant<std::filesystem::path, std::vector<std::filesystem::path>>;

struct SetEntry {
  SetEntryId id;
  SetEntrySource source;
  SongConfiguration configuration;
};

// Owned by one control thread; never call from an audio callback.
class SongSet {
public:
  [[nodiscard]] SetEntryId add(SetEntrySource source, SongConfiguration configuration);
  [[nodiscard]] std::span<const SetEntry> entries() const noexcept;
  [[nodiscard]] const SetEntry &entry(SetEntryId id) const;
  void move(SetEntryId id, std::size_t position);

private:
  std::vector<SetEntry> entries_;
  SetEntryId next_id_ = 1;
};

} // namespace playset
