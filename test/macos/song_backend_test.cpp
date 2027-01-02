#include "song_backend.h"
#include "playback_output.hpp"
#include "fixture_support.hpp"
#include "importing/artwork_fixture.hpp"
#include "songs/playback/song_configuration_capture.hpp"
#include "songs/files/song_file.hpp"
#include "playback/transport/transport.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <fstream>
#include <future>
#include <iostream>
#include <limits>
#include <memory>
#include <optional>
#include <string>
#include <thread>
#include <utility>
#include <vector>

namespace {
namespace fs = std::filesystem;
using namespace playset;
using namespace playset::test;
using namespace std::chrono_literals;

void require(bool condition, const char *message) {
  if (!condition) throw std::runtime_error(message);
}

struct Snapshot {
  PSLoadStatus status;
  uint64_t entry_id = 0;
  std::string source, error;
  std::optional<std::string> name, key;
  std::vector<std::string> names, candidates, warnings;
  std::vector<double> volumes;
  std::vector<bool> muted, solo;
  double sample_rate = 0, duration = 0, master_volume = 0;
  bool master_muted = false, stopped = false;
  std::vector<uint8_t> artwork;
  uint32_t width = 0, height = 0;
  size_t tempos = 0, meters = 0, sections = 0;
  std::vector<SongSection> section_values;
  bool grid_available = false;
  std::thread::id thread;

  explicit Snapshot(const PSLoadResult &result) : status(result.status), thread(std::this_thread::get_id()) {
    if (result.error) error = result.error;
    for (size_t i = 0; i < result.candidate_count; ++i) candidates.emplace_back(result.candidates[i]);
    for (size_t i = 0; i < result.warning_count; ++i) warnings.emplace_back(result.warnings[i]);
    if (!result.song) return;
    const auto &song = *result.song;
    entry_id = song.entry_id;
    source = song.source;
    if (song.name) name = song.name;
    if (song.key) key = song.key;
    sample_rate = song.sample_rate;
    duration = song.duration_seconds;
    master_volume = song.master_volume;
    master_muted = song.master_muted;
    stopped = song.stopped;
    for (size_t i = 0; i < song.track_count; ++i) {
      require(song.tracks[i].id == i, "Track IDs changed order");
      names.emplace_back(song.tracks[i].name);
      volumes.push_back(song.tracks[i].volume);
      muted.push_back(song.tracks[i].muted);
      solo.push_back(song.tracks[i].solo);
    }
    if (song.artwork_size) artwork.assign(song.artwork_png, song.artwork_png + song.artwork_size);
    width = song.artwork_width;
    height = song.artwork_height;
    tempos = song.tempo_point_count;
    meters = song.time_signature_count;
    sections = song.section_count;
    grid_available = song.timing_grid != nullptr;
    for (size_t i = 0; i < song.section_count; ++i) {
      const auto &section = song.sections[i];
      section_values.push_back({section.id, section.name, section.start_seconds, section.end_seconds});
    }
  }
};

struct Completion {
  std::promise<Snapshot> promise;
  static void receive(void *context, const PSLoadResult *result) {
    std::unique_ptr<Completion> completion(static_cast<Completion *>(context));
    auto &promise = completion->promise;
    try { promise.set_value(Snapshot(*result)); }
    catch (...) { promise.set_exception(std::current_exception()); }
  }
  static Snapshot wait(std::future<Snapshot> future) {
    require(future.wait_for(10s) == std::future_status::ready, "Backend did not complete the request");
    return future.get();
  }
};

using Backend = std::unique_ptr<PSBackend, decltype(&ps_backend_destroy)>;
Backend backend() {
  Backend value(ps_backend_create(), ps_backend_destroy);
  require(bool(value), "Backend could not be created");
  return value;
}
Snapshot open(PSBackend *backend, const std::vector<fs::path> &paths, const fs::path *selection = nullptr) {
  std::vector<std::string> strings;
  std::vector<const char *> pointers;
  for (const auto &path : paths) strings.push_back(path.string());
  for (const auto &path : strings) pointers.push_back(path.c_str());
  const auto selected = selection ? selection->string() : std::string{};
  auto completion = std::make_unique<Completion>();
  auto future = completion->promise.get_future();
  require(ps_backend_open(backend, pointers.data(), pointers.size(), selection ? selected.c_str() : nullptr,
      Completion::receive, completion.get()), "Valid request was not accepted");
  completion.release();
  return Completion::wait(std::move(future));
}
Snapshot relink(PSBackend *backend, const fs::path &file, const fs::path &replacement) {
  auto completion = std::make_unique<Completion>();
  auto future = completion->promise.get_future();
  require(ps_backend_relink(backend, file.string().c_str(), replacement.string().c_str(),
      Completion::receive, completion.get()), "Relink request was not accepted");
  completion.release();
  return Completion::wait(std::move(future));
}

Snapshot inspect(PSBackend *backend) {
  auto completion = std::make_unique<Completion>();
  auto future = completion->promise.get_future();
  require(ps_backend_inspect(backend, Completion::receive, completion.get()), "Inspection was not accepted");
  completion.release();
  return Completion::wait(std::move(future));
}

struct PlaybackReply {
  bool success;
  PSPlaybackState state;
  std::string error;
  std::thread::id thread;
};

struct PlaybackCompletion {
  std::promise<PlaybackReply> promise;
  static void receive(void *context, const PSPlaybackResult *result) {
    std::unique_ptr<PlaybackCompletion> completion(static_cast<PlaybackCompletion *>(context));
    try {
      completion->promise.set_value({result->success, result->state,
          result->error ? result->error : "", std::this_thread::get_id()});
    } catch (...) { completion->promise.set_exception(std::current_exception()); }
  }
};

PlaybackReply playback(PSBackend *backend, PSPlaybackCommand command) {
  auto completion = std::make_unique<PlaybackCompletion>();
  auto future = completion->promise.get_future();
  require(ps_backend_playback(backend, command, PlaybackCompletion::receive, completion.get()),
      "Playback request was not accepted");
  completion.release();
  require(future.wait_for(10s) == std::future_status::ready, "Playback request did not complete");
  return future.get();
}

struct VolumeReply {
  bool success;
  double volume;
  std::string error;
  std::thread::id thread;
};

struct VolumeCompletion {
  std::promise<VolumeReply> promise;
  static void receive(void *context, const PSVolumeResult *result) {
    std::unique_ptr<VolumeCompletion> completion(static_cast<VolumeCompletion *>(context));
    try {
      completion->promise.set_value({result->success, result->volume,
          result->error ? result->error : "", std::this_thread::get_id()});
    } catch (...) { completion->promise.set_exception(std::current_exception()); }
  }
};

VolumeReply volume(PSBackend *backend, double level, std::optional<size_t> track = std::nullopt) {
  auto completion = std::make_unique<VolumeCompletion>();
  auto future = completion->promise.get_future();
  const bool accepted = track
      ? ps_backend_set_track_volume(backend, *track, level, VolumeCompletion::receive, completion.get())
      : ps_backend_set_master_volume(backend, level, VolumeCompletion::receive, completion.get());
  require(accepted, "Volume request was not accepted");
  completion.release();
  require(future.wait_for(10s) == std::future_status::ready, "Volume request did not complete");
  return future.get();
}

struct MixerReply {
  bool success;
  std::vector<bool> muted, solo;
  std::string error;
  std::thread::id thread;
};

struct MixerCompletion {
  std::promise<MixerReply> promise;
  static void receive(void *context, const PSTrackMixerResult *result) {
    std::unique_ptr<MixerCompletion> completion(static_cast<MixerCompletion *>(context));
    try {
      MixerReply reply{result->success, {}, {}, result->error ? result->error : "",
          std::this_thread::get_id()};
      for (size_t i = 0; i < result->track_count; ++i) {
        require(result->tracks[i].id == i, "Mixer result lost track order");
        reply.muted.push_back(result->tracks[i].muted);
        reply.solo.push_back(result->tracks[i].solo);
      }
      completion->promise.set_value(std::move(reply));
    } catch (...) { completion->promise.set_exception(std::current_exception()); }
  }
};

MixerReply mixer(PSBackend *backend, PSTrackMixerCommand command, size_t id, bool enabled) {
  auto completion = std::make_unique<MixerCompletion>();
  auto future = completion->promise.get_future();
  require(ps_backend_set_track_mixer(backend, command, id, enabled, MixerCompletion::receive, completion.get()),
      "Mixer request was not accepted");
  completion.release();
  require(future.wait_for(10s) == std::future_status::ready, "Mixer request did not complete");
  return future.get();
}

void track_mixer() {
  TempFolder folder;
  for (const auto *name : {"Bass.wav", "Keys.wav", "Piano.wav"})
    write_pcm_wav(folder.path / name, 8000, 1, 16, 80000);
  Transport original(prepare_stems(folder.path));
  original.set_track_volume(0, 0.25);
  original.set_track_muted(0, true);
  const TrackId selected[] = {0, 1};
  original.set_tracks_soli(selected, true);
  original.set_master_volume(0.375);
  original.set_master_muted(true);
  SongConfigurationCapture capture(original, folder.path);
  const auto file = folder.path / "Saved.plsong";
  save_song_configuration(file, capture.capture());
  auto session = backend();
  const auto saved = open(session.get(), {file});
  require(saved.muted == std::vector<bool>({true, false, false}) &&
      saved.solo == std::vector<bool>({true, true, false}), "Saved mixer flags were not restored");

  const auto exclusive = mixer(session.get(), PSTrackMixerCommandSolo, 2, true);
  require(exclusive.success && exclusive.thread == saved.thread &&
      exclusive.thread != std::this_thread::get_id() && exclusive.muted == saved.muted &&
      exclusive.solo == std::vector<bool>({false, false, true}), "Exclusive Solo or worker ownership failed");
  require(inspect(session.get()).solo == exclusive.solo, "Solo result disagreed with playback settings");
  const auto additive = mixer(session.get(), PSTrackMixerCommandSoli, 0, true);
  require(additive.success && additive.muted == saved.muted &&
      additive.solo == std::vector<bool>({true, false, true}), "Soli replaced existing selections or unmuted a track");
  require(inspect(session.get()).solo == additive.solo, "Soli result disagreed with playback settings");
  require(mixer(session.get(), PSTrackMixerCommandSolo, 2, false).solo ==
      std::vector<bool>({true, false, false}), "Solo removal cleared another selection");
  require(mixer(session.get(), PSTrackMixerCommandSoli, 2, true).solo == additive.solo,
      "Soli did not restore its selection");
  require(mixer(session.get(), PSTrackMixerCommandSoli, 2, false).solo ==
      std::vector<bool>({true, false, false}), "Soli removal changed another selection");
  require(mixer(session.get(), PSTrackMixerCommandSolo, 0, false).solo ==
      std::vector<bool>({false, false, false}), "The final Solo selection was not removed");
  require(mixer(session.get(), PSTrackMixerCommandMute, 0, false).muted ==
      std::vector<bool>({false, false, false}), "Mute was not removed");
  require(mixer(session.get(), PSTrackMixerCommandMute, 1, true).muted ==
      std::vector<bool>({false, true, false}), "Mute affected another track");

  require(playback(session.get(), PSPlaybackCommandPlay).success, "Play failed");
  advance_native_output(8000);
  require(mixer(session.get(), PSTrackMixerCommandSolo, 1, true).success, "Live Solo failed");
  auto state = playback(session.get(), PSPlaybackCommandInspect).state;
  require(state.status == PSPlaybackStatusPlaying && state.position_seconds == 1,
      "Mixer adjustment changed playback position or status");
  require(playback(session.get(), PSPlaybackCommandPause).success &&
      mixer(session.get(), PSTrackMixerCommandSoli, 2, true).success, "Paused Soli failed");
  state = playback(session.get(), PSPlaybackCommandInspect).state;
  require(state.status == PSPlaybackStatusPaused && state.position_seconds == 1,
      "Paused mixer adjustment changed transport state");
  const auto settings = inspect(session.get());
  require(settings.volumes == saved.volumes && settings.master_volume == saved.master_volume &&
      settings.master_muted && settings.muted == std::vector<bool>({false, true, false}) &&
      settings.solo == std::vector<bool>({false, true, true}), "Mixer edits changed unrelated settings");
  require(open(session.get(), {folder.path / "missing.wav"}).status == PSLoadStatusFailed &&
      inspect(session.get()).solo == settings.solo, "Failed loading discarded mixer edits");
  const auto replacement = open(session.get(), {folder.path / "Bass.wav"});
  require(replacement.muted == std::vector<bool>({false}) && replacement.solo == std::vector<bool>({false}),
      "Replacement inherited previous mixer flags");
}

void track_mixer_failures() {
  auto session = backend();
  for (const auto command : {PSTrackMixerCommandMute, PSTrackMixerCommandSolo, PSTrackMixerCommandSoli}) {
    const auto empty = mixer(session.get(), command, 0, true);
    require(!empty.success && !empty.error.empty(), "Mixer request succeeded without a song");
  }
  TempFolder folder;
  write_pcm_wav(folder.path / "Bass.wav", 8000, 1, 16, 8000);
  const auto saved = open(session.get(), {folder.path});
  for (const auto command : {PSTrackMixerCommandMute, PSTrackMixerCommandSolo, PSTrackMixerCommandSoli}) {
    for (const bool enabled : {false, true}) {
      const auto unknown = mixer(session.get(), command, 1, enabled);
      require(!unknown.success && !unknown.error.empty() && unknown.muted.empty() && unknown.solo.empty(),
          "Unknown track did not return a clean failure");
    }
  }
  const auto unchanged = inspect(session.get());
  require(unchanged.muted == saved.muted && unchanged.solo == saved.solo && unchanged.stopped,
      "Failed mixer request changed the song");
  const auto ignore = [](void *, const PSTrackMixerResult *) {};
  require(!ps_backend_set_track_mixer(nullptr, PSTrackMixerCommandMute, 0, true, ignore, nullptr) &&
      !ps_backend_set_track_mixer(session.get(), PSTrackMixerCommandSolo, 0, true, nullptr, nullptr) &&
      !ps_backend_set_track_mixer(session.get(), static_cast<PSTrackMixerCommand>(99), 0, true, ignore, nullptr),
      "Invalid mixer API arguments were accepted");
}

struct MasterMuteReply {
  bool success, muted;
  std::string error;
  std::thread::id thread;
};

struct MasterMuteCompletion {
  std::promise<MasterMuteReply> promise;
  static void receive(void *context, const PSMasterMuteResult *result) {
    std::unique_ptr<MasterMuteCompletion> completion(static_cast<MasterMuteCompletion *>(context));
    try {
      completion->promise.set_value({result->success, result->muted,
          result->error ? result->error : "", std::this_thread::get_id()});
    } catch (...) { completion->promise.set_exception(std::current_exception()); }
  }
};

MasterMuteReply master_mute(PSBackend *backend, bool muted) {
  auto completion = std::make_unique<MasterMuteCompletion>();
  auto future = completion->promise.get_future();
  require(ps_backend_set_master_muted(backend, muted, MasterMuteCompletion::receive, completion.get()),
      "Master mute request was not accepted");
  completion.release();
  require(future.wait_for(10s) == std::future_status::ready, "Master mute request did not complete");
  return future.get();
}

void master_mute_controls() {
  auto session = backend();
  for (const bool muted : {true, false}) {
    const auto empty = master_mute(session.get(), muted);
    require(!empty.success && !empty.error.empty(), "Master mute succeeded without a song");
  }
  const auto ignore = [](void *, const PSMasterMuteResult *) {};
  require(!ps_backend_set_master_muted(nullptr, true, ignore, nullptr) &&
      !ps_backend_set_master_muted(session.get(), true, nullptr, nullptr),
      "Invalid master mute API arguments were accepted");

  TempFolder folder;
  write_pcm_wav(folder.path / "Bass.wav", 8000, 1, 16, 80000);
  write_pcm_wav(folder.path / "Piano.wav", 8000, 1, 16, 80000);
  Transport original(prepare_stems(folder.path));
  original.set_track_volume(0, 0.25);
  original.set_track_volume(1, 0.75);
  original.set_track_muted(0, true);
  original.set_track_solo(1, true);
  original.set_master_volume(0.375);
  original.set_master_muted(true);
  SongConfigurationCapture capture(original, folder.path);
  const auto file = folder.path / "Saved.plsong";
  save_song_configuration(file, capture.capture());
  const auto saved = open(session.get(), {file});
  require(saved.master_muted, "Saved master mute was not restored");

  for (const auto command : {PSPlaybackCommandStop, PSPlaybackCommandPlay, PSPlaybackCommandPause}) {
    require(playback(session.get(), command).success, "Transport command failed");
    if (command == PSPlaybackCommandPlay) advance_native_output(8000);
    const auto before = playback(session.get(), PSPlaybackCommandInspect).state;
    for (const bool muted : {false, true}) {
      const auto reply = master_mute(session.get(), muted);
      require(reply.success && reply.muted == muted && reply.error.empty() && reply.thread == saved.thread &&
          reply.thread != std::this_thread::get_id(), "Master mute did not use the owning worker or return its state");
      const auto settings = inspect(session.get());
      const auto after = playback(session.get(), PSPlaybackCommandInspect).state;
      require(settings.master_muted == muted && settings.master_volume == saved.master_volume &&
          settings.volumes == saved.volumes && settings.muted == saved.muted && settings.solo == saved.solo,
          "Master mute changed other mixer settings");
      require(after.status == before.status && after.position_seconds == before.position_seconds,
          "Master mute changed transport status or position");
    }
  }
  require(volume(session.get(), 0.2).success && volume(session.get(), 0.6, 0).success &&
      mixer(session.get(), PSTrackMixerCommandMute, 0, false).success &&
      mixer(session.get(), PSTrackMixerCommandSoli, 0, true).success, "Editing the muted mix failed");
  const auto edited = inspect(session.get());
  require(edited.master_muted && edited.master_volume == 0.2 && edited.volumes[0] == 0.6,
      "Editing volume cleared master mute");
  require(master_mute(session.get(), false).success, "Unmuting the edited mix failed");
  const auto unmuted = inspect(session.get());
  require(!unmuted.master_muted && unmuted.master_volume == edited.master_volume &&
      unmuted.volumes == edited.volumes && unmuted.muted == edited.muted && unmuted.solo == edited.solo,
      "Unmute restored stale mixer settings");
  require(master_mute(session.get(), true).success &&
      open(session.get(), {folder.path / "missing.wav"}).status == PSLoadStatusFailed &&
      inspect(session.get()).master_muted, "Failed loading discarded master mute");
  const auto replacement = open(session.get(), {folder.path / "Bass.wav"});
  require(!replacement.master_muted && replacement.master_volume == 1,
      "A replacement inherited master settings");
}

struct SignalReply {
  PSSignalResult value;
  std::vector<PSTrackSignalLevels> tracks;
  std::string error;
  std::thread::id thread;

