# SongSet playback

After [adding songs to a set](SongSet.md), call `activate(entry_id)` to load one for playback:

```cpp
set.activate(entry_id);
auto *transport = set.transport();
transport->play();
```

When you activate a different entry, its song loads stopped at the beginning. You choose when to start it through the existing transport controls. Before any successful activation, `active_entry()` is empty and `transport()` returns `nullptr`.

To append a new song and activate it together, use [`add_and_activate(source, configuration)`](SongSet.md#adding-and-activating-together). It prepares the candidate before adding an entry, so a failed load leaves your current set and playback alone. Calling `add()` and `activate()` separately remains useful when you want an entry to stay in the set even if it cannot currently be activated.

## Switching songs

You can activate another entry while the current song is playing, paused, or stopped. The set remembers the current track volumes, mute states, solo selections, master volume, and master mute before switching. When you return to that entry, those settings are restored.

Those are the requested mixer settings, so a volume change is remembered even if playback is still smoothing toward it. Source references stay with the entry. For saved songs, the song ID, track IDs, and fingerprints stay with it too.

Each occurrence of a song has its own settings. If you add the same song twice, adjusting one entry does not adjust the other.

Selecting the entry that is already active leaves it alone. Its playback state, position, live mixer settings, and metadata stay unchanged, whether it is stopped, playing, paused, or at the end. The set does not reopen its stems, verify them again, create output, or capture settings for this selection. Even if its source files have moved since loading, selecting it again leaves the current playback intact.

The configuration returned by `entry()` contains the settings retained at the last successful switch. While an entry is active, read its live settings through `transport()`; its stored configuration is updated when you successfully switch to a different entry. Selecting the active entry again does not update that stored copy.

## When a switch fails

The selected entry is prepared and its sources checked before the current transport is replaced. If a source is missing, verification fails, or output initialization fails, activation throws and the current song stays active. A playing song keeps playing rather than being paused or reset. The set's order and stored configurations stay unchanged too.

Activation opens only the tracks recorded in that entry's configuration, in their recorded order. Other audio files in the folder are left out. This matters when you added an individual file selection or imported a Live Set that references only some of the folder's stems. For a saved configuration, the musical collection and each track's fingerprint are still verified before switching.

For a prepared-audio entry, switching reopens the recorded paths, including files from different folders. Its source format, sample rate, channel count, and frame count must still match the recorded attributes. The files must also stay unchanged while the replacement is prepared. These checks do not compare an audio fingerprint: changes to samples that keep the same attributes between activations can still load. Saved configurations continue to use fingerprint verification.

An unknown entry ID throws `std::out_of_range`. Saved-configuration source verification uses the existing [song restoration checks](../songs/playback/SongConfigurationPlayback.md) and reports `SongSourceError` when the stems cannot be restored.

Retaining the outgoing mixer settings does not reread or fingerprint its source files. If those files have moved since the song was loaded, you can still switch to another valid entry. Returning to the unavailable entry requires its sources to be readable and pass the appropriate checks again.

## Preparing a result before switching

If you need to build a result that describes the replacement, you can supply a `BeforeActivation` callback to `activate()` or either `add_and_activate()` overload. You receive the prepared replacement transport while the current entry is still active. This lets you copy track names, settings, and other result data before committing the switch.

If your callback throws, the replacement is released and the current set and playback stay unchanged. Selecting the already active entry does not call the callback, since no replacement is prepared. Use the callback only to inspect the candidate and prepare your result; do not start playback, change the transport, or call back into the set from it. The callback runs on the same control thread and is not retained after the operation.

## Playback ownership

The set owns one active transport. Inactive entries keep their configuration values without keeping their audio buffered. Preparing a switch temporarily holds the current and replacement playback resources together, allowing a failed switch to leave the current song alone. After success, the previous transport and its resources are released before `activate()` returns.

The pointer returned by `transport()` is borrowed. Use it for playback and mixer commands, and get it again after successfully switching to a different entry; do not delete it or keep using the old pointer. Adding an entry through `add()`, reordering entries, removing an inactive entry, or selecting the active entry again does not replace the active transport. Likewise, `active_entry()` returns an entry identity, so moving a song in the order does not change which song is active.

You can [remove the active entry](SongSet.md#removing-an-entry) after stopping its transport. Removal releases that transport and leaves no active song. Get the transport pointer again after activating another entry.

Switching to a different entry prepares files and waits for buffering, so call it outside the audio callback and away from the interface's main thread when keeping an interface responsive. All operations on a set and its transport belong to the same control thread.

`SongSet` uses the usual audio output and exponential smoothing by default. You can supply a `Transport::OutputFactory` and a `VolumeSmoothing` choice when constructing it. An empty output factory is rejected. Tests use a silent output so they can check switching and resource release without playing sound through your device.
