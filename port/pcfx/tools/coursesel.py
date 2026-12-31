"""Pack Course Selection Screen sprites (anims 749..764) natively for VDC1."""
from pathlib import Path
from struct import iter_unpack, pack

from pack import color

archive = Path('build/objects.bin').read_bytes()
records = list(iter_unpack('<IIIHHHH', Path('build/objects.idx').read_bytes()))
ANIMS = tuple(range(749, 765))
TITLES = 763, 764
TITLE_PALETTES = range(182, 187)  # The title takes the character's color.

palettes = {}
def pal_id(offset):
    return palettes.setdefault(archive[offset:offset+32], len(palettes))

# Collect raw frame pieces and merge 32x16 pairs on wide labels/paths to stay well under 64 SATB entries.
frame_raw = []
for anim in ANIMS:
    for key, off, size, num, w, h, _ in records:
        if num != anim:
            continue
        pal = pal_id(off)
        cw, ch = (w + 15) // 16, (h + 15) // 16
        grid = [[archive[off+32+(r*cw+c)*128:off+32+(r*cw+c+1)*128] for c in range(cw)] for r in range(ch)]
        used = [[False]*cw for _ in range(ch)]
        items = []
        if anim in (755, 756, 757, 761, 762, 763, 764):
            for r in range(ch - 1):
                for c in range(cw - 1):
                    if used[r][c] or used[r][c+1] or used[r+1][c] or used[r+1][c+1]:
                        continue
                    cs = (grid[r][c], grid[r][c+1], grid[r+1][c], grid[r+1][c+1])
                    if sum(any(x) for x in cs) >= 4:
                        items.append(('Q', cs, c * 16, r * 16))
                        used[r][c] = used[r][c+1] = used[r+1][c] = used[r+1][c+1] = True
            for r in range(ch):
                for c in range(cw - 1):
                    if used[r][c] or used[r][c+1]:
                        continue
                    if any(grid[r][c]) and any(grid[r][c+1]):
                        items.append(('P', (grid[r][c], grid[r][c+1]), c * 16, r * 16))
                        used[r][c] = used[r][c+1] = True
        for r in range(ch):
            for c in range(cw):
                if not used[r][c] and any(grid[r][c]):
                    items.append(('S', grid[r][c], c * 16, r * 16))
        frame_raw.append((anim, key, w, h, pal, items))

qmap, pmap, smap = {}, {}, {}
pats = []
for _, _, _, _, _, items in frame_raw:
    for kind, data, _, _ in items:
        if kind == 'Q' and data not in qmap:
            while len(pats) % 4:
                pats.append(bytes(128))
            qmap[data] = len(pats)
            for tile in data:
                if any(tile):
                    smap.setdefault(tile, len(pats))
                pats.append(tile)
for _, _, _, _, _, items in frame_raw:
    for kind, data, _, _ in items:
        if kind == 'P' and data not in pmap:
            if len(pats) % 2:
                pats.append(bytes(128))
            pmap[data] = len(pats)
            for tile in data:
                if any(tile):
                    smap.setdefault(tile, len(pats))
                pats.append(tile)
for _, _, _, _, _, items in frame_raw:
    for kind, data, _, _ in items:
        if kind == 'S' and data not in smap:
            smap[data] = len(pats)
            pats.append(data)

assert len(pats) <= 1020, f'coursesel patterns overflow: {len(pats)}'
assert len(palettes) <= 16, f'coursesel palettes overflow: {len(palettes)}'

frames_out = []
pieces_out = []
for anim, key, w, h, pal, items in frame_raw:
    first = len(pieces_out)
    for kind, data, x, y in items:
        if kind == 'Q':
            pieces_out.append((qmap[data], x, y, 3))
        elif kind == 'P':
            pieces_out.append((pmap[data], x, y, 1))
        else:
            pieces_out.append((smap[data], x, y, 0))
    frames_out.append((key, anim, w, h, first, len(pieces_out) - first, pal))

pal_block = b''.join(palettes).ljust(512, b'\0')
title_banks = {pal for anim, _, _, _, pal, _ in frame_raw if anim in TITLES}
assert len(title_banks) == 1 and not title_banks & {f[4] for f in frame_raw if f[0] not in TITLES}
for number in TITLE_PALETTES:
    lines = Path(f'../../graphics/sa2/obj_palettes/pal_{number}.pal').read_text().splitlines()
    pal_block += pack('<16H', *(color(line) for line in lines[3:19]))
frame_data = b''.join(pack('<IHHHHHBB', k, a, w, h, f, c, p, 0) for k, a, w, h, f, c, p in frames_out)
piece_data = b''.join(pack('<HBBBB', p, x, y, cg, 0) for p, x, y, cg in pieces_out)
header = pack('<4I', len(frames_out), len(pieces_out), len(pats) * 128, 0)
desc = header + frame_data + piece_data
desc += bytes(-len(desc) % 4)
assert len(desc) <= 16384, f'coursesel desc overflow: {len(desc)}'

pat_bytes = b''.join(pats)
blob = pal_block + desc + pat_bytes
blob += bytes(-len(blob) % 2048)

Path('build/coursesel.bin').write_bytes(blob)
Path('build/coursesel.h').write_text(
    f'#define COURSESEL_BYTES {len(blob)}\n'
    f'#define COURSESEL_FRAME_COUNT {len(frames_out)}\n'
    f'#define COURSESEL_DESC_OFFSET {len(pal_block)}\n'
    f'#define COURSESEL_TITLE_BANK {min(title_banks)}\n'
    f'#define COURSESEL_DESC_BYTES {len(desc)}\n'
    f'#define COURSESEL_PAT_OFFSET {len(pal_block) + len(desc)}\n'
    f'#define COURSESEL_PAT_BYTES {len(pat_bytes)}\n'
)
print(f'coursesel: {len(frames_out)} frames, {len(pieces_out)} pieces, {len(pats)} VDC1 patterns, {len(palettes)} palettes')
