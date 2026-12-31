"""Run from port/pcfx to check all decomp MIDI part assignments before rendering."""
from pathlib import Path
import re
import sys
import tempfile

import mido

sys.path.insert(0, 'tools')
from remaster import D, DRUMS, MIDI, PARTS, ROOT, arrange

songs = re.findall(r'song C_DECL\((\w+)\)', (ROOT / 'sound/sa2/song_table.inc').read_text())
assert [DRUMS[k] for k in (36, 37, 38, 51, 52)] == [36, 38, 42, 35, 40]


def events(track):
    tick = 0
    for msg in track:
        tick += msg.time
        if msg.type in ('note_on', 'note_off'):
            yield tick, msg.type == 'note_on' and msg.velocity > 0, msg.note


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
            if patch == D:
                assert after[0].program == (0 if channel == 9 else 127)
                notes = [(tick, on, DRUMS[key]) for tick, on, key in notes]
            assert notes == list(events(after)), src
        assert len(channels) == len(patches), src
print(f'{len(PARTS)} sequences preserve note timing and independent channels')
