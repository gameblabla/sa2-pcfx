"""Check the headless RAM capture against addresses from this build."""
import re
import sys
from pathlib import Path
from struct import unpack_from

replay = sys.argv[1:] == ['pad']
mode = sys.argv[1] if len(sys.argv) > 1 else 'test'
cycling = mode.startswith('act')
index = int(mode[3:]) if cycling else int(mode == 'swap')
level = index + index//3
zone = index//3 + 1 if index < 21 else 'final'
act = ('1', '2', 'boss')[index%3] if index < 21 else ('xx', 'ta53')[index-21]
ram = Path(f'build/{mode}.ram').read_bytes()
addresses = {}
for line in Path('build/sa2fx.map').read_text().splitlines():
    parts = line.split()
    if parts[-2:] == ["=", "."]:
        parts = parts[:-2]
    if parts and parts[-1] in ('_pcfxBgm', '_audio_music_song', '_gMPlayInfo_BGM', '_player_dir', '_overflow_tiles', '_slot_keys', '_gRefSpriteTables', '_gSpriteTables', '_gLoadedSaveGame',
                                '_gLastWrittenSaveGame', '_gSaveSectorDataBuffer', '_gFrameCount', '_gNumTasks', '_gTilemapsRef', '_gTilemaps', '_gCollisionTable', '_gRefCollision', '_gCurrentLevel', '_screen_bank', '_ring_count', '_gPlayerControls', '_gStageTime', '_gRingCount', '_gCamera', '_gPlayer', '_ring_offset', '_fields', '_errors', '_pad_count', '_pad_trace', '_player', '_level_start', '_graphics_start'):
        addresses[parts[-1]] = int(parts[0], 16)


def word(name):
    return unpack_from('<I', ram, addresses[name])[0]


print('fields', word('_fields'), 'KRAM errors', word('_errors'))
assert word('_fields') > 60 and word('_errors') == 0
if mode == 'test':
    assert word('_pcfxBgm') == word('_audio_music_song') == 13
    assert unpack_from('<I', ram, addresses['_gMPlayInfo_BGM'] + 4)[0] == 1
if cycling:
    print('level', ram[addresses['_gCurrentLevel']], 'stage ticks', word('_gStageTime'))
    # Zone 6 starts the background clock at 0x380 in zone_6.inc.c.
    elapsed = word('_gStageTime') - (0x380 if level in (20, 21) else 0)
    assert elapsed > 120
    assert word('_gFrameCount') >= elapsed - 1
    assert word('_gNumTasks') > 2
else:
    elapsed = word('_fields') - (unpack_from('<I', ram, addresses['_pad_trace'] + 4*28)[0] + 1 if level else 0)
    # fields increments before EngineMainLoop waits for the next field.
    assert abs(word('_gFrameCount') - elapsed) <= 1
    assert word('_gNumTasks') > 10
assert word('_gRefSpriteTables') == addresses['_gSpriteTables']
buffers = {word(name) for name in ('_gLoadedSaveGame', '_gLastWrittenSaveGame', '_gSaveSectorDataBuffer')}
assert len(buffers) == 3 and all(0 < ptr < addresses['_graphics_start'] for ptr in buffers), buffers

for bank in ("level", "graphics"):
    start = addresses[f"_{bank}_start"]
    data = Path(f"build/{bank}.bin").read_bytes()
    if bank == "level":
        entries = re.findall(r"\{ (\d+), (\d+) \}", Path("build/acts.h").read_text())
        assert len(entries) == 25
        end = 0
        for sector, size in entries:
            assert int(sector) * 2048 == end
            end += int(size)
        assert end == len(data)
        sector, size = map(int, entries[index])
        data = data[sector*2048:sector*2048+size]
    assert data and len(data) % 2048 == 0
    assert ram[start:start + len(data)] == data, bank

