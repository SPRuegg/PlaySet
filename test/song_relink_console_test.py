import json
import pathlib
import shutil
import subprocess
import sys
import tempfile

sys.dont_write_bytecode = True

from song_load_console_test import create_song, quote, read, require, run


def relink(file, folder, commands, success=True):
    result = subprocess.run(
        [sys.argv[1], "--relink", str(file), str(folder)], input=commands,
        cwd=file.parent, capture_output=True, text=True, timeout=10,
    )
    require((result.returncode == 0) == success, "Unexpected relink exit: " + result.stderr)
    return result.stdout, result.stderr


def move_sources(stems):
    replacement = stems.with_name("Replacement stems Ω")
    stems.rename(replacement)
    names = {"Bass.wav": "Zebra.wav", "Drums.wav": "Apple.wav", "Guide.wav": "MD Cues.wav"}
    for old, new in names.items():
        (replacement / old).rename(replacement / new)
    return replacement, names


def expected_relink(song, replacement, names):
    expected = json.loads(json.dumps(song))
    expected["stemFolder"] = str(replacement.resolve())
    for track in expected["tracks"]:
        track["file"] = names[track["file"]]
    return expected


def startup(folder):
    stems, file, song = create_song(folder)
    original = file.read_bytes()
    replacement, names = move_sources(stems)
    output, errors = relink(file, replacement, "tracks\nstatus\nquit\n")
    require(not errors and "Relinked " in output, "Startup relink failed: " + errors)
    require("0: MD Cues volume=0 mute=off solo=off" in output and
            "1: Apple volume=1 mute=off solo=on" in output and
            "2: Zebra volume=0.125 mute=on solo=on" in output,
            "Renaming or reordering changed mixer associations")
    require("stopped: 0 / 1 seconds; master-volume=0.375 master-mute=on" in output,
            "Relink did not restore stopped playback and master settings")
    require(file.read_bytes() == original, "Relink wrote the file without Save")
    saved_copy = folder / "Relinked copy.plsong"
    _, errors = relink(file, replacement, f"save-as {quote(saved_copy)}\nquit\n")
    expected = expected_relink(song, replacement, names)
    require(not errors and read(saved_copy) == expected, "Save As lost settings or locations")
    require(file.read_bytes() == original, "Save As changed the original configuration")
    _, errors = run(saved_copy, "save\nquit\n", folder)
    require(not errors and read(saved_copy) == expected, "Saved replacement could not reopen")
    _, errors = relink(file, replacement, "volume 1 0.625\nsave\nquit\n")
    expected["tracks"][1]["volume"] = 0.625
    require(not errors and read(file) == expected, "Save did not capture the relinked live settings")
    _, errors = run(file, "save\nquit\n", folder)
    require(not errors and read(file) == expected, "Save-back could not reopen")


def replacement(folder):
    stems, file, song = create_song(folder)
    sources, names = move_sources(stems)
    initial = folder / "Initial"
    shutil.copytree(sources, initial)
    baseline = folder / "Baseline.plsong"
    failed = folder / "missing" / "Failed.plsong"
    output, errors = run(initial, (
        f"save-as {quote(baseline)}\nplay\nseek 0.25\n"
        f"relink {quote(file)} {quote(sources)}\ntracks\nstatus\n"
        f"save-as {quote(failed)}\nvolume 1 0.5\nsave\nquit\n"
    ), folder)
    require(errors.count("PlaySet:") == 1 and "Relinked " in output,
            "Replacement or failed Save As handling failed: " + errors)
    require("stopped: 0 / 1 seconds; master-volume=0.375 master-mute=on" in output,
            "Successful replacement did not stop at zero")
    expected = expected_relink(song, sources, names)
    expected["tracks"][1]["volume"] = 0.5
    require(read(file) == expected and not failed.exists(), "Failed Save As changed destination")
    require(read(baseline)["id"] != song["id"], "Relink changed the previous save destination")


def failures(folder):
    stems, file, _ = create_song(folder)
    original = file.read_bytes()
    bad = folder / "Mismatch"
    shutil.copytree(stems, bad)
    (bad / "Bass.wav").write_bytes((stems / "Drums.wav").read_bytes())
    baseline = folder / "Baseline.plsong"
    output, errors = run(stems, (
        f"save-as {quote(baseline)}\nplay\nseek 0.25\n"
        "relink\nrelink one\nrelink one two extra\nrelink one \"unfinished\n"
        f"relink {quote(file)} {quote(bad)}\n"
        f"relink missing.plsong {quote(stems)}\n"
        f"relink {quote(file)} missing-folder\n"
        "status\nvolume 0 0.625\nsave\nquit\n"
    ), folder)
    require(errors.count("PlaySet:") == 7 and "Relinked " not in output,
            "Invalid requests were not rejected cleanly: " + errors)
    require("playing: 0.25 / 1 seconds" in output, "A failed request interrupted playback")
    require(read(baseline)["tracks"][0]["volume"] == 0.625,
            "A failed request lost the active capture or destination")
    require(file.read_bytes() == original, "A failed request changed the input file")
    for replacement_folder in [bad, folder / "missing"]:
        _, errors = relink(file, replacement_folder, "quit\n", success=False)
        require("PlaySet:" in errors, "Startup failure was not reported")
    result = subprocess.run([sys.argv[1], "--relink", str(file)],
                            capture_output=True, text=True, timeout=10)
    require(result.returncode == 1 and "Usage:" in result.stderr, "Missing startup folder accepted")


def duplicates(folder):
    stems, file, _ = create_song(folder)
    shutil.copyfile(stems / "Bass.wav", stems / "Drums.wav")
    _, errors = run(stems, (
        f"volume 0 0.125\nmute 0 on\nsoli 1 on\nsave-as {quote(file)}\nquit\n"
    ), folder)
    require(not errors, "Duplicate fixture creation failed: " + errors)
    song = read(file)
    replacement = folder / "Replacement"
    stems.rename(replacement)
    (replacement / "Drums.wav").rename(replacement / "Renamed.wav")
    _, errors = relink(file, replacement, "save\nquit\n")
    expected = expected_relink(song, replacement, {
        "Bass.wav": "Bass.wav", "Drums.wav": "Renamed.wav", "Guide.wav": "Guide.wav",
    })
    require(not errors and read(file) == expected, "Duplicate settings were not retained separately")
    before = file.read_bytes()
    (replacement / "Bass.wav").rename(replacement / "Other.wav")
    (replacement / "Renamed.wav").rename(replacement / "Another.wav")
    _, errors = relink(file, replacement, "quit\n", success=False)
    require("ambig" in errors.lower() and file.read_bytes() == before,
            "Ambiguous duplicate assignment was not rejected")


if __name__ == "__main__":
    for case in [startup, replacement, failures, duplicates]:
        with tempfile.TemporaryDirectory(prefix="playset-relink-") as temporary:
            case(pathlib.Path(temporary))
