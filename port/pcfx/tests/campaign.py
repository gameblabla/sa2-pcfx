"""Follow the original results and unlock tasks through to the title.

Use a PCFX_TEST_CAMPAIGN disc. Act clears are injected after 230 game
ticks. Course selection, rescues, saves, endings and credits run normally.
The extra-route build also needs PCFX_TEST_LEVEL=29 and PCFX_TEST_UNLOCK.
With PCFX_TEST_CHIP it plays the chiptunes, with the
bosses' second songs, and fails if one of them is read during a stage.
"""
import argparse
import csv
from pathlib import Path
import subprocess
from tempfile import TemporaryDirectory

from saves import seed


def symbols(directory):
    watch = {'_campaign_count', '_campaign_mask', '_errors', '_fields', '_in_title',
             '_scene_loaded', '_gCurrentLevel', '_coursesel_active', '_cutscene_active'}
    result = {}
    for line in (directory / 'sa2fx.map').read_text().splitlines():
        parts = line.split()
        if parts and parts[-1] in watch:
            result[parts[-1]] = int(parts[0], 16)
        if parts and parts[-1] == '_stage_reads':
            result['_stage_reads'] = int(parts[0], 16)
    assert result.keys() >= watch, 'Build with PCFX_TEST_CAMPAIGN'
    return result


def verify(traces, addresses, extra):
    levels = [29] if extra else [i + i//3 for i in range(22)]
    scenes = [10, 12] if extra else [0, 5, 11, 13]
    mask = 0
    courses, rescues = set(), set()
    for path in traces:
        with path.open() as stream:
            for row in csv.DictReader(stream):
                def read(name):
                    return int(row[f'ram_0x{addresses[name]:x}'])

                assert not read('_errors'), (path, row)
                if '_stage_reads' in addresses:
                    assert not read('_stage_reads'), ('disc read during level', read('_gCurrentLevel') & 255)
                count = read('_campaign_count')
                if not count:
                    continue
                level = read('_gCurrentLevel') & 255
                if count > mask.bit_count():
                    expected = levels.pop(0)
                    assert level == expected, (level, expected)
                    mask |= 1 << (level - level//4)
                    assert read('_campaign_mask') == mask
                if read('_coursesel_active') & 1 and level % 4 == 3:
                    courses.add(level)
                if read('_cutscene_active') & 1:
                    rescues.add(level)
                if not levels and scenes and read('_scene_loaded') == scenes[0]:
                    scenes.pop(0)
                if read('_in_title') & 1:
                    assert not levels and not scenes, (levels, scenes)
                    if not extra:
                        assert courses == set(range(3, 28, 4)), courses
                        assert rescues == {3, 11, 19}, rescues
                    print(f'{count} stages, {len(courses)} course screens, {len(rescues)} rescues, credits and title')
                    return
    raise AssertionError(('Did not return to title', levels, scenes))


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--extra', action='store_true')
    parser.add_argument('--bios', default=str(Path.home()/'.mednafen/pcfx.rom'))
    parser.add_argument('--replay', type=Path, help='Check existing step*.csv alongside sa2fx.map')
    args = parser.parse_args()
    directory = args.replay or Path('build')
    addresses = symbols(directory)
    if args.replay:
        verify(sorted(directory.glob('step*.csv')), addresses, args.extra)
    else:
        with TemporaryDirectory() as saves:
            trace = directory/'campaign.csv'
            commands = Path('tests/story.txt')
            if args.extra:  # Only choose the music. The disc boots into the act.
                commands = Path(saves)/'commands.txt'
                commands.write_text('1250 A\n1258 NONE\n')
            words = [arg for address in addresses.values() for arg in ('--ram-word', hex(address))]
            subprocess.run(['pcfx-headless', '--bios-dir', args.bios, '--save-dir', seed(saves), '--pcfx',
                            '--no-fxbmp', '--auto-run', '--frames', '29000' if args.extra else '65000',
                            '--commands', commands,
                            '--ram-csv', trace, *words, directory/'sa2fx.cue'], check=True)
            verify([trace], addresses, args.extra)
