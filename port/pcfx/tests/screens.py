"""Render each bank back to indexed pixels and compare with the linked map."""
from pathlib import Path
import re
from struct import unpack_from

raw = Path('build/screens.raw').read_bytes()
archive = Path('build/screens.bin').read_bytes()
symbols = {}
for line in Path('build/screens.map').read_text().splitlines():
    fields = line.split()
    if len(fields) == 5 and fields[-1].startswith('_'):
        symbols[fields[-1]] = int(fields[0], 16)
headers = unpack_from('<381I', raw, symbols['_gDiscTilemaps'])
records = re.findall(r'\[(\d+)\] = { (\d+), (\d+) }', Path('build/screens.h').read_text())
assert [int(i) for i, _, _ in records] == list(range(94,381))
for index, sector, length in records:
    i = int(index)
    start = int(sector)*2048
    data = archive[start:start+int(length)]
    assert len(data) == int(length) <= 48*1024 and len(data)%2048 == 0
    w, h, depth, size, frames, delay = unpack_from('<6I', data)
    x, y, anim, count, ticks, tiles, n, _, _, _, grid = unpack_from('<HHHBBIIIHHI', raw, headers[i])
    assert (w,h) == ((30,20) if i == 98 else (x,y))
    assert (frames,delay) == (count or 1,ticks)
    assert depth == (8 if i in (94,109,153,155,157,159,161,163,165,262,264,265,375) else 4)
    bat = unpack_from(f'<{w*h}H', data, 544)
    original = unpack_from(f'<{w*h}' + ('B' if depth == 8 else 'H'), raw, grid)
    base = 544+2*w*h
    assert base+size <= len(data) and size % frames == 0
    for frame in range(frames):
        source = raw[tiles:tiles+n]
        if frame:
            pos = symbols['_Tiles_AnimTiles_spotlight_snow'] + (frame-1)*anim
            source = raw[pos:pos+anim] + source[anim:]
        for d, e in set(zip(original, bat)):
            assert d >> 12 == e >> 12
            at = base + frame*(size//frames) + (e & 4095)*depth*8
            assert at + depth*8 <= base + (frame+1)*(size//frames)
            words = unpack_from(f'<{depth*4}H', data, at)
            actual = bytes(v >> shift & ((1<<depth)-1) for v in words for shift in range(16-depth,-1,-depth))
            offset = (d & 1023)*depth*8
            expected = source[offset:offset+depth*8]
            if depth == 4:
                pixels = bytes(p for b in expected for p in (b&15, b>>4))
                flip = (7 if d&1024 else 0) | (56 if d&2048 else 0)
                expected = bytes(pixels[j^flip] for j in range(64))
            assert actual == expected, (i,frame,d,e)
print('Verified all 287 screen IDs including affine maps and snow animation')
