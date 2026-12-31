import copy
import json
import pathlib
import sys
import tempfile

sys.dont_write_bytecode = True

from song_load_console_test import create_song, quote, read, require, run
from song_relink_console_test import expected_relink, move_sources, relink


def named_song(folder):
    stems, file, song = create_song(folder)
    song["name"] = '  Song "One" Ω  '
    song["key"] = "D♭ major"
    file.write_text(json.dumps(song, ensure_ascii=False))
    return stems, file, song


def saving(folder):
    stems, file, song = named_song(folder)
    copied = folder / "Another mix.plsong"
    output, errors = run(file, "play\nseek 0.25\nvolume 1 0.625\nsave\n"
        f"save-as {quote(copied)}\nstatus\npause\nsave\nquit\n", folder)
    expected = copy.deepcopy(song)
    expected["tracks"][1]["volume"] = 0.625
    require(not errors and output.count("Saved ") == 3 and
            "playing: 0.25 / 1 seconds" in output and read(file) == expected and read(copied) == expected,
            "Save or Save As lost supplied text or changed playback: " + errors)
    for _ in range(2):
        _, errors = run(copied, "save\nquit\n", folder)
        require(not errors and read(copied) == expected,
                "Reopening and saving changed name, key, identities, or settings: " + errors)
    _, errors = run(stems, f"open {quote(copied)}\nsave\nquit\n", folder)
    require(not errors and read(copied) == expected, "Open command did not retain metadata on saving: " + errors)


def opening(folder):
    stems, file, song = named_song(folder)
    for index, fields in enumerate([{"name": "Name only"}, {"key": "F♯ minor"}, {}]):
        partial = copy.deepcopy(song)
        partial.pop("name")
        partial.pop("key")
        partial.update(fields)
        path = folder / f"Partial {index}.plsong"
        path.write_text(json.dumps(partial, ensure_ascii=False))
        copied = folder / f"Partial copy {index}.plsong"
        _, errors = run(file, f"open {quote(path)}\nsave-as {quote(copied)}\nquit\n", folder)
        require(not errors and read(copied) == partial,
                "Opening a partial configuration inherited metadata from the previous song: " + errors)
    invalid_files = []
    for field, value in [("name", ""), ("key", None), ("key", "C\nminor")]:
        invalid = copy.deepcopy(song)
        invalid[field] = value
        path = folder / f"Invalid {len(invalid_files)}.plsong"
        path.write_text(json.dumps(invalid))
        invalid_files.append(path)
    failed_destination = folder / "Missing" / "Failed.plsong"
    output, errors = run(file, "play\npause\nseek 0.25\n" +
        "".join(f"open {quote(path)}\n" for path in invalid_files) +
        f"save-as {quote(failed_destination)}\nstatus\nsave\nquit\n", folder)
    require(errors.count("PlaySet:") == len(invalid_files) + 1 and
            "paused: 0.25 / 1 seconds; master-volume=0.375 master-mute=on" in output and
            read(file) == song and not failed_destination.exists(),
            "Failed loads or saves changed current metadata, playback, or save destination: " + errors)
    fresh = folder / "Fresh.plsong"
    _, errors = run(stems, f"save-as {quote(fresh)}\nquit\n", folder)
    require(not errors and "name" not in read(fresh) and "key" not in read(fresh),
            "Stem-only saving inferred a name or key from the source: " + errors)


def relinking(folder):
    stems, file, song = named_song(folder)
    original = file.read_bytes()
    replacement, names = move_sources(stems)
    expected = expected_relink(song, replacement, names)
    output, errors = relink(file, replacement, "status\nquit\n")
    require(not errors and "stopped: 0 / 1 seconds" in output and file.read_bytes() == original,
            "Relinking wrote the configuration before saving: " + errors)
    copied = folder / "Relinked.plsong"
    _, errors = relink(file, replacement, f"save-as {quote(copied)}\nopen {quote(copied)}\nsave\nquit\n")
    require(not errors and read(copied) == expected and file.read_bytes() == original,
            "Startup relinking or subsequent saving lost name or key: " + errors)
    output, errors = run(replacement, f"play\nseek 0.5\nrelink {quote(file)} {quote(replacement)}\n"
        "status\nsave\nquit\n", folder)
    require(not errors and "stopped: 0 / 1 seconds" in output and read(file) == expected,
            "Relink command or Save changed supplied metadata or unrelated settings: " + errors)


if __name__ == "__main__":
    case = {"saving": saving, "opening": opening, "relinking": relinking}[sys.argv[2]]
    with tempfile.TemporaryDirectory(prefix="playset-song-metadata-") as temporary:
        case(pathlib.Path(temporary))
