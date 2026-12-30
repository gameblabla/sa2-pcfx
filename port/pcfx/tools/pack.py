"""Convert indexed GBA tile descriptors into KING BAT words."""
from pathlib import Path
from struct import iter_unpack, pack as encode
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
    # Build the active set from the same native records as the disc archive.
    archive = Path('build/objects.bin').read_bytes()
    records = list(iter_unpack('<IIIHHHH', Path('build/objects.idx').read_bytes()))
    patterns, palettes = [], []
    for anim in (0, 726):
        frames = [r for r in records if r[3] == anim]
        offset = frames[0][1]
        palettes.extend(v for v, in iter_unpack('<H', archive[offset:offset+32]))
        if anim == 726:
            for _, offset, size, *_ in frames[:4]:
                assert size == 128
                patterns.extend(v for v, in iter_unpack('<H', archive[offset+32:offset+160]))
    # StageUI uses ASCII digits and colon, life icons, the ring container,
    # its animated ring and the special ring. Keep keys in tile order.
    hud = []
    banks = {}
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
    assert len(palettes) <= 256 and len(patterns)+0x2000 <= 0xff00
    data['hud_frames'] = hud
    data['actor_tiles'], data['actor_colors'] = patterns, palettes
    # Load a sector-aligned dictionary through the vacant act window at boot.
    # No player pattern uploads or disc reads are needed during play.
    dictionary = {}
    pieces, frames = [], []
    for key, offset, size, anim, w, h, _ in records:
        if anim >= 91:
            break
        assert key < 65535
        frames.extend((key, len(pieces)))
        for i in range(size//128):
            start = offset+32+i*128
            piece = archive[start:start+128]
            if not any(piece):
                continue
            row, col = divmod(i, (w+15)//16)
            dx, dy = col*16-w//2, row*16-h
            pieces.extend((dictionary.setdefault(piece, len(dictionary)), (dx+128) | ((dy+128)<<8)))
    frames.extend((65535, len(pieces)))
    bank = b''.join(dictionary)
    bank += bytes(-len(bank)%2048)
    fixed = 896
    slots = max((b-a)//2 for a, b in zip(frames[1::2], frames[3::2]))
    assert len(patterns)//64 + fixed + 2*slots <= 1020
    assert 0 < len(bank)-fixed*128 <= 512*1024
    directory = encode(f'<{len(frames)+len(pieces)}H', *frames, *pieces)
    directory += bytes(-len(directory)%2048)
    assert len(directory) <= 24576
    data['player_layout'] = [len(directory)//2048, len(frames)//2-1, fixed, slots]
    bank = directory + bank
    data['player_sectors'] = [len(bank)//2048]
    Path('build/player.bin').write_bytes(bank)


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
        for name, values in data.items():
            if name in ('terrain', 'terrain_lookup'):
                print('#ifndef PCFX_DISC', file=stream)
            print(f'static const unsigned short {name}[] __attribute__((section(".act_graphics"))) = {{', file=stream)
            for i in range(0, len(values), 16):
                print(','.join(map(str, values[i:i+16])) + ',', file=stream)
            print('};', file=stream)
            if name in ('terrain', 'terrain_lookup'):
                print('#endif', file=stream)


if __name__ == '__main__':
    pack(Path(sys.argv[1]), sys.argv[2])
