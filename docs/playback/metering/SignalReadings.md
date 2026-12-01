# SignalReadings

`SignalReadings` holds the levels measured from a portion of mixed audio. You can see each track before and after its controls, along with the combined output after master controls.

## Definition

Declared in `src/playback/metering/signal_levels.hpp`:

```cpp
struct SignalLevel {
  double peak = 0;
  double rms = 0;
};

using StereoSignalLevels = std::array<SignalLevel, 2>;

struct TrackSignalLevels {
  StereoSignalLevels pre_fader{};
  StereoSignalLevels post_fader{};
};

struct SignalReadings {
  std::size_t track_count = 0;
  std::uint64_t frames = 0;
  std::array<TrackSignalLevels, maximum_tracks> tracks{};
  StereoSignalLevels output{};
  std::uint64_t clipped_samples = 0;
};
```

## Reading a level

Each `SignalLevel` gives you two values:

- `peak` is the largest absolute sample measured. Both `-0.5` and `0.5` have an amplitude of `0.5`.
- `rms` describes the signal's average strength. It squares the samples, averages those squares, and takes the square root.

For example, samples alternating between `0.5` and `-0.5` have a peak and RMS of `0.5`. If three out of four samples are zero and the remaining sample is `1`, the peak is `1` and the RMS is `0.5`.

These are linear amplitude values, not decibels. Silence is `0`. Values can exceed `1`; the measurements are not limited to the range a fader accepts. They do not include display animation, peak hold, or a loudness weighting.

Each stereo reading keeps the channels separate: index `0` is left and index `1` is right. A mono source is already duplicated to stereo by its reader, so its pre-fader readings match on both channels.

## Measurement points

| Field | What you see |
| --- | --- |
| `tracks[id].pre_fader` | Source audio before track volume, mute, solo, and mixing. |
| `tracks[id].post_fader` | That track's contribution after its actual smoothed volume, mute, and solo adjustment, before master controls. |
| `output` | The sum of the tracks after the actual smoothed master adjustment, before final output clipping. |

Turning a track's fader to zero or muting it does not hide its source activity from the pre-fader reading. Soloing another track also leaves that source reading intact. The post-fader reading follows the adjustment actually applied to the audio, including a fade still in progress.

Every supplied track is measured, including Click and Guide. Metering does not apply the reference exclusions used for musical fingerprints.

Master mute affects the output reading, while each track's pre-fader and post-fader readings remain available. Tracks can also cancel each other in the combined output even when their individual readings show activity.

## Frames and clipping

`frames` tells you how many stereo frames contributed to the readings. Each channel's RMS uses that frame count, without combining left and right into one average. No measured frames means zero levels.

`clipped_samples` counts combined output samples outside `-1` through `1`, after master controls. Left and right count separately. Values exactly at either limit do not count as clipping.

For example, an output sample of `1.5` contributes `1.5` to the measured peak and counts as one clipped sample, while the actual output buffer receives `1`. Lowering the master enough can prevent that clipping.

The track array has room for up to 256 tracks. Read only its first `track_count` entries, using the same numeric track order as the block being mixed. Entries beyond that count are unused. These values describe the samples accumulated since the last reset; they are not lifetime playback counters or a song-position timestamp.

## Obtaining readings

Use [SignalAccumulator](SignalAccumulator.md) to fill this struct. Reading produces an ordinary value you own; modifying it does not change the accumulator or playback. The struct itself does not synchronize access between threads.

For cross-thread access, place the readings in a [SignalSnapshot](SignalSnapshot.md) and publish them through [SignalPublisher](SignalPublisher.md). Keep reading the accumulator itself on its owning thread.
