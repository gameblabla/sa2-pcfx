"""Generate offline PC-FX CD-DA music WAVs and HuC6230 ADPCM SFX bank from SA2 MIDIs."""
from pathlib import Path
from struct import pack
import subprocess
import tempfile

SOUNDFONT = '/usr/share/soundfonts/FluidR3_GM.sf2'
MIDI_DIR = Path('../../sound/sa2/songs/midi')
MUSIC_DIR = Path('music')
ADPCM_RATE = 15734
ADPCM_MAX_BYTES = 0x0E000 * 2  # KRAM Page 0 0x12000..0x1FFFF = 112 KiB

# Sorted CD-DA music tracks (track 3 onward on the mastered disc).
MUSIC_TRACKS = [
    (1,  '01_intro',            'mus_intro.mid',               25),
    (2,  '02_title',            'mus_title_fanfare.mid',       12),
    (3,  '03_charsel',          'mus_character_selection.mid', 25),
    (4,  '04_coursesel',        'mus_ta_course_selection.mid', 25),
    (7,  '05_timeattack',       'mus_time_attack_menu.mid',    25),
    (9,  '06_options',          'mus_options.mid',             25),
    (66, '07_multiplayer',      'mus_vs_select_pak_mode.mid',  25),
    (13, '08_leaf_forest_1',    'mus_leaf_forest__act_1.mid',  30),
    (14, '09_leaf_forest_2',    'mus_leaf_forest__act_2.mid',  30),
    (15, '10_hot_crater',       'mus_hot_crater__act_1.mid',   25),
    (17, '11_music_plant',      'mus_music_plant__act_1.mid',  25),
    (19, '12_ice_paradise',     'mus_ice_paradise__act_1.mid', 25),
    (21, '13_sky_canyon',       'mus_sky_canyon__act_1.mid',   25),
    (23, '14_techno_base',      'mus_techno_base__act_1.mid',  25),
    (25, '15_egg_utopia',       'mus_egg_utopia__act_1.mid',   25),
    (32, '16_boss',             'mus_boss.mid',                25),
    (51, '17_special_stage',    'mus_special_stage.mid',       25),
    (41, '18_game_over',        'mus_game_over.mid',           10),
]

# Core ADPCM sound effects (voice 0 = player/UI, voice 1 = world/rings/enemies).
SFX_LIST = [
    (102, 'ring',       'se_ring.mid',              0.45, 1),
    (106, 'select',     'se_select.mid',            0.35, 0),
    (107, 'return',     'se_return.mid',            0.30, 0),
    (108, 'cursor',     'se_menu_cursor_move.mid',  0.20, 0),
    (109, 'spin_atk',   'se_spin_attack.mid',       0.35, 0),
    (110, 'spin_dash',  'se_spin_dash_release.mid', 0.45, 0),
    (116, 'jump',       'se_jump.mid',              0.35, 0),
    (118, 'rings_lost', 'se_rings_lost.mid',        0.65, 1),
    (119, 'life_lost',  'se_life_lost.mid',         0.65, 0),
    (138, 'itembox',    'se_itembox.mid',           0.40, 1),
    (142, 'pause',      'se_pause_screen.mid',      0.30, 0),
    (144, 'explosion',  'se_144.mid',               0.45, 1),
    (152, 'checkpoint', 'se_checkpoint.mid',        0.55, 1),
    (153, 'spring',     'se_spring.mid',            0.40, 1),
]

# HuC6230 / PC-FX ADPCM step table (identical to pcfxemu soundbox.c).
STEP_TABLE = [
    16, 17, 19, 21, 23, 25, 28, 31, 34, 37, 41, 45, 50, 55, 60, 66,
    73, 80, 88, 97, 107, 118, 130, 143, 157, 173, 190, 209, 230, 253, 279, 307,
    337, 371, 408, 449, 494, 544, 598, 658, 724, 796, 876, 963, 1060, 1166, 1282, 1411,
    1552,
]
STEP_SHIFT = [-1, -1, -1, -1, 2, 4, 6, 8]