assert ram[addresses['_gCurrentLevel']] == level
# The actor directory remains in RAM after the act overwrites the transfer area.
sector, length = map(int, re.findall(r"{ (\d+), (\d+) }", Path("build/actors.h").read_text())[index])
actor = Path("build/actors.bin").read_bytes()[sector*2048:sector*2048+length]
frames, pieces, palettes, pattern_count = unpack_from("<4I", actor)
desc = 16 + frames*12 + pieces*4 + palettes*32
start = addresses["_screen_bank"] + 8192
assert ram[start:start+desc] == actor[:desc]
fixed_objects = 840 if pattern_count > 904 else pattern_count
overflow = actor[desc+128*fixed_objects:desc+128*pattern_count]
# Overflow patterns reside in KING page 0, outside a CPU RAM dump.
slots = unpack_from('<64H', ram, addresses['_slot_keys'])
assert all(k == 65535 or fixed_objects <= k < pattern_count for k in slots)
start = addresses["_player_dir"]
layout = Path("build/leaf.h").read_text().split(" player_layout[]")[1].split("{")[1]
size = int(layout.split(",")[0])*2048
assert ram[start:start+size] == Path("build/player.bin").read_bytes()[:size]
if mode == "swap":
    fixed = int(layout.split(",")[2]) * 128
    sectors_txt = Path("build/leaf.h").read_text().split(" player_sectors[]")[1].split("{")[1]
    sonic_bytes = int(sectors_txt.split(",")[0]) * 2048
    patterns = Path("build/player.bin").read_bytes()[size:sonic_bytes]
    state = Path("build/swap.state").read_bytes()
    assert overflow in state, "KING overflow patterns overwritten"
    assert actor[desc:desc+128*fixed_objects] in state, "VDC1 fixed patterns overwritten"
    assert patterns[:fixed] in state, "VDC0 player patterns overwritten"
    assert patterns[fixed:] in state, "KING player patterns overwritten"
assert word('_gTilemapsRef') == addresses['_gTilemaps']
assert word('_gRefCollision') == word('_level_start')
assert unpack_from('<I', ram, addresses['_gCollisionTable']+4*level)[0] == word('_level_start')
maps = list(unpack_from('<93I', ram, addresses['_gTilemaps']))
expected = [0]*93
expected[level*3:level*3+3] = unpack_from('<3I', ram, addresses['_level_start']+4)
assert maps == expected
if level:
    assert word('_gCollisionTable') == 0

match = re.search(r'\[113\] = { (\d+), (\d+) }', Path('build/screens.h').read_text())
sector, length = map(int, match.groups())
start = addresses['_screen_bank']
clouds = Path('build/screens.bin').read_bytes()[sector*2048:sector*2048+length]
assert ram[start:start+length] == clouds

if not level:
    assert word('_ring_count') == 291
for i, kind in enumerate(('interactables', 'enemies', 'itemboxes', 'rings')):
    start = unpack_from('<I', ram, addresses['_level_start'] + 16 + 4*i)[0]
    expected = Path(f'../../data/sa2/maps/zone_{zone}/act_{act}/entities/{kind}.bin').read_bytes()
    assert ram[start:start + len(expected)] == expected, kind

