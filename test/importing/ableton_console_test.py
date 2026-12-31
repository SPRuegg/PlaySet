import gzip
import binascii
import json
import pathlib
import shutil
import struct
import subprocess
import sys
import tempfile
import wave
import xml.etree.ElementTree as ET
import zlib


def require(condition, message):
    if not condition:
        raise AssertionError(message)


def quote(path):
    return json.dumps(str(path), ensure_ascii=False)


def run(source, commands, success=True, selection=None):
    arguments = [sys.argv[1], "--transport", str(source)]
    if selection is not None:
        arguments.append(str(selection))
    result = subprocess.run(
        arguments, input=commands,
        capture_output=True, text=True, timeout=15,
    )
    require((result.returncode == 0) == success, "Unexpected exit status: " + result.stderr)
    return result.stdout, result.stderr


def wav(file, frames=8000):
    with wave.open(str(file), "wb") as audio:
        audio.setparams((1, 2, 8000, 0, "NONE", "not compressed"))
        audio.writeframes(struct.pack("<h", 8192) * frames)


def value(parent, name, text):
    return ET.SubElement(parent, name, Value=str(text))


def create_set(file, sources, duration=1, tempo="120", meter="201", malformed_locator=False):
    root = ET.Element("Ableton")
    live = ET.SubElement(root, "LiveSet")
    tracks = ET.SubElement(live, "Tracks")
    for path in sources:
        node = ET.SubElement(tracks, "AudioTrack")
        for name in ["DeviceChain", "MainSequencer", "Sample", "ArrangerAutomation", "Events", "AudioClip"]:
            node = ET.SubElement(node, name)
        value(node, "CurrentStart", 10)
        value(node, "CurrentEnd", 10 + duration)
        value(node, "IsWarped", "false")
        loop = ET.SubElement(node, "Loop")
        for name, text in [("LoopStart", 0), ("StartRelative", 0), ("LoopEnd", duration), ("LoopOn", "false")]:
            value(loop, name, text)
        ref = ET.SubElement(ET.SubElement(node, "SampleRef"), "FileRef")
        value(ref, "Path", path)
    mixer = ET.SubElement(ET.SubElement(ET.SubElement(live, "MasterTrack"), "MasterChain"), "Mixer")
    value(ET.SubElement(mixer, "Tempo"), "Manual", tempo)
    value(ET.SubElement(mixer, "TimeSignature"), "Manual", meter)
    locators = ET.SubElement(ET.SubElement(live, "Locators"), "Locators")
    for beat, name in [(20, "Verse Ω"), (21, 'Chorus "One"'), (22, "End")]:
        node = ET.SubElement(locators, "Locator")
        value(node, "Time", beat)
        value(node, "Name", name)
    if malformed_locator:
        value(ET.SubElement(locators, "Locator"), "Time", "not a beat")
    file.write_bytes(gzip.compress(ET.tostring(root, encoding="utf-8")))


def create_timed_set(file, sources, beat_positions):
    create_set(file, sources)
    root = ET.fromstring(gzip.decompress(file.read_bytes()))
    for clip in root.findall(".//AudioClip"):
        clip.find("CurrentStart").set("Value", "20" if beat_positions else "10")
        clip.find("CurrentEnd").set("Value", "21.5" if beat_positions else "11")
    mixer = root.find("LiveSet/MasterTrack/MasterChain/Mixer")
    for parameter, kind, points in [
        ("Tempo", "FloatEvent", [(-63072000, 120), (21, 120), (21, 60)]),
        ("TimeSignature", "EnumEvent", [(-63072000, 201), (21, 200)]),
    ]:
        events = ET.SubElement(ET.SubElement(mixer.find(parameter), "ArrangerAutomation"), "Events")
        for beat, number in points:
            ET.SubElement(events, kind, Time=str(beat), Value=str(number))
    file.write_bytes(gzip.compress(ET.tostring(root, encoding="utf-8")))


