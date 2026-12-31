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


def special_poses(records, objects):
    """Split both ring strips at their four-tile animation offsets.
    The robot, rings and shadows share inverse scale matrices in OAM.
    Rings also come 1.5 times as large for the floor below the GBA's picture."""
    art = bytearray(objects)
    poses = []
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
        for top in range(0, h, height):
            frame = sheet.crop((0, top, w, top+height))
            for n, quarter in enumerate((4, 3, 2, 1) if anim == 891 else (4, 3, 2, 1, 6)):
                scaled = frame.resize((w*quarter//4, height*quarter//4), Image.Resampling.NEAREST)
                data = cells(scaled)
                poses.append((key + top//4 + (n << 20), len(art), len(data), -1, *scaled.size, 0))
                art += objects[off:off+32] + data
    return poses, bytes(art)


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

    scaled, special_art = special_poses(records, objects)
    special_first = len(scenes)
    special = Path('../../src/game/sa2/special_stage/data.c').read_text()
    poses = special.split('gUnknown_080DF2F8[] = {')[1].split('};')[0].split('SPRITE_ARRAY_END')
    for ch in range(5):
        player = set(map(int, re.findall(r'[{] (\d+),', poses[ch])))
        selected = player | set(range(882, 896)) | set(range(1066, 1072)) | {1119, 1121}
        scenes.append((selected, [139] + ids('SPECIAL_STAGE_._BG')))

    jump_keys = [r[0] for r in records if r[3] in LAND_JUMP]
    assert jump_keys == list(range(min(jump_keys), max(jump_keys)+1, 64))
    archive, directory, lookup = bytearray(), [], []
    for n, (selected, maps) in enumerate(scenes):
        art, entries = objects, [r for r in records if r[3] in selected]
        if n >= special_first:
            entries = [r for r in entries if r[3] not in (882, 883, 884, 891)]
            entries = sorted(entries + scaled)
            selected = selected | {-1}
            art = special_art
        if 5 <= n < 10:
            anim = 776 + n-5
            poses, extra, lookup = jump_poses([r for r in entries if r[3] == anim], objects)
            entries = [r for r in entries if r[3] != anim]
            entries += [(r[0], r[1]+len(objects), *r[2:]) for r in poses]
            art = objects + extra
            selected = selected | {-1}
        bank, sizes = make_bank(selected, entries, art)
        assert sizes[0] <= 16384 and sizes[1] <= 32 and sizes[2] <= 1728, (n, sizes)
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
            assert len(record) <= 0x48000
        directory.append(f'    {{ {len(archive)//2048}, {len(record)}, {len(bank)} }},')
        archive += record
        print(f'scene {n:2d}: {len(record)//1024:3d} KiB, sprites desc={sizes[0]} pals={sizes[1]} pats={sizes[2]}, {len(backgrounds)} maps')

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
        f'enum {{ JUMP_FIRST = {min(jump_keys)}, JUMP_LAST = {max(jump_keys)} }};\n'
        'static const unsigned char scene_jump_turns[] = { ' + ', '.join(map(str, lookup)) + ' };\n'
        'static const unsigned short scene_dusk[][16] = {\n' + rows(dusk) + '\n};\n'
        'static const unsigned short scene_glow[][16] = {\n' + rows(glow) + '\n};\n')


if __name__ == '__main__':
    build()
