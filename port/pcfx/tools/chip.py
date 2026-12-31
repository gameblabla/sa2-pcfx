"""Compile SA2's songs for the SoundBox from what the GBA's own driver plays.

gbasong runs the decomp's m4a engine over every song and logs each voice in
each frame, so notes, envelopes, sweeps, vibrato, panning and stolen voices are
the cartridge's. One GBA frame becomes one PC-FX field:

  square 1, square 2, wave   SoundBox 0-2, the same 32-step waves
  noise                      SoundBox 5, in noise mode
  Direct Sound, tonal        SoundBox 3-4 and whatever the GBA leaves idle, with
                             waves cut out of the instrument's own sample
  Direct Sound, the rest     drums, breaks and voices: clips of the original
                             samples on both ADPCM channels

A song is an FXM3 file (fxm3.py) followed by a lane for the ADPCM channels.
"""
from collections import Counter, defaultdict
from concurrent.futures import ProcessPoolExecutor
from math import gcd, log2, log10
from pathlib import Path
import inspect
import pickle
import hashlib
import os
import re
import struct
import subprocess
import sys

import mido
import numpy as np
from scipy.signal import resample_poly

import fxm3
from remaster import MIDI, ROOT, ORDER, CHIP_ONLY

LOG = Path('build/gba')
CLOCK = 3579545
ADPCM_RATE = 31468.5
# Main volume 14 and the ADPCM level that stands for a GBA sample at half of
# full scale; sfx.py's effects use the same scale. See pcfxemu's soundbox.c.
PSG_UNIT = 2 * 128 * .681 / 6 * 10**(-3/20)   # one step of a 5-bit wave at full level
PCM_HALF = 57
SCALE = 1024 * 10**(-1.5*(63 - PCM_HALF)/20) / 256  # GBA units (FIFO = +-512) to those
# KRAM words for clips: the title's water leaves only the end of the SFX bank.
TITLE_SONGS = {1, 2}
# Invincibility, drowning and the 1-Up start in the middle of play: they stay
# in the program, so that they cost no CD read.
# Their clips are loaded with the stage. Split screen adds the fanfare and the
# winner's and loser's cues.
ONE_UP = 407
RESIDENT = {29: 'INVINCIBILITY', 31: 'DROWNING', ONE_UP: 'ONE_UP',
            411: 'FANFARE', 413: 'VS_SUCCESS', 414: 'VS_MISS'}
# These are loaded with a special stage: other music follows within seconds.
SPECIAL = {53: 'ACHIEVEMENT', 56: 'CHAOS_EMERALD'}
# KRAM words for invincibility's clips, which share the stage's gap with drowning's.
RESIDENT_ROOM = {29: 0x5800}
ROOM, TITLE_ROOM = 0x8000, 0x6400
PREMIX_ROOM = 0xF000    # beside the 7.9 kHz effects
# Techno Base: the tracks each ADPCM channel mixes.
PREMIX = {23: ((0, 1, 8), (2, 3, 4)), 24: ((0, 8, 15), (1, 2, 3, 4))}
CHIP_RAM = int(os.environ.get('CHIP_SECTORS', 15)) * 2048

CGB = np.dtype([('on', 'u1'), ('vol', 'u1'), ('pan', 'u1'), ('duty', 'u1'), ('freq', '<u2'),
                ('start', 'u1'), ('track', 'u1'), ('wave', 'u1', 16)])
DIRECT = np.dtype([('on', 'u1'), ('start', 'u1'), ('left', 'u1'), ('right', 'u1'), ('track', 'u1'),
                   ('key', 'u1'), ('fixed', 'u1'), ('env', 'u1'), ('wave', '<i4'), ('freq', '<i4')])
FRAME = np.dtype([('cgb', CGB, 4), ('direct', DIRECT, 12)])


def read_log(song, reach=1500):
    data = (LOG / f'{song}.log').read_bytes()
    assert data[:4] == b'GSG2'
    count, loop, end, samples = struct.unpack_from('<IiiI', data, 4)
    pos, waves = 20, []
    for _ in range(samples):
        rate, start, size = struct.unpack_from('<IiI', data, pos)
        pos += 12
        waves.append((rate / 1024, start, np.frombuffer(data, 'i1', size, pos).astype(float)))
        pos += size
    frames = np.frombuffer(data, FRAME, count, pos)
    assert pos + frames.nbytes == len(data)
    if loop < 0:
        return frames, None, waves
    first, last = seam(frames, loop, end, reach)
    return frames[:last], first, waves


def voices(frame):
    """What sounds, whichever mixer channel the driver gave it."""
    out = [(i, int(v['vol']), int(v['freq']), int(v['pan'])) for i, v in enumerate(frame['cgb']) if v['on']]
    out += sorted((9, int(v['wave']), int(v['freq']), int(v['start'])) for v in frame['direct']
                  if v['on'] and max(v['left'], v['right']) > 2)
    return out


def seam(frames, loop, end, reach):
    """The driver jumps from `end` to `loop`, but notes ring on over the jump and
    the first pass had others there, or none. Go back from the first field after
    it whose surroundings are the same in both passes."""
    ahead = 24
    window = min(len(frames) - end - 2, end - loop, reach)
    one = [voices(f) for f in frames[loop:loop + window]]
    best = None
    # The tempo counter's rest makes a pass a frame longer or shorter.
    for shift in (0, -1, 1):
        two = [voices(f) for f in frames[end + shift:end + shift + window]]
        same = np.array([a == b for a, b in zip(one, two)], float)
        if len(same) <= ahead:
            continue
        score = np.convolve(same, np.ones(ahead) / ahead, 'valid')
        good = np.flatnonzero((score >= .85) & (same[:len(score)] > 0))
        k = int(good[0]) if len(good) else int(score.argmax())
        rank = (len(good) > 0, score[k] if not len(good) else 1, -k)
        if best is None or rank > best[0]:
            best = rank, loop + k, end + shift + k, score[k]
    if best is None:
        return loop, end
    if best[3] < .85 and reach > 100:
        print(f'loop {loop}-{end}: passes agree to {best[3]:.0%} at best', file=sys.stderr)
    return best[1], best[2]


