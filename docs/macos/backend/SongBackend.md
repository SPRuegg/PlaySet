# SongBackend

The native song backend gives Swift a small C interface to the existing C++ loaders and shared song set. You can open a song without running file access, fingerprint verification, or playback preparation on the UI thread.

## Creating a backend

Declared in `src/macos/backend/song_backend.h`:

```cpp
PSBackend *backend = ps_backend_create();
```

The backend starts a control worker with an empty set and no loaded song, plus a separate worker for waveform preparation. If it cannot be created, you receive a null pointer. Keep the backend alive while you use its song and while requests are outstanding.

The worker owns playback throughout its lifetime. Opening, inspecting, controlling, replacing, and releasing a transport all happen on that same thread. Audio rendering still uses the playback backend's own buffering and output implementation.

## Opening a song

Pass a list of UTF-8 paths to `ps_backend_open()`. You can supply:

- One `.plsong` file to verify its sources and restore its mixer settings, available timing, and embedded artwork.
- One `.als` file to import its referenced stems and timing.
- One project folder to discover its Live Set and available artwork.
- One stem folder to load its direct audio files.
- One or more individually selected audio files, preserving their supplied order.

The existing loaders enforce format, sample rate, channel, frame count, and track-count requirements. Audio collections must use WAV throughout or M4A throughout. A directory containing direct `.als` candidates is treated as a project; a directory without them is treated as a stem folder.

Paths are copied before the function returns, so you can release your input strings afterward. The function returns `true` when it accepts the request. It returns `false` for invalid API arguments, an overlapping request, shutdown, or a failure to copy or enqueue the request. A rejected request does not invoke your callback.

An accepted request invokes your completion callback exactly once on the worker. The result distinguishes a loaded song, a required selection, a need to relink saved stems, and a loading failure. Each successful Open adds a separate set entry and activates it stopped at position zero, with no call to Play. Existing entries stay in their order, including earlier occurrences of the same song. A failed load or a request for another selection adds no entry.

## Relinking a saved song

If a valid saved configuration cannot verify its stem folder or files, Open returns `PSLoadStatusRelinkRequired` with an explanation. In Swift, you receive `.relinkRequired`. You can ask for a replacement folder and retry using the same saved song file. Missing folders, renamed or missing files, invalid audio, and fingerprint mismatches use this result. An invalid song document or output setup failure remains an ordinary failure, since selecting another stem folder would not resolve it.

Use `ps_backend_relink()` with a `.plsong` file and a replacement stem folder when the original folder has moved or is unavailable. You can make this request before loading any song, or use it while another entry is already loaded:

```cpp
ps_backend_relink(backend, saved_file, replacement_folder, completion, context);
```

The backend copies both paths before returning and checks the replacement on its owning worker. Musical tracks are matched by their fingerprints, so filenames can change. Matching filenames help distinguish duplicate stems; unresolved assignments are rejected. Click and Guide are identified separately and must contain valid replacement audio. See [Song configuration relinking](../../songs/relinking/SongConfigurationRelink.md) for the full matching rules.

You receive the same `PSLoadResult` as Open. Success gives you the renamed tracks in their saved order, with their restored volume, mute, solo, and master settings. Playback starts stopped at the beginning, and the source in the summary remains the saved song file. The backend adds and activates a new set entry with the updated configuration, including the persistent IDs and replacement locations. Earlier entries stay in the set with their own settings.

A failed request leaves your current set, song, and settings unchanged. Playback can continue while the replacement is checked; a successful request adopts the saved settings and stops at the beginning. Finish any pending mixer changes before replacing a song so they cannot reach the replacement.

Relinking does not write to the saved file. The updated locations stay in the backend's in-memory configuration. Opening the file again still uses its on-disk locations until you explicitly save an updated configuration.

Relink shares Open's admission and callback rules: a rejected request returns `false` without a callback, and an accepted request calls back exactly once. Copy the summary and any error text before returning from the callback.

In Swift, call `await backend.relink(savedFile, replacementFolder: folder)`. You receive `.loaded` with a copied song summary or `.failed` with an explanation. The adapter waits its turn alongside loading, transport, mixer, and signal requests, without blocking the main thread.

## Choosing a Live Set

When a project contains several `.als` files, you receive `PSLoadStatusSelectionRequired` and the candidate paths. Copy those paths, ask for a choice, and repeat the open request with that choice in `selected_set`. You may use the chosen filename or its absolute path.

The project is inspected again before importing, and the selected set must still belong to its direct candidates. Supplying a choice alongside several source paths, or alongside a file rather than a folder, fails.

