"""Reassemble VDC1 frames from the packed per-act banks."""
from pathlib import Path
import re
from struct import iter_unpack, unpack_from

archive = Path('build/objects.bin').read_bytes()
records = {r[0]: r for r in iter_unpack('<IIIHHHH', Path('build/objects.idx').read_bytes())}
directory = re.findall(r'{ (\d+), (\d+) }', Path('build/actors.h').read_text())
banks = Path('build/actors.bin').read_bytes()
assert len(directory) == 23
end = total = 0
labels = [r[0] for r in records.values() if r[3] == 1123]
for index, (sector, length) in enumerate(directory):
    start = int(sector) * 2048
    assert start == end and int(length)%2048 == 0
    end = start + int(length)
    bank = banks[start:end]
    frames, pieces, palettes, patterns = unpack_from('<4I', bank)
    piece_base = 16 + frames*12
    palette_base = piece_base + pieces*4
    tiles = palette_base + palettes*32
    assert tiles <= 16384 and tiles+128*patterns <= len(bank)
    assert 0 < patterns <= 1760 and 0 < palettes <= 32
    present = {r[0] for r in iter_unpack('<IHBBBBH', bank[16:piece_base])}
    expected = [0,1,4,0,1,5,0,1,6,0,1,7,0,1,8,0,1,9,0,1,10,2,3]
    assert present.intersection(labels) == {labels[expected[index]]}
    assert all(key in present for key, r in records.items() if r[3] in (1120,1121,1122,1124))
    for anim in (477, 730, 731, *range(846, 855), 871, 872, *range(1066, 1072), 1112, 1113, 1114, 1115, 1118):
        keys = {key for key, r in records.items() if r[3] == anim}
        assert keys and keys <= present, (index, anim)
    if index == 2:
        # Slot 1, Leaf Forest boss. Both wheels have tread and hub
        # sprites, and the two arms share thirteen chain links.
        counts = {key: count for key, _, count, *_ in iter_unpack('<IHBBBBH', bank[16:piece_base])}
        visible = {113600: 1, 113648: 1, 113712: 1, 113776: 1,
                   113992: 13, 114014: 2, 114050: 2}
        needed = sum(counts[key] * instances for key, instances in visible.items())
        assert needed <= 64, ('Leaf Forest boss SATB overflow', needed)
    prev = -1
    for key, first, count, pal, w, h, reserved in iter_unpack('<IHBBBBH', bank[16:piece_base]):
        _, off, size, anim, width, height, _ = records[key]
        assert prev < key and (w,h) == (width,height) and not reserved
        prev = key
        assert first+count <= pieces and pal < palettes
        color = palette_base + 32*pal
        assert bank[color:color+32] == archive[off:off+32]
        out = bytearray(size)
        for i in range(first, first+count):
            pattern, x, y = unpack_from('<HBB', bank, piece_base + 4*i)
            mirrored = pattern & 0x800
            large = pattern & 0x1000
            pattern &= 0x7ff
            assert pattern < patterns and x < w and y < h
            pos = (y//16*((w+15)//16) + x//16)*128
            src = tiles+128*pattern
            if large:
                assert not mirrored and pattern % 4 == 0 and pattern+4 <= min(patterns, 924)
                stride = ((w+15)//16)*128
                out[pos:pos+256] = bank[src:src+256]
                out[pos+stride:pos+stride+256] = bank[src+256:src+512]
                continue
            tile = bank[src:src+128]
            if mirrored:
                tile = b''.join(int(f'{v:016b}'[::-1], 2).to_bytes(2, 'little')
                                for v, in iter_unpack('<H', tile))
            out[pos:pos+128] = tile
        assert out == archive[off+32:off+32+size]
        total += 1
assert end == len(banks)
print('Verified', total, 'object frames across', len(directory), 'VDC1 banks')
