# Song configuration

`SongConfiguration` describes the source stems, mixer settings, and optional timing you want to keep for one song. A `.plsong` document stores those values as JSON, while the audio stays in its original folder.

You can turn a configuration into JSON with `serialize_song_configuration()` and read it back with `parse_song_configuration()`. Neither function reads audio, writes a file, or changes playback.

To save or read a file on disk, use the [song file functions](../files/SongFile.md).

To verify its stems and restore the mixer into stopped playback, use [restore_song_configuration()](../playback/SongConfigurationPlayback.md).

## Using the module

Link your target to `PlaySet::Songs` and include `songs/configuration/song_configuration.hpp`:

```cpp
const std::string text = playset::serialize_song_configuration(configuration);
```

You supply a complete `SongConfiguration`. The function validates its fields and returns JSON with two-space indentation and a final newline. Calling it again with the same configuration returns the same text. If validation fails, it throws `std::invalid_argument` instead of returning part of a document.

The `PlaySet::Songs` target uses the audio module's fingerprint types. It does not depend on playback or the console. Its JSON library stays behind this interface, so your calling code works with ordinary C++ structs and strings. To build a configuration from a loaded transport, use the separate [SongConfigurationCapture](../playback/SongConfigurationCapture.md) adapter.

## Reading JSON

```cpp
const auto configuration = playset::parse_song_configuration(text);
```

Pass the complete JSON text. You get a validated configuration back, including its original IDs, track order, fingerprints, and requested mixer settings. Reading does not generate IDs or fill in missing fields. The source folder can be missing; this step only checks the document.

You can change whitespace or the order of fields inside an object. The source and mixer fields are required. Name, key, artwork, and timing are optional, and you can supply them independently. Extra fields or duplicate keys are rejected. Values must have their expected types: for example, mute takes `true` or `false`, rather than `0`, `1`, or a string. Volumes can use integer or decimal numbers, while versions and counts require integers.

Malformed JSON, invalid UTF-8, trailing content, unsupported versions, and invalid configuration values throw `std::invalid_argument`. Comments are not accepted. Both reading and serialization limit the JSON to 2 MiB (`maximum_song_configuration_bytes`); reading also rejects raw null bytes and excessive nesting. An escaped null character in a path is rejected by path validation.

Digest text must contain exactly 64 lowercase hexadecimal characters. Reading converts it back to the stored digest bytes, but does not calculate a fingerprint or compare it with any source audio.

## What you store

Declared in `src/songs/configuration/song_configuration.hpp`:

| C++ field | JSON field | What it keeps |
| --- | --- | --- |
| `SongConfiguration::schema_version` | `schemaVersion` | The document format version, currently `4`. Versions `1`, `2`, and `3` remain readable. |
| `SongConfiguration::id` | `id` | A stable identifier for this song configuration. |
| `SongConfiguration::stem_folder` | `stemFolder` | The absolute path to the original source folder. |
| `SongConfiguration::fingerprint` | `fingerprint` | The collection version, included stem count, and digest. |
| `SongConfiguration::tracks` | `tracks` | The source association and requested settings for every track, including references. |
| `SongConfiguration::master` | `master` | The requested volume and mute state for the whole mix. |
| `SongConfiguration::timing` | `timing` | Optional tempo map, time signatures, and sections. Omitted when none are supplied. |
| `SongConfiguration::artwork` | `artwork` | Optional PNG bytes and their dimensions. Omitted when no artwork is supplied. |
| `SongConfiguration::name` | `name` | An optional song name, kept exactly as supplied. |
| `SongConfiguration::key` | `key` | An optional musical key label, kept exactly as supplied. |

The song ID identifies the configuration; the collection fingerprint identifies its sampled musical stems. Two configurations can use the same audio while keeping different IDs and settings.

You supply the IDs yourself. Serialization does not generate or replace them. Keep a song's ID stable when saving it again, and assign a different ID when creating a separate configuration.

Timing uses the same playback-relative positions as the imported song. Saving does not shift those positions, rebuild sections, or generate missing timing. The current playback position is not stored.

## Optional name and key

From version `4` onward, you can supply a song name, a musical key, or both:

```cpp
configuration.name = "Example Song";
configuration.key = "D♭ major";
```

