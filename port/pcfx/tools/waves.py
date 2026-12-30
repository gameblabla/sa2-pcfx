"""Bake WavesBackgroundAnim into eleven 256x240 KING BG3 pages."""
from pathlib import Path
from struct import pack, unpack_from


def waves():
    symbols = {}
    for line in Path('build/screens.map').read_text().splitlines():
        fields = line.split()
        if len(fields) == 5 and fields[-1].startswith('_'):
            symbols[fields[-1]] = int(fields[0], 16)
    raw = Path('build/screens.raw').read_bytes()
    tiles = symbols['_Tiles_intro_water']
    grid = symbols['_Tilemap_intro_water']
    texture = [bytes(raw[tiles + raw[grid+y//8*32+x//8]*64 + y%8*8 + x%8]
                     for x in range(256)) for y in range(256)]

    # Each tile row spans at most two brightness steps. Pack both in
    # one 16-color bank. Keep banks 0-4 for the sky, 12-13 for credits.
    banks = [5, 6, 7, 8, 9, 10, 11, 14, 15]
    steps = [int(f*240) for f in (0, .01875, .05, .0875, .13125, .2, .2875, .4125, .6)]
    band = [max(i for i, start in enumerate(steps) if y >= start) for y in range(240)]
    scan = []
    line = 0
    for y in range(240):
        # Same Q8 divisions, centering and 31.5 line reset as the C task.
        pa = 2 * (65536 // (8 * max(1, y-1)))
        center = ((256 - 65536//pa) * 128 * pa) >> 8
        if pa*line >= 8064:
            line = 0
        scan.append((pa, center, line*pa >> 8))
        if y >= 2:
            line += 1

    pages = bytearray()
    for phase in range(11):
        bat = []
        cg = bytearray()
        for top in range(0, 240, 8):
            group = band[top]
            assert band[top+7] <= group+1
            rows = []
            for y in range(top, top+8):
                pa, center, v = scan[y]
                tex = texture[v+phase*3]
                row = [tex[((x*pa-center) >> 8) & 255] for x in range(256)]
                # Near the horizon a power-of-two step can hit the same
                # ripple for the entire scanline. Spread the samples by
                # one texture period across the row, preserving its center.
                if min(row) == max(row):
                    row = [tex[((x*pa-center + (x-128)*16) >> 8) & 255] for x in range(256)]
                assert min(row) != max(row), (phase, y)
                rows.append([pixel - 224 + (band[y]-group)*6 for pixel in row])
            for left in range(0, 256, 8):
                bat.append((banks[group] << 12) | len(bat))
                for row in rows:
                    for x in (left, left+4):
                        a,b,c,d = row[x:x+4]
                        cg += pack('<H', a<<12 | b<<8 | c<<4 | d)
        pages += pack('<960H', *bat) + bytes(128) + cg
    assert len(pages) == 11*32768
    return pages