## Reading the result

`PSLoadResult` and every pointer reachable from it are valid only during the callback. Copy any strings, arrays, or PNG bytes you want to keep. Do not retain the result pointer or free its fields.

The song summary includes its set entry ID, source, ordered tracks and their settings, duration, sample rate, master settings, stopped state, optional song name and key, optional PNG artwork, timing counts, and available sections. When both tempo and time-signature maps are present, you can also query beat and measure timestamps through its [timing grid](SongTimingGrid.md). Warnings are returned separately from errors. The set retains imported tempo maps, time-signature changes, sections, artwork, and any restored configuration with the appropriate entry.

Each entry in `sections` supplies its ID, name, start, and end in playback-relative seconds. Use the supplied order and keep repeated names as separate sections. `section_count` is zero when there are no sections; you do not need to create a replacement section for a stem-only song. Swift's `LoadedSong.sections` owns copied section values, including their text, so you can keep them after the callback returns.

`PSSongInfo.name` and `PSSongInfo.key` contain the supplied configuration values, or null when absent. Copy their UTF-8 text during the callback, just like the other strings. The source path remains separate; opening or relinking does not substitute a filename or replacement folder name for the saved label. Stem collections and imports without supplied labels report both values as absent.

In Swift, `LoadedSong.configuredName` and `LoadedSong.key` are independent optional strings copied from the native summary. You can keep them after the callback finishes. `LoadedSong.name` is a display convenience: it uses the configured name when one exists, otherwise it keeps the existing source filename or folder fallback. That fallback does not become stored metadata, and a missing key stays missing.

Use `ps_backend_inspect()` when you need another summary of the current song. It uses the same callback rules and returns `PSLoadStatusEmpty` when no entry is active, including after you remove the active entry.

Your callback must return without throwing. Copy its result and dispatch UI updates to the main thread. Do not destroy the backend from a callback, because destruction waits for that worker to finish. Your callback context must remain alive until the callback returns.

In Swift, use a `nonisolated` callback for this worker entry point. A closure inherited from `MainActor` cannot run directly on the backend thread; copy the result first, then send those copied values to your main-actor state.

## Managing set entries

Use `ps_backend_set_request()` to inspect or change the set. Each successful result gives you the resulting order, the active entry ID, the active song summary when one exists, and its playback state. With an empty set, you receive an empty list and no active song. An active ID of zero means that no entry is selected; real entry IDs are nonzero.

Choose the command you need:

| Command | What you can do |
| --- | --- |
| `PSSetCommandInspect` | Read the current order and active song without changing them. |
| `PSSetCommandActivate` | Switch to an entry using its ID. |
| `PSSetCommandMove` | Move an entry to a zero-based final position. |
| `PSSetCommandRemove` | Remove an entry from the in-memory set. |

For example, this moves an entry to the beginning:

```cpp
ps_backend_set_request(backend, PSSetCommandMove, entry_id, 0, completion, context);
```

Each list entry includes its identity and source, along with any supplied name, key, initial tempo, and artwork. The source is the file or folder you opened; for an explicit audio selection, the display source is the first file's parent folder. The shared set separately keeps every selected file's full path and order, including selections across different folders.

Missing labels, covers, and tempo stay absent. `has_initial_tempo` tells you whether `initial_tempo` is available; you do not need to invent a BPM for a stem-only song. The song summary's `entry_id` matches the active list entry. Repeated songs have separate entry IDs even when their sources and metadata match.

Activating an entry retains the outgoing track and master settings, then restores the selected entry's own settings stopped at the beginning. Timing, sections, and artwork follow that entry too. Selecting the already active entry leaves its state, position, and live settings alone. Moving an entry changes its position in the order without interrupting playback.

You can remove an inactive entry while another song plays. To remove the active entry, first Stop it; Pause or natural completion is not enough. Removing the stopped active entry releases playback and leaves no active song, even when other entries remain. It does not select a replacement or delete any source files.

Unknown IDs, positions outside the order, unavailable sources, and failed preparation return `success = false` with an explanation. Your set and current playback stay unchanged. On failure, keep your existing displayed state rather than applying the empty fields of the failure result.

These requests use the same worker, admission, and callback lifetime rules as loading. Copy every string, list, summary, and artwork buffer you want to keep before your callback returns. Finish mixer requests intended for one entry before activating another, so an earlier numeric track ID cannot reach the new song.

