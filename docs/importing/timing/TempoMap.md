# TempoMap

`TempoMap` converts between musical beats and elapsed seconds while accounting for tempo changes. You can also ask for the tempo active at a particular beat.

## Using a map

Declared in `src/importing/timing/tempo_map.hpp`:

```cpp
playset::TempoMap map({{0, 120}, {4, 60}});

const double seconds = map.seconds_at(8); // 6 seconds
const double beat = map.beat_at(6);       // Beat 8
const double bpm = map.bpm_at(4);         // 60 BPM
```

The first four beats take two seconds at 120 BPM. The next four take four seconds at 60 BPM, bringing the total to six seconds.

| Function | What you get |
| --- | --- |
| `seconds_at(beat)` | Elapsed seconds at a beat position. |
| `beat_at(seconds)` | The beat position at an elapsed time. |
| `bpm_at(beat)` | The tempo at a beat, including the value partway through a ramp. |
| `interpolation_at(beat)` | Whether the outgoing tempo segment holds or ramps. |
| `points()` | A read-only view of the map's points. Keep the map alive while using it. |

The map owns its points and calculates elapsed time at each change once during construction. Lookups search those stored boundaries rather than walking the entire map each time. Successful lookups do not allocate memory.

## Tempo ramps

With `TempoInterpolation::linear`, BPM changes evenly across beats, rather than across seconds. Because faster beats take less time, converting a ramp involves more than averaging its endpoint tempos.

```cpp
playset::TempoMap ramp({
    {0, 120, playset::TempoInterpolation::linear},
    {8, 60}
});
```

At beat four, the tempo is 90 BPM. Reaching beat eight takes about 5.545 seconds. The forward and reverse conversions account for the complete ramp, including when its endpoint tempos are nearly equal.

When multiple points share a beat, their order matters. An incoming point can end a ramp before an outgoing point changes the tempo immediately. Asking for the tempo at that beat returns the last point's value.

After the final point, the last BPM continues unchanged.

## Invalid timing

You must supply between 1 and 100,000 points, beginning at beat zero and ordered by beat. Positions must be finite and nonnegative, BPM must be finite and positive, and interpolation must be supported. The map does not sort your points or invent an initial tempo.

Invalid positions and calculations that exceed usable numeric precision raise an exception. This includes timing boundaries too close together to distinguish in stored seconds. Returned positions use floating-point precision; they are not promises of exact decimal equality.
