# SignalMeter

`SignalMeter` measures audio as you mix it and shares the results in 50 ms windows. You get readings for the audio being rendered, rather than samples the background reader has prepared ahead of time.

## Using the meter

Declared in `src/playback/metering/signal_meter.hpp` and implemented in the matching `.cpp` file. Link your target to `PlaySet::Playback`.

```cpp
playset::SignalMeter signals(block.track_count(), song.sample_rate);
signals.mix(block, 0, output, &smoother);

playset::SignalSnapshot snapshot;
if (signals.try_read(snapshot)) {
  const double left_peak = snapshot.readings.output[0].peak;
}
```

Here, `output` must fit within the block and contain complete stereo frames. If you supply a smoother, call its `begin_render()` before mixing, just as you would without measurement. The meter must match the block's track count.

The constructor accepts 1 through 256 tracks, a finite sample rate from 8,000 through 192,000 Hz, and an optional non-negative starting frame. Invalid values throw `std::invalid_argument` before playback starts.

## Timing the readings

`mix()` works like `mix_stem_block()`: it writes stereo output and returns the number of clipped samples. It also divides the requested audio at measurement boundaries. Each full window contains the nearest whole number of frames to 50 ms at your sample rate. A window can span several blocks or callbacks.

Before the first window is ready, readings are zero. Each completed window replaces the previous reading. `flush()` publishes a shorter pending window, which is useful when you know the last source frames have been rendered. With no pending frames, it does nothing.

The readings include every track, including Click and Guide. Pre-fader levels stay measurable at zero volume or while muted. Post-fader levels follow the actual smoothed track controls; combined output follows master controls and is measured before limiting. See [SignalReadings](SignalReadings.md) for units and clipping counts.

These are measurement windows, not a visual meter animation. Your interface decides how to draw them. A slow reader can miss intermediate windows, including a brief peak.

## Silence and repositioning

Call `silence()` when the output becomes silent without consuming source audio. It clears any partial window and publishes zeros at the current position. This is also how an underrun avoids leaving an old signal visible while the source position stays still.

`reset(position, generation)` discards pending measurements and publishes silence at the supplied non-negative position. Use a new generation when readings from an earlier seek or playback run must be ignored. `position()` and `generation()` let the owning audio consumer inspect its current state.

## Sharing readings

Keep mixing, flushing, resetting, silencing, and inspecting the meter's position or generation on one audio consumer. Other threads may only call `try_read(snapshot)`, which delegates to [SignalPublisher](SignalPublisher.md). If publication overlaps that attempt, it returns `false` without changing your destination. Playback never waits for the reader.

All storage is prepared at construction. Mixing, publication, reset, and reads allocate no memory and take no locks. [BufferedPlayback](../buffering/BufferedPlayback.md) owns a meter automatically; [Transport](../transport/SignalLevels.md) also handles when readings should be shown as silent.

## Tests

`test/signal_playback_test.cpp` checks window timing at several sample rates, partial windows, resets, underruns, transport operations, playback ending, and concurrent reads. `test/signal_publisher_test.cpp` also checks that integrated queue rendering and meter operations allocate no memory. These tests render into memory and do not play sound.
