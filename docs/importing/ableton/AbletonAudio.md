# AbletonAudio

`AbletonAudio` holds the stems opened from a Live Set's arrangement and the time range they occupy. It prepares source audio without starting playback or applying the set's mixer settings.

## Reading arrangement audio

Declared in `src/importing/ableton/ableton_audio.hpp`:

```cpp
auto document = playset::detail::read_ableton_document(set_file);
auto tempo = playset::detail::read_ableton_tempo(document);
auto audio = playset::detail::read_ableton_audio(document, set_file, tempo);
```

Supply the same `.als` path used to read the document and its original arrangement tempo map. You can read that map through [AbletonTiming](AbletonTiming.md). The importer looks at arrangement clips on audio tracks, leaving session clips and take lanes out of the collection. Empty audio tracks do not add stems.

You receive these values:

| Field | What you get |
| --- | --- |
| `song` | A `PreparedSong` containing opened stem readers in arrangement track order. |
| `start_seconds` | The shared arrangement start of the audio clips, in seconds. |
| `end_seconds` | The latest arrangement end of the audio clips, in seconds. |

The source readers start at frame zero. Their original sample rate is preserved, and the prepared song's duration follows its longest source file. The arrangement start remains separate so timing can later be aligned with the start of playback.

Pass the audio range to [AbletonTiming](AbletonTiming.md) to obtain tempo and time-signature maps aligned with that start.

## Finding source files

An absolute `FileRef/Path` is used when present. If it is missing or empty, the importer accepts a relative path based on the directory containing the selected set. This includes path strings and the older directory-element layout, with relative path types `1` and `3`.

The resolved paths are canonical absolute paths. The importer opens only files referenced by arrangement clips; unrelated files beside the stems do not become part of the song. It does not search other directories to replace a missing reference. A missing absolute reference is reported rather than silently replaced with a similarly named file.

## Supported clips

For now, each audio track can contain one full-source, unwarped arrangement clip. All clips must share a start position, though their source files can have different lengths. Every stem must be WAV or M4A, and the collection must share one format and sample rate. AAC and Apple Lossless sources are both supported through the audio loader.

The importer rejects loops, source offsets, trimming, pitch changes, reverse playback, disabled clips, clip gain changes, fades, and clips that control the song tempo. Multiple clips on one audio track, staggered starts, and repeated references to the same source are also rejected. These checks prevent a clip edit from silently turning into different playback.

### Reading clip positions

An arrangement endpoint can be written in seconds or beats. You do not need to choose a format or check the application's version: the reader checks both interpretations against the opened sources. For beats, it uses the arrangement tempo map, including ramps and immediate tempo changes, to find the elapsed seconds.

For example, an endpoint near beat 978 can describe about 445 seconds of audio. Comparing 978 directly with the file's duration would reject a complete clip. Converting it through the tempo map lets the reader compare the two durations in seconds.

Every clip must agree on one interpretation, and its source loop endpoint must also match its complete decoded duration. Each duration comparison allows at most one source frame for rounded numbers in the document. The returned arrangement range is always in seconds, so timing and locators use the same playback origin.

Sometimes both interpretations fit. If they describe the same positions within one source frame, either gives the same result. If they imply different positions, you receive an ambiguity error rather than a guessed start time. These checks support the two observed representations; they do not make arbitrary clip edits or every possible document layout supported.

## Failures and ownership

If a clip or reference is unsupported, you receive an exception. Any readers opened during that attempt are released automatically. Reading arrangement audio creates no transport and changes no existing song.

You can move the returned `song` into playback when the rest of the import is ready. As with other prepared songs, its readers decode small chunks as needed rather than loading complete stems into memory.
