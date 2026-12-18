# AbletonProject

The project helpers find Live Sets in a selected folder and pass the chosen file to the existing song importer. You do not need to know the `.als` filename before inspecting a project.

## Finding sets

Declared in `src/importing/ableton/ableton_project.hpp`:

```cpp
auto candidates = playset::discover_ableton_sets(project_folder);
```

You receive absolute paths to regular `.als` files directly inside that folder. The extension ignores letter case, and the paths are sorted so repeated inspection gives you a consistent list. Discovery does not open or parse those documents.

Backup folders and other subfolders are not scanned. Symlink entries are not included. A valid folder with no matching files returns an empty list; a missing path or a path that is not a folder raises an exception.

## Importing a project

```cpp
auto imported = playset::import_ableton_project(project_folder);
```

If the folder contains exactly one candidate, that set is imported automatically. The result is the same `ImportedSong` you receive from [SongImport](../SongImport.md), including its opened stems and playback-relative timing.

After the selected set imports successfully, its project folder is checked for [artwork](../artwork/ArtworkLoading.md). A usable `Album.jpg` or `Album.png` is attached to the result as owned PNG data. Missing or unreadable artwork leaves that field empty without rejecting the song.

If there are no candidates, importing raises an exception. If there are several, it raises `AbletonSetSelectionRequired` instead of selecting a file for you. Its `candidates()` function gives you a read-only reference to the choices; keep the exception alive while using that reference, or copy the paths you need.

After obtaining an explicit choice from the user, pass its filename or absolute path:

```cpp
auto imported = playset::import_ableton_project(project_folder, selected_set);
```

A relative selection is resolved against the project folder, not the process's working directory. The folder is inspected again, and the selected file must still match one of its direct candidates. A file from a different folder, a backup set, or a file that disappeared cannot silently become the selected source.

## Failures and ownership

A selection request is different from a malformed or unreadable set. Even if one candidate is invalid, several candidates still require an explicit choice. Once you choose a set, its normal import checks apply; the helpers do not switch to another candidate if it fails.

The helpers do not receive or replace a current transport. A failure leaves any earlier imported result owned by its caller, and successful importing prepares audio without starting playback. Source sets and audio files are not rewritten or deleted.
