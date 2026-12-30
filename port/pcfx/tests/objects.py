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
sectors, count, fixed, slots = table('player_layout')
directory = [v for v, in iter_unpack('<H', bank[:sectors*2048])]
frames = directory[:2*(count+1)]
pieces = directory[2*(count+1):]
assert sectors <= 12 and frames[-1] <= len(pieces)
assert len(bank) == table('player_sectors')[0] * 2048
bank = bank[sectors*2048:]
assert (fixed+2*slots)*128 + len(table('actor_tiles')) * 2 <= 0xff00 * 2
assert len(bank)-fixed*128 <= 512*1024
body = [r for r in records if r[3] < 91]
assert frames[::2] == [r[0] for r in body] + [65535]
for i, (_, offset, size, _, w, h, _) in enumerate(body):
    assert frames[2*i+3]-frames[2*i+1] <= 2*slots
    out = bytearray(size)
    for j in range(frames[2*i+1], frames[2*i+3], 2):
        pattern, xy = pieces[j:j+2]
        x, y = (xy & 255)-128+w//2, (xy >> 8)-128+h
        assert x % 16 == y % 16 == 0
        start = (y//16*((w+15)//16) + x//16)*128
        out[start:start+128] = bank[pattern*128:pattern*128+128]
    assert out == archive[offset+32:offset+32+size]
print('Verified', len(body), 'resident player frames')
