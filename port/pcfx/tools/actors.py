"""Pack the active entity and boss frames for the second VDC."""
from pathlib import Path
from struct import iter_unpack, pack, unpack_from
import re
from pack import color

# Same order as gSpriteInits_Enemies, including each enemy's projectiles.
ENEMIES = [(478,), (479,480,481), (482,), (483,484), (485,486,487),
           (488,489,490,491), (494,), (493,), (497,498), (495,496),
           (492,), (503,), (504,), (499,), (514,), (513,), (500,),
           (512,), (501,502), (507,508), (509,510), (511,), (505,506)]
ZONES = [range(547,561), range(561,570), range(570,581), range(581,584),
         range(584,595), range(595,612), range(612,619)]
BOSSES = [628,641,649,661,669,687,694,701,708,724]
# Captured characters and rescued cutscene sprites per boss index.
BOSS_EXTRAS = {
    0: {129, 130, 135, 466, 467, 468},  # Cream + Cheese
    2: {222, 223},                      # Tails
    4: {315, 316},                      # Knuckles
    8: {475, 476, 791},                 # Super Sonic and the TA53 capsule
}

# Stage intro letters, logo, wheel, icons and names, then the countdown.
RESIDENT_UI = (1112, 1114, 1115, 1116, 1117, 1118, 1129)

# HuC6270 hardware sprite shapes encoded in piece pattern bits 12..14.
# Only strictly contiguous (CGX=1 or 16x16) shapes are emitted because HuC6270
# CGY stride skips bit 0 (16x32 uses p+0,p+2; 16x64 uses p+0,p+2,p+4,p+6).
# Order: largest first for greedy tiling (cuts SATB entries and descriptor bytes).
SHAPES = (
    (0x5000, 2, 4, 8, 6),  # 32x64 (8 pats, align 8, pack if >=6 non-empty)
    (0x1000, 2, 2, 4, 3),  # 32x32 (4 pats, align 4, pack if >=3 non-empty)
    (0x2000, 2, 1, 2, 2),  # 32x16 (2 pats, align 2, pack if ==2 non-empty)
)
SHAPE_INFO = {code: (w, h, n) for code, w, h, n, _ in SHAPES}


def animations(index, name):
    if index >= 21 or index % 3 == 2:
        boss = index//3 if index < 21 else index-14
        return set(range(BOSSES[boss], BOSSES[boss+1])) | BOSS_EXTRAS.get(boss, set()) | {619}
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
    frames, palettes, patterns = [], {}, {}
    # Reserve aligned, contiguous VDC patterns for multi-cell HuC6270 sprites
    # (bosses, START banner, etc.). These stay strictly below FIXED_OBJECTS (872).
    block_ids = {}     # block bytes -> temp index
    block_sizes = []   # temp index -> pattern count (2, 4, or 8)
    raw_pieces = []    # (is_block, id_or_pat, x, y, shape_code)
    used_pats = 0
    # Prefer multi-cell packing for bosses and large countdown/UI sprites.
    def allow_multicell(anim, w, h):
        return (628 <= anim < 724) or anim in (1130, 223, 316, 791) or (w >= 32 and h >= 32)

    # The stage intro shows its wheel, icons and zone name at once, more than
    # the overflow cache holds. Number that art first so it stays resident.
    records = list(records)
    for key, off, size, anim, w, h, _ in records:
        if anim in RESIDENT_UI and anim in selected and not allow_multicell(anim, w, h):
            for pos in range(off+32, off+32+size, 128):
                if any(archive[pos:pos+128]):
                    pattern_id(patterns, archive[pos:pos+128])

    for key, off, size, anim, w, h, _ in records:
        if anim not in selected:
            continue
        palette = archive[off:off+32]
        pal = palettes.setdefault(palette, len(palettes))
        start = len(raw_pieces)
        cols = (w+15)//16
        rows = (h+15)//16
        cells = [archive[pos:pos+128] for pos in range(off+32, off+32+size, 128)]
        used = set()
        multicell = allow_multicell(anim, w, h)
        is_boss = 628 <= anim < 724
        # Only pack non-16x16 shapes when it keeps resident blocks well under 872.
        # Reserve extra headroom for boss banks so everything pins cleanly.
        block_budget = 840 if is_boss else 256
        for i, piece in enumerate(cells):
            if i in used or not any(piece):
                continue
            row, col = divmod(i, cols)
            packed = False
            if multicell:
                for code, sw, sh, count, min_filled in SHAPES:
                    if col + sw > cols or row + sh > rows:
                        continue
                    indices = tuple((row + dy) * cols + (col + dx)
                                    for dy in range(sh) for dx in range(sw))
                    if not used.isdisjoint(indices):
                        continue
                    req = min_filled if (is_boss or anim == 1130) else count
                    if sum(any(cells[k]) for k in indices) < req:
                        continue
                    block = b''.join(cells[k] for k in indices)
                    if block not in block_ids:
                        if used_pats + count > block_budget:
                            continue
                        bid = len(block_sizes)
                        block_ids[block] = bid
                        block_sizes.append(count)
                        used_pats += count
                    else:
                        bid = block_ids[block]
                    used.update(indices)
                    raw_pieces.append((True, bid, col*16, row*16, code))
                    packed = True
                    break
            if not packed:
                raw_pieces.append((False, pattern_id(patterns, piece), col*16, row*16, 0))
        frames.append(pack('<IHBBBBH', key, start, len(raw_pieces)-start, pal, w, h, 0))

    # Emit resident blocks sorted largest-first (8, 4, 2) for ZERO wasted alignment padding!
    resident = bytearray()
    bid_to_pat = {}
    items = sorted(block_ids.items(), key=lambda kv: -block_sizes[kv[1]])
    for block, bid in items:
        count = block_sizes[bid]
        align_bytes = count * 128
        rem = len(resident) % align_bytes
        if rem:
            resident.extend(bytes(align_bytes - rem))
        bid_to_pat[bid] = len(resident) // 128
        resident.extend(block)
    base = len(resident) // 128
    assert base <= 872, f'resident blocks overflow: {base}'

    pieces = []
    for is_block, val, x, y, code in raw_pieces:
        pat = (bid_to_pat[val] | code) if is_block else (val + base)
        pieces.append(pack('<HBB', pat, x, y))

    count = base + len(patterns)
    header = pack('<4I', len(frames), len(pieces), len(palettes), count)
    desc = header + b''.join(frames+pieces) + b''.join(palettes)
    bank = desc + resident + b''.join(patterns)
    return bank + bytes(-len(bank)%2048), (len(desc), len(palettes), count, len(pieces))


