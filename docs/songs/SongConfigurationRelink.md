# Relinking a song configuration

`relink_song_configuration()` lets you use a replacement stem folder without requiring the original folder to be available. It verifies the replacement and returns a copy of your configuration with the new folder and filenames. Your song ID, track IDs, track order, fingerprints, and mixer settings stay the same.

## Definition

Declared in `src/songs/song_configuration_relink.hpp`:

```cpp
[[nodiscard]] SongConfiguration relink_song_configuration(
    const SongConfiguration &song,
    const std::filesystem::path &replacement_folder);
```

Link your target to `PlaySet::Songs`. This operation checks sources and returns configuration data; it does not create or change playback.

## Choosing replacement sources

```cpp
#include "songs/song_file.hpp"
#include "songs/song_configuration_relink.hpp"

const auto saved = playset::read_song_configuration(file);
const auto relinked = playset::relink_song_configuration(saved, replacement_folder);
```

Choose a folder containing the song's audio files directly. Other file extensions and nested folders are ignored. The replacement must have the same number of tracks, including Click and Guide references. It must also meet the existing audio requirements: WAV throughout or M4A throughout, matching sample rates, supported channel counts, and readable audio.

Track counts and reference counts are checked before decoding or fingerprinting. Source validation then runs before calculating fingerprints. The saved format does not contain source durations, so there is no saved longest duration to compare. A changed musical stem duration is covered by fingerprint verification.

A folder alias is accepted and stored as its canonical location. Each audio file must resolve to its own filename directly inside that folder. File links that rename another source or point outside the folder are rejected.

## Matching musical tracks

The replacement's collection fingerprint must match the saved collection. Each musical track is then associated with a replacement file using its saved individual digest. A filename is not required to stay the same, and a file with a familiar name cannot override a different digest.

For example, if Bass and Piano have exchanged filenames, their saved settings still follow the verified audio. Sorting the replacement folder differently also leaves your saved track order unchanged.

Separate files with identical digests remain separate tracks. Within a group of identical digests, exact matching filenames resolve the assignments first. If one saved track and one candidate remain, they can be paired. If several remain, relinking reports ambiguity instead of guessing which settings belong to which file. Keep enough original filenames to distinguish those tracks.

These checks use the existing [sampled fingerprint policy](../audio/fingerprinting/StemFingerprint.md). They verify that sampled identity, rather than comparing every byte of the audio.

## Replacing Click and Guide

References follow the same [filename rules](../audio/fingerprinting/StemCollection.md#reference-tracks) used for fingerprint exclusions. Click, Click Track, and Click Group belong to the Click family. Guide, MD Cues, MD Custom, and MD My Voice belong to the Guide family. Case, whitespace, and trailing numbers are normalized when identifying the family.

References do not receive musical fingerprints. You can replace their audio, but every replacement must still open and meet the collection's format and sample-rate requirements. The number of references in each family must match the saved configuration.

Matching filenames distinguish multiple references within a family. A single remaining Guide can be paired with a differently named Guide-family replacement, for example. Several unmatched Guide or Click references are ambiguous and require recognizable matching filenames. Relinking does not use their musical content to guess a role.

A musical stem must keep a non-reference name. Renaming one to a reference name changes the collection's inclusion rules. A saved track without a fingerprint must likewise have a recognizable reference name.

## Keeping changes separate from saving

The input configuration and saved file are not modified. A failed check throws without returning a partial configuration or writing anything. Successful relinking only changes the returned copy's `stem_folder` and track filenames.

Keep that copy in memory until you explicitly save it with `save_song_configuration()`. Relinking does not update the original file automatically.

Before opening the replacement readers, the operation records every file's identity, size, and modification and change timestamps. It checks those records after fingerprinting and assignment, including the unhashed references. A file replaced or changed during the operation rejects the result. This is not a continuous check on files after the call returns.

Call this function on a control or worker thread, outside the audio callback. It performs blocking file access and fingerprint calculations.
