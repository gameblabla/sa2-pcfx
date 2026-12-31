"""Decode the generated KING bank and check the SoundBox field programs."""
from pathlib import Path
import re

import numpy as np
import soundfile as sf
from scipy.signal import resample_poly

from reference import RATE, STEP_TABLE, STEP_SHIFT


def decode(data):
    pred = index = 0
    for byte in data:
        for code in (byte & 15, byte >> 4):
            delta = STEP_TABLE[index] * (1 + (code & 7))
            pred = max(-16384, min(16383, pred + (-delta if code & 8 else delta)))
            index = max(0, min(48, index + STEP_SHIFT[code & 7]))
            yield pred


def rows(name):
    body = header.split(name + '[] = {')[1].split('};')[0]
    return [tuple(map(int, row.split(', '))) for row in re.findall(r'\{ ([\d, ]+) \}', body)]


bank = Path('build/sfx.bin').read_bytes()
header = Path('build/sfx.h').read_text()
pcm_rows = rows('pcm_table')
banks = rows('sfx_banks')
assert len(banks) == 5
names = {102: 'ring', 109: 'spin_attack', 117: 'ring', 118: 'rings_lost',
         135: 'sa1_goal', 141: 'score_count_complete', 147: 'spin_attack'}
voices = dict(zip([201, 202, 203, 204, 205, 206, 208, 209, 210, 211, 212],
                  ['sonic_advance_2', 'sonic', 'tails', 'knuckles', 'amy', 'cream',
                   'countdown_3', 'countdown_2', 'countdown_1', 'countdown_go', 'congratulations']))
offset = 0
for index, (sector, sectors, first, end, code) in enumerate(banks):
    assert sector == offset and sectors * 2048 <= (0x1C000 if index < 3 else 0xE000)
    offset += sectors
    data = bank[sector * 2048:offset * 2048]
    songs = {row[0] for row in pcm_rows[first:end]}
    if index in (0, 3):
        assert set(range(201, 207)) <= songs
    else:
        assert {102, 109, 117, 118, 128, 129, 141, 147, 208, 209, 210, 211, 229, 274} <= songs
    if index == 2:
        assert set(range(300, 330)) <= songs
    assert code == (2 if index >= 2 else 1)
    for song, start, words, ch, volume in pcm_rows[first:end]:
        assert start % 256 == 0 and (start + words) * 2 <= len(data)
        assert ch in (0, 1) and 27 < volume <= 63
        actual = np.fromiter(decode(data[start * 2:(start + words) * 2]), float)
        assert abs(actual[-1]) <= 16 and actual.std() > 100, song
        if song in names:
            path = f'../../sound/shared/direct_sound_samples/sfx/{names[song]}.aif'
        elif song in voices:
            path = f'../../sound/sa2/direct_sound_samples/voices/announcer/{voices[song]}.aif'
        else:
            continue
        pcm, rate = sf.read(path)
        original = resample_poly(pcm, RATE // code, rate)
        assert 64 <= len(actual) - len(original) <= 67
        error = actual[:len(original)] / 16384 - original
        snr = 20 * np.log10(np.linalg.norm(original) / np.linalg.norm(error))
        assert snr > (10 if code == 2 else 12), (song, snr)
assert offset * 2048 == len(bank)

def words(name):
    return list(map(int, header.split(name + '[] = {')[1].split('};')[0].split(',')))


writes = words('psg_writes')
dividers = words('psg_dividers')
channels = {}
for song, first, count, ch in rows('psg_table'):
    track = []
    frame = 0
    assert first + count <= len(writes)
    program, i = [], first
    while i < first + count:
        if writes[i] >= 0xC000:     # words that an earlier program has
            shared = writes[writes[i + 1]:][:writes[i] & 0x3fff]
            assert writes[i + 1] + len(shared) <= i and max(shared) < 0xC000
            program += shared
            i += 2
        else:
            program.append(writes[i])
            i += 1
    for word in program:
        if word & 0x8000:
            assert word > 0x8000
            frame += word & 0x7fff
        else:
            track.append((frame, dividers[word & 1023], word >> 10))
            frame += 1
    assert track[0][0] == 0 and track[-1][2] == 0
    assert all(a[0] < b[0] for a, b in zip(track, track[1:]))
    assert any(v for _, _, v in track)
    assert all(0 <= v <= 31 and 0 <= f <= (31 if ch >= 4 else 4095) for _, f, v in track)
    channels.setdefault(song, set()).add(ch)
    if song in (144, 153):
        assert len({freq for _, freq, level in track if level}) >= 6, song
    if song == 116:
        assert len({freq for _, freq, _ in track}) > 15
assert channels[138] == {2, 4} and channels[116] == {2}
assert len(set(channels) | {row[0] for row in pcm_rows}) == 187
