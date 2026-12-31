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
# Each unlock scene reads exactly two contiguous blocks before music starts.
banks = {int(i): (int(sector) * 2048, int(length)) for i, sector, length in records}
for first in (266, 300, 334):
    for base, count in [(first, 4)] + [(first + 4 + lang * 5, 5) for lang in range(6)]:
        offset = 0
        for i in range(base, base + count):
            start, size = banks[i]
            assert start == banks[base][0] + offset and 544 <= size <= 0x4000
            assert unpack_from('<I', archive, start)[0] == 30
            offset += size
        assert offset <= 0x10000

for index, sector, length in records:
    i = int(index)
    start = int(sector)*2048
    data = archive[start:start+int(length)]
    assert len(data) == int(length) <= 48*1024 and len(data)%2048 == 0
    w, h, depth, size, frames, delay = unpack_from('<6I', data)
    x, y, anim, count, ticks, tiles, n, _, _, _, grid = unpack_from('<HHHBBIIIHHI', raw, headers[i])
    assert (w,h) == ((30,20) if i == 98 else (x,y))
    assert (frames,delay) == (count or 1,ticks)
    affine = i in (94,109,153,155,157,159,161,163,165,262,264,265,375)
    assert depth == (8 if affine or i in (232,233) else 4)
    bat = unpack_from(f'<{w*h}H', data, 544)
    original = unpack_from(f'<{w*h}' + ('B' if affine else 'H'), raw, grid)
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

# Read the actual 4bpp KING BAT and CG words, including both KRAM halves.
# Compare the water samples to the GBA affine map at each palette step.
title = Path('build/title.bin').read_bytes()
offset = int(re.search(r'TITLE_BYTES (\d+)', Path('build/title.h').read_text())[1])
assert len(title) == offset + 11*32768
tiles = symbols['_Tiles_intro_water']
grid = symbols['_Tilemap_intro_water']
water = int(next(sector for i,sector,_ in records if int(i) == 262))*2048
palette = unpack_from('<256H', archive, water+32)
gradient = unpack_from('<176H', raw, symbols['_sWavesBrightnessPalette'])
import sys
sys.path.insert(0, "tools")
from pack import color
reference = [color(' '.join(str(((rgb >> s) & 31)*255//31) for s in (0,5,10))) for rgb in gradient]
for start in range(1, len(reference), 16):
    for j in range(start+4, start-1, -1):
        reference[j] = min(reference[j] >> 8, (reference[j+1] >> 8)-6) << 8 | (reference[j] & 255)
for phase in range(11):
    start = offset + phase*32768
    bat = unpack_from('<960H', title, start)
    line = 0
    for y in range(240):
        pa = 2*(8192//max(1,y-1))
        if line*pa >= 31*256+128:
            line = 0
        v = (line*pa >> 8) + phase*3
        if y >= 2:
            line += 1
        band = sum(y >= t for t in (4,12,21,31,48,69,99,144))
        def source_index(x, drift):
            u = ((x*pa - ((256-65536//pa)*pa//2) + (x-128)*drift) >> 8) & 255
            tile = raw[grid+v//8*32+u//8]
            return raw[tiles+tile*64+v%8*8+u%8]

        drift = 16 if len({source_index(x, 0) for x in range(256)}) == 1 else 0
        row = set()
        for x in range(256):
            index = source_index(x, drift)
            desc = bat[y//8*32+x//8]
            addr = start + 2048 + (desc & 4095)*32 + y%8*4 + x%8//4*2
            pixel = unpack_from('<H', title, addr)[0] >> (12-x%4*4) & 15
            assert pixel and palette[(desc>>12)*16+pixel] == reference[band*16+index-224], (phase,x,y)
            row.add(palette[(desc>>12)*16+pixel])
        assert len(row) > 1, (phase, y)
print('Verified all eleven water phases against the affine texture and brightness palette')

# The cloud bank also owns the opaque stage intro and five accent colors.
cloud = int(next(sector for i,sector,_ in records if int(i) == 113))*2048
panel = cloud + 544 + 32*30*2 + unpack_from('<I', archive, cloud+12)[0]
length = unpack_from('<I', archive, cloud+28)[0]
assert panel + length <= cloud + 8192
assert len(set(unpack_from('<5H', archive, panel))) == 5
bat = unpack_from('<1024H', archive, panel+10)
for tile in set(bat):
    assert 2058 + 32*(tile+1) <= length
    pixels = archive[panel+2058+tile*32:panel+2058+(tile+1)*32]
    assert set(pixels) <= {0x11, 0x12, 0x21, 0x22}

# Character selection must resolve every command key, even when several
# poses belong to one animation variant.
from struct import iter_unpack
objects = iter_unpack('<IIIHHHH', Path('build/objects.idx').read_bytes())
expected = {(key, anim, w, h) for key, _, _, anim, w, h, _ in objects if 736 <= anim <= 748}
selection = Path('build/charsel.bin').read_bytes()
count, = unpack_from('<I', selection, 512)
assert count == len(expected)
assert {unpack_from('<IHHH', selection, 528 + i*16) for i in range(count)} == expected
print('Verified opaque stage panel and', count, 'character selection poses')
