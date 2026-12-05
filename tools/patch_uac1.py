"""Prepare an isolated Arduino ESP32 3.3.10 USB library with the UAC1 IAD fix.

Use --library <destination> with arduino-cli compile. The installed core is
never edited. Based on the missing-IAD diagnosis in arduino-esp32 #12996.
"""
import argparse
from pathlib import Path
import shutil


def patch(source, destination):
    source, destination = Path(source).resolve(), Path(destination).resolve()
    if source == destination or source in destination.parents or destination in source.parents:
        raise ValueError("Use a separate destination directory")
    p = source / "src" / "USBAudioCard.cpp"
    original = p.read_text(encoding="utf-8")
    # Only change the UAC1 stereo playback branch, not the UAC2 descriptor.
    old = """uint8_t descriptor[TUD_AUDIO10_SPEAKER_STEREO_DESC_LEN(1)] = {
      // Interface number, string index, EP Out address, max sample rate, speaker channels, bytes per sample RX/TX, bits used per sample RX/TX, sample rate"""
    new = """uint8_t descriptor[8 + TUD_AUDIO10_SPEAKER_STEREO_DESC_LEN(1)] = {
      // IAD: group AudioControl and AudioStreaming on Windows composite devices.
      8, 0x0B, _itf_num, 2, 0x01, 0x01, 0x00, str_index,
      // Interface number, string index, EP Out address, max sample rate, speaker channels, bytes per sample RX/TX, bits used per sample RX/TX, sample rate"""
    pairs = [
        (old, new),
        ("memcpy(dst, descriptor, TUD_AUDIO10_SPEAKER_STEREO_DESC_LEN(1));", "memcpy(dst, descriptor, sizeof(descriptor));"),
        ("return TUD_AUDIO10_SPEAKER_STEREO_DESC_LEN(1);", "return sizeof(descriptor);"),
        ("descriptor_len = TUD_AUDIO10_SPEAKER_STEREO_DESC_LEN(1);", "descriptor_len = 8 + TUD_AUDIO10_SPEAKER_STEREO_DESC_LEN(1);"),
        ('tinyusb_add_string_descriptor("TinyUSB UAC1")', 'tinyusb_add_string_descriptor("Desk Knob Audio")'),
    ]
    for old, new in pairs:
        if original.count(old) != 1:
            raise ValueError("Unsupported Arduino USB source; expected exact match: " + old[:100])
        original = original.replace(old, new, 1)
    if destination.exists():
        # Refuse to overwrite anything except an earlier generated copy.
        if not (destination / ".desk_knob_uac1_patch").is_file():
            raise FileExistsError(destination)
    shutil.copytree(source, destination, dirs_exist_ok=True)
    (destination / "src" / "USBAudioCard.cpp").write_text(original, encoding="utf-8", newline="\n")
    (destination / ".desk_knob_uac1_patch").write_text("Arduino ESP32 3.3.10 stereo UAC1 IAD\n", encoding="ascii")
    print("Patched isolated USB library:", destination)


if __name__ == "__main__":
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("source", help="Installed ESP32 libraries/USB")
    ap.add_argument("destination", help="Separate USB library directory")
    args = ap.parse_args()
    patch(args.source, args.destination)

