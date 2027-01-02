# SongConfigurationCapture

`SongConfigurationCapture` lets you capture a loaded song's source references and requested mixer settings while keeping its supplied name, key, timing, and artwork. Keep one capture object for the configuration you are working on, and call `capture()` whenever you need its current values without changing playback.

It produces a [SongConfiguration](../configuration/SongConfiguration.md) in memory. It does not write a file or start playback.

## Definition

Declared in `src/songs/playback/song_configuration_capture.hpp`:

```cpp
class SongConfigurationCapture {
public:
  SongConfigurationCapture(Transport &transport,
                           const std::filesystem::path &stem_folder,
                           SongConfigurationTiming timing = {},
                           std::optional<SongArtwork> artwork = std::nullopt);
  SongConfigurationCapture(Transport &transport, const SongConfiguration &song);
  SongConfigurationCapture(const SongConfigurationCapture &) = delete;
  SongConfigurationCapture &operator=(const SongConfigurationCapture &) = delete;
  [[nodiscard]] SongConfiguration capture();
};
```

The implementation lives in `src/songs/playback/song_configuration_capture.cpp`. Link your target to `PlaySet::SongCapture` to use it. That adapter connects the configuration format to playback; the `PlaySet::Songs` format target remains usable without a transport.

## Creating a capture object

```cpp
#include "songs/playback/song_configuration_capture.hpp"
#include "playback/transport/transport.hpp"

playset::SongConfigurationCapture capture(transport, "/Tracks/Song/Stems");
const auto configuration = capture.capture();
const auto text = playset::serialize_song_configuration(configuration);
```

Pass your loaded transport and the folder its sources came from. The constructor resolves the folder to its canonical path and checks it against the transport's stored source paths. A different folder is rejected even if it contains copies of the same audio. A symbolic link to the correct folder is accepted after resolving it.

The source files must be direct children of that canonical folder. File links whose resolved targets live elsewhere are rejected because those targets cannot be represented as direct filenames within the chosen folder.

The constructor keeps a reference to your transport rather than taking ownership. Keep the transport alive for the capture object's lifetime. The capture object cannot be copied.

## Keeping identities stable

Creating the object assigns a random UUID to this song configuration. The macOS helper uses the system UUID functions. Each loaded track also receives an ID such as `track-0`, assigned once from its initial track ID.

Repeated captures keep those song and track IDs. Changing mixer settings, pausing, seeking, stopping, and replaying do not replace them. Each call returns a separate configuration, so later edits do not change a result you already received.

Creating another capture object from a stem folder starts a separate configuration with a new song ID. Keep your existing capture object when you want to update the same configuration. The persistent IDs belong to this object; they are not new fields or file-format responsibilities inside the transport.

After [restoring a saved configuration](SongConfigurationPlayback.md), use the other constructor to continue that same configuration:

```cpp
playset::SongConfigurationCapture capture(*transport, configuration);
```

This keeps the saved song ID, each persistent track ID, the expected collection and individual fingerprints, and any supplied name, key, timing, and artwork. Missing timing collections stay missing; explicitly empty sections stay empty. The constructor checks the configuration and matches its source filenames and order to the transport. It does not fingerprint the audio itself; restore and verify the song first. Later `capture()` calls check those saved fingerprints before returning updated mixer settings.

## Keeping a name and key

Pass a configuration containing your supplied values to the configuration constructor:

```cpp
configuration.name = "Example Song";
configuration.key = "F♯ minor";
playset::SongConfigurationCapture continuing(transport, configuration);
```

You can do this with a freshly captured configuration as well as one read from disk. If you are adding values to an older configuration, first set `schema_version` to `song_schema_version`. You do not need timing or artwork to keep a name or key.

The capture object keeps its own copies. Changing the supplied configuration or an earlier result does not change later captures. Each capture keeps the exact text alongside your current mixer settings; it does not infer a name from the folder, identify a key from the audio, or transpose anything.