def encode_king_adpcm(pcm_s16):
    """Encode signed 16-bit mono PCM into HuC6230 4-bit ADPCM words (nibble order 0,4,8,12)."""
    pred = 0
    step_idx = 0
    codes = []
    for raw in pcm_s16:
        # Target predictor range is [-0x4000, 0x3fff].
        target = max(-0x4000, min(0x3fff, raw >> 1))
        step = STEP_TABLE[step_idx]
        diff = target - pred
        sign = 0
        if diff < 0:
            sign = 8
            diff = -diff
        mag = min(7, int((diff + step // 8) // (step / 4.0) if False else (diff * 4) // step))
        # Exact hardware delta for step_size: step * (mag * 2 + 1) // 8.
        best_code = 0
        best_err = 1 << 30
        best_pred = pred
        best_idx = step_idx
        for s in (0, 8):
            for m in range(8):
                delta = (step * (m + 1)) >> 1
                p2 = pred - delta if s else pred + delta
                if p2 < -0x4000:
                    p2 = -0x4000
                elif p2 > 0x3fff:
                    p2 = 0x3fff
                err = abs(target - p2)
                if err < best_err:
                    best_err = err
                    best_code = s | m
                    best_pred = p2
                    best_idx = max(0, min(48, step_idx + STEP_SHIFT[m]))
        pred = best_pred
        step_idx = best_idx
        codes.append(best_code)
    while len(codes) % 4:
        codes.append(0)
    words = bytearray()
    for i in range(0, len(codes), 4):
        w = codes[i] | (codes[i + 1] << 4) | (codes[i + 2] << 8) | (codes[i + 3] << 12)
        words.extend(pack('<H', w))
    return bytes(words)


def render_midi_to_wav(mid_path, out_wav, sample_rate):
    subprocess.check_call(
        ['fluidsynth', '-ni', '-q', '-F', str(out_wav), '-r', str(sample_rate), SOUNDFONT, str(mid_path)],
        stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL,
    )


def build_music(tmp):
    MUSIC_DIR.mkdir(exist_ok=True)
    for old in MUSIC_DIR.glob('*.wav'):
        old.unlink()
    cdda_map = []
    for idx, (song_id, name, mid_name, max_sec) in enumerate(MUSIC_TRACKS):
        track_num = idx + 3  # track 1 = warning, track 2 = data, track 3+ = CD-DA
        src_mid = MIDI_DIR / mid_name
        assert src_mid.exists(), src_mid
        raw_wav = tmp / f'{name}.raw.wav'
        out_wav = MUSIC_DIR / f'{name}.wav'
        render_midi_to_wav(src_mid, raw_wav, 44100)
        fade_start = max(1, max_sec - 2)
        subprocess.check_call([
            'ffmpeg', '-y', '-i', str(raw_wav),
            '-t', str(max_sec),
            '-af', f'afade=t=out:st={fade_start}:d=2,volume=0.85',
            '-ar', '44100', '-ac', '2', '-c:a', 'pcm_s16le',
            str(out_wav),
        ], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        cdda_map.append(f'    {{ {song_id}, {track_num} }}, /* {name} */')
        print(f'CD-DA track {track_num:2d}: {name}.wav ({out_wav.stat().st_size // 1024} KiB)')
    return cdda_map


def build_sfx(tmp):
    bank = bytearray()
    sfx_map = []
    for song_id, name, mid_name, max_sec, voice in SFX_LIST:
        src_mid = MIDI_DIR / mid_name
        assert src_mid.exists(), src_mid
        raw_wav = tmp / f'sfx_{name}.raw.wav'
        pcm_path = tmp / f'sfx_{name}.pcm'
        render_midi_to_wav(src_mid, raw_wav, ADPCM_RATE)
        subprocess.check_call([
            'ffmpeg', '-y', '-i', str(raw_wav),
            '-t', str(max_sec),
            '-ar', str(ADPCM_RATE), '-ac', '1', '-f', 's16le',
            str(pcm_path),
        ], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        pcm_bytes = pcm_path.read_bytes()
        import array
        samples = array.array('h')
        samples.frombytes(pcm_bytes)
        adp = encode_king_adpcm(samples)
        # Align each sample start to 256 words (512 bytes) for HuC6230 SAL register.
        start_word = len(bank) // 2
        word_count = len(adp) // 2
        bank.extend(adp)
        pad = (-len(bank)) % 512
        bank.extend(bytes(pad))
        sfx_map.append(f'    {{ {song_id}, {start_word}u, {word_count}u, {voice} }}, /* {name} */')
        print(f'ADPCM sfx {name:10s}: id={song_id} start={start_word} words={word_count}')
    # Sector-align entire bank for CD read into KRAM Page 0 (0x12000).
    bank.extend(bytes((-len(bank)) % 2048))
    assert len(bank) <= ADPCM_MAX_BYTES, f'SFX bank {len(bank)} > {ADPCM_MAX_BYTES}'
    Path('build/sfx.bin').write_bytes(bank)
    print(f'build/sfx.bin: {len(bank)} bytes ({len(bank)//2}/{ADPCM_MAX_BYTES//2} words)')
    return sfx_map, len(bank)


def main():
    with tempfile.TemporaryDirectory() as td:
        tmp = Path(td)
        cdda_map = build_music(tmp)
        sfx_map, sfx_bytes = build_sfx(tmp)
    Path('build/audio_map.h').write_text(
        f'#define SFX_BANK_BYTES {sfx_bytes}u\n'
        'static const struct { u16 song_id; u8 track; } cdda_tracks[] = {\n'
        + '\n'.join(cdda_map) + '\n};\n'
        'static const struct { u16 song_id; u32 start_word, word_count; u8 voice; } sfx_table[] = {\n'
        + '\n'.join(sfx_map) + '\n};\n'
    )


if __name__ == '__main__':
    main()