In Swift, use `await backend.setEntries()`, `activateEntry(id)`, `moveEntry(id, to: position)`, or `removeEntry(id)`. Each returns `.updated(SetSnapshot)` or `.failed(message)` and waits its turn alongside other backend requests. `SetSnapshot` owns its copied summaries and optional active `LoadedSong`, so you can keep it after the callback. `SetEntrySummary.name` uses a supplied name when available and otherwise the source filename or folder name. That display fallback does not become stored metadata.

## Controlling playback

Use `ps_backend_playback()` with Play, Pause, or Stop after opening a song. Play starts from your current position, Pause keeps that position while silencing playback, and Stop returns you to the beginning. Playing again after the song ends starts it from the beginning.

Each command runs on the same worker that owns the song. You receive a `PSPlaybackResult` when it finishes, so you do not need to block the UI while playback starts or stops. Without a loaded song, these commands return a failure with an explanation.

To check playback without changing it, use `PSPlaybackCommandInspect`. Its result tells you whether a song is loaded, whether playback is stopped, playing, paused, or ended, and the current position and duration in seconds. This small result leaves tracks and artwork out, so you can request it regularly without copying a whole song summary. Inspection also notices when playback reaches the end.

Playback requests share the loading API's admission rules: only one request can be pending or executing. Wait for each callback before submitting the next request. A rejected request returns `false` without calling your callback. An accepted request calls it exactly once, including when playback fails. Copy the result and any error text before returning, just as you do for a loading result.

## Adjusting volume

Use `ps_backend_set_track_volume()` with a track ID to change one track, or `ps_backend_set_master_volume()` to change the combined output. Both accept levels from `0` for silence through `1` for the original volume. Setting `1` also resets a fader to its original level.

These requests run on the song's owning worker, just like transport commands. You can adjust levels while playback is playing, paused, or stopped. They use the transport's existing smoothing and resume behavior, and leave mute, solo, position, and other tracks unchanged.

An accepted request returns a `PSVolumeResult` through your callback. A successful result includes the applied level. Without a loaded song, or with an unknown track ID, a non-finite level, or a level outside the supported range, you receive an error and the settings stay unchanged. Copy any error text before returning from the callback.

Volume requests share the same single-request admission rule as loading and playback. Wait for a request to complete before submitting the next one. Before replacing a song, finish any volume requests intended for it so those changes cannot reach the replacement instead. You can use `ps_backend_inspect()` to read the current track and master settings afterward.

## Muting and soloing tracks

Use `ps_backend_set_track_mixer()` with a track ID, a command, and the state you want to apply:

- `PSTrackMixerCommandMute` silences the track when enabled, without changing its volume.
- `PSTrackMixerCommandSolo` makes the track the only solo selection when enabled.
- `PSTrackMixerCommandSoli` adds the track to your solo selection when enabled, keeping the other selections.

Set `enabled` to `false` to remove a mute or solo selection. Removing one solo selection leaves the others in place. When you remove the last selection, the other unmuted tracks can be heard again. A track you explicitly mute stays silent even when you solo it.

A successful callback gives you a `PSTrackMixerResult` containing every track's ID, mute state, and solo state. Use the whole list to refresh your displayed flags, because exclusive Solo can clear another track's selection. Copy the list and any error text before returning from the callback.

You can make these changes while playing, paused, or stopped. They use the existing playback smoothing without changing track volumes, master settings, or your playback position. Opening a saved song restores its mute and solo selections in the song summary.

These requests share the same worker and admission rules as loading, volume, and transport commands. Without a loaded song or with an unknown track ID, an accepted request reports a failure and leaves the settings unchanged. An invalid command, missing callback, or unavailable backend rejects the request without calling back.

In Swift, `SongBackend.setTrackMixer()` accepts `.mute`, `.solo`, or `.soli` and returns copied track flags or a failure message. It waits its turn alongside the other backend requests, so callers do not need to manage native request admission themselves. Finish any pending changes before replacing a song, so an earlier track ID cannot affect the replacement.

## Muting the master output

Use `ps_backend_set_master_muted()` to mute or unmute the combined output. Pass `true` to silence it, or `false` to hear the current mix again. Master mute leaves your master volume, track volumes, and track mute and solo selections unchanged.

You can still adjust those settings while the master is muted. Unmuting uses the settings you have now, including any changes you made while muted. You can mute and unmute while playing, paused, or stopped, using the existing smoothing and resume behavior without moving the playback position.

An accepted request calls you back with a `PSMasterMuteResult`. On success, `muted` gives you the applied state. Without a loaded song, you receive a failure message. Copy any error text before returning from the callback.

