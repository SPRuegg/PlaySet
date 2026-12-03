# Transport console

The transport console lets you try playback and mixer controls by typing commands. You can inspect track IDs, change track and master volumes, mute individual tracks or the whole mix, and compare exclusive Solo with additive Soli.

## Opening the console

After building the app, run:

```sh
./build/PlaySet --transport "/Tracks/Song/Stems"
```

Replace the path with your stem folder. The song loads stopped, so you can adjust its settings before calling `play`. Audio uses your default output device when playback starts.

If you only want to check the stems without starting a transport, use `--inspect` with the same folder. To calculate their fingerprints, use [--fingerprint](Fingerprinting.md). Running the app without arguments prints `Hello PlaySet!` and exits.

Enter `help` whenever you want to see the available commands. Enter one command per line; blank lines are ignored.

## Commands

| Command | What you can do |
| --- | --- |
| `tracks` | See each track's ID, name, requested volume, mute state, and solo state. |
| `meters` | Inspect stereo pre-fader, post-fader, and output peak/RMS levels, plus output clipping. |
| `volume <id> <0..1>` | Set one track's requested volume. |
| `mute <id> <on\|off>` | Mute or unmute one track. |
| `mutes <id>... <on\|off>` | Mute or unmute several selected tracks together. |
| `solo <id> <on\|off>` | Enable exclusive Solo, or disable that track's solo. |
| `soli <id>... <on\|off>` | Add tracks to the solo selection, or remove the named tracks. |
| `master-volume <0..1>` | Set the requested volume of the combined output. |
| `master-mute <on\|off>` | Mute or unmute the whole mix without changing its stored volume. |
| `play` | Start or resume playback. At the end, start again from the beginning. |
| `pause` | Silence playback while keeping your position. |
| `stop` | Silence playback and return to the beginning. |
| `seek <seconds>` | Move to a position without changing whether playback should be audible. |
| `status` | See the current status, position, duration, and requested master settings. |
| `help` | Show the command list again. |
| `quit` | Leave the console and release the loaded song and output. |

Use lowercase command names and `on` or `off` for mute and solo states. These commands set a state explicitly rather than toggling whatever state happens to be active.

### Finding your tracks

Start with `tracks`. For example, you might see:

```text
0: Bass volume=1 mute=off solo=off
1: Drums volume=1 mute=off solo=off
2: Piano volume=1 mute=off solo=off
```

Use those IDs in later commands. They start at `0` and stay the same through pauses, stops, seeks, and replay. Your folder's filenames determine the names and loaded order, so check the listing instead of assuming which ID belongs to an instrument.

The flags describe your requested settings. A live change may still be smoothing toward its target. A track with both mute and solo enabled remains silent once that mute has settled.

### Inspecting signal levels

Enter `meters` to print one snapshot of the current signal. You can repeat it whenever you want another reading; it does not start playback, change settings, or consume the reading.

For a single mono track playing at a constant amplitude of `0.25`, you might see:

```text
meters: generation=1 frames=2400 source=[0, 2400)
track 0: pre-fader peak=[0.25, 0.25] rms=[0.25, 0.25] post-fader peak=[0.25, 0.25] rms=[0.25, 0.25]
output: peak=[0.25, 0.25] rms=[0.25, 0.25] clipped-samples=0
```

Each pair is `[left, right]`. Track numbers match the IDs from `tracks`. Peak shows the largest absolute sample amplitude; RMS describes the signal across the measured window. These are linear amplitudes, not decibels, and the console rounds them for display.

Pre-fader readings let you see the source even when volume, mute, or solo silences that track. Post-fader readings show its contribution after those controls. Output readings include master controls and are measured before limiting, so a value above `1` remains visible. `clipped-samples` counts channel samples beyond the output range in that window, not the accumulated playback total.

A full window covers 50 ms at your song's sample rate. `frames` gives its measured frame count, and `source` gives its starting and exclusive ending source frames. A new `generation` identifies a seek or playback restart. Readings describe rendered audio; your audio device can add some delay before you hear it.

Paused, stopped, and ended playback show zeros. You also see zeros before the first window is ready or during an underrun. A shorter final window can appear near the song's end. Entering `meters` prints once rather than starting a continuously refreshing display, so repeating it slowly can miss brief peaks. See [Signal levels](../playback/transport/SignalLevels.md) for the underlying API.

