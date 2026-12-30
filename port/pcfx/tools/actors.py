"""Pack the active entity and boss frames for the second VDC."""
from pathlib import Path
from struct import iter_unpack, pack, unpack_from
import re

# Same order as gSpriteInits_Enemies, including each enemy's projectiles.
ENEMIES = [(478,), (479,480,481), (482,), (483,484), (485,486,487),
           (488,489,490,491), (494,), (493,), (497,498), (495,496),
           (492,), (503,), (504,), (499,), (514,), (513,), (500,),
           (512,), (501,502), (507,508), (509,510), (511,), (505,506)]
ZONES = [range(547,561), range(561,570), range(570,581), range(581,584),
         range(584,595), range(595,612), range(612,619)]
BOSSES = [628,641,649,661,669,687,694,701,708,724]


def animations(index, name):
    if index >= 21 or index % 3 == 2:
        boss = index//3 if index < 21 else index-14
        return set(range(BOSSES[boss], BOSSES[boss+1])) | {619}
    selected = set(ZONES[index//3]) | set(range(530,547)) | {477,613,619,724,725,727}
    path = Path('../../data/sa2/maps') / name.replace('_act_', '/act_') / 'entities/enemies.bin'
    data = path.read_bytes()
    w, h = unpack_from('<II', data, 4)
    for offset in unpack_from(f'<{w*h}I', data, 12):
        if not offset:
            continue
        i = offset + 4
        while data[i] != 255:
            selected.update(ENEMIES[data[i+2]])
            i += 7
    return selected


REVERSE = bytes(int(f'{v:08b}'[::-1], 2) for v in range(256))


def pattern_id(patterns, piece):
    if piece not in patterns:
        # Reverse each plane's 16-bit rows. SATB bit 11 restores orientation.
        mirror = bytearray(piece.translate(REVERSE))
        mirror[::2], mirror[1::2] = mirror[1::2], mirror[::2]
        other = patterns.get(bytes(mirror))
        if other is not None:
            return other | 0x800
        patterns[piece] = len(patterns)
    return patterns[piece]


def make_bank(selected, records, archive):
    pieces, frames, palettes, patterns = [], [], {}, {}
    # Reserve aligned, contiguous VDC patterns for large boss sprites.
    # These must stay below FIXED_OBJECTS since the cache moves single tiles.
    blocks = {}
    resident = bytearray()
    for key, off, size, anim, w, h, _ in records:
        if anim not in selected:
            continue
        palette = archive[off:off+32]
        pal = palettes.setdefault(palette, len(palettes))
        start = len(pieces)
        cols = (w+15)//16
        cells = [archive[pos:pos+128] for pos in range(off+32, off+32+size, 128)]
        used = set()
        for i, piece in enumerate(cells):
            if i in used or not any(piece):
                continue
            row, col = divmod(i, cols)
            if 628 <= anim < 724 and col+1 < cols and i+cols+1 < len(cells):
                indices = (i, i+1, i+cols, i+cols+1)
                if used.isdisjoint(indices) and sum(any(cells[k]) for k in indices) >= 3:
                    block = b''.join(cells[k] for k in indices)
                    if block not in blocks and len(resident) < 924*128:
                        blocks[block] = len(resident)//128
                        resident.extend(block)
                    if block in blocks:
                        used.update(indices)
                        pieces.append((blocks[block] | 0x1000, col*16, row*16))
                        continue
            pieces.append((pattern_id(patterns, piece), col*16, row*16))
        frames.append(pack('<IHBBBBH', key, start, len(pieces)-start, pal, w, h, 0))
    base = len(resident)//128
    pieces = [pack('<HBB', pat if pat & 0x1000 else pat + base, x, y) for pat, x, y in pieces]
    count = base + len(patterns)
    header = pack('<4I', len(frames), len(pieces), len(palettes), count)
    desc = header + b''.join(frames+pieces) + b''.join(palettes)
    bank = desc + resident + b''.join(patterns)
    return bank + bytes(-len(bank)%2048), (len(desc), len(palettes), count)


def build():
    archive = Path('build/objects.bin').read_bytes()
    records = list(iter_unpack('<IIIHHHH', Path('build/objects.idx').read_bytes()))
    names = re.findall(r'/\* (zone_\w+) \*/', Path('build/acts.h').read_text())
    assert len(names) == 24
    banks, directory = bytearray(), []
    # SA2_ANIM_STAGE has one frame per variant in manifest order.
    labels = [r[0] for r in records if r[3] == 1123]
    assert len(labels) == 11
    # Per-zone Stage Intro icons (1116) and zone names (1117).
    intro_icons = [r[0] for r in records if r[3] == 1116]
    intro_names = [r[0] for r in records if r[3] == 1117]
    for index, name in enumerate(names[:-1]):
        # Act 1/2, final/extra, then the seven boss zone names.
        variant = index-19 if index >= 21 else (4+index//3 if index%3 == 2 else index%3)
        zone_idx = index - 14 if index >= 21 else index // 3
        selected = animations(index, name) | set(range(1120, 1125))
        selected.update(range(846, 855))
        selected.update((477, 730, 871, 872))
        # Game Over (731), Pause Menu (1066..1071), and Stage Intro UI (1112..1118).
        selected.add(731)
        selected.update(range(1066, 1072))
        selected.update(range(1112, 1119))
        icon_key = intro_icons[zone_idx]
        name_keys = set(intro_names[zone_idx * 4:zone_idx * 4 + 4])
        active = (
            r for r in records
            if (r[3] != 1123 or r[0] == labels[variant])
            and (r[3] != 1116 or r[0] == icon_key)
            and (r[3] != 1117 or r[0] in name_keys)
        )
        bank, sizes = make_bank(selected, active, archive)
        assert sizes[0] <= 16384 and sizes[1] <= 32 and sizes[2] <= 1760, (name, sizes)
        directory.append(f'    {{ {len(banks)//2048}, {len(bank)} }},')
        banks.extend(bank)
    Path('build/actors.bin').write_bytes(banks)
    Path('build/actors.h').write_text('static const struct { unsigned sector, bytes; } actors[] = {\n'
                                    + '\n'.join(directory) + '\n};\n')


if __name__ == '__main__':
    build()
