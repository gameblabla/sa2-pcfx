"""Run from port/pcfx to check all decomp MIDI part assignments before rendering."""
from pathlib import Path
import re
import sys
import tempfile

import mido

sys.path.insert(0, 'tools')
from remaster import D, DRUMS, MIDI, PARTS, ROOT, SA2, arrange, recordings
from soundfont import SA2_BANK, VOICES

songs = re.findall(r'song C_DECL\((\w+)\)', (ROOT / 'sound/sa2/song_table.inc').read_text())
assert [DRUMS[k] for k in (36, 37, 38, 51, 52)] == [36, 38, 42, 35, 40]


def events(track):
    tick = 0
    for msg in track:
        tick += msg.time
        if msg.type in ('note_on', 'note_off'):
            yield tick, msg.type == 'note_on' and msg.velocity > 0, msg.note


def programs(track):
    tick = 0
    for msg in track:
        tick += msg.time
        if msg.type == 'program_change':
            yield tick, msg.program


with tempfile.TemporaryDirectory() as tmp:
    dest = Path(tmp) / 'converted.mid'
    for song, patches in PARTS.items():
        src = MIDI / (songs[song] + '.mid')
        arrange(song, src, dest)
        channels = set()
        parts = iter(patches)
        for before, after in zip(mido.MidiFile(src).tracks, mido.MidiFile(dest).tracks, strict=True):
            notes = list(events(before))
            if not notes:
                continue
            patch = next(parts)
            channel, = {msg.channel for msg in after if not msg.is_meta}
            assert channel not in channels, src
            channels.add(channel)
            if patch >= SA2:
                assert (after[0].control, after[0].value) == (0, SA2_BANK)
                original = list(programs(before))
                assert original[0][1] == patch - SA2, src
                assert all(p in VOICES or p in (22, 123) for _, p in original)
                converted = list(programs(after))
                assert converted[0] == (0, patch - SA2)
                if patch == SA2 + 99:
                    assert converted[1:] == original, src
            if patch == D:
                assert after[0].program == (0 if channel == 9 else 127)
                notes = [(tick, on, DRUMS[key]) for tick, on, key in notes]
            assert notes == list(events(after)), src
        assert len(channels) == len(patches), src
print(f'{len(PARTS)} sequences preserve note timing and independent channels')

# These names contain literal brackets and one source has a trailing space.

with tempfile.TemporaryDirectory() as tmp:
    directory = Path(tmp)
    assert recordings(directory) == {}
    normal = directory / 'Character Select.mp3'
    normal.touch()
    assert recordings(directory) == {3: normal}
    loop = directory / 'Character Select [Loopable].mp3'
    boss = directory / 'Sonic Advance 2 - Boss Theme [Silent Dreams Remix] .mp3'
    sky = directory / 'Sonic Advance 2 - Sky Canyon [Boss] [Silent Dreams Remix].mp3'
    for path in (loop, boss, sky):
        path.touch()
    assert recordings(directory) == {3: loop, 32: boss, 34: sky}