Master mute uses the same worker, callback lifetime, and single-request admission rules as the other controls. Finish pending changes before replacing the song. The song summary includes `master_muted`, including the state restored when you open a saved song.

In Swift, call `SongBackend.setMasterMuted()`. It waits alongside the other requests and returns the applied state or a failure message, so you can update your displayed state after the backend applies the change.

## Reading signal levels

Use `ps_backend_signal_levels()` to read the loaded song's existing audio measurements. You receive playback state and signal readings in one callback, without copying track names, artwork, or the whole song summary. An empty backend returns a successful result with no tracks and no active signal.

Each track entry carries its ID, pre-fader readings, and post-fader readings. The two entries in each stereo array are left, then right. Each channel has a peak and RMS value expressed as linear amplitude: `0` is silence, and values can exceed `1`.

Pre-fader readings show the source before track volume, mute, solo, or mixing. You can still measure that activity with the fader at zero, the track muted, or another track soloed. Post-fader readings follow the actual smoothed track adjustment. Output readings follow master volume and mute, and are measured before limiting, so an overload remains visible in the reported amplitude.

`frames`, `first_frame`, and `end_frame` describe the measured source-frame window. `generation` changes when playback invalidates earlier readings, such as when resuming or stopping. Repeated inspection can return the same window; reading it does not render more audio or advance playback. Paused, stopped, and ended playback return zero current levels and no measured frames.

You receive two clipping counts. `clipped_samples` belongs to the returned measurement window. `total_clipped_samples` is the running count for the loaded transport, so comparing successive totals lets you notice brief clipping even if you missed its window. That total can include samples newer than the returned window. It persists through Pause, Stop, and replay, and starts over when another song loads. A nonzero total is history, not an indication that inactive playback has a signal.

Like the other requests, signal inspection runs on the owning worker and calls back once when accepted. It reads measurements already published by playback; it does not ask the audio thread to wait, allocate memory, or render on demand. The worker copies the active track entries into the reply. Copy those entries and any error text before returning from your callback, since their pointers are only valid during that callback.

In Swift, `SongBackend.signalLevels()` waits its turn with the other backend requests and returns owned `SignalReadings` values or a failure message. Await each refresh before requesting the next one, so a slow load or transport operation does not accumulate inspection requests. Discard readings requested for an earlier song when you replace it.

## Preparing a waveform

Use [Song waveform requests](SongWaveform.md) to prepare the active entry's source waveform. Swift's `load()`, `relink()`, and `activateEntry()` prepare or reuse the overview before returning, and include its result in `LoadedSong.waveform`. The song remains usable if waveform preparation fails. You can also call `await backend.waveform(entryID: song.entryID)` explicitly when you need a refresh.

Decoding runs on its own worker and uses independent readers. It does not occupy playback's command queue, apply mixer settings, or move the current position. Prepared overviews stay cached while their entries remain in the set, with source checks before reuse. Changing the active entry asks an outstanding scan to stop without discarding previously completed overviews. Compare the returned entry ID with the song you are displaying before using its data.

## Preserving the current song

A new entry or a switch is fully prepared, including its result summary, before the backend changes the active song. Failure while preparing that summary also leaves the set and playback alone. Missing files, invalid collections, fingerprint mismatches, selection requests, or failed preparation leave the previous song owned by the backend.

Saved names, keys, tempo maps, time-signature changes, sections, and embedded artwork stay with the loaded song, including after relinking. The result summary reports timing counts and supplies the artwork bytes and dimensions just as it does for an imported song. You do not need the original cover file to reopen a saved configuration. Optional values stay absent when they were not saved.

Opening a new song changes the active labels, timing, and artwork too. Earlier entries retain their own copies. Missing names and keys do not inherit the previous song's values, just as a song without artwork does not inherit its cover. Optional artwork failures leave the imported song usable.

## Releasing the backend

```cpp
ps_backend_destroy(backend);
```

Destruction waits for accepted control work and its callback to finish, then releases the set and playback on the control worker. It asks the waveform worker to stop and joins it after any accepted request's callback has finished. Avoid destroying the backend on the UI thread during a load or waveform scan; keep it alive for the application session and arrange shutdown after outstanding work completes. Do not submit requests concurrently with destruction or destroy the backend from either worker's callback.

The application links `PlaySetBackend.dylib` from its own bundle's `Contents/Frameworks` directory. The console remains independently buildable when `PLAYSET_BUILD_MACOS_APP` is off.
