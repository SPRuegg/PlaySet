#include "song_backend.h"

#include "importing/ableton/ableton_project.hpp"
#include "songs/song_configuration_playback.hpp"
#include "songs/song_configuration_relink_playback.hpp"
#include "songs/song_file.hpp"

#include <condition_variable>
#include <exception>
#include <memory>
#include <mutex>
#include <optional>
#include <stdexcept>
#include <string>
#include <thread>
#include <utility>
#include <vector>

namespace {
namespace fs = std::filesystem;
using namespace playset;

struct LoadedSong {
  std::unique_ptr<Transport> transport;
  std::string source;
  std::optional<SongConfiguration> configuration;
  std::optional<SongTiming> timing;
  std::optional<SongArtwork> artwork;
  std::vector<std::string> warnings;
};

PSPlaybackState playback_state(const TransportSnapshot &snapshot) {
  PSPlaybackStatus status = PSPlaybackStatusStopped;
  switch (snapshot.status) {
  case TransportStatus::stopped: status = PSPlaybackStatusStopped; break;
  case TransportStatus::playing: status = PSPlaybackStatusPlaying; break;
  case TransportStatus::paused: status = PSPlaybackStatusPaused; break;
  case TransportStatus::ended: status = PSPlaybackStatusEnded; break;
  }
  return {true, status, snapshot.position_seconds, snapshot.duration_seconds};
}

std::string extension(const fs::path &file) {
  auto value = file.extension().string();
  for (auto &c : value) if (c >= 'A' && c <= 'Z') c = static_cast<char>(c + ('a' - 'A'));
  return value;
}

LoadedSong load(const std::vector<fs::path> &paths, const std::optional<fs::path> &selected) {
  LoadedSong song;
  if (paths.size() == 1) {
    const auto source = fs::canonical(paths.front());
    song.source = source.string();
    const bool directory = fs::is_directory(source);
    if (selected && !directory)
      throw std::invalid_argument("Select a Live Set only when opening a project folder.");
    if (!directory && extension(source) == ".plsong") {
      song.configuration = read_song_configuration(source);
      song.timing = restore_song_timing(song.configuration->timing);
      song.artwork = song.configuration->artwork;
      song.transport = restore_song_configuration(*song.configuration);
      return song;
    }
    if ((!directory && extension(source) == ".als") ||
        (directory && (selected || !discover_ableton_sets(source).empty()))) {
      auto imported = directory ? import_ableton_project(source, selected) : import_song(source);
      song.transport = std::make_unique<Transport>(std::move(imported.audio));
      song.timing = std::move(imported.timing);
      song.artwork = std::move(imported.artwork);
      song.warnings = std::move(imported.warnings);
      return song;
    }
    if (directory) {
      song.transport = std::make_unique<Transport>(prepare_stems(source));
      return song;
    }
  } else if (selected) {
    throw std::invalid_argument("A Live Set selection requires a single project folder.");
  }
  auto audio = prepare_stems(std::span<const fs::path>(paths));
  song.source = audio.stems.front().info().path.parent_path().string();
  song.transport = std::make_unique<Transport>(std::move(audio));
  return song;
}

LoadedSong relink(const fs::path &file, const fs::path &replacement_folder) {
  LoadedSong song;
  const auto source = fs::canonical(file);
  auto restored = restore_relinked_song_configuration(read_song_configuration(source), replacement_folder);
  song.source = source.string();
  song.configuration = std::move(restored.configuration);
  song.timing = restore_song_timing(song.configuration->timing);
  song.artwork = song.configuration->artwork;
  song.transport = std::move(restored.transport);
  return song;
}

struct Reply {
  PSLoadResult result{};
  PSSongInfo info{};
  std::string error;
  std::string source;
  std::optional<std::string> name, key;
  std::vector<std::string> candidates;
  std::vector<const char *> candidate_pointers;
  std::vector<TrackSnapshot> tracks;
  std::vector<PSTrackInfo> track_info;
  std::vector<const char *> warning_pointers;