  explicit SignalReply(const PSSignalResult &result)
      : value(result), error(result.error ? result.error : ""), thread(std::this_thread::get_id()) {
    if (result.track_count) tracks.assign(result.tracks, result.tracks + result.track_count);
    value.tracks = nullptr;
    value.error = nullptr;
  }
};

struct SignalCompletion {
  std::promise<SignalReply> promise;
  static void receive(void *context, const PSSignalResult *result) {
    std::unique_ptr<SignalCompletion> completion(static_cast<SignalCompletion *>(context));
    try { completion->promise.set_value(SignalReply(*result)); }
    catch (...) { completion->promise.set_exception(std::current_exception()); }
  }
};

SignalReply signals(PSBackend *backend, std::size_t frames = 0) {
  if (frames) render_native_output(frames);
  auto completion = std::make_unique<SignalCompletion>();
  auto future = completion->promise.get_future();
  require(ps_backend_signal_levels(backend, SignalCompletion::receive, completion.get()),
      "Signal request was not accepted");
  completion.release();
  require(future.wait_for(10s) == std::future_status::ready, "Signal request did not complete");
  auto reply = future.get();
  require(reply.value.success && reply.error.empty(), "Signal request failed");
  return reply;
}

void near(double actual, double expected) {
  require(std::abs(actual - expected) < 1e-6, "Unexpected signal amplitude");
}

void silent(const SignalReply &reply, std::size_t count) {
  require(reply.tracks.size() == count && reply.value.frames == 0 && reply.value.clipped_samples == 0 &&
      reply.value.first_frame == reply.value.end_frame, "Inactive readings retained previous measurements");
  for (size_t channel = 0; channel < 2; ++channel) {
    near(reply.value.output[channel].peak, 0);
    near(reply.value.output[channel].rms, 0);
    for (const auto &track : reply.tracks) {
      near(track.pre_fader[channel].peak, 0);
      near(track.pre_fader[channel].rms, 0);
      near(track.post_fader[channel].peak, 0);
      near(track.post_fader[channel].rms, 0);
    }
  }
}

void signal_readings() {
  auto session = backend();
  const auto empty = signals(session.get());
  require(!empty.value.state.has_song && empty.value.total_clipped_samples == 0, "Empty signals had a song");
  silent(empty, 0);
  const auto ignore = [](void *, const PSSignalResult *) {};
  require(!ps_backend_signal_levels(nullptr, ignore, nullptr) &&
      !ps_backend_signal_levels(session.get(), nullptr, nullptr), "Invalid signal arguments were accepted");

  TempFolder folder;
  for (const auto *name : {"Bass.wav", "Keys.wav", "Piano.wav"})
    write_pcm_wav(folder.path / name, 8000, 2, 16, 80000);
  const auto loaded = open(session.get(), {folder.path});
  silent(signals(session.get()), 3);
  require(playback(session.get(), PSPlaybackCommandPlay).success, "Play failed");
  silent(signals(session.get()), 3);
  const auto active = signals(session.get(), 400);
  require(active.thread == loaded.thread && active.thread != std::this_thread::get_id() &&
      active.value.state.status == PSPlaybackStatusPlaying && active.value.frames == 400 &&
      active.value.first_frame == 0 && active.value.end_frame == 400,
      "Signals lost worker ownership, playback state, or frame range");
  near(active.value.state.position_seconds, 0.05);
  for (size_t id = 0; id < 3; ++id) {
    require(active.tracks[id].id == id, "Signal track IDs lost order");
    near(active.tracks[id].pre_fader[0].peak, 0.25);
    near(active.tracks[id].pre_fader[1].rms, 0.5);
    near(active.tracks[id].post_fader[1].peak, 0.5);
  }
  near(active.value.output[0].peak, 0.75);
  near(active.value.output[1].rms, 1.5);
  require(active.value.clipped_samples == 400 && active.value.total_clipped_samples == 400,
      "Output clipping or levels were limited before reporting");
  const auto repeated = signals(session.get());
  require(repeated.value.first_frame == active.value.first_frame &&
      repeated.value.end_frame == active.value.end_frame && repeated.value.total_clipped_samples == 400,
      "Reading signals rendered audio or counted clipping twice");

  require(mixer(session.get(), PSTrackMixerCommandSolo, 2, true).success, "Solo setup failed");
  const auto soloed = signals(session.get(), 1600);
  near(soloed.tracks[0].pre_fader[1].peak, 0.5);
  near(soloed.tracks[0].post_fader[1].peak, 0);
  near(soloed.tracks[1].pre_fader[0].peak, 0.25);
  near(soloed.tracks[1].post_fader[0].peak, 0);
  require(volume(session.get(), 0, 0).success && mixer(session.get(), PSTrackMixerCommandMute, 1, true).success,
      "Mixer setup failed");
  const auto controlled = signals(session.get(), 1600);
  for (const auto &track : controlled.tracks) {
    near(track.pre_fader[0].rms, 0.25);
    near(track.pre_fader[1].peak, 0.5);
  }
  near(controlled.tracks[0].post_fader[0].peak, 0);
  near(controlled.tracks[1].post_fader[1].rms, 0);
  near(controlled.value.output[0].peak, 0.25);
  near(controlled.value.output[1].rms, 0.5);
  require(controlled.value.clipped_samples == 0 && controlled.value.total_clipped_samples >= 400,
      "A later unclipped window discarded the cumulative clipping count");
  require(mixer(session.get(), PSTrackMixerCommandSolo, 1, true).success, "Muted Solo setup failed");
  const auto muted_solo = signals(session.get(), 1600);
  near(muted_solo.tracks[1].pre_fader[1].peak, 0.5);
  near(muted_solo.value.output[1].peak, 0);
  require(mixer(session.get(), PSTrackMixerCommandSolo, 2, true).success, "Solo restoration failed");
  require(volume(session.get(), 0.5).success, "Master volume failed");
  near(signals(session.get(), 1600).value.output[1].peak, 0.25);
  require(master_mute(session.get(), true).success, "Master mute failed");
  const auto muted = signals(session.get(), 1600);
  near(muted.value.output[1].peak, 0);
  near(muted.tracks[2].pre_fader[1].peak, 0.5);
  near(muted.tracks[2].post_fader[1].peak, 0.5);
  require(volume(session.get(), 0.75).success && master_mute(session.get(), false).success, "Master unmute failed");
  near(signals(session.get(), 1600).value.output[1].rms, 0.375);

  require(playback(session.get(), PSPlaybackCommandPause).success, "Pause failed");
  const auto paused = signals(session.get());
  silent(paused, 3);
  require(paused.value.total_clipped_samples >= 400, "Pause reset cumulative clipping");
  require(playback(session.get(), PSPlaybackCommandPlay).success, "Resume failed");
  const auto resumed = signals(session.get());
  silent(resumed, 3);
  require(resumed.value.generation > paused.value.generation, "Resume reused previous readings");
  require(playback(session.get(), PSPlaybackCommandStop).success, "Stop failed");
  silent(signals(session.get()), 3);
  require(playback(session.get(), PSPlaybackCommandPlay).success, "Replay failed");
  (void)signals(session.get(), 400);
  finish_native_output();
  const auto ended = signals(session.get());
  silent(ended, 3);
  require(ended.value.state.status == PSPlaybackStatusEnded, "Signal inspection missed playback ending");
  require(open(session.get(), {folder.path / "Bass.wav"}).status == PSLoadStatusLoaded, "Replacement failed");
  const auto replacement = signals(session.get());
  silent(replacement, 1);
  require(replacement.value.total_clipped_samples == 0, "Replacement inherited clipping history");
  near(active.tracks[0].pre_fader[0].peak, 0.25);
  require(playback(session.get(), PSPlaybackCommandPlay).success, "Replacement play failed");
  const auto retained = signals(session.get(), 400);
  require(open(session.get(), {folder.path / "missing.wav"}).status == PSLoadStatusFailed,
      "Missing source was accepted");
  const auto after_failure = signals(session.get());
  require(after_failure.value.generation == retained.value.generation &&
      after_failure.value.end_frame == retained.value.end_frame, "Failed loading discarded current readings");
  near(after_failure.tracks[0].pre_fader[0].peak, 0.25);

  const auto silence_file = folder.path / "Silence.wav";
  write_pcm_wav(silence_file, 8000, 1, 16, 8000);
  {
    std::fstream source(silence_file, std::ios::in | std::ios::out | std::ios::binary);
    source.seekp(44);
    const std::string zeros(16000, '\0');
    source.write(zeros.data(), static_cast<std::streamsize>(zeros.size()));
    require(source.good(), "Could not write silence fixture");
  }
  require(open(session.get(), {silence_file}).status == PSLoadStatusLoaded &&
      playback(session.get(), PSPlaybackCommandPlay).success, "Silent source failed");
  const auto silence = signals(session.get(), 400);
  require(silence.value.frames == 400 && silence.value.clipped_samples == 0, "Silent audio lost its measurement window");
  near(silence.tracks[0].pre_fader[0].peak, 0);
  near(silence.value.output[1].rms, 0);
}

void volumes() {
  TempFolder folder;
  write_pcm_wav(folder.path / "Bass.wav", 8000, 1, 16, 80000);
  write_pcm_wav(folder.path / "Piano.wav", 8000, 1, 16, 80000);
  Transport original(prepare_stems(folder.path));
  original.set_track_volume(0, 0.25);
  original.set_track_volume(1, 0.75);
  original.set_track_muted(0, true);
  original.set_track_solo(1, true);
  original.set_master_volume(0.375);
  original.set_master_muted(true);
  SongConfigurationCapture capture(original, folder.path);
  const auto saved_file = folder.path / "Saved.plsong";
  save_song_configuration(saved_file, capture.capture());

  auto session = backend();
  const auto loaded = open(session.get(), {saved_file});
  require(loaded.volumes == std::vector<double>({0.25, 0.75}) && loaded.master_volume == 0.375,
      "Saved volume settings were not restored");
  const auto silent = volume(session.get(), 0, 0);
  require(silent.success && silent.volume == 0 && silent.thread == loaded.thread &&
      silent.thread != std::this_thread::get_id(), "Track volume did not use the owning worker");
  require(volume(session.get(), 0.8).success, "Stopped master adjustment failed");
  auto settings = inspect(session.get());
  require(settings.stopped && settings.volumes == std::vector<double>({0, 0.75}) &&
      settings.master_volume == 0.8 && settings.muted == loaded.muted &&
      settings.solo == loaded.solo && settings.master_muted, "Volume changed unrelated settings");

  require(playback(session.get(), PSPlaybackCommandPlay).success, "Play failed");
  advance_native_output(8000);
  require(volume(session.get(), 0.5, 1).success && volume(session.get(), 0.2).success,
      "Live adjustment failed");
  auto state = playback(session.get(), PSPlaybackCommandInspect).state;
  require(state.status == PSPlaybackStatusPlaying && state.position_seconds == 1,
      "Live volume adjustment changed transport state or position");
  require(playback(session.get(), PSPlaybackCommandPause).success, "Pause failed");
  require(volume(session.get(), 1, 0).success && volume(session.get(), 1).success,
      "Paused reset to original volume failed");
  settings = inspect(session.get());
  state = playback(session.get(), PSPlaybackCommandInspect).state;
  require(settings.volumes == std::vector<double>({1, 0.5}) && settings.master_volume == 1 &&
      state.status == PSPlaybackStatusPaused && state.position_seconds == 1,
      "Paused volume reset changed another track or the retained position");
  require(playback(session.get(), PSPlaybackCommandStop).success && volume(session.get(), 0).success,
      "Stopped master silence failed");
  require(inspect(session.get()).master_volume == 0, "Master did not reach silence");
  require(open(session.get(), {folder.path / "missing.wav"}).status == PSLoadStatusFailed &&
      inspect(session.get()).master_volume == 0, "Failed loading discarded volume edits");
  const auto replacement = open(session.get(), {folder.path / "Piano.wav"});
  require(replacement.volumes == std::vector<double>({1}) && replacement.master_volume == 1,
      "A replacement inherited the previous song's volume settings");
}

void volume_failures() {
  auto session = backend();
  require(!volume(session.get(), 0.5).success && !volume(session.get(), 0.5, 0).success,
      "Volume was accepted without a song");
  TempFolder folder;
  write_pcm_wav(folder.path / "Bass.wav", 8000, 1, 16, 8000);
  require(open(session.get(), {folder.path}).status == PSLoadStatusLoaded, "Loading failed");
  for (const auto level : {-0.01, 1.01, std::numeric_limits<double>::quiet_NaN(),
       std::numeric_limits<double>::infinity(), -std::numeric_limits<double>::infinity()}) {
    const auto track = volume(session.get(), level, 0);
    const auto master = volume(session.get(), level);
    require(!track.success && !track.error.empty() && !master.success && !master.error.empty(),
        "An invalid level did not report failure");
  }
  const auto unknown = volume(session.get(), 0.5, 1);
  require(!unknown.success && !unknown.error.empty(), "Unknown track was accepted");
  const auto unchanged = inspect(session.get());
  require(unchanged.volumes == std::vector<double>({1}) && unchanged.master_volume == 1 && unchanged.stopped,
      "Rejected volume edits changed the song");
  const auto ignore = [](void *, const PSVolumeResult *) {};
  require(!ps_backend_set_track_volume(nullptr, 0, 1, ignore, nullptr) &&
      !ps_backend_set_master_volume(nullptr, 1, ignore, nullptr) &&
      !ps_backend_set_track_volume(session.get(), 0, 1, nullptr, nullptr) &&
      !ps_backend_set_master_volume(session.get(), 1, nullptr, nullptr),
      "Invalid volume API arguments were accepted");
}

void playback_controls() {
  auto session = backend();
  const auto empty = playback(session.get(), PSPlaybackCommandInspect);
  require(empty.success && !empty.state.has_song, "Empty playback inspection failed");
  for (const auto command : {PSPlaybackCommandPlay, PSPlaybackCommandPause, PSPlaybackCommandStop}) {
    const auto reply = playback(session.get(), command);
    require(!reply.success && !reply.error.empty(), "Playback without a song did not report failure");
  }
  TempFolder folder;
  write_pcm_wav(folder.path / "Bass.wav", 8000, 1, 16, 80000);
  const auto loaded = open(session.get(), {folder.path});
  const auto stopped = playback(session.get(), PSPlaybackCommandInspect);
  require(stopped.success && stopped.state.has_song && stopped.state.status == PSPlaybackStatusStopped &&
      stopped.state.position_seconds == 0 && stopped.state.duration_seconds == 10,
      "Loaded song did not begin stopped");
  require(stopped.thread == loaded.thread && stopped.thread != std::this_thread::get_id(),
      "Playback did not use the song's owning worker");
  const auto playing = playback(session.get(), PSPlaybackCommandPlay);
  require(playing.success && playing.state.status == PSPlaybackStatusPlaying, "Play failed");
  advance_native_output(8000);
  const auto paused = playback(session.get(), PSPlaybackCommandPause);
  require(paused.success && paused.state.status == PSPlaybackStatusPaused && paused.state.position_seconds == 1,
      "Pause did not retain the position");
  advance_native_output(8000);
  require(playback(session.get(), PSPlaybackCommandInspect).state.position_seconds == 1,
      "Paused position continued advancing");
  const auto resumed = playback(session.get(), PSPlaybackCommandPlay);
  require(resumed.success && resumed.state.status == PSPlaybackStatusPlaying && resumed.state.position_seconds == 1,
      "Play did not resume from the retained position");
  advance_native_output(8000);
  const auto reset = playback(session.get(), PSPlaybackCommandStop);
  require(reset.success && reset.state.status == PSPlaybackStatusStopped && reset.state.position_seconds == 0,
      "Stop did not reset playback");
  advance_native_output(8000);
  require(playback(session.get(), PSPlaybackCommandInspect).state.position_seconds == 0,
      "Stopped position continued advancing");
  require(playback(session.get(), PSPlaybackCommandPlay).success, "Restart failed");
  finish_native_output();
  const auto ended = playback(session.get(), PSPlaybackCommandInspect);
  require(ended.success && ended.state.status == PSPlaybackStatusEnded && ended.state.position_seconds == 10,
      "Natural completion was not reflected in the playback state");
  const auto replayed = playback(session.get(), PSPlaybackCommandPlay);
  require(replayed.success && replayed.state.status == PSPlaybackStatusPlaying && replayed.state.position_seconds == 0,
      "Play at the end did not restart the song");
  const auto failed = open(session.get(), {folder.path / "missing.wav"});
  require(failed.status == PSLoadStatusFailed &&
      playback(session.get(), PSPlaybackCommandInspect).state.status == PSPlaybackStatusPlaying,
      "Failed loading changed playback");
  require(open(session.get(), {folder.path}).status == PSLoadStatusLoaded &&
      playback(session.get(), PSPlaybackCommandInspect).state.status == PSPlaybackStatusStopped,
      "Replacing a playing song did not leave the new song stopped");
}

void collections(const fs::path &fixtures) {
  auto session = backend();
  require(inspect(session.get()).status == PSLoadStatusEmpty, "New backend already had a song");
  TempFolder folder;
  const auto bass = folder.path / "Bass.wav", piano = folder.path / "Piano.WAV";
  write_pcm_wav(bass, 8000, 1, 16, 8000);
  write_pcm_wav(piano, 8000, 2, 16, 16000);
  auto song = open(session.get(), {folder.path});
  require(song.status == PSLoadStatusLoaded && song.stopped && song.duration == 2 &&
      song.sample_rate == 8000 && song.names == std::vector<std::string>{"Bass", "Piano"}, "Folder failed");
  require(song.thread != std::this_thread::get_id(), "Loading ran on the caller thread");
  auto selected = open(session.get(), {piano, bass});
  require(selected.status == PSLoadStatusLoaded && selected.names.front() == "Piano" &&
      selected.thread == song.thread && selected.master_volume == 1 && !selected.master_muted,
      "Selected files lost order, defaults, or worker ownership");
  const auto bad = folder.path / "Wrong.wav";
  write_pcm_wav(bad, 44100, 1, 16, 100);
  require(open(session.get(), {bass, bad}).status == PSLoadStatusFailed, "Mismatched rates were accepted");
  require(open(session.get(), {bass, fixtures / "tone.m4a"}).status == PSLoadStatusFailed,
      "Mixed formats were accepted");
  require(open(session.get(), {folder.path, bass}).status == PSLoadStatusFailed,
      "Mixed folder and file selection was accepted");
  require(inspect(session.get()).names == selected.names, "A failed load replaced the current song");
  for (const auto *name : {"tone.m4a", "tone-alac.m4a"}) {
    const auto compressed = open(session.get(), {fixtures / name});
    require(compressed.status == PSLoadStatusLoaded && compressed.stopped && compressed.sample_rate == 44100,
        "Compressed selection failed");
  }
}

void configuration() {
  TempFolder folder;
  write_pcm_wav(folder.path / "Bass.wav", 8000, 1, 16, 8000);
  Transport original(prepare_stems(folder.path));
  original.set_track_volume(0, 0.25);
  original.set_track_muted(0, true);
  original.set_track_solo(0, true);
  original.set_master_volume(0.375);
  original.set_master_muted(true);
  SongConfigurationCapture capture(original, folder.path);
  const auto file = folder.path / "Saved.PLSong";
  save_song_configuration(file, capture.capture());
  auto session = backend();
  const auto saved = open(session.get(), {file});
  require(saved.status == PSLoadStatusLoaded && saved.stopped && saved.volumes.front() == 0.25 &&
      saved.muted.front() && saved.solo.front() && saved.master_volume == 0.375 && saved.master_muted,
      "Saved settings were not restored");
  fail_next_native_output();
  require(open(session.get(), {file}).status == PSLoadStatusFailed,
      "An output failure incorrectly requested stem relinking");
  const auto invalid = folder.path / "Invalid.plsong";
  std::ofstream(invalid) << "invalid json";
  require(open(session.get(), {invalid}).status == PSLoadStatusFailed,
      "A malformed song incorrectly requested stem relinking");
  write_pcm_wav(folder.path / "Bass.wav", 8000, 1, 16, 16000);
  require(open(session.get(), {file}).status == PSLoadStatusRelinkRequired,
      "Mismatched source fingerprints did not request relinking");
  std::ofstream(folder.path / "Bass.wav", std::ios::trunc) << "invalid audio";
  require(open(session.get(), {file}).status == PSLoadStatusRelinkRequired,
      "Unreadable source audio did not request relinking");
  fs::remove(folder.path / "Bass.wav");
  require(open(session.get(), {file}).status == PSLoadStatusRelinkRequired, "Missing saved stems did not request relinking");
  auto missing_folder = read_song_configuration(file);
  missing_folder.stem_folder = folder.path / "Missing Folder";
  save_song_configuration(file, missing_folder);
  require(open(session.get(), {file}).status == PSLoadStatusRelinkRequired,
      "A missing stem folder did not request relinking");
  require(inspect(session.get()).volumes == saved.volumes && fs::exists(file),
      "Failed restoration lost the current settings or source file");
}

void metadata() {
  TempFolder folder;
  write_pcm_wav(folder.path / "Piano.wav", 8000, 1, 16, 8000);
  Transport original(prepare_stems(folder.path));
  original.set_track_volume(0, 0.25);
  original.set_master_volume(0.375);
  SongConfigurationCapture capture(original, folder.path);
  const auto plain = capture.capture();
  const auto file = folder.path / "Filename fallback.plsong";
  auto session = backend();
  for (unsigned selection = 0; selection < 4; ++selection) {
    auto song = plain;
    if (selection & 1) song.name = "  Supplied Name Ω  ";
    if (selection & 2) song.key = "D♭ major";
    save_song_configuration(file, song);
    const auto result = open(session.get(), {file});
    const auto summary = inspect(session.get());
    require(result.status == PSLoadStatusLoaded && result.name == song.name && result.key == song.key &&
                summary.name == song.name && summary.key == song.key && result.stopped &&
                result.source == fs::canonical(file).string() && result.names == std::vector<std::string>{"Piano"} &&
                result.volumes.front() == 0.25 && result.master_volume == 0.375 &&
                result.artwork.empty() && result.tempos == 0,
            "Native metadata was lost, invented, or changed source identity or playback settings");
  }
  const auto copied = inspect(session.get());
  require(copied.name == "  Supplied Name Ω  " && copied.key == "D♭ major",
          "Native callback did not expose both supplied values");
  require(playback(session.get(), PSPlaybackCommandPlay).success, "Could not start named playback");
  advance_native_output(800);
  auto named = plain;
  named.name = copied.name;
  named.key = copied.key;
  auto invalid = serialize_song_configuration(named);
  const std::string key_field = "\"key\": \"D♭ major\"";
  const auto position = invalid.find(key_field);
  require(position != std::string::npos, "Fixture has no key field");
  invalid.replace(position, key_field.size(), "\"key\": null");
  const auto bad_file = folder.path / "Invalid.plsong";
  std::ofstream(bad_file) << invalid;
  require(open(session.get(), {bad_file}).status == PSLoadStatusFailed,
          "Invalid metadata was accepted or requested stem relinking");
  const auto unchanged = inspect(session.get());
  const auto state = playback(session.get(), PSPlaybackCommandInspect).state;
  require(unchanged.name == copied.name && unchanged.key == copied.key && unchanged.volumes == copied.volumes &&
              state.status == PSPlaybackStatusPlaying && state.position_seconds == 0.1,
          "Failed metadata loading changed current metadata, mixer settings, or playback");
  const auto stems = open(session.get(), {folder.path});
  require(stems.status == PSLoadStatusLoaded && !stems.name && !stems.key &&
              copied.name == "  Supplied Name Ω  " && copied.key == "D♭ major",
          "Stem-only loading inherited labels or invalidated copied callback text");
  for (const auto version : {1U, 2U, 3U}) {
    auto legacy = plain;
    legacy.schema_version = version;
    save_song_configuration(file, legacy);
    const auto restored = open(session.get(), {file});
    require(restored.status == PSLoadStatusLoaded && !restored.name && !restored.key,
            "Native loading inferred labels for an older configuration");
  }
}

void timing() {
  TempFolder folder;
  write_pcm_wav(folder.path / "Piano.wav", 8000, 1, 16, 8000);
  Transport original(prepare_stems(folder.path));
  SongConfigurationCapture capture(original, folder.path);
  const auto plain = capture.capture();
  auto timed = plain;
  timed.timing.tempo_map = std::vector<TempoPoint>{{0, 120, TempoInterpolation::linear}, {1, 90}};
  timed.timing.time_signatures = std::vector<TimeSignaturePoint>{{0, 4, 4}, {1, 7, 8}};
  timed.timing.sections = std::vector<SongSection>{{"section-7", "Verse", 0, 0.5}, {"section-2", "Verse", 0.5, 1}};
  const auto file = folder.path / "Saved.plsong";
  auto session = backend();
  for (unsigned selection = 0; selection < 8; ++selection) {
    auto partial = timed;
    if (!(selection & 1)) partial.timing.tempo_map.reset();
    if (!(selection & 2)) partial.timing.time_signatures.reset();
    if (!(selection & 4)) partial.timing.sections.reset();
    save_song_configuration(file, partial);
    const auto result = open(session.get(), {file});
    require(result.status == PSLoadStatusLoaded && result.stopped && result.error.empty() &&
        result.tempos == ((selection & 1) ? 2U : 0U) && result.meters == ((selection & 2) ? 2U : 0U) &&
        result.sections == ((selection & 4) ? 2U : 0U), "Saved optional timing was lost or inherited from the previous song");
    require(result.grid_available == ((selection & 3) == 3), "Native grid invented missing timing or depended on sections");
    if (selection & 4) {
      require(result.section_values[0].id == "section-7" && result.section_values[1].id == "section-2" &&
              result.section_values[0].name == "Verse" && result.section_values[1].name == "Verse" &&
              result.section_values[0].start_seconds == 0 && result.section_values[0].end_seconds == 0.5 &&
              result.section_values[1].start_seconds == 0.5 && result.section_values[1].end_seconds == 1,
              "Section identities, repeated names, order, or playback-relative boundaries changed");
    } else require(result.section_values.empty(), "Absent sections were invented");
  }
  auto invalid = serialize_song_configuration(timed);
  const auto interpolation = invalid.find("\"linear\"");
  require(interpolation != std::string::npos, "Test song has no tempo ramp");
  invalid.replace(interpolation, std::string_view("\"linear\"").size(), "\"unsupported\"");
  const auto bad_file = folder.path / "Invalid.plsong";
  std::ofstream(bad_file) << invalid;
  require(playback(session.get(), PSPlaybackCommandPlay).success, "Could not start timed playback");
  advance_native_output(800);
  require(open(session.get(), {bad_file}).status == PSLoadStatusFailed,
      "Invalid timing was accepted or requested stem relinking");
  const auto unchanged = inspect(session.get());
  const auto state = playback(session.get(), PSPlaybackCommandInspect).state;
  require(unchanged.tempos == 2 && unchanged.meters == 2 && unchanged.sections == 2 &&
      state.status == PSPlaybackStatusPlaying && state.position_seconds == 0.1,
      "Failed timing restoration changed the current song or playback");
  const auto stems = open(session.get(), {folder.path});
  require(stems.status == PSLoadStatusLoaded && stems.tempos == 0 && stems.meters == 0 && stems.sections == 0,
      "A stem-only song inherited saved timing");
  auto legacy = plain;
  legacy.schema_version = 1;
  save_song_configuration(file, legacy);
  const auto old = open(session.get(), {file});
  require(old.status == PSLoadStatusLoaded && old.stopped && old.tempos == 0 && old.meters == 0 && old.sections == 0,
      "An existing configuration without timing was rejected or given invented metadata");
}

void artwork() {
  TempFolder folder;
  write_pcm_wav(folder.path / "Bass.wav", 8000, 1, 16, 8000);
  const auto cover_file = folder.path / "Album.png";
  const auto cover = make_song_artwork(cover_file, 32, 16);
  Transport original(prepare_stems(folder.path));
  original.set_track_volume(0, 0.25);
  original.set_master_volume(0.375);
  SongConfigurationCapture capture(original, folder.path, {}, cover);
  const auto saved = capture.capture();
  const auto file = folder.path / "Saved.plsong";
  save_song_configuration(file, saved);
  fs::remove(cover_file);
  auto session = backend();
  const auto loaded = open(session.get(), {file});
  require(loaded.status == PSLoadStatusLoaded && loaded.stopped && loaded.artwork == cover.png &&
      loaded.width == 32 && loaded.height == 16 && loaded.volumes.front() == 0.25 && loaded.master_volume == 0.375,
      "Saved artwork depended on its source image or changed mixer settings");
  require(inspect(session.get()).artwork == cover.png, "Inspection lost saved artwork");
  require(playback(session.get(), PSPlaybackCommandPlay).success, "Could not start saved playback");
  advance_native_output(2000);
  auto invalid = serialize_song_configuration(saved);
  const auto format = invalid.find("\"format\": \"png\"");
  require(format != std::string::npos, "Fixture has no artwork format");
  invalid.replace(format, std::string_view("\"format\": \"png\"").size(), "\"format\": \"jpeg\"");
  const auto bad_file = folder.path / "Invalid.plsong";
  std::ofstream(bad_file) << invalid;
  require(open(session.get(), {bad_file}).status == PSLoadStatusFailed,
      "Invalid embedded artwork was accepted or requested relinking");
  const auto current = inspect(session.get());
  const auto state = playback(session.get(), PSPlaybackCommandInspect).state;
  require(current.artwork == cover.png && current.width == 32 && current.height == 16 &&
      current.volumes == loaded.volumes && current.master_volume == loaded.master_volume &&
      state.status == PSPlaybackStatusPlaying && state.position_seconds == 0.25,
      "Failed artwork loading changed the current song, cover, settings, or position");
  auto plain = saved;
  plain.artwork.reset();
  const auto plain_file = folder.path / "Plain.plsong";
  save_song_configuration(plain_file, plain);
  const auto no_artwork = open(session.get(), {plain_file});
  require(no_artwork.status == PSLoadStatusLoaded && no_artwork.artwork.empty() &&
      no_artwork.width == 0 && no_artwork.height == 0, "A saved song inherited the previous cover");
  (void)open(session.get(), {file});
  const auto stems = open(session.get(), {folder.path});
  require(stems.status == PSLoadStatusLoaded && stems.artwork.empty() && stems.width == 0 && stems.height == 0,
      "A stem-only song inherited saved artwork");
}

struct RelinkFixture {
  TempFolder root;
  fs::path original = root.path / "Original";
  fs::path replacement = root.path / "Replacement stems Ω";
  fs::path file = root.path / "Saved Song.plsong";
  SongConfiguration saved;

