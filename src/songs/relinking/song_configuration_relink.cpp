#include "song_configuration_relink.hpp"
#include "song_configuration_relink_internal.hpp"

#include "songs/configuration/song_configuration_validation.hpp"
#include "audio/loading/stem_loader.hpp"
#include "audio/fingerprinting/macos/fingerprint_source.hpp"

#include <algorithm>
#include <map>
#include <span>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace playset {
namespace {
namespace fs = std::filesystem;
using Indices = std::vector<std::size_t>;

std::vector<fs::path> replacement_files(const fs::path &folder, std::size_t count) {
  std::vector<fs::path> files;
  for (const auto &entry : fs::directory_iterator(folder)) {
    if (!entry.is_regular_file()) continue;
    auto extension = entry.path().extension().string();
    for (auto &c : extension) if (c >= 'A' && c <= 'Z') c = static_cast<char>(c + ('a' - 'A'));
    if (extension != ".wav" && extension != ".m4a") continue;
    files.push_back(entry.path());
    if (files.size() > count)
      throw std::runtime_error("The replacement folder has more tracks than the saved configuration.");
  }
  if (files.size() != count)
    throw std::runtime_error("The replacement folder's track count differs from the saved configuration.");
  std::sort(files.begin(), files.end());
  return files;
}

void match_group(const SongConfiguration &song, const std::vector<fs::path> &files,
                 const Indices &saved, const Indices &candidates, std::vector<fs::path> &assigned) {
  if (saved.size() != candidates.size())
    throw std::runtime_error("The replacement stems do not match the saved track assignments.");
  std::map<fs::path, std::size_t> remaining;
  for (const auto index : candidates) remaining.emplace(files[index].filename(), index);
  Indices unmatched;
  for (const auto index : saved) {
    const auto found = remaining.find(song.tracks[index].file);
    if (found == remaining.end()) {
      unmatched.push_back(index);
    } else {
      assigned[index] = files[found->second].filename();
      remaining.erase(found);
    }
  }
  if (unmatched.size() > 1)
    throw std::runtime_error("Ambiguous replacement files for saved track: " + song.tracks[unmatched.front()].file.string() +
        ". Keep matching filenames to distinguish identical musical stems or multiple references of the same type.");
  if (unmatched.size() == 1) assigned[unmatched.front()] = remaining.begin()->first;
}
}

detail::RelinkedSongSources detail::prepare_relinked_sources(
    const SongConfiguration &song, const fs::path &replacement_folder) {
  detail::validate_song_configuration(song);
  const auto folder = fs::canonical(replacement_folder);
  const auto files = replacement_files(folder, song.tracks.size());

  std::map<Sha256Digest, Indices> saved_music;
  std::map<StemReference, Indices> saved_references, replacement_references;
  for (std::size_t index = 0; index < song.tracks.size(); ++index) {
    const auto &track = song.tracks[index];
    const auto reference = stem_reference(track.file);
    if (reference) {
      if (track.fingerprint)
        throw std::invalid_argument("A saved reference track must not have a musical fingerprint.");
      saved_references[*reference].push_back(index);
    } else {
      if (!track.fingerprint)
        throw std::invalid_argument("A saved track without a fingerprint must have a recognizable reference filename.");
      saved_music[track.fingerprint->digest].push_back(index);
    }
    if (const auto replacement = stem_reference(files[index]))
      replacement_references[*replacement].push_back(index);
  }
  for (const auto kind : {StemReference::click, StemReference::guide})
    if (saved_references[kind].size() != replacement_references[kind].size())
      throw std::runtime_error("The replacement folder's Click or Guide track count differs from the saved configuration.");

  std::vector<detail::FingerprintSourceVersion> versions;
  versions.reserve(files.size());
  for (const auto &path : files) {
    detail::FingerprintSource source(path);
    if (source.path() != path)
      throw std::runtime_error("Replacement tracks must resolve to their own filenames directly inside the stem folder.");
    versions.push_back(source.version());
  }
  auto prepared = prepare_stems(std::span<const fs::path>(files));
  std::map<fs::path, std::size_t> readers;
  for (std::size_t index = 0; index < files.size(); ++index) {
    if (prepared.stems[index].info().path != files[index])
      throw std::runtime_error("A replacement source resolved to a different file during preparation.");
    readers.emplace(files[index].filename(), index);
  }
  const auto actual = fingerprint_stems(files);
  if (actual.fingerprint != song.fingerprint)
    throw std::runtime_error("The replacement stems do not match the saved collection fingerprint.");

  std::map<fs::path, Sha256Digest> digests;
  for (const auto &stem : actual.stems) digests.emplace(stem.path, stem.fingerprint.digest);
  std::map<Sha256Digest, Indices> replacement_music;
  for (std::size_t index = 0; index < files.size(); ++index)
    if (!stem_reference(files[index])) replacement_music[digests.at(files[index])].push_back(index);

  std::vector<fs::path> assigned(song.tracks.size());
  for (const auto &[digest, indices] : saved_music)
    match_group(song, files, indices, replacement_music[digest], assigned);
  for (const auto kind : {StemReference::click, StemReference::guide})
    match_group(song, files, saved_references[kind], replacement_references[kind], assigned);

  auto updated = song;
  updated.stem_folder = folder;
  std::vector<StemReader> ordered;
  ordered.reserve(assigned.size());
  for (std::size_t index = 0; index < assigned.size(); ++index) {
    updated.tracks[index].file = assigned[index];
    ordered.push_back(std::move(prepared.stems[readers.at(assigned[index])]));
  }
  prepared.stems = std::move(ordered);
  detail::validate_song_configuration(updated);
  RelinkedSongSources result{std::move(updated), std::move(prepared), std::move(versions)};
  result.verify_unchanged();
  return result;
}

void detail::RelinkedSongSources::verify_unchanged() const {
  for (const auto &version : versions) version.verify_unchanged();
}

SongConfiguration relink_song_configuration(const SongConfiguration &song, const fs::path &replacement_folder) {
  return detail::prepare_relinked_sources(song, replacement_folder).configuration;
}

} // namespace playset
