"""Drive the title's Multiplayer entry through both modes on the emulator."""
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
from struct import unpack_from
import subprocess
import sys
from tempfile import TemporaryDirectory

from saves import seed

from PIL import Image

emulator, bios, runner = sys.argv[1:]
runner = int(runner)
addresses = {}
for line in Path('build/sa2fx.map').read_text().splitlines():
    fields = line.split()
    if fields and fields[-1].startswith('_'):
        addresses[fields[-1]] = int(fields[0], 16)

VIEW = 16  # Words in LinkView
SPAWN = 96


def capture(job):
    script, frame, check = job
    path = Path(f'build/{script}{frame}')
    with TemporaryDirectory() as saves:
        subprocess.run([emulator, '--bios-dir', bios, '--save-dir', seed(saves), '--pcfx', '--no-fxbmp', '--auto-run',
                        '--frames', str(frame), '--commands', f'tests/{script}.txt',
                        '--screenshot', path.with_suffix('.png'), '--dump', 'ram', path.with_suffix('.ram'),
                        'build/sa2fx.cue'], check=True, stdout=subprocess.DEVNULL)
    ram = path.with_suffix('.ram').read_bytes()

    def word(symbol):
        return unpack_from('<I', ram, addresses[symbol])[0]

    def view(id):
        names = 'x y camera_x camera_y other_x other_y rings rank time'.split()
        return dict(zip(names, unpack_from('<9i', ram, addresses['_race_views'] + id*VIEW*4)))

    assert word('_errors') == 0
    image = Image.open(path.with_suffix('.png')).convert('RGB')
    check(word, ram, [view(0), view(1)], image)


def hud(image):
    for y in (16, 128):
        label = list(image.crop((20, y, 44, y+16)).get_flattened_data())
        assert sum(min(rgb) > 200 for rgb in label) > 15, y
    # The line between the views, away from the icons on it
    line = list(image.crop((240, 119, 256, 121)).get_flattened_data())
    assert all(min(rgb) > 200 for rgb in line), line


def in_menu(word, ram, views, image):
    assert word('_PcfxLocal') and not word('_race_level')
    assert unpack_from('<2I', ram, addresses['_PcfxChoices']) == (1, 2)


def choosing(word, ram, views, image):
    # Player 1 is ready, but player 2 has until the time is up.
    in_menu(word, ram, views, image)
    assert ram[addresses['_gGameMode']] != 3 and word('_audio_music_song') == 66


def modes(word, ram, views, image):
    assert word('_audio_music_song') == 66


def racing(word, ram, views, image):
    assert ram[addresses['_gGameMode']] == 3 and word('_PcfxLinkMode') == 0
    me, other = views[runner], views[1 - runner]
    assert me['x'] > other['x'] + 300, views
    # Each player sees the other where they are, give or take a tick or two.
    for a, b in ((me, other), (other, me)):
        assert abs(a['other_x'] - b['x']) <= 40 and abs(a['other_y'] - b['y']) <= 40, views
        assert a['rank'] == -1
    hud(image)


def paused(word, ram, views, image):
    assert word('_race_paused') and word('_race_frozen')


def title(word, ram, views, image):
    assert not word('_PcfxLocal') and ram[addresses['_in_title']]


def hunting(word, ram, views, image):
    assert ram[addresses['_gGameMode']] == 5 and word('_PcfxLinkMode') == 1
    assert unpack_from('<2I', ram, addresses['_PcfxChoices']) == (0, 1)
    assert views[runner]['rings'] > 0 and not views[1 - runner]['rings'], views
    assert 0 < views[0]['time'] < 180 * 60
    hud(image)


def hunted(word, ram, views, image):
    assert word('_PcfxMatchOver') == 3 and word('_race_frozen')
    assert views[runner]['rings'] > views[1 - runner]['rings'], views
    assert [v['rank'] for v in views] == ([0, 1] if not runner else [1, 0])


jobs = [('race', 2400, modes), ('race', 2540, in_menu), ('race', 3600, choosing), ('race', 4900, racing),
        ('race', 5030, paused), ('race', 5600, title),
        ('hunt', 3700, hunting), ('hunt', 14600, hunted)]
with ThreadPoolExecutor(max_workers=8) as pool:
    list(pool.map(capture, jobs))
print(f'Local modes passed for P{runner + 1}')
