"""Verify game routing, Red Book PCM and the actual audio in the linked CUE."""
from pathlib import Path
import re
import wave
import numpy as np

cue = Path('build/sa2fx.cue').read_text()
files = re.findall(r'FILE "([^"]+)" BINARY\s+TRACK (\d+) AUDIO', cue)
routes = re.findall(r'\{ (\d+), (\d+), ([01]) \}, /\* (\w+) \*/', Path('build/audio_map.h').read_text())
assert len(files) == len(routes) + 1 and len(routes) == len(set(r[0] for r in routes))
songs = re.findall(r'song C_DECL\((\w+)\)', Path('../../sound/sa2/song_table.inc').read_text())
assert {i for i, name in enumerate(songs) if name.startswith('mus_')} == {int(r[0]) for r in routes}
assert {int(song) for song, _, loop, _ in routes if loop == "0"} == {
    1, 2, 31, 41, 42, 43, 44, 50, 53, 54, 56, 59, *range(401, 409), *range(410, 416), 504, 505, 506
}
total = 0
for (binary, number), (song, track, loop, stem) in zip(files[1:], routes):
    assert int(number) == int(track), (binary, stem)
    with wave.open(f'music/{stem}.wav') as wav:
        assert (wav.getframerate(), wav.getnchannels(), wav.getsampwidth()) == (44100, 2, 2)
        assert wav.getnframes() % 588 == 0
        total += wav.getnframes()
        pcm = wav.readframes(wav.getnframes())
    samples = np.frombuffer(pcm, '<i2').reshape(-1, 2)
    assert np.abs(samples[:882]).max() > 3, stem  # audible onset within 20 ms
    assert samples.min() > -32768 and samples.max() < 32767, stem
    assert (samples.max(axis=0) > 1024).all(), stem
    with (Path('build') / binary).open('rb') as disc:
        if int(track) == 3:
            disc.seek(150 * 2352)  # two-second pregap after the data track
        # cdlink rounds through normalized floating-point samples.
        linked = np.frombuffer(disc.read(), "<i2").reshape(-1, 2)
        # CD tracks shorter than four seconds receive zero padding from cdlink.
        if len(samples) < 300 * 588:
            assert len(linked) == 300 * 588 and not linked[len(samples):].any(), stem
            linked = linked[:len(samples)]
        assert linked.shape == samples.shape, stem
        assert np.abs(linked.astype(np.int32) - samples).max() <= 1, stem
print(f'{len(routes)} music tracks match the disc, {total / 44100 / 60:.2f} minutes')
