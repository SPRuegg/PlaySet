# SongTiming

`SongTiming` holds a song's tempo, time-signature changes, locators, and derived sections. You can use the same definitions throughout the app without depending on the format the song came from.

## Definition

Declared in `src/songs/timing/song_timing.hpp`:

```cpp
enum class TempoInterpolation { step, linear };

struct TempoPoint {
  double beat;
  double bpm;
  TempoInterpolation interpolation_to_next = TempoInterpolation::step;
};

struct TimeSignaturePoint {
  double beat;
  std::uint32_t numerator;
  std::uint32_t denominator;
};

struct SongLocator {
  std::string id;
  std::string name;
  double beat;
  double position_seconds;
};

struct SongSection {
  std::string id;
  std::string name;
  double start_seconds;
  double end_seconds;
};

struct SongTiming {
  std::vector<TempoPoint> tempo_map;
  std::vector<TimeSignaturePoint> time_signatures;
  std::vector<SongLocator> locators;
  std::vector<SongSection> sections;
};
```

## Positions and values

`beat` counts quarter notes from the start of playback. It does not count bars, and changing the time signature does not change what one beat means here. The tempo and time-signature maps start with a point at beat zero, so you know the initial tempo and meter even when the source audio began later in its arrangement.

A tempo point stores its BPM and how the tempo reaches the next point:

- `step` holds its BPM until the next point, where the tempo changes immediately.
- `linear` changes BPM evenly across the beats leading to the next point.

The final tempo point holds its BPM because there is no next point. Two points at the same beat can preserve the incoming end of a ramp and a different outgoing tempo. The last point at that beat supplies the tempo from then onward.

A time-signature point stores a numerator and denominator. For example, `7` and `8` represent 7/8. A time-signature change takes effect immediately at its beat and remains active until the next change.

A locator names a position, stored in both playback-relative beats and seconds. A section describes a range, with start and end positions in playback-relative seconds. Repeated names can belong to separate sections with separate IDs.

Locators and sections can be empty when the source has no usable names. They do not have to begin at zero. [SongSections](../../importing/timing/SongSections.md) explains how names and boundaries become sections.

## Example

```cpp
playset::SongTiming timing{
    {{0, 120}, {16, 90}},
    {{0, 4, 4}, {16, 7, 8}},
    {},
    {}
};
```

Here, playback begins at 120 BPM in 4/4. At beat 16, the tempo changes to 90 BPM and the meter changes to 7/8.

## Validation

These structs hold values; they do not validate changes you make directly. The importer supplies ordered, finite positions, positive BPM, and supported time signatures. It limits each source timing event collection to 100,000 points.

To keep tempo, time signatures, or sections in a saved configuration, use the independently optional collections in [SongConfiguration](../configuration/SongConfiguration.md#optional-timing). These reuse the same point and section types without storing raw locators.

Use [TempoMap](../../importing/timing/TempoMap.md) when you need to convert between beats and seconds. It validates tempo points when you construct it.
