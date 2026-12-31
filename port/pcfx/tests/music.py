"""Run from port/pcfx to check all decomp MIDI part assignments before rendering."""
from pathlib import Path
import re
import sys
import tempfile

import mido

sys.path.insert(0, 'tools')
from remaster import D, DRUMS, MIDI, PARTS, ROOT, SA2, arrange, recordings, replacements, TECHNO_FILES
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
            if song == 33:
                # The first two bars and the closing downbeat play once.
                # Match note pairs so boundary releases stay with their hits.
                active = {}
                expanded = []
                for tick, on, key in notes:
                    if on:
                        active[key] = tick
                    start = active[key] if on else active.pop(key)
                    repeats = range(5) if 192 <= start < 1728 else [4 if start >= 1728 else 0]
                    expanded.extend((tick + i * 1536, on, key) for i in repeats)
                assert not active and sorted(expanded) == sorted(events(after)), src
            else:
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

    (directory / 'Extra_Music').mkdir()
    (directory / 'extra_midi').mkdir()
    mp3 = directory / 'Extra_Music/Sonic Advance 2 - Techno Base [Silent Dreams Remix].mp3'
    mp3.touch()
    assert replacements(directory) == {23: mp3}
    for song, name in TECHNO_FILES.items():
        path = directory / 'extra_midi' / name
        path.touch()
        assert replacements(directory)[song] == path
        src = ROOT / 'extra_midi' / name
        if not src.is_file():
            continue
        dest = directory / 'remastered.mid'
        arrange(song, src, dest)
        original, mixed = mido.MidiFile(src), mido.MidiFile(dest)
        assert original.length == mixed.length
        channels = set()
        for before, after in zip(original.tracks, mixed.tracks, strict=True):
            notes = list(events(before))
            if not notes:
                continue
            channel, = {msg.channel for msg in after if not msg.is_meta}
            assert channel not in channels
            channels.add(channel)
            if before.name == 'Amen Break':
                assert channel == 11 and {p for _, p in programs(after)} == {127}
                notes = [(t, on, 37 if key == 28 else key) for t, on, key in notes]
            assert notes == list(events(after))
            assert [x.pitch for x in before if x.type == 'pitchwheel'] == [
                x.pitch for x in after if x.type == 'pitchwheel']
        print(name, len(channels), 'independent parts')

    boss_mp3 = directory / 'Extra_Music' / boss.name
    boss_mp3.touch()
    assert replacements(directory)[32] == boss_mp3
    (directory / 'music').mkdir()
    boss_mid = directory / 'music/SA2_Boss-KM.mid'
    boss_mid.touch()
    assert replacements(directory)[32] == boss_mid
    src = ROOT / 'music' / boss_mid.name
    if src.is_file():
        assert replacements(ROOT)[32] == src
        dest = directory / 'boss.mid'
        arrange(32, src, dest)
        kits = {}
        for before, after in zip(mido.MidiFile(src, clip=True).tracks, mido.MidiFile(dest).tracks, strict=True):
            assert list(events(before)) == list(events(after))
            if before.name.startswith('Percussion'):
                channel, = {msg.channel for msg in after if not msg.is_meta}
                kits[before.name] = (channel, list(programs(after)))
        assert kits == {'Percussion (Standard Kit)': (10, [(0, 127)]),
                        'Percussion (Electric Kit)': (9, [(0, 24)])}