  RelinkFixture() {
    fs::create_directory(original);
    write_pcm_wav(original / "Bass.wav", 8000, 1, 16, 80000);
    write_pcm_wav(original / "Piano.wav", 8000, 2, 16, 80000);
    write_pcm_wav(original / "Guide.wav", 8000, 1, 16, 80000);
    Transport transport(prepare_stems(original));
    transport.set_track_volume(0, 0.25);
    transport.set_track_muted(0, true);
    transport.set_track_solo(0, true);
    transport.set_tracks_soli(std::vector<TrackId>{2}, true);
    transport.set_master_volume(0.375);
    transport.set_master_muted(true);
    SongConfigurationCapture capture(transport, original);
    saved = capture.capture();
    saved.name = "Relinked Song Ω";
    saved.key = "F♯ minor";
    const auto cover = root.path / "Album.png";
    saved.artwork = make_song_artwork(cover, 32, 16);
    fs::remove(cover);
    saved.timing.tempo_map = std::vector<TempoPoint>{{0, 120, TempoInterpolation::linear}, {16, 90}};
    saved.timing.time_signatures = std::vector<TimeSignaturePoint>{{0, 4, 4}, {16, 7, 8}};
    saved.timing.sections = std::vector<SongSection>{{"section-7", "Verse", 0.125, 5}, {"section-2", "Verse", 5, 10}};
    std::reverse(saved.tracks.begin(), saved.tracks.end());
    save_song_configuration(file, saved);
  }

