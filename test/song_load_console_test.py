import json
import pathlib
import struct
import subprocess
import sys
import tempfile
import wave


def require(condition, message):
    if not condition:
        raise AssertionError(message)


def quote(path):
    return json.dumps(str(path), ensure_ascii=False)


def run(source, commands, folder, success=True):
    result = subprocess.run(
        [sys.argv[1], "--transport", str(source)], input=commands,
        cwd=folder, capture_output=True, text=True, timeout=10,
    )
    require((result.returncode == 0) == success, "Unexpected exit status: " + result.stderr)
    return result.stdout, result.stderr


def read(path):
    return json.loads(path.read_text())


def create_song(folder):
    stems = folder / "stems"
    stems.mkdir()
    for name, value in [("Bass.wav", 8192), ("Drums.wav", 4096), ("Guide.wav", 8192)]:
        with wave.open(str(stems / name), "wb") as audio:
            audio.setparams((1, 2, 8000, 0, "NONE", "not compressed"))
            audio.writeframes(struct.pack("<h", value) * 8000)
    file = folder / 'Example "Song" Ω.PLSONG'
    _, errors = run(stems, (
        "volume 0 0.125\nmute 0 on\nsolo 0 on\nsoli 1 on\nvolume 2 0\n"
        f"master-volume 0.375\nmaster-mute on\nsave-as {quote(file)}\nquit\n"
    ), folder)
    require(not errors, "Could not create saved test configuration: " + errors)
    song = read(file)
    song["id"] = "persistent-song"
    for track, id in zip(song["tracks"], ["track-42", "track-7", "reference-9"]):
        track["id"] = id
    song["tracks"].reverse()
    file.write_text(json.dumps(song))
    return stems, file, song


def startup(folder):
    _, file, song = create_song(folder)
    output, errors = run(file, "tracks\nmeters\nstatus\nvolume 1 0.625\nsave\nquit\n", folder)
    require(not errors and 'Opened ' in output and output.count("Saved ") == 1,
            "Startup loading or save-back failed: " + errors)
    require("0: Guide volume=0 mute=off solo=off" in output and
            "1: Drums volume=1 mute=off solo=on" in output and
            "2: Bass volume=0.125 mute=on solo=on" in output,
            "Startup did not restore track order and independent mixer settings")
    require("stopped: 0 / 1 seconds; master-volume=0.375 master-mute=on" in output,
            "Startup did not restore master settings into stopped playback")
    require("frames=0 source=[0, 0)" in output and
            "track 2: pre-fader peak=[0, 0] rms=[0, 0] post-fader peak=[0, 0] rms=[0, 0]" in output and
            "output: peak=[0, 0] rms=[0, 0] clipped-samples=0" in output,
            "Loaded configuration did not expose stopped meters for every restored track")
    updated = read(file)
    expected = json.loads(json.dumps(song))
    expected["tracks"][1]["volume"] = 0.625
    require(updated == expected, "Save-back changed identity or other saved settings")
    output, errors = run(file, "save\nquit\n", folder)
    require(not errors and read(file) == expected, "A second load/save cycle changed the configuration")


def opening(folder):
    stems, file, song = create_song(folder)
    baseline = folder / "Baseline.plsong"
    copy = folder / "Copy.plsong"
    invalid = folder / "Invalid.plsong"
    invalid.write_text("not json")
    output, errors = run(stems, (
        f"save-as {quote(baseline)}\nopen missing.plsong\nvolume 0 0.5\nsave\n"
        f"open {quote(file)}\ntracks\nmeters\nvolume 1 0.25\nopen {quote(invalid)}\nsave\n"
        f"save-as {quote(copy)}\nvolume 2 0.875\nsave\nquit\n"
    ), folder)
    require(errors.count("PlaySet:") == 2 and output.count("Opened ") == 1,
            "Failed opens did not report errors and continue: " + errors)
    require(read(baseline)["id"] != song["id"] and read(baseline)["tracks"][0]["volume"] == 0.5,
            "A failed open lost the original capture or save destination")
    require(output.count("meters: generation=0 frames=0 source=[0, 0)") == 1,
            "Opening a configuration retained readings from the previous transport")
    saved, copied = read(file), read(copy)
    require(saved["id"] == copied["id"] == song["id"] and
            [track["id"] for track in copied["tracks"]] == [track["id"] for track in song["tracks"]],
            "Open/Save As regenerated persistent IDs")
    require(saved["tracks"][1]["volume"] == 0.25 and copied["tracks"][2]["volume"] == 0.875 and
            saved["tracks"][2]["volume"] == 0.125,
            "Failed open or Save As changed the remembered destination")
    require(invalid.read_text() == "not json", "A failed open changed the rejected file")


def failures(folder):
    stems, file, song = create_song(folder)
    missing = folder / "Missing Sources.plsong"
    wrong = folder / "Wrong Audio.plsong"
    swapped = folder / "Swapped.plsong"
    bad = json.loads(json.dumps(song))
    bad["stemFolder"] = str(folder / "missing-stems")
    missing.write_text(json.dumps(bad))
    bad = json.loads(json.dumps(song))
    bad["fingerprint"]["digest"] = "0" * 64
    wrong.write_text(json.dumps(bad))
    bad = json.loads(json.dumps(song))
    bad["tracks"][1]["file"], bad["tracks"][2]["file"] = bad["tracks"][2]["file"], bad["tracks"][1]["file"]
    swapped.write_text(json.dumps(bad))
    syntax = ['open', 'open ""', 'open "unterminated', f'open {quote(file)} extra', 'open wrong.wav']
    output, errors = run(file, (
        "\n".join(syntax) + "\n" +
        f"open {quote(missing)}\nopen {quote(wrong)}\nopen {quote(swapped)}\n"
        "volume 1 0.75\nsave\ntracks\nquit\n"
    ), folder)
    require(errors.count("PlaySet:") == 8 and output.count("Opened ") == 1,
            "Invalid opens were accepted or broke the command loop: " + errors)
    require(read(file)["id"] == song["id"] and read(file)["tracks"][1]["volume"] == 0.75,
            "A rejected open changed the active song or destination")
    require(missing.exists() and wrong.exists() and swapped.exists() and stems.exists(),
            "A rejected open deleted a source or configuration")
    for source in [missing, wrong, swapped, folder / "absent.plsong"]:
        output, errors = run(source, "quit\n", folder, success=False)
        require("Commands:" not in output and "PlaySet:" in errors,
                "Invalid startup opened an incomplete console")


def transport_states(folder):
    stems, file, song = create_song(folder)
    output, errors = run(stems, (
        f"play\nseek 0.25\nopen {quote(file)}\nstatus\npause\nopen {quote(file)}\n"
        "status\nplay\nseek 0.5\npause\nstop\n"
        f"open {quote(file)}\nstatus\nsave\nquit\n"
    ), folder)
    require(errors.count("PlaySet:") == 1 and "Pause or stop playback" in errors,
            "Open was not rejected while playing")
    require("playing: 0.25 / 1 seconds; master-volume=1 master-mute=off" in output,
            "Rejected open changed playing transport state")
    require(output.count("Opened ") == 2 and
            output.count("stopped: 0 / 1 seconds; master-volume=0.375 master-mute=on") >= 2,
            "Successful open did not reset to stopped at frame zero")
    require(read(file) == song, "Transport commands or save changed the loaded configuration")


def main():
    for case in [startup, opening, failures, transport_states]:
        with tempfile.TemporaryDirectory(prefix="playset-song-load-console-") as temporary:
            case(pathlib.Path(temporary))


if __name__ == "__main__":
    main()
