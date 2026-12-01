# SignalSnapshot

`SignalSnapshot` keeps one set of meter readings together with the source-frame range and playback generation they belong to. This lets a caller distinguish readings from different positions or playback runs.

## Definition

Declared in `src/playback/metering/signal_publisher.hpp`:

```cpp
struct SignalSnapshot {
  SignalReadings readings{};
  std::uint64_t generation = 0;
  std::int64_t first_frame = 0;
  std::int64_t end_frame = 0;
};
```

## Fields

| Field | What you keep |
| --- | --- |
| `readings` | Track and output peak/RMS levels, measured frame count, and clipping count. |
| `generation` | The playback generation assigned by the caller. |
| `first_frame` | The source position where the measured portion began. |
| `end_frame` | The source position immediately after the measured portion. |

For example, a portion starting at frame `1000` and consuming 512 source frames has `first_frame = 1000` and `end_frame = 1512`. The ending position is exclusive: frame `1512` was not part of that portion.

The measured frame count and source range describe different things. If an output window contains silence because audio was unavailable, the source position can stay still while output frames pass. Do not calculate source position from the meter's measured frame count alone.

The caller assigns `generation` when preparing a snapshot. It can use a new generation after a seek or playback restart, then ignore readings from the previous generation. This struct does not choose generation values, decide whether playback is active, or invalidate earlier readings itself.

## Levels and ownership

See [SignalReadings](SignalReadings.md) for the measurement points and units. These values describe rendered audio rather than a guarantee of what has reached the speakers at that exact moment; the output device can have additional latency.

`SignalSnapshot` is an ordinary value you own. It does not contain atomics or synchronize access on its own. Use [SignalPublisher](SignalPublisher.md) when one rendering thread needs to share complete snapshots with readers on other threads.
