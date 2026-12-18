# SongSections

`build_song_sections()` turns named locators into sections with start and end times. You can use it without knowing which format supplied the locators.

## Building sections

Declared in `src/importing/timing/song_sections.hpp`:

```cpp
auto sections = playset::build_song_sections(locators, song.duration_seconds);
```

Supply playback-relative locator positions and a finite, positive duration. The function returns new section definitions and leaves the original locators unchanged.

For example, with a Verse locator at 10 seconds and a Chorus locator at 30 seconds in a 50-second song, you receive:

| Section | Start | End |
| --- | --- | --- |
| Verse | 10 seconds | 30 seconds |
| Chorus | 30 seconds | 50 seconds |

No extra section is invented for the audio before the first named locator.

## Names and order

Sections are ordered by their start time, even when the source locator list is not chronological. Surrounding spaces, tabs, and line breaks are removed from section names. Empty names do not create sections or split existing ones.

Repeated names at different positions remain separate sections. If multiple named locators share a position, the first one in the supplied list supplies the section name. The other locators remain unchanged in the caller's collection.

Each section receives a distinct ID such as `section-0` when the definitions are built. These IDs are assigned during creation, not used as a mechanism for editing or reordering existing sections.

## Boundaries

Each section ends where the next named section begins. The final section ends at the supplied song duration. Locators at or after that duration do not create sections, keeping every returned section's duration positive.

If there are no named locators before the song's end, you receive an empty section collection. The helper does not guess section names or require locators to begin at zero.

Invalid locator positions, invalid duration, or more than 100,000 input locators raise an exception. The helper allocates the new definitions while importing; it does not run on the audio callback.
