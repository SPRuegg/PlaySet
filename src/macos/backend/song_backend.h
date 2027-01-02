#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct PSBackend PSBackend;
typedef struct PSTimingGrid PSTimingGrid;

enum { PS_TIMING_GRID_MAX_TICKS = 2048 };

typedef struct PSTimingTick {
  double seconds;
  bool measure;
} PSTimingTick;

typedef enum PSLoadStatus {
  PSLoadStatusLoaded,
  PSLoadStatusSelectionRequired,
  PSLoadStatusFailed,
  PSLoadStatusEmpty,
  PSLoadStatusRelinkRequired
} PSLoadStatus;

typedef struct PSTrackInfo {
  size_t id;
  const char *name;
  double volume;
  bool muted;
  bool solo;
} PSTrackInfo;

typedef struct PSSectionInfo {
  const char *id;
  const char *name;
  double start_seconds;
  double end_seconds;
} PSSectionInfo;

typedef struct PSSongInfo {
  const char *source;
  const PSTrackInfo *tracks;
  size_t track_count;
  double sample_rate;
  double duration_seconds;
  double master_volume;
  bool master_muted;
  bool stopped;
  const uint8_t *artwork_png;
  size_t artwork_size;
  uint32_t artwork_width;
  uint32_t artwork_height;
  size_t tempo_point_count;
  size_t time_signature_count;
  size_t section_count;
  // Supplied song metadata; null when absent. Copy text during the callback.
  const char *name;
  const char *key;
  uint64_t entry_id;
  const PSSectionInfo *sections;
  const PSTimingGrid *timing_grid;
} PSSongInfo;

typedef struct PSLoadResult {
  PSLoadStatus status;
  const PSSongInfo *song;
  const char *error;
  const char *const *candidates;
  size_t candidate_count;
  const char *const *warnings;
  size_t warning_count;
} PSLoadResult;

typedef enum PSPlaybackStatus {
  PSPlaybackStatusStopped,
  PSPlaybackStatusPlaying,
  PSPlaybackStatusPaused,
  PSPlaybackStatusEnded
} PSPlaybackStatus;

typedef enum PSPlaybackCommand {
  PSPlaybackCommandInspect,
  PSPlaybackCommandPlay,
  PSPlaybackCommandPause,
  PSPlaybackCommandStop
} PSPlaybackCommand;

typedef struct PSPlaybackState {
  bool has_song;
  PSPlaybackStatus status;
  double position_seconds;
  double duration_seconds;
} PSPlaybackState;

typedef struct PSPlaybackResult {
  bool success;
  PSPlaybackState state;
  const char *error;
} PSPlaybackResult;

typedef struct PSSetEntryInfo {
  uint64_t id;
  const char *source;
  const char *name;
  const char *key;
  bool has_initial_tempo;
  double initial_tempo;
  const uint8_t *artwork_png;
  size_t artwork_size;
  uint32_t artwork_width;
  uint32_t artwork_height;
} PSSetEntryInfo;

typedef enum PSSetCommand {
  PSSetCommandInspect,
  PSSetCommandActivate,
  PSSetCommandMove,
  PSSetCommandRemove
} PSSetCommand;

typedef struct PSSetResult {
  bool success;
  const PSSetEntryInfo *entries;
  size_t entry_count;
  uint64_t active_entry_id; // Zero when no entry is active.
  const PSSongInfo *song;
  PSPlaybackState playback;
  const char *error;
} PSSetResult;

typedef struct PSVolumeResult {
  bool success;
  double volume;
  const char *error;
} PSVolumeResult;

typedef enum PSTrackMixerCommand {
  PSTrackMixerCommandMute,
  PSTrackMixerCommandSolo,
  PSTrackMixerCommandSoli
} PSTrackMixerCommand;

typedef struct PSTrackMixerState {
  size_t id;
  bool muted;
  bool solo;
} PSTrackMixerState;

typedef struct PSTrackMixerResult {
  bool success;
  const PSTrackMixerState *tracks;
  size_t track_count;
  const char *error;
} PSTrackMixerResult;

typedef struct PSMasterMuteResult {
  bool success;
  bool muted;
  const char *error;
} PSMasterMuteResult;

typedef struct PSSignalLevel {
  double peak;
  double rms;
} PSSignalLevel;

typedef struct PSTrackSignalLevels {
  size_t id;
  PSSignalLevel pre_fader[2];
  PSSignalLevel post_fader[2];
} PSTrackSignalLevels;

typedef struct PSSignalResult {
  bool success;
  PSPlaybackState state;
  const PSTrackSignalLevels *tracks;
  size_t track_count;
  PSSignalLevel output[2];
  uint64_t frames;
  uint64_t generation;
  int64_t first_frame;
  int64_t end_frame;
  uint64_t clipped_samples;
  uint64_t total_clipped_samples;
  const char *error;
} PSSignalResult;

typedef enum PSWaveformStatus {
  PSWaveformStatusReady,
  PSWaveformStatusCancelled,
  PSWaveformStatusFailed
} PSWaveformStatus;

typedef struct PSWaveformBucket {
  double minimum;
  double maximum;
} PSWaveformBucket;

typedef struct PSWaveformResult {
  PSWaveformStatus status;
  uint64_t entry_id;
  double sample_rate;
  int64_t total_frames;
  int64_t frames_per_bucket;
  const PSWaveformBucket *buckets;
  size_t bucket_count;
  double peak;
  const char *error;
  bool from_cache;
} PSWaveformResult;

