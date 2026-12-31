"""Check that busy acts keep 60 fps, or that act changes keep sprite colors.

Without options this runs and jumps through Act 1 on the normal disc, then
runs through the Leaf Forest boss and Hot Crater, whose title cards must show.
It counts the pictures that reached the screen, not the game's ticks.
With --drops it plays every boss on a PCFX_TEST_STATS disc and fails when a
sprite, other than a ring, found no room on either chip.
With --colors it follows an act clear on a PCFX_TEST_CAMPAIGN disc.
"""
import argparse
from concurrent.futures import ThreadPoolExecutor
import csv
from pathlib import Path
from struct import unpack_from
import subprocess
from tempfile import TemporaryDirectory

from saves import seed

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument('--bios', default=str(Path.home()/'.mednafen/pcfx.rom'))
parser.add_argument('--colors', action='store_true')
parser.add_argument('--drops', action='store_true')
args = parser.parse_args()
symbols = {}
for line in Path('build/sa2fx.map').read_text().splitlines():
    parts = line.split()
    if parts and parts[-1].startswith('_'):
        symbols[parts[-1]] = int(parts[0], 16)


def emulate(frames, commands, *options):
    with TemporaryDirectory() as saves:
        seed(saves)
        path = Path(saves)/'commands.txt'
        path.write_text(commands)
        subprocess.run(['pcfx-headless', '--bios-dir', args.bios, '--save-dir', saves, '--pcfx', '--no-fxbmp', '--auto-run',
                        '--frames', str(frames), '--commands', path, *options, 'build/sa2fx.cue'],
                       check=True, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)


story = Path('tests/story.txt').read_text().rstrip() + '\n'
if args.colors:
    # Act 2 shares its sprite bank with Act 1, which ended in a fade.
    with TemporaryDirectory() as directory:
        ram, state = Path(directory)/'ram', Path(directory)/'state'
        emulate(3790, story, '--dump', 'ram', ram, '--state-out', state)
        ram, state = ram.read_bytes(), state.read_bytes()
    assert unpack_from('<I', ram, symbols['_resident_act'])[0] == 1
    assert not unpack_from('<I', ram, symbols['_stage_fade'])[0]
    chip = unpack_from('<512H', state, state.index(b'palette_table') + 17)
    wanted = unpack_from('<256H', ram, symbols['_sprite_pal'])
    bound = ram[symbols['_active_palettes']:]
    used = [p for p in range(16) if p < 10 or bound[p - 10] != 255]
    assert len(used) > 10
    for p in used:
        assert chip[256 + p*16:272 + p*16] == wanted[p*16:p*16 + 16], f'sprite palette {p}'
    print(f'{len(used)} sprite palettes intact after an act change')
else:
    def menu(act):
        # Course select, SELECT held for every act, then DOWN once per act.
        steps = [line for line in story.splitlines() if int(line.split()[0]) < 2820]
        steps += ['2820 SELECT', '2830 NONE', '2850 START', '2860 NONE']
        for i in range(act):
            steps += [f'{2880 + 300*i} DOWN', f'{2915 + 300*i} NONE']
        return '\n'.join(steps + [f'{2820 + 300*act} START', f'{2850 + 300*act} NONE']) + '\n'

    def dropped(run):
        name, act = run
        # Bosses past the middle of the list are nearer going UP.
        steps, way = (act, 'DOWN') if act <= 11 else (23 - act, 'UP')
        start = 3610 + 300*steps
        lines = menu(steps).replace('DOWN', way).splitlines()
        moves = ('RIGHT', 50), ('RIGHT+A', 16), ('RIGHT', 14), ('RIGHT+A', 10), ('RIGHT', 30), ('LEFT+A', 12), ('LEFT', 22)
        at = start
        while at < start + 1000:
            for buttons, length in moves:
                lines.append(f'{at} {buttons}')
                at += length
        with TemporaryDirectory() as directory:
            ram = Path(directory)/'ram'
            emulate(start + 1000, '\n'.join(lines) + '\n', '--dump', 'ram', ram)
            ram = ram.read_bytes()
        level = unpack_from('<i', ram, symbols['_resident_act'])[0]
        assert level == act, (name, level)
        counts = unpack_from('<6I', ram, symbols['_sprite_drops'])
        # Scattered rings are the last cause, and give way to everything else.
        assert not any(counts[:5]), f'{name}: dropped {counts}'
        return f'{name}: no sprites dropped, {counts[5]} rings'

    if args.drops:
        assert '_sprite_drops' in symbols, 'Build with PCFX_TEST_STATS'
        bosses = [(f'Zone {zone + 1} boss', zone*3 + 2) for zone in range(7)] + [('XX', 21), ('True Area 53', 22)]
        with ThreadPoolExecutor(9) as pool:
            for line in pool.map(dropped, bosses):
                print(line)
        raise SystemExit

    def shown(name, commands, first, count, card, allowed):
        with TemporaryDirectory() as directory:
            trace, ram = Path(directory)/'trace.csv', Path(directory)/'ram'
            emulate(first + count + 5, commands, '--ram-csv', trace, '--ram-word', hex(symbols['_raster_shown']))
            pages = [int(list(row.values())[-1]) for row in csv.DictReader(trace.open())]
            if card:
                emulate(card, commands, '--dump', 'ram', ram)
                sprites = sum(unpack_from('<2I', ram.read_bytes(), symbols['_sprite_count']))
                assert sprites > 20, f'{name}: {sprites} sprites in the title card'
        missed = count - sum(a != b for a, b in zip(pages[first:first + count], pages[first + 1:]))
        assert missed <= allowed, f'{name}: {missed} of {count} pictures missed'
        return f'{name}: {count} fields, {missed} missed'

    moves = ['3850 RIGHT'] + [f'{t} RIGHT+A\n{t+15} RIGHT' for t in range(4000, 5000, 90)]
    runs = [('Leaf Forest 1', story + '\n'.join(moves) + '\n', 3850, 1245, 0, 6)]
    for name, act in ('Leaf Forest boss', 2), ('Hot Crater 1', 3), ('Hot Crater 2', 4):
        start = 3610 + 300*act
        runs.append((name, menu(act) + f'{start} RIGHT\n', start + 40, 599, 2911 + 300*act, 4))
    with ThreadPoolExecutor() as pool:
        for line in pool.map(lambda run: shown(*run), runs):
            print(line)
