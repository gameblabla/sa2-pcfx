"""Pack the European object manifest in original animation command order."""
from functools import lru_cache
from pathlib import Path
import re
from struct import pack
import subprocess
from PIL import Image
from pack import color


@lru_cache(None)
def palette(rgb):
    return pack('<16H', *(color(' '.join(map(str, rgb[i:i+3]))) for i in range(0, 48, 3)))


def patterns(image):
    # Pad the right and bottom edges to complete 16x16 VDC pieces.
    w, h = (n+15 & ~15 for n in image.size)
    indexed = Image.frombytes('L', image.size, image.tobytes()).crop((0, 0, w, h))
    result = bytearray()
    for plane in range(4):
        bits = indexed.point([255 if v & (1 << plane) else 0 for v in range(256)], '1')
        for y in range(0, h, 16):
            for x in range(0, w, 16):
                # VDC bit 15 is leftmost. Store each 16-bit row little endian.
                rows = bits.crop((x, y, x+16, y+16)).tobytes()
                result += bytes(b for i in range(0,32,2) for b in (rows[i+1], rows[i]))
    # Interleave the planes per piece.
    stride = len(result)//4
    return b''.join(result[p*stride+i:p*stride+i+32] for i in range(0,stride,32) for p in range(4))


def manifest():
    source = '../../graphics/sa2/obj_tiles_4bpp.inc'
    text = Path(source).read_text()
    if '#' in text:  # The web builder supplies it already preprocessed.
        text = subprocess.check_output(['cpp', '-P', '-DEUROPE', source], text=True)
    for line in text.split('.if ENABLE_DECOMP_CREDITS')[0].splitlines():
        if line.strip():
            yield (Path('../..') / re.fullmatch(r'\.incbin "([^"]+)"', line)[1]).with_suffix('.png')


# These animations keep all their square frames in one tall PNG.
STRIPS = (707, 714, 727, 848, 853, 854, 882)


def frames():
    for path in manifest():
        with Image.open(path) as image:
            assert image.mode == 'P' and image.getextrema()[1] < 16
            w, h = image.size
            assert not (w%8 or h%8)
            anim = int(path.parent.name[5:9])
            step = w if anim in STRIPS else h
            assert not h%step
            for y in range(0, h, step):
                yield anim, image.crop((0, y, w, y+step))


def build():
    archive = bytearray()
    directory = []
    tile = 0
    previous = None
    for anim, image in frames():
        if anim != previous:
            archive += bytes(-len(archive) % 2048)
            previous = anim
        w, h = image.size
        data = patterns(image)
        directory.append(pack('<IIIHHHH', tile, len(archive), len(data), anim, w, h, 0))
        archive += palette(tuple(image.getpalette()[:48])) + data
        tile += w*h//64
    assert tile*32 == 0x579460 and len(directory) == 7515
    index = b''.join(directory)
    Path('build/objects.bin').write_bytes(archive + bytes(-len(archive)%2048))
    Path('build/objects.idx').write_bytes(index)
    print(len(directory), 'VDC frames in', len(archive), 'bytes')


if __name__ == '__main__':
    build()