Creating a capture from only a transport and stem folder starts without a name or key. Continuing an older configuration without those fields keeps them absent. Invalid supplied text is rejected when you construct the capture, without replacing or restarting playback. The [configuration format](../configuration/SongConfiguration.md#optional-name-and-key) describes the text rules and limits.

## Keeping imported timing

When you have imported timing, pass it when creating the capture object:

```cpp
playset::SongConfigurationCapture capture(
    transport, stem_folder, playset::capture_song_timing(imported.timing));
```

`capture_song_timing()` copies the available tempo map, time signatures, and sections into the saved representation. It leaves out empty runtime collections and raw locators. Section IDs, repeated names, ordering, and playback-relative boundaries stay as supplied. Invalid supplied timing throws rather than being repaired or replaced with defaults.

The capture object owns its timing copy. Changing the imported result or an earlier captured configuration does not change later captures. Mixer edits, Pause, Stop, and Seek do not shift timing positions or regenerate section IDs.

After reopening or relinking a saved song, pass its configuration to the configuration constructor. That keeps the saved timing alongside its identity while future captures collect current mixer settings. Every captured result uses the current document schema version, including when you continue a version `1` configuration without timing.

Timing stays alongside the configuration; it is not stored in the audio transport. You can still create a capture object with only a transport and stem folder for a song without timing.

## Keeping artwork

When you have a normalized cover image, pass it alongside the timing when creating your capture object:

```cpp
playset::SongConfigurationCapture capture(
    transport, stem_folder,
    playset::capture_song_timing(imported.timing), imported.artwork);
```

The artwork argument is optional. The constructor validates a supplied cover and keeps its own copy of the PNG bytes and dimensions. You can release the imported result or remove the original image file afterward; later captures keep the same cover.

After reopening or relinking a saved song, pass its configuration to the configuration constructor. That retains its embedded artwork with the song's identity and timing. Each capture returns an independent copy, so editing a returned value does not alter the cover kept by the capture object.

Artwork does not affect stem fingerprints, mixer settings, or playback position. Capturing does not search the source folder for a new cover. A song without artwork stays without it, even if another capture object has a cover.

## Capturing mixer settings

`capture()` first reads the requested track and master settings on the transport's control thread, before calculating fingerprints. It keeps volume, mute, and solo separately, including the stored volume of a muted track and every member of an additive solo selection. Click and guide references keep their settings too.

The result contains requested values rather than the temporary gains reached during smoothing. Capture does not pause, seek, rebuild the output, or move any playback reader. As with reading the transport's snapshot directly, it can recognize an already finished song as `ended` or report a background playback failure.

The source bindings stay tied to the loaded tracks. Adding another file to the folder does not add a track to the capture; load that file into a transport before treating it as part of a song.

## Fingerprints and failures

For a new configuration, the first successful capture establishes the expected collection and individual fingerprints. For a restored configuration, those values come from the saved document. Each call recalculates the fingerprints for those same loaded source paths and rejects a collection mismatch or a changed per-track assignment. It does not reuse a cached hash without checking the sources again.

Each included track receives its individual fingerprint by source path, so identical audio in separate files keeps separate track records and settings. Click and guide references follow the [collection exclusion rules](../../audio/fingerprinting/StemCollection.md#reference-tracks): they carry `null` individual fingerprints and do not affect collection identity when their audio changes. Those excluded reference files are not revalidated by capture.

A missing, unreadable, invalid, or changing included source makes capture throw. A sampled mismatch also throws instead of silently adopting different musical stems as the same configuration. These checks have the same [sampling limits](../../audio/fingerprinting/StemFingerprint.md#cost-and-limits) as the fingerprint API.

An unsuccessful capture returns no partial configuration, does not establish a new expected fingerprint, and does not change the song ID or mixer settings. You can fix the source problem and try the same capture object again.

## Calling safely and testing

Create and use the object on the transport's control thread. Fingerprinting performs blocking file access and uses its own readers, while the audio thread continues independently. Do not call it from an audio callback or from a second thread that could race with control changes.

`test/song_capture_test.cpp` uses silent test output. It checks live requested settings, additive solos, muted volumes, master controls, reference settings, duplicate stems, stable IDs, restored configurations, imported and partial timing, repeated section names, independent name, key, timing, and artwork copies, missing original cover files, metadata validation, saved fingerprint baselines, folder validation, failed-capture recovery, and that capture leaves playback running at its existing position. It never opens an audio device.
