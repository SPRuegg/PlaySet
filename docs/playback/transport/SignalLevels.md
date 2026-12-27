# Signal levels

Call `Transport::signal_levels()` to see the current signal in every track and the combined output. You receive a complete value you can keep and use to draw meters.

```cpp
const auto signals = transport.signal_levels();
const auto &first_track = signals.readings.tracks[0];
const double source_peak = first_track.pre_fader[0].peak;
const double contribution_peak = first_track.post_fader[0].peak;
const double output_peak = signals.readings.output[0].peak;
```

Here, index `0` selects the left channel; index `1` selects the right. Track entries follow the same IDs as `transport.tracks()`. Use only the first `readings.track_count` entries.

## What you receive

Each full reading covers 50 ms of source audio. Pre-fader measurements come before volume, mute, and solo, so you can still see a track's source signal when its fader is at zero. Post-fader measurements describe its contribution after those controls. The combined output is measured after master controls and before limiting.

Peak and RMS are linear amplitudes. Output values can exceed `1` when clipping occurs. `readings.clipped_samples` counts individual channel samples beyond the output range in that window, rather than a lifetime total. Call `transport.clipped_samples()` to read the accumulated count separately. See [SignalReadings](../metering/SignalReadings.md).

The snapshot's `first_frame` and exclusive `end_frame` identify the rendered source portion. These positions describe audio supplied for output; device buffering can delay when you hear it.

## Silence and transport changes

Paused, stopped, and ended playback return zero levels and zero measured frames. A new playback run also starts with zero readings until its first complete window is ready. Once the background reader confirms the end, a final partial window can be published for the remaining audio.

Seeking or resuming starts a new generation, so an earlier position's readings cannot reappear. An underrun reports silence without advancing the source position. Volume changes appear as the audio actually fades, rather than jumping ahead to the requested setting.

## Reading safely

Keep this method on the same control thread as your other transport calls. It tries once to read the latest complete publication. If a publication overlaps that attempt, it retains the last complete reading from the current generation. It returns silence if none is available yet.

Your polling rate does not control measurement timing. You can poll when your interface needs a refresh, but a slower reader may miss an intermediate window or short peak. This method does not allocate memory or make the audio thread wait. Like `snapshot()`, it checks playback status and can report a saved background failure.

If you need to notice clipping between refreshes, compare successive `clipped_samples()` totals. The counter keeps its history through pauses, stops, seeks, and replays, even when current signal readings return silence. A new transport starts at zero. Its count can include audio newer than the last completed measurement window, so do not treat it as part of that window's frame range.
