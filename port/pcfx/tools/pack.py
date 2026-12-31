"""Convert indexed GBA tile descriptors into KING BAT words."""
from pathlib import Path
from struct import iter_unpack, pack as encode
import sys
from PIL import Image
from tiling import pixels, tile
import numpy as np


def words(path):
    return [v for v, in iter_unpack('<H', path.read_bytes())]


def convert(image, descriptors, limit):
    pixels = Image.open(image)
    assert pixels.width == 8 and pixels.mode == 'L'
    tiles = bytes(15 - v // 17 for v in pixels.tobytes())
    patterns = {bytes(64): 0}
    entries = []
    for d in descriptors:
        base = (d & 1023) * 64
        flip = (7 if d & 1024 else 0) | (56 if d & 2048 else 0)
        tile = bytes(tiles[base + (i ^ flip)] for i in range(64))
        entries.append((d & 0xf000) | patterns.setdefault(tile, len(patterns)))
    if len(patterns) > limit:
        raise ValueError(f'{image}: {len(patterns)} patterns exceed {limit}')
    cg = [a << 12 | b << 8 | c << 4 | d for tile in patterns
          for a, b, c, d in iter_unpack('4B', tile)]
    return entries, cg


def color(line):
    r, g, b = map(int, line.split())
    y = (77*r + 150*g + 29*b) >> 8
    u = 128 + ((b-y)*144 >> 8)
    v = 128 + ((r-y)*182 >> 8)
    # Pick the closest legal RGB result after chroma quantization.
    best = float('inf')
    for a in range(max(0, u//16-2), min(16, u//16+4)):
        for b_index in range(max(0, v//16-2), min(16, v//16+4)):
            du, dv = (a-8)*16, (b_index-8)*16
            offsets = (1.402*dv, -0.344*du-0.714*dv, 1.772*du)
            lo, hi = max(0, 2-int(min(offsets))), min(255, 253-int(max(offsets)))
            if lo > hi:
                continue
            luma = min(hi, max(lo, round((r+g+b-sum(offsets))/3)))
            error = sum((luma+off-channel)**2 for off, channel in zip(offsets, (r,g,b)))
            if error < best:
                best = error
                word = luma << 8 | a << 4 | b_index
    return word


REVERSE = bytes(int(f'{v:08b}'[::-1], 2) for v in range(256))


def hflip_piece(p):
    m = bytearray(p.translate(REVERSE))
    m[::2], m[1::2] = m[1::2], m[::2]
    return bytes(m)


def vflip_piece(p):
    out = bytearray(128)
    for plane in range(4):
        base = plane * 32
        for r in range(16):
            sr = 15 - r
            out[base + r * 2] = p[base + sr * 2]
            out[base + r * 2 + 1] = p[base + sr * 2 + 1]
    return bytes(out)


def dict_add_piece(dictionary, piece):
    # Bits 13/14 mark H-flip/V-flip relative to the stored dictionary tile.
    if piece in dictionary:
        return dictionary[piece]
    hp = hflip_piece(piece)
    if hp in dictionary:
        return dictionary[hp] | 0x2000
    vp = vflip_piece(piece)
    if vp in dictionary:
        return dictionary[vp] | 0x4000
    hvp = vflip_piece(hp)
    if hvp in dictionary:
        return dictionary[hvp] | 0x6000
    idx = len(dictionary)
    assert idx < 8192
    dictionary[piece] = idx
    return idx


def decode_vdc_frame(archive, offset, size, w, h):
    out = bytearray(w * h)
    cols = (w + 15) // 16
    for j in range(0, size, 128):
        chunk = archive[offset + 32 + j:offset + 32 + j + 128]
        if not any(chunk):
            continue
        bx = (j // 128) % cols * 16
        by = (j // 128) // cols * 16
        for row in range(16):
            y = by + row
            if y >= h:
                break
            p0 = chunk[row * 2] | (chunk[row * 2 + 1] << 8)
            p1 = chunk[32 + row * 2] | (chunk[32 + row * 2 + 1] << 8)
            p2 = chunk[64 + row * 2] | (chunk[64 + row * 2 + 1] << 8)
            p3 = chunk[96 + row * 2] | (chunk[96 + row * 2 + 1] << 8)
            for col in range(16):
                x = bx + col
                if x >= w:
                    break
                bit = 15 - col
                out[y * w + x] = (((p0 >> bit) & 1) | (((p1 >> bit) & 1) << 1)
                                  | (((p2 >> bit) & 1) << 2) | (((p3 >> bit) & 1) << 3))
    return bytes(out)


def rotate_nearest(buf, w, h, angle_deg):
    import math
    rad = math.radians(angle_deg)
    ca, sa = math.cos(rad), math.sin(rad)
    cx, cy = w / 2.0, h / 2.0
    out = bytearray(w * h)
    for y in range(h):
        dy = y - cy
        for x in range(w):
            dx = x - cx
            sx = int(round(ca * dx + sa * dy + cx))
            sy = int(round(-sa * dx + ca * dy + cy))
            if 0 <= sx < w and 0 <= sy < h:
                out[y * w + x] = buf[sy * w + sx]
    return bytes(out)


def encode_vdc_pieces(buf, w, h, empty=False):
    pw, ph = (w + 15) & ~15, (h + 15) & ~15
    result = []
    for by in range(0, ph, 16):
        for bx in range(0, pw, 16):
            chunk = bytearray(128)
            nonzero = False
            for row in range(16):
                p0 = p1 = p2 = p3 = 0
                y = by + row
                if y < h:
                    for col in range(16):
                        x = bx + col
                        v = buf[y * w + x] if x < w else 0
                        if v:
                            nonzero = True
                            bit = 1 << (15 - col)
                            if v & 1: p0 |= bit
                            if v & 2: p1 |= bit
                            if v & 4: p2 |= bit
                            if v & 8: p3 |= bit
                chunk[row * 2] = p0 & 255; chunk[row * 2 + 1] = p0 >> 8
                chunk[32 + row * 2] = p1 & 255; chunk[32 + row * 2 + 1] = p1 >> 8
                chunk[64 + row * 2] = p2 & 255; chunk[64 + row * 2 + 1] = p2 >> 8
                chunk[96 + row * 2] = p3 & 255; chunk[96 + row * 2 + 1] = p3 >> 8
            if nonzero or empty:
                result.append((bx, by, bytes(chunk)))
    return result


CHARACTERS = [
    # (name, anim_lo, anim_hi, rot_anims, rot_steps, comp_range)
    ('sonic',    0,   91,  (9, 55, 75),       7, None),
    ('cream',    91,  182, (100, 146, 166),   3, (455, 471)),
    ('tails',    182, 273, (191, 237, 257),   3, None),
    ('knuckles', 273, 364, (282, 328, 348),   7, None),
    ('amy',      364, 455, (373, 419, 439),   7, None),
]


# Poses that no two-player mode shows: cutscenes, and the special stage's view
# from behind. Those of Music Plant's springs, notes and flutes only show there.
STORY_ANIMS = {34, 35, *range(36, 48), *range(85, 91)}
MUSIC_ANIMS = {65, 66, 67}
# The spin animation holds the ball, then Tails' tails or Cream's ears. SA2 turns
# those about the ball to trail behind it.
LIMB_ANIM, LIMB_FIRST = 4, 4
LIMB_OWNERS = {'cream', 'tails'}


def pack_character(name, records, archive, anim_lo, anim_hi, rot_anims, rot_steps, comp_range, fixed, hud_pats):
    dictionary = {}
    pieces, frames = [], []
    rot_sources = []
    char_recs = [r for r in records if anim_lo <= r[3] < anim_hi]
    key_base = char_recs[0][0]
    spin = [r[0] for r in char_recs if r[3] == anim_lo + LIMB_ANIM]
    limbs = {key - key_base for key in spin[LIMB_FIRST:]} if name in LIMB_OWNERS else set()
    assert not limbs or len(limbs) == 8, (name, limbs)
    for key, offset, size, anim, w, h, _ in char_recs:
        rel_key = key - key_base
        assert 0 <= rel_key < 65534, (key, key_base)
        frames.extend((rel_key, len(pieces)))
        for _, x, y, (piece,) in tile(archive[offset + 32:offset + 32 + size], w, h, False):
            dx, dy = x - w // 2, y - h
            pieces.extend((dict_add_piece(dictionary, piece), (dx + 128) | ((dy + 128) << 8)))
        if anim in rot_anims or rel_key in limbs:
            rot_sources.append((rel_key, offset, size, w, h))
    base_count = len(frames) // 2
    rot_dir = []
    deg_step = 180.0 / (rot_steps + 1)
    for rel_key, offset, size, w, h in rot_sources:
        buf = decode_vdc_frame(archive, offset, size, w, h)
        row_entries = [rel_key]
        for step in range(1, rot_steps + 1):
            frame_idx = len(frames) // 2
            row_entries.append(frame_idx)
            frames.extend((65534, len(pieces)))
            rotated = rotate_nearest(buf, w, h, step * deg_step)
            cells = b''.join(chunk for _, _, chunk in encode_vdc_pieces(rotated, w, h, True))
            for _, bx, by, (chunk,) in tile(cells, w, h, False):
                dx, dy = bx - w // 2, by - h
                pieces.extend((dict_add_piece(dictionary, chunk), (dx + 128) | ((dy + 128) << 8)))
        rot_dir.extend(row_entries)
    comp_first = len(frames) // 2
    comp_count = 0
    comp_key_base = 0
    comp_slots = 0
    if comp_range is not None:
        comp_recs = [r for r in records if comp_range[0] <= r[3] < comp_range[1]]
        comp_key_base = comp_recs[0][0]
        for key, offset, size, anim, w, h, _ in comp_recs:
            rel_key = key - comp_key_base
            assert 0 <= rel_key < 65534
            start_p = len(pieces)
            frames.extend((rel_key, start_p))
            for _, x, y, (piece,) in tile(archive[offset + 32:offset + 32 + size], w, h, False):
                dx, dy = x - w // 2, y - h
                pieces.extend((dict_add_piece(dictionary, piece), (dx + 128) | ((dy + 128) << 8)))
            comp_slots = max(comp_slots, (len(pieces) - start_p) // 2)
        comp_count = len(comp_recs)
    frames.extend((65535, len(pieces)))
    # Two racers share the memory of one story player. Sort the bank by how much
    # they need a pose, so that each reads as long a prefix as fits: first the
    # runs and the ball, which stay on the VDC, then the other poses and the
    # quarter turns, Music Plant's, the 45 degree turns and the finer ones.
    ranks = {}
    for i, r in enumerate(char_recs):
        anim = r[3] - anim_lo
        ranks[i] = 5 if anim in STORY_ANIMS else 2 if anim in MUSIC_ANIMS else 0 if anim in (9, 10) else 1
    half = rot_steps + 1
    for i, f in enumerate(rot_dir):
        step = i % half
        if step:
            limb = rot_dir[i - step] in limbs
            ranks[f] = 1 if limb or step*2 == half else 3 if step*4 % half == 0 else 4
    for f in range(comp_first, comp_first + comp_count):
        ranks[f] = 1
    rank = [5] * len(dictionary)
    for f, r in ranks.items():
        for j in range(frames[2*f+1], frames[2*f+3], 2):
            p = pieces[j] & 0x1fff
            rank[p] = min(rank[p], r)
    order = sorted(range(len(dictionary)), key=lambda i: rank[i])
    remap = {old: new for new, old in enumerate(order)}
    for j in range(0, len(pieces), 2):
        pieces[j] = (pieces[j] & 0xe000) | remap[pieces[j] & 0x1fff]
    patterns = list(dictionary)
    bank = b''.join(patterns[i] for i in order)
    # Where the poses of ranks 1 to 4 end
    race_ends = [sum(r <= last for r in rank) for last in (1, 2, 3, 4)]
    bank += bytes(-len(bank) % 2048)
    body_end = comp_first * 2 + 2
    slots = max((b - a) // 2 for a, b in zip(frames[1:body_end:2], frames[3:body_end:2]))
    assert hud_pats + fixed + 2 * slots + 2 * comp_slots <= 1020, (hud_pats, fixed, slots, comp_slots)
    assert 0 < len(bank) - fixed * 128 <= 512 * 1024, (anim_lo, len(bank) - fixed * 128)
    directory = encode(f'<{len(frames) + len(pieces) + len(rot_dir)}H', *frames, *pieces, *rot_dir)
    directory += bytes(-len(directory) % 2048)
    assert len(directory) <= 40 * 1024, (anim_lo, len(directory))
    total_frames = len(frames) // 2 - 1
    meta = [
        len(directory) // 2048,
        total_frames,
        fixed,
        slots,
        base_count,
        len(rot_sources),
        rot_steps,
        key_base,
        comp_key_base,
        comp_first,
        comp_count,
    ]
    return directory + bank, meta, comp_slots, race_ends


def hud_font(archive, digits):
    """The digits and the colon as VDC background tiles, after an empty one.

    A digit is a column of two tiles, once for the top line of the HUD and once
    for the score. The score starts 14 lines down, so its two are drawn 2 lines
    higher in the cell below. Colons sit one pixel right of their cell.
    """
    tiles = [0] * 16
    for i, (_, offset, size, _, w, h, _) in enumerate(digits):
        assert (w, h, size) == (8, 16, 128)
        glyph = pixels(archive[offset + 32:offset + 32 + size], w, h)[:, :8]
        if i == 10:
            assert not glyph[:, 0].any()
            glyph = np.roll(glyph, -1, 1)
        assert not glyph[:2].any()
        for shift in 0, 2:
            image = np.roll(glyph, -shift, 0)
            rows = [[sum((int(v) >> p & 1) << (7 - x) for x, v in enumerate(row)) for p in range(4)] for row in image]
            for tile in rows[:8], rows[8:]:
                tiles += [a | b << 8 for a, b, _, _ in tile] + [c | d << 8 for _, _, c, d in tile]
    # The white line between the two views of a local match. It straddles two
    # cells, a pixel in each. Color 1 is white, as in the digits.
    for line in 7, 0:
        tiles += [0xff if y == line else 0 for y in range(8)] + [0] * 8
    # KING has no mosaic. Blocks of three densities cover the view instead.
    for cells in ((9, 0), (9, 6), (15, 6)):
        rows = []
        for y in range(8):
            bits = cells[y // 4]
            rows.append((0xf0 if bits & (1 << (y // 2 % 2) * 2) else 0) | (0x0f if bits & (2 << (y // 2 % 2) * 2) else 0))
        tiles += [0] * 8 + [v << 8 for v in rows]
    return tiles


def sprites(data):
    # Build the active set from the same native records as the disc archive.
    archive = Path('build/objects.bin').read_bytes()
    records = list(iter_unpack('<IIIHHHH', Path('build/objects.idx').read_bytes()))
    patterns, palettes = [], []
    banks = {}
    for anim in (0, 726):
        frames = [r for r in records if r[3] == anim]
        offset = frames[0][1]
        pal_bytes = archive[offset:offset+32]
        banks[pal_bytes] = len(palettes)//16
        palettes.extend(v for v, in iter_unpack('<H', pal_bytes))
        if anim == 726:
            for _, offset, size, *_ in frames[:4]:
                assert size == 128
                patterns.extend(v for v, in iter_unpack('<H', archive[offset+32:offset+160]))
    # StageUI uses ASCII digits and colon, life icons, the ring container,
    # its animated ring and the special ring. Keep keys in tile order.
    hud = []
    digits = [r for r in records if r[3] == 1119][15:26]
    for key, offset, size, anim, w, h, _ in records:
        if not (digits[0][0] <= key <= digits[-1][0] or 1125 <= anim <= 1128):
            continue
        palette = archive[offset:offset+32]
        if palette not in banks:
            banks[palette] = len(palettes)//16
            palettes.extend(v for v, in iter_unpack('<H', palette))
        assert w <= 64 and h <= 32 and size == ((w+15)//16)*((h+15)//16)*128
        hud.extend((key & 65535, key >> 16, len(patterns)//64, banks[palette], (w+15)//16, size//128))
        patterns.extend(v for v, in iter_unpack('<H', archive[offset+32:offset+32+size]))
    # Reserve fixed sprite palette 8 for Cream's companion Cheese (anim 455).
    cheese_pal_idx = len(palettes) // 16
    cheese_rec = [r for r in records if r[3] == 455][0]
    palettes.extend(v for v, in iter_unpack('<H', archive[cheese_rec[1]:cheese_rec[1]+32]))
    assert len(palettes) <= 256 and len(patterns)+0x2000 <= 0xff00
    data['hud_frames'] = hud
    data['hud_font'] = hud_font(archive, digits)
    data['hud_font_key'] = [digits[0][0] & 65535, digits[0][0] >> 16]
    data['actor_tiles'], data['actor_colors'] = patterns, palettes
    # Store each playable character's primary 16-color Tetsu palette.
    player_colors = []
    for _, anim_lo, *_ in CHARACTERS:
        first_rec = [r for r in records if r[3] == anim_lo][0]
        player_colors.extend(v for v, in iter_unpack('<H', archive[first_rec[1]:first_rec[1]+32]))
    data['player_colors'] = player_colors
    # Store each character's offline-converted boost afterimage palette
    # (from SA2_CHAR_ANIM_BOOST_PALETTE: Sonic=5, Cream=8, Tails=21, Knuckles=26, Amy=36).
    boost_pal_ids = (5, 8, 21, 26, 36)
    player_boost_colors = []
    for pid in boost_pal_ids:
        lines = Path(f'../../graphics/sa2/obj_palettes/pal_{pid:03d}.pal').read_text().splitlines()
        player_boost_colors.extend(color(line) for line in lines[3:19])
    data['player_boost_colors'] = player_boost_colors
    # Store each character's offline-converted attack FX palette
    # (Sonic Insta-Shield=2, Cream=7, Tails Super Tail Swipe=14, Knuckles=23, Amy=14).
    fx_pal_ids = (2, 7, 14, 23, 14)
    player_fx_colors = []
    for pid in fx_pal_ids:
        lines = Path(f'../../graphics/sa2/obj_palettes/pal_{pid:03d}.pal').read_text().splitlines()
        player_fx_colors.extend(color(line) for line in lines[3:19])
    data['player_fx_colors'] = player_fx_colors
    # Pack all 5 playable characters sector-aligned into build/player.bin.
    # Each bank loads into VDC0 (fixed) + KRAM Page 1 (overflow) on character change.
    # The rest of VDC0 takes the object pieces that do not fit on VDC1.
    fixed = 752
    assert (fixed * 128) % 2048 == 0
    hud_pats = len(patterns) // 64
    all_banks = bytearray()
    player_table = []
    race_poses = []
    sonic_layout = None
    sonic_sectors = None
    for name, anim_lo, anim_hi, rot_anims, rot_steps, comp_range in CHARACTERS:
        blob, meta, comp_slots, race_ends = pack_character(
            name, records, archive, anim_lo, anim_hi, rot_anims, rot_steps, comp_range, fixed, hud_pats
        )
        race_poses.extend(race_ends)
        assert meta[0] <= 16 and 32+880+2*meta[3] <= 936
        start_sector = len(all_banks) // 2048
        total_sectors = len(blob) // 2048
        all_banks.extend(blob)
        player_table.extend([start_sector, total_sectors] + meta)
        if name == 'sonic':
            sonic_layout = meta[:7]
            sonic_sectors = [total_sectors]
        print(f'player {name}: {total_sectors} sectors, {meta[1]} frames, slots={meta[3]}, rot_steps={rot_steps}, comp={meta[10]} (comp_slots={comp_slots})')
    data['player_layout'] = sonic_layout
    data['player_sectors'] = sonic_sectors
    data['player_table'] = player_table
    data['race_poses'] = race_poses
    data['cheese_palette'] = [cheese_pal_idx]
    Path('build/player.bin').write_bytes(all_banks)


def pack(root, output):
    fg = root/'fg'
    data = {}
    meta = words(fg/'metatiles.tilemap2')
    sprites(data)
    entries, data['terrain'] = convert(fg/'tileset.png', meta, 4096)
    # The low 12 bits include both flip flags. Preserve the source palette.
    lookup = [0] * 4096
    for descriptor, entry in zip(meta, entries):
        lookup[descriptor & 4095] = entry & 4095
    assert all((d & 0xf000) | lookup[d & 4095] == e for d, e in zip(meta, entries))
    data['terrain_lookup'] = lookup
    for name in ('front', 'back'):
        grid = words(fg/f'map_{name}.bin')
        assert len(grid) == 206*32 and max(grid)*144+144 <= len(meta)
    with open(output, 'w') as stream:
        print("#define PLAYER_DIR_SECTORS", max(data["player_table"][2::13]), file=stream)
        for name, values in data.items():
            if name in ('terrain', 'terrain_lookup'):
                print('#ifndef PCFX_DISC', file=stream)
            elem_type = 'unsigned int' if name == 'player_table' else 'unsigned short'
            print(f'static const {elem_type} {name}[] __attribute__((section(".act_graphics"))) = {{', file=stream)
            for i in range(0, len(values), 16):
                print(','.join(map(str, values[i:i+16])) + ',', file=stream)
            print('};', file=stream)
            if name in ('terrain', 'terrain_lookup'):
                print('#endif', file=stream)


if __name__ == '__main__':
    pack(Path(sys.argv[1]), sys.argv[2])
