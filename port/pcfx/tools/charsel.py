"""Pack the character selection screen sprites for VDC1 using 32x32/32x16/16x16 hardware sprites."""
from pathlib import Path
from struct import iter_unpack, pack

archive = Path('build/objects.bin').read_bytes()
records = list(iter_unpack('<IIIHHHH', Path('build/objects.idx').read_bytes()))
CORE_ANIMS = (736, 737, 738, 739, 741, 742, 747)
BANNER_ANIMS = (740, 743, 744, 745, 746, 748)  # JP, EN, DE, FR, ES, IT

palettes = {}
def pal_id(offset):
    return palettes.setdefault(archive[offset:offset+32], len(palettes))

# 1. Build 32x32 (Q), 32x16 (P), and 16x16 (S) pieces for core animations.
#    Using hardware 32x32/32x16 keeps Sonic's full screen well under VDC1's 64-sprite limit.
frame_raw = []
for anim in CORE_ANIMS:
    var = 0
    for _, off, size, num, w, h, _ in records:
        if num != anim:
            continue
        pal = pal_id(off)
        cw, ch = (w + 15) // 16, (h + 15) // 16
        grid = [[archive[off+32+(r*cw+c)*128:off+32+(r*cw+c+1)*128] for c in range(cw)] for r in range(ch)]
        used = [[False]*cw for _ in range(ch)]
        items = []
        if (anim in (736, 737, 738, 739)):
            for r in range(ch - 1):
                for c in range(cw - 1):
                    if used[r][c] or used[r][c+1] or used[r+1][c] or used[r+1][c+1]:
                        continue
                    cs = (grid[r][c], grid[r][c+1], grid[r+1][c], grid[r+1][c+1])
                    if sum(any(x) for x in cs) >= 4:
                        items.append(('Q', cs, c * 16, r * 16))
                        used[r][c] = used[r][c+1] = used[r+1][c] = used[r+1][c+1] = True
        if anim in (736, 737, 738, 739, 741, 747):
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
        frame_raw.append((anim, var, w, h, pal, items))
        var += 1

# Emit quads (aligned to 4), pairs (aligned to 2), then dedup singles into any matching slot.
qmap, pmap, smap = {}, {}, {}
pats = []
for _, _, _, _, _, items in frame_raw:
    for kind, data, _, _ in items:
        if kind == 'Q' and data not in qmap:
            assert len(pats) % 4 == 0
            qmap[data] = len(pats)
            for tile in data:
                if any(tile):
                    smap.setdefault(tile, len(pats))
                pats.append(tile)
for _, _, _, _, _, items in frame_raw:
    for kind, data, _, _ in items:
        if kind == 'P' and data not in pmap:
            assert len(pats) % 2 == 0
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

core_pat_count = len(pats)
assert core_pat_count + 20 <= 1020, f'charsel core patterns overflow: {core_pat_count}'

# 2. Pack all 6 localized SELECT A CHARACTER banners to stream into [banner_slot, banner_slot+20).
#    Each row of 9 tiles is padded to 10 (even) so CGX 32x16 pairs stay 2-tile aligned on HuC6270.
if len(pats) % 2:
    pats.append(bytes(128))
core_pat_count = len(pats)
banner_slot = core_pat_count
assert banner_slot + 20 <= 1020, f'charsel banner overflow: {banner_slot}'
banner_pats = bytearray()
banner_frames = []
for anim in BANNER_ANIMS:
    recs = [r for r in records if r[3] == anim]
    assert len(recs) == 1
    _, off, size, num, w, h, _ = recs[0]
    pal = pal_id(off)
    cw, ch = (w + 15) // 16, (h + 15) // 16
    assert size // 128 == 18 and cw == 9 and ch == 2
    banner_offset = len(banner_pats)
    raw_banner = archive[off+32:off+32+size]
    banner_pats += raw_banner[:9*128] + bytes(128) + raw_banner[9*128:] + bytes(128)
    items = []
    for r in range(ch):
        c = 0
        while c < cw:
            slot = banner_slot + r * 10 + c
            if c + 1 < cw:
                assert slot % 2 == 0
                items.append(('BP', slot, c * 16, r * 16))
                c += 2
            else:
                items.append(('B', slot, c * 16, r * 16))
                c += 1
    banner_frames.append((anim, 0, w, h, pal, items, banner_offset))

# 3. Serialize frames and pieces.
#    CharSelPiece: u16 pat, u8 x, u8 y, u8 cg (bit 0 = CGX 32w, bit 1 = CGY 32h), u8 pad.
frames_out = []
pieces_out = []
for anim, var, w, h, pal, items in frame_raw:
    first = len(pieces_out)
    for kind, data, x, y in items:
        if kind == 'Q':
            pieces_out.append((qmap[data], x, y, 3))
        elif kind == 'P':
            pieces_out.append((pmap[data], x, y, 1))
        else:
            pieces_out.append((smap[data], x, y, 0))
    frames_out.append((anim, var, w, h, first, len(pieces_out) - first, pal))

for anim, var, w, h, pal, items, _ in banner_frames:
    first = len(pieces_out)
    for kind, pat, x, y in items:
        pieces_out.append((pat, x, y, 1 if kind == 'BP' else 0))
    frames_out.append((anim, var, w, h, first, len(pieces_out) - first, pal))

assert len(palettes) <= 15, f'charsel palettes overflow: {len(palettes)}'
colors = b''.join(palettes).ljust(15 * 32, b'\0')
silhouette = pack('<H', 0x0088) + pack('<15H', *([0x1088] * 15))
pal_block = colors + silhouette

frame_data = b''.join(pack('<HHHHHHBB', a, v, w, h, f, c, p, 0) for a, v, w, h, f, c, p in frames_out)
piece_data = b''.join(pack('<HBBBB', p, x, y, cg, 0) for p, x, y, cg in pieces_out)
header = pack('<4I', len(frames_out), len(pieces_out), core_pat_count * 128, banner_slot)
desc = header + frame_data + piece_data
desc += bytes(-len(desc) % 4)
assert len(desc) <= 16384, f'charsel desc overflow: {len(desc)}'

core_pat_bytes = b''.join(pats)
banner_off_in_blob = 512 + len(desc) + len(core_pat_bytes)
blob = pal_block + desc + core_pat_bytes + banner_pats
blob += bytes(-len(blob) % 2048)

Path('build/charsel.bin').write_bytes(blob)
Path('build/charsel.h').write_text(
    f'#define CHARSEL_BYTES {len(blob)}\n'
    f'#define CHARSEL_FRAME_COUNT {len(frames_out)}\n'
    f'#define CHARSEL_DESC_OFFSET 512\n'
    f'#define CHARSEL_DESC_BYTES {len(desc)}\n'
    f'#define CHARSEL_PAT_OFFSET {512 + len(desc)}\n'
    f'#define CHARSEL_PAT_BYTES {len(core_pat_bytes)}\n'
    f'#define CHARSEL_BANNER_OFFSET {banner_off_in_blob}\n'
    f'#define CHARSEL_BANNER_SLOT {banner_slot}\n'
    f'#define CHARSEL_BANNER_STRIDE {20 * 128}\n'
)
print(f'charsel: {len(frames_out)} frames, {len(pieces_out)} pieces, {core_pat_count}+20={core_pat_count+20} VDC1 patterns')
