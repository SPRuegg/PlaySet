# Ableton importing

You can start the transport console from an `.als` file or import one while another song is open. The console prepares its stems and timing, then leaves playback stopped.

## Starting from a Live Set

```sh
./build/PlaySet --transport "/Music/Example Song/MultiTrack.als"
```

You do not need to select the stem folder separately. The importer resolves the audio references in the set, preserving arrangement track order and the stems' original sample rate. The console prints the canonical source path after importing succeeds. Nothing plays until you enter `play`.

Track and master volumes begin at `1`, with mute and solo off. These settings are independent of the song that was previously open and the mix saved in the source set.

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

Missing locators are allowed, so the `sections` command can show `sections: count=0`. Malformed optional locators produce warnings on the error stream without preventing importing. Failed imports leave the current timing available. Opening another song clears the previous imported timing.

## Failed imports

Required data must be readable and supported. A failed import keeps the current song, mixer settings, position, timing, and remembered save destination. You can fix the source and try again. Startup failures instead report the problem and exit.

Importing and inspecting timing do not save, delete, or rewrite the source set or its audio files.
