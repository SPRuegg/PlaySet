# Song timing grid

You can ask for beat and measure timestamps from a loaded song's supplied timing. These queries use a retained copy of its tempo and time-signature maps, so you do not need to ask playback for the same timing on every update.

## Getting the grid

`LoadedSong.timingGrid` gives you a `SongTimingGrid` when both maps are available. If either map is missing, the value is `nil`. No tempo or time signature is assumed, and sections are not required.

```swift
if let grid = song.timingGrid {
    let ticks = grid.ticks(from: 10, to: 20)
}
```

Each `SongTimingTick` supplies a playback-relative `seconds` value and a `measure` flag. A measure tick marks the beginning of a measure; the remaining ticks mark beats within it.

The beat spacing follows the supplied denominator. For example, 4/4 has four quarter-note beats per measure, while 3/8 has three eighth-note beats. The grid starts at playback-relative beat zero, and each time-signature change starts a new measure. It uses the same [TempoMap](../../importing/timing/TempoMap.md) conversions as importing, including tempo changes and linear BPM ramps.

## Asking for a range

Pass the time range you need, in seconds. Both boundaries are included, and the query clips the range to the song's duration. Moving the requested range does not restart measure counting.

A query returns at most 2,048 ticks. An unusually dense range stops at that limit, so request a smaller range if you need the rest. Queries also stop if numeric precision can no longer distinguish successive ticks. Invalid ranges, including non-finite or reversed boundaries, return no ticks.

The native calculation uses immutable data and your output buffer. It does not read audio files, access playback, take locks, or allocate memory on a successful query. Swift copies the returned ticks into an owned array. You can make independent queries from different threads.

## Ownership through the C bridge

The declarations live in `src/macos/backend/song_backend.h`:

```cpp
PSTimingGrid *ps_timing_grid_copy(const PSTimingGrid *grid);
void ps_timing_grid_destroy(PSTimingGrid *grid);
size_t ps_timing_grid_ticks(const PSTimingGrid *grid,
                            double from_seconds, double to_seconds,
                            PSTimingTick *output, size_t capacity);
```

`PSSongInfo.timing_grid` belongs to the song callback. Call `ps_timing_grid_copy()` before returning if you want to keep it. The copy shares immutable timing data and remains usable after the callback, after switching songs, and after releasing the backend. It keeps no audio readers open. Copying may return null if the supplied grid is absent or the copy cannot be allocated.

For a query, supply an output buffer and its capacity. The function returns the number of entries written, up to that capacity and `PS_TIMING_GRID_MAX_TICKS`. Release your retained handle with `ps_timing_grid_destroy()` when you are done. Keep the handle alive until its queries finish.

The Swift adapter copies and releases this handle for you. Keeping a `SongTimingGrid` keeps its timing available without depending on the original callback's storage.
