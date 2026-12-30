"""Compare each KING pattern used by the grids with the original PNG pixels."""
from pathlib import Path
import re
from struct import unpack_from
from PIL import Image

archive = Path('build/level.bin').read_bytes()
index = Path('build/acts.h').read_text()
base = int(re.search(r'ACT_BASE (\d+)', index)[1])
records = re.findall(r'{ (\d+), (\d+) }, /\* (\w+) \*/', index)
assert len(records) == 24
checked = 0
for sector, length, name in records:
    root = Path('../../data/sa2/maps') / name.replace('_act_', '/act_') / 'tilemaps/fg'
    start = int(sector) * 2048
    data = archive[start:start+int(length)]
    address, size = unpack_from('<II', data, 32)
    if name == 'zone_final_act_unused':
        assert address == size == 0
        continue
    lookup = unpack_from('<4096H', data, address-base)
    patterns = address-base+8192
    assert patterns+size <= len(data)
    image = Image.open(root / 'tileset.png').convert('L')
    meta = (root / 'metatiles.tilemap2').read_bytes()
    used = set()
    for layer in ('front', 'back'):
        grid = (root / f'map_{layer}.bin').read_bytes()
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
    checked += len(used)
print(f'Validated {checked} foreground patterns across {len(records)-1} records')
