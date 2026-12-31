"""Compare each KING pattern used by the grids with the original PNG pixels."""
from pathlib import Path
import re
import sys
sys.path.insert(0, "tools")
from pack import convert, words, color
from scenery import extend_sky
from struct import unpack_from
from PIL import Image

archive = Path('build/level.bin').read_bytes()
index = Path('build/acts.h').read_text()
base = int(re.search(r'ACT_BASE (\d+)', index)[1])
records = re.findall(r'{ (\d+), (\d+) }, /\* (\w+) \*/', index)
assert len(records) == 25
checked = animated = 0
for sector, length, name in records:
    root = Path('../../data/sa2/maps') / name.replace('_act_', '/act_') / 'tilemaps/fg'
    start = int(sector) * 2048
    data = archive[start:start+int(length)]
    address, size = unpack_from('<II', data, 32)
    if name == 'zone_final_act_unused':
        assert address == size == 0
        continue
    lookup = unpack_from('<4096H', data, address-base)
    covers = [v >> 15 for v in lookup]
    lookup = [v & 4095 for v in lookup]
    patterns = address-base+8192
    assert patterns+size <= len(data)
    if name == 'ring_hunt':
        # The Single Pak program holds this map. It has the first act's palette.
        root = Path('../../data/sa2/maps/zone_1/act_1/tilemaps/fg')
        pak = Path('../../multi_boot/collect_rings_assets')
        blob = (pak / 'tilemaps.bin').read_bytes()
        meta, grids = blob[0xc08:0x3c68], [blob[at:at+20*12*2] for at in (0x3c68, 0x3e48)]
        tiles = (pak / 'maps/stage_tiles.4bpp').read_bytes()
        image = Image.frombytes('L', (8, len(tiles)//4),
                                bytes(255 - 17*v for b in tiles for v in (b & 15, b >> 4)))
    else:
        image = Image.open(root / 'tileset.png').convert('L')
        meta = (root / 'metatiles.tilemap2').read_bytes()
        grids = [(root / f'map_{layer}.bin').read_bytes() for layer in ('front', 'back')]
    used = set()
    for grid in grids:
        for cell in set(unpack_from(f'<{len(grid)//2}H', grid)):
            used.update(d & 4095 for d in unpack_from('<144H', meta, cell*288))
    for key in used:
        offset = lookup[key]*32
        assert offset < size
        rows = unpack_from('<16H', data, patterns+offset)
        actual = [v >> shift & 15 for v in rows for shift in (12, 8, 4, 0)]
        top = (key & 1023)*8
        tile = image.crop((0, top, 8, top+8))
        if key & 1024:
            tile = tile.transpose(Image.Transpose.FLIP_LEFT_RIGHT)
        if key & 2048:
            tile = tile.transpose(Image.Transpose.FLIP_TOP_BOTTOM)
        assert actual == [15-v//17 for v in tile.tobytes()], (name, key)
        moves = name != 'ring_hunt' and (root / 'tileset_anim.png').exists() and (key & 1023)*8 < Image.open(root / 'tileset_anim.png').width
        assert covers[key] == (any(actual) or moves), (name, key)
    checked += len(used)
    scene = patterns + size
    length = unpack_from('<I', data, scene)[0]
    palette = (root / 'palette.pal').read_text().splitlines()[3:]
    # The final acts have their own background. Zones share the one of act 1.
    bg = root.parent / 'bg' if name.startswith('zone_final') else root.parents[2] / 'act_1/tilemaps/bg'
    source = words(bg / 'tilemap.tilemap2')
    if name == 'zone_final_act_ta53':
        # One planet: the rows added below it hold nothing but stars.
        picture, source = source, extend_sky(source)
        assert len(picture) == 20*32 and len(source) == 30*32 and list(source[:640]) == list(picture)
        stars = {d & 1023 for d in picture[12*32:]}
        assert {d & 1023 for d in source[640:]} <= stars
    entries, pixels = convert(bg / 'tiles.png', source, 2048)
    bat = [entries[(i//64*32+i%32) % len(entries)] for i in range(4096)]
    sky = (bg / 'palette.pal').read_text().splitlines()[3:]
    for bank in {d >> 12 for d in source}:
        palette[16*bank:16*bank+16] = sky[16*bank:16*bank+16]
    assert unpack_from('<256H', data, scene+4) == tuple(map(color, palette)), name
    assert unpack_from('<4096H', data, scene+516) == tuple(bat), name
    assert length == len(pixels)*2, name
    assert unpack_from(f'<{len(pixels)}H', data, scene+8708) == tuple(pixels), name
    pos = scene + 8708 + length
    first, stride, count, delay = unpack_from('<4H', data, pos)
    path = root / 'tileset_anim.png'
    if name == 'ring_hunt' or not path.exists():
        assert not count
        continue
    frames = Image.open(path)
    moving = {key for key in used if (key & 1023)*8 < frames.width}
    if not moving:
        continue
    assert delay == 5 and count == 1 + frames.height//8
    for key in moving:
        offset = (lookup[key]-first)*32
        assert 0 <= offset < stride
        x = (key & 1023)*8
        for i in range(count-1):
            tile = frames.crop((x, i*8, x+8, i*8+8))
            if key & 1024:
                tile = tile.transpose(Image.Transpose.FLIP_LEFT_RIGHT)
            if key & 2048:
                tile = tile.transpose(Image.Transpose.FLIP_TOP_BOTTOM)
            rows = unpack_from('<16H', data, pos+8+i*stride+offset)
            actual = [v >> shift & 15 for v in rows for shift in (12, 8, 4, 0)]
            expected = list(tile.tobytes()) if tile.mode == 'P' else [15-v//17 for v in tile.tobytes()]
            assert actual == expected, (name, key, i)
            animated += 1
assert animated
print(f'Validated {animated} additional animated patterns')
print(f'Validated {checked} foreground patterns across {len(records)-1} records')
