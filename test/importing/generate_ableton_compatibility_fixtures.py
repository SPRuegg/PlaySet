"""Generate structural .als fixtures, not sets saved by the Live applications."""

import argparse
import gzip
import pathlib
import struct
import wave
import xml.etree.ElementTree as ET


# Sampled schema attributes and timing layouts; these do not select parser behavior.
LAYOUTS = {
    "8": ("8.4.2", "4", "8.1_226", "13", "MasterTrack", True),
    "9": ("9.7.1", "4", "9.5_327", None, "MasterTrack", True),
    "10": ("10.1.7", "5", "10.0_377", "3", "MasterTrack", False),
    "11": ("11.3.3", "5", "11.0_11300", "3", "MasterTrack", False),
    "12": ("12.4.17", "5", "12.0_12402", "5", "MainTrack", False),
}


def value(parent, name, number):
    return ET.SubElement(parent, name, Value=str(number))


def audio_file(path, duration, channels):
    with wave.open(str(path), "wb") as audio:
        audio.setparams((channels, 2, 8000, 0, "NONE", "not compressed"))
        frame = struct.pack("<h", 8192) if channels == 1 else struct.pack("<hh", 8192, -16384)
        audio.writeframes(frame * (8000 * duration))


def arrangement_end(duration, tempo_changes):
    # Audio starts at beat 8. Beat 10 changes from 120 to 60 BPM when enabled.
    return 10 + duration - 1 if tempo_changes else 8 + duration * 2


def add_track(tracks, version, name, duration, tempo_changes, index):
    track = ET.SubElement(tracks, "AudioTrack", Id=str(index))
    node = track
    for tag in ("DeviceChain", "MainSequencer", "Sample", "ArrangerAutomation", "Events"):
        node = ET.SubElement(node, tag)
    start, end = (4, 4 + duration) if version == "8" else (8, arrangement_end(duration, tempo_changes))
    clip = ET.SubElement(node, "AudioClip", Time=str(start))
    if int(version) >= 10:
        clip.set("Id", str(index))
    value(clip, "CurrentStart", start)
    value(clip, "CurrentEnd", end)
    loop = ET.SubElement(clip, "Loop")
    for tag, number in (("LoopStart", 0), ("LoopEnd", duration), ("StartRelative", 0), ("LoopOn", "false")):
        value(loop, tag, number)
    for tag, number in (("IsWarped", "false"), ("PitchCoarse", 0), ("PitchFine", 0), ("SampleVolume", 1)):
        value(clip, tag, number)
    value(clip, "IsSongTempoLeader" if version == "12" else "IsSongTempoMaster", "false")
    reference = ET.SubElement(ET.SubElement(clip, "SampleRef"), "FileRef")
    if int(version) <= 10:
        value(reference, "HasRelativePath", "true")
        value(reference, "RelativePathType", 1)
        relative = ET.SubElement(reference, "RelativePath")
        ET.SubElement(relative, "RelativePathElement", Dir="Stems")
        value(reference, "Name", name)
    else:
        value(reference, "RelativePathType", 3)
        value(reference, "RelativePath", "Stems/" + name)
        value(reference, "Path", "")


def add_parameter(master, mixer, direct, name, kind, target, initial, changes, enabled, manual):
    parameter = ET.SubElement(mixer, name)
    value(parameter, "Manual", initial)
    ET.SubElement(parameter, "AutomationTarget", Id=str(target))
    if manual:
        return
    if direct:
        automation = ET.SubElement(parameter, "ArrangerAutomation")
    else:
        collection = master.find("AutomationEnvelopes/Envelopes")
        if collection is None:
            collection = ET.SubElement(ET.SubElement(master, "AutomationEnvelopes"), "Envelopes")
        envelope = ET.SubElement(collection, "AutomationEnvelope", Id=str(len(collection)))
        value(ET.SubElement(envelope, "EnvelopeTarget"), "PointeeId", target)
        automation = ET.SubElement(envelope, "Automation")
    events = ET.SubElement(automation, "Events")
    points = [(-63072000, initial)] + (changes if enabled else [])
    for index, (beat, number) in enumerate(points):
        event = ET.SubElement(events, kind, Time=str(beat), Value=str(number))
        if not direct:
            event.set("Id", str(index))


def document(version, features, manual=False, omit_locators=False):
    release, major, minor, schema, main_tag, direct = LAYOUTS[version]
    attributes = dict(MajorVersion=major, MinorVersion=minor, Creator="Ableton Live " + release)
    if schema is not None:
        attributes["SchemaChangeCount"] = schema
    root = ET.Element("Ableton", attributes)
    root.append(ET.Comment("Generated structural fixture; not saved or certified by Ableton Live."))
    live = ET.SubElement(root, "LiveSet")
    tracks = ET.SubElement(live, "Tracks")
    tempo_changes = bool(features & 2)
    add_track(tracks, version, "Piano & Guide Ω.wav", 4, tempo_changes, 0)
    add_track(tracks, version, "Bass.wav", 3, tempo_changes, 1)
    master = ET.SubElement(live, main_tag)
    mixer = ET.SubElement(ET.SubElement(master, "DeviceChain"), "Mixer")
    add_parameter(master, mixer, direct, "Tempo", "FloatEvent", 8, 120,
                  [(10, 120), (10, 60), (24, 60), (24, 180)], tempo_changes, manual)
    add_parameter(master, mixer, direct, "TimeSignature", "EnumEvent", 10, 201,
                  [(10, 200), (12, 303), (24, 201)], bool(features & 4), manual)
    if not omit_locators:
        locators = ET.SubElement(ET.SubElement(live, "Locators"), "Locators")
        if features & 1:
            for index, (beat, name) in enumerate([
                (11, "Chorus"), (8, "Start & Ω"), (9, "Chorus"),
                (arrangement_end(4, tempo_changes), "End"), (8.5, " "),
                (20, "After"), (0, "Before"),
            ]):
                locator = ET.SubElement(locators, "Locator")
                if int(version) >= 10:
                    locator.set("Id", str(index))
                value(locator, "LomId", 0)
                value(locator, "Time", beat)
                value(locator, "Name", name)
                value(locator, "Annotation", "")
                value(locator, "IsSongStart", "false")
    ET.indent(root)
    return root


def write_set(path, root, compressed=True):
    data = ET.tostring(root, encoding="utf-8", xml_declaration=True)
    path.write_bytes(gzip.compress(data, mtime=0) if compressed else data)


def generate(output):
    for version in LAYOUTS:
        folder = output / ("live-" + version)
        stems = folder / "Stems"
        stems.mkdir(parents=True, exist_ok=True)
        audio_file(stems / "Piano & Guide Ω.wav", 4, 1)
        audio_file(stems / "Bass.wav", 3, 2)
        for features in range(8):
            write_set(folder / f"case-{features}.als", document(version, features))
        write_set(folder / "manual.als", document(version, 0, manual=True))
        write_set(folder / "without-locators.als", document(version, 0, omit_locators=True))
        write_set(folder / "plain-xml.als", document(version, 7), compressed=False)
        no_version = document(version, 7)
        no_version.attrib.clear()
        write_set(folder / "without-version.als", no_version)
    (output / "generated.stamp").write_text("Generated structural fixtures for Live 8–12 layouts.\n")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("output", type=pathlib.Path)
    generate(parser.parse_args().output)