typedef void (*PSWaveformCompletion)(void *context, const PSWaveformResult *result);

// Results and their pointers are read-only and valid only during the callback.
// Callbacks run on their request's worker. Copy what you need before returning;
// dispatch UI work to the main thread and never destroy the backend here.
// Callbacks must not throw. Keep context alive until the callback returns.
typedef void (*PSLoadCompletion)(void *context, const PSLoadResult *result);
typedef void (*PSSetCompletion)(void *context, const PSSetResult *result);
typedef void (*PSPlaybackCompletion)(void *context, const PSPlaybackResult *result);
typedef void (*PSVolumeCompletion)(void *context, const PSVolumeResult *result);
typedef void (*PSTrackMixerCompletion)(void *context, const PSTrackMixerResult *result);
typedef void (*PSMasterMuteCompletion)(void *context, const PSMasterMuteResult *result);
typedef void (*PSSignalCompletion)(void *context, const PSSignalResult *result);

PSBackend *ps_backend_create(void);
// Waits for accepted work and releases playback on its owning worker thread.
void ps_backend_destroy(PSBackend *backend);

// Copies paths before returning. Accepts one source or a collection of audio
// files. selected_set applies only to a project folder and may be NULL.
// Returns false for invalid API arguments, shutdown, or an overlapping request.
bool ps_backend_open(PSBackend *backend, const char *const *paths, size_t count,
                     const char *selected_set, PSLoadCompletion completion, void *context);
bool ps_backend_inspect(PSBackend *backend, PSLoadCompletion completion, void *context);

// Open and Relink append and activate independent entries. Set requests return
// the resulting order and active song. Move uses a zero-based final position.
// An active entry must be stopped before removal. Selecting it again is a no-op.
// Uses the same admission, worker, and callback lifetime rules as Open.
bool ps_backend_set_request(PSBackend *backend, PSSetCommand command, uint64_t entry_id,
                            size_t position, PSSetCompletion completion, void *context);

// Verifies a saved song against a replacement folder and adopts it stopped at zero.
// Keeps updated locations in memory without writing the saved file. Failures keep
// the current song. Uses the same copied-path, admission, and callback rules as Open.
bool ps_backend_relink(PSBackend *backend, const char *file, const char *replacement_folder,
                       PSLoadCompletion completion, void *context);

// Uses the same worker and callback lifetime rules as loading. Inspect returns
// only playback state, without copying tracks or artwork. Commands require a song.
bool ps_backend_playback(PSBackend *backend, PSPlaybackCommand command,
                         PSPlaybackCompletion completion, void *context);

// Volume requests use the same worker and admission rules as playback requests.
// Accepted requests report invalid track IDs or levels through the callback.
// Levels range from 0 (silence) through 1 (original volume).
bool ps_backend_set_track_volume(PSBackend *backend, size_t track_id, double volume,
                                 PSVolumeCompletion completion, void *context);
bool ps_backend_set_master_volume(PSBackend *backend, double volume,
                                  PSVolumeCompletion completion, void *context);

// Solo is exclusive; Soli adds or removes a track from the current selection.
// Success returns all track flags, since exclusive Solo can change other tracks.
// Uses the same worker, admission, and callback lifetime rules as volume requests.
bool ps_backend_set_track_mixer(PSBackend *backend, PSTrackMixerCommand command,
                                size_t track_id, bool enabled,
                                PSTrackMixerCompletion completion, void *context);

// Silences the combined output without changing master volume or track settings.
// Uses the same worker, admission, and callback lifetime rules as volume requests.
bool ps_backend_set_master_muted(PSBackend *backend, bool muted,
                                 PSMasterMuteCompletion completion, void *context);

// Copies existing measurements on the owning worker; does not render or wait for audio.
// Stereo arrays use left, right order and linear amplitudes. Inactive playback is silent.
// Uses the same admission and callback lifetime rules as the other requests.
bool ps_backend_signal_levels(PSBackend *backend, PSSignalCompletion completion, void *context);

// Separate worker and admission slot; does not occupy the playback command worker.
// Returns a nonzero request ID when accepted, or zero without calling back.
// Results belong to the requested active entry; discard them if your entry changes.
// The callback runs once on the waveform worker, with the same pointer lifetime
// and shutdown restrictions as other callbacks. Changing entries cancels the scan.
// Completed overviews remain cached for their set entries, with source checks
// before reuse. Removing an entry releases its ownership of cached data.
uint64_t ps_backend_waveform(PSBackend *backend, uint64_t entry_id,
                             PSWaveformCompletion completion, void *context);
// Safe before or after completion; only cancels this particular request ID.
void ps_backend_cancel_waveform(PSBackend *backend, uint64_t request_id);

// Copy during the song callback to retain this immutable snapshot independently.
// A missing tempo or time-signature map supplies no grid. Copy may return null.
PSTimingGrid *ps_timing_grid_copy(const PSTimingGrid *grid);
void ps_timing_grid_destroy(PSTimingGrid *grid);
// Pure, thread-safe timing math; no file access, locks, or allocation on success.
// Fills at most PS_TIMING_GRID_MAX_TICKS entries, within the song's duration.
// Invalid arguments return zero. Dense ranges stop at capacity; queries also stop
// if successive ticks can no longer be represented distinctly.
size_t ps_timing_grid_ticks(const PSTimingGrid *grid, double from_seconds, double to_seconds,
                            PSTimingTick *output, size_t capacity);

#ifdef __cplusplus
}
#endif
