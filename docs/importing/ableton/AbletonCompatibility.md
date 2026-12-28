# Ableton XML compatibility checks

You can check the sampled Live 8–12 XML layouts without downloading songs or committing audio files. The build generates short WAV stems and `.als` documents, then imports each document through `import_song()`.

These are generated structural fixtures, not files saved by those five applications. Their version attributes record the layouts they model; they do not certify that Live itself will open these reduced documents. Verifying that requires opening complete sets in Live. The checks here establish which XML structures PlaySet reads and how their values become playback timing.

## Sampled layouts

The fixtures use these observed differences rather than changing only a version label:

| Sample | Timing automation | Main track | Source references |
| --- | --- | --- | --- |
| Live 8.4.2 | Events stored on the parameter | `MasterTrack` | Directory elements and a filename |
| Live 9.7.1 | Events stored on the parameter | `MasterTrack` | Directory elements and a filename |
| Live 10.1.7 | Envelopes linked through target IDs | `MasterTrack` | Directory elements and a filename |
| Live 11.3.3 | Envelopes linked through target IDs | `MasterTrack` | Relative path strings |
| Live 12.4.17 | Envelopes linked through target IDs | `MainTrack` | Relative path strings |

The Live 8 fixture uses the second-based arrangement boundaries observed in the local 8.4.2 sample. Later fixtures exercise beat-based boundaries. The importer does not choose units using the version label. A second copy of each full-feature fixture has its version attributes removed to check that this remains true.

The Live 8.4.2 and 12.4.17 layouts were inspected in local source sets. Public references include [Live 9 locators and timing](https://github.com/offlinemark/dawtool/blob/master/tests/als/live9/live9-patch-markers-noauto.als), [Live 10 timing automation](https://github.com/offlinemark/dawtool/blob/master/tests/als/automation.als), [Live 10 audio clips](https://github.com/offlinemark/dawtool/blob/master/tests/als/example-120.als), and [Live 11 timing and references](https://github.com/maranedah/pyableton/blob/main/test/evasiva.als). The Live 11 reference has no arrangement audio or populated locators; those portions of its generated fixture exercise the shared supported structures rather than reproduce an observed complete song.

## What gets checked

For every layout, you get all eight combinations of locators, tempo changes, and time-signature changes. Each import must preserve:

- Both stems, their order, sample rate, channel counts, durations, and decoded samples.
- The initial tempo and any changes within the audio range, aligned to playback beat zero.
- The initial meter and changes from 4/4 to 3/4 and 7/8 when present.
- Locator names, repeated names, beat positions, and elapsed seconds when present.
- Sections derived from the named locators, in time order, ending at the audio's end.

Locators before or after the audio are left out. An unnamed locator remains available without creating a section, and an end locator does not create an empty final section. Empty or absent locator collections both import without warnings.

You also get manual timing without automation, an uncompressed XML document, and the document without version attributes. Every successful import can be moved into stopped playback at position zero. These tests never start playback or create an audio output device.

## Running and inspecting the checks

Build the project, then run:

```sh
ctest --test-dir build --output-on-failure -R 'importing\.ableton_live_.*_layout'
```

You can inspect the generated files under `build/test/importing/ableton-compatibility/live-8/` through `live-12/`. Each folder contains its own `Stems` directory. Files named `case-0.als` through `case-7.als` cover the feature combinations; `case-7.als` includes all three features. `plain-xml.als` exposes that full-feature XML without decompression.

The fixture generator lives in `test/importing/generate_ableton_compatibility_fixtures.py`. Generation and test execution need no network access. The existing build-and-test workflow runs these checks alongside the other backend tests.
