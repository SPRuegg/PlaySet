import base64
import binascii
import copy
import json
import pathlib
import struct
import sys
import tempfile
import zlib

sys.dont_write_bytecode = True

from song_load_console_test import quote, read, require, run
from song_relink_console_test import relink
from song_timing_console_test import create_song


def png_chunk(kind, data):
    return struct.pack(">I", len(data)) + kind + data + struct.pack(">I", binascii.crc32(kind + data))


def save_cover(folder):
    project, stems, source, plain_file, plain, _ = create_song(folder)
    cover = project / "Album.png"
    cover.write_bytes(b"\x89PNG\r\n\x1a\n" +
        png_chunk(b"IHDR", struct.pack(">IIBBBBB", 2, 1, 8, 2, 0, 0, 0)) +
        png_chunk(b"IDAT", zlib.compress(b"\x00\xff\x00\x00\x00\xff\x00")) + png_chunk(b"IEND", b""))
    original = source.read_bytes(), cover.read_bytes()
    first = folder / "Cover first.plsong"
    second = folder / 'Cover "Mix" Ω.plsong'
    output, errors = run(project, (
        "artwork\nvolume 0 0.25\nmute 0 on\nsolo 0 on\nsoli 1 on\nvolume 2 0\n"
        "master-volume 0.375\nmaster-mute on\n"
        f"save-as {quote(first)}\nplay\nseek 0.25\nsave-as {quote(second)}\nstatus\n"
        "pause\nsave\nstatus\nstop\nartwork\nquit\n"
    ), folder)
    require(not errors and output.count("Saved ") == 3 and output.count("artwork: PNG 2x1 bytes=") == 2,
            "Project artwork was not saved or retained through transport operations: " + errors)
    require("playing: 0.25 / 4 seconds" in output and "paused: 0.25 / 4 seconds" in output,
            "Saving artwork changed playback state or position")
    saved = read(second)
    require(read(first) == saved, "Save or Save As changed the song identity, artwork, timing, or settings")
    image = saved["artwork"]
    png = base64.b64decode(image["data"], validate=True)
    require(set(image) == {"format", "width", "height", "data"} and image["format"] == "png" and
            image["width"] == 2 and image["height"] == 1 and png.startswith(b"\x89PNG\r\n\x1a\n") and
            struct.unpack(">II", png[16:24]) == (2, 1), "Saved cover has invalid data, dimensions, or a source path")
    require(saved["fingerprint"] == plain["fingerprint"] and saved["timing"] == plain["timing"] and
            saved["tracks"] == plain["tracks"] and saved["master"] == plain["master"],
            "Artwork changed source associations, fingerprints, timing, or mixer settings")
    require((source.read_bytes(), cover.read_bytes()) == original, "Saving rewrote source metadata or artwork")
    return project, stems, source, cover, second, saved, plain_file, plain


def saving(folder):
    _, _, source, cover, file, saved, _, _ = save_cover(folder)
    source.unlink()
    cover.unlink()
    copied = folder / "Reopened cover.plsong"
    output, errors = run(file, f"artwork\nvolume 1 0.625\nsave\nsave-as {quote(copied)}\nquit\n", folder)
    expected = copy.deepcopy(saved)
    expected["tracks"][1]["volume"] = 0.625
    require(not errors and "artwork: PNG 2x1 bytes=" in output and read(file) == expected and read(copied) == expected,
            "Reopening or resaving depended on the original artwork or Live Set: " + errors)
    for _ in range(2):
        output, errors = run(copied, "artwork\nsave\nquit\n", folder)
        require(not errors and "artwork: PNG 2x1 bytes=" in output and read(copied) == expected,
                "Repeated opening and saving changed artwork bytes, identity, or settings")