  void describe(LoadedSong &song) {
    if (!song.transport) {
      result.status = PSLoadStatusEmpty;
      return;
    }
    const auto state = song.transport->snapshot();
    tracks = song.transport->tracks();
    track_info.reserve(tracks.size());
    for (const auto &track : tracks)
      track_info.push_back({track.id, track.name.c_str(), track.volume, track.muted, track.solo});
    source = song.source;
    info.source = source.c_str();
    if (song.configuration) {
      name = song.configuration->name;
      key = song.configuration->key;
    }
    info.name = name ? name->c_str() : nullptr;
    info.key = key ? key->c_str() : nullptr;
    info.tracks = track_info.data();
    info.track_count = track_info.size();
    info.sample_rate = song.transport->stems().front().sample_rate;
    info.duration_seconds = state.duration_seconds;
    info.master_volume = state.master_volume;
    info.master_muted = state.master_muted;
    info.stopped = state.status == TransportStatus::stopped && state.position_seconds == 0;
    if (song.timing) {
      info.tempo_point_count = song.timing->tempo_map.size();
      info.time_signature_count = song.timing->time_signatures.size();
      info.section_count = song.timing->sections.size();
    }
    if (song.artwork) {
      info.artwork_png = song.artwork->png.data();
      info.artwork_size = song.artwork->png.size();
      info.artwork_width = song.artwork->width;
      info.artwork_height = song.artwork->height;
    }
    for (const auto &warning : song.warnings) warning_pointers.push_back(warning.c_str());
    result.status = PSLoadStatusLoaded;
    result.song = &info;
    result.warnings = warning_pointers.data();
    result.warning_count = warning_pointers.size();
  }

  void selection(const AbletonSetSelectionRequired &selection) {
    error = selection.what();
    for (const auto &file : selection.candidates()) candidates.push_back(file.string());
    for (const auto &file : candidates) candidate_pointers.push_back(file.c_str());
    result.status = PSLoadStatusSelectionRequired;
    result.error = error.c_str();
    result.candidates = candidate_pointers.data();
    result.candidate_count = candidate_pointers.size();
  }
};

struct Request {
  bool inspect = false;
  std::vector<fs::path> paths;
  std::optional<fs::path> selected;
  std::optional<fs::path> replacement_folder;
  PSLoadCompletion completion = nullptr;
  PSPlaybackCompletion playback_completion = nullptr;
  PSPlaybackCommand command = PSPlaybackCommandInspect;
  PSVolumeCompletion volume_completion = nullptr;
  bool master_volume = false;
  size_t track_id = 0;
  double volume = 1;
  PSTrackMixerCompletion mixer_completion = nullptr;
  PSTrackMixerCommand mixer_command = PSTrackMixerCommandMute;
  bool enabled = false;
  PSMasterMuteCompletion master_mute_completion = nullptr;
  PSSignalCompletion signal_completion = nullptr;
  void *context;
};
} // namespace

struct PSBackend {
  std::mutex mutex;
  std::condition_variable ready;
  bool closing = false;
  bool busy = false;
  std::unique_ptr<Request> pending;
  std::thread worker;

  PSBackend() : worker([this] { run(); }) {}
  ~PSBackend() {
    {
      std::lock_guard lock(mutex);
      closing = true;
    }
    ready.notify_one();
    worker.join();
  }

  bool submit(std::unique_ptr<Request> request) {
    {
      std::lock_guard lock(mutex);
      if (closing || busy) return false;
      busy = true;
      pending = std::move(request);
    }
    ready.notify_one();
    return true;
  }

  void complete_request() {
    std::lock_guard lock(mutex);
    busy = false;
  }

