# Song waveform requests

You can ask the native backend for a compact waveform of the active song without changing playback or making transport commands wait for the scan.

## Requesting an overview

The C declarations live in `src/macos/backend/song_backend.h`:

```cpp
uint64_t ps_backend_waveform(PSBackend *backend, uint64_t entry_id,
                             PSWaveformCompletion completion, void *context);
void ps_backend_cancel_waveform(PSBackend *backend, uint64_t request_id);
```

Pass the active song's `entry_id`, a callback, and the context you want that callback to receive. The function returns a nonzero request ID when accepted. Zero means the request could not start, and your callback will not run.

An accepted request calls back once on the waveform worker. Its result can be:

| Status | What it means |
| --- | --- |
| `PSWaveformStatusReady` | The complete overview is available. |
| `PSWaveformStatusCancelled` | The request was stopped, so there is no overview to apply. |
| `PSWaveformStatusFailed` | Preparation failed; `error` explains why. |

An unknown or inactive entry returns a failure. Zero entry IDs, missing callbacks, an occupied waveform request slot, an unavailable backend, or shutdown reject the request before it starts.

## Reading the result

A successful `PSWaveformResult` supplies:

- `entry_id`, identifying the set entry you requested.
- `sample_rate` and `total_frames`, describing the source timeline.
- `frames_per_bucket`, describing each full bucket's frame range.
- `buckets` and `bucket_count`, holding the negative and positive extents in playback order.
- `peak`, the largest absolute source value across the overview.
- `from_cache`, telling you whether a previously prepared overview was reused.

The calculation uses [generate_waveform()](../../audio/waveform/WaveformOverview.md) with its default bucket limit. All supplied stems participate at original volume, including reference tracks. Track volume, mute, solo, and master controls do not affect it. Stereo extents remain visible, shorter stems contribute silence after ending, and combined values are not clipped or normalized.

The result and its pointers belong to the callback. Copy the bucket array and any error text before returning. Keep the callback short, and do not destroy the backend from it.

An overview belongs to a particular entry, not whichever song happens to be active when the result arrives. Compare its `entry_id` with your current entry before displaying it. Also discard results from an earlier request if you have since requested a replacement for the same entry.

## Keeping playback responsive

Loading, switching, transport, mixer controls, and signal inspection stay on the control worker. Waveform decoding runs on a separate worker with its own source readers and a copied source description. It does not use playback's readers or hold the control worker's request slot while scanning.

Only one waveform request can be pending or executing at a time. Its admission slot becomes available before the completion callback runs, just like the control API's slot. A slow callback still holds up the waveform worker's next scan, but it does not hold up transport or mixer requests.

The overview is prepared only when requested. Opening a song through this C API does not automatically scan it. No audio output is created for the scan.

## Reusing prepared waveforms

Once a waveform is ready, the backend keeps its compact overview while its set entry remains present. Switching away does not discard it, and switching back does not require decoding the same unchanged sources again. There is no recently used entry limit that evicts another song still in your set.

Entries with the same ordered source files and audio attributes can share one overview. Each result still carries the entry ID you requested, so repeated songs keep their own identities and mixer settings. Volumes, mute, solo, master settings, timing metadata, and the current playback position do not affect the source overview or invalidate it.

Before a cached overview is reused, the worker checks its files' identity, size, and modification and change timestamps. When a source changes, entries that shared its old overview stop reusing that data. The next request scans the current source if its attributes still match the loaded song, or reports a failure if they do not. A missing or unreadable source is not hidden by a cache hit. These inexpensive checks are not content fingerprints.

Removing an entry releases its ownership of the cached data. If another entry shares that overview, the data stays available for that entry. Once the last entry using it is removed, later requests must prepare it again. Closing the backend releases the remaining cached data.

Only complete, verified results enter the cache. Failed or cancelled scans do not publish partial overviews. Cancelling delivery after an overview has already completed does not discard otherwise valid data retained by another entry.

The cache stores waveform buckets and source descriptions, not whole-song PCM buffers or open decoders. Memory grows with the distinct source collections retained by your set, with at most 65,536 buckets per overview. Nothing is written to disk.

## Cancellation and switching songs

Call `ps_backend_cancel_waveform()` with the ID returned when your request was accepted. Cancelling an older, completed request does not stop a newer request. Cancellation can also arrive before a queued scan begins.

Successfully changing or removing the active entry asks its outstanding waveform request to stop. Failed song loads and switches leave the current source alone. Reordering the set, inspecting it, or selecting the already active entry does not cancel a scan.

Cancellation is cooperative. The source decoder or file operation currently in progress must return before the scanner can notice it. A request that has already completed may still deliver its ready result, so keep the entry and request checks at the receiving end too.

Destroying the backend requests cancellation and waits for the waveform worker and its accepted callback. Use the same shutdown precautions as the [song backend](SongBackend.md#releasing-the-backend).

## Using Swift

```swift
let result = await backend.waveform(entryID: song.entryID)
```

You receive `.ready(SongWaveform)`, `.cancelled`, or `.failed(message)`. `SongWaveform` owns its bucket values, so you can retain it after the native callback has returned. Its `fromCache` value tells you whether the source overview was reused. The declarations live in `src/macos/backend/SongWaveform.swift`.

Explicit Swift waveform requests wait their turn through a separate gate. They do not queue behind a long song load or occupy the gate used for playback controls. For a refresh, pass the active entry's ID.

Swift's `load()`, `relink()`, and `activateEntry()` include this preparation in their loading flow. They return once the source overview is ready or its preparation has failed, reusing a verified cache entry when available. You receive the result in `LoadedSong.waveform`; you do not need to start a second scan when displaying that song.

A waveform failure does not turn a successful audio load into a failed load. The song still opens stopped, with its waveform result set to `.failed(message)` or `.cancelled`. `failureMessage` gives you an explanation you can report while keeping the song usable. Existing import warnings and restored settings stay intact.

This loading integration prepares source data only. It does not build drawing paths, create display elements, or emit preparation text or progress events. The control request gate is released before waiting for the waveform worker, so other backend controls can still run.

Inspecting the set or moving an entry does not prepare another overview. Their summaries can have `waveform = nil`; if you refresh a summary for an unchanged active entry, keep its already prepared waveform. `LoadedSong.withWaveform()` and `SetSnapshot.withWaveform()` let you attach that result to a copied summary without changing the original value.

Cancelling the Swift task asks the native request to stop. A task cancelled while waiting its turn skips native preparation when it reaches the gate. Cancellation is associated with the exact request ID, including when it arrives before the C function has returned that ID.

Section data is available separately through `LoadedSong.sections`. Each `LoadedSection` retains its ID, name, start, and end from the loaded song; preparing a waveform does not invent, rename, or reorder sections.
