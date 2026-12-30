import copy
import json
import pathlib
import sys
import tempfile
import xml.etree.ElementTree as ET

sys.dont_write_bytecode = True

from importing.generate_ableton_compatibility_fixtures import add_track, audio_file, document, value, write_set
from song_load_console_test import quote, read, require, run
from song_relink_console_test import relink


def timing_lines(output):
    return [line.lstrip("> ") for line in output.splitlines()
            if line.lstrip("> ").startswith(("timing:", "tempo:", "meter:", "sections:", "section-"))]


def create_song(folder):
    project = folder / "Project Ω"
    stems = project / "Stems"
    stems.mkdir(parents=True)
    audio_file(stems / "Piano & Guide Ω.wav", 4, 1)
    audio_file(stems / "Bass.wav", 3, 2)
    audio_file(stems / "Guide.wav", 4, 1)
    root = document("8", 7)
    add_track(root.find("LiveSet/Tracks"), "8", "Guide.wav", 4, True, 2)
    events = root.find(".//Tempo/ArrangerAutomation/Events")
    events.clear()
    for beat, bpm in [(-63072000, 120), (8, 120), (10, 90), (10, 100), (12, 100), (20, 100)]:
        ET.SubElement(events, "FloatEvent", Time=str(beat), Value=str(bpm))
    locators = root.find("LiveSet/Locators/Locators")
    locators.clear()
    for beat, name in [(8, "Verse Ω"), (9, 'Chorus "One"'), (11, "Verse Ω")]:
        locator = ET.SubElement(locators, "Locator")
        value(locator, "Time", beat)
        value(locator, "Name", name)
    source = project / "Timing.als"
    write_set(source, root)
    original_source = source.read_bytes()
    first = folder / "First Mix.plsong"
    second = folder / 'Second "Mix" Ω.plsong'
    output, errors = run(source, (
        "timing\nsections\nvolume 0 0.25\nmute 0 on\nsolo 0 on\nsoli 1 on\nvolume 2 0\n"
        "master-volume 0.375\nmaster-mute on\n"
        f"save-as {quote(first)}\nplay\nseek 0.25\nsave-as {quote(second)}\nstatus\n"
        "pause\nsave\nstatus\nstop\ntiming\nsections\nquit\n"
    ), folder)
    require(not errors and output.count("Saved ") == 3, "Imported saving failed: " + errors)
    require("playing: 0.25 / 4 seconds" in output and "paused: 0.25 / 4 seconds" in output,
            "Saving changed playback state or position")
    saved = read(second)
    require(read(first) == saved, "Save or Save As changed identity, timing, fingerprints, order, or settings")
    require(source.read_bytes() == original_source, "Saving modified the source Live Set")
    timing = saved["timing"]
    tempos = timing["tempoMap"]
    require(tempos[0] == {"beat": 0, "bpm": 120, "interpolation": "linear"} and
            tempos[1]["beat"] == tempos[2]["beat"] == 2 and
            tempos[1]["bpm"] == 90 and tempos[2]["bpm"] == 100 and
            tempos[-1]["interpolation"] == "step", "Imported tempo ramp or simultaneous points were lost")
    require(timing["timeSignatures"] == [
        {"beat": 0, "numerator": 4, "denominator": 4},
        {"beat": 2, "numerator": 3, "denominator": 4},
        {"beat": 4, "numerator": 7, "denominator": 8}], "Imported time signatures shifted or changed")
    sections = timing["sections"]
    require([section["id"] for section in sections] == ["section-0", "section-1", "section-2"] and
            [section["name"] for section in sections] == ["Verse Ω", 'Chorus "One"', "Verse Ω"] and
            sections[0]["startSeconds"] == 0 and sections[-1]["endSeconds"] == 4 and
            sections[0]["endSeconds"] == sections[1]["startSeconds"] and
            sections[1]["endSeconds"] == sections[2]["startSeconds"], "Section names or boundaries changed")
    require("locators" not in timing and saved["fingerprint"]["stemCount"] == 2 and
            saved["tracks"][2]["fingerprint"] is None, "Saving kept raw locators or fingerprinted reference audio")
    lines = timing_lines(output)
    require(lines and lines[:len(lines) // 2] == lines[len(lines) // 2:],
            "Saving or transport commands changed the reported timing")
    return project, stems, source, second, saved, lines[:len(lines) // 2]


def imported(folder):
    project, _, _, file, saved, expected_lines = create_song(folder)
    reopened, errors = run(file, "timing\nsections\nstatus\nsave\nquit\n", folder)
    require(not errors and timing_lines(reopened) == expected_lines and read(file) == saved,
            "Reopening an imported song changed timing or settings: " + errors)
    copied = folder / "Project Mix.plsong"
    _, errors = run(project, f"save-as {quote(copied)}\nquit\n", folder)
    require(not errors and read(copied)["timing"] == saved["timing"],
            "Project folder timing could not be saved: " + errors)


def restoration(folder):
    _, stems, _, file, saved, _ = create_song(folder)
    saved["id"] = "persistent-song"
    for track, identifier in zip(saved["tracks"], ["track-42", "track-7", "reference-9"]):
        track["id"] = identifier
    saved["tracks"].reverse()
    for section, identifier in zip(saved["timing"]["sections"], ["section-42", "section-7", "section-19"]):
        section["id"] = identifier
    file.write_text(json.dumps(saved))
    baseline, errors = run(file, "timing\nsections\nquit\n", folder)
    require(not errors, "Could not reopen persistent timing: " + errors)
    copied = folder / "Reopened.plsong"
    _, errors = run(stems, f"open {quote(file)}\nvolume 1 0.625\nsave\nsave-as {quote(copied)}\nquit\n", folder)
    expected = copy.deepcopy(saved)
    expected["tracks"][1]["volume"] = 0.625
    require(not errors and read(file) == expected and read(copied) == expected,
            "Open or saving replaced persistent identity, order, timing, or settings: " + errors)
    for _ in range(2):
        output, errors = run(copied, "timing\nsections\nsave\nquit\n", folder)
        require(not errors and timing_lines(output) == timing_lines(baseline) and read(copied) == expected,
                "Repeated opening or saving changed timing precision or section identity")

    for timing in [None, {"tempoMap": saved["timing"]["tempoMap"]},
                   {"timeSignatures": saved["timing"]["timeSignatures"]},
                   {"sections": saved["timing"]["sections"]}, {"sections": []}]:
        partial = copy.deepcopy(expected)
        if timing is None:
            partial.pop("timing")
            partial["schemaVersion"] = 1
        else:
            partial["timing"] = timing
        partial_file = folder / "Partial.plsong"
        partial_file.write_text(json.dumps(partial))
        output, errors = run(file, f"open {quote(partial_file)}\ntiming\nsections\nsave\nquit\n", folder)
        partial["schemaVersion"] = 2
        require(not errors and read(partial_file) == partial,
                "Saving partial or legacy timing invented or dropped collections: " + errors)
        if timing is None:
            require("No timing is available" in output and "No sections are available" in output,
                    "A song without timing inherited the previous song's maps")

    invalid_files = []
    for name in ["Tempo", "Sections", "Sources"]:
        invalid = copy.deepcopy(expected)
        if name == "Tempo":
            invalid["timing"]["tempoMap"][0]["bpm"] = 0
        elif name == "Sections":
            invalid["timing"]["sections"][1]["id"] = invalid["timing"]["sections"][0]["id"]
        else:
            invalid["stemFolder"] = str(folder / "Missing stems")
        path = folder / (name + ".plsong")
        path.write_text(json.dumps(invalid))
        invalid_files.append(path)
    missing_destination = folder / "Missing" / "Failed.plsong"
    output, errors = run(file, "play\npause\nseek 0.25\n" +
        "".join(f"open {quote(path)}\n" for path in invalid_files) +
        f"save-as {quote(missing_destination)}\ntiming\nsections\nstatus\nsave\nquit\n", folder)
    require(errors.count("PlaySet:") == 4 and not missing_destination.exists() and read(file) == expected and
            timing_lines(output) == timing_lines(baseline) and "paused: 0.25 / 4 seconds" in output,
            "Failed Open or Save As changed the current song, timing, playback, or destination: " + errors)


def relinking(folder):
    _, stems, _, file, saved, expected_lines = create_song(folder)
    original = file.read_bytes()
    replacement = folder / "Replacement Ω"
    stems.rename(replacement)
    names = {"Piano & Guide Ω.wav": "Zebra.wav", "Bass.wav": "Apple.wav", "Guide.wav": "MD Cues.wav"}
    for old, new in names.items():
        (replacement / old).rename(replacement / new)
    output, errors = relink(file, replacement, "timing\nsections\nstatus\nquit\n")
    require(not errors and file.read_bytes() == original and timing_lines(output) == expected_lines and
            "stopped: 0 / 4 seconds" in output, "Startup relinking changed timing or saved without asking: " + errors)
    startup_copy = folder / "Startup relink.plsong"
    _, errors = relink(file, replacement, f"save-as {quote(startup_copy)}\nquit\n")
    expected = copy.deepcopy(saved)
    expected["stemFolder"] = str(replacement.resolve())
    for track in expected["tracks"]:
        track["file"] = names[track["file"]]
    require(not errors and read(startup_copy) == expected and file.read_bytes() == original,
            "Saving after startup relinking changed timing, identity, or settings: " + errors)
    copied = folder / "Relinked copy.plsong"
    output, errors = run(replacement, f"play\nseek 0.5\nrelink {quote(file)} {quote(replacement)}\n"
        f"timing\nsections\nsave-as {quote(copied)}\nopen {quote(copied)}\ntiming\nsections\nsave\nquit\n", folder)
    require(not errors and read(copied) == expected and file.read_bytes() == original and
            timing_lines(output) == expected_lines * 2,
            "Relink command, saving, or reopening changed timing, source assignments, or settings: " + errors)


if __name__ == "__main__":
    case = {"imported": imported, "restoration": restoration, "relinking": relinking}[sys.argv[2]]
    with tempfile.TemporaryDirectory(prefix="playset-song-timing-") as temporary:
        case(pathlib.Path(temporary))
