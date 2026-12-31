"""Reassemble VDC1 frames from the packed per-act banks."""
from pathlib import Path
import re
from struct import iter_unpack, unpack_from
import sys

import numpy as np
sys.path.insert(0, 'tools')
from tiling import pixels

SHAPES = {
    0x0000: (1, 1),
    0x1000: (2, 2),
    0x2000: (2, 1),
    0x5000: (2, 4),
}

archive = Path('build/objects.bin').read_bytes()
records = {r[0]: r for r in iter_unpack('<IIIHHHH', Path('build/objects.idx').read_bytes())}
directory = re.findall(r'\{ (\d+), (\d+) \}', Path('build/actors.h').read_text())
banks = Path('build/actors.bin').read_bytes()
assert len(directory) == 23
end = total = 0
seen_spans = set()
labels = [r[0] for r in records.values() if r[3] == 1123]
for index, (sector, length) in enumerate(directory):
    start = int(sector) * 2048
    assert int(length) % 2048 == 0
    span = (start, start + int(length))
    # Act 1 and Act 2 of each zone intentionally share the same bank.
    if index < 21 and index % 3 == 1:
        prev_sec, prev_len = directory[index - 1]
        assert (int(sector), int(length)) == (int(prev_sec), int(prev_len))
    else:
        assert start == end, (index, start, end)
        end = start + int(length)
        seen_spans.add(span)
    bank = banks[span[0]:span[1]]
    frames, pieces, palettes, patterns = unpack_from('<4I', bank)
    piece_base = 16 + frames*12
    palette_base = piece_base + pieces*4
    tiles = palette_base + palettes*32
    assert tiles <= 16384 and tiles+128*patterns <= len(bank)
    assert 0 < patterns <= 1728 and 0 < palettes <= 32
    present = {r[0] for r in iter_unpack('<IHBBBBH', bank[16:piece_base])}
    if index < 21 and index % 3 < 2:
        assert present.intersection(labels) == {labels[0], labels[1]}
        for anim in (1129, 1130):
            keys = {key for key, r in records.items() if r[3] == anim}
            assert keys and keys <= present, (index, anim)
    else:
        expected_var = index - 19 if index >= 21 else (4 + index // 3)
        assert present.intersection(labels) == {labels[expected_var]}
    # Boss stages ask for BOSS ATTACK! in place of the zone name.
    names = [r[0] for r in records.values() if r[3] == 1117]
    wanted = names[28:29] if index == 21 else names[29:33] if index == 22 else (
        names[33:37] if index % 3 == 2 else names[index//3*4:index//3*4+4])
    assert set(wanted) == present.intersection(names), index
    extras = {2: (129, 130, 135, 466, 467, 468), 8: (222, 223), 14: (315, 316), 22: (475, 476, 791)}
    for anim in extras.get(index, ()):
        keys = {key for key, r in records.items() if r[3] == anim}
        assert keys and keys <= present, (index, anim)
    assert all(key in present for key, r in records.items() if r[3] in (1120,1121,1122,1124))
    unused = {730, *range(846, 855), 872, 873} if index == 22 else set()  # Super Sonic has no dust or shields.
    for anim in (477, 730, 731, *range(846, 855), 871, 872, 873, *range(1066, 1072), 1112, 1113, 1114, 1115, 1118):
        if anim in unused:
            continue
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
        print(f'Leaf Forest boss SATB entries: {needed} (was ~50+ without multi-shape)')
    prev = -1
    for key, first, count, pal, w, h, reserved in iter_unpack('<IHBBBBH', bank[16:piece_base]):
        _, off, size, anim, width, height, _ = records[key]
        assert prev < key and (w,h) == (width,height) and not reserved
        prev = key
        assert first+count <= pieces and pal < palettes
        color = palette_base + 32*pal
        assert bank[color:color+32] == archive[off:off+32]
        # Pieces may start anywhere in the frame and stick out of it.
        wanted = pixels(archive[off+32:off+32+size], w, h)
        out = np.zeros((wanted.shape[0] + 64, wanted.shape[1] + 32), np.uint8)
        for i in range(first, first+count):
            pattern, x, y = unpack_from('<HBB', bank, piece_base + 4*i)
            mirrored = pattern & 0x800
            shape = pattern & 0x7000
            pattern &= 0x7ff
            assert shape in SHAPES, hex(shape)
            assert pattern < patterns and x < w and y < h
            sw, sh = SHAPES[shape]
            ncells = sw * sh
            if shape:
                assert not mirrored and pattern % ncells == 0 and pattern + ncells <= min(patterns, 840), (key, shape, pattern)
            src = tiles + 128*pattern
            part = pixels(bank[src:src + 128*ncells], 16*sw, 16*sh)
            if mirrored:
                part = part[:, ::-1]
            area = out[y:y + 16*sh, x:x + 16*sw]
            assert not (area.astype(bool) & part.astype(bool) & (area != part)).any(), (key, 'pieces disagree')
            np.maximum(area, part, out=area)
        assert not out[wanted.shape[0]:].any() and not out[:, wanted.shape[1]:].any(), (index, key, anim)
        assert (out[:wanted.shape[0], :wanted.shape[1]] == wanted).all(), (index, key, anim)
        total += 1
assert end == len(banks)
print('Verified', total, 'object frames across', len(directory), 'VDC1 banks')
