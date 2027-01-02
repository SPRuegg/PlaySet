#include "song_backend.h"
#include "waveform_worker.hpp"
#include "timing_grid.hpp"

#include "importing/ableton/ableton_project.hpp"
#include "songs/playback/song_configuration_playback.hpp"
#include "songs/relinking/song_configuration_relink.hpp"
#include "set/song_set.hpp"
#include "songs/files/song_file.hpp"

#include <algorithm>
#include <condition_variable>
#include <exception>
#include <map>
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

struct SongCandidate {
  SetEntrySource source;
  std::optional<SongConfiguration> configuration;
  PreparedSong audio{};
  SongConfigurationTiming timing;
  std::optional<SongArtwork> artwork;
  std::vector<std::string> warnings;
};

std::string display_source(const SetEntrySource &source) {
  if (const auto *path = std::get_if<fs::path>(&source)) return path->string();
  return std::get<std::vector<fs::path>>(source).front().parent_path().string();
}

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

SongCandidate load(const std::vector<fs::path> &paths, const std::optional<fs::path> &selected) {
  SongCandidate song;
  if (paths.size() == 1) {
    const auto source = fs::canonical(paths.front());
    song.source = source;
    const bool directory = fs::is_directory(source);
    if (selected && !directory)
      throw std::invalid_argument("Select a Live Set only when opening a project folder.");
    if (!directory && extension(source) == ".plsong") {
      song.configuration = read_song_configuration(source);
      return song;
    }
    if ((!directory && extension(source) == ".als") ||
        (directory && (selected || !discover_ableton_sets(source).empty()))) {
      auto imported = directory ? import_ableton_project(source, selected) : import_song(source);
      song.audio = std::move(imported.audio);
      song.timing = capture_song_timing(imported.timing);
      song.artwork = std::move(imported.artwork);
      song.warnings = std::move(imported.warnings);
      return song;
    }
    if (directory) {
      song.audio = prepare_stems(source);
      return song;
    }
  } else if (selected) {
    throw std::invalid_argument("A Live Set selection requires a single project folder.");
  }
  auto audio = prepare_stems(std::span<const fs::path>(paths));
  std::vector<fs::path> canonical_paths;
  canonical_paths.reserve(audio.stems.size());
  for (const auto &stem : audio.stems) canonical_paths.push_back(stem.info().path);
  song.source = std::move(canonical_paths);
  song.audio = std::move(audio);
  return song;
}