They become optional top-level JSON strings:

```json
"name": "Example Song",
"key": "D♭ major"
```

Leave either value unset when it is unknown. Reading keeps it absent rather than guessing from a filename, folder name, or audio content. A name or key does not require timing information or artwork. Clearing the optional value leaves its field out of the JSON; `null` and empty strings are rejected.

Both values must be nonblank, single-line UTF-8 text. Control characters and Unicode line or paragraph separators are rejected. A value made entirely of whitespace is also rejected, including Unicode spaces. Other text is kept exactly as supplied, including surrounding spaces; nothing is trimmed, reformatted, or normalized.

Names can use at most 1,024 UTF-8 bytes (`maximum_song_name_bytes`), and keys at most 64 (`maximum_song_key_bytes`). These limits count bytes rather than displayed characters, so a symbol such as `♯` takes three bytes.

The key is a label at this stage. You can keep notation such as `C#`, `D♭`, `F♯ minor`, or `B-flat major` without converting between spellings. It does not transpose audio, change timing, or affect stem fingerprints or mixer settings.

Versions `1` through `3` remain valid without these fields. They cannot contain a name or key; set `schema_version` to `song_schema_version` before adding either value to an older configuration. Reading an old document does not upgrade it or invent a name or key.

## Optional timing

`SongConfigurationTiming` uses the point and section types from [SongTiming](../timing/SongTiming.md). Each collection has its own `std::optional`, so a missing tempo map does not turn into a guessed tempo or prevent you from keeping sections.

```cpp
configuration.timing.tempo_map = std::vector<playset::TempoPoint>{
    {0, 120, playset::TempoInterpolation::linear},
    {16, 90}
};
configuration.timing.time_signatures = std::vector<playset::TimeSignaturePoint>{
    {0, 4, 4}, {16, 7, 8}
};
configuration.timing.sections = std::vector<playset::SongSection>{
    {"section-0", "Verse", 0, 8},
    {"section-1", "Chorus", 8, 16},
    {"section-2", "Verse", 16, 24}
};
```

From version `2` onward, these become an optional `timing` object:

```json
"timing": {
  "tempoMap": [
    {"beat": 0, "bpm": 120, "interpolation": "linear"},
    {"beat": 16, "bpm": 90, "interpolation": "step"}
  ],
  "timeSignatures": [
    {"beat": 0, "numerator": 4, "denominator": 4},
    {"beat": 16, "numerator": 7, "denominator": 8}
  ],
  "sections": [
    {"id": "section-0", "name": "Verse", "startSeconds": 0, "endSeconds": 8},
    {"id": "section-1", "name": "Chorus", "startSeconds": 8, "endSeconds": 16},
    {"id": "section-2", "name": "Verse", "startSeconds": 16, "endSeconds": 24}
  ]
}
```

You can omit any of these three collections. Leave the entire `timing` object out when you have none. Use an empty `sections` array when you explicitly have no sections; an empty tempo or time-signature map is invalid because it supplies no initial value. `null` is not a substitute for an omitted collection. Version `1` does not accept the `timing` field.

Beats count quarter notes from playback time zero. Section boundaries use seconds from that same starting point. Neither reading nor writing sorts, rounds, or moves these values.

When you supply a tempo map, it must start at beat zero and stay in beat order, with finite, positive BPM. `step` holds a tempo until the next point; `linear` changes it evenly across the beats leading to that point. Two points can share a beat to keep the incoming end of a ramp and a different outgoing tempo. The last point must use `step`, since no later point defines another ramp.

A supplied time-signature map also starts at beat zero. Later changes use distinct, increasing beats. Numerators range from `1` through `99`, and supported denominators are `1`, `2`, `4`, `8`, and `16`, matching the imported timing representation.

Sections keep their original IDs, names, order, and boundaries. IDs must be unique, but names can repeat. IDs and names must contain some non-whitespace text and no null characters. Boundaries must be finite and nonnegative, with the end after the start. Sections can start after zero and have gaps, but cannot overlap or arrive out of order. Raw locators are not stored separately from sections.

Each collection supports at most 100,000 entries, and the whole document still has the 2 MiB limit. These checks validate the supplied values without opening audio. Checking whether a boundary fits the actual audio duration requires the source audio; the JSON functions do not perform that check.

