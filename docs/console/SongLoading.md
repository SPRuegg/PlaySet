# Song loading

Use `open` in the [transport console](Transport.md) to load a saved `.plsong` and restore its mixer settings, available timing, and embedded artwork. You can also start the console directly from that file.

## Starting from a saved song

```sh
./build/PlaySet --transport "/Documents/Songs/Example Song.plsong"
```

The console reads the configuration, opens and verifies its stems, and creates stopped playback at the beginning. You do not need to choose the stem folder again; its location comes from the file.

Startup prints `Opened` followed by the absolute file path, then the command list. Enter `tracks` to see the restored track order, volumes, mute flags, and solos. Enter `status` to see the requested master settings. Enter `timing` to see its saved tempo and time signatures, or `sections` for named ranges. Enter `artwork` to check the saved cover's dimensions and PNG byte count. Nothing plays until you enter `play`.

If the configuration or its audio cannot be loaded, startup prints an error and exits. It does not open an incomplete console or change the saved file.

## Opening another song

```text
pause
open "/Documents/Songs/Another Song.plsong"
tracks
status
```

You can pass an absolute path or one relative to the console's working directory. Include `.plsong`; the extension ignores letter case. Paths containing spaces need double quotes. Inside quotes, use `\"` for a literal double quote and `\\` for a literal backslash.

Open works while stopped, paused, or ended. While playing, it asks you to pause or stop first and keeps the current song playing. A successful open prints `Opened` with the file path and `(stopped)`. The newly loaded song starts at position zero.

Track IDs shown by `tracks` are numeric playback IDs for the loaded order. A saved configuration can use a different order than filename sorting, so check that listing before changing a track's settings. Its persistent song and track IDs stay in the saved configuration. Saved tempo and time-signature changes keep their playback-relative positions. Sections keep their IDs, order, and boundaries, including repeated names. A song without timing clears the previous song's maps and sections rather than inheriting them.

## Editing and saving again

```text
open "Example Song.plsong"
volume 0 0.5
master-volume 0.75
save
```

Opening successfully makes that file the destination for `save`. Your saved song ID, track IDs, and source associations stay the same when you update it. Optional name, key, timing, sections, and artwork stay with those settings; missing values are not filled in. `save-as "Another Mix.plsong"` keeps those identities while choosing a different destination for later saves.

Loading itself does not save or delete anything. Opening another song replaces your in-memory edits without an unsaved-changes prompt, so call `save` first when you want to keep them.

## Restoring artwork

An embedded cover is read from the configuration itself. Opening does not need the original artwork file or search for a new image. Its PNG bytes and dimensions stay available through `artwork` and are retained when you save again.

If the song has no artwork, you see `No artwork is available for this song.` The previous song's cover is cleared. Invalid embedded image data produces a loading error and leaves the current song unchanged.

## Failed opens

A missing or unreadable file, invalid configuration, unavailable stem folder, missing or invalid audio, or fingerprint mismatch produces an error and leaves the command loop running. New output setup can also fail without replacing your current song. You can fix the problem and try `open` again.

The current song keeps its settings, timing, sections, artwork, position, and remembered save destination when Open fails. A failed first Open does not establish a destination. Neither the rejected file nor its source audio is deleted or rewritten.

The [restoration API](../songs/playback/SongConfigurationPlayback.md) handles source verification and mixer restoration. Click and guide audio stays excluded from musical fingerprints, but those reference files must still be present and readable. Their replacements must use the song's format and sample rate.

Reading, verification, and initial buffering run on the console's control thread. Open does not cache fingerprints between attempts.

## Tests

`test/song_load_console_test.py` drives the real console with silent output. It checks startup loading, quoted paths, saved track order, persistent IDs, mixer restoration, Save and Save As after Open, repeated load/save cycles, invalid commands, missing sources, fingerprint mismatches, and the playback guard. It also checks that rejected files remain on disk and that failed opens keep the previous save destination.

These tests create their own source audio and configurations in temporary folders. They do not open an audio device.
