#pragma once

#include "importing/song_import.hpp"

#include <filesystem>
#include <optional>
#include <stdexcept>
#include <vector>

namespace playset {

class AbletonSetSelectionRequired : public std::runtime_error {
public:
  explicit AbletonSetSelectionRequired(std::vector<std::filesystem::path> candidates);
  [[nodiscard]] const std::vector<std::filesystem::path> &candidates() const noexcept { return candidates_; }

private:
  std::vector<std::filesystem::path> candidates_;
};

[[nodiscard]] std::vector<std::filesystem::path> discover_ableton_sets(const std::filesystem::path &folder);

[[nodiscard]] ImportedSong import_ableton_project(const std::filesystem::path &folder,
    const std::optional<std::filesystem::path> &selected_set = std::nullopt);

} // namespace playset