  void playback(LoadedSong &song, const Request &request) {
    PSPlaybackResult result{};
    result.error = "Unable to complete the playback request.";
    std::string error;
    try {
      if (song.transport) {
        switch (request.command) {
        case PSPlaybackCommandPlay: song.transport->play(); break;
        case PSPlaybackCommandPause: song.transport->pause(); break;
        case PSPlaybackCommandStop: song.transport->stop(); break;
        case PSPlaybackCommandInspect: break;
        }
        result.state = playback_state(song.transport->snapshot());
      } else if (request.command != PSPlaybackCommandInspect) {
        throw std::runtime_error("Open a song before using playback controls.");
      }
      result.success = true;
      result.error = nullptr;
    } catch (const std::exception &failure) {
      try { error = failure.what(); result.error = error.c_str(); } catch (...) {}
    } catch (...) {}
    complete_request();
    request.playback_completion(request.context, &result);
  }

  void set_volume(LoadedSong &song, const Request &request) {
    PSVolumeResult result{};
    result.error = "Unable to complete the volume request.";
    std::string error;
    try {
      if (!song.transport) throw std::runtime_error("Open a song before adjusting volume.");
      if (request.master_volume) song.transport->set_master_volume(request.volume);
      else song.transport->set_track_volume(request.track_id, request.volume);
      result.success = true;
      result.volume = request.volume;
      result.error = nullptr;
    } catch (const std::exception &failure) {
      try { error = failure.what(); result.error = error.c_str(); } catch (...) {}
    } catch (...) {}
    complete_request();
    request.volume_completion(request.context, &result);
  }

  void set_track_mixer(LoadedSong &song, const Request &request) {
    PSTrackMixerResult result{};
    result.error = "Unable to complete the track mixer request.";
    std::string error;
    std::vector<PSTrackMixerState> flags;
    try {
      if (!song.transport) throw std::runtime_error("Open a song before adjusting track controls.");
      auto tracks = song.transport->tracks();
      flags.reserve(tracks.size());
      switch (request.mixer_command) {
      case PSTrackMixerCommandMute:
        song.transport->set_track_muted(request.track_id, request.enabled);
        tracks.at(request.track_id).muted = request.enabled;
        break;
      case PSTrackMixerCommandSolo:
        song.transport->set_track_solo(request.track_id, request.enabled);
        if (request.enabled) for (auto &track : tracks) track.solo = false;
        tracks.at(request.track_id).solo = request.enabled;
        break;
      case PSTrackMixerCommandSoli:
        song.transport->set_tracks_soli(std::span<const TrackId>(&request.track_id, 1), request.enabled);
        tracks.at(request.track_id).solo = request.enabled;
        break;
      }
      for (const auto &track : tracks) flags.push_back({track.id, track.muted, track.solo});
      result.success = true;
      result.tracks = flags.data();
      result.track_count = flags.size();
      result.error = nullptr;
    } catch (const std::exception &failure) {
      try { error = failure.what(); result.error = error.c_str(); } catch (...) {}
    } catch (...) {}
    complete_request();
    request.mixer_completion(request.context, &result);
  }

  void set_master_muted(LoadedSong &song, const Request &request) {
    PSMasterMuteResult result{};
    result.error = "Unable to complete the master mute request.";
    std::string error;
    try {
      if (!song.transport) throw std::runtime_error("Open a song before adjusting master mute.");
      song.transport->set_master_muted(request.enabled);
      result.success = true;
      result.muted = request.enabled;
      result.error = nullptr;
    } catch (const std::exception &failure) {
      try { error = failure.what(); result.error = error.c_str(); } catch (...) {}
    } catch (...) {}
    complete_request();
    request.master_mute_completion(request.context, &result);
  }

