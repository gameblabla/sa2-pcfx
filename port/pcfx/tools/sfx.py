"""Compile SA2 Direct Sound one-shots and PSG tracks for the HuC6230."""
from fractions import Fraction
from math import log10
from pathlib import Path
import re

import mido
import numpy as np
import soundfile as sf
from scipy.signal import resample_poly

ROOT = Path('../..')
SOUND = ROOT / 'sound/sa2'
RATE = 15734
# HuC6230 / PC-FX ADPCM step table (identical to pcfxemu soundbox.c).
STEP_TABLE = [
    16, 17, 19, 21, 23, 25, 28, 31, 34, 37, 41, 45, 50, 55, 60, 66,
    73, 80, 88, 97, 107, 118, 130, 143, 157, 173, 190, 209, 230, 253, 279, 307,
    337, 371, 408, 449, 494, 544, 598, 658, 724, 796, 876, 963, 1060, 1166, 1282, 1411,
    1552,
]
STEP_SHIFT = [-1, -1, -1, -1, 2, 4, 6, 8]


def encode_king_adpcm(pcm):
    """Signed 16-bit mono to low-nibble-first KING words, starting at reset."""
    pred = index = 0
    data = bytearray()
    for i, sample in enumerate(pcm):
        diff = (int(sample) >> 1) - pred
        step = STEP_TABLE[index]
        # Interpolation divides the delta across ticks, preserving the full sum.
        magnitude = min(7, max(0, (abs(diff) + step // 2) // step - 1))
        delta = step * (magnitude + 1)
        pred = max(-16384, min(16383, pred + (-delta if diff < 0 else delta)))
        index = max(0, min(48, index + STEP_SHIFT[magnitude]))
        code = magnitude | (8 if diff < 0 else 0)
        if i % 2:
            data[-1] |= code << 4
        else:
            data.append(code)
    if len(data) % 2:
        data.append(0x80)
    return data


def sample(path, notes, rate, limit=None):
    """Render the supplied instrument at each MIDI pitch before encoding."""
    source, hz = sf.read(path)
    assert source.ndim == 1
    pcm = np.zeros(0)
    for start, key, velocity in notes:
        # M4A melodic Direct Sound plays the stored frequency at C4.
        ratio = Fraction(rate / hz * 2 ** ((60 - key) / 12)).limit_denominator(2048)
        note = resample_poly(source, ratio.numerator, ratio.denominator)
        offset = round(start * rate)
        end = offset + len(note)
        if end > len(pcm):
            pcm = np.pad(pcm, (0, end - len(pcm)))
        pcm[offset:end] += note * velocity / notes[0][2]
    if len(notes) > 1:
        pcm /= max(1, abs(pcm).max())
    fade = 64
    if limit and len(pcm) > round(limit * rate):
        pcm = pcm[:round(limit * rate)]
        fade = rate // 8
    # KING holds the last level after a one-shot. Settle the predictor near zero.
    pcm[-fade:] *= np.linspace(1, 0, fade)
    pcm = np.pad(pcm, (0, 64 + (-len(pcm)) % 4))
    return encode_king_adpcm(np.rint(pcm.clip(-1, 1) * 32767))


def psg_events(events, voice, gain):
    """Bake pitch bends, gain and the GB envelope into field-timed writes."""
    kind, *params = voice
    noise = kind == 'voice_noise'
    assert noise or kind.startswith('voice_square'), voice
    duty = int(params[-5])
    channel = 4 + duty if noise else duty
    attack, decay, sustain, _ = map(int, params[-4:])
    key = None
    velocity = bend = 0
    volume, span = 127, 2
    depth = phase = delay = wait = 0
    speed = 22
    previous = None
    changes = []
    last = max(events)
    for frame in range(last + 2):
        for msg in events.get(frame, []):
            if msg.type == 'control_change':
                if msg.control == 1:
                    depth = msg.value
                elif msg.control == 21:
                    speed = msg.value
                elif msg.control == 22:
                    delay = msg.value
                elif msg.control == 7:
                    volume = msg.value
                elif msg.control == 20:
                    span = msg.value
            elif msg.type == 'pitchwheel':
                bend = msg.pitch / 8192
            elif msg.type == 'note_on' and msg.velocity:
                if delay:
                    phase, wait = 0, delay
                start, key, velocity = frame, msg.note, msg.velocity
            elif msg.type in ('note_off', 'note_on') and msg.note == key:
                velocity = 0
        freq = level = 0
        if velocity and frame <= last:
            # MP2K triangle LFO, in sixteenths of a semitone.
            modulation = 0
            if wait:
                wait -= 1
            elif speed and depth:
                phase = (phase + speed) & 255
                triangle = 64 - abs(((phase + 64) & 255) - 128)
                modulation = (triangle * depth // 64) / 16
            note = key + bend * span + modulation
            if noise:
                # Approximate the GB noise clock with the 5-bit PSG divider.
                freq = max(0, min(31, 32 - round(16 * 2 ** ((60 - note) / 12))))
            else:
                hz = 440 * 2 ** ((note - 69) / 12)
                freq = max(1, min(4095, round(3579545 / (32 * hz))))
            age = (frame - start + 1) * 64 / 60
            if age < attack * 15:
                env = age / attack
            elif decay:
                env = max(sustain, 15 - int((age - attack * 15) / decay))
            else:
                env = sustain
            amp = gain * velocity * volume * env / (127 ** 3 * 15)
            if amp:
                level = max(0, round(22 + 20 * log10(amp) / 1.5))
        if (freq, level) != previous:
            changes.append((frame, freq, level))
            previous = freq, level
    return channel, changes


def share(program, writes, plain, places):
    """Append a program; words that came before as 0xC000 | count, first."""
    i = 0
    while i < len(program):
        best = 0, 0
        for at in places.get(tuple(program[i:i + 3]), ()):
            n = 3
            while i + n < len(program) and at + n < len(writes) and plain[at + n] and writes[at + n] == program[i + n]:
                n += 1
            best = max(best, (n, at))
        n, at = best
        if n:
            writes += [0xC000 | n, at]
            plain += [False, False]
            i += n
            continue
        writes.append(program[i])
        plain.append(True)
        if all(plain[-3:]) and len(writes) > 2:
            places.setdefault(tuple(writes[-3:]), []).append(len(writes) - 3)
        i += 1


def song_tracks(name):
    if name == 'se_291':
        # The flying handle is an assembly sequence, with no MIDI counterpart.
        asm = (SOUND / 'songs/se_291.s').read_text()
        assert 'Ds3' in asm and asm.count('N05') == 32
        events = {}
        for i in range(32):
            for tick, kind in [(0, 'note_on'), (5, 'note_off')]:
                frame = round((6 * i + tick) * 60 * 60 / (96 * 24))
                events[frame] = [mido.Message(kind, note=51, velocity=127)]
        yield 91, events, []
        return
    tracks, notes = {}, {}
    elapsed = 0
    for msg in mido.MidiFile(SOUND / f'songs/midi/{name}.mid'):
        elapsed += msg.time
        if not msg.is_meta:
            tracks.setdefault(msg.channel, {}).setdefault(round(elapsed * 60), []).append(msg)
            if msg.type == 'note_on' and msg.velocity:
                notes.setdefault(msg.channel, []).append((elapsed, msg.note, msg.velocity))
    for ch, events in tracks.items():
        program, = [m.program for row in events.values() for m in row if m.type == 'program_change']
        yield program, events, notes[ch]


def group_voices(group):
    # Group 3 indexes past its last entry into the adjoining group 4.
    return [line.split('@')[0].replace(',', ' ').split()
            for g in ([3, 4] if group == 3 else [group])
            for line in (SOUND / f'voicegroups/voicegroup{g:03}.inc').read_text().splitlines()
            if line.strip().startswith('voice_')]


def build():
    songs = re.findall(r'song C_DECL\((\w+)\)', (SOUND / 'song_table.inc').read_text())
    rules = (ROOT / 'sa2_songs.mk').read_text()
    paths = dict(re.findall(r'(DirectSoundWaveData_\w+):.*\s*\.incbin "([^"]+)"',
                            (SOUND / 'direct_sound_data.inc').read_text()))
    psg, writes, instruments, dividers = [], [], {}, {}
    plain, places = [], {}
    for song in range(102, 334):
        name = songs[song]
        if 'dummy' in name:
            continue
        group, gain = map(int, re.search(r'/' + name + r'\.s:.*\n.*-G(\d+).* -V(\d+)', rules).groups())
        voices = group_voices(group)
        for program, events, notes in song_tracks(name):
            voice = voices[program]
            if voice[0].startswith('voice_directsound'):
                path = (ROOT / paths[voice[3]]).with_suffix('.aif')
                instruments[song] = path, notes, gain
            else:
                channel, changes = psg_events(events, voice, gain)
                # One word per field. Bit 15 marks a run of unchanged fields.
                program = []
                cursor = 0
                for frame, freq, level in changes:
                    if frame > cursor:
                        assert frame - cursor < 0x4000
                        program.append(0x8000 | (frame - cursor))
                    index = dividers.setdefault(freq, len(dividers))
                    assert index < 1024 and 0 <= level < 32 and cursor <= frame < 32768
                    program.append(index | (level << 10))
                    cursor = frame + 1
                first = len(writes)
                share(program, writes, plain, places)
                psg.append(f'    {{ {song}, {first}, {len(writes)-first}, {channel} }}, /* {name} */')
    assert len(writes) < 65536

    archive, banks, pcm = bytearray(), [], []
    for index, label in enumerate(('MENU', 'STAGE', 'PLANT', 'MENU_LOW', 'STAGE_LOW')):
        bank, samples = bytearray(), {}
        # The two decoders share a clock. Music Plant has 30 additional pitches,
        # Techno Base's chiptune break beats that need the memory.
        rate = RATE // 2 if index >= 2 else RATE
        label = label.replace('_LOW', '')
        first = len(pcm)
        for song, (path, notes, gain) in instruments.items():
            if label == 'MENU':
                if song != 212 and not 201 <= song <= 206:
                    continue
            elif 201 <= song <= 206 or (song >= 300 and label != 'PLANT'):
                continue
            if label == 'PLANT' and song in (135, 212):
                continue
            key = path, tuple(notes)
            if key not in samples:
                limit = None
                if song >= 300:
                    limit = 1.55 if song in (320, 322, 323) else 0.38
                    if song in (300, 301, 302, 303, 319, 321, 324, 325):
                        limit = 0.64
                data = sample(path, notes, rate, limit)
                samples[key] = len(bank) // 2, len(data) // 2
                bank.extend(data)
                bank.extend(bytes(-len(bank) % 512))
            start, words = samples[key]
            volume = round(57 + 20 * log10(gain / 127) / 1.5)
            channel = int(song in (102, 117, 118, 274) or song >= 300)
            pcm.append(f'    {{ {song}, {start}, {words}, {channel}, {volume} }}, /* {songs[song]} */')
        bank.extend(bytes(-len(bank) % 2048))
        print(label, len(samples), len(bank), 'bytes', len(writes), 'PSG writes')
        assert len(bank) <= (0xE000 if index < 3 else 0x7000) * 2
        banks.append(f'    {{ {len(archive)//2048}, {len(bank)//2048}, {first}, {len(pcm)}, {1 if rate == RATE else 2} }},')
        archive.extend(bank)
    Path('build/sfx.bin').write_bytes(archive)
    lines = ['enum { SFX_MENU, SFX_STAGE, SFX_PLANT, SFX_MENU_LOW, SFX_STAGE_LOW };',
             'static const struct { u8 sector, sectors, first, end, rate; } sfx_banks[] = {',
             *banks, '};',
             'static const struct { u16 song, start, words; u8 channel, volume; } pcm_table[] = {',
             *pcm, '};', 'static const struct { u16 song, first, count; u8 channel; } psg_table[] = {',
             *psg, '};', 'static const u16 psg_dividers[] = {',
             ', '.join(map(str, dividers)), '};', 'static const u16 psg_writes[] = {',
             ', '.join(map(str, writes)), '};']
    Path('build/sfx.h').write_text('\n'.join(lines) + '\n')


if __name__ == '__main__':
    build()
