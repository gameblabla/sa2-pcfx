"""Drive the decomp's Options tasks and boot again from an isolated BIOS save."""
from pathlib import Path
from struct import unpack_from
import subprocess
import sys
from tempfile import TemporaryDirectory

from saves import seed

from PIL import Image

emulator, bios = sys.argv[1:]
addresses = {r[-1]: int(r[0], 16) for line in Path('build/sa2fx.map').read_text().splitlines()
             if (r := line.split()) and r[-1].startswith('_')}


def run(name, frames, pad, *args):
    out = Path('build', 'options-' + name)
    script = out.with_suffix('.txt')
    script.write_text(pad)
    subprocess.run([emulator, '--pcfx', '--bios-dir', bios, '--save-dir', saves, '--frames', str(frames),
                    '--ignore-illegal-colors', '--commands', script, *args, '--dump', 'ram', out.with_suffix('.ram'),
                    '--screenshot', out.with_suffix('.png'), 'build/sa2fx.cue'], check=True, stdout=subprocess.DEVNULL)
    ram = out.with_suffix('.ram').read_bytes()

    def word(symbol):
        return unpack_from('<I', ram, addresses['_' + symbol])[0]

    assert not word('errors') and word('fields') > 200, name
    profile = word('gLoadedSaveGame')
    assert profile
    return ram[profile:profile+50], Image.open(out.with_suffix('.png')).convert('RGB')


def press(name, sequence):
    frame, pad = 30, '0 NONE\n'
    for key in sequence.split():
        if key.isdigit():
            frame += int(key)
        else:
            pad += f'{frame} {key}\n{frame+6} NONE\n'
            frame += 40
    return run(name, frame + 60, pad, '--no-fxbmp', '--state-in', state)


with TemporaryDirectory() as saves:
    seed(saves)
    state = Path(saves, 'options.state')
    title = '1250 A\n1258 NONE\n1850 START\n1860 NONE\n1940 START\n1950 NONE\n2010 A\n2020 NONE\n2090 DOWN\n2100 NONE\n2140 DOWN\n2150 NONE\n2190 A\n2200 NONE\n'
    original, menu = run('menu', 2520, title, '--no-fxbmp', '--auto-run', '--state-out', state)
    assert original[4:7] == bytes((0, 0, 2))
    # Require dark lettering where only the cyan backdrop showed before.
    def check_text(image, box):
        assert sum(count for count, rgb in image.crop(box).getcolors(65536) if max(rgb) < 145) >= 30, box

    for y in (88, 104, 120):
        check_text(menu, (168, y, 231, y + 10))
    _, difficulty = press('difficulty', 'DOWN A')
    check_text(difficulty, (72, 120, 125, 129))
    check_text(difficulty, (141, 120, 175, 129))
    changed, _ = press('changed', 'DOWN A RIGHT A DOWN A RIGHT A DOWN A 170 DOWN A 180 DOWN A RIGHT A RIGHT A A 80 B 180')
    assert changed[4:7] == bytes((1, 1, 3))
    assert unpack_from('<3H', changed, 44) == (2, 1, 256)
    loaded, _ = run('reload', 2520, title, '--no-fxbmp', '--auto-run')
    assert loaded == changed, (loaded, changed)
    # A mounted card must wait for input before reading either profile.
    confirm = '1730 A\n1740 NONE\n1980 A\n1990 NONE\n'
    card, _ = run('card', 2500, '1680 DOWN\n1690 NONE\n' + confirm, '--auto-run')
    # The empty card has no profile yet, so it gets a fresh one to fill in.
    # The port starts new profiles on Easy.
    assert card[4:7] == bytes((1, 0, 2)), card
    internal, _ = run('internal', 2500, confirm, '--auto-run')
    assert internal == changed, (internal, changed)
print('Options rendered and saved difficulty, timer, language and controls across reboot')
