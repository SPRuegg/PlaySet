#include "song_configuration_playback.hpp"

#include "songs/configuration/song_configuration_validation.hpp"
#include "song_mixer_restore.hpp"
#include "audio/fingerprinting/macos/fingerprint_source.hpp"

#include <map>
#include <span>
#include <stdexcept>
#include <utility>

namespace playset {

void detail::restore_song_mixer(Transport &transport, const SongConfiguration &song) {
  std::vector<TrackId> solos;
  for (TrackId id = 0; id < song.tracks.size(); ++id) {
    const auto &track = song.tracks[id];
    transport.set_track_volume(id, track.volume);
    transport.set_track_muted(id, track.muted);
    if (track.solo) solos.push_back(id);
  }
  if (!solos.empty()) transport.set_tracks_soli(solos, true);
  transport.set_master_volume(song.master.volume);
  transport.set_master_muted(song.master.muted);
}

namespace {
PreparedSong prepare_saved_sources(const SongConfiguration &song,
                                  std::vector<detail::FingerprintSourceVersion> &versions,
                                  SongSourceScope scope) {
  const auto folder = std::filesystem::canonical(song.stem_folder);
  std::vector<std::filesystem::path> paths;
  paths.reserve(song.tracks.size());
  versions.reserve(song.tracks.size());
  for (const auto &track : song.tracks) {
    detail::FingerprintSource source(folder / track.file);
    versions.push_back(source.version());
    paths.push_back(folder / track.file);
  }
  auto prepared = scope == SongSourceScope::complete_folder
      ? prepare_stems(folder) : prepare_stems(std::span<const std::filesystem::path>(paths));
  if (prepared.stems.size() != song.tracks.size())
    throw std::runtime_error("The stem folder's track list differs from the saved configuration.");
  std::map<std::filesystem::path, std::size_t> readers;
  for (std::size_t i = 0; i < prepared.stems.size(); ++i)
    if (!readers.emplace(prepared.stems[i].info().path, i).second)
      throw std::runtime_error("Multiple track files resolve to the same source.");

  std::vector<StemReader> ordered;
  ordered.reserve(song.tracks.size());
  for (const auto &track : song.tracks) {
    const auto path = folder / track.file;
    const auto source = readers.find(path);
    if (source == readers.end())
      throw std::runtime_error("A saved track is missing or resolves to a different source: " + track.file.string());
    ordered.push_back(std::move(prepared.stems[source->second]));
  }
  prepared.stems = std::move(ordered);

  const auto actual = fingerprint_stems(paths);
  for (const auto &version : versions) version.verify_unchanged();
  if (actual.fingerprint != song.fingerprint)
    throw std::runtime_error("The source stems do not match the saved collection fingerprint.");
  std::map<std::filesystem::path, StemFingerprint> by_source;
  for (const auto &stem : actual.stems) by_source.emplace(stem.path, stem.fingerprint);
  for (std::size_t i = 0; i < song.tracks.size(); ++i) {
    const auto found = by_source.find(paths[i]);
    const auto fingerprint = found == by_source.end() ? std::nullopt : std::optional{found->second};
    if (fingerprint != song.tracks[i].fingerprint)
      throw std::runtime_error("A track does not match its saved fingerprint: " + song.tracks[i].file.string());
  }

  return prepared;
}
}

std::unique_ptr<Transport> restore_song_configuration(
    const SongConfiguration &song, Transport::OutputFactory output, VolumeSmoothing smoothing,
    SongSourceScope scope) {
  detail::validate_song_configuration(song);
  if (scope != SongSourceScope::complete_folder && scope != SongSourceScope::configured_tracks)
    throw std::invalid_argument("Unsupported song source scope.");
  std::vector<detail::FingerprintSourceVersion> versions;
  PreparedSong prepared;
  try {
    prepared = prepare_saved_sources(song, versions, scope);
  } catch (const std::runtime_error &error) {
    throw SongSourceError(error.what());
  } catch (const std::invalid_argument &error) {
    throw SongSourceError(error.what());
  }
  auto transport = std::make_unique<Transport>(std::move(prepared), std::move(output), smoothing);
  detail::restore_song_mixer(*transport, song);
  try {
    for (const auto &version : versions) version.verify_unchanged();
  } catch (const std::runtime_error &error) {
    throw SongSourceError(error.what());
  }
  return transport;
}

} // namespace playset