SongCandidate relink(const fs::path &file, const fs::path &replacement_folder) {
  SongCandidate song;
  song.source = fs::canonical(file);
  song.configuration = relink_song_configuration(read_song_configuration(std::get<fs::path>(song.source)),
                                                 replacement_folder);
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
  std::vector<std::string> warnings;
  std::vector<const char *> warning_pointers;
  std::optional<SongArtwork> artwork;
  std::vector<SongSection> sections;
  std::vector<PSSectionInfo> section_info;
  std::shared_ptr<playset::native::WaveformSource> waveform_source;
  playset::native::TimingGridHandle grid{nullptr, ps_timing_grid_destroy};

  void describe(const SetEntrySource &entry_source, const SongConfiguration *configuration,
                const SongConfigurationTiming &timing, const std::optional<SongArtwork> &cover,
                Transport &transport, SetEntryId id, const std::vector<std::string> &messages = {}) {
    const auto state = transport.snapshot();
    tracks = transport.tracks();
    track_info.reserve(tracks.size());
    for (const auto &track : tracks)
      track_info.push_back({track.id, track.name.c_str(), track.volume, track.muted, track.solo});
    source = display_source(entry_source);
    info.source = source.c_str();
    if (configuration) {
      name = configuration->name;
      key = configuration->key;
    }
    info.name = name ? name->c_str() : nullptr;
    info.key = key ? key->c_str() : nullptr;
    info.entry_id = id;
    info.tracks = track_info.data();
    info.track_count = track_info.size();
    info.sample_rate = transport.stems().front().sample_rate;
    info.duration_seconds = state.duration_seconds;
    info.master_volume = state.master_volume;
    info.master_muted = state.master_muted;
    info.stopped = state.status == TransportStatus::stopped && state.position_seconds == 0;
    info.tempo_point_count = timing.tempo_map ? timing.tempo_map->size() : 0;
    info.time_signature_count = timing.time_signatures ? timing.time_signatures->size() : 0;
    sections = timing.sections.value_or(std::vector<SongSection>{});
    section_info.reserve(sections.size());
    for (const auto &section : sections)
      section_info.push_back({section.id.c_str(), section.name.c_str(), section.start_seconds, section.end_seconds});
    grid = playset::native::make_timing_grid(timing, state.duration_seconds);
    info.timing_grid = grid.get();
    info.section_count = section_info.size();
    info.sections = section_info.data();
    waveform_source = std::make_shared<playset::native::WaveformSource>();
    waveform_source->entry_id = id;
    const auto sources = transport.stems();
    waveform_source->stems.assign(sources.begin(), sources.end());
    artwork = cover;
    if (artwork) {
      info.artwork_png = artwork->png.data();
      info.artwork_size = artwork->png.size();
      info.artwork_width = artwork->width;
      info.artwork_height = artwork->height;
    }
    warnings = messages;
    for (const auto &warning : warnings) warning_pointers.push_back(warning.c_str());
    result.status = PSLoadStatusLoaded;
    result.song = &info;
    result.warnings = warning_pointers.data();
    result.warning_count = warning_pointers.size();
  }

  void describe(const SetEntry &entry, Transport &transport, const std::vector<std::string> &messages = {}) {
    std::visit([&](const auto &configuration) {
      describe(entry.source, std::get_if<SongConfiguration>(&entry.configuration),
               configuration.timing, configuration.artwork, transport, entry.id, messages);
    }, entry.configuration);
  }

  void describe(SongSet &set, const std::vector<std::string> &messages = {}) {
    if (const auto id = set.active_entry()) describe(set.entry(*id), *set.transport(), messages);
    else result.status = PSLoadStatusEmpty;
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

struct EntrySummary {
  PSSetEntryInfo info{};
  std::string source;
  std::optional<std::string> name, key;
  std::optional<SongArtwork> artwork;

  explicit EntrySummary(const SetEntry &entry) : source(display_source(entry.source)) {
    info.id = entry.id;
    if (const auto *saved = std::get_if<SongConfiguration>(&entry.configuration)) {
      name = saved->name;
      key = saved->key;
    }
    std::visit([&](const auto &configuration) {
      artwork = configuration.artwork;
      if (configuration.timing.tempo_map) {
        info.has_initial_tempo = true;
        info.initial_tempo = configuration.timing.tempo_map->front().bpm;
      }
    }, entry.configuration);
  }

  PSSetEntryInfo view() const noexcept {
    auto value = info;
    value.source = source.c_str();
    value.name = name ? name->c_str() : nullptr;
    value.key = key ? key->c_str() : nullptr;
    if (artwork) {
      value.artwork_png = artwork->png.data();
      value.artwork_size = artwork->png.size();
      value.artwork_width = artwork->width;
      value.artwork_height = artwork->height;
    }
    return value;
  }
};

struct SetReply {
  PSSetResult result{};
  std::string error;
  std::vector<EntrySummary> entries;
  std::vector<PSSetEntryInfo> views;
  Reply song;

  void describe(std::span<const SetEntry *const> order, const SetEntry *active, Transport *transport) {
    entries.reserve(order.size());
    views.reserve(order.size());
    for (const auto *entry : order) entries.emplace_back(*entry);
    for (const auto &entry : entries) views.push_back(entry.view());
    if (active) {
      song.describe(*active, *transport);
      result.active_entry_id = active->id;
      result.song = &song.info;
      result.playback = playback_state(transport->snapshot());
    }
    result.entries = views.data();
    result.entry_count = views.size();
    result.success = true;
  }
};

struct Request {
  bool inspect = false;
  PSSetCompletion set_completion = nullptr;
  PSSetCommand set_command = PSSetCommandInspect;
  SetEntryId entry_id = 0;
  size_t position = 0;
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
  std::map<SetEntryId, std::vector<std::string>> entry_warnings;
  playset::native::WaveformWorker waveforms;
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

  void playback(Transport *transport, const Request &request) {
    PSPlaybackResult result{};
    result.error = "Unable to complete the playback request.";
    std::string error;
    try {
      if (transport) {
        switch (request.command) {
        case PSPlaybackCommandPlay: transport->play(); break;
        case PSPlaybackCommandPause: transport->pause(); break;
        case PSPlaybackCommandStop: transport->stop(); break;
        case PSPlaybackCommandInspect: break;
        }
        result.state = playback_state(transport->snapshot());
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

  void set_volume(Transport *transport, const Request &request) {
    PSVolumeResult result{};
    result.error = "Unable to complete the volume request.";
    std::string error;
    try {
      if (!transport) throw std::runtime_error("Open a song before adjusting volume.");
      if (request.master_volume) transport->set_master_volume(request.volume);
      else transport->set_track_volume(request.track_id, request.volume);
      result.success = true;
      result.volume = request.volume;
      result.error = nullptr;
    } catch (const std::exception &failure) {
      try { error = failure.what(); result.error = error.c_str(); } catch (...) {}
    } catch (...) {}
    complete_request();
    request.volume_completion(request.context, &result);
  }

  void set_track_mixer(Transport *transport, const Request &request) {
    PSTrackMixerResult result{};
    result.error = "Unable to complete the track mixer request.";
    std::string error;
    std::vector<PSTrackMixerState> flags;
    try {
      if (!transport) throw std::runtime_error("Open a song before adjusting track controls.");
      auto tracks = transport->tracks();
      flags.reserve(tracks.size());
      switch (request.mixer_command) {
      case PSTrackMixerCommandMute:
        transport->set_track_muted(request.track_id, request.enabled);
        tracks.at(request.track_id).muted = request.enabled;
        break;
      case PSTrackMixerCommandSolo:
        transport->set_track_solo(request.track_id, request.enabled);
        if (request.enabled) for (auto &track : tracks) track.solo = false;
        tracks.at(request.track_id).solo = request.enabled;
        break;
      case PSTrackMixerCommandSoli:
        transport->set_tracks_soli(std::span<const TrackId>(&request.track_id, 1), request.enabled);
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

  void set_master_muted(Transport *transport, const Request &request) {
    PSMasterMuteResult result{};
    result.error = "Unable to complete the master mute request.";
    std::string error;
    try {
      if (!transport) throw std::runtime_error("Open a song before adjusting master mute.");
      transport->set_master_muted(request.enabled);
      result.success = true;
      result.muted = request.enabled;
      result.error = nullptr;
    } catch (const std::exception &failure) {
      try { error = failure.what(); result.error = error.c_str(); } catch (...) {}
    } catch (...) {}
    complete_request();
    request.master_mute_completion(request.context, &result);
  }

  void signal_levels(Transport *transport, const Request &request) {
    PSSignalResult result{};
    result.error = "Unable to read signal levels.";
    std::string error;
    std::vector<PSTrackSignalLevels> tracks;
    try {
      if (transport) {
        result.state = playback_state(transport->snapshot());
        const auto snapshot = transport->signal_levels();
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
        result.total_clipped_samples = transport->clipped_samples();
      }
      result.success = true;
      result.error = nullptr;
    } catch (const std::exception &failure) {
      try { error = failure.what(); result.error = error.c_str(); } catch (...) {}
    } catch (...) {}
    complete_request();
    request.signal_completion(request.context, &result);
  }

  void manage_set(SongSet &songs, const Request &request) {
    SetReply reply;
    PSSetResult fallback{};
    fallback.error = "Unable to complete the set request.";
    const PSSetResult *result = &fallback;
    try {
      std::vector<const SetEntry *> order;
      order.reserve(songs.entries().size());
      for (const auto &entry : songs.entries()) order.push_back(&entry);
      const SetEntry *active = songs.active_entry() ? &songs.entry(*songs.active_entry()) : nullptr;
      const auto selected = std::find_if(order.begin(), order.end(), [&](const auto *entry) {
        return entry->id == request.entry_id;
      });
      switch (request.set_command) {
      case PSSetCommandInspect:
        reply.describe(order, active, songs.transport());
        break;
      case PSSetCommandActivate:
        if (selected == order.end()) throw std::out_of_range("The set entry does not exist.");
        if (songs.active_entry() == request.entry_id) {
          reply.describe(order, active, songs.transport());
        } else {
          songs.activate(request.entry_id, [&](Transport &transport) {
            reply.describe(order, *selected, &transport);
          });
        }
        break;
      case PSSetCommandMove: {
        if (selected == order.end()) throw std::out_of_range("The set entry does not exist.");
        if (request.position >= order.size()) throw std::out_of_range("The set position is outside the song order.");
        const auto destination = order.begin() + static_cast<std::ptrdiff_t>(request.position);
        if (selected < destination) std::rotate(selected, selected + 1, destination + 1);
        else if (selected > destination) std::rotate(destination, selected, selected + 1);
        reply.describe(order, active, songs.transport());
        songs.move(request.entry_id, request.position);
        break;
      }
      case PSSetCommandRemove:
        if (selected == order.end()) throw std::out_of_range("The set entry does not exist.");
        if (active && active->id == request.entry_id) active = nullptr;
        order.erase(selected);
        reply.describe(order, active, active ? songs.transport() : nullptr);
        songs.remove(request.entry_id);
        entry_warnings.erase(request.entry_id);
        break;
      }
      result = &reply.result;
    } catch (const std::exception &failure) {
      try {
        reply.error = failure.what();
        reply.result = {};
        reply.result.error = reply.error.c_str();
        result = &reply.result;
      } catch (...) {}
    } catch (...) {}
    complete_request();
    if (result->success) {
      waveforms.set_source(reply.song.waveform_source);
      if (request.set_command == PSSetCommandRemove) waveforms.remove_entry(request.entry_id);
    }
    request.set_completion(request.context, result);
  }

  void run() {
    SongSet songs;
    while (true) {
      std::unique_ptr<Request> request;
      {
        std::unique_lock lock(mutex);
        ready.wait(lock, [this] { return closing || pending; });
        if (!pending) return;
        request = std::move(pending);
      }
      if (request->set_completion) {
        manage_set(songs, *request);
        continue;
      }
      if (request->signal_completion) {
        signal_levels(songs.transport(), *request);
        continue;
      }
      if (request->master_mute_completion) {
        set_master_muted(songs.transport(), *request);
        continue;
      }
      if (request->mixer_completion) {
        set_track_mixer(songs.transport(), *request);
        continue;
      }
      if (request->volume_completion) {
        set_volume(songs.transport(), *request);
        continue;
      }
      if (request->playback_completion) {
        playback(songs.transport(), *request);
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
          const auto warnings = songs.active_entry() ? entry_warnings.find(*songs.active_entry()) : entry_warnings.end();
          if (warnings != entry_warnings.end()) reply.describe(songs, warnings->second);
          else reply.describe(songs);
        } else {
          auto candidate = request->replacement_folder
              ? relink(request->paths.front(), *request->replacement_folder)
              : load(request->paths, request->selected);
          std::map<SetEntryId, std::vector<std::string>> pending_warnings;
          if (!candidate.warnings.empty()) pending_warnings.emplace(0, candidate.warnings);
          SetEntryId id;
          if (candidate.configuration) {
            const auto &configuration = *candidate.configuration;
            id = songs.add_and_activate(candidate.source, configuration, [&](Transport &transport) {
              reply.describe(candidate.source, &configuration, configuration.timing, configuration.artwork,
                             transport, 0, candidate.warnings);
            }, request->replacement_folder ? SongSourceScope::configured_tracks : SongSourceScope::complete_folder);
          } else {
            id = songs.add_and_activate(candidate.source, std::move(candidate.audio),
                                        candidate.timing, candidate.artwork, [&](Transport &transport) {
              reply.describe(candidate.source, nullptr, candidate.timing, candidate.artwork,
                             transport, 0, candidate.warnings);
            });
          }
          reply.info.entry_id = id;
          reply.waveform_source->entry_id = id;
          if (!pending_warnings.empty()) {
            auto node = pending_warnings.extract(0);
            node.key() = id;
            entry_warnings.insert(std::move(node));
          }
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
      if (result->status == PSLoadStatusLoaded || result->status == PSLoadStatusEmpty)
        waveforms.set_source(reply.waveform_source);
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

bool ps_backend_set_request(PSBackend *backend, PSSetCommand command, uint64_t entry_id,
                            size_t position, PSSetCompletion completion, void *context) {
  if (!backend || !completion) return false;
  switch (command) {
  case PSSetCommandInspect:
  case PSSetCommandActivate:
  case PSSetCommandMove:
  case PSSetCommandRemove: break;
  default: return false;
  }
  try {
    auto request = std::make_unique<Request>();
    request->set_command = command;
    request->entry_id = entry_id;
    request->position = position;
    request->set_completion = completion;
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

uint64_t ps_backend_waveform(PSBackend *backend, uint64_t entry_id,
                             PSWaveformCompletion completion, void *context) {
  if (!backend) return 0;
  try { return backend->waveforms.submit(entry_id, completion, context); }
  catch (...) { return 0; }
}

void ps_backend_cancel_waveform(PSBackend *backend, uint64_t request_id) {
  if (backend) backend->waveforms.cancel(request_id);
}