  void signal_levels(LoadedSong &song, const Request &request) {
    PSSignalResult result{};
    result.error = "Unable to read signal levels.";
    std::string error;
    std::vector<PSTrackSignalLevels> tracks;
    try {
      if (song.transport) {
        result.state = playback_state(song.transport->snapshot());
        const auto snapshot = song.transport->signal_levels();
        const auto &readings = snapshot.readings;
        tracks.reserve(readings.track_count);
        for (size_t id = 0; id < readings.track_count; ++id) {
          PSTrackSignalLevels track{};
          track.id = id;
          for (size_t channel = 0; channel < 2; ++channel) {
            const auto &pre = readings.tracks[id].pre_fader[channel];
            const auto &post = readings.tracks[id].post_fader[channel];
            track.pre_fader[channel] = {pre.peak, pre.rms};
            track.post_fader[channel] = {post.peak, post.rms};
          }
          tracks.push_back(track);
        }
        for (size_t channel = 0; channel < 2; ++channel) {
          const auto &output = readings.output[channel];
          result.output[channel] = {output.peak, output.rms};
        }
        result.tracks = tracks.data();
        result.track_count = tracks.size();
        result.frames = readings.frames;
        result.generation = snapshot.generation;
        result.first_frame = snapshot.first_frame;
        result.end_frame = snapshot.end_frame;
        result.clipped_samples = readings.clipped_samples;
        result.total_clipped_samples = song.transport->clipped_samples();
      }
      result.success = true;
      result.error = nullptr;
    } catch (const std::exception &failure) {
      try { error = failure.what(); result.error = error.c_str(); } catch (...) {}
    } catch (...) {}
    complete_request();
    request.signal_completion(request.context, &result);
  }

  void run() {
    LoadedSong current;
    while (true) {
      std::unique_ptr<Request> request;
      {
        std::unique_lock lock(mutex);
        ready.wait(lock, [this] { return closing || pending; });
        if (!pending) return;
        request = std::move(pending);
      }
      if (request->signal_completion) {
        signal_levels(current, *request);
        continue;
      }
      if (request->master_mute_completion) {
        set_master_muted(current, *request);
        continue;
      }
      if (request->mixer_completion) {
        set_track_mixer(current, *request);
        continue;
      }
      if (request->volume_completion) {
        set_volume(current, *request);
        continue;
      }
      if (request->playback_completion) {
        playback(current, *request);
        continue;
      }
      Reply reply;
      // Keep an allocation-free failure available even when preparing a reply fails.
      PSLoadResult fallback{};
      fallback.status = PSLoadStatusFailed;
      fallback.error = "Unable to prepare the song loading result.";
      const PSLoadResult *result = &fallback;
      try {
        if (request->inspect) {
          reply.describe(current);
        } else {
          auto candidate = request->replacement_folder
              ? relink(request->paths.front(), *request->replacement_folder)
              : load(request->paths, request->selected);
          reply.describe(candidate);
          current = std::move(candidate);
        }
        result = &reply.result;
      } catch (const AbletonSetSelectionRequired &selection) {
        try { reply.selection(selection); result = &reply.result; } catch (...) {}
      } catch (const std::exception &error) {
        try {
          reply.error = error.what();
          reply.result = {};
          reply.result.status = dynamic_cast<const SongSourceError *>(&error)
              ? PSLoadStatusRelinkRequired : PSLoadStatusFailed;
          reply.result.error = reply.error.c_str();
          result = &reply.result;
        } catch (...) {}
      } catch (...) {}
      complete_request();
      request->completion(request->context, result);
    }
  }
};

PSBackend *ps_backend_create(void) {
  try { return new PSBackend; } catch (...) { return nullptr; }
}

void ps_backend_destroy(PSBackend *backend) { delete backend; }

bool ps_backend_open(PSBackend *backend, const char *const *paths, size_t count,
                     const char *selected_set, PSLoadCompletion completion, void *context) {
  if (!backend || !paths || !completion || count == 0 || count > playset::maximum_tracks) return false;
  try {
    auto request = std::make_unique<Request>();
    request->completion = completion;
    request->context = context;
    request->paths.reserve(count);
    for (size_t i = 0; i < count; ++i) {
      if (!paths[i] || !*paths[i]) return false;
      request->paths.emplace_back(paths[i]);
    }
    if (selected_set) request->selected = selected_set;
    return backend->submit(std::move(request));
  } catch (...) { return false; }
}

