# AbletonTiming

`AbletonTiming` reads the set's tempo and time signatures, then aligns them with its audio. You receive both the original arrangement tempo map and timing relative to the beginning of playback.

## Reading timing

Declared in `src/importing/ableton/ableton_timing.hpp`:

```cpp
auto document = playset::detail::read_ableton_document(set_file);
auto tempo = playset::detail::read_ableton_tempo(document);
auto audio = playset::detail::read_ableton_audio(document, set_file, tempo);
auto timing = playset::detail::read_ableton_timing(
    document, std::move(tempo), audio.start_seconds, audio.end_seconds);
```

Read the original tempo map first so the audio reader can interpret arrangement positions in beats as well as seconds. Pass that same map into `read_ableton_timing()` after the audio range has been resolved. Moving it hands ownership to the timing result without copying its points.

The audio range must have a finite, nonnegative start and a later, finite end. Reading timing opens no audio files and changes no playback state.

| Field | What you get |
| --- | --- |
| `song` | A `SongTiming` whose beat zero is the start of the audio. |
| `source_tempo` | The original arrangement tempo map, used to convert arrangement beats and seconds. |
| `start_beat` | The audio's start position in arrangement beats. |
| `end_beat` | The audio's end position in arrangement beats. |

## Finding the initial values

The reader accepts timing from a `MasterTrack` or `MainTrack`, with a mixer inside `MasterChain` or `DeviceChain`. It supports automation events stored directly on the parameter and envelopes linked through an automation target ID.

Tempo uses `FloatEvent` values. Time signatures use `EnumEvent` values, decoded into numerators from 1 through 99 and denominators of 1, 2, 4, 8, or 16. Manual parameter values are used only when that parameter has no automation events.

Earlier timing matters even when you do not hear that part of the arrangement. For example, if the audio starts ten seconds into a tempo ramp, the initial playback BPM must be the value reached ten seconds into that ramp. Copying the arrangement's initial BPM would give the wrong result.

The reader therefore establishes timing from arrangement beat zero before finding the audio's start and end in beats. Negative initialization events supply the value at zero when there is no event there. If several such events exist, the latest one supplies that value. Missing initial timing causes a failure; the reader does not assume 120 BPM or 4/4.

## Keeping the relevant changes

The playback-relative maps begin at beat zero with the tempo and meter active at the audio's start. Subsequent changes are retained through the audio's end, with their positions shifted by the audio's starting beat. Time signatures change immediately; if several occur at one beat, the last one wins.

Straight tempo ramps and immediate changes are supported. Repeated tempo beats preserve an incoming ramp endpoint and its outgoing value. If the audio ends partway through a ramp, an endpoint is added at that boundary so the shortened map still describes the ramp correctly.

The original arrangement tempo map remains available separately; it is not shifted or clipped.

Use that original map with [AbletonLocators](AbletonLocators.md) to place arrangement locators on the same playback-relative timeline.

## Unsupported or missing data

Missing tempo or meter, invalid values, unsupported event types, and curved tempo automation raise an exception. Ambiguous main tracks, mixers, or matching automation envelopes are rejected rather than chosen arbitrarily. Each source timing event collection is limited to 100,000 points.

These checks cover the supplied timing maps, including events outside the audio range. A failure returns no timing result and leaves the document and any already prepared audio owned by their callers.