  void move_sources() {
    fs::rename(original, replacement);
    fs::rename(replacement / "Bass.wav", replacement / "Apple.wav");
    fs::rename(replacement / "Piano.wav", replacement / "Zebra.wav");
    fs::rename(replacement / "Guide.wav", replacement / "MD Cues.wav");
  }

  void unchanged_file() const {
    require(serialize_song_configuration(read_song_configuration(file)) == serialize_song_configuration(saved),
        "Relinking wrote new locations or mixer settings to disk");
  }
};

void relinking() {
  RelinkFixture fixture;
  auto session = backend();
  const auto initial = open(session.get(), {fixture.file});
  require(playback(session.get(), PSPlaybackCommandPlay).success, "Could not start the previous song");
  advance_native_output(8000);
  fixture.move_sources();
  const auto result = relink(session.get(), fixture.file, fixture.replacement);
  require(result.status == PSLoadStatusLoaded && result.error.empty() && result.stopped &&
      result.thread == initial.thread && result.thread != std::this_thread::get_id(),
      "Relinking failed or did not complete on the owning worker");
  require(result.source == fs::canonical(fixture.file).string() && result.sample_rate == 8000 &&
      result.duration == 10 && result.names == std::vector<std::string>({"Zebra", "MD Cues", "Apple"}),
      "Relinking lost source identity, timing, or saved track order");
  require(result.volumes == initial.volumes && result.muted == initial.muted && result.solo == initial.solo &&
      result.master_volume == initial.master_volume && result.master_muted == initial.master_muted,
      "Relinking changed restored mixer settings");
  require(result.tempos == 2 && result.meters == 2 && result.sections == 2,
      "Relinking lost saved timing or sections");
  require(result.name == fixture.saved.name && result.key == fixture.saved.key &&
              initial.name == result.name && initial.key == result.key,
      "Relinking replaced supplied labels with replacement folder or file names");
  require(result.artwork == fixture.saved.artwork->png && result.width == 32 && result.height == 16,
      "Relinking lost saved artwork or depended on the original cover");
  const auto state = playback(session.get(), PSPlaybackCommandInspect).state;
  require(state.status == PSPlaybackStatusStopped && state.position_seconds == 0,
      "Relinking did not reset playback to the beginning");
  silent(signals(session.get()), 3);
  fixture.unchanged_file();
  const auto summary = inspect(session.get());
  require(summary.names == result.names && summary.name == result.name && summary.key == result.key,
      "Inspection lost the relinked sources or metadata");
  require(volume(session.get(), 0.625, 0).success && master_mute(session.get(), false).success &&
      playback(session.get(), PSPlaybackCommandPlay).success, "Relinked playback could not be controlled");
  require(signals(session.get(), 400).value.frames == 400, "Relinked readers could not render");
  fixture.unchanged_file();

  auto empty = backend();
  require(relink(empty.get(), fixture.file, fixture.replacement).status == PSLoadStatusLoaded,
      "Relinking required an already loaded song");
}

void relink_failures() {
  RelinkFixture fixture;
  auto session = backend();
  const auto before = open(session.get(), {fixture.file});
  require(playback(session.get(), PSPlaybackCommandPlay).success, "Could not start playback");
  advance_native_output(8000);
  fixture.move_sources();
  const auto invalid = fixture.root.path / "Invalid.plsong";
  std::ofstream(invalid) << "not json";
  const auto mismatch = fixture.root.path / "Mismatch";
  fs::create_directory(mismatch);
  write_pcm_wav(mismatch / "Bass.wav", 8000, 1, 16, 40000);
  write_pcm_wav(mismatch / "Piano.wav", 8000, 2, 16, 40000);
  write_pcm_wav(mismatch / "Guide.wav", 8000, 1, 16, 40000);
  for (const auto &[file, folder] : std::vector<std::pair<fs::path, fs::path>>{
      {fixture.file, mismatch}, {fixture.file, fixture.root.path / "Missing"},
      {invalid, fixture.replacement}, {fixture.root.path / "Missing.plsong", fixture.replacement}}) {
    const auto failed = relink(session.get(), file, folder);
    require(failed.status == PSLoadStatusFailed && !failed.error.empty(), "Invalid replacements were accepted");
    const auto current = inspect(session.get());
    const auto state = playback(session.get(), PSPlaybackCommandInspect).state;
    require(current.source == before.source && current.names == before.names &&
        current.name == before.name && current.key == before.key &&
        current.volumes == before.volumes && current.muted == before.muted && current.solo == before.solo &&
        current.master_volume == before.master_volume && current.master_muted == before.master_muted &&
        current.tempos == before.tempos && current.meters == before.meters && current.sections == before.sections &&
        current.artwork == before.artwork && current.width == before.width && current.height == before.height &&
        state.status == PSPlaybackStatusPlaying && state.position_seconds == 1,
        "Failed relinking changed the current song or playback");
    fixture.unchanged_file();
  }
  require(relink(session.get(), fixture.file, fixture.replacement).status == PSLoadStatusLoaded,
      "Failure left request admission blocked");
}

void write_set(const fs::path &file, bool invalid_locator = false) {
  std::ofstream output(file);
  output <<
      "<Ableton><LiveSet><Tracks><AudioTrack><DeviceChain><MainSequencer><Sample>"
      "<ArrangerAutomation><Events><AudioClip><CurrentStart Value=\"0\"/>"
      "<CurrentEnd Value=\"1\"/><IsWarped Value=\"false\"/>"
      "<Loop><LoopStart Value=\"0\"/><StartRelative Value=\"0\"/>"
      "<LoopEnd Value=\"1\"/><LoopOn Value=\"false\"/></Loop>"
      "<SampleRef><FileRef><RelativePathType Value=\"3\"/>"
      "<RelativePath Value=\"Bass.wav\"/></FileRef></SampleRef>"
      "</AudioClip></Events></ArrangerAutomation></Sample></MainSequencer></DeviceChain>"
      "</AudioTrack></Tracks><MasterTrack><MasterChain><Mixer>"
      "<Tempo><Manual Value=\"120\"/></Tempo><TimeSignature><Manual Value=\"201\"/>"
      "</TimeSignature></Mixer></MasterChain></MasterTrack>";
  if (invalid_locator)
    output << "<Locators><Locators><Locator><Time Value=\"invalid\"/></Locator></Locators></Locators>";
  output << "</LiveSet></Ableton>";
}

void projects() {
  TempFolder folder;
  write_pcm_wav(folder.path / "Bass.wav", 8000, 1, 16, 8000);
  const auto set = folder.path / "First.als";
  write_set(set);
  write_artwork(folder.path / "Album.png", 32, 16);
  auto session = backend();
  const auto project = open(session.get(), {folder.path});
  require(project.status == PSLoadStatusLoaded && project.tempos == 1 && project.meters == 1 &&
      !project.artwork.empty() && project.width == 32 && project.height == 16 && project.stopped,
      "Project lost timing or artwork");
  write_set(folder.path / "Second.ALS");
  const auto ambiguous = open(session.get(), {folder.path});
  require(ambiguous.status == PSLoadStatusSelectionRequired && ambiguous.candidates.size() == 2,
      "Multiple sets did not require selection");
  require(inspect(session.get()).artwork == project.artwork, "Selection request discarded the current song");
  require(open(session.get(), {folder.path}, &set).status == PSLoadStatusLoaded, "Explicit choice failed");
  const auto outside = folder.path.parent_path() / "Outside.als";
  require(open(session.get(), {folder.path}, &outside).status == PSLoadStatusFailed, "Outside choice accepted");
  fs::remove(folder.path / "Album.png");
  require(inspect(session.get()).artwork == project.artwork, "Artwork depended on the source file");
  const auto direct = open(session.get(), {set});
  require(direct.status == PSLoadStatusLoaded && direct.tempos == 1 && direct.artwork.empty(),
      "Direct set import failed or inherited artwork");
  std::ofstream(folder.path / "Album.png") << "invalid";
  require(open(session.get(), {folder.path}, &set).status == PSLoadStatusLoaded,
      "Invalid optional artwork prevented importing");
}

struct EntrySummary {
  uint64_t id;
  std::string source;
  std::optional<std::string> name, key;
  std::optional<double> tempo;
  std::vector<uint8_t> artwork;
};

struct SetSnapshot {
  bool success;
  std::string error;
  std::vector<EntrySummary> entries;
  uint64_t active;
  std::optional<Snapshot> song;
  PSPlaybackState playback;
  std::thread::id thread;

