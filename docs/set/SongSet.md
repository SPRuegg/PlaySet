# SongSet

`SongSet` keeps an ordered collection of songs in memory. You can add the same song more than once; each occurrence gets its own entry identity and its own copy of the song's settings.

Declared in `src/set/song_set.hpp`, and available through the `PlaySet::Set` CMake target.

## Adding an entry

Pass the song's source and an already prepared `SongConfiguration` to `add()`:

```cpp
playset::SongSet set;
const auto entry_id = set.add(source_path, configuration);
```

`source_path` is an absolute file or folder path. It can identify a saved song, a Live Set, a project folder, or a stem folder. For an individually selected audio collection, pass a `std::vector<std::filesystem::path>` instead. The entry keeps those paths in the order you supplied.

You supply the configuration separately, after using the existing loading or capture APIs. `add()` checks that configuration using the same validation as song serialization, and checks that the source paths are absolute and contain no null characters. An explicit file selection must contain between 1 and 256 paths.

Adding an entry does not open files, verify fingerprints, or start playback. You are responsible for preparing the configuration from the supplied source before adding it. If validation or storing the new entry fails, the existing entries and their order stay unchanged.

## Adding and activating together

Use `add_and_activate(source, configuration)` when the new entry should become the active song as part of the same operation:

```cpp
const auto configuration = playset::read_song_configuration(file);
const auto entry_id = set.add_and_activate(file, configuration);
```

The source and configuration follow the same rules as `add()`. This operation also opens and verifies the recorded stems and prepares stopped playback at the beginning. It appends the entry only after preparation succeeds, then retains the outgoing song's current mixer settings and switches to the new entry. Existing entries keep their order, identities, and independent settings.

If the configuration, source verification, output setup, or entry storage fails, you receive an exception without an extra entry appearing in the set. Your current song stays active with its live settings and position, and a playing song keeps playing. Failed attempts do not consume an entry ID or update the outgoing entry's stored settings.

You can add the same song again through this operation. It receives a separate entry ID and the supplied configuration values, while the previous occurrence keeps its own edits. The set releases the previous playback resources after a successful switch; it does not keep every entry's audio buffered.

Like activation, this operation performs blocking preparation on the set's control thread. Saving the configuration remains a separate operation.

Saved entries normally reopen only their configured tracks. If you are opening a saved file and need its usual complete-folder check, pass `SongSourceScope::complete_folder` as the final argument. Switching back to an existing entry still uses its recorded track list.

## Adding prepared audio

You can also add audio that you have already opened through the loader or an importer:

```cpp
const auto entry_id = set.add_and_activate(selected_files, playset::prepare_stems(selected_files));
```

Pass the `PreparedSong` directly, rather than creating a saved configuration first. This keeps individually selected files usable even when they live in different folders or share a filename. A folder or Live Set import can use this overload too. The entry remembers the exact audio paths and their order, so switching back does not pull in other files from those folders.

For an imported song, you can pass its timing and artwork along with the prepared audio:

```cpp
const auto entry_id = set.add_and_activate(
    source_path, std::move(imported.audio),
    playset::capture_song_timing(imported.timing), std::move(imported.artwork));
```

Your timing and artwork are checked before the set changes. Playback starts out stopped, with each track and the master at their original volume and no mute or solo selections. Each occurrence then keeps its own edits, timing, and artwork. Missing metadata stays absent.

If preparation, output setup, or storing the entry fails, your current set and playback stay as they were. The set also checks that source files did not change while it prepared the output. This overload adds an in-memory audio entry; it does not create or write a saved song configuration.

## Identity and independent settings

Each `SetEntry` holds three things:

| Field | What it keeps |
| --- | --- |
| `id` | The identity of this occurrence in the set. |
| `source` | The source path or explicit list of audio files. |
| `configuration` | Either a saved `SongConfiguration` or an in-memory `SetAudioConfiguration`, owning this entry's settings and available metadata. |

An entry ID is different from a song ID. If you add the same saved song twice, both entries keep the original song and track IDs, but their entry IDs differ. Prepared audio has no saved song ID; its entry ID still identifies that occurrence. Changing the configuration you supplied after adding it does not change either stored entry.