## Using saved timing

Use `restore_song_timing()` when you want the saved values as a `SongTiming`:

```cpp
const auto timing = playset::restore_song_timing(configuration.timing);
```

You receive `std::nullopt` when no timing collection was supplied. Otherwise, the returned value holds independent copies of the available points and sections. Missing collections appear as empty vectors in this runtime view; no tempo, meter, section, or raw locator is invented. Invalid values throw `std::invalid_argument`.

Keep the configuration alongside that view when saving again. It remembers whether a collection was omitted or explicitly empty. [SongConfigurationCapture](../playback/SongConfigurationCapture.md#keeping-imported-timing) keeps that distinction when you continue a saved configuration and capture new mixer settings.

For imported `SongTiming`, `capture_song_timing()` copies its nonempty tempo, time-signature, and section collections into `SongConfigurationTiming`. Empty runtime collections are left out, and raw locators are not copied. Both helpers are part of `PlaySet::Songs` and do not access audio or change playback.

## Optional artwork

Version `3` lets you keep a cover image inside the configuration. Set `artwork` to a [SongArtwork](../artwork/SongArtwork.md) containing the normalized PNG bytes and their matching dimensions. Leave it unset when the song has no cover.

The JSON representation has four required fields:

| Field | What you supply |
| --- | --- |
| `format` | The string `"png"`. |
| `width` | The PNG width in pixels, as an integer. |
| `height` | The PNG height in pixels, as an integer. |
| `data` | The complete PNG bytes encoded as canonical, padded Base64. |

Serialization encodes the bytes for you; reading decodes them back into an owned byte vector. The image stays byte-for-byte the same. Neither operation looks for the original image file or stores its location. Artwork does not enter the stem fingerprints or change timing, track order, IDs, or mixer settings.

You can store at most 512 KiB of PNG data, with each dimension between 1 and 256 pixels. The full JSON document, including Base64, must fit within 2 MiB. That leaves room for the image alongside configuration and timing data that previously fit the 1 MiB limit.

Explicit artwork must be a complete single PNG. Validation checks chunk integrity, rejects animated or trailing image data, and decodes the image to check its dimensions against the stored values. A header alone is not enough. Invalid Base64, incomplete images, incorrect dimensions, oversized data, `null`, and unsupported fields throw `std::invalid_argument`. An invalid supplied cover is reported rather than silently removed.

Versions `1` and `2` cannot contain the `artwork` field. They remain valid without it, as does a version `3` document with no artwork. Missing artwork is never replaced with a default image or a guessed path.

## Track identity and settings

Each `SongTrackConfiguration` contains:

| C++ field | JSON field | What it keeps |
| --- | --- | --- |
| `id` | `id` | A stable identifier within this song configuration. |
| `file` | `file` | The source filename inside `stemFolder`, including its extension. |
| `fingerprint` | `fingerprint` | The individual fingerprint, or `null` for an excluded reference. |
| `volume` | `volume` | The requested multiplier, from `0` through `1`. Defaults to `1`. |
| `muted` | `mute` | Whether this track is muted. Defaults to `false`. |
| `solo` | `solo` | Whether this track belongs to the solo selection. Defaults to `false`. |

A track ID is not its position in the array. For example, `track-7` stays `track-7` when you move it before `track-0`, rename its source, or remove another track. Serialization keeps the IDs and array order you supply.

Two separate files can have the same individual fingerprint. Keep their track IDs and filenames distinct so their settings remain associated with the intended source. A fingerprint alone cannot distinguish identical audio copies.

Volume, mute, and solo are stored independently. A volume of `0` does not turn on mute, and a muted track can still belong to the solo selection. Several tracks can have `solo: true` to preserve an additive selection. These are requested settings rather than the temporary levels reached while smoothing.

`SongMasterConfiguration` keeps its own `volume` and `muted` fields, written as `master.volume` and `master.mute`. Their defaults are `1` and `false`.

## Reference tracks and fingerprints

Click and guide references remain in `tracks` with their filenames, IDs, and mixer settings. Their individual `fingerprint` is `null`, because they did not contribute to the collection identity. Musical stems carry their individual version and digest.

Use the [collection's reference policy](../../audio/fingerprinting/StemCollection.md#reference-tracks) when preparing that association. The serializer does not classify filenames or calculate fingerprints. It checks that the collection's `stemCount` equals the number of tracks carrying individual fingerprints, with at least one included stem.

Both collection and individual fingerprints store their version explicitly. Digests are written as 64 lowercase hexadecimal characters. Their [sampling limits](../../audio/fingerprinting/StemFingerprint.md#cost-and-limits) still apply.

## JSON shape

This example shows one musical stem and one guide. The digest values illustrate their shape; an actual captured configuration uses the calculated fingerprints.

```json
{
  "schemaVersion": 4,
  "id": "eb277073-0546-48df-9040-cf4af075df63",
  "stemFolder": "/Music/Example Song/MultiTracks",
  "fingerprint": {
    "version": 1,
    "stemCount": 1,
    "digest": "efefefefefefefefefefefefefefefefefefefefefefefefefefefefefefefef"
  },
  "tracks": [
    {
      "id": "track-0",
      "file": "Bass.wav",
      "fingerprint": {
        "version": 1,
        "digest": "abababababababababababababababababababababababababababababababab"
      },
      "volume": 0.5,
      "mute": false,
      "solo": true
    },
    {
      "id": "track-9",
      "file": "Guide.wav",
      "fingerprint": null,
      "volume": 1.0,
      "mute": false,
      "solo": false
    }
  ],
  "master": {
    "volume": 1.0,
    "mute": false
  }
}
```

All fields shown are emitted, including default settings and `null` reference fingerprints. The schema version is separate from the fingerprint versions: changing the document layout and changing the sampling policy are different changes.

## Validation and source access

You can read or serialize between 1 and 256 tracks, counting references. Track IDs and filenames must each be unique within the document. Song and track IDs contain 1–128 ASCII letters, digits, hyphens, or underscores; UUID text and IDs such as `track-0` fit those rules.

The stem folder must be an absolute path. Each track file must be a single WAV or M4A filename, with no parent path. Extensions ignore letter case. Paths cannot contain null characters, and their text must be valid UTF-8 when encoded as JSON.

Track and master volumes must be finite values between `0` and `1`, inclusive. NaN and infinity are rejected rather than silently becoming JSON `null` values. Reading and serialization accept schema versions `1` through `4` and the current individual and collection fingerprint versions. New configurations default to version `4`. Reading an older configuration keeps its version and does not add missing metadata. Set `schema_version` to `song_schema_version` before adding metadata that needs a newer format.

Reading and serialization do not check whether the folder or files exist, verify the audio, or confirm that the collection digest agrees with its individual digests. They also do not require matching formats or sample rates. Those checks belong to source preparation and verification; these functions work with the configuration you supply.

## Build dependency and tests

The module uses [JSON for Modern C++](https://json.nlohmann.me/integration/cmake/), pinned to version `3.12.0` and a SHA-256 archive checksum. CMake downloads it into the build directory when needed. Its sources and license stay with that downloaded dependency.

`test/song_configuration_test.cpp` checks JSON fields and escaping, decimal precision, independent mixer settings, reference records, stable IDs, duplicate audio, version rejection, invalid paths and volumes, and track-count limits. These tests construct their configurations in memory and do not require source audio or a running transport.

`test/song_reader_test.cpp` checks reading those values back, field order and whitespace, required fields and types, invalid digests and versions, duplicate keys, malformed JSON, and size limits. It also checks reading saved files. All fixtures are created during the tests.

`test/song_timing_configuration_test.cpp` checks tempo ramps, simultaneous tempo points, time-signature changes, section identity and repeated names, partial timing, version `1` compatibility, invalid timing or JSON fields, and conversion between saved and runtime timing without inventing missing collections.

`test/song_artwork_configuration_test.cpp` checks PNG byte preservation, standard Base64 encoding, malformed images and fields, older formats, artwork independence from song settings, and image and document size limits. Images are generated during the tests.

`test/song_metadata_configuration_test.cpp` checks independent optional names and keys, exact text preservation, older document versions, invalid fields and text, byte limits, and unchanged identity, fingerprints, track order, and mixer settings. These tests do not need source audio.
