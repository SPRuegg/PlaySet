# Song relinking

When a saved song's stem folder has moved, use its `.plsong` file and the replacement folder to reconnect the sources. The old folder does not need to exist. Your track order, persistent IDs, volumes, mute flags, solo selections, master settings, optional timing, and artwork stay with the song.

## Starting with a replacement folder

You can start the console directly with a replacement, even when opening the saved song normally would fail:

```sh
./build/PlaySet --relink "/Songs/Example.plsong" "/Music/Replacement Stems"
```

The song loads stopped at the beginning. Enter `tracks` to check the assignments, and `timing` or `sections` to inspect saved timing. Enter `play` when you are ready.

## Replacing the current song

If you already have a console open, enter:

```text
relink "/Songs/Example.plsong" "/Music/Replacement Stems"
```

Put paths containing spaces in double quotes. Supply both the saved file and replacement folder, even when you want to relink the song already loaded.

The console checks the replacement before adopting it. If anything fails, you keep your current song, playback position, mixer settings, timing, sections, artwork, and save destination. Playback can continue while the replacement is checked. A successful request replaces the current song with the saved configuration, stopped at the beginning; unsaved edits to the previous song are not carried over.

## Matching the sources

Musical stems can have new filenames. Their fingerprints determine which saved track each file belongs to. If several stems have the same fingerprint, matching filenames help keep them separate. If the remaining assignments are ambiguous, you get an error instead of settings being assigned arbitrarily.

Click and Guide are matched separately and must keep recognizable reference names. You can replace their audio, provided it meets the loader's requirements and the assignment is unambiguous. See [Song configuration relinking](../songs/relinking/SongConfigurationRelink.md) for the matching rules and supported reference names.

## Saving the new locations

Relinking alone does not write to disk. You can inspect the result and play it before deciding to save.

Enter `save` to update the `.plsong` file you supplied to Relink. Enter `save-as` to write a separate file instead:

```text
save-as "/Songs/Relinked Example.plsong"
```

Your next `save` updates the last successful destination. A failed Save As keeps the previous destination. Both commands capture your current mixer settings together with the replacement folder and filenames, preserving the song and track IDs. You can then open the saved file normally with `--transport` or `open`.

Your tempo map, time-signature changes, sections, and embedded cover stay with the song when you relink or save again. Section IDs, repeated names, and boundaries keep their original values. After reopening, use `timing`, `sections`, and `artwork` to inspect them. The cover does not depend on its original file and is not replaced by an image in the replacement stem folder.

If you quit without saving, the file keeps its previous source locations. See [Song saving](SongSaving.md) for details about failed writes and source checks.
