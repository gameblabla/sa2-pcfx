"""Convert indexed GBA tile descriptors into KING BAT words."""
from pathlib import Path
from struct import iter_unpack
import sys
from PIL import Image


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


def sprites(data):
    patterns, palettes = [], []
    for anim, count in [(0, 1), (9, 8), (4, 4), (726, 4)]:
        for frame in range(count):
            path = Path('../../graphics/sa2/obj_tiles/4bpp') / f'anim_{anim:04}/f{frame:03}.png'
            image = Image.open(path)
            assert image.mode == 'P'
            if frame == 0 and anim in (0, 726):
                rgb = image.getpalette()
                palettes.extend(color(' '.join(map(str, rgb[i:i+3]))) for i in range(0, 48, 3))
            w, h = (16, 16) if anim == 726 else (32, 48)
            left = (image.width - w)//2
            image = image.crop((left, image.height-h, left+w, image.height))
            for y in range(0, h, 16):
                for x in range(0, w, 16):
                    for plane in range(4):
                        for row in range(16):
                            patterns.append(sum(((image.getpixel((x+i, y+row)) >> plane) & 1)
                                                << (15-i) for i in range(16)))
    data['actor_tiles'], data['actor_colors'] = patterns, palettes


def pack(root, output):
    fg, bg = root/'fg', root/'bg'
    data = {}
    meta = words(fg/'metatiles.tilemap2')
    sprites(data)
    data['descriptors'] = meta
    data['heights'] = list((fg/'height_map.coll').read_bytes())
    data['flags'] = words(fg/'flags.coll')
    triggers = []
    for line in (root.parent/'entities/interactables.csv').read_text().splitlines()[1:]:
        fields = line.split(',')
        if not fields[4].startswith('TOGGLE_PLAYER_LAYER__'):
            continue
        rx, ry, x, y = map(int, fields[:4])
        w, h = map(int, fields[7:9])
        x, y = rx*256+x*8, ry*256+y*8
        triggers.append((x, y, x+w*8, y+h*8, int(fields[4].endswith('BACKGROUND'))))
    data['triggers'] = [v for trigger in triggers for v in trigger]
    rings = []
    for line in (root.parent/'entities/rings.csv').read_text().splitlines()[1:]:
        rx, ry, x, y = map(int, line.split(','))
        rings.append((rx*256+x*8, ry*256+y*8))
    data['rings'] = [v for pair in sorted(rings) for v in pair]
    data['cells'], data['terrain'] = convert(fg/'tileset.png', meta, 4096)
    clouds = root.parents[3]/"tilemaps/stage_1_bg_0_copy"
    data["cloud_map"], data["cloud_tiles"] = convert(clouds/"tiles.png", words(clouds/"tilemap.tilemap2"), 2048)
    sky = words(bg/'tilemap.tilemap2')
    assert len(sky) == 960
    data['sky'], data['scenery'] = convert(bg/'tiles.png', sky, 2048)
    banks = {d >> 12 for d in sky}
    assert banks.isdisjoint(d >> 12 for d in meta)
    palettes = [(p/'palette.pal').read_text().splitlines()[3:] for p in (fg, bg)]
    data['colors'] = [color(palettes[i//16 in banks][i]) for i in range(256)]
    for name in ('front', 'back'):
        grid = words(fg/f'map_{name}.bin')
        assert len(grid) == 206*32 and max(grid)*144+144 <= len(meta)
        data[name] = grid
    with open(output, 'w') as stream:
        for name, values in data.items():
            print(f'static const unsigned short {name}[] = {{', file=stream)
            for i in range(0, len(values), 16):
                print(','.join(map(str, values[i:i+16])) + ',', file=stream)
            print('};', file=stream)


if __name__ == '__main__':
    pack(Path(sys.argv[1]), sys.argv[2])
