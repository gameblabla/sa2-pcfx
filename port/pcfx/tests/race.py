"""Drive the title's Multiplayer entry, a win, rematch and return to title."""
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
from struct import unpack_from
import subprocess
import sys
from tempfile import TemporaryDirectory

from PIL import Image

emulator, bios, runner = sys.argv[1:]
runner = int(runner)
addresses = {}
for line in Path('build/sa2fx.map').read_text().splitlines():
    fields = line.split()
    if fields and fields[-1].startswith('_'):
        addresses[fields[-1]] = int(fields[0], 16)


def capture(frame):
    path = Path(f'build/race{frame}')
    with TemporaryDirectory() as saves:
        subprocess.run([emulator, '--bios-dir', bios, '--save-dir', saves, '--pcfx', '--auto-run',
                        '--frames', str(frame), '--commands', 'tests/race.txt',
                        '--screenshot', path.with_suffix('.png'), '--dump', 'ram', path.with_suffix('.ram'),
                        'build/sa2fx.cue'], check=True, stdout=subprocess.DEVNULL)
    ram = path.with_suffix('.ram').read_bytes()

    def word(symbol):
        return unpack_from('<I', ram, addresses[symbol])[0]

    assert word('_errors') == 0
    assert word('_PcfxLocal') == (frame != 4300)
    if frame == 4300:
        assert ram[addresses['_in_title']]
        return
    positions = [word('_player'), word('_opponent_view')]
    # Poses hang from the runner's origin by their own offset, so the soles
    # stay just below it: 14 pixels to the floor, plus a pose's overlap.
    for view in ('_player', '_opponent_view'):
        fields = unpack_from('<17i', ram, addresses[view])
        grounded, anchor_y = fields[4], fields[16]
        assert grounded and 12 <= anchor_y <= 22, (frame, view, grounded, anchor_y)
    assert positions[1 - runner] == 96
    assert word('_race_result') == (1 << runner if frame == 3400 else 0)
    if frame == 3800:
        assert positions == [96, 96]
    else:
        assert positions[runner] > (2700 if frame == 3400 else 350), (frame, positions)
    image = Image.open(path.with_suffix('.png')).convert('RGB')
    for y in (16, 128):
        label = list(image.crop((40, y, 100, y+16)).get_flattened_data())
        assert sum(min(rgb) > 200 for rgb in label) > 15, (frame, y)
    if frame == 2980:
        # The stationary runner still has the start gate in its viewport.
        def gate(id):
            y = 120 * id
            return list(image.crop((112, y+30, 120, y+70)).get_flattened_data())
        assert gate(0) != gate(1)
        assert sum(r > 210 and g < 100 and b < 80 for r, g, b in gate(1-runner)) > 5


with ThreadPoolExecutor(max_workers=4) as pool:
    list(pool.map(capture, [2980, 3400, 3800, 4300]))
print(f'Local race passed for P{runner + 1}')
