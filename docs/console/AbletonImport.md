# Ableton importing

You can start the transport console from an `.als` file or a project folder, or import either while another song is open. The console prepares its stems and timing, then leaves playback stopped.

## Starting from a Live Set

```sh
./build/PlaySet --transport "/Music/Example Song/MultiTrack.als"
```

You do not need to select the stem folder separately. The importer resolves the audio references in the set, preserving arrangement track order and the stems' original sample rate. The console prints the canonical source path after importing succeeds. Nothing plays until you enter `play`.

Track and master volumes begin at `1`, with mute and solo off. These settings are independent of the song that was previously open and the mix saved in the source set.

## Starting from a project folder

```sh
./build/PlaySet --transport "/Music/Example Song"
```

When the folder contains one `.als` file, it is selected for you. When several are found, the console lists the candidates and asks you to select one explicitly. Restart with the chosen filename after the folder:

```sh
./build/PlaySet --transport "/Music/Example Song" "MultiTrack.als"
```

The selected file must belong directly to that project folder. The console does not search backup folders or other subfolders. A startup folder without any `.als` files is treated as a plain stem folder, keeping that way of opening stems available.

Project importing also checks for `Album.jpg` or `Album.png`, ignoring letter case. A usable JPG takes priority, with PNG as a fallback. You receive an owned PNG thumbnail with its longest side limited to 256 pixels. Missing or unreadable artwork does not prevent importing. Selecting an `.als` file directly does not search for artwork.

## Importing another set

```text
pause
import "/Music/Another Song/MultiTrack.als"
tracks
status
timing
sections
```

Paths can be absolute or relative to the console's working directory. Quote paths containing spaces, and use `\"` for literal quotes inside a quoted path. The `.als` extension ignores letter case.

Import works while stopped, paused, or ended. During playback, you must pause or stop first. Successful importing replaces the current song and its in-memory timing, resets the position, and clears the previous save destination.

To import a project folder, use the same command:

```text
import "/Music/Another Song"
```

If several sets are found, your current song stays open and the console lists the choices. Repeat the command with the chosen filename, or its absolute path:

```text
import "/Music/Another Song" "MultiTrack.als"
```

The optional filename only applies to a project folder. An empty folder reports that no sets were found; `import` does not treat it as a plain stem folder.

## Inspecting artwork

Enter `artwork` to see the loaded thumbnail's dimensions and encoded byte count:

```text
artwork: PNG 256x256 bytes=12345
```

The byte count varies with the image. This command reports what is already held in memory; it does not reread the file or display the image. If no usable cover was found, you see `No artwork is available for this song.`

Transport operations keep the imported artwork. Failed imports keep the previous cover, and a successful import replaces it, including clearing it when the new song has none. Opening a `.plsong` restores its embedded cover, or clears the previous cover when none was saved.

Use `save-as` to keep the imported cover with the song configuration. After reopening, `artwork` reports that saved image even if the original `Album.jpg` or `Album.png` has moved or disappeared. Later Save and Save As commands retain the same normalized PNG bytes. See [Song saving](SongSaving.md).

## Inspecting timing

Enter `timing` to see the tempo points and time signatures. Enter `sections` to see the derived song sections. Neither command seeks, starts playback, or changes your settings.

```text
timing: tempo-points=1 time-signatures=1
tempo: beat=0 bpm=120 interpolation=step
meter: beat=0 4/4
```

The `sections` command lists each section once, with its start and end in seconds:

```text
sections: count=2
section-0: "Verse" start=0 end=8
section-1: "Chorus" start=8 end=20
```

All displayed positions are relative to the audio's start. For ramps, `linear` describes BPM changing across beats; `step` holds the current value until the next point. Repeated section names remain separate entries.

Missing locators are allowed, so the `sections` command can show `sections: count=0`. Malformed optional locators produce warnings on the error stream without preventing importing. Failed imports leave the current timing available. Opening another song replaces this timing with its saved values, or clears it when that song has none. Use `save-as` to keep the imported timing and mixer settings in a `.plsong`; see [Song saving](SongSaving.md).

## Failed imports

Required data must be readable and supported. A failed import keeps the current song, mixer settings, position, timing, artwork, and remembered save destination. You can fix the source and try again. Startup failures instead report the problem and exit.

Importing and inspecting timing do not save, delete, or rewrite the source set or its audio files.
