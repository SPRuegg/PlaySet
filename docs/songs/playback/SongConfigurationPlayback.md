# Restoring a song configuration

`restore_song_configuration()` prepares and verifies a saved song's stems, then returns a new transport with its mixer settings restored. Playback starts stopped at the beginning, so you decide when to press Play.

## Definition

Declared in `src/songs/playback/song_configuration_playback.hpp`:

```cpp
[[nodiscard]] std::unique_ptr<Transport> restore_song_configuration(
    const SongConfiguration &song,
    Transport::OutputFactory output = make_audio_output,
    VolumeSmoothing smoothing = VolumeSmoothing::exponential,
    SongSourceScope scope = SongSourceScope::complete_folder);
```

Link your target to `PlaySet::SongPlayback`. This adapter connects the song format to playback; `PlaySet::Songs` still lets you read and save configuration data without creating a transport.

## Loading a saved configuration

```cpp
#include "songs/files/song_file.hpp"
#include "songs/playback/song_configuration_playback.hpp"

const auto configuration = playset::read_song_configuration(file);
auto transport = playset::restore_song_configuration(configuration);
```

Reading checks the document first. Restoration then resolves `stemFolder` and opens the audio directly inside that folder using [prepare_stems()](../../audio/loading/PreparedSong.md#example). Every saved track must be present, and the folder's WAV or M4A track list must match the configuration. Unrelated files with other extensions are ignored.

That is the default `SongSourceScope::complete_folder` behavior. When restoring an in-memory selection, you can pass `SongSourceScope::configured_tracks` as the fourth argument instead. It opens only the filenames recorded in the configuration and leaves other files out. [SongSet](../../set/SongSetPlayback.md) uses this scope so an entry can return to its chosen stems without rediscovering the folder. Both scopes check every selected source, its fingerprint, and whether its file changed during preparation. An unsupported scope value is rejected.

The normal source requirements still apply: use WAV or M4A throughout the selected collection, with matching sample rates and mono or stereo sources. Playback keeps the original sample rate and uses the longest stem's duration. It does not resample the sources to a fixed rate.

If the source folder has moved or the files have been renamed, use [relinked restoration](../relinking/SongConfigurationRelink.md#restoring-playback) to verify a replacement folder and receive updated source locations alongside stopped playback. Regular restoration keeps the saved filename assignments; it does not search for replacements on its own.

A folder symlink is accepted after resolving it. Each track must resolve to its own saved filename directly inside that canonical folder. A file link that points elsewhere or gives an existing source a second name is rejected.

## Checking the audio

Restoration calculates the collection fingerprint and compares it with the saved value. It also checks each included track's individual fingerprint against the file assigned to that track. This second check matters when two filenames have been swapped: the collection can still match, but the saved settings would otherwise follow the wrong audio.

Separate files containing identical audio keep their separate settings. Click and guide references follow the [reference exclusion rules](../../audio/fingerprinting/StemCollection.md#reference-tracks). Their fingerprint stays `null`, so you can replace their audio without changing the musical collection's identity. They must still exist and meet the source requirements before the song can load.

Before preparing playback, restoration records every source's file identity, size, and modification and change timestamps, including reference files. It checks those values again after fingerprinting and after output setup. If a source changes or is replaced along the way, loading fails instead of approving a fingerprint for different audio than the playback readers opened.

These checks have the same [sampling limits](../../audio/fingerprinting/StemFingerprint.md#cost-and-limits) as fingerprint inspection. They identify sampled content rather than proving every byte is unchanged. Successful verification is not a continuous check on files during playback.

## Restoring the mixer

The transport's track order follows the configuration's track array, even when that order differs from filename sorting. Each source receives its own saved volume, mute, and solo state. Multiple saved solos are restored together, and a muted track stays muted even if it is also soloed.

Master volume and mute are restored too. Requested levels are kept separately from mute, including zero volume and the stored level of a muted track. The output applies these settings before playback begins. Live edits then use exponential smoothing by default; you can pass `VolumeSmoothing::linear` when constructing the restored transport if you need that strategy instead.

The transport uses numeric track IDs in this restored order. The persistent song and track IDs remain in your configuration; restoration does not rename, regenerate, or modify them. Keep that configuration when you need its saved identity.

## Keeping a name and key alongside playback

Your configuration keeps its optional `name` and `key` after restoration. Read those values from the configuration when you need them; they do not belong to the audio transport. Missing values stay absent instead of being replaced by the source filename or folder name.

Pass that configuration to `SongConfigurationCapture(*transport, configuration)` when you save later mixer edits. It keeps the supplied text while capturing the current levels, mute states, and solo selections. Invalid metadata rejects restoration before sources or output are opened, leaving your current song alone.

## Keeping timing alongside playback

Your configuration keeps its optional tempo map, time signatures, and sections after restoration. Use `restore_song_timing(configuration.timing)` to get a runtime view for displaying or inspecting them. Missing timing stays missing, and positions remain relative to the beginning of playback.

The transport handles audio and mixer state; it does not take ownership of the configuration's timing. Keep the configuration alongside it. When you want to save later mixer edits, create `SongConfigurationCapture(*transport, configuration)` so its timing and persistent IDs stay with those updated settings.

Restoration validates supplied timing before preparing sources or creating output. Invalid timing throws as configuration data, rather than asking you to relink stems, and leaves your current song untouched.

## Keeping artwork alongside playback

Your configuration also keeps any embedded artwork. Its `artwork` value owns the PNG bytes and dimensions, so you can display the cover without reopening the original image file. Keep the configuration alongside your transport, and pass it to `SongConfigurationCapture` when you want to retain the cover while capturing new mixer settings.

Restoration validates supplied artwork before opening sources or creating output. Invalid embedded artwork is a configuration error; choosing a replacement stem folder does not fix it. A configuration without artwork remains valid and does not acquire a cover from another song.

## Keeping the current song on failure

```cpp
current = playset::restore_song_configuration(configuration);
```

If `current` is a `std::unique_ptr<Transport>`, this assignment replaces it only after restoration returns successfully. Invalid settings, unavailable folders, missing or invalid stems, fingerprint mismatches, and output initialization failures throw before the assignment takes place. Your current transport keeps its settings and playback position and can continue playing.

Source validation and fingerprint checks finish before the new output is created. A failed attempt returns no partial transport and does not write or delete any files. Restoration itself never calls Play or changes a transport you already own.

If a valid configuration’s sources cannot be opened or verified, restoration throws `SongSourceError`, which derives from `std::runtime_error`. You can catch it separately when you want to ask for replacement stems. Invalid configuration data and output setup failures keep their ordinary exception types, so you can report those without suggesting a different stem folder.

Call this function on your control thread, outside the audio callback. It performs blocking file access, fingerprint calculations, initial buffering, and output setup. You can provide an output factory for a different playback output or for silent testing.

## Tests

`test/song_playback_test.cpp` uses synthetic WAV, AAC, and ALAC sources with silent output. It checks saved-file round trips, track order, duplicate audio, timing and artwork preservation through reopening and relinking, requested mixer settings, additive solos, master mute, and the first rendered levels. It also checks reference replacements, relocated sources, folder aliases, invalid audio, missing files, extra stems, sample-rate mismatches, swapped filenames, fingerprint mismatches, and output failures.

Failure checks keep an existing transport playing and verify that its position, settings, and output remain intact. These tests do not open an audio device.

`test/song_source_change_test.cpp` replaces a file after its playback reader opens, before fingerprinting starts. The replacement matches the saved fingerprint, but the load must still fail because the reader holds the earlier file. It checks both source scopes and controls that preparation boundary without adding a hook to the public API.
