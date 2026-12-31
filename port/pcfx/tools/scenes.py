"""Pack every ending and message scene into one bank per scene.

A bank holds the scene's sprite art in the actors.bin format, then all its
backgrounds. One CD read serves the whole scene, so the staff roll's CD track
plays on while the slides change.
"""
from math import cos, pi, sin
from pathlib import Path
from struct import iter_unpack, pack, unpack_from
import re
from PIL import Image
from actors import make_bank
from pack import color


def tetsu(rgb):
    return color(' '.join(str(((rgb >> shift) & 31)*255//31) for shift in (0, 5, 10)))

CHARACTERS = 5
LAND_JUMP = range(776, 781)
WINDOW = 0x54000  # level_start's act window
SPECIAL_FLOOR = 0x47800  # FLOOR_OFFSET in special.h
POSE_KEY = 0x40000000
POSE_STEP = 4     # Fields per baked pose of the jump towards the camera


def tilemaps():
    names = {}
    for line in Path('../../include/constants/sa2/tilemaps.h').read_text().splitlines():
        m = re.match(r'#define\s+TM_(\w+)\s+(\d+)', line)
        if m:
            names[m[1]] = int(m[2])
    return names


def background(archive, sector):
    """Drop unused palette lines and the sector padding."""
    data = archive[sector*2048:]
    w, h, depth, size = unpack_from('<4I', data)
    assert w <= 32 and h <= 64 and size + depth*8 <= 0x8000
    entries = data[544:544+w*h*2]
    if depth == 8:
        used = 0xffff
    else:
        used = 0
        for (entry,) in iter_unpack('<H', entries):
            used |= 1 << (entry >> 12)
    lines = b''.join(data[32+i*32:64+i*32] for i in range(16) if used >> i & 1)
    cg = data[544+w*h*2:544+w*h*2+size]
    entries += bytes(-len(entries) % 4)
    return pack('<4HI', w, h, depth, used, size) + lines + entries + cg


def pixels(record, objects):
    _, off, size, _, w, h, _ = record
    cols, rows = (w+15)//16, (h+15)//16
    out = Image.new('L', (cols*16, rows*16))
    px = out.load()
    for n in range(cols*rows):
        words = unpack_from('<64H', objects, off+32+n*128)
        for y in range(16):
            for x in range(16):
                bit = 15-x
                value = sum(((words[p*16+y] >> bit) & 1) << p for p in range(4))
                px[n % cols*16+x, n//cols*16+y] = value
    return out.crop((0, 0, w, h))


def cells(image):
    w, h = image.size
    out = bytearray()
    px = image.load()
    for cy in range(0, h, 16):
        for cx in range(0, w, 16):
            words = [0]*64
            for y in range(16):
                for x in range(16):
                    value = px[cx+x, cy+y] if cx+x < w and cy+y < h else 0
                    for p in range(4):
                        words[p*16+y] |= (value >> p & 1) << (15-x)
            out += pack('<64H', *words)
    return bytes(out)


def jump_poses(frames, objects):
    """Bake the growing spin of final_ending_land.c, one pose per four fields.

    The GBA counts 70 fields down. The first 21 grow by 8 and turn by 20 of
    1024, the rest grow by 4 and turn by 3. Poses are looked up by rotation."""
    scale, turn, steps = 0x100, 0, []
    for left in range(69, -1, -1):
        if left < 0x32:
            scale, turn = scale+4, turn+3
        else:
            scale, turn = scale+8, turn+0x14
        steps.append((turn, scale))
    records, art, lookup = [], bytearray(), []
    for n, (turn, scale) in enumerate(steps[POSE_STEP//2::POSE_STEP]):
        source = pixels(frames[min(n, len(frames)-1)], objects)
        size = min(2*max(source.size), int(max(source.size)*scale/256*1.42)+2) + 15 & ~15
        out = Image.new('L', (size, size))
        src, dst = source.load(), out.load()
        a = turn*2*pi/1024
        c, s = cos(a)*256/scale, sin(a)*256/scale
        for y in range(size):
            for x in range(size):
                dx, dy = x+.5-size/2, y+.5-size/2
                sx, sy = c*dx-s*dy+source.width/2, s*dx+c*dy+source.height/2
                if 0 <= sx < source.width and 0 <= sy < source.height:
                    dst[x, y] = src[int(sx), int(sy)]
        palette = objects[frames[0][1]:frames[0][1]+32]
        records.append((POSE_KEY+n, len(art), size*size//2, -1, size, size, 0))
        art += palette + cells(out)
        lookup.append(turn >> 2)
    return records, bytes(art), lookup


# Sprite sizes baked for the floor's perspective, in pixels, largest first. The
# GBA scales by any amount, from 1/5 at the horizon. The nearer floor below its
# picture goes up to 1.6. The steps are small enough not to pop.
ROBOT_SIZES = (98, 80, 64, 54, 46, 38, 32, 26, 22, 18, 16, 14)
RING_SIZES = (24, 20, 16, 13, 10, 8, 6, 4)
SPECIAL_BLOCKS = 760  # Patterns in sprites larger than 16x16
FULL_SIZE = 2  # Its place in both lists
assert ROBOT_SIZES[FULL_SIZE] == 64 and RING_SIZES[FULL_SIZE] == 16
MIRRORED = 1  # ObjectFrame.mirror


def pose_key(n):
    """Unscaled sprites, as the player's shadow, look for pose 0: full size."""
    return (0 if n == FULL_SIZE else n + (n < FULL_SIZE)) << 20


def scale_bounds(sizes, full):
    """The inverse scales (8.8) at which the next smaller size takes over."""
    return [round(256*full/(a*b)**.5) for a, b in zip(sizes, sizes[1:])]


def mirror_of(image, others):
    """The frame that this one mirrors, but for a few retouched pixels."""
    flipped = image.transpose(Image.Transpose.FLIP_LEFT_RIGHT).tobytes()
    for n, other in others:
        if sum(a != b for a, b in zip(flipped, other.tobytes())) <= 64:
            return n
    return None


def special_poses(records, objects):
    """Split both ring strips at their four-tile animation offsets.
    The robot, rings and shadows share inverse scale matrices in OAM.
    Returns the poses and the pairs of robot poses that mirror each other."""
    art = bytearray(objects)
    poses, mirrors, robots = [], {}, []
    for record in records:
        key, off, _, anim, w, h, _ = record
        if anim == 890:
            arrow = pixels(record, objects)
            for n in range(1, 16):
                data = cells(arrow.rotate(-22.5*n))
                poses.append((key + (n << 20), len(art), len(data), -1, w, h, 0))
                art += objects[off:off+32] + data
            continue
        if anim not in (882, 883, 884, 891):
            continue
        if anim == 882 and w != 16:
            continue  # Unused small ring strips.
        sheet = pixels(record, objects)
        height = 16 if anim == 882 else h
        sizes, full = (ROBOT_SIZES, 64) if anim == 883 else (RING_SIZES, 16)
        if anim == 883:
            twin = mirror_of(sheet, robots)
            if twin is None:
                robots.append((key, sheet))
            else:
                mirrors.update({key + pose_key(n): twin + pose_key(n) for n in range(len(sizes))})
                continue
        for top in range(0, h, height):
            frame = sheet.crop((0, top, w, top+height))
            for n, size in enumerate(sizes):
                scaled = frame.resize((max(1, w*size//full), max(1, height*size//full)), Image.Resampling.NEAREST)
                data = cells(scaled)
                poses.append((key + top//4 + pose_key(n), len(art), len(data), -1, *scaled.size, 0))
                art += objects[off:off+32] + data
    return poses, bytes(art), mirrors


def add_mirrors(bank, mirrors):
    """Give each mirrored pose a directory entry on its twin's pieces."""
    frames, *counts = unpack_from('<4I', bank)
    entries = {e[0]: e for e in iter_unpack('<IHBBBBH', bank[16:16+frames*12])}
    for key, twin in mirrors.items():
        entries[key] = (key, *entries[twin][1:6], MIRRORED)
    directory = b''.join(pack('<IHBBBBH', *entries[key]) for key in sorted(entries))
    return pack('<4I', len(entries), *counts) + directory + bank[16+frames*12:]


SKY_ROWS, SKY_LINES = 13, 100


def special_zone(screens, floor, sky):
    """One zone's palette, KING floor map and characters, and its sky as a VDC
    map and characters. The sky ends in the middle of its last row."""
    w, h, depth, size = unpack_from('<4I', screens, floor*2048)
    assert (w, h, depth) == (128, 128, 8)
    data = screens[floor*2048:]
    palette, chars = bytearray(data[32:544]), data[544:544+32768+size]
    data = screens[sky*2048:]
    w, h, depth, size = unpack_from('<4I', data)
    assert (w, h, depth) == (32, 32, 4)
    entries = unpack_from('<1024H', data, 544)
    for line in {entry >> 12 for entry in entries}:
        palette[line*32:line*32+32] = data[32+line*32:64+line*32]
    palette[:2] = pack('<H', 0x0088)
    tiles, sky_map = {bytes(32): 0}, []
    for y in range(SKY_ROWS):
        # The first row of the GBA's map is above the picture.
        for entry in entries[(y+1)*32:(y+2)*32]:
            words = unpack_from('<16H', data, 544+2048+(entry & 4095)*32)
            tile = [0]*16
            for line in range(min(8, SKY_LINES - y*8)):
                for x in range(8):
                    value = words[line*2 + x//4] >> (12 - x%4*4) & 15
                    assert value, 'the floor would show through the sky'
                    for plane in range(4):
                        tile[line + plane//2*8] |= (value >> plane & 1) << (7 - x + plane%2*8)
            tile = pack('<16H', *tile)
            sky_map.append(entry & 0xf000 | tiles.setdefault(tile, len(tiles)))
    return (bytes(palette) + chars + pack(f'<{len(sky_map)}H', *sky_map) + b''.join(tiles),
            len(chars) - 32768, len(tiles))


def build():
    screens = Path('build/screens.bin').read_bytes()
    index = {int(i): int(s) for i, s in re.findall(
        r'\[(\d+)\] = { (\d+), \d+ }', Path('build/screens.h').read_text())}
    objects = Path('build/objects.bin').read_bytes()
    records = list(iter_unpack('<IIIHHHH', Path('build/objects.idx').read_bytes()))
    tm = tilemaps()

    def ids(pattern):
        found = [i for n, i in tm.items() if re.fullmatch(pattern, n) and i in index]
        assert found, pattern
        return found

    credits = ids(r'CREDITS_\d+') + ids('CREDITS_COPYRIGHT|CREDITS_PRESENTED_BY_SEGA')
    scenes = []
    for ch in range(CHARACTERS):
        scenes.append(({823, 815, 817, 816, 790, 907, 908, 785+ch}, ids('CUTSCENE_FINAL_ENDING_FALL_.*')))
    for ch in range(CHARACTERS):
        scenes.append(({765+ch, 91*ch, 771+ch, 776+ch, (804, 808, 806, 805, 807)[ch], 782, 783, 784, 770,
                        526, 517, 516, 524, 781, 457, 455, 460, 465, 462, 459, 809},
                       ids('CUTSCENE_FINAL_ENDING_LAND_.*')))
    scenes.append((set(range(818, 825)) | set(range(791, 800)), ids('CUTSCENE_POST_EXTRA_BOSS_BG')))
    scenes.append((set(), credits + ids('CREDITS_SA2_LOGO_(JP|EN)|STORYFRAME_.*_SEPIA')))
    scenes.append(({781, 829}, credits + ids('STORYFRAME_SONIC_(CATCHES|FINDS|PATS|LEAVES)_.*|STORYFRAME_CREAM_(HUGS|TAILS|CHEESE)_.*')))
    scenes.append(({1075, 810}, ids('COLLECT_ALL_.*|UNLOCKED_.*')))

    scaled, special_art, mirrors = special_poses(records, objects)
    special_first = len(scenes)
    special = Path('../../src/game/sa2/special_stage/data.c').read_text()
    poses = special.split('gUnknown_080DF2F8[] = {')[1].split('};')[0].split('SPRITE_ARRAY_END')
    for ch in range(5):
        player = set(map(int, re.findall(r'[{] (\d+),', poses[ch])))
        selected = player | set(range(882, 896)) | set(range(1066, 1072)) | {1119, 1121}
        scenes.append((selected, [139]))

    jump_keys = [r[0] for r in records if r[3] in LAND_JUMP]
    assert jump_keys == list(range(min(jump_keys), max(jump_keys)+1, 64))
    archive, directory, lookup = bytearray(), [], []
    for n, (selected, maps) in enumerate(scenes):
        art, entries = objects, [r for r in records if r[3] in selected]
        if n >= special_first:
            entries = [r for r in entries if r[3] not in (882, 883, 884, 891)]
            # The first patterns stay in VDC1. A robot that turns close by would
            # otherwise bring more at once than a field has time for. The
            # results' emeralds stand still and come last. add_mirrors() sorts
            # the directory.
            near = {r[0] for r in scaled if r[4] >= 64}
            entries = sorted(entries + scaled, key=lambda r: (r[0] not in near, 1066 <= r[3] < 1072, r[0]))
            selected = selected | {-1}
            art = special_art
        if 5 <= n < 10:
            anim = 776 + n-5
            poses, extra, lookup = jump_poses([r for r in entries if r[3] == anim], objects)
            entries = [r for r in entries if r[3] != anim]
            entries += [(r[0], r[1]+len(objects), *r[2:]) for r in poses]
            art = objects + extra
            selected = selected | {-1}
        bank, sizes = make_bank(selected, entries, art, SPECIAL_BLOCKS if n >= special_first else 256)
        if n >= special_first:
            bank = add_mirrors(bank, mirrors)
            bank += bytes(-len(bank) % 2048)
            sizes = (sizes[0] + len(mirrors)*12, *sizes[1:])
        # The special stages' characters stay in RAM. Eleven bits number them.
        assert sizes[0] <= 15360 and sizes[1] <= 32 and sizes[2] <= (2048 if n >= special_first else 1728), (n, sizes)
        backgrounds = [(i, background(screens, index[i])) for i in sorted(set(maps))]
        at = 4 + 8*len(backgrounds)
        table, body = pack('<I', len(backgrounds)), bytearray()
        for i, data in backgrounds:
            data += bytes(-len(data) % 4)
            table += pack('<2I', i, at+len(body))
            body += data
        record = bank + table + body
        record += bytes(-len(record) % 2048)
        assert len(record) <= WINDOW, (n, len(record))
        if n >= special_first:
            assert len(record) <= SPECIAL_FLOOR, (n, len(record))
        directory.append(f'    {{ {len(archive)//2048}, {len(record)}, {len(bank)} }},')
        archive += record
        print(f'scene {n:2d}: {len(record)//1024:3d} KiB, sprites desc={sizes[0]} pals={sizes[1]} pats={sizes[2]}, {len(backgrounds)} maps')

    zones = []
    for zone in range(1, 8):
        record, chars, tiles = special_zone(screens, index[tm[f'SPECIAL_STAGE_{zone}']], index[tm[f'SPECIAL_STAGE_{zone}_BG']])
        record += bytes(-len(record) % 2048)
        assert len(record) <= WINDOW - SPECIAL_FLOOR, (zone, len(record))
        zones.append((len(archive)//2048, len(record), chars, tiles))
        archive += record
        print(f'special stage {zone}: {len(record)//1024} KiB, {tiles} sky tiles')

    # Palettes the scenes write by hand.
    land = Path('../../src/game/sa2/cutscenes/final_ending_land.c').read_text()
    dusk = [int(v) for v in re.search(r'gUnknown_080E1AF4\[0x10\] = \{([^}]*)\}', land)[1].split(',') if v.strip()]
    extra = Path('../../src/game/sa2/cutscenes/extra_ending_fall.c').read_text()
    glow = re.search(r'gUnknown_080E15C8\[\]\[0x20\] = \{(.*?)\n\};', extra, re.S)[1]
    glow = [int(v) for v in re.findall(r'\d+', glow)]
    glow = [glow[i] | glow[i+1] << 8 for i in range(0, len(glow), 2)]
    assert len(dusk) == 16 and len(glow) % 16 == 0

    def rows(values):
        return ',\n'.join('    { ' + ', '.join(str(tetsu(v)) for v in values[i:i+16]) + ' }'
                          for i in range(0, len(values), 16))
    Path('build/scenes.bin').write_bytes(archive)
    Path('build/scenes.h').write_text(
        'static const struct { unsigned sector, bytes, sprites; } scenes[] = {\n' + '\n'.join(directory) + '\n};\n'
        f'enum {{ SCENE_SPECIAL = {special_first} }};\n'
        f'enum {{ SCENE_POSE_KEY = {POSE_KEY} }};\n'
        'static const struct { unsigned sector, bytes, chars, tiles; } special_zones[] = {\n'
        + ''.join(f'    {{ {", ".join(map(str, z))} }},\n' for z in zones) + '};\n'
        f'enum {{ POSE_FULL_SIZE = {FULL_SIZE} }};\n'
        f'enum {{ SPECIAL_SKY_ROWS = {SKY_ROWS}, SPECIAL_SKY_TILES = {max(z[3] for z in zones)} }};\n'
        'static const unsigned short robot_bounds[] = { ' + ', '.join(map(str, scale_bounds(ROBOT_SIZES, 64))) + ' };\n'
        'static const unsigned short ring_bounds[] = { ' + ', '.join(map(str, scale_bounds(RING_SIZES, 16))) + ' };\n'
        f'enum {{ JUMP_FIRST = {min(jump_keys)}, JUMP_LAST = {max(jump_keys)} }};\n'
        'static const unsigned char scene_jump_turns[] = { ' + ', '.join(map(str, lookup)) + ' };\n'
        'static const unsigned short scene_dusk[][16] = {\n' + rows(dusk) + '\n};\n'
        'static const unsigned short scene_glow[][16] = {\n' + rows(glow) + '\n};\n')


if __name__ == '__main__':
    build()