Entry IDs are nonzero unsigned 64-bit values, assigned within each set. Treat them as handles for that set rather than as globally unique song identities. They stay with their entries when you reorder songs.

## Names, keys, timing, and artwork

For a saved song, pass the configuration returned by `read_song_configuration()`. For an audio collection or import, pass the prepared audio directly as shown above. If you already have a valid captured configuration, you can use the saved-configuration overload as well.

The entry's `configuration` is a variant. Use `std::get_if` to check which kind you have:

```cpp
const auto &entry = set.entry(entry_id);
const auto *saved = std::get_if<playset::SongConfiguration>(&entry.configuration);
```

When `saved` is non-null, you can read supplied labels through `saved->name` and `saved->key`. Saved configurations keep any supplied name and key. Repeated entries own separate copies, and missing labels stay absent. The set does not choose a filename fallback for you.

Both kinds keep optional timing in their `timing` field and an owned cover in `artwork`. Use `restore_song_timing(configuration.timing)` to read the tempo map, time-signature changes, and sections as a runtime `SongTiming`. Section IDs, repeated names, order, and boundaries stay as supplied. The cover owns its PNG bytes and dimensions, so you do not need the original image file to keep showing it.

Stem-only songs and older saved configurations can have no timing or artwork. The set leaves missing information absent, and keeps an explicitly empty section list distinct from an omitted one. Switching to a song with no cover or timing does not give it the previous song's information.

The source field remembers what you originally selected. Activation uses the recorded track paths rather than rereading an import document or saved configuration and overwriting your in-memory settings. Saved configurations use their stem folder and filenames; prepared-audio entries keep a complete source path for each track. Saved configurations retain their existing single-folder requirements.

Invalid supplied timing or artwork makes adding an entry fail before the set changes. Reordering, switching, and removing other entries preserve a remaining entry's metadata without writing it back to its source.

## Reading and reordering

Use `entries()` to read the current song order, or `entry(entry_id)` to find one entry. Both provide read-only access, so you cannot accidentally change an entry's identity or edit its stored configuration through them. Looking up an unknown ID throws `std::out_of_range`.

To move a song, supply its entry ID and its final position in the order:

```cpp
set.move(entry_id, 0); // Move this entry to the beginning.
```

Positions start at zero. In a set of four songs, moving an entry to position `3` puts it last. The other songs keep their relative order, and moving an entry to its current position leaves the order unchanged. An unknown ID or a position outside the current order throws `std::out_of_range` without changing the set.

Keep entry IDs when you need to refer to songs later. Views and references returned by `entries()` and `entry()` should be reacquired after adding, reordering, or removing entries, since storage can move and positions can change.

## Removing an entry

Call `remove(entry_id)` to take a song out of the set. The remaining songs keep their identities, settings, sources, and relative order. A removed identity is no longer valid and is not reused when you add another song.

You can remove an inactive entry while another song plays. The active song keeps its playback position and mixer settings, even if removing an earlier entry changes its position in the list.

To remove the active song, first stop it through `transport()->stop()`. Pausing it or reaching its end is not enough: `remove()` throws `std::logic_error` until its transport status is stopped. A rejected removal leaves the entry and playback alone.

Removing the stopped active entry releases its playback resources and leaves no active song. The set does not select another entry for you. `active_entry()` becomes empty and `transport()` returns `nullptr`, even if other songs remain in the list. Any pointer you held to the removed song's transport must no longer be used.

Removing an unknown or already removed ID throws `std::out_of_range` without changing the set. Removal changes only the in-memory set; it does not delete source files or saved configurations.

## Ownership

Use this API on one control thread, outside the audio callback. Entries own their paths and configuration values. Inactive entries do not keep audio decoders or playback buffers open. Calling `add()` alone does not prepare playback. The set lives in memory and does not write changes to disk.

You can [activate an entry](SongSetPlayback.md) to give it playback resources. The set owns that transport and keeps its entry identity separate from its position in the song order. You cannot copy or move the set itself.
