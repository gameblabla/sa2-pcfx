"""Preserve SA2 song identities and player routing without linking audio data."""
from pathlib import Path
import re
import sys

lines = Path(sys.argv[1]).read_text().splitlines()
songs = []
for line in lines:
    if line.strip().startswith('song '):
        name, start, end = re.fullmatch(r'\s*song C_DECL\((\w+)\), (\d), (\d)\s*', line).groups()
        assert int(start) <= int(end) < 4
        songs.append((name, start, end))
assert len(songs) == 507
for name in sorted({s[0] for s in songs}):
    print(f'struct MP2KSongHeader {name};')
print('const struct Song gSongTable[] = {')
for name, start, end in songs:
    print(f'    {{ &{name}, {start}, {end} }},')
print('};')
