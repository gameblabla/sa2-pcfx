"""Exercise all seven special stages on the PCFX_TEST_SCENE disc."""
import argparse
import csv
import os
from pathlib import Path
import subprocess
from concurrent.futures import ThreadPoolExecutor
from tempfile import TemporaryDirectory

from saves import seed

from PIL import Image

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument('--bios', default=str(Path.home()/'.mednafen/pcfx.rom'))
parser.add_argument('--replay', type=Path)
args = parser.parse_args()
directory = args.replay or Path('build')
watch = {'_fields', '_errors', '_special_running', '_special_active', '_gCurrentLevel'}
addresses = {}
for line in (directory/'sa2fx.map').read_text().splitlines():
    parts = line.split()
    if parts and parts[-1] in watch:
        addresses[parts[-1]] = f'ram_0x{int(parts[0], 16):x}'
assert addresses.keys() == watch
words = [arg for address in addresses.values() for arg in ('--ram-word', address[4:])]


def check(zone, buttons):
    prefix = directory / (f'z{zone}' if buttons else 'zidle')
    trace = prefix.with_suffix('.csv')
    picture = prefix.with_suffix('.png')
    if not args.replay:
        commands = prefix.with_suffix('.txt')
        # The held buttons pick the zone. Drive and turn once play starts.
        commands.write_text(f'1690 {buttons}\n2100 NONE\n2300 UP\n2500 UP+RIGHT\n' if buttons else '')
        with TemporaryDirectory() as saves:
            subprocess.run(['pcfx-headless', '--bios-dir', args.bios, '--save-dir', seed(saves), '--pcfx',
                            '--no-fxbmp', '--auto-run', '--frames', '2650' if buttons else '4600',
                            '--commands', commands, '--screenshot', picture, '--ram-csv', trace,
                            *words, directory/'sa2fx.cue'], check=True, stdout=subprocess.DEVNULL,
                           stderr=subprocess.DEVNULL, env=dict(os.environ, PCFXEMU_KING_STRICT_AFFINE='1'))
    states, play = [], []
    with trace.open() as stream:
        for row in csv.DictReader(stream):
            def read(name):
                return int(row[addresses[name]])

            assert read('_errors') == 0
            state = (read('_special_active') & 1, read('_special_running') & 1)
            if not states or state != states[-1]:
                states.append(state)
            if state == (1, 1):
                play.append(read('_fields'))
    # The first second holds the fade in and task setup.
    fields = len(play) - 61
    missed = fields - (play[-1] - play[60])
    assert fields >= 400 and missed <= 1, (zone, fields, missed)
    result = f'{fields} fields, {missed} missed'
    if not buttons:
        assert states == [(0, 0), (1, 0), (1, 1), (1, 0), (0, 0)], states
        return f'Guard capture, results and return to act: {result}'
    assert states == [(0, 0), (1, 0), (1, 1)], states
    assert read('_gCurrentLevel') & 255 == zone*4
    screen = Image.open(picture).convert('RGB')
    for top, bottom in ((0, 100), (100, 200)):
        band = screen.crop((0, top, 256, bottom))
        assert len(band.getcolors(65536)) >= 8
    # Sky and floor reach every edge, and meet without a gap at the horizon.
    for edge in ((0, 0, 256, 1), (0, 239, 256, 240), (0, 0, 1, 240), (255, 0, 256, 240),
                 (0, 99, 24, 101)):
        # The outline of a ring may cross it.
        dark = sum(n for n, color in screen.crop(edge).getcolors() if max(color) <= 40)
        assert dark <= 6, (zone, edge, dark)
    return f'Zone {zone+1}: {result}'


with ThreadPoolExecutor(8) as pool:
    for line in pool.map(check, range(8), ('NONE', 'RIGHT', 'LEFT', 'LEFT+RIGHT', 'UP', 'UP+RIGHT', 'UP+LEFT', None)):
        print(line)