def read_boss_hit_palettes():
    rows = []
    for i in range(1, 10):
        lines = Path(f'../../graphics/sa2/boss_{i}_hit.pal').read_text().splitlines()
        cols = [color(line) for line in lines[3:19]]
        assert len(cols) == 16
        rows.append(cols)
    return rows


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
    shared_act_banks = {}

    for index, name in enumerate(names[:-1]):
        # Act 1 and Act 2 of each zone share one actors.bin bank so switching
        # Act 1 -> Act 2 skips the CD read and VRAM/KRAM re-upload entirely.
        if index < 21 and index % 3 == 1:
            directory.append(shared_act_banks[index // 3])
            continue
        zone_idx = index - 14 if index >= 21 else index // 3
        if index < 21 and index % 3 == 0:
            selected = animations(index, name) | animations(index + 1, names[index + 1])
            label_keys = {labels[0], labels[1]}
            selected.update((1129, 1130))  # 3, 2, 1 countdown and START
            if index == 0:
                # The title demo plays here: DEMO PLAY and PRESS START.
                selected.update((1044, *range(1106, 1112)))
        else:
            variant = index - 19 if index >= 21 else (4 + index // 3)
            selected = animations(index, name)
            label_keys = {labels[variant]}
        selected |= set(range(1120, 1125))
        selected.update(range(846, 855))
        selected.update((477, 730, 871, 872, 873))
        if index == 22:
            # Super Sonic flies here with no dust, shields or special rings.
            selected -= set(range(846, 855)) | {730, 872, 873}
        # Game Over (731), Pause Menu (1066..1071), and Stage Intro UI (1112..1118).
        selected.add(731)
        selected.update(range(1066, 1072))
        selected.update(range(1112, 1119))
        icon_key = intro_icons[zone_idx]
        # XX has one name frame, then True Area 53 and BOSS ATTACK! have four each.
        assert len(intro_names) == 37
        first = 33 if index < 21 and index % 3 == 2 else 29 if index == 22 else zone_idx * 4
        name_keys = set(intro_names[first:first + (1 if index == 21 else 4)])
        active = (
            r for r in records
            if (r[3] != 1123 or r[0] in label_keys)
            and (r[3] != 1116 or r[0] == icon_key)
            and (r[3] != 1117 or r[0] in name_keys)
        )
        bank, sizes = make_bank(selected, active, archive)
        assert sizes[0] <= 16384 and sizes[1] <= 32 and sizes[2] <= 1760, (name, sizes)
        entry = f'    {{ {len(banks)//2048}, {len(bank)} }},'
        directory.append(entry)
        if index < 21 and index % 3 == 0:
            shared_act_banks[zone_idx] = entry
        banks.extend(bank)
        print(f'{name:20s}: {len(bank)//1024:3d} KiB | desc={sizes[0]:5d} pals={sizes[1]:2d} pats={sizes[2]:4d} pieces={sizes[3]:4d}')

    boss_hits = read_boss_hit_palettes()
    hit_lines = ['static const unsigned short boss_hit_palettes[9][16] = {']
    for row in boss_hits:
        hit_lines.append('    { ' + ', '.join(str(v) for v in row) + ' },')
    hit_lines.append('};')

    Path('build/actors.bin').write_bytes(banks)
    Path('build/actors.h').write_text(
        'static const struct { unsigned sector, bytes; } actors[] = {\n'
        + '\n'.join(directory) + '\n};\n'
        + '\n'.join(hit_lines) + '\n'
    )
    print(f'Total actors.bin: {len(banks)//1024} KiB ({len(banks)} bytes)')


if __name__ == '__main__':
    build()
