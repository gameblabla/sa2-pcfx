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


def encode_vdc_pieces(buf, w, h):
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
            if nonzero:
                result.append((bx, by, bytes(chunk)))
    return result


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
    # Includes base Sonic poses plus 16-angle offline rotated variants (7 stored
    # steps of 22.5 deg + hardware H/V flip symmetry) for WALK/GRIND/ICE_SLIDE.
    # No player pattern uploads from CD or runtime rotation happen during play.
    dictionary = {}
    pieces, frames = [], []
    rot_sources = []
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
            pieces.extend((dict_add_piece(dictionary, piece), (dx+128) | ((dy+128)<<8)))
        if anim in (9, 55, 75):
            rot_sources.append((key, offset, size, w, h))
    base_count = len(frames) // 2
    rot_dir = []
    ROT_STEPS = 7  # angles 22.5, 45, ..., 157.5; H/V flip covers full 360 deg (16 angles)
    for key, offset, size, w, h in rot_sources:
        buf = decode_vdc_frame(archive, offset, size, w, h)
        row_entries = [key]
        for step in range(1, ROT_STEPS + 1):
            frame_idx = len(frames) // 2
            row_entries.append(frame_idx)
            frames.extend((65534, len(pieces)))
            rotated = rotate_nearest(buf, w, h, step * 22.5)
            for bx, by, chunk in encode_vdc_pieces(rotated, w, h):
                dx, dy = bx - w // 2, by - h
                pieces.extend((dict_add_piece(dictionary, chunk), (dx+128) | ((dy+128)<<8)))
        rot_dir.extend(row_entries)
    frames.extend((65535, len(pieces)))
    bank = b''.join(dictionary)
    bank += bytes(-len(bank)%2048)
    fixed = 944
    slots = max((b-a)//2 for a, b in zip(frames[1::2], frames[3::2]))
    assert len(patterns)//64 + fixed + 2*slots <= 1020, (len(patterns)//64, fixed, slots)
    assert 0 < len(bank)-fixed*128 <= 512*1024, len(bank)-fixed*128
    directory = encode(f'<{len(frames)+len(pieces)+len(rot_dir)}H', *frames, *pieces, *rot_dir)
    directory += bytes(-len(directory)%2048)
    assert len(directory) <= 36*1024, len(directory)
    total_frames = len(frames)//2 - 1
    data['player_layout'] = [len(directory)//2048, total_frames, fixed, slots, base_count, len(rot_sources), ROT_STEPS]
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
