#!/usr/bin/env python3
"""Make the static site for GitHub Pages from a finished PC-FX disc build.

    make_site.py SITE_DIR europe.gba usa.gba japan.gba

Needs `make cd` first, and the flac command.
"""
from concurrent.futures import ThreadPoolExecutor
from hashlib import sha1
from pathlib import Path
import json
import shutil
import subprocess
import sys

PCFX = Path(__file__).resolve().parents[2]


def main():
    if len(sys.argv) < 3:
        raise SystemExit(__doc__)
    site, roms = Path(sys.argv[1]).resolve(), sys.argv[2:]
    (site / 'audio').mkdir(parents=True, exist_ok=True)
    subprocess.run([sys.executable, str(PCFX / 'web/tools/pack_bundle.py'), str(site / 'bundle.zip'), *roms],
                   check=True)
    shutil.move(site / 'bundle.report.txt', PCFX / 'build/web-bundle.report.txt')
    for path in (PCFX / 'web/static').iterdir():
        shutil.copy(path, site / path.name)
    cue = (PCFX / 'build/sa2fx.cue').read_text()
    names = [line.split('"')[1] for line in cue.splitlines() if line.startswith('FILE')]

    def track(name):
        source = PCFX / 'build' / name
        data = source.read_bytes()
        entry = {'file': name, 'bytes': len(data), 'sha1': sha1(data).hexdigest()}
        if name == 'sa2fx.bin':
            return {**entry, 'data': True}
        entry['flac'] = 'audio/' + source.stem + '.flac'
        subprocess.run(['flac', '--best', '--silent', '--force', '--force-raw-format', '--endian=little',
                        '--sign=signed', '--channels=2', '--bps=16', '--sample-rate=44100',
                        '-o', str(site / entry['flac']), str(source)], check=True)
        return entry

    with ThreadPoolExecutor() as pool:
        entries = list(pool.map(track, names))
    hashes = {}
    for path in roms:
        hashes[sha1(Path(path).read_bytes()).hexdigest()] = True
    (site / 'site.json').write_text(json.dumps({'roms': hashes, 'cue': cue, 'tracks': entries}))
    (site / '.nojekyll').touch()
    total = sum(p.stat().st_size for p in site.rglob('*') if p.is_file())
    largest = max(p.stat().st_size for p in site.rglob('*') if p.is_file())
    print(f'{site}: {total / 1e6:.0f} MB, largest file {largest / 1e6:.0f} MB')
    if total > 1e9 or largest > 100e6:
        raise SystemExit('Over the GitHub Pages limits (1 GB per site, 100 MB per file).')


if __name__ == '__main__':
    main()