### Changing volume and mute

```text
volume 0 0.5
mute 0 on
volume 0 0.25
mute 0 off
```

Here, you lower track `0`, mute it, and adjust its stored volume while it stays muted. Unmuting uses the latest requested value, `0.25`.

To mute tracks `0` and `2` together:

```text
mutes 0 2 on
```

Pass `off` to unmute that same selection. Other tracks keep their existing mute settings. The selection is published as one batch, so playback does not adopt only part of it.

### Solo and Soli

```text
solo 0 on
solo 1 on
```

The first command selects track `0`. The second replaces that selection with track `1`.

If you want to keep track `1` selected and add tracks `0` and `2`, use:

```text
soli 0 2 on
```

Pass `off` to remove only the tracks you name. For example, `solo 1 off` removes track `1` while leaving the other solo selections in place. Once you remove the last solo, all unmuted tracks can play normally again.

Mute keeps priority over both Solo and Soli. Soloing a track does not unmute it or change its volume.

### Checking paused edits

```text
pause
mutes 0 1 on
tracks
status
```

Your position should stay unchanged. When you resume with `play`, those tracks should already be muted. Live changes use the selected smoothing mode; paused changes settle before audio resumes.

### Controlling the whole mix

Each loaded song starts with master volume `1` and master mute off. To lower the whole mix, mute it, and change its stored volume while silent, enter:

```text
master-volume 0.5
master-mute on
master-volume 0.25
status
```

For a stopped song at the beginning, you might see:

```text
stopped: 0 / 240 seconds; master-volume=0.25 master-mute=on
```

Enter `master-mute off` to unmute using `0.25`. These commands leave individual track volumes, mute flags, and solo selections unchanged. The master affects every track, including soloed tracks, before final output clipping.

Live master changes are smoothed. If you change the settings while paused, playback uses them immediately when you resume. Pause, Stop, Seek, and replay keep your master settings.

The status line shows your requested settings, rather than the current signal level or progress through a fade. It appears after each successful command except `help` and `quit`.

## Invalid input

If you enter an invalid command, the console prints an error and lets you try again. Missing values, unexpected extra arguments, invalid IDs, and states other than `on` or `off` are rejected.

Batch commands accept 1 through 256 IDs. For example, if track `99` does not exist, `mutes 0 99 on` rejects the entire selection without muting track `0`. The same rule applies to Soli. Repeated IDs have the same effect as listing each track once.

Track and master volumes must be finite and between `0` and `1`, and seek positions must be within the song. For example, `master-volume 1.2`, `master-volume 0.5 extra`, and `master-mute maybe` are rejected without changing your settings. You can enter `tracks` or `status` after an error to check that your settings stayed unchanged.

## Testing

The console tests send commands through standard input and check the displayed track settings, transport state, and errors. Direct module tests check meter formatting against known rendered samples, clipping before limiting, pre-fader activity while tracks are silenced, and zero readings while inactive. They also check that errors use their own output stream, commands continue after a rejected request, and quitting leaves later input unread. Both use silent output, so you can run them without opening an audio device.

## Calling the console from code

Declared in `src/console/transport_console.hpp` and implemented in `src/console/transport_console.cpp`:

```cpp
void run_transport_console(Transport &transport, std::istream &commands,
                           std::ostream &output, std::ostream &errors);
```

You supply a loaded transport, a stream to read commands from, and two streams for normal output and errors. For a terminal session, call:

```cpp
playset::run_transport_console(transport, std::cin, std::cout, std::cerr);
```

You can supply string streams instead when you want to send a prepared sequence of commands and inspect the replies in a test. The console uses the streams you pass; it does not read from or write to the terminal directly.

The function prints help, reads one command at a time, and returns when you enter `quit` or reach the end of the input. A rejected command writes an error and lets you continue. Other commands report the current transport status, except `help`, which prints the command list.

Your transport stays owned by the caller. Returning from the console does not reset its settings or stop playback. Keep both the transport and streams alive throughout the call, and run it on the transport's control thread.

`main.cpp` handles startup arguments, loads the stems, and creates the transport before calling the console. The console handles command parsing and display; the playback modules handle audio, validation of track settings, and smoothing. The `PlaySet::Console` build target depends on `PlaySet::Playback`, so playback can also be used without the console.