def quantize(cycle):
    """A cycle to 32 five-bit steps, and the RMS those have."""
    cycle = cycle - (cycle.max() + cycle.min()) / 2
    steps = np.clip(np.rint(15.5 + 15.5 * cycle / max(1e-9, abs(cycle).max())), 0, 31).astype(int)
    return bytes(steps.tolist()), float(np.std(steps))


class Instrument:
    """A Direct Sound sample as a few single cycles and a loudness curve."""
    HOP = 128
    fit = 0.

    def __init__(self, rate, loop, pcm):
        self.rate, self.loop, self.pcm = rate, loop, pcm
        self.length = len(pcm)
        body = pcm
        if loop >= 0:
            # Unroll the loop so that every window near the end has a future.
            tail = pcm[loop:]
            body = np.concatenate([pcm, np.tile(tail, 4096 // len(tail) + 2)])
        self.body = body
        self.period, self.tonal = self.find_period()
        self.levels = np.array([body[i:i + 2*self.HOP].std() for i in
                                range(0, max(1, len(pcm)), self.HOP)] or [0.])
        if loop >= 0:
            self.sustain = pcm[loop:].std()
            self.levels[loop // self.HOP + 1:] = self.sustain
        # A drum has no cycle worth holding, whatever the correlation finds.
        self.shapes = self.cut() if self.period and (loop >= 0 or self.tonal > .85) else []

    def find_period(self):
        # Middle C is 40 samples at 10512 Hz. Look three octaves around it.
        start = self.loop if self.loop >= 0 else min(len(self.pcm) // 8, 1500)
        x = self.body[start:start + 4096]
        if len(x) < 512:
            return 0, 0.
        x = x - x.mean()
        top = min(420, len(x) // 3)
        score = np.zeros(top)
        for lag in range(8, top):
            a, b = x[:-lag], x[lag:]
            score[lag] = 2 * (a @ b) / max(1e-9, a @ a + b @ b)
        best = score.max()
        if best < .35:
            return 0, best
        peaks = [i for i in range(9, top - 1) if score[i] >= score[i-1] and score[i] >= score[i+1]]
        lag = next((i for i in peaks if score[i] > best - .08), None)
        if lag is None:
            return 0, best
        a, b, c = score[lag-1:lag+2]
        exact = lag + (a - c) / (2 * (a - 2*b + c) or 1)
        # Sharpen the pitch on the longest multiple that still matches.
        for k in range(2, 24):
            at = exact * k
            i = int(round(at))
            if i + 2 >= top:
                break
            near = max(range(i - 1, i + 2), key=lambda j: score[j])
            if score[near] < best - .15 or not score[near-1] <= score[near] >= score[near+1]:
                break
            a, b, c = score[near-1:near+2]
            exact = (near + (a - c) / (2 * (a - 2*b + c) or 1)) / k
        return exact, best

    def window(self, at):
        n = int(round(self.period * max(3, round(160 / self.period))))
        x = self.body[at:at + n]
        if len(x) < n:
            x = self.body[max(0, len(self.body) - n):]
        return x - x.mean()

    def harmonics(self, x):
        """Complex amplitudes of the period's harmonics; [0] stays empty."""
        t = np.arange(len(x)) / self.period
        w = np.hanning(len(x) + 2)[1:-1]
        h = np.arange(1, max(2, int(self.period / 2) + 1))
        c = 2 * (np.exp(-2j*np.pi * h[:, None] * t) @ (x * w)) / w.sum()
        # The GBA's linear interpolation softens the top.
        return np.concatenate([[0], c * np.sinc(h / self.period)**2])

    def ear(self, count):
        """What an error at each harmonic weighs: buzz above a dark sound shows."""
        return np.clip(np.arange(count) * self.rate / self.period / 400, 1.5, 8)

    def voice(self, have, rest, k, m):
        """One wave: every k-th harmonic, m cycles; and what is then left."""
        size = len(have)
        spectrum = np.zeros(17, complex)
        q = np.arange(1, 15 // m + 1)
        q = q[q * k < size]
        # Only as much as is still missing; and what the steps soften.
        missing = rest[q * k] / np.maximum(abs(have[q * k]), 1e-9)
        spectrum[q * m] = have[q * k] * missing / np.sinc(q * m / 32) * 16
        if abs(spectrum).max() < 1e-3:
            return None
        cycles = [np.fft.irfft(spectrum, 32)]
        for seed in range(8):
            turn = np.exp(2j * np.pi * np.random.default_rng(seed).random(17))
            cycles.append(np.fft.irfft(spectrum * turn, 32))
        cycle = min(cycles, key=lambda c: (c.max() - c.min()) / c.std())
        wave, rms = quantize(cycle)
        steps_ = np.frombuffer(wave, 'u1').astype(float)
        got = abs(np.fft.fft(steps_ - steps_.mean())) / 16 * cycle.std() / rms
        order = np.arange(1, (len(rest) - 1) // k + 1)
        out = got[order * m % 32] * abs(np.sinc(order * m / 32))
        left = rest.copy()
        left[order * k] = abs(left[order * k] - out)
        return (k / m, wave, rms, cycle.std()), left

    def split(self, spectra):
        """Which harmonics the waves count by: up to three (k, cycles). One cycle
        of a chord brings a buzz along: its 32 steps are coarser than its top
        notes. So take the notes apart, by whatever leaves the least error once
        what the steps add above them counts like what they lack."""
        many = max(1, int(30 / self.period))
        if self.period <= 45:
            return [(1, many)]
        have = np.sqrt(np.mean([abs(h)**2 for h in spectra], axis=0)).astype(complex)
        size = len(have)
        rest = np.zeros(6 * size + 480)
        rest[:size] = abs(have)
        ear = self.ear(len(rest))
        whole = (ear * rest**2).sum()

        def error(ks):
            left = rest
            for k in ks:
                made = self.voice(have, left, k, 1)
                left = made[1] if made else left
            return (ear * left**2).sum() / whole

        # Every pair, then a third to the best of them. Coarse voices go last.
        ks = range(1, min(17, size))
        one = min((error((k,)), (k,)) for k in ks)
        pairs = sorted((error((a, b)), (a, b)) for a in ks for b in ks if a != b)
        three = min(((error((*pair, c)), (*pair, c)) for _, pair in pairs[:6] for c in ks if c not in pair), default=pairs[0])
        best = one
        for more in (pairs[0], three):
            if more[0] < best[0] - .04 * (len(more[1]) - len(best[1])):
                best = more
        return [(k, 1) for k in best[1]]

    def cut(self):
        """[(from sample, voices)]: other waves only when the timbre moves.
        A voice is (divisor, wave, its rms, share of the sample's rms)."""
        points = [0, 400, 1100, 2400, 5000]
        end = self.loop if self.loop >= 0 else len(self.pcm) - 600
        points = [p for p in points if p < end - 300] + ([self.loop] if self.loop >= 0 else [])
        shapes, last, fits = [], None, []
        windows = [(p, self.window(p)) for p in points or [0]]
        windows = [(p, x, self.harmonics(x)) for p, x in windows if x.std() >= .3]
        windows = [w for w in windows if abs(w[2]).max() > .01]
        # Chorus and vibrato smear the harmonics: give them back what the ear
        # still hears as the note.
        windows = [(p, x, h * np.clip(x.std() * self.tonal**.5 / (np.sum(abs(h)**2) / 2)**.5, 1, 4)) for p, x, h in windows]
        if not windows:
            return []
        plan = self.split([h / x.std() for _, x, h in windows])
        for p, x, have in windows:
            size = len(have)
            rest = np.zeros(6 * size + 480)
            rest[:size] = abs(have)
            ear = self.ear(len(rest))
            whole = (ear * rest**2).sum()
            voices = []
            for k, m in plan:
                made = self.voice(have, rest, k, m)
                voices.append((k / m, *quantize(np.sin(np.arange(32))), 0.) if made is None else made[0])
                rest = rest if made is None else made[1]
            fits.append(max(0., 1 - (ear * rest**2).sum() / whole))
            spectrum = abs(have) / np.linalg.norm(have)
            if last is not None and spectrum @ last > .94:
                continue
            last = spectrum
            shapes.append((p, [(k, wave, rms, min(1.2, amp / x.std())) for k, wave, rms, amp in voices]))
        # The loudest voice first: it is the one that must find a channel.
        order = sorted(range(len(plan)), key=lambda i: -sum(v[i][3] for _, v in shapes))
        shapes = [(p, [v[i] for i in order]) for p, v in shapes]
        self.fit = float(np.mean(fits)) if fits else 0.
        return shapes

    def at(self, pos):
        return pos if self.loop < 0 or pos < self.length else self.loop + (pos - self.loop) % (self.length - self.loop)

    def level(self, pos):
        if self.loop < 0 and pos >= self.length:
            return 0.
        return float(self.levels[min(len(self.levels) - 1, int(self.at(pos)) // self.HOP)])

    def shape(self, pos):
        pos = min(pos, self.at(pos)) if self.loop < 0 else (pos if pos < self.length else self.loop)
        return max((i for i, s in enumerate(self.shapes) if s[0] <= pos), default=0)


class Slice:
    """A piece of a break as it is played, any number of the GBA's voices."""
    shapes, period, loop, fit = [], 0, -1, 0.

    def __init__(self, rate, pcm):
        self.rate, self.pcm, self.body, self.length = rate, pcm, pcm, len(pcm)
        self.levels = np.array([pcm.std()])

    def level(self, pos):
        return float(self.levels[0])


ANALYSIS = hashlib.sha1(''.join(inspect.getsource(x) for x in (Instrument, quantize)).encode()).digest()


def analyse(rate, loop, pcm):
    """An Instrument; songs share most samples, so keep it for the next one."""
    path = LOG / 'clips' / hashlib.sha1(b'dict' + ANALYSIS + struct.pack('<di', rate, loop) + pcm.astype('i1').tobytes()).hexdigest()
    if path.exists():
        made = Instrument.__new__(Instrument)
        made.__dict__ = pickle.loads(path.read_bytes())
        return made
    made = Instrument(rate, loop, pcm)
    part = path.with_suffix(f'.{os.getpid()}')
    part.write_bytes(pickle.dumps(made.__dict__))
    part.replace(path)
    return made


class Note:
    channel = None

    def __init__(self, start, end, wave, row, freq, left, right, env):
        self.start, self.end, self.wave = start, end, wave
        self.key, self.track, self.fixed = int(row['key']), int(row['track']), bool(row['fixed'])
        self.freq, self.left, self.right, self.env = freq, left, right, env

    def loud(self):
        return int(max(self.left.max(), self.right.max()))


def direct_notes(frames):
    notes = []
    for ch in range(12):
        d = frames['direct'][:, ch]
        on, start = d['on'] > 0, d['start'] > 0
        for a in np.flatnonzero(start):
            b = a + 1
            while b < len(d) and on[b] and not start[b]:
                b += 1
            part = d[a:b]
            if not max(part['left'].max(), part['right'].max()):
                continue
            notes.append(Note(int(a), int(b), int(d['wave'][a]), d[a], part['freq'].astype(float),
                              part['left'].astype(int), part['right'].astype(int), part['env'].astype(int)))
    notes.sort(key=lambda n: (n.start, -n.loud()))
    return notes


def steps(ratio):
    return 20 * log10(max(ratio, 1e-9)) / 1.5


def psg_volume(left, right, rms):
    """(control level, balance) for a pair of RMS amplitudes in GBA units."""
    loud = max(left, right)
    if loud <= 0:
        return 0, (15, 15)
    level = 31 + steps(loud * SCALE / (rms * PSG_UNIT))
    return level, tuple(max(0., 15 + steps(x / loud) / 2) for x in (left, right))


def tidy(level, before, slack):
    """Whole steps, without flicker between two of them."""
    level = min(31., level)
    if before and abs(level - before) < slack:
        return before
    return max(0, int(round(level)))


# ---- SoundBox -----------------------------------------------------------

class Waves:
    def __init__(self):
        self.index, self.data = {}, []

    def add(self, wave):
        if wave not in self.index:
            self.index[wave] = len(self.data)
            self.data.append(wave)
        return self.index[wave]


def square(duty, twice):
    high = (4, 8, 16, 24)[duty]
    return bytes(31 if i % (32 >> twice) < high >> twice else 0 for i in range(32))


def compile_psg(frames, loop, notes, instruments, rich):
    """Registers of all six channels in every field."""
    count = len(frames)
    waves = Waves()
    # (wave, period, level, balance, noise) or None
    grid = [[None] * count for _ in range(6)]
    cgb = frames['cgb']
    for ch in range(3):
        c = cgb[:, ch]
        twice = 0
        for f in np.flatnonzero(c['on']):
            r = c[f]
            left, right = (r['pan'] >> 1 & 1), r['pan'] & 1
            if not (left or right) or r['freq'] >= 2046:
                continue
            clocks = 2048 - int(r['freq'])
            hz = (65536 if ch == 2 else 131072) / clocks
            if f == 0 or not c['on'][f-1] or r['start']:
                # Two periods in one wave tune the highest notes twice as well.
                twice = int(hz > 1100)
            if ch == 2:
                nibbles = [n for b in r['wave'] for n in (b >> 4, b & 15)]
                data = np.array(nibbles, float) - 7.5
                if twice:
                    data = np.tile((data[::2] + data[1::2]) / 2, 2)
                peak = r['vol'] / 4 * 128 / 7.5
            else:
                data = np.frombuffer(square(int(r['duty']), twice), 'u1') - 15.5
                peak = r['vol'] / 15 * 128 / 15.5
            if data.std() < .01:
                continue
            wave, rms = quantize(data)
            amp = data.std() * peak
            period = min(4095, max(8, round(CLOCK / 32 / hz) << twice if not twice else round(CLOCK / 16 / hz)))
            level, balance = psg_volume(amp * left, amp * right, rms)
            grid[ch][f] = [waves.add(wave), period, level, balance, 0]
    c = cgb[:, 3]
    for f in np.flatnonzero(c['on']):
        r = c[f]
        left, right = (r['pan'] >> 1 & 1), r['pan'] & 1
        ratio, shift = r['freq'] & 7, r['freq'] >> 4
        hz = 524288 / (ratio or .5) / 2**(shift + 1)
        divider = 31 if hz > 84000 else min(30, max(0, 31 - round(CLOCK / 64 / hz)))
        # The LFSR runs far above hearing: only part of its power is audible,
        # less of it than of the HuC6230's 112 kHz.
        amp = r['vol'] / 15 * 128 * (.66 if hz > 84000 else 1)
        level, balance = psg_volume(amp * left, amp * right, 15.5)
        if level > 0 and (left or right):
            grid[5][f] = [None, 0, level, balance, 128 | divider]

    # Direct Sound notes take a channel for as long as nobody else needs it.
    # Under a much louder one, the tail of a GBA voice gives way as well.
    busy = np.zeros((6, count), bool)
    under = np.zeros((6, count))
    for ch, v in enumerate((0, 1, 2, None, None, 3)):
        if v is not None:
            under[ch] = [g is not None and 100 * float(r['vol']) / (4 if v == 2 else 15) for g, r in zip(grid[ch], cgb[:, v])]
    lost = kept = 0.

    def place(n, layer):
        """Follow a note over the free channels; what they hold of it."""
        nonlocal kept, lost
        inst = instruments[n.wave]
        pos = np.concatenate([[0], np.cumsum(n.freq / 59.7275)])[:len(n.freq)]
        weight = np.array([inst.level(p) for p in pos]) * np.maximum(n.left, n.right)
        weight[:n.after] = 0
        limit = weight / 64 * .3 if not layer else np.zeros(len(weight))
        if weight.max() <= 0:
            return
        audible = np.flatnonzero(weight > weight.max() * .02)
        k, end, here = int(audible[0]), int(audible[-1]) + 1, None
        if not layer:
            lost += (weight**2).sum()
        while k < end:
            runs = []
            for ch in (3, 4, 5, 1, 0, 2):
                taken = busy[ch][n.start + k:n.start + end] | (under[ch][n.start + k:n.start + end] > limit[k:end])
                run = int(np.argmax(taken)) if taken.any() else len(taken)
                runs.append((run, ch))
            run, ch = max(runs, key=lambda r: r[0])
            if run < min(4, end - k):
                k += max(1, run)
                continue
            if not layer:
                kept += (weight[k:k+run]**2).sum()
                lost -= (weight[k:k+run]**2).sum()
            for i in range(k, k + run):
                shape = inst.shapes[inst.shape(pos[i])]
                if layer >= len(shape[1]):
                    continue
                divisor, wave, rms, share = shape[1][layer]
                hz = n.freq[i] / inst.period * divisor
                level = inst.level(pos[i]) * share / 64
                volume, balance = psg_volume(level * n.left[i], level * n.right[i], rms)
                period = min(4095, max(8, round(CLOCK / 32 / hz)))
                grid[ch][n.start + i] = [waves.add(wave), period, volume, balance, 0]
                busy[ch][n.start + i] = True
            k += run

    ranked = sorted(notes, key=lambda n: (-n.weight, n.start))
    for n in ranked:
        place(n, 0)
    for layer in range(1, rich + 1):
        for n in ranked:
            if any(len(shape[1]) > layer for shape in instruments[n.wave].shapes):
                place(n, layer)
    return grid, waves, kept, lost


def encode_psg(grid, waves, loop, slack, cents):
    count = len(grid[0])
    stream = bytearray()
    start = 20 + 32*len(waves.data)
    target = 0
    last = [None] * 6    # wave, period, control, balance, noise as last written
    was = [0] * 6
    for f in range(count):
        if f == loop:
            target = start + len(stream)
            # Both the start and the end of the song arrive here: nothing is known.
            last, was = [[None] * 5 for _ in range(6)], [0] * 6
        for ch in range(6):
            now = grid[ch][f]
            old = last[ch]
            level = tidy(now[2], was[ch], slack) if now else 0
            if not level:
                if old is None or old[2] != 0:
                    stream += bytes((16 + ch, 0))
                    last[ch] = [old[0] if old else None, None, 0, None, old[4] if old else 0]
                was[ch] = 0
                continue
            was[ch] = level
            wave, period, _, sides, noise = now
            old = old or [None] * 4 + [0]
            if cents and not noise and old[1] and wave == old[0] and abs(1200 * log2(period / old[1])) < cents:
                period = old[1]
            # The balance has steps of 3 dB: do not flicker between two either.
            held = (old[3] >> 4, old[3] & 15) if old[3] is not None else (99, 99)
            left, right = (h if abs(h - x) < slack else int(round(x)) for h, x in zip(held, sides))
            balance = left << 4 | right
            if ch >= 4 and noise != old[4]:
                stream += bytes((72 + ch, noise))
            fresh = not noise and wave != old[0]
            if fresh:
                stream += bytes((64 + ch, wave))
            flags, values = 0, bytearray()
            if not noise and period != old[1]:
                flags |= 8
                values += period.to_bytes(2, 'little')
            if 128 + level != old[2] or fresh:
                flags |= 16
                values.append(128 + level)
            if balance != old[3]:
                flags |= 32
                values.append(balance)
            if flags:
                stream.append(flags + ch)
                stream += values
            last[ch] = [old[0] if noise else wave, old[1] if noise else period, 128 + level, balance, noise]
        stream.append(128)
    stream.append(255)
    header = struct.pack('<4sBB2xIII', b'FXM2', len(waves.data), loop is not None, start, target, len(stream))
    return fxm3.enc(header + b''.join(waves.data) + stream)


# ---- ADPCM --------------------------------------------------------------

def encode_adpcm(pcm, code):
    """15-bit levels at 31.5 kHz to KING words, with the toolkit's beam search."""
    spc = 4 << code
    pcm = np.pad(pcm, (0, 64 + -(len(pcm) + 64) % spc))
    data = np.rint(pcm.clip(-32767, 32767)).astype('<i2').tobytes()
    # Songs share most of their kit.
    kept = LOG / 'clips' / (hashlib.sha1(data).hexdigest() + f'.{code}')
    if kept.exists():
        return kept.read_bytes()
    out = subprocess.run(['build/king-adpcm-beam', str(code), '--beam', '32'], input=data,
                         stdout=subprocess.PIPE, stderr=subprocess.DEVNULL, check=True).stdout
    out += bytes(len(out) % 2)
    part = kept.with_name(f'{kept.name}.{os.getpid()}')
    part.write_bytes(out)
    part.replace(kept)
    return out


class Clip:
    channel = None

    def __init__(self, key, instrument, fields):
        self.key, self.fields = key, fields
        rate, loop, pcm = instrument.rate, instrument.loop, instrument.pcm
        freq = key[1]
        need = int(fields / 59.7275 * freq) + 1
        if loop >= 0 and need > len(pcm):
            pcm = np.concatenate([pcm, np.tile(pcm[loop:], (need - len(pcm)) // (len(pcm) - loop) + 1)])
        self.source = pcm[:need]
        self.freq = freq
        self.seconds = len(self.source) / freq

    def words(self, code):
        return (int(self.seconds * ADPCM_RATE) + 64 + 63) // (4 << code) + 1 + 255 & ~255

    def render(self, code):
        up, down = int(round(ADPCM_RATE)), int(round(self.freq))
        k = gcd(up, down)
        up, down = up // k, down // k
        while max(up, down) > 4096:
            up, down = (up + 1) // 2, (down + 1) // 2
        x = resample_poly(np.pad(self.source, (32, 32), mode='edge'), up, down)
        x = x[32 * up // down:][:int(self.seconds * ADPCM_RATE)] * 256
        ramp = min(len(x), 256)
        x[-ramp:] *= np.linspace(1, 0, ramp)
        peak = abs(x).max()
        if code:
            # Lift what the coder's interpolation and the output filter take
            # from the top of the band. Nothing lies above the GBA's 5 kHz.
            spectrum = np.fft.rfft(x)
            f = np.fft.rfftfreq(len(x), 1 / ADPCM_RATE)
            hold = np.sinc(f * (1 << code) / ADPCM_RATE)**2
            limit = 6800 if code == 1 else 3700
            spectrum *= np.where(f < limit, np.minimum(1 / np.maximum(hold, .1), 2.5), 0)
            x = np.fft.irfft(spectrum, len(x))
        return x


def volume_step(amount):
    """0..255 of the GBA's envelope to the ADPCM's 1.5 dB steps."""
    return max(0, min(63, round(PCM_HALF + steps(amount / 128)))) if amount else 0


def clip_key(n, instrument):
    """Bends within a clip are lost: use the pitch it has for the longest."""
    return n.wave, int(Counter(n.freq.tolist()).most_common(1)[0][0])


def choose_clips(song, notes, instruments):
    """What becomes samples: everything without a pitch, then as much of what
    a wave imitates badly as the memory holds."""
    room = TITLE_ROOM if song in TITLE_SONGS else RESIDENT_ROOM.get(song, ROOM)
    groups = defaultdict(list)
    for n in notes:
        groups[clip_key(n, instruments[n.wave])].append(n)
    rank = []
    for key, group in groups.items():
        inst = instruments[key[0]]
        fields = max(n.end - n.start for n in group)
        # A held note goes on as a wave after its first half second.
        if inst.loop >= 0:
            fields = min(fields, 30)
        fields = min(fields, int(len(inst.pcm) / key[1] * 59.7275) + 1) if inst.loop < 0 else fields
        clip = Clip(key, inst, fields)
        power = sum(float(n.loud())**2 * min(n.end - n.start, fields) for n in group) * inst.pcm.std()**2
        need = 4 if not inst.shapes else max(0, 1 - inst.fit)
        if inst.shapes and need < .12:
            continue
        rank.append((need * power**.5 / clip.words(1), key, clip))
    rank.sort(key=lambda r: -r[0])
    clips, used = {}, 0
    for value, key, clip in rank:
        if len(clips) == 250:
            break
        size = clip.words(1)
        if used + size > room:
            continue
        used += size
        clips[key] = clip
    return clips


def premix(song, notes, instruments, count):
    """Break beats cut into slices over five voices: mix what sounds together into
    one stream a channel, cut wherever a slice starts, and keep each piece once.
    Pieces for which there is no room lose their softest slices."""
    out, clips, used, unheard = [], {}, 0, 0
    rate = int(round(ADPCM_RATE))
    pieces, rank = [], defaultdict(lambda: [0., 0, None])

    def key(voices, f, ch):
        top = max(v.loud() for v in voices)
        return ch, tuple(sorted((v.wave, int(v.freq[0]), f - v.start, int(round(steps(v.loud() / top) / 2))) for v in voices))

    for ch, tracks in enumerate(PREMIX[song]):
        mine = [n for n in notes if n.track in tracks]
        for n in mine:
            inst = instruments[n.wave]
            n.stop = min(n.end, n.start + int(inst.length / n.freq[0] * 59.7275) + 1) if inst.loop < 0 else n.end
        starts = sorted({n.start for n in mine})
        for a, b in zip(starts, starts[1:] + [count]):
            voices = [n for n in mine if n.start <= a < n.stop]
            top = max(v.loud() for v in voices)
            voices = sorted((v for v in voices if v.loud() > top * .06), key=lambda v: -v.loud())
            b = min(b, max(v.stop for v in voices))
            pieces.append((ch, a, b, voices))
            power = sum(float(v.loud() * instruments[v.wave].pcm.std())**2 for v in voices) * (b - a)
            entry = rank[key(voices, a, ch)]
            entry[0] += power
            entry[1] = max(entry[1], b - a)
            if entry[2] is None or top > entry[2][1]:
                entry[2] = voices, top, a

    def mix(voices, top, a, fields):
        size = int(fields / 59.7275 * rate) + 1
        x = np.zeros(size)
        for v in voices:
            inst = instruments[v.wave]
            pos = ((a - v.start) / 59.7275 + np.arange(size) / rate) * v.freq[0]
            level = np.maximum(v.left, v.right)
            f = np.minimum((np.arange(size) / rate * 59.7275).astype(int) + a - v.start, len(level) - 1)
            x += np.interp(pos, np.arange(len(inst.body)), inst.body, right=0) * level[f] / top
        return x

    size = lambda fields: (int(fields / 59.7275 * ADPCM_RATE) + 127) // 16 + 256 & ~255
    order = sorted(rank, key=lambda k: -rank[k][0]**.5 / size(rank[k][1]))
    alone = {}      # the loudest slice of a piece that found no room, for sure
    for _ in range(6):
        made, used, each = {}, 0, [0, 0]
        for k in [*alone, *order]:
            fields = max(rank[k][1] if k in rank else 0, alone[k][1] if k in alone else 0)
            if k in made or used + size(fields) > PREMIX_ROOM or each[k[0]] == 250:
                continue
            used += size(fields)
            each[k[0]] += 1
            made[k] = fields
        short = False
        for ch, a, b, voices in pieces:
            while voices and key(voices, a, ch) not in made:
                voices = voices[:-1]
            if not voices:
                voices = [v for c, f, _, vs in pieces if (c, f) == (ch, a) for v in vs[:1]]
                k = key(voices, a, ch)
                if k not in alone or alone[k][1] < b - a:
                    alone[k], short = (0, b - a, (voices, voices[0].loud(), a)), True
        if not short:
            break
    for k, fields in made.items():
        made[k] = fields, len(instruments)
        instruments.append(Slice(rate, mix(*(rank[k][2] if k in rank else alone[k][2]), fields)))
    for ch, a, b, voices in pieces:
        while voices and key(voices, a, ch) not in made:
            voices = voices[:-1]
        if not voices:
            unheard += 1
            continue
        fields, wave = made[key(voices, a, ch)]
        end = min(b, a + fields)
        n = Note(a, end, wave, {'key': 60, 'track': 99, 'fixed': 1}, np.full(end - a, float(rate)),
                 *(np.full(end - a, max(int(getattr(v, side)[min(a - v.start, len(v.left) - 1)]) for v in voices)) for side in ('left', 'right')), None)
        n.channel, n.clip, n.weight = ch, (wave, rate), 0
        out.append(n)
        clips[wave, rate] = None
    for (ch, k), (fields, wave) in made.items():
        if (wave, rate) in clips:
            clips[wave, rate] = Clip((wave, rate), instruments[wave], fields)
            clips[wave, rate].channel = ch
    clips = dict(sorted(clips.items(), key=lambda c: c[1].channel))
    rest = [n for n in notes if not any(n.track in t for t in PREMIX[song])]
    return rest, out, clips, unheard


def repeat(events, target):
    """Phrases that came before as calls; the loop starts on an event of its own."""
    out, said, places, i = bytearray(), [], defaultdict(list), 0
    start = 0
    while i < len(events):
        if i == target:
            start = len(out)
        end = target if i < target else len(events) - 1
        best = 0, 0, 0
        for at in places[tuple(events[i:i + 3])]:
            n = size = 0
            while (i + n < end and at + n < len(said) and said[at + n][0] == events[i + n]
                   and size + len(events[i + n]) < 256):
                size += len(events[i + n])
                n += 1
            best = max(best, (size, n, at))
        size, n, at = best
        if size > 5:
            out += struct.pack('<BHB', 0x86, said[at][1], size)
            said.append((None, 0))
            i += n
            continue
        said.append((events[i], len(out)))
        if len(said) > 2:
            places[tuple(e for e, _ in said[-3:])].append(len(said) - 3)
        out += events[i]
        i += 1
    return bytes(out), start


def compile_pcm(frames, loop, notes, instruments, clips):
    """Both ADPCM channels, each note on the one that has least left to say.

    The lane, one byte or more an event:
      00-7F      that many fields and one more
      80+c n l r play clip n on channel c; the player resets it first
      88+c n     the same at the clip's usual volume
      82+c       stop        84+c l r   volume        FF   end or loop
      86 o o n   play n bytes at offset o of the stream again, then go on"""
    count = len(frames)
    # Each channel counts from its own first clip.
    first = sum(clip.channel == 0 for clip in clips.values())
    order = {key: i - (first if clip.channel == 1 else 0) for i, (key, clip) in enumerate(clips.items())}
    taken = [None, None]       # note that sounds on the channel
    plan = [[], []]
    dropped = []

    def remaining(n, f):
        inst = instruments[n.wave]
        if f >= n.end:
            return 0.
        return inst.level((f - n.start) * n.freq[0] / 59.7275) * n.loud() if f < n.end else 0.

    for n in notes:
        rest = [remaining(t, n.start) if t else 0. for t in taken]
        rest = [float('inf') if t and t.start >= n.start else r for t, r in zip(taken, rest)]
        ch = 0 if rest[0] <= rest[1] else 1
        if n.channel is not None:
            ch, rest = n.channel, [0., 0.]
        mine = instruments[n.wave].levels.max() * n.loud()
        if rest[ch] == float('inf') or rest[ch] > mine * 1.5:
            dropped.append(n)
            continue
        if taken[ch] and taken[ch].end > n.start:
            taken[ch].cut = n.start
        n.cut = n.end
        taken[ch] = n
        plan[ch].append(n)
    volume = {}
    for ch in (0, 1):
        for n in plan[ch]:
            n.volumes = [(volume_step(int(l)), volume_step(int(r))) for l, r in zip(n.left, n.right)]
            volume.setdefault(n.clip, Counter())[n.volumes[0]] += 1
    usual = {key: volume[key].most_common(1)[0][0] if key in volume else (0, 0) for key in clips}
    ops = defaultdict(list)
    for ch in (0, 1):
        for n in plan[ch]:
            now = n.volumes[0]
            op = (bytes((0x88 + ch, order[n.clip])) if now == usual[n.clip]
                  else bytes((0x80 + ch, order[n.clip], *now)))
            first = n.start
            ops[first].append((1, op))
            end = min(n.cut, n.end)
            for f in range(first + 1, end):
                v = n.volumes[f - n.start]
                if max(abs(v[0] - now[0]), abs(v[1] - now[1])) >= 2:
                    now = v
                    ops[f].append((0, bytes((0x84 + ch, *now))))
            if n.end == end and n.end < count and n.end - n.start < clips[n.clip].fields:
                ops[n.end].append((-1, bytes((0x82 + ch,))))
    events, target, wait = [], 0, 0

    def flush():
        nonlocal wait
        while wait:
            part = min(wait, 128)
            events.append(bytes((part - 1,)))
            wait -= part

    for f in range(count):
        if f == loop:
            flush()
            target = len(events)
        if ops.get(f):
            flush()
            for _, op in sorted(ops[f], key=lambda o: o[0]):
                events.append(op)
        wait += 1
    flush()
    events.append(b'\xff')
    stream, target = repeat(events, target)
    return stream, target, dropped, usual


def build_song(song, reach=1500):
    frames, loop, raw = read_log(song, reach)
    instruments = [analyse(*w) for w in raw]
    notes = direct_notes(frames)
    # A one-shot that only ever sounds for a moment is a hit, not a note.
    heard = defaultdict(list)
    for n in notes:
        heard[n.wave].append(n)
    for wave, group in heard.items():
        inst = instruments[wave]
        if (inst.loop < 0 and np.median([n.end - n.start for n in group]) <= 12
                and (inst.tonal < .9 or len({clip_key(n, inst) for n in group}) < 3)):
            inst.shapes = []
    slices, unheard = [], 0
    if song in PREMIX:
        notes, slices, clips, unheard = premix(song, notes, instruments, len(frames))
    else:
        # The 1-Up can come anywhere, so it has no clips: all PSG.
        clips = {} if song == ONE_UP else choose_clips(song, notes, instruments)
    sampled = slices
    for n in notes:
        n.clip = clip_key(n, instruments[n.wave])
        n.weight = n.loud() * instruments[n.wave].levels.max()
        if n.clip in clips:
            sampled.append(n)
    lane, target, dropped, usual = compile_pcm(frames, loop, sampled, instruments, clips)
    sampled.sort(key=lambda n: n.start)
    missed = {id(n) for n in dropped}
    tonal = []
    for n in notes:
        # Where the sample ends or loses its channel, a wave takes the note on.
        n.after = 0
        if n.clip in clips and id(n) not in missed:
            n.after = min(n.cut - n.start, clips[n.clip].fields)
            if n.after > n.end - n.start - 4:
                continue
        if instruments[n.wave].shapes:
            tonal.append(n)
    # The longest songs give up second voices, then small steps, for the buffer.
    for rich, slack, cents in ((2, .8, 0), (2, .8, 5), (1, .8, 5), (1, 1.1, 8), (0, .8, 5), (0, 1.1, 8), (0, 1.6, 12), (0, 2.1, 15)):
        grid, waves, kept, lost = compile_psg(frames, loop, tonal, instruments, rich)
        fxm = encode_psg(grid, waves, loop, slack, cents)
        if len(fxm) + len(lane) + 10 * len(clips) + 16 <= CHIP_RAM:
            break
        if loop and slack > 1 and reach > 100:
            return build_song(song, 100)    # what lies before the seam is there twice

    banks, table = [], []
    for code in (1, 2):
        if code == 1 and song in PREMIX:    # these come at 7.9 kHz only
            banks.append(b'')
            table.append([(0, 0)] * len(clips))
            continue
        bank, rows = bytearray(), []
        for clip in clips.values():
            data = encode_adpcm(clip.render(code), code)
            rows.append((len(bank) // 2, len(data) // 2))
            bank += data
            bank += bytes(-len(bank) % 512)
        banks.append(bytes(bank))
        table.append(rows)
    assert len(banks[0]) <= 2 * (TITLE_ROOM if song in TITLE_SONGS else ROOM), (song, len(banks[0]))
    rows = b''.join(struct.pack('<4H2B', *a, *b, *usual[key]) for a, b, key in zip(*table, clips))
    fxm += bytes(-len(fxm) % 4)
    # Clips, offsets of the stream and of its loop, then for each clip its
    # place at both rates and its usual volume.
    # In front, where the clips of channel 1 start.
    head = 6 + len(rows)
    pcm = struct.pack('<HHH', sum(clip.channel == 0 for clip in clips.values()), head, head + target if loop is not None else 0) + rows + lane
    data = fxm + pcm
    unplayed = [n for n in dropped if not instruments[n.wave].shapes]
    note = (f'{song:3} {len(frames):5} fields, loop to {loop}, {len(waves.data):3} waves, {len(clips):3} clips, '
            f'{len(fxm):5} + {len(pcm):4} bytes, KRAM {len(banks[0])//2:5} / {len(banks[1])//2:5} words, '
            f'tonal {100*kept/max(1e-9, kept+lost):3.0f}%, sampled {len(sampled)-len(dropped)}/{len(sampled)}, lost {len(unplayed) + unheard}, detail {rich} {slack} {cents}')
    assert len(data) <= CHIP_RAM, note
    return song, data, len(fxm), banks, note


def loop_ticks(path):
    marks = {}
    for track in mido.MidiFile(path).tracks:
        tick = 0
        for msg in track:
            tick += msg.time
            if msg.type == 'marker':
                marks[msg.text] = tick
    return (marks['['], marks[']']) if ']' in marks else (0, 0)


def log_songs(names, songs):
    (LOG / 'clips').mkdir(parents=True, exist_ok=True)
    args = ['{}:{}:{}'.format(s, *loop_ticks(MIDI / f'{names[s]}.mid')) for s in songs]
    parts = [args[i::8] for i in range(8)]
    for p in [subprocess.Popen(['build/gbasong', str(LOG), *part], stdout=subprocess.DEVNULL) for part in parts if part]:
        assert p.wait() == 0


if __name__ == '__main__':
    names = re.findall(r'song C_DECL\((\w+)\)', (ROOT/'sound/sa2/song_table.inc').read_text())
    songs = [int(s) for s in sys.argv[1:]] or ORDER + CHIP_ONLY
    log_songs(names, songs)
    bank, rows = bytearray(), []
    largest, resident = 0, {}
    with ProcessPoolExecutor(os.cpu_count()) as pool:
        for song, data, pcm, banks, note in pool.map(build_song, songs):
            print(note, names[song], flush=True)
            if song in RESIDENT:
                resident[song] = data
            sectors = [(len(x) + 2047) // 2048 for x in (data, *banks)]
            largest = max(largest, sectors[0])
            rows.append(f'    {{ {song}, {len(bank)//2048}, {pcm}, {sectors[0]}, {{ {sectors[1]}, {sectors[2]} }} }}, /* {names[song]} */')
            for x, n in zip((data, *banks), sectors):
                bank += x.ljust(n * 2048, b'\0')
    Path('build/chip.bin').write_bytes(bank)
    Path('build/chip.h').write_text(f'#define CHIP_SECTORS {largest}\n'
        + ''.join(f'enum {{ CHIP_{name} = {song} }};\n'
                  f'static const unsigned char chip_{name.lower()}[] __attribute__((aligned(4))) = {{\n    '
                  + ', '.join(map(str, resident[song])) + '\n};\n' for song, name in RESIDENT.items())
        + ''.join(f'enum {{ CHIP_{name} = {song} }};\n' for song, name in SPECIAL.items())
        + '/* The song and its ADPCM lane at `pcm`, then the clips at 15.7 and 7.9 kHz. */\n'
        'static const struct { u16 song, sector, pcm; u8 count, clips[2]; } chip_tracks[] = {\n'
        + '\n'.join(rows) + '\n};\n')
