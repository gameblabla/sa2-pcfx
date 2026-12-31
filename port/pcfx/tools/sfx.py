"""Compile SA2 Direct Sound one-shots and PSG tracks for the HuC6230."""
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
# Player, world and menu effects. Read group, program and gain from the game.
IDS = (102, 104, 106, 107, 108, 109, 110, 115, 116, 117, 118, 119,
       135, 138, 139, 140, 141, 142, 144, 147, 152, 153, 154, 155)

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


def sample(path):
    pcm, rate = sf.read(path)
    assert pcm.ndim == 1
    pcm = resample_poly(pcm, RATE, rate)
    # KING holds the last level after a one-shot. Settle the predictor near zero.
    pcm[-64:] *= np.linspace(1, 0, 64)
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
    assert not attack and (decay or sustain == 15)
    velocity = bend = 0
    volume, span = 127, 2
    previous = None
    changes = []
    last = max(events)
    for frame in range(last + 2):
        for msg in events.get(frame, []):
            if msg.type == 'control_change':
                if msg.control == 7:
                    volume = msg.value
                elif msg.control == 20:
                    span = msg.value
            elif msg.type == 'pitchwheel':
                bend = msg.pitch / 8192
            elif msg.type == 'note_on' and msg.velocity:
                start, key, velocity = frame, msg.note, msg.velocity
            elif msg.type in ('note_off', 'note_on') and msg.note == key:
                velocity = 0
        freq = level = 0
        if velocity and frame <= last:
            note = key + bend * span
            if noise:
                # Approximate the GB noise clock with the 5-bit PSG divider.
                freq = max(0, min(31, 32 - round(16 * 2 ** ((60 - note) / 12))))
            else:
                hz = 440 * 2 ** ((note - 69) / 12)
                freq = max(1, min(4095, round(3579545 / (32 * hz))))
            env = max(sustain, 15 - (frame - start) * 64 // (60 * decay)) if decay else 15
            amp = gain * velocity * volume * env / (127 ** 3 * 15)
            if amp:
                level = max(0, round(26 + 20 * log10(amp) / 1.5))
        if (freq, level) != previous:
            changes.append((frame, freq, level))
            previous = freq, level
    return channel, changes


def build():
    songs = re.findall(r'song C_DECL\((\w+)\)', (SOUND / 'song_table.inc').read_text())
    rules = (ROOT / 'sa2_songs.mk').read_text()
    paths = dict(re.findall(r'(DirectSoundWaveData_\d+):.*\s*\.incbin "([^"]+)"',
                            (SOUND / 'direct_sound_data.inc').read_text()))
    bank, samples, pcm, psg, writes = bytearray(), {}, [], [], []
    for song in IDS:
        name = songs[song]
        group, gain = map(int, re.search(r'/' + name + r'\.s:.*\n.*-G(\d+).* -V(\d+)', rules).groups())
        voices = [line.split('@')[0].replace(',', ' ').split()
                  for line in (SOUND / f'voicegroups/voicegroup{group:03}.inc').read_text().splitlines()
                  if line.strip().startswith('voice_')]
        tracks = {}
        elapsed = 0
        for msg in mido.MidiFile(SOUND / f'songs/midi/{name}.mid'):
            elapsed += msg.time
            if not msg.is_meta:
                tracks.setdefault(msg.channel, {}).setdefault(round(elapsed * 60), []).append(msg)
        for events in tracks.values():
            messages = [m for row in events.values() for m in row]
            program, = [m.program for m in messages if m.type == 'program_change']
            voice = voices[program]
            if voice[0] == 'voice_directsound':
                note, = [m.note for m in messages if m.type == 'note_on' and m.velocity]
                assert note == int(voice[1]) and not any(m.type == 'pitchwheel' for m in messages)
                wave = voice[3]
                if wave not in samples:
                    data = sample((ROOT / paths[wave]).with_suffix('.aif'))
                    samples[wave] = len(bank) // 2, len(data) // 2
                    bank.extend(data)
                    bank.extend(bytes(-len(bank) % 512))
                start, words = samples[wave]
                volume = round(53 + 20 * log10(gain / 127) / 1.5)
                pcm.append(f'    {{ {song}, {start}, {words}, {int(program in (2, 3))}, {volume} }}, /* {name} */')
            else:
                channel, changes = psg_events(events, voice, gain)
                psg.append(f'    {{ {song}, {len(writes)}, {len(changes)}, {channel} }}, /* {name} */')
                writes.extend(f'    {{ {frame}, {freq}, {level} }},' for frame, freq, level in changes)
    bank.extend(bytes(-len(bank) % 2048))
    assert len(bank) <= 0xE000 * 2
    Path('build/sfx.bin').write_bytes(bank)
    lines = [f'#define SFX_BANK_BYTES {len(bank)}u',
             'static const struct { u16 song, start, words; u8 channel, volume; } pcm_table[] = {',
             *pcm, '};', 'static const struct { u16 song, first, count; u8 channel; } psg_table[] = {',
             *psg, '};', 'static const struct { u16 frame, freq; u8 volume; } psg_writes[] = {',
             *writes, '};']
    Path('build/sfx.h').write_text('\n'.join(lines) + '\n')
    print(f'{len(samples)} samples, {len(bank)} bytes, {len(psg)} PSG tracks')


if __name__ == '__main__':
    build()
