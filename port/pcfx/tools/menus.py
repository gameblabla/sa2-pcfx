"""Pack Time Attack, Multiplayer Mode Select, and Options sprites into build/menus.bin."""
from pathlib import Path
from struct import iter_unpack, pack

archive = Path('build/objects.bin').read_bytes()
records = list(iter_unpack('<IIIHHHH', Path('build/objects.idx').read_bytes()))

MENU_SPECS = [
    ('timeattack',  (1057, 1058, 1059, 1060, 1061, 1062)),
    ('multiplayer', (1073, 1094, 1095, 1096, 1097, 1098)),
    ('options',     (956, 975, 976, 977, 978, 979)),
]


def pack_menu(anims):
    palettes = {}

    def pal_id(offset):
        return palettes.setdefault(archive[offset:offset + 32], len(palettes))

    frame_raw = []
    for anim in anims:
        var = 0
        for _, off, size, num, w, h, _ in records:
            if num != anim:
                continue
            pal = pal_id(off)
            cw, ch = (w + 15) // 16, (h + 15) // 16
            grid = [[archive[off + 32 + (r * cw + c) * 128:off + 32 + (r * cw + c + 1) * 128]
                     for c in range(cw)] for r in range(ch)]
            used = [[False] * cw for _ in range(ch)]
            items = []
            for r in range(ch):
                for c in range(cw - 1):
                    if used[r][c] or used[r][c + 1]:
                        continue
                    if any(grid[r][c]) and any(grid[r][c + 1]):
                        items.append(('P', (grid[r][c], grid[r][c + 1]), c * 16, r * 16))
                        used[r][c] = used[r][c + 1] = True
            for r in range(ch):
                for c in range(cw):
                    if not used[r][c] and any(grid[r][c]):
                        items.append(('S', grid[r][c], c * 16, r * 16))
            frame_raw.append((anim, var, w, h, pal, items))
            var += 1

    pmap, smap = {}, {}
    pats = []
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

    assert len(pats) <= 1020, f'menu patterns overflow: {len(pats)}'
    assert len(palettes) <= 16, f'menu palettes overflow: {len(palettes)}'

    frames_out, pieces_out = [], []
    for anim, var, w, h, pal, items in frame_raw:
        first = len(pieces_out)
        for kind, data, x, y in items:
            if kind == 'P':
                pieces_out.append((pmap[data], x, y, 1))
            else:
                pieces_out.append((smap[data], x, y, 0))
        frames_out.append((anim, var, w, h, first, len(pieces_out) - first, pal))

    pal_block = b''.join(palettes).ljust(512, b'\0')
    frame_data = b''.join(pack('<HHHHHHBB', a, v, w, h, f, c, p, 0) for a, v, w, h, f, c, p in frames_out)
    piece_data = b''.join(pack('<HBBBB', p, x, y, cg, 0) for p, x, y, cg in pieces_out)
    header = pack('<4I', len(frames_out), len(pieces_out), len(pats) * 128, 0)
    desc = header + frame_data + piece_data
    desc += bytes(-len(desc) % 4)
    assert len(desc) <= 24576, f'menu desc overflow: {len(desc)}'
    pat_bytes = b''.join(pats)
    blob = pal_block + desc + pat_bytes
    blob += bytes(-len(blob) % 2048)
    return blob, len(frames_out), len(pieces_out), len(desc), len(pat_bytes), len(pats)


def build():
    all_blob = bytearray()
    table = []
    for name, anims in MENU_SPECS:
        blob, nframes, npieces, desc_bytes, pat_bytes, npats = pack_menu(anims)
        sec = len(all_blob) // 2048
        all_blob.extend(blob)
        table.append(f'    {{ {sec}, {len(blob)}, {desc_bytes}, {pat_bytes} }}, /* {name}: {nframes}f {npats}p */')
        print(f'menu {name}: {nframes} frames, {npieces} pieces, {npats} VDC1 patterns, {len(blob)} bytes')
    Path('build/menus.bin').write_bytes(all_blob)
    Path('build/menus.h').write_text(
        'static const struct { unsigned sector, bytes, desc_bytes, pat_bytes; } menu_banks[] = {\n'
        + '\n'.join(table) + '\n};\n'
    )


if __name__ == '__main__':
    build()
