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

The calculation uses [generate_waveform()](../../audio/waveform/WaveformOverview.md) with its default bucket limit. All supplied stems participate at original volume, including reference tracks. Track volume, mute, solo, and master controls do not affect it. Stereo extents remain visible, shorter stems contribute silence after ending, and combined values are not clipped or normalized.

The result and its pointers belong to the callback. Copy the bucket array and any error text before returning. Keep the callback short, and do not destroy the backend from it.

An overview belongs to a particular entry, not whichever song happens to be active when the result arrives. Compare its `entry_id` with your current entry before displaying it. Also discard results from an earlier request if you have since requested a replacement for the same entry.

## Keeping playback responsive

Loading, switching, transport, mixer controls, and signal inspection stay on the control worker. Waveform decoding runs on a separate worker with its own source readers and a copied source description. It does not use playback's readers or hold the control worker's request slot while scanning.

Only one waveform request can be pending or executing at a time. Its admission slot becomes available before the completion callback runs, just like the control API's slot. A slow callback still holds up the waveform worker's next scan, but it does not hold up transport or mixer requests.

The overview is prepared only when requested. Opening a song does not automatically scan it, and the bridge does not cache completed waveforms or save them to disk. No audio output is created for the scan.

## Cancellation and switching songs

Call `ps_backend_cancel_waveform()` with the ID returned when your request was accepted. Cancelling an older, completed request does not stop a newer request. Cancellation can also arrive before a queued scan begins.

Successfully changing or removing the active entry asks its outstanding waveform request to stop. Failed song loads and switches leave the current source alone. Reordering the set, inspecting it, or selecting the already active entry does not cancel a scan.

Cancellation is cooperative. The source decoder or file operation currently in progress must return before the scanner can notice it. A request that has already completed may still deliver its ready result, so keep the entry and request checks at the receiving end too.

Destroying the backend requests cancellation and waits for the waveform worker and its accepted callback. Use the same shutdown precautions as the [song backend](SongBackend.md#releasing-the-backend).

## Using Swift

```swift
let result = await backend.waveform(entryID: song.entryID)
```

You receive `.ready(SongWaveform)`, `.cancelled`, or `.failed(message)`. `SongWaveform` owns its bucket values, so you can retain it after the native callback has returned. The declarations live in `src/macos/backend/SongWaveform.swift`.

Swift waveform requests wait their turn through a separate gate. They do not queue behind a long song load or occupy the gate used for playback controls. Ask for the waveform after a successful load or activation, once you have that entry's ID.

Cancelling the Swift task asks the native request to stop. A task cancelled while waiting its turn skips native preparation when it reaches the gate. Cancellation is associated with the exact request ID, including when it arrives before the C function has returned that ID.

Section data is available separately through `LoadedSong.sections`. Each `LoadedSection` retains its ID, name, start, and end from the loaded song; preparing a waveform does not invent, rename, or reorder sections.
