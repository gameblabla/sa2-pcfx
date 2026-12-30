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
