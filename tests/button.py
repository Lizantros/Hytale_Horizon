"""Usage: button.py <folder>. Writes pictures in the form of the game's own for buttons, which may not be kept here."""
import struct, sys, zlib
from pathlib import Path


def png(width, height, pixel):
    """Every kind of line filter a PNG can have, one after the other."""
    raw, above = b"", bytes(width * 4)
    for y in range(height):
        line = bytes(value for x in range(width) for value in pixel(x, y))
        coded = bytearray([y % 5])
        for i, value in enumerate(line):
            a, b, c = line[i - 4] if i >= 4 else 0, above[i], above[i - 4] if i >= 4 else 0
            near = min((abs(b - c), 0, a), (abs(a - c), 1, b), (abs(a + b - 2 * c), 2, c))[2]
            coded.append((value - (0, a, b, (a + b) // 2, near)[y % 5]) & 255)
        raw, above = raw + coded, line
    packed = zlib.compress(raw, 9)
    parts = (b"IHDR", struct.pack(">IIBBBBB", width, height, 8, 6, 0, 0, 0)), (b"IDAT", packed[:99]), (b"IDAT", packed[99:]), (b"IEND", b"")
    return b"\x89PNG\r\n\x1a\n" + b"".join(struct.pack(">I", len(d)) + k + d + struct.pack(">I", zlib.crc32(k + d)) for k, d in parts)


folder = Path(sys.argv[1]) / "Buttons"
folder.mkdir(parents=True)
(folder / "Secondary@2x.png").write_bytes(png(60, 88, lambda x, y: (x * 4, y * 2, x * y & 255, 0 if x < 4 else 255)))
(folder / "Secondary_Hovered.png").write_bytes(png(30, 44, lambda x, y: (90, 120, 150, 255)))