  explicit SetSnapshot(const PSSetResult &result)
      : success(result.success), error(result.error ? result.error : ""), active(result.active_entry_id),
        playback(result.playback), thread(std::this_thread::get_id()) {
    for (size_t i = 0; i < result.entry_count; ++i) {
      const auto &entry = result.entries[i];
      EntrySummary value{entry.id, entry.source, {}, {}, {}, {}};
      if (entry.name) value.name = entry.name;
      if (entry.key) value.key = entry.key;
      if (entry.has_initial_tempo) value.tempo = entry.initial_tempo;
      if (entry.artwork_size) value.artwork.assign(entry.artwork_png, entry.artwork_png + entry.artwork_size);
      entries.push_back(std::move(value));
    }
    if (result.song) {
      PSLoadResult loaded{};
      loaded.status = PSLoadStatusLoaded;
      loaded.song = result.song;
      song.emplace(loaded);
    }
  }
};

struct SetCompletion {
  std::promise<SetSnapshot> promise;
  static void receive(void *context, const PSSetResult *result) {
    std::unique_ptr<SetCompletion> completion(static_cast<SetCompletion *>(context));
    try { completion->promise.set_value(SetSnapshot(*result)); }
    catch (...) { completion->promise.set_exception(std::current_exception()); }
  }
};

SetSnapshot set_request(PSBackend *backend, PSSetCommand command = PSSetCommandInspect,
                        uint64_t id = 0, size_t position = 0) {
  auto completion = std::make_unique<SetCompletion>();
  auto future = completion->promise.get_future();
  require(ps_backend_set_request(backend, command, id, position, SetCompletion::receive, completion.get()),
          "Set request was not accepted");
  completion.release();
  require(future.wait_for(10s) == std::future_status::ready, "Set request did not finish");
  return future.get();
}

void set_entries() {
  auto session = backend();
  const auto empty = set_request(session.get());
  require(empty.success && empty.entries.empty() && !empty.active && !empty.song && !empty.playback.has_song,
          "An empty native set invented entries or an active song");
  TempFolder first_folder, second_folder;
  for (const auto &folder : {first_folder.path, second_folder.path})
    write_pcm_wav(folder / "Stem.wav", 8000, 1, 16, 80000);
  const auto first = open(session.get(), {second_folder.path / "Stem.wav", first_folder.path / "Stem.wav"});
  require(first.status == PSLoadStatusLoaded && first.entry_id, "An audio selection has no entry identity");
  const auto selected = set_request(session.get());
  require(selected.success && selected.entries.size() == 1 && selected.active == first.entry_id &&
              selected.song && selected.song->names.size() == 2 && !selected.entries[0].name &&
              !selected.entries[0].key && !selected.entries[0].tempo && selected.entries[0].artwork.empty(),
          "Selected sources lost tracks or invented optional metadata");
  Transport original(prepare_stems(first_folder.path));
  SongConfigurationCapture capture(original, first_folder.path);
  auto configuration = capture.capture();
  configuration.name = "  Song Ω  ";
  configuration.key = "D♭ major";
  configuration.timing.tempo_map = {{0, 120, TempoInterpolation::linear}, {8, 90}};
  configuration.timing.time_signatures = {{0, 4, 4}};
  configuration.timing.sections = {{"verse-1", "Verse", 0, 10}};
  configuration.artwork = make_song_artwork(first_folder.path / "Album.png", 32, 16);
  const auto file = first_folder.path / "Song.plsong";
  save_song_configuration(file, configuration);
  const auto saved = open(session.get(), {file});
  const auto repeated = open(session.get(), {file});
  const auto entries = set_request(session.get());
  require(saved.status == PSLoadStatusLoaded && repeated.status == PSLoadStatusLoaded &&
              first.entry_id != saved.entry_id && saved.entry_id != repeated.entry_id && entries.success &&
              entries.entries.size() == 3 && entries.entries[0].id == first.entry_id &&
              entries.entries[1].id == saved.entry_id && entries.entries[2].id == repeated.entry_id &&
              entries.active == repeated.entry_id && entries.song->entry_id == repeated.entry_id &&
              entries.entries[1].name == configuration.name && entries.entries[1].key == configuration.key &&
              entries.entries[1].tempo == 120 && entries.entries[1].artwork == configuration.artwork->png &&
              entries.song->tempos == 2 && entries.song->meters == 1 && entries.song->sections == 1 &&
              entries.thread == first.thread && entries.thread != std::this_thread::get_id(),
          "The native set lost order, distinct identities, metadata, or worker ownership");
  write_pcm_wav(first_folder.path / "Extra.wav", 8000, 1, 16, 8000);
  require(open(session.get(), {file}).status == PSLoadStatusRelinkRequired &&
              set_request(session.get()).entries.size() == 3,
          "Opening a saved song stopped enforcing complete-folder verification");
  fs::remove(first_folder.path / "Extra.wav");
  fs::remove(first_folder.path / "Album.png");
  fs::remove(file);
  require(set_request(session.get(), PSSetCommandActivate, saved.entry_id).success &&
              set_request(session.get()).entries[1].artwork == configuration.artwork->png,
          "Activation reread a saved document or depended on the original artwork file");
}

void set_sources() {
  auto session = backend();
  TempFolder project, replacement;
  write_pcm_wav(project.path / "Bass.wav", 8000, 1, 16, 8000);
  const auto live_set = project.path / "First.als";
  write_set(live_set);
  write_artwork(project.path / "Album.png", 32, 16);
  const auto imported = open(session.get(), {project.path});
  require(imported.status == PSLoadStatusLoaded, "Could not import project into a set");
  write_set(project.path / "Second.als");
  require(open(session.get(), {project.path}).status == PSLoadStatusSelectionRequired &&
              set_request(session.get()).entries.size() == 1,
          "A project selection request left an orphan set entry");
  std::ofstream(project.path / "Album.png") << "invalid";
  write_set(live_set, true);
  const auto warning = open(session.get(), {project.path}, &live_set);
  require(warning.status == PSLoadStatusLoaded && !warning.warnings.empty() &&
              inspect(session.get()).warnings == warning.warnings,
          "Opening or inspecting an imported entry lost its warnings");
  const auto direct = open(session.get(), {live_set});
  require(direct.status == PSLoadStatusLoaded, "Could not import a direct Live Set into a set");
  const auto state = set_request(session.get());
  require(state.entries.size() == 3 && state.entries[0].tempo == 120 &&
              state.entries[0].artwork == imported.artwork && state.entries[1].artwork.empty() &&
              state.entries[2].artwork.empty(), "Imported entries inherited artwork or lost initial tempo");
  const auto selected = set_request(session.get(), PSSetCommandActivate, imported.entry_id);
  require(selected.success && selected.song->tempos == 1 && selected.song->meters == 1 &&
              selected.song->artwork == imported.artwork,
          "Switching back to an imported entry lost its timing or owned artwork");
  require(set_request(session.get(), PSSetCommandActivate, warning.entry_id).success &&
              inspect(session.get()).warnings == warning.warnings,
          "Switching back to an imported entry lost its warnings");
  Transport original(prepare_stems(project.path));
  SongConfigurationCapture capture(original, project.path);
  const auto file = replacement.path / "Saved.plsong";
  save_song_configuration(file, capture.capture());
  fs::copy_file(project.path / "Bass.wav", replacement.path / "Renamed.wav");
  fs::remove(project.path / "Bass.wav");
  const auto restored = relink(session.get(), file, replacement.path);
  const auto entries = set_request(session.get());
  require(restored.status == PSLoadStatusLoaded && restored.entry_id != imported.entry_id &&
              entries.entries.size() == 4 && entries.active == restored.entry_id &&
              entries.entries.back().source == fs::canonical(file).string() &&
              entries.song->names[0] == "Renamed" && entries.song->stopped,
          "Relinking did not append an independent entry with its replacement sources");
}

void set_switching() {
  auto session = backend();
  TempFolder folder;
  write_pcm_wav(folder.path / "Bass.wav", 8000, 1, 16, 80000);
  const auto first = open(session.get(), {folder.path});
  require(volume(session.get(), 0.25, 0).success && volume(session.get(), 0.375).success &&
              mixer(session.get(), PSTrackMixerCommandMute, 0, true).success &&
              mixer(session.get(), PSTrackMixerCommandSolo, 0, true).success && master_mute(session.get(), true).success,
          "Could not edit first entry");
  const auto second = open(session.get(), {folder.path});
  require(second.volumes[0] == 1 && !second.muted[0] && !second.solo[0] && second.master_volume == 1 && !second.master_muted,
          "Repeated songs shared mixer settings");
  require(volume(session.get(), 0.5, 0).success && volume(session.get(), 0.75).success,
          "Could not edit second entry");
  const auto third = open(session.get(), {folder.path});
  const auto restored = set_request(session.get(), PSSetCommandActivate, first.entry_id);
  require(restored.success && restored.active == first.entry_id && restored.song && restored.song->stopped &&
              restored.song->volumes[0] == 0.25 && restored.song->muted[0] && restored.song->solo[0] &&
              restored.song->master_volume == 0.375 && restored.song->master_muted,
          "Activation did not restore the selected occurrence's mixer settings stopped at zero");
  require(playback(session.get(), PSPlaybackCommandPlay).success, "Could not play set entry");
  advance_native_output(8000);
  const auto moved = set_request(session.get(), PSSetCommandMove, first.entry_id, 2);
  require(moved.success && moved.entries[0].id == second.entry_id && moved.entries[1].id == third.entry_id &&
              moved.entries[2].id == first.entry_id && moved.active == first.entry_id &&
              moved.playback.status == PSPlaybackStatusPlaying && moved.playback.position_seconds == 1,
          "Moving the active entry changed playback or returned the wrong final order");
  const auto reselected = set_request(session.get(), PSSetCommandActivate, first.entry_id);
  require(reselected.success && reselected.playback.status == PSPlaybackStatusPlaying &&
              reselected.playback.position_seconds == 1, "Reselecting the active entry restarted playback");
  const auto removed = set_request(session.get(), PSSetCommandRemove, third.entry_id);
  require(removed.success && removed.entries.size() == 2 && removed.active == first.entry_id &&
              removed.playback.status == PSPlaybackStatusPlaying && removed.playback.position_seconds == 1,
          "Removing an inactive entry interrupted playback");
  require(!set_request(session.get(), PSSetCommandRemove, first.entry_id).success,
          "Playing active entry could be removed");
  require(playback(session.get(), PSPlaybackCommandPause).success &&
              !set_request(session.get(), PSSetCommandRemove, first.entry_id).success,
          "Paused active entry could be removed");
  require(playback(session.get(), PSPlaybackCommandStop).success, "Could not stop active entry");
  const auto cleared = set_request(session.get(), PSSetCommandRemove, first.entry_id);
  require(cleared.success && cleared.entries.size() == 1 && cleared.entries[0].id == second.entry_id &&
              !cleared.active && !cleared.song && !cleared.playback.has_song &&
              inspect(session.get()).status == PSLoadStatusEmpty,
          "Removing the stopped active entry selected a replacement or kept playback");
  const auto last = set_request(session.get(), PSSetCommandActivate, second.entry_id);
  require(last.success && last.song->volumes[0] == 0.5 && last.song->master_volume == 0.75 && !last.song->master_muted,
          "Another occurrence lost its independent settings");
  fs::remove(folder.path / "Bass.wav");
  require(set_request(session.get(), PSSetCommandActivate, second.entry_id).success,
          "Reselecting active audio reopened missing source files");
}

void set_failures() {
  auto session = backend();
  TempFolder first_folder, second_folder;
  for (const auto &folder : {first_folder.path, second_folder.path})
    write_pcm_wav(folder / "Bass.wav", 8000, 1, 16, 80000);
  const auto first = open(session.get(), {first_folder.path});
  const auto second = open(session.get(), {second_folder.path});
  require(volume(session.get(), 0.25, 0).success && playback(session.get(), PSPlaybackCommandPlay).success,
          "Could not edit active entry");
  advance_native_output(8000);
  const auto unchanged = [&] {
    const auto state = set_request(session.get());
    require(state.success && state.active == second.entry_id && state.entries.size() == 2 &&
                state.entries[0].id == first.entry_id && state.entries[1].id == second.entry_id &&
                state.song->volumes[0] == 0.25 && state.playback.status == PSPlaybackStatusPlaying &&
                state.playback.position_seconds == 1,
            "A failed set operation changed entries, active settings, position, or playback");
  };
  for (const auto command : {PSSetCommandActivate, PSSetCommandMove, PSSetCommandRemove}) {
    require(!set_request(session.get(), command, 0).success, "An unknown entry ID was accepted");
    unchanged();
  }
  require(!set_request(session.get(), PSSetCommandMove, first.entry_id, 2).success,
          "An invalid destination position was accepted");
  unchanged();
  fail_next_native_output();
  require(!set_request(session.get(), PSSetCommandActivate, first.entry_id).success,
          "Activation ignored an output failure");
  unchanged();
  fail_next_native_output();
  require(open(session.get(), {first_folder.path}).status == PSLoadStatusFailed,
          "Opening ignored an output failure");
  unchanged();
  fs::remove(first_folder.path / "Bass.wav");
  require(!set_request(session.get(), PSSetCommandActivate, first.entry_id).success,
          "An unavailable entry activated successfully");
  unchanged();
  const auto next = open(session.get(), {second_folder.path});
  require(next.status == PSLoadStatusLoaded && next.entry_id == second.entry_id + 1,
          "A failed open left an orphan entry or consumed an entry identity");
}

void admission() {
  auto session = backend();
  Completion unused;
  require(!ps_backend_set_request(nullptr, PSSetCommandInspect, 0, 0, SetCompletion::receive, nullptr) &&
              !ps_backend_set_request(session.get(), PSSetCommandInspect, 0, 0, nullptr, nullptr),
          "Invalid set API arguments were accepted");
  require(!ps_backend_playback(nullptr, PSPlaybackCommandInspect, PlaybackCompletion::receive, nullptr) &&
      !ps_backend_playback(session.get(), PSPlaybackCommandInspect, nullptr, nullptr),
      "Invalid playback API request was accepted");
  const char *empty = "";
  require(!ps_backend_open(session.get(), &empty, 1, nullptr, Completion::receive, &unused) &&
      !ps_backend_open(session.get(), &empty, 257, nullptr, Completion::receive, &unused) &&
      !ps_backend_inspect(nullptr, Completion::receive, &unused) &&
      !ps_backend_inspect(session.get(), nullptr, nullptr), "Invalid API request was accepted");
  require(!ps_backend_relink(nullptr, "song.plsong", "stems", Completion::receive, &unused) &&
      !ps_backend_relink(session.get(), nullptr, "stems", Completion::receive, &unused) &&
      !ps_backend_relink(session.get(), "", "stems", Completion::receive, &unused) &&
      !ps_backend_relink(session.get(), "song.plsong", nullptr, Completion::receive, &unused) &&
      !ps_backend_relink(session.get(), "song.plsong", "", Completion::receive, &unused) &&
      !ps_backend_relink(session.get(), "song.plsong", "stems", nullptr, &unused),
      "Invalid relink API arguments were accepted");
  struct Gate {
    std::promise<void> entered;
    std::shared_future<void> release;
  };
  std::promise<void> release;
  Gate gate{{}, release.get_future().share()};
  auto entered = gate.entered.get_future();
  require(ps_backend_inspect(session.get(), [](void *context, const PSLoadResult *) {
    auto &gate = *static_cast<Gate *>(context);
    gate.entered.set_value();
    gate.release.wait_for(10s);
  }, &gate), "Gate request failed");
  require(entered.wait_for(10s) == std::future_status::ready, "Worker did not reach the gate");
  TempFolder folder;
  write_pcm_wav(folder.path / "Bass.wav", 8000, 1, 16, 8000);
  auto queued = std::make_unique<Completion>();
  auto future = queued->promise.get_future();
  bool accepted;
  {
    const auto source = folder.path.string();
    const char *path = source.c_str();
    accepted = ps_backend_open(session.get(), &path, 1, nullptr, Completion::receive, queued.get());
  }
  if (accepted) queued.release();
  const bool relink_overlap = ps_backend_relink(session.get(), "saved.plsong", "stems",
      Completion::receive, &unused);
  const bool overlapped = ps_backend_inspect(session.get(), Completion::receive, &unused);
  const bool playback_overlap = ps_backend_playback(session.get(), PSPlaybackCommandPlay,
      PlaybackCompletion::receive, nullptr);
  const auto ignore_volume = [](void *, const PSVolumeResult *) {};
  const bool track_overlap = ps_backend_set_track_volume(session.get(), 0, 0.5, ignore_volume, nullptr);
  const bool master_overlap = ps_backend_set_master_volume(session.get(), 0.5, ignore_volume, nullptr);
  const auto ignore_mixer = [](void *, const PSTrackMixerResult *) {};
  const bool mixer_overlap = ps_backend_set_track_mixer(session.get(), PSTrackMixerCommandMute,
      0, true, ignore_mixer, nullptr);
  const auto ignore_master_mute = [](void *, const PSMasterMuteResult *) {};
  const bool master_mute_overlap = ps_backend_set_master_muted(session.get(), true, ignore_master_mute, nullptr);
  const auto ignore_signal = [](void *, const PSSignalResult *) {};
  const auto ignore_set = [](void *, const PSSetResult *) {};
  const bool set_overlap = ps_backend_set_request(session.get(), PSSetCommandInspect, 0, 0, ignore_set, nullptr);
  const bool signal_overlap = ps_backend_signal_levels(session.get(), ignore_signal, nullptr);
  release.set_value();
  require(!set_overlap, "Set request overlapped a queued loading request");
  require(!relink_overlap, "Relinking overlapped a queued loading request");
  require(!signal_overlap, "Signals overlapped a queued loading request");
  require(!master_mute_overlap, "Master mute overlapped a queued loading request");
  require(!mixer_overlap, "Mixer request overlapped a queued loading request");
  require(!track_overlap && !master_overlap, "Volume overlapped a queued loading request");
  require(!playback_overlap, "Playback overlapped a queued loading request");
  require(accepted && !overlapped, "Overlapping request was not rejected");
  const auto copied = Completion::wait(std::move(future));
  require(copied.status == PSLoadStatusLoaded && copied.names.front() == "Bass",
      "Queued request did not own its input paths");
}

struct WaveformReply {
  PSWaveformStatus status;
  uint64_t entry_id;
  double sample_rate, peak;
  bool from_cache;
  int64_t frames, frames_per_bucket;
  std::vector<PSWaveformBucket> buckets;
  std::string error;
  std::thread::id thread;

