"""Writes picture subtitles as Blu-ray discs have them (PGS, a .sup file): ffmpeg reads them but cannot make them."""
import struct


def run(length, colour):
    if length < 64:
        return bytes([0, 0x80 | length, colour])
    return bytes([0, 0xC0 | length >> 8, length & 0xFF, colour])


def sup(cues, box, colour, screen=(1920, 1080)):
    """cues: [(start, end)] in seconds; box: x, y, width, height of a plate with a black border; colour: Y, Cr, Cb."""
    x, y, w, h = box
    out = b""

    def segment(at, kind, body):
        nonlocal out
        out += b"PG" + struct.pack(">IIBH", int(at * 90000), 0, kind, len(body)) + body

    def composition(at, number, state, objects):
        body = struct.pack(">HHBHBBBB", *screen, 0x10, number, state, 0, 0, len(objects))
        for o in objects:
            body += struct.pack(">HBBHH", o, 0, 0, x, y)
        segment(at, 0x16, body)
        segment(at, 0x17, struct.pack(">BBHHHH", 1, 0, x, y, w, h))

    border = 8
    full = run(w, 1) + b"\0\0"
    middle = run(border, 1) + run(w - 2 * border, 2) + run(border, 1) + b"\0\0"
    picture = full * border + middle * (h - 2 * border) + full * border
    assert len(picture) < 65000  # more would need several segments
    for i, (start, end) in enumerate(cues):
        composition(start, 2 * i, 0x80, [0])
        segment(start, 0x14, bytes([0, 0, 1, 16, 128, 128, 255, 2, *colour, 255]))
        segment(start, 0x15, struct.pack(">HBB", 0, 0, 0xC0) + (len(picture) + 4).to_bytes(3, "big") + struct.pack(">HH", w, h) + picture)
        segment(start, 0x80, b"")
        composition(end, 2 * i + 1, 0, [])
        segment(end, 0x80, b"")
    return out
