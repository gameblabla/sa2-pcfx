"""Decode the VDC words independently and compare every source pixel."""
from pathlib import Path
from struct import iter_unpack
import sys
from PIL import Image, ImageChops
sys.path.insert(0, 'tools')
from objects import manifest

archive = Path('build/objects.bin').read_bytes()
records = list(iter_unpack('<IIIHHHH', Path('build/objects.idx').read_bytes()))
tile = end = 0
prev = None
for path, (first, offset, size, anim, w, h, _) in zip(manifest(), records, strict=True):
    assert first == tile and anim == int(path.parent.name[5:9])
    if anim != prev:
        end += -end%2048
        prev = anim
    assert offset == end and size == ((w+15)//16)*((h+15)//16)*128
    tile += w*h//64
    end = offset+32+size
    frame = archive[offset+32:end]
    out = Image.new('L', (w, h))
    for j in range(0, size, 128):
        chunk = frame[j:j+128]
        if not any(chunk):
            continue
        piece = Image.new('L', (16,16))
        for p in range(4):
            rows = chunk[p*32:p*32+32]
            bits = Image.frombytes('1', (16,16), b''.join(bytes((b,a)) for a,b in iter_unpack('BB', rows)))
            piece = ImageChops.add(piece, bits.convert('L').point([0]*255+[1<<p]))
        cols = (w+15)//16
        out.paste(piece, (j//128%cols*16, j//128//cols*16))
    with Image.open(path) as source:
        assert out.tobytes() == source.tobytes(), path
assert tile*32 == 0x579460 and len(records) == 7431
print('Verified all 7431 VDC object frames')

# Reassemble each resident body pose from the dictionary and its draw list.
header = Path('build/leaf.h').read_text()
def table(name):
    body = header.split(f' {name}[]', 1)[1].split('{', 1)[1].split('}', 1)[0]
    return [int(v) for v in body.split(',') if v.strip()]

bank = Path('build/player.bin').read_bytes()
sectors, count, fixed, slots, base_count, rot_count, rot_steps = table('player_layout')
directory = [v for v, in iter_unpack('<H', bank[:sectors*2048])]
frames = directory[:2*(count+1)]
piece_end = frames[-1]
pieces = directory[2*(count+1):2*(count+1)+piece_end]
rot_dir = directory[2*(count+1)+piece_end:2*(count+1)+piece_end+rot_count*(1+rot_steps)]
assert sectors <= 18 and piece_end <= len(pieces)
assert count == base_count + rot_count * rot_steps
assert len(bank) == table('player_sectors')[0] * 2048
bank = bank[sectors*2048:]
assert (fixed+2*slots)*128 + len(table('actor_tiles')) * 2 <= 0xff00 * 2
assert len(bank)-fixed*128 <= 512*1024

REVERSE = bytes(int(f'{v:08b}'[::-1], 2) for v in range(256))
def unflip_piece(tile, flags):
    if flags & 0x2000:
        m = bytearray(tile.translate(REVERSE))
        m[::2], m[1::2] = m[1::2], m[::2]
        tile = bytes(m)
    if flags & 0x4000:
        out = bytearray(128)
        for p in range(4):
            b = p * 32
            for r in range(16):
                sr = 15 - r
                out[b + r*2] = tile[b + sr*2]
                out[b + r*2 + 1] = tile[b + sr*2 + 1]
        tile = bytes(out)
    return tile

body = [r for r in records if r[3] < 91]
assert len(body) == base_count
assert frames[:2*base_count:2] == [r[0] for r in body]
assert frames[-2] == 65535
for i, (_, offset, size, _, w, h, _) in enumerate(body):
    assert frames[2*i+3]-frames[2*i+1] <= 2*slots
    out = bytearray(size)
    for j in range(frames[2*i+1], frames[2*i+3], 2):
        raw, xy = pieces[j:j+2]
        pattern = raw & 0x1fff
        x, y = (xy & 255)-128+w//2, (xy >> 8)-128+h
        assert x % 16 == y % 16 == 0
        start = (y//16*((w+15)//16) + x//16)*128
        out[start:start+128] = unflip_piece(bank[pattern*128:pattern*128+128], raw)
    assert out == archive[offset+32:offset+32+size]

# Verify rotated lookup directory bounds and frame indices.
stride = 1 + rot_steps
rot_keys = [r[0] for r in body if r[3] in (9, 55, 75)] if False else [r[0] for r in records if r[3] in (9, 55, 75)]
assert rot_count == len(rot_keys)
for i in range(rot_count):
    row = rot_dir[i*stride:(i+1)*stride]
    assert row[0] == rot_keys[i]
    for fidx in row[1:]:
        assert base_count <= fidx < count
        assert frames[2*fidx+3]-frames[2*fidx+1] <= 2*slots
        for j in range(frames[2*fidx+1], frames[2*fidx+3], 2):
            assert (pieces[j] & 0x1fff)*128 < len(bank)
print('Verified', len(body), 'resident player frames +', rot_count * rot_steps, 'rotated frames')
