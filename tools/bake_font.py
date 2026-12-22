#!/usr/bin/env python3
"""Writes files/fonts/cantarell.outlines from the font of the menu, for the systems without Cairo.
Only needed again when the font or the letters change. Needs fontTools.

Little endian. "HFNT", then counts of weights and letters; the letters, sorted (u16); the weights (u16);
for each weight and letter the advance (u16) and where its outline starts (u32), and the end of the last.
An outline is made of commands: a byte 0 move, 1 line, 2 curve, and 1, 1 or 3 points (i16 x, y; y down)."""
import struct
from pathlib import Path
from fontTools.pens.basePen import BasePen
from fontTools.ttLib import TTFont
from fontTools.varLib.instancer import instantiateVariableFont

FONTS = Path(__file__).resolve().parents[1] / 'files/fonts'
WEIGHTS = (300, 400, 500, 600, 700)
LETTERS = sorted({*range(0x20, 0x7F), *range(0xA0, 0x180), *map(ord, '–—‘’“”„•…‹›€™−×')})


class Outline(BasePen):
    def __init__(self, glyphs):
        super().__init__(glyphs)
        self.data = b''

    def add(self, command, *points):
        self.data += struct.pack(f'<B{len(points) * 2}h', command, *(round(v) for x, y in points for v in (x, -y)))

    def _moveTo(self, p): self.add(0, p)
    def _lineTo(self, p): self.add(1, p)
    def _curveToOne(self, a, b, c): self.add(2, a, b, c)
    def _closePath(self): pass


def main():
    letters, table, outlines = None, b'', b''
    for weight in WEIGHTS:
        font = instantiateVariableFont(TTFont(FONTS / 'Cantarell-VF.otf'), {'wght': weight})
        assert font['head'].unitsPerEm == 1000
        names, glyphs = font.getBestCmap(), font.getGlyphSet()
        here = [c for c in LETTERS if c in names]
        assert letters in (None, here)
        letters = here
        for letter in letters:
            pen = Outline(glyphs)
            glyphs[names[letter]].draw(pen)
            table += struct.pack('<HI', round(glyphs[names[letter]].width), len(outlines))
            outlines += pen.data
    head = b'HFNT' + struct.pack('<HH', len(WEIGHTS), len(letters)) + struct.pack(f'<{len(letters)}H', *letters)
    data = head + struct.pack(f'<{len(WEIGHTS)}H', *WEIGHTS) + table + struct.pack('<I', len(outlines)) + outlines
    (FONTS / 'cantarell.outlines').write_bytes(data)
    print(len(letters), 'letters,', len(data), 'bytes')


if __name__ == '__main__':
    main()
