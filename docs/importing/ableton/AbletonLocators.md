# AbletonLocators

`AbletonLocators` holds the arrangement locators found within a song's audio range, plus warnings for optional data that could not be read. You can import a song without any locators.

## Reading locators

Declared in `src/importing/ableton/ableton_locators.hpp`:

```cpp
auto result = playset::detail::read_ableton_locators(
    document, timing.source_tempo, audio.start_seconds, audio.end_seconds);
```

Pass the original arrangement tempo map, rather than the map shifted to playback time zero. Locator positions in the document belong to the arrangement, so earlier tempo changes must be included when converting them to seconds.

You receive a `locators` collection and a `warnings` collection. Reading locators opens no audio files and changes no playback state.

## Positions, names, and IDs

Locators at the audio's start and end are included. Locators before or after that range are left out. Each retained locator has its beat and seconds shifted so the audio's start is playback time zero.

The source order is preserved, including repeated names, unnamed locators, and multiple locators at the same position. Names retain their original spacing and text. A missing name is treated as unnamed.

IDs such as `locator-0` are assigned from the locator's position in the source list. Filtering an earlier locator out does not renumber those that follow it. These IDs identify entries from this import; they are not taken from the locator's name.

## Optional or malformed data

A missing or empty locator collection returns empty collections without a warning. An individual locator with an invalid position or malformed field is skipped with a warning, while valid locators remain available.

If the locator collection itself is ambiguous or exceeds 100,000 entries, it is omitted with a warning rather than choosing a list or returning a partial collection. Invalid audio ranges and invalid Live Set documents still raise exceptions; those are required inputs rather than optional locator data.

## Creating sections

Pass the retained locators to [SongSections](../timing/SongSections.md) with the prepared song's duration. That helper uses named locators as section starts. An end locator remains available here but does not create a zero-length section.
