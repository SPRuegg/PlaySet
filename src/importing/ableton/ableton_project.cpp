#include "ableton_project.hpp"

#include "importing/artwork/song_artwork.hpp"

#include <algorithm>
#include <string>
#include <utility>

namespace playset {

AbletonSetSelectionRequired::AbletonSetSelectionRequired(std::vector<std::filesystem::path> candidates)
    : std::runtime_error("Multiple .als files found. Select a Live Set explicitly."),
      candidates_(std::move(candidates)) {}

std::vector<std::filesystem::path> discover_ableton_sets(const std::filesystem::path &folder) {
  const auto root = std::filesystem::canonical(folder);
  if (!std::filesystem::is_directory(root))
    throw std::invalid_argument("Choose an Ableton project folder.");
  std::vector<std::filesystem::path> candidates;
  for (const auto &entry : std::filesystem::directory_iterator(root)) {
    if (!std::filesystem::is_regular_file(entry.symlink_status())) continue;
    auto extension = entry.path().extension().string();
    std::transform(extension.begin(), extension.end(), extension.begin(), [](unsigned char c) {
      return static_cast<char>(c >= 'A' && c <= 'Z' ? c + ('a' - 'A') : c);
    });
    if (extension == ".als") candidates.push_back(entry.path());
  }
  std::sort(candidates.begin(), candidates.end());
  return candidates;
}

ImportedSong import_ableton_project(const std::filesystem::path &folder,
    const std::optional<std::filesystem::path> &selected_set) {
  auto candidates = discover_ableton_sets(folder);
  if (candidates.empty()) throw std::invalid_argument("No .als files found in the project folder.");
  if (!selected_set && candidates.size() > 1) throw AbletonSetSelectionRequired(std::move(candidates));
  if (selected_set && selected_set->empty())
    throw std::invalid_argument("Select a Live Set from the project folder.");
  const auto selected = selected_set
      ? std::filesystem::canonical(candidates.front().parent_path() / *selected_set) : candidates.front();
  if (std::find(candidates.begin(), candidates.end(), selected) == candidates.end())
    throw std::invalid_argument("The selected Live Set is not a candidate in the project folder.");
  auto song = import_song(selected);
  song.artwork = load_song_artwork(selected.parent_path());
  return song;
}

} // namespace playset
