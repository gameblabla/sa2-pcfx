"""Check the headless RAM capture against addresses from this build."""
import re
import sys
from pathlib import Path
from struct import unpack_from

replay = sys.argv[1:] == ['pad']
mode = sys.argv[1] if len(sys.argv) > 1 else 'test'
level = int(mode == "swap")
ram = Path(f'build/{mode}.ram').read_bytes()
addresses = {}
for line in Path('build/sa2fx.map').read_text().splitlines():
    parts = line.split()
    if parts[-2:] == ["=", "."]:
        parts = parts[:-2]
    if parts and parts[-1] in ('_gRefSpriteTables', '_gSpriteTables', '_gLoadedSaveGame',
                                '_gLastWrittenSaveGame', '_gSaveSectorDataBuffer', '_gFrameCount', '_gNumTasks', '_gTilemapsRef', '_gTilemaps', '_gCollisionTable', '_gRefCollision', '_gCurrentLevel', '_screen_bank', '_ring_count', '_switch_count', '_fields', '_errors', '_pad_count', '_pad_trace', '_player', '_level_start', '_graphics_start'):
        addresses[parts[-1]] = int(parts[0], 16)


def word(name):
    return unpack_from('<I', ram, addresses[name])[0]


print('fields', word('_fields'), 'KRAM errors', word('_errors'))
assert word('_fields') > 60 and word('_errors') == 0
assert word('_gFrameCount') - word('_fields') in (0, 1)
assert word('_gNumTasks') >= 2
assert word('_gRefSpriteTables') == addresses['_gSpriteTables']
buffers = {word(name) for name in ('_gLoadedSaveGame', '_gLastWrittenSaveGame', '_gSaveSectorDataBuffer')}
assert len(buffers) == 3 and all(0 < ptr < addresses['_graphics_start'] for ptr in buffers), buffers

for bank in ("level", "graphics"):
    start = addresses[f"_{bank}_start"]
    data = Path(f"build/{bank}.bin").read_bytes()
    if bank == "level":
        entries = re.findall(r"\{ (\d+), (\d+) \}", Path("build/acts.h").read_text())
        assert len(entries) == 24
        end = 0
        for sector, size in entries:
            assert int(sector) * 2048 == end
            end += int(size)
        assert end == len(data)
        sector, size = map(int, entries[level])
        data = data[sector*2048:sector*2048+size]
    assert data and len(data) % 2048 == 0
    assert ram[start:start + len(data)] == data, bank

assert ram[addresses['_gCurrentLevel']] == level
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
    assert (word('_ring_count'), word('_switch_count')) == (291, 97)
for i, kind in enumerate(('interactables', 'enemies', 'itemboxes', 'rings')):
    start = unpack_from('<I', ram, addresses['_level_start'] + 16 + 4*i)[0]
    expected = Path(f'../../data/sa2/maps/zone_1/act_{level+1}/entities/{kind}.bin').read_bytes()
    assert ram[start:start + len(expected)] == expected, kind

if replay:
    # Relative tick, held, pressed, released, camera x/y, pause.
    expected = [
        (-4, 4, 4, 0, 0, 535, 0),
        (-2, 0, 0, 4, 0, 535, 0),
        (0, 16, 16, 0, 4, 535, 0),
        (4, 17, 1, 0, 40, 535, 0),
        (28, 24, 8, 1, 592, 535, 1),
        (32, 32, 32, 24, 592, 535, 1),
        (36, 40, 8, 0, 588, 535, 0),
        (40, 128, 128, 40, 576, 539, 0),
        (44, 0, 0, 128, 576, 551, 0),
    ]
    assert word('_pad_count') == len(expected), word('_pad_count')
    start = word('_pad_trace') + 4
    for i, wanted in enumerate(expected):
        tick, *state = unpack_from('<7I', ram, addresses['_pad_trace'] + 28 * i)
        actual = (tick - start, *state)
        assert actual == wanted, (i, actual, wanted)
    print('All nine controller transitions matched')

if mode == 'play':
    assert word('_pad_count') == 4
    trace = [unpack_from('<7I', ram, addresses['_pad_trace'] + 28*i) for i in range(4)]
    assert [t[1] for t in trace] == [16, 0, 1, 0]
    assert trace[3][5] < trace[2][5] - 80, trace
    x, feet, vx, vy, grounded, left, ticks, count = unpack_from('<8i', ram, addresses['_player'])
    print('player', x/256, feet/256, 'rings', count)
    assert (x//256, feet//256, vx, vy, grounded, count) == (768, 688, 0, 0, 1, 1)