  explicit WaveformReply(const PSWaveformResult &result)
      : status(result.status), entry_id(result.entry_id), sample_rate(result.sample_rate),
        peak(result.peak), from_cache(result.from_cache), frames(result.total_frames), frames_per_bucket(result.frames_per_bucket),
        error(result.error ? result.error : ""), thread(std::this_thread::get_id()) {
    for (size_t i = 0; i < result.bucket_count; ++i) buckets.push_back(result.buckets[i]);
  }
};

struct WaveformCompletion {
  std::promise<WaveformReply> promise;
  std::shared_future<void> release;
  static void receive(void *context, const PSWaveformResult *result) {
    std::unique_ptr<WaveformCompletion> completion(static_cast<WaveformCompletion *>(context));
    try { completion->promise.set_value(WaveformReply(*result)); }
    catch (...) { completion->promise.set_exception(std::current_exception()); }
    if (completion->release.valid()) completion->release.wait();
  }
};

struct ReleaseWaveformCallback {
  std::promise<void> promise;
  bool released = false;
  void release() {
    if (!released) { released = true; promise.set_value(); }
  }
  ~ReleaseWaveformCallback() { release(); }
};

std::pair<uint64_t, std::future<WaveformReply>> start_waveform(
    PSBackend *backend, uint64_t entry, std::shared_future<void> release = {}) {
  auto completion = std::make_unique<WaveformCompletion>();
  completion->release = std::move(release);
  auto result = completion->promise.get_future();
  const auto id = ps_backend_waveform(backend, entry, WaveformCompletion::receive, completion.get());
  require(id != 0, "Waveform request was not accepted");
  completion.release();
  return {id, std::move(result)};
}

WaveformReply wait_waveform(std::future<WaveformReply> future) {
  require(future.wait_for(10s) == std::future_status::ready, "Waveform request did not complete");
  return future.get();
}

WaveformReply waveform(PSBackend *backend, uint64_t entry) {
  auto request = start_waveform(backend, entry);
  return wait_waveform(std::move(request.second));
}

void waveform_data(const fs::path &fixtures) {
  for (const auto &name : {"tone.m4a", "tone-alac.m4a"}) {
    auto session = backend();
    const auto song = open(session.get(), {fixtures / name});
    const auto result = waveform(session.get(), song.entry_id);
    require(result.status == PSWaveformStatusReady && result.entry_id == song.entry_id &&
            result.sample_rate == song.sample_rate && result.frames / result.sample_rate == song.duration &&
            result.peak > 0.2 && !result.buckets.empty(), "Compressed waveform lost source audio or entry identity");
  }
  TempFolder folder;
  write_pcm_wav(folder.path / "Piano.wav", 48000, 1, 16, 48001);
  auto session = backend();
  const auto song = open(session.get(), {folder.path});
  const auto original = waveform(session.get(), song.entry_id);
  require(original.status == PSWaveformStatusReady && original.frames == 48001 &&
          original.frames_per_bucket == 256 && original.peak == 0.25, "Waveform summary does not match its source");
  require(volume(session.get(), 0, 0).success && volume(session.get(), 0).success &&
          mixer(session.get(), PSTrackMixerCommandMute, 0, true).success,
          "Could not silence the source for waveform testing");
  require(playback(session.get(), PSPlaybackCommandPlay).success, "Could not start waveform test playback");
  advance_native_output(1000);
  const auto before = playback(session.get(), PSPlaybackCommandInspect);
  const auto silent = waveform(session.get(), song.entry_id);
  const auto after = playback(session.get(), PSPlaybackCommandInspect);
  require(silent.peak == original.peak && silent.buckets.size() == original.buckets.size(),
          "Mixer settings changed the source waveform");
  for (size_t i = 0; i < silent.buckets.size(); ++i)
    require(silent.buckets[i].minimum == original.buckets[i].minimum &&
            silent.buckets[i].maximum == original.buckets[i].maximum, "Waveform changed after muting playback");
  require(after.state.status == PSPlaybackStatusPlaying && after.state.position_seconds == before.state.position_seconds,
          "Waveform preparation changed playback state or source position");
  require(silent.thread != after.thread && silent.thread != std::this_thread::get_id(),
          "Waveform preparation occupied the control or caller thread");
}

void waveform_failures() {
  auto session = backend();
  require(ps_backend_waveform(nullptr, 1, WaveformCompletion::receive, nullptr) == 0 &&
          ps_backend_waveform(session.get(), 0, WaveformCompletion::receive, nullptr) == 0 &&
          ps_backend_waveform(session.get(), 1, nullptr, nullptr) == 0, "Invalid waveform admission succeeded");
  require(waveform(session.get(), 1).status == PSWaveformStatusFailed, "Empty backend invented a waveform");
  TempFolder folder;
  const auto source = folder.path / "Piano.wav";
  write_pcm_wav(source, 48000, 1, 16, 48000);
  const auto first = open(session.get(), {source});
  const auto second = open(session.get(), {source});
  require(waveform(session.get(), first.entry_id).status == PSWaveformStatusFailed,
          "An inactive entry was treated as the active waveform source");
  fs::remove(source);
  const auto failed = waveform(session.get(), second.entry_id);
  require(failed.status == PSWaveformStatusFailed && failed.buckets.empty() && !failed.error.empty(),
          "A missing waveform source returned partial or successful data");
  const auto current = inspect(session.get());
  require(current.entry_id == second.entry_id && current.stopped && current.volumes == second.volumes,
          "A failed waveform request changed the current song");
}

void waveform_concurrent() {
  TempFolder folder;
  write_pcm_wav(folder.path / "Piano.wav", 48000, 1, 16, 48000);
  auto session = backend();
  ReleaseWaveformCallback release;
  const auto first = open(session.get(), {folder.path});
  auto held = start_waveform(session.get(), first.entry_id, release.promise.get_future().share());
  require(wait_waveform(std::move(held.second)).status == PSWaveformStatusReady, "Could not hold the waveform callback");
  require(volume(session.get(), 0.5, 0).success && playback(session.get(), PSPlaybackCommandPlay).success,
          "A waveform callback blocked control requests");
  const auto second = open(session.get(), {folder.path});
  require(second.entry_id != first.entry_id && second.stopped, "A waveform callback blocked song switching");
  auto queued = start_waveform(session.get(), second.entry_id);
  auto rejected = std::make_unique<WaveformCompletion>();
  const auto excess = ps_backend_waveform(session.get(), second.entry_id, WaveformCompletion::receive, rejected.get());
  if (excess != 0) rejected.release();
  require(excess == 0, "Multiple pending waveform requests were accepted");
  ps_backend_cancel_waveform(session.get(), held.first);
  release.release();
  const auto result = wait_waveform(std::move(queued.second));
  require(result.status == PSWaveformStatusReady && result.entry_id == second.entry_id,
          "An old cancellation affected the next request or results lost their entry ID");
}

void waveform_cancellation(bool switch_song) {
  TempFolder folder;
  write_pcm_wav(folder.path / "Piano.wav", 48000, 1, 16, 48000);
  auto session = backend();
  ReleaseWaveformCallback release;
  const auto first = open(session.get(), {folder.path});
  auto held = start_waveform(session.get(), first.entry_id, release.promise.get_future().share());
  (void)wait_waveform(std::move(held.second));
  auto queued = start_waveform(session.get(), first.entry_id);
  auto active = first.entry_id;
  if (switch_song) active = open(session.get(), {folder.path}).entry_id;
  else ps_backend_cancel_waveform(session.get(), queued.first);
  release.release();
  const auto result = wait_waveform(std::move(queued.second));
  require(result.status == PSWaveformStatusCancelled && result.entry_id == first.entry_id &&
          result.buckets.empty() && result.error.empty(), "Cancellation published stale or partial waveform data");
  require(waveform(session.get(), active).status == PSWaveformStatusReady, "Cancellation left waveform admission blocked");
}

void waveform_cache_reuse() {
  TempFolder folder;
  auto session = backend();
  std::vector<uint64_t> entries;
  for (unsigned i = 0; i < 6; ++i) {
    const auto path = folder.path / ("Stem" + std::to_string(i) + ".wav");
    write_pcm_wav(path, 48000, 1, 16, 48000);
    const auto entry = open(session.get(), {path});
    entries.push_back(entry.entry_id);
    const auto initial = waveform(session.get(), entry.entry_id);
    require(initial.status == PSWaveformStatusReady && !initial.from_cache, "A new source was not scanned");
  }
  for (const auto id : entries) {
    require(set_request(session.get(), PSSetCommandActivate, id).success, "Could not reactivate a cached entry");
    const auto cached = waveform(session.get(), id);
    require(cached.status == PSWaveformStatusReady && cached.from_cache && cached.entry_id == id && cached.peak == 0.25,
            "Switching evicted or recalculated an unchanged set entry's waveform");
  }
  const auto active = entries.back();
  require(volume(session.get(), 0, 0).success && volume(session.get(), 0).success &&
          mixer(session.get(), PSTrackMixerCommandMute, 0, true).success &&
          mixer(session.get(), PSTrackMixerCommandSolo, 0, true).success,
          "Could not change cached song's mixer");
  require(waveform(session.get(), active).from_cache, "Mixer controls invalidated source waveform data");
  const auto duplicate = open(session.get(), {folder.path / "Stem5.wav"});
  const auto reused = waveform(session.get(), duplicate.entry_id);
  require(reused.status == PSWaveformStatusReady && reused.from_cache && reused.entry_id == duplicate.entry_id &&
          duplicate.entry_id != active && duplicate.volumes[0] == 1,
          "Repeated sources did not share a waveform or lost their independent entry identity and settings");
}

void waveform_cache_sources() {
  TempFolder folder;
  const auto path = folder.path / "Piano.wav";
  write_pcm_wav(path, 48000, 1, 16, 48000);
  auto session = backend();
  const auto song = open(session.get(), {path});
  require(!waveform(session.get(), song.entry_id).from_cache, "Initial waveform did not scan");
  const auto modified = fs::last_write_time(path);
  {
    std::fstream audio(path, std::ios::binary | std::ios::in | std::ios::out);
    audio.seekp(44);
    audio.put('\0');
    audio.put('\x60');
    require(bool(audio), "Could not change waveform fixture");
  }
  fs::last_write_time(path, modified);
  const auto changed = waveform(session.get(), song.entry_id);
  require(changed.status == PSWaveformStatusReady && !changed.from_cache && changed.peak == 0.75,
          "Same-size edits with restored modification times reused stale waveform data");
  require(waveform(session.get(), song.entry_id).from_cache, "Freshly scanned source was not retained");
  const auto replacement = folder.path / "replacement.wav";
  write_pcm_wav(replacement, 48000, 1, 16, 48000);
  fs::last_write_time(replacement, modified);
  fs::rename(replacement, path);
  const auto replaced = waveform(session.get(), song.entry_id);
  require(replaced.status == PSWaveformStatusReady && !replaced.from_cache && replaced.peak == 0.25,
          "Source replacement reused an older file's waveform");
  fs::remove(path);
  require(waveform(session.get(), song.entry_id).status == PSWaveformStatusFailed,
          "A cache hit concealed a missing source");
  write_pcm_wav(path, 48000, 1, 16, 48000);
  const auto restored = waveform(session.get(), song.entry_id);
  require(restored.status == PSWaveformStatusReady && !restored.from_cache,
          "A failed source verification was retained as a successful cached result");
  write_pcm_wav(path, 48000, 1, 16, 96000);
  require(waveform(session.get(), song.entry_id).status == PSWaveformStatusFailed,
          "Cache validation accepted changed source attributes");
  const auto longer = open(session.get(), {path});
  const auto updated = waveform(session.get(), longer.entry_id);
  require(updated.status == PSWaveformStatusReady && !updated.from_cache && updated.frames == 96000,
          "Updated source metadata reused the earlier source timeline");
}

void waveform_cache_lifetime() {
  TempFolder folder;
  const auto first_path = folder.path / "First.wav";
  const auto other_path = folder.path / "Other.wav";
  write_pcm_wav(first_path, 48000, 1, 16, 48000);
  write_pcm_wav(other_path, 48000, 1, 16, 48000);
  auto session = backend();
  const auto first = open(session.get(), {first_path});
  (void)waveform(session.get(), first.entry_id);
  const auto other = open(session.get(), {other_path});
  (void)waveform(session.get(), other.entry_id);
  require(set_request(session.get(), PSSetCommandRemove, first.entry_id).success, "Could not remove inactive cached entry");
  const auto reopened = open(session.get(), {first_path});
  require(!waveform(session.get(), reopened.entry_id).from_cache, "Removing the last source owner retained its waveform");
  const auto duplicate = open(session.get(), {first_path});
  require(waveform(session.get(), duplicate.entry_id).from_cache, "Duplicate entry did not share its source overview");
  require(set_request(session.get(), PSSetCommandRemove, reopened.entry_id).success,
          "Could not remove one shared waveform owner");
  require(waveform(session.get(), duplicate.entry_id).from_cache, "Removing one entry discarded another entry's waveform");
  require(set_request(session.get(), PSSetCommandRemove, duplicate.entry_id).success,
          "Could not remove the stopped active waveform owner");
  const auto fresh = open(session.get(), {first_path});
  require(!waveform(session.get(), fresh.entry_id).from_cache, "Removed sources leaked into later cache lookups");
  require(set_request(session.get(), PSSetCommandActivate, other.entry_id).success &&
          waveform(session.get(), other.entry_id).from_cache, "Unrelated removal discarded a retained song's waveform");
}

void waveform_cache_cancellation() {
  TempFolder folder;
  const auto first_path = folder.path / "First.wav";
  const auto second_path = folder.path / "Second.wav";
  write_pcm_wav(first_path, 48000, 1, 16, 48000);
  write_pcm_wav(second_path, 48000, 1, 16, 48000);
  auto session = backend();
  ReleaseWaveformCallback release;
  const auto first = open(session.get(), {first_path});
  auto held = start_waveform(session.get(), first.entry_id, release.promise.get_future().share());
  (void)wait_waveform(std::move(held.second));
  const auto second = open(session.get(), {second_path});
  auto queued = start_waveform(session.get(), second.entry_id);
  ps_backend_cancel_waveform(session.get(), queued.first);
  release.release();
  require(wait_waveform(std::move(queued.second)).status == PSWaveformStatusCancelled,
          "A cancelled cache miss published a waveform");
  const auto retried = waveform(session.get(), second.entry_id);
  require(retried.status == PSWaveformStatusReady && !retried.from_cache,
          "A cancelled scan was published into the cache");
}

void waveform_shutdown() {
  TempFolder folder;
  write_pcm_wav(folder.path / "Piano.wav", 48000, 1, 16, 48000);
  auto session = backend();
  const auto song = open(session.get(), {folder.path});
  auto request = start_waveform(session.get(), song.entry_id);
  session.reset();
  const auto result = wait_waveform(std::move(request.second));
  require(result.status == PSWaveformStatusReady || result.status == PSWaveformStatusCancelled,
          "Shutdown abandoned accepted waveform work");
}

} // namespace