if replay:
    # Relative tick, held, pressed, released, camera x/y, pause. Sonic runs in to camera x 151.
    expected = [
        (-5, 4, 4, 0, 151, 547, 0),
        (-2, 0, 0, 4, 151, 547, 0),
        (0, 16, 16, 0, 155, 547, 0),
        (4, 17, 1, 0, 191, 547, 0),
        (28, 24, 8, 1, 743, 547, 1),
        (32, 32, 32, 24, 743, 547, 1),
        (36, 40, 8, 0, 739, 547, 0),
        (40, 128, 128, 40, 727, 551, 0),
        (44, 0, 0, 128, 727, 563, 0),
    ]
    assert word('_pad_count') == len(expected), word('_pad_count')
    # Buttons and pause must match. The fade before play still drops ticks, so
    # inputs can drift by a few ticks, which moves the camera up to 12 pixels.
    trace = [unpack_from('<7i', ram, addresses['_pad_trace'] + 28 * i) for i in range(len(expected))]
    for i, (actual, wanted) in enumerate(zip(trace, expected)):
        moved = [t[k] - first[k] for t, first in ((actual, trace[0]), (wanted, expected[0])) for k in (0, 4, 5)]
        assert actual[1:4] + actual[6:] == wanted[1:4] + wanted[6:], (i, actual, wanted)
        assert abs(moved[0] - moved[3]) <= 4, (i, actual, wanted)
        assert abs(moved[1] - moved[4]) <= 12 and abs(moved[2] - moved[5]) <= 4, (i, actual, wanted)
    print('All nine controller transitions matched')

if mode in ('test', 'act0'):
    from PIL import Image

    # Leaf Forest's far wall is green and blue. Tiles from another screen are not.
    wall = Image.open(f'build/{mode}.png').convert('RGB').crop((0, 24, 256, 128))
    assert sum(r > g + 20 and b > g + 20 for r, g, b in wall.get_flattened_data()) < 40

if mode == 'play':
    assert word('_pad_count') == 4
    trace = [unpack_from('<7I', ram, addresses['_pad_trace'] + 28*i) for i in range(4)]
    assert [t[1] for t in trace] == [16, 0, 1, 0]

x, y, vx, vy, grounded, left, ticks, count, cx, cy, rings = unpack_from('<11i', ram, addresses['_player'])
assert unpack_from('<3H', ram, addresses['_gPlayerControls']) == (1, 2, 256)
assert 0 <= word('_gStageTime') - ticks <= 1
# The dump can fall between a pickup and the next view of the stage.
assert 0 <= unpack_from('<H', ram, addresses['_gRingCount'])[0] - count <= 1
assert 0 < rings < addresses['_graphics_start']
if mode == 'swap':
    assert ticks > 60 and y > 700
if mode == 'play':
    print('player', x, y, 'rings', count)
    assert x > 300 and grounded and count > 0
    qx, qy = unpack_from('<ii', ram, addresses['_gPlayer'] + 8)
    assert (qx >> 8, qy >> 8) == (x, y)
    assert (cx, cy) == unpack_from('<ii', ram, addresses['_gCamera'])
    offsets = unpack_from(f"<{word('_ring_count')}H", ram, addresses['_ring_offset'])
    assert sum(ram[rings + offset] == 254 for offset in offsets) == count
if mode == 'jump':
    assert not grounded and vy < 0 and y < 655, (grounded, vy, y)

if mode in ('jump', 'play'):
    from PIL import Image

    # This part of the hillside crosses the right edge of the 64-cell BAT.
    # With endless scrolling off, only the distant blue scenery is visible.
    edge = max(144, 512 - cx)
    assert cx < 512 and edge <= 200, cx
    screen = Image.open(f'build/{mode}.png').convert('RGB')
    ground = screen.crop((edge, 176, 240, 224))
    assert sum(n for n, (r, g, b) in ground.getcolors(4608) if r > 100 and r > b + 60) > ground.width * 10
    # StageUI's top row includes white digits outlined in black.
    timer = screen.crop((98, 16, 156, 32)).getcolors(928)
    assert sum(n for n, rgb in timer if min(rgb) > 225) > 30
    assert sum(n for n, rgb in timer if max(rgb) < 40) > 60

if cycling and index == 2:
    # Verify warm-colored pixels from the Hammer Tank against the cool sky.
    from PIL import Image

    screen = Image.open(f'build/{mode}.png').convert('RGB').crop((40, 60, 256, 130))
    colors = screen.getcolors(65536)
    assert sum(n for n, (r, g, b) in colors if r > 155 and g < 130 and b < 100) > 200