bool ps_backend_relink(PSBackend *backend, const char *file, const char *replacement_folder,
                       PSLoadCompletion completion, void *context) {
  if (!backend || !file || !*file || !replacement_folder || !*replacement_folder || !completion)
    return false;
  try {
    auto request = std::make_unique<Request>();
    request->paths.emplace_back(file);
    request->replacement_folder = replacement_folder;
    request->completion = completion;
    request->context = context;
    return backend->submit(std::move(request));
  } catch (...) { return false; }
}

bool ps_backend_inspect(PSBackend *backend, PSLoadCompletion completion, void *context) {
  if (!backend || !completion) return false;
  try {
    auto request = std::make_unique<Request>();
    request->inspect = true;
    request->completion = completion;
    request->context = context;
    return backend->submit(std::move(request));
  } catch (...) { return false; }
}

bool ps_backend_playback(PSBackend *backend, PSPlaybackCommand command,
                         PSPlaybackCompletion completion, void *context) {
  if (!backend || !completion) return false;
  switch (command) {
  case PSPlaybackCommandInspect:
  case PSPlaybackCommandPlay:
  case PSPlaybackCommandPause:
  case PSPlaybackCommandStop: break;
  default: return false;
  }
  try {
    auto request = std::make_unique<Request>();
    request->command = command;
    request->playback_completion = completion;
    request->context = context;
    return backend->submit(std::move(request));
  } catch (...) { return false; }
}

namespace {
bool submit_volume(PSBackend *backend, bool master, size_t track_id, double volume,
                    PSVolumeCompletion completion, void *context) {
  if (!backend || !completion) return false;
  try {
    auto request = std::make_unique<Request>();
    request->master_volume = master;
    request->track_id = track_id;
    request->volume = volume;
    request->volume_completion = completion;
    request->context = context;
    return backend->submit(std::move(request));
  } catch (...) { return false; }
}
}

bool ps_backend_set_track_volume(PSBackend *backend, size_t track_id, double volume,
                                 PSVolumeCompletion completion, void *context) {
  return submit_volume(backend, false, track_id, volume, completion, context);
}

bool ps_backend_set_master_volume(PSBackend *backend, double volume,
                                  PSVolumeCompletion completion, void *context) {
  return submit_volume(backend, true, 0, volume, completion, context);
}

bool ps_backend_set_track_mixer(PSBackend *backend, PSTrackMixerCommand command,
                                size_t track_id, bool enabled,
                                PSTrackMixerCompletion completion, void *context) {
  if (!backend || !completion) return false;
  switch (command) {
  case PSTrackMixerCommandMute:
  case PSTrackMixerCommandSolo:
  case PSTrackMixerCommandSoli: break;
  default: return false;
  }
  try {
    auto request = std::make_unique<Request>();
    request->mixer_command = command;
    request->track_id = track_id;
    request->enabled = enabled;
    request->mixer_completion = completion;
    request->context = context;
    return backend->submit(std::move(request));
  } catch (...) { return false; }
}

bool ps_backend_set_master_muted(PSBackend *backend, bool muted,
                                 PSMasterMuteCompletion completion, void *context) {
  if (!backend || !completion) return false;
  try {
    auto request = std::make_unique<Request>();
    request->enabled = muted;
    request->master_mute_completion = completion;
    request->context = context;
    return backend->submit(std::move(request));
  } catch (...) { return false; }
}

bool ps_backend_signal_levels(PSBackend *backend, PSSignalCompletion completion, void *context) {
  if (!backend || !completion) return false;
  try {
    auto request = std::make_unique<Request>();
    request->signal_completion = completion;
    request->context = context;
    return backend->submit(std::move(request));
  } catch (...) { return false; }
}