int main(int argc, char **argv) {
  try {
    require(argc == 3, "Choose a test case and fixture folder");
    const std::string name = argv[1];
    if (name == "collections") collections(argv[2]);
    else if (name == "configuration") configuration();
    else if (name == "metadata") metadata();
    else if (name == "timing") timing();
    else if (name == "artwork") artwork();
    else if (name == "relinking") relinking();
    else if (name == "relink_failures") relink_failures();
    else if (name == "projects") projects();
    else if (name == "set_entries") set_entries();
    else if (name == "set_sources") set_sources();
    else if (name == "set_switching") set_switching();
    else if (name == "set_failures") set_failures();
    else if (name == "admission") admission();
    else if (name == "playback") playback_controls();
    else if (name == "volumes") volumes();
    else if (name == "volume_failures") volume_failures();
    else if (name == "track_mixer") track_mixer();
    else if (name == "track_mixer_failures") track_mixer_failures();
    else if (name == "master_mute") master_mute_controls();
    else if (name == "signals") signal_readings();
    else if (name == "waveform") waveform_data(argv[2]);
    else if (name == "waveform_failures") waveform_failures();
    else if (name == "waveform_concurrent") waveform_concurrent();
    else if (name == "waveform_cancel") waveform_cancellation(false);
    else if (name == "waveform_switch_cancel") waveform_cancellation(true);
    else if (name == "waveform_shutdown") waveform_shutdown();
    else if (name == "waveform_cache_reuse") waveform_cache_reuse();
    else if (name == "waveform_cache_sources") waveform_cache_sources();
    else if (name == "waveform_cache_lifetime") waveform_cache_lifetime();
    else if (name == "waveform_cache_cancellation") waveform_cache_cancellation();
    else throw std::invalid_argument("Unknown backend test case");
  } catch (const std::exception &error) {
    std::cerr << error.what() << '\n';
    return 1;
  }
}
