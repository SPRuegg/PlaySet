# SignalAccumulator

`SignalAccumulator` collects track and output levels as you mix audio. It measures the samples being used for that mix, so decoded audio waiting in a buffer does not appear in the readings early.

## Definition

Declared in `src/playback/metering/signal_accumulator.hpp`:

```cpp
class SignalAccumulator {
public:
  explicit SignalAccumulator(std::size_t track_count);
  [[nodiscard]] std::size_t track_count() const noexcept;
  void reset() noexcept;
  void read(SignalReadings &readings) const noexcept;
};
```

Link your target to `PlaySet::Playback`. The implementation lives in `src/playback/metering/signal_accumulator.cpp`, with the small sample-collection operations defined in the header.

## Measuring a mix

```cpp
#include "playback/buffering/stem_block.hpp"
#include "playback/metering/signal_accumulator.hpp"

playset::SignalAccumulator signals(block.track_count());
std::array<float, playset::playback_block_frames * playset::output_channels> output{};

const auto clipped = playset::mix_stem_block(
    block, 0, std::span(output).first(block.frames * playset::output_channels),
    nullptr, &signals);

playset::SignalReadings readings;
signals.read(readings);
```

Here, `block` contains the decoded audio you want to mix. Construct the accumulator with that block's track count, then pass its address as the final argument to `mix_stem_block()`. You can supply a `VolumeSmoother` in place of `nullptr` to measure the track and master adjustments applied during that mix. Call the smoother's `begin_render()` first, as you would when mixing without measurement.

The constructor accepts 1 through 256 tracks and throws `std::invalid_argument` otherwise. A supplied accumulator must match the block's track count. Mixing checks this precondition with an assertion.

You still receive the normal mixed output and clipping count. Measurement does not change the source samples, advance the smoother a second time, or change how the output is limited. Omitting the accumulator leaves measurement disabled.

See [SignalReadings](SignalReadings.md) for the meaning of peak, RMS, pre-fader, post-fader, and output values.

## Choosing what to measure

Only the portion requested from `mix_stem_block()` contributes to the readings. If you mix four frames starting at offset `100`, samples before that offset and after those four frames are ignored.

You can use the same accumulator across several portions or blocks. Their peaks, squared samples, frame counts, and clipping counts are accumulated together. Splitting the same audio into smaller calls does not create separate averages: RMS is calculated from all the accumulated samples when you read it.

Shorter stems contribute zeros after their audio ends, just as they do during mixing. Those zeros count toward the same song-frame duration as the other tracks. An empty mix adds no frames or samples.

## Reading and resetting

```cpp
signals.read(readings);
signals.reset();
```

`read()` fills your existing readings object without clearing the accumulator. Repeated reads therefore describe the same audio until more samples are mixed or you reset it. Peak and RMS are calculated separately for each stereo channel. The square root for RMS is taken when you read, rather than for every sample.

`reset()` clears the measured peaks, squared sums, frame count, and clipping count while keeping the configured track count. Reading immediately afterward returns zero levels. You decide when to reset and therefore how much audio each reading covers; this component does not schedule timed windows.

## Ownership and cost

Keep accumulation, reading, and reset on one thread. This class has no cross-thread publication or locking. Do not read or reset it from a control thread while the audio thread is updating it.

To share readings, fill a [SignalSnapshot](SignalSnapshot.md) on that owning thread and copy it through [SignalPublisher](SignalPublisher.md). Other threads can then read a complete published snapshot without accessing the accumulator.

All storage has a fixed capacity. Collecting samples, reading results, and resetting do not allocate memory, perform file access, or wait. Samples and squared sums are accumulated using `double` values. Reading calculates RMS only for the configured tracks and output channels.

This API is available to callers of `mix_stem_block()`. Normal buffered playback and the transport console do not collect or expose these readings yet, and this component does not determine whether a transport is paused or stopped.

## Tests

`test/signal_meter_test.cpp` uses samples held entirely in memory. It checks silence, known stereo peaks and RMS, partial blocks, repeated reads, reset, shorter-track silence, and accumulation across block boundaries. It also checks zero volume, mute, exclusive Solo, additive Soli, muted soloed tracks, master controls, cancellation, and clipping before the output is limited.

Both smoothing strategies are tested against the audio actually mixed, with measurement enabled and disabled. The tests also cover the 256-track limit. They never create an audio output device.
