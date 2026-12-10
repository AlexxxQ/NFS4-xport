"""Wrap NFS4 mTCD preview frames in native PS1 STR sectors."""
import argparse
from pathlib import Path
import struct

FRAME = struct.Struct("<4sIIHH")
SECTOR = struct.Struct("<IHHIIHH")
PAYLOAD = 2016
VIDEO_SECTORS = 5  # 30 frames/s on the native player's 150-sector/s stream.


def prepare(source, target, dimensions):
    data = source.read_bytes()
    output = bytearray()
    position = 0
    number = 0
    while position < len(data):
        if len(data) - position < FRAME.size:
            raise ValueError(f"{source.name}: incomplete frame header at {position}")
        tag, length, _, width, height = FRAME.unpack_from(data, position)
        end = position + length
        if tag != b"mTCD" or length < 24 or length % 4 or end > len(data):
            raise ValueError(f"{source.name}: invalid frame at {position}")
        payload = data[position + FRAME.size:end]
        if (width, height) != dimensions or payload[2:4] != b"\x00\x38" or len(payload) > VIDEO_SECTORS * PAYLOAD:
            raise ValueError(f"{source.name}: unsupported frame at {position}")
        number += 1
        for part in range(VIDEO_SECTORS):
            chunk = payload[part * PAYLOAD:(part + 1) * PAYLOAD]
            output += SECTOR.pack(0x80010160, part, VIDEO_SECTORS, number, len(payload), width, height)
            output += payload[:8] + bytes(4)
            output += chunk.ljust(PAYLOAD, b"\0")
        position = end
    if not number:
        raise ValueError(f"{source.name}: no frames")
    target.write_bytes(output)
    print(f"{target.name}: {number} frames ({len(output)} bytes)")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("source", type=Path)
    parser.add_argument("destination", type=Path)
    args = parser.parse_args()
    clips = []
    for path in sorted(args.source.iterdir()):
        if not path.is_file() or path.suffix.upper() != ".DCT":
            continue
        name = path.stem.upper()
        if name == "ZZZZTRN" or (name.startswith("ZZZZVD") and len(name) == 8 and name[-2:].isdecimal()):
            clips.append((path, name, (80, 80)))
        elif name.startswith("ZZZZTR") and len(name) == 8 and name[-2:].isdecimal():
            clips.append((path, name, (160, 128)))
    if not clips:
        parser.error("no frontend DCT movies found in the source directory")

    args.destination.mkdir(parents=True, exist_ok=True)
    for path, name, dimensions in clips:
        prepare(path, args.destination / (name + ".STR"), dimensions)


if __name__ == "__main__":
    main()
