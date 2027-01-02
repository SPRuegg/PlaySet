# Relinking a song configuration

`relink_song_configuration()` lets you use a replacement stem folder without requiring the original folder to be available. It verifies the replacement and returns a copy of your configuration with the new folder and filenames. Your song ID, track IDs, track order, fingerprints, mixer settings, optional name, key, timing, and embedded artwork stay the same.

## Definition

Declared in `src/songs/relinking/song_configuration_relink.hpp`:

```cpp
[[nodiscard]] SongConfiguration relink_song_configuration(
    const SongConfiguration &song,
    const std::filesystem::path &replacement_folder);
```

Link your target to `PlaySet::Songs`. This operation checks sources and returns configuration data; it does not create or change playback.

## Choosing replacement sources

```cpp
#include "songs/files/song_file.hpp"
#include "songs/relinking/song_configuration_relink.hpp"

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

These checks use the existing [sampled fingerprint policy](../../audio/fingerprinting/StemFingerprint.md). They verify that sampled identity, rather than comparing every byte of the audio.

## Replacing Click and Guide

References follow the same [filename rules](../../audio/fingerprinting/StemCollection.md#reference-tracks) used for fingerprint exclusions. Click, Click Track, and Click Group belong to the Click family. Guide, MD Cues, MD Custom, and MD My Voice belong to the Guide family. Case, whitespace, and trailing numbers are normalized when identifying the family.

References do not receive musical fingerprints. You can replace their audio, but every replacement must still open and meet the collection's format and sample-rate requirements. The number of references in each family must match the saved configuration.

Matching filenames distinguish multiple references within a family. A single remaining Guide can be paired with a differently named Guide-family replacement, for example. Several unmatched Guide or Click references are ambiguous and require recognizable matching filenames. Relinking does not use their musical content to guess a role.

A musical stem must keep a non-reference name. Renaming one to a reference name changes the collection's inclusion rules. A saved track without a fingerprint must likewise have a recognizable reference name.

## Restoring playback

Use `restore_relinked_song_configuration()` when you want both the updated configuration and playback ready to use. It is declared in `src/songs/relinking/song_configuration_relink_playback.hpp`:

```cpp
struct RelinkedSongConfiguration {
  SongConfiguration configuration;
  std::unique_ptr<Transport> transport;
};

[[nodiscard]] RelinkedSongConfiguration restore_relinked_song_configuration(
    const SongConfiguration &song,
    const std::filesystem::path &replacement_folder,
    Transport::OutputFactory output = make_audio_output,
    VolumeSmoothing smoothing = VolumeSmoothing::exponential);
```

Link this adapter through `PlaySet::SongPlayback`:

```cpp
#include "songs/relinking/song_configuration_relink_playback.hpp"

auto candidate = playset::restore_relinked_song_configuration(saved, replacement_folder);
```

`candidate.configuration` contains the verified locations, and `candidate.transport` is stopped at the beginning. Its numeric track order matches that configuration's track array, keeping the persistent track IDs associated with the correct sources. Volumes, mute, additive solo selections, and master settings are restored before you start playback. Muted tracks stay muted even when soloed.

The adapter keeps the playback readers opened during verification and orders them by the saved tracks. It does not reopen them or calculate the collection fingerprint a second time. It also rechecks every source's file identity after output setup, so a reference or musical file replaced during that setup rejects the candidate.

Keep your current song until this call succeeds, then adopt the returned configuration and transport together. Matching failures, invalid audio, ambiguous assignments, output failures, and source changes throw without changing an existing configuration or transport. You can supply a different output factory or smoothing strategy, just as with regular restoration.

## Keeping changes separate from saving

The input configuration and saved file are not modified. A failed check throws without returning a partial configuration or writing anything. Successful relinking only changes the returned copy's `stem_folder` and track filenames. Tempo points, time-signature changes, section IDs, repeated names, order, and boundaries stay as saved; relinking does not shift or rebuild them. Embedded artwork keeps its PNG bytes and dimensions too, without consulting the original image file or looking for a new cover in the replacement folder.

Keep that copy in memory until you explicitly save it with `save_song_configuration()`. Relinking does not update the original file automatically.

For playback edits, create a `SongConfigurationCapture` using the returned transport and configuration. Passing the configuration preserves the persistent song and track IDs, optional name, key, timing, and artwork, and binds future saves to the new filenames. Capture the current mixer settings when you save, rather than writing an earlier copy of those settings. Renamed stems and a differently named replacement folder do not rename the song or change its key.

Before opening the replacement readers, the operation records every file's identity, size, and modification and change timestamps. It checks those records after fingerprinting and assignment, including the unhashed references. A file replaced or changed during the operation rejects the result. This is not a continuous check on files after the call returns.

Call this function on a control or worker thread, outside the audio callback. It performs blocking file access and fingerprint calculations.

For terminal usage, see [Song relinking](../../console/SongRelinking.md). You can supply the saved file and replacement folder at startup or use `relink` in an existing console. Neither command writes the new locations until you save.
