"""Decode the VDC words independently and compare every source pixel."""
from pathlib import Path
from struct import iter_unpack
import sys
from PIL import Image, ImageChops
sys.path.insert(0, 'tools')
from objects import frames as source_frames
from tiling import pixels
import numpy as np

archive = Path('build/objects.bin').read_bytes()
records = list(iter_unpack('<IIIHHHH', Path('build/objects.idx').read_bytes()))
tile = end = 0
prev = None
for (number, source), (first, offset, size, anim, w, h, _) in zip(source_frames(), records, strict=True):
    assert first == tile and anim == number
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
    assert out.tobytes() == source.tobytes(), (anim, first)
assert tile*32 == 0x579460 and len(records) == 7515
print('Verified all 7515 VDC object frames')

# Reassemble each resident body pose from the dictionary and its draw list.
header = Path('build/leaf.h').read_text()
def table(name):
    body = header.split(f' {name}[]', 1)[1].split('{', 1)[1].split('}', 1)[0]
    return [int(v) for v in body.split(',') if v.strip()]

all_player_bin = Path('build/player.bin').read_bytes()
ptable = table('player_table')
assert len(ptable) == 5 * 13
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

def assemble(size, w, h, first, last):
    """Draw a pose the way the VDC does and return its pixels."""
    rows, cols = (h+15)//16*16, (w+15)//16*16
    out = np.zeros((rows + 32, cols + 32), np.uint8)
    for j in range(first, last, 2):
        raw, xy = pieces[j:j+2]
        pattern = raw & 0x1fff
        x, y = (xy & 255)-128+w//2, (xy >> 8)-128+h
        assert 0 <= x < w and 0 <= y < h
        part = pixels(bytes(unflip_piece(bank[pattern*128:pattern*128+128], raw)), 16, 16)
        area = out[y:y+16, x:x+16]
        assert not (area.astype(bool) & part.astype(bool) & (area != part)).any()
        np.maximum(area, part, out=area)
    assert not out[rows:].any() and not out[:, cols:].any()
    return out[:rows, :cols]

char_specs = [
    ('sonic', 0, 91, (9, 55, 75), None),
    ('cream', 91, 182, (100, 146, 166), (455, 471)),
    ('tails', 182, 273, (191, 237, 257), None),
    ('knuckles', 273, 364, (282, 328, 348), None),
    ('amy', 364, 455, (373, 419, 439), None),
]
for idx, (cname, alo, ahi, ranms, crange) in enumerate(char_specs):
    (start_sec, total_sec, sectors, count, fixed, slots, base_count,
     rot_count, rot_steps, key_base, comp_key_base, comp_first, comp_count) = ptable[idx*13:(idx+1)*13]
    bank = all_player_bin[start_sec*2048:(start_sec+total_sec)*2048]
    assert len(bank) == total_sec * 2048
    directory = [v for v, in iter_unpack('<H', bank[:sectors*2048])]
    frames = directory[:2*(count+1)]
    piece_end = frames[-1]
    pieces = directory[2*(count+1):2*(count+1)+piece_end]
    rot_dir = directory[2*(count+1)+piece_end:2*(count+1)+piece_end+rot_count*(1+rot_steps)]
    assert sectors <= 20 and piece_end <= len(pieces)
    assert count == base_count + rot_count * rot_steps + comp_count
    bank = bank[sectors*2048:]
    assert (fixed+2*slots)*128 + len(table('actor_tiles')) * 2 <= 0xff00 * 2
    assert len(bank)-fixed*128 <= 512*1024
    body = [r for r in records if alo <= r[3] < ahi]
    assert len(body) == base_count
    assert frames[:2*base_count:2] == [r[0] - key_base for r in body]
    assert frames[-2] == 65535
    for i, (_, offset, size, _, w, h, _) in enumerate(body):
        assert w % 8 == h % 8 == 0 and 0 < w < 512 and 0 < h < 512  # Extended OAM pose word
        assert frames[2*i+3]-frames[2*i+1] <= 2*slots
        shown = assemble(size, w, h, frames[2*i+1], frames[2*i+3])
        assert (shown == pixels(archive[offset+32:offset+32+size], w, h)).all(), cname
    stride = 1 + rot_steps
    rot_keys = [r[0] - key_base for r in body if r[3] in ranms]
    # The last eight spin frames are separate ears/tails rotating around the ball.
    if cname in ('cream', 'tails'):
        limbs = [r[0] - key_base for r in body if r[3] == alo + 4][4:]
        assert len(limbs) == 8
        rot_keys = limbs + rot_keys
    assert rot_count == len(rot_keys)
    for i in range(rot_count):
        row = rot_dir[i*stride:(i+1)*stride]
        assert row[0] == rot_keys[i]
        for fidx in row[1:]:
            assert base_count <= fidx < comp_first
            assert frames[2*fidx+3]-frames[2*fidx+1] <= 2*slots
            for j in range(frames[2*fidx+1], frames[2*fidx+3], 2):
                assert (pieces[j] & 0x1fff)*128 < len(bank)
    if crange is not None:
        comp = [r for r in records if crange[0] <= r[3] < crange[1]]
        assert len(comp) == comp_count
        assert [frames[2*(comp_first+i)] for i in range(comp_count)] == [r[0] - comp_key_base for r in comp]
        for i, (_, offset, size, _, w, h, _) in enumerate(comp):
            fi = comp_first + i
            shown = assemble(size, w, h, frames[2*fi+1], frames[2*fi+3])
            assert (shown == pixels(archive[offset+32:offset+32+size], w, h)).all(), 'cheese'
    print(f'Verified {cname}: {len(body)} base + {rot_count*rot_steps} rot + {comp_count} comp frames')
