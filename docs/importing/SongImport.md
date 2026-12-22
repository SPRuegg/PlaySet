# SongImport

`import_song()` prepares audio and timing from an external song file. You receive one complete result before deciding whether to replace the song you already have open.

## Importing a song

Declared in `src/importing/song_import.hpp`:

```cpp
auto imported = playset::import_song("/Music/Example Song/MultiTrack.als");
```

The entry point currently accepts `.als` files. It reads the document and its original tempo map, resolves and opens the arrangement stems, aligns the required timing, and derives sections from optional named locators. Reading tempo first lets it compare clip ranges in seconds even when their boundaries are written in beats. Callers do not need to navigate XML or coordinate those steps themselves.

| Field | What you get |
| --- | --- |
| `source_file` | The canonical absolute path of the imported file. |
| `audio` | Opened stem readers with their shared sample rate and song duration. |
| `timing` | Playback-relative tempo, meter, locators, and section definitions. |
| `warnings` | Details about optional locator data that was skipped. |
| `artwork` | Optional owned PNG data attached by project-folder importing. |

See [AbletonAudio](ableton/AbletonAudio.md), [AbletonTiming](ableton/AbletonTiming.md), and [AbletonLocators](ableton/AbletonLocators.md) for the supported source layouts and validation rules.

Direct `.als` importing leaves `artwork` empty. [Project-folder importing](ableton/AbletonProject.md) discovers a cover image alongside the selected set and attaches it without changing audio or timing.

## Ownership and playback

The result owns its audio readers and timing values. The parsed document is released before the function returns. Moving the audio into a transport does not invalidate the timing you keep alongside it:

```cpp
auto transport = std::make_unique<playset::Transport>(std::move(imported.audio));
```

Constructing the transport leaves playback stopped at position zero. Track and master controls use their normal defaults; the importer does not restore the source application's mixer settings. Track order follows the arrangement's audio tracks, and playback track names come from their source filenames.

Reading, parsing, and preparing audio are blocking operations. Call this entry point on a control or loading thread, never from the audio callback. It creates no audio output device, starts no playback, and writes no files.

## Failed imports

An invalid document, unsupported clip layout, missing stem, incompatible collection, or missing required timing raises an exception. Readers opened during the attempt are released automatically. Optional malformed locators instead produce warnings, allowing valid audio and timing to remain usable.

The importer does not receive or modify your current transport. Create any replacement transport successfully before releasing the current song. The [console](../console/AbletonImport.md) follows that order so a failure preserves the current song, settings, and position.