def opening(folder):
    project, stems, source, _, file, saved, plain_file, plain = save_cover(folder)
    output, errors = run(stems, f"open {quote(file)}\nartwork\nsave\nquit\n", folder)
    require(not errors and "artwork: PNG 2x1 bytes=" in output and read(file) == saved,
            "Open did not restore and retain saved artwork: " + errors)
    invalid_files = []
    for name in ["Encoding", "Pixels", "Dimensions", "Sources"]:
        invalid = copy.deepcopy(saved)
        if name == "Encoding":
            invalid["artwork"]["data"] = "not base64"
        elif name == "Pixels":
            png = bytearray(base64.b64decode(invalid["artwork"]["data"]))
            png[32] ^= 1
            invalid["artwork"]["data"] = base64.b64encode(png).decode("ascii")
        elif name == "Dimensions":
            invalid["artwork"]["width"] = 0
        else:
            invalid["stemFolder"] = str(folder / "Missing stems")
        path = folder / (name + ".plsong")
        path.write_text(json.dumps(invalid))
        invalid_files.append(path)
    failed_destination = folder / "Missing" / "Failed.plsong"
    output, errors = run(file, "play\npause\nseek 0.25\n" +
        "".join(f"open {quote(path)}\n" for path in invalid_files) +
        f"save-as {quote(failed_destination)}\nartwork\nstatus\nsave\nquit\n", folder)
    require(errors.count("PlaySet:") == 5 and output.count("artwork: PNG 2x1 bytes=") == 1 and
            "paused: 0.25 / 4 seconds; master-volume=0.375 master-mute=on" in output and
            read(file) == saved and not failed_destination.exists(),
            "Failed loads or Save As changed the current cover, song, position, or save destination: " + errors)
    output, errors = run(file, f"open {quote(plain_file)}\nartwork\nsave\nquit\n", folder)
    require(not errors and "No artwork is available" in output and read(plain_file) == plain,
            "A saved song without artwork inherited the previous cover: " + errors)
    direct = folder / "Direct.plsong"
    output, errors = run(file, f"import {quote(source)}\nartwork\nsave-as {quote(direct)}\nquit\n", folder)
    require(not errors and "No artwork is available" in output and "artwork" not in read(direct),
            "A direct set import inherited the previous cover: " + errors)
    project_copy = folder / "Project copy.plsong"
    output, errors = run(plain_file, f"import {quote(project)}\nartwork\nsave-as {quote(project_copy)}\nquit\n", folder)
    require(not errors and "artwork: PNG 2x1 bytes=" in output and read(project_copy)["artwork"] == saved["artwork"],
            "Import command did not retain project artwork on saving: " + errors)


def relinking(folder):
    _, stems, source, cover, file, saved, _, _ = save_cover(folder)
    original = file.read_bytes()
    cover.unlink()
    source.unlink()
    replacement = folder / "Replacement Ω"
    stems.rename(replacement)
    names = {"Piano & Guide Ω.wav": "Zebra.wav", "Bass.wav": "Apple.wav", "Guide.wav": "MD Cues.wav"}
    for old, new in names.items():
        (replacement / old).rename(replacement / new)
    output, errors = relink(file, replacement, "artwork\nstatus\nquit\n")
    require(not errors and "artwork: PNG 2x1 bytes=" in output and "stopped: 0 / 4 seconds" in output and
            file.read_bytes() == original, "Startup relinking lost artwork or wrote the original file: " + errors)
    expected = copy.deepcopy(saved)
    expected["stemFolder"] = str(replacement.resolve())
    for track in expected["tracks"]:
        track["file"] = names[track["file"]]
    startup_copy = folder / "Startup copy.plsong"
    _, errors = relink(file, replacement, f"save-as {quote(startup_copy)}\nquit\n")
    require(not errors and read(startup_copy) == expected and file.read_bytes() == original,
            "Save As after relinking changed artwork or unrelated song data: " + errors)
    copied = folder / "Relinked.plsong"
    output, errors = run(replacement, f"play\nseek 0.5\nrelink {quote(file)} {quote(replacement)}\n"
        f"artwork\nsave-as {quote(copied)}\nopen {quote(copied)}\nartwork\nsave\nquit\n", folder)
    require(not errors and output.count("artwork: PNG 2x1 bytes=") == 2 and read(copied) == expected and
            file.read_bytes() == original, "Relink command or reopening lost artwork or changed settings: " + errors)


if __name__ == "__main__":
    case = {"saving": saving, "opening": opening, "relinking": relinking}[sys.argv[2]]
    with tempfile.TemporaryDirectory(prefix="playset-song-artwork-") as temporary:
        case(pathlib.Path(temporary))
