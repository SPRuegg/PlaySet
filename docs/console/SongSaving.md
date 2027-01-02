# Song saving

Use `save-as` and `save` in the [transport console](Transport.md) to keep the loaded song's source references, current mixer settings, available timing, and artwork in a `.plsong` file.

## Your first save

After starting the console with your stem folder, Live Set, or project folder, enter:

```text
volume 0 0.5
master-volume 0.75
save-as "Example Song.plsong"
```

The console captures your current settings, calculates the stem fingerprints, and writes the configuration. A successful save prints `Saved` followed by the absolute destination path. The source folder comes from the transport's loaded source paths; you do not choose the stems again when saving.

You can use an absolute path or a path relative to the console's working directory. Include the `.plsong` extension, and create the parent folder beforehand. Paths containing spaces need double quotes. Inside quotes, use `\"` for a literal double quote and `\\` for a literal backslash.

## Updating the file

After your first successful Save As, enter:

```text
mute 0 on
volume 0 0.25
save
```

This updates the remembered file with your latest requested settings. The stored volume stays `0.25` even though the track is muted. Track volume, mute, solo, master volume, and master mute are all captured independently.

`save` takes no arguments. A successful [Open](SongLoading.md) also selects that file as your destination. If you have neither opened a saved configuration nor successfully chosen a destination yet, it asks you to use `save-as` first without writing anything.

## Choosing another destination

```text
save-as "Another Mix.plsong"
save
```

The successful Save As changes the destination used by later `save` commands. It keeps the same song and track IDs because you are writing the current configuration to another path. The earlier file stays as it was unless you choose that path again.

Both commands replace an existing regular file at the chosen destination. They use the [safe saving API](../songs/files/SongFile.md), which writes a unique temporary file before replacing the destination.

If Save As fails, the previous successful destination stays selected. A failed first Save As leaves no destination selected. Errors go to the error stream, and the console keeps accepting commands.

## Keeping a name and key

When you open a configuration with a supplied song name or key, Save and Save As retain that exact text alongside your current mixer settings. Reopening or relinking does not replace it with a source filename or folder name. A song without either value stays without it.

Supply these optional fields through the shared configuration API or in a valid [song configuration](../songs/configuration/SongConfiguration.md#optional-name-and-key).

## Keeping timing and sections

An imported song's tempo map, time-signature changes, and sections are saved with its mixer settings. You can inspect them with `timing` and `sections` before saving or after reopening the `.plsong`.

```text
import "/Music/Example Song/MultiTrack.als"
timing
sections
save-as "Example Song.plsong"
```

Import selects a new song and clears the previous save destination. Use Save As for its first save; later Save commands update that destination. You can also start the console directly from the Live Set or project folder and save it the same way.

Tempo interpolation, section IDs, repeated names, order, and playback-relative positions stay as supplied. Pause, Stop, and Seek do not shift the saved timeline. Reopening and saving again preserves any missing timing collections too; a stem-only song does not acquire a guessed tempo or time signature.

## Keeping artwork

When the loaded song has a cover, Save and Save As embed its normalized PNG bytes and dimensions in the configuration. Enter `artwork` to check the image held by the console:

```text
artwork
save-as "Example Song.plsong"
open "Example Song.plsong"
artwork
```

The two artwork readings should report the same dimensions and byte count. Reopening uses the embedded image, so you can remove or move the original cover file after saving. Later saves keep that image alongside your current mixer settings and timing. Saving does not search for a replacement cover in the stem folder.

A song without artwork stays valid and leaves the optional field out. Invalid embedded artwork rejects an Open before replacing your current song; your cover and save destination remain available. Artwork does not contribute to stem fingerprints or change mixer settings. [SongConfiguration](../songs/configuration/SongConfiguration.md#optional-artwork) explains the image and file-size limits.

## Source checks and playback

For newly loaded stems or an imported song, the console creates one [SongConfigurationCapture](../songs/playback/SongConfigurationCapture.md) when saving is first requested and reuses it for later saves. The first successful capture establishes its expected fingerprints. Opening a saved configuration instead keeps its existing song and track IDs and uses its saved fingerprints as the baseline. Later saves recalculate those fingerprints and reject a collection mismatch or changed per-track assignment. Choosing another destination does not reset that source check.

Click and guide references keep their mixer settings but stay excluded from collection identity. Identical musical stems remain separate tracks with separate IDs and settings.

You can save while stopped, paused, or playing. The commands do not pause playback, seek, or change mixer settings. Fingerprinting and writing can take time on the console's control thread while audio rendering continues independently. Saved volumes are your requested settings, rather than the current level of a smoothing transition.

The remembered destination and capture object belong to the loaded song in the current console invocation. Leaving the console releases that state. Starting another session from a stem folder begins without a selected destination; starting from a `.plsong` selects that file. A successful Open switches both the capture and destination to the newly loaded song. A failed Open keeps both as they were. Successful importing starts a new configuration and clears the destination; failed importing keeps the previous configuration and destination.

## Testing

`test/song_save_console_test.py` sends commands to the real console using silent test output. It checks saved settings, reference records, duplicate audio, stable IDs, Save As destination changes, failed saves, quoted and relative paths, source mismatches, and preservation of stopped, paused, and playing states. These tests write only inside their temporary folders and never open an audio device.

`test/song_timing_console_test.py` checks imported tempo ramps and time-signature changes, repeated section names, Save and Save As, reopening, partial and legacy timing, relinking renamed sources, and keeping the current song after failed loads or saves. The fixtures and audio are generated inside temporary folders.

`test/song_artwork_console_test.py` checks saving imported project artwork, repeated Save and Save As, reopening after removing the original image, renamed replacement stems, songs without artwork, and preserving the current song after invalid loads or failed saves. It generates its own PNG and audio fixtures and uses silent output.

`test/song_metadata_console_test.py` checks supplied names and keys through Save, Save As, reopening, and relinking renamed stems. It also checks independently missing values and that failed loads or saves keep the current metadata, playback position, and save destination.