with tempfile.TemporaryDirectory(prefix="playset-ableton-console-") as temporary:
    folder = pathlib.Path(temporary)
    stems = folder / "Stems"
    stems.mkdir()
    bass, guide = stems / "Bass.wav", stems / "Guide.wav"
    wav(bass)
    wav(guide)
    file = folder / 'Example "Set" Ω.ALS'
    create_set(file, [guide, bass])
    output, errors = run(file, "status\ntracks\ntiming\nsections\nmeters\nquit\n")
    require(not errors and "Imported " in output, "Startup import failed: " + errors)
    require("stopped: 0 / 1 seconds; master-volume=1 master-mute=off" in output,
            "Import did not create stopped playback with independent master settings")
    require("0: Guide volume=1 mute=off solo=off" in output and "1: Bass volume=1 mute=off solo=off" in output,
            "Arrangement track order was lost")
    require("tempo: beat=0 bpm=120 interpolation=step" in output and "meter: beat=0 4/4" in output,
            "Imported tempo or meter was not available")
    require("timing: tempo-points=1 time-signatures=1" in output and
            'section-0: "Verse Ω" start=0 end=0.5' in output and
            'section-1: "Chorus \\"One\\"" start=0.5 end=1' in output,
            "Playback-relative section display was wrong")
    require("locator-" not in output and "locators=" not in output, "Console duplicated raw locators")
    require("frames=0 source=[0, 0)" in output, "Imported stopped playback had active meters")
    timing_output, errors = run(file, "timing\nquit\n")
    require(not errors and "sections: count=" not in timing_output and "section-0:" not in timing_output,
            "Timing command printed sections")
    section_output, errors = run(file, "sections\nquit\n")
    require(not errors and "sections: count=2" in section_output and
            "tempo: beat=" not in section_output and "meter: beat=" not in section_output,
            "Sections command printed timing maps or omitted sections")

    saved = folder / "Existing.plsong"
    output, errors = run(stems, f"volume 0 0.25\nmaster-volume 0.375\nsave-as {quote(saved)}\nquit\n")
    require(not errors and saved.exists(), "Could not prepare saved configuration")
    baseline = saved.read_bytes()
    invalid = folder / "Invalid.als"
    create_set(invalid, [bass], tempo="0")
    no_meter = folder / "No meter.als"
    create_set(no_meter, [bass], meter="495")
    missing = folder / "Missing stems.als"
    create_set(missing, [folder / "Missing.wav"])
    invalid_bytes = invalid.read_bytes()
    output, errors = run(saved, f"play\npause\nseek 0.25\nimport {quote(invalid)}\nimport {quote(no_meter)}\n"
                         f"import {quote(missing)}\nstatus\ntracks\nsave\nquit\n")
    require(errors.count("PlaySet:") == 3, "Required import failures were not reported: " + errors)
    require("paused: 0.25 / 1 seconds; master-volume=0.375 master-mute=off" in output and
            "0: Bass volume=0.25" in output and saved.read_bytes() == baseline,
            "Failed imports changed playback, mixer settings, or save destination")
    require(invalid.read_bytes() == invalid_bytes and bass.exists(), "Import modified rejected files or source audio")

    imported_save = folder / "Imported.plsong"
    output, errors = run(saved, f"import {quote(file)}\nstatus\ntracks\ntiming\nsections\n"
                        f"save\nsave-as {quote(imported_save)}\nplay\npause\nseek 0.25\ntiming\nsections\n"
                        f"import {quote(invalid)}\nopen {quote(folder / 'Missing.plsong')}\ntiming\nsections\n"
                        f"open {quote(saved)}\ntiming\nsections\nsave\nquit\n")
    require(errors.count("PlaySet:") == 3 and "Choose a destination with save-as first." in errors and
            imported_save.exists(), "Import did not reset the destination or allow Save As: " + errors)
    require(output.count("timing: tempo-points=1 time-signatures=1") == 3 and
            "No timing is available for this song." in output and
            "No sections are available for this song." in output and
            output.count("sections: count=2") == 3,
            "Transport operations, failed importing, or Open mishandled session timing")
    require("stopped: 0 / 1 seconds; master-volume=1 master-mute=off" in output and
            "0: Guide volume=1 mute=off solo=off" in output and saved.read_bytes() == baseline,
            "Successful importing inherited settings or overwrote the previous destination")

    output, errors = run(file, f"play\nimport {quote(file)}\nstatus\npause\n"
                        "import\nimport path with spaces.als\ntiming extra\nsections extra\ntiming\nsections\nquit\n")
    require(errors.count("PlaySet:") == 5 and "Pause or stop playback" in errors and
            "playing: 0 / 1 seconds" in output and output.count("Imported ") == 1,
            "Import guard or command validation changed playback")
    require("timing: tempo-points=1 time-signatures=1" in output,
            "Rejected commands discarded imported timing")

    warning_set = folder / "Warning.als"
    create_set(warning_set, [bass], malformed_locator=True)
    output, errors = run(warning_set, "timing\nsections\nquit\n")
    require("PlaySet warning: Ableton locator 4:" in errors and "sections: count=2" in output,
            "Optional locator warning prevented import or was not shown")

    for beat_positions in (False, True):
        timed_project = folder / ("Beat positions" if beat_positions else "Second positions")
        timed_project.mkdir()
        timed_set = timed_project / "Timing.als"
        create_timed_set(timed_set, [guide, bass], beat_positions)
        for source in (timed_set, timed_project):
            output, errors = run(source, "status\ntiming\nsections\nquit\n")
            require(not errors and "stopped: 0 / 1 seconds" in output,
                    "Timed set did not load stopped: " + errors)
            require("tempo: beat=0 bpm=120" in output and "tempo: beat=1 bpm=60" in output and
                    "meter: beat=1 3/4" in output and
                    'section-0: "Verse Ω" start=0 end=0.5' in output and
                    'section-1: "Chorus \\"One\\"" start=0.5 end=1' in output,
                    "Clip interpretation changed playback-relative timing or sections: " + output)

        root = ET.fromstring(gzip.decompress(timed_set.read_bytes()))
        for clip in root.findall(".//AudioClip"):
            clip.find("CurrentEnd").set("Value", "21.25" if beat_positions else "10.75")
        timed_set.write_bytes(gzip.compress(ET.tostring(root)))
        output, errors = run(saved, f"seek 0.25\nimport {quote(timed_set)}\n"
                             f"import {quote(timed_project)}\nstatus\ntracks\nquit\n")
        require(errors.count("PlaySet:") == 2 and
                "stopped: 0.25 / 1 seconds; master-volume=0.375 master-mute=off" in output and
                "0: Bass volume=0.25" in output and saved.read_bytes() == baseline,
                "Rejected clip ranges changed the current song: " + output + errors)

    no_locators = folder / "No locators.als"
    create_set(no_locators, [bass])
    root = ET.fromstring(gzip.decompress(no_locators.read_bytes()))
    root.find("LiveSet").remove(root.find("LiveSet/Locators"))
    no_locators.write_bytes(gzip.compress(ET.tostring(root)))
    output, errors = run(no_locators, "timing\nsections\nquit\n")
    require(not errors and "sections: count=0" in output, "Optional locators became required")
    run(invalid, "quit\n", success=False)
    run(missing, "quit\n", success=False)

    project = folder / "Project Ω"
    project.mkdir()
    project_set = project / "Main Set.ALS"
    create_set(project_set, [guide, bass])
    cover = project / "aLbUm.PnG"
    def png_chunk(kind, data):
        return struct.pack(">I", len(data)) + kind + data + struct.pack(">I", binascii.crc32(kind + data))
    cover.write_bytes(b"\x89PNG\r\n\x1a\n" +
                     png_chunk(b"IHDR", struct.pack(">IIBBBBB", 2, 1, 8, 2, 0, 0, 0)) +
                     png_chunk(b"IDAT", zlib.compress(b"\x00\xff\x00\x00\x00\xff\x00")) +
                     png_chunk(b"IEND", b""))
    output, errors = run(project, "status\ntracks\ntiming\nsections\nartwork\nquit\n")
    require(not errors and "artwork: PNG 2x1 bytes=" in output and "sections: count=2" in output and
            "0: Guide volume=1" in output, "Project startup lost audio, timing, or artwork: " + errors)
    output, errors = run(project_set, "artwork\nquit\n")
    require(not errors and "No imported artwork" in output, "Direct .als import unexpectedly searched for artwork")
    second_set = project / "Other Set.als"
    create_set(second_set, [bass])
    output, errors = run(project, "quit\n", success=False)
    require("Candidates:" in errors and "Main Set.ALS" in errors and "Other Set.als" in errors,
            "Ambiguous project did not report explicit choices")
    output, errors = run(project, "tracks\nartwork\nquit\n", selection=second_set.name)
    require(not errors and "0: Bass volume=1" in output and "artwork: PNG 2x1" in output,
            "Explicit startup selection failed: " + errors)
    run(project, "quit\n", success=False, selection=file)
    run(file, "quit\n", success=False, selection=project_set.name)
    output, errors = run(saved, f"seek 0.25\nimport {quote(project)}\nstatus\ntracks\nsave\n"
                        f"import {quote(project)} {quote(project_set.name)}\nartwork\ntiming\n"
                        f"import {quote(project)} {quote(invalid)}\nartwork\ntiming\n"
                        f"open {quote(saved)}\nartwork\nquit\n")
    require(errors.count("PlaySet:") == 2 and "Candidates:" in errors and
            "stopped: 0.25 / 1 seconds; master-volume=0.375" in output and saved.read_bytes() == baseline,
            "Rejected project import changed the previous song or destination")
    require(output.count("artwork: PNG 2x1") == 2 and
            output.count("timing: tempo-points=1 time-signatures=1") == 2 and
            "No imported artwork" in output, "Import failure or Open mishandled session artwork")
    output, errors = run(project, f"play\npause\nimport {quote(project)} {quote(second_set)}\n"
                        f"artwork\nimport {quote(file)}\nartwork\nquit\n", selection=project_set)
    require(not errors and output.count("Imported ") == 3 and
            output.count("artwork: PNG 2x1") == 1 and "No imported artwork" in output,
            "Paused project selection or importing without artwork failed: " + errors)
    second_set.unlink()
    output, errors = run(saved, f"import {quote(project)}\nartwork\nplay\nimport {quote(project)}\n"
                        "pause\nartwork\nimport bad.als extra\nimport path extra more\n"
                        'import "path" "unfinished\nartwork extra\nartwork\nquit\n')
    require(errors.count("PlaySet:") == 5 and "Pause or stop playback" in errors and
            output.count("artwork: PNG 2x1") == 3,
            "Project command validation or playing guard discarded artwork: " + errors)
    cover.write_text("invalid artwork")
    output, errors = run(project, "artwork\nstatus\nquit\n")
    require(not errors and "No imported artwork" in output and "stopped: 0 / 1 seconds" in output,
            "Invalid optional artwork prevented project importing")
    empty_project = folder / "Empty project"
    empty_project.mkdir()
    output, errors = run(saved, f"import {quote(empty_project)}\nstatus\nsave\nquit\n")
    require(errors.count("PlaySet:") == 1 and "No .als files" in errors and saved.read_bytes() == baseline,
            "Empty project import changed the loaded configuration")

    for name in ["tone.m4a", "tone-alac.m4a"]:
        compressed_stems = folder / (name + "-stems")
        compressed_stems.mkdir()
        path = compressed_stems / name
        shutil.copyfile(pathlib.Path(sys.argv[2]) / name, path)
        # The generated compressed fixtures contain 11,025 frames at 44.1 kHz.
        compressed_set = folder / (name + ".als")
        create_set(compressed_set, [path], duration=0.25)
        compressed_save = folder / (name + ".plsong")
        output, errors = run(compressed_set, f"status\ntracks\ntiming\nsections\nsave-as {quote(compressed_save)}\nquit\n")
        require(not errors and "stopped: 0 / 0.25 seconds" in output and compressed_save.exists(),
                "Compressed collection import or saving failed: " + errors)
        reopened, errors = run(compressed_save, "timing\nsections\nstatus\nquit\n")
        require(not errors and "tempo: beat=0 bpm=120 interpolation=step" in reopened and
                "meter: beat=0 4/4" in reopened and "stopped: 0 / 0.25 seconds" in reopened,
                "Compressed song timing did not reopen: " + errors)
