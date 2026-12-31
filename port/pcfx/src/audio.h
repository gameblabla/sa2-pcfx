#pragma once
#include <eris/cdda.h>
#include <pcfx/sound.h>
#include "audio_map.h"
#include "chip.h"
#include "pe_soundbox.h"
#ifndef BINARY_LBA_CHIP_BIN
#define BINARY_LBA_CHIP_BIN 0
#endif
static unsigned chip_mode, chip_song;
static unsigned chip_clips;         /* the song whose samples KRAM holds */
static u8 chip_data[CHIP_SECTORS * 2048] __attribute__((aligned(4)));
#include "sfx.h"
#include "kram_map.h"

#ifndef BINARY_LBA_SFX_BIN
#define BINARY_LBA_SFX_BIN 0
#endif

static unsigned audio_bank, audio_rate;
static struct {
    unsigned next, end, wait, song;
    unsigned phrase, left;          /* words that several programs share */
} audio_psg[6];

static int audio_psg_busy(unsigned ch)
{
    return audio_psg[ch].left || audio_psg[ch].next < audio_psg[ch].end;
}
static unsigned audio_pcm[2];      /* song of the effect, or: */
enum { AUDIO_PCM_MUSIC = 0xffff };

enum {
    SA2_CDDA_VOLUME = 48
};

static int audio_cdda_ok;
static unsigned audio_music_song;
static int audio_sfx_ok;
static unsigned audio_last_ring_field = -3u;

static inline void audio_king_reg16(u16 reg, u16 val)
{
    __asm__ volatile ("out.h %0,0x600[r0]\n out.h %1,0x604[r0]"
                      : : "r"(reg), "r"(val) : "memory");
}

static inline void audio_king_reg32(u16 reg, u32 val)
{
    __asm__ volatile ("out.h %0,0x600[r0]\n out.w %1,0x604[r0]"
                      : : "r"(reg), "r"(val) : "memory");
}

/* R53 acknowledges both end flags. Never re-enable a finished one-shot
 * when updating the shared R50 transfer mask for the other channel. */
static void audio_pcm_status(void)
{
    unsigned status;
    __asm__ volatile ("out.h %1,0x600[r0]\n in.h 0x604[r0],%0"
                      : "=r"(status) : "r"(0x53) : "memory");
    if (status & 1) audio_pcm[0] = 0;
    if (status & 4) audio_pcm[1] = 0;
}

static void audio_pcm_enable(void)
{
    audio_king_reg16(0x50, (audio_rate << 2)
                      | !!audio_pcm[0] | (!!audio_pcm[1] << 1));
}

static void audio_psg_tick(unsigned ch)
{
    if (!audio_psg_busy(ch)) {
        pe_soundbox_effect(ch, 0);
        return;
    }
    if (audio_psg[ch].wait) {
        audio_psg[ch].wait--;
        return;
    }
    unsigned command;
    if (!audio_psg[ch].left) {
        command = psg_writes[audio_psg[ch].next++];
        if (command >= 0xc000) {
            audio_psg[ch].left = command & 0x3fff;
            audio_psg[ch].phrase = psg_writes[audio_psg[ch].next++];
        }
    }
    if (audio_psg[ch].left) {
        audio_psg[ch].left--;
        command = psg_writes[audio_psg[ch].phrase++];
    }
    if (command & 0x8000) {
        audio_psg[ch].wait = (command & 0x7fff) - 1;
        return;
    }
    unsigned freq = psg_dividers[command & 1023], volume = command >> 10;
    psg_set_channel(ch);
    if (ch >= 4) psg_set_noise(freq, 1);
    else psg_set_freq(freq);
    psg_set_volume(volume, !!volume, 0);
}

#include "chip_pcm.h"

/* Invincibility, drowning, the 1-Up and the special stages' jingles play over the
 * music, which stays loaded: the CD-DA track runs on in silence, and a chiptune
 * waits at its place. */
void eris_cdda_music_cue(u8 track, int loop);
void eris_cdda_music_release(void);
enum { AUDIO_SPECIAL_BYTES = 3 * 2048 };
static u8 *audio_special;           /* a special stage's jingles, while it lasts */
static unsigned audio_covered;      /* the music under the special stages' jingle */
static unsigned audio_cued;         /* the CD-DA track that waits for its start */
static unsigned audio_jingle;
static PeBoxPlace audio_jingle_place;
static __typeof__(chip_lane) audio_jingle_lane;     /* the music's, set aside */
static unsigned audio_jingle_kram;
/* Where each resident jingle's clips are, and the rate they were loaded at. */
enum { JINGLE_SAMPLED = 4 };
static unsigned audio_jingle_clips[JINGLE_SAMPLED], audio_jingle_half = ~0u;
static const u16 audio_jingle_songs[JINGLE_SAMPLED] = { CHIP_INVINCIBILITY, CHIP_DROWNING, CHIP_FANFARE, CHIP_ACHIEVEMENT };

/* Assert reset across -HSYNC. Reset the common nibble phase only
 * when idle, otherwise preserve the other channel's predictor. */
static void audio_pcm_reset(void)
{
    audio_pcm_enable();
    adpcm_set_control(audio_rate, 1, 1, !audio_pcm[0], !audio_pcm[1]);
}

/* The music leaves a channel to an effect until that has ended. */
static void chip_pcm_arm(unsigned ch)
{
    audio_pcm_status();
    if (audio_pcm[ch] && audio_pcm[ch] != AUDIO_PCM_MUSIC) {
        chip_lane.next[ch] = 0;
        return;
    }
    audio_pcm[ch] = 0;
    audio_pcm_reset();
}

static void chip_pcm_volume(unsigned ch, unsigned left, unsigned right)
{
    if (audio_pcm[ch] == AUDIO_PCM_MUSIC) adpcm_set_volume(ch, left, right);
}

static void chip_pcm_stop(unsigned ch)
{
    audio_pcm_status();
    if (audio_pcm[ch] != AUDIO_PCM_MUSIC) return;
    audio_pcm[ch] = 0;
    audio_pcm_enable();
    adpcm_set_volume(ch, 0, 0);
}

static unsigned chip_kram;

static void chip_pcm_play(unsigned ch, unsigned start, unsigned words, unsigned left, unsigned right)
{
    unsigned reg = 0x58 + 4 * ch, addr = chip_kram + start;
    audio_king_reg16(reg, addr >> 8);
    audio_king_reg32(reg + 1, addr + words - 1);
    adpcm_set_volume(ch, left, right);
    audio_pcm_status();
    audio_pcm[ch] = AUDIO_PCM_MUSIC;
}

static void chip_music_stop(void)
{
    pe_soundbox_stop();
    chip_lane_stop();
    chip_pcm_stop(0);
    chip_pcm_stop(1);
    chip_song = 0;
}

/* From the disc to KRAM through a buffer of whole sectors. */
static COLD int audio_stage(unsigned lba, unsigned sectors, unsigned kram, u8 *buffer, unsigned room)
{
    while (sectors) {
        unsigned part = sectors < room ? sectors : room;
        if (!load_bank(lba, buffer, buffer + part * 2048)) return 0;
        upload(kram, (const u16 *)buffer, part * 2048);
        lba += part;
        kram += part * 1024;
        sectors -= part;
    }
    return 1;
}

static unsigned audio_sfx_addr(void)
{
    return audio_bank >= SFX_MENU_LOW ? KRAM_LOW_ADPCM_ADDR : KRAM_ADPCM_ADDR;
}

static COLD void audio_switch_bank(unsigned bank, u8 *buffer, unsigned room)
{
    if (audio_sfx_ok && bank == audio_bank) return;
    /* The samples may lie where the bank goes, or have the other rate. */
    chip_lane_stop();
    chip_clips = 0;
    audio_sfx_ok = 0;
    audio_bank = bank;
    audio_rate = sfx_banks[bank].rate;
    audio_pcm[0] = audio_pcm[1] = 0;
    audio_pcm_enable();
    adpcm_set_control(audio_rate, 1, 1, 1, 1);
    if (!BINARY_LBA_SFX_BIN || audio_sfx_addr() + sfx_banks[bank].sectors * 1024u > KRAM_ADPCM_ADDR + KRAM_ADPCM_WORDS) return;
    if (!audio_stage(BINARY_LBA_SFX_BIN + sfx_banks[bank].sector, sfx_banks[bank].sectors, audio_sfx_addr(), buffer, room)) return;
    audio_king_reg16(0x51, 0);
    audio_king_reg16(0x52, 0);
    audio_sfx_ok = 1;
}

/* Only switch while level_start is free for staging a CD read. */
static void audio_load_bank(unsigned bank)
{
    audio_switch_bank(bank, level_start, 64);
}

static COLD void audio_init(void)
{
    audio_cdda_ok = eris_cdda_music_init() && eris_cdda_first_track() > 0;
    if (audio_cdda_ok) eris_cdda_music_set_volume(SA2_CDDA_VOLUME);

    pe_soundbox_init();
    psg_set_main_volume(14, 14);
}

static void audio_play_sample(unsigned i)
{
    unsigned ch = pcm_table[i].channel;
    unsigned reg = 0x58 + 4 * ch;
    unsigned addr = audio_sfx_addr() + pcm_table[i].start;
    unsigned vol = pcm_table[i].volume;
    audio_pcm_status();
    audio_pcm[ch] = 0;
    audio_pcm_reset();
    audio_king_reg16(reg, addr >> 8);
    audio_king_reg32(reg + 1, addr + pcm_table[i].words - 1);
    adpcm_set_volume(ch, vol, vol);
    for (volatile int hold = 0; hold < 600; hold++) {}
    audio_pcm_status();
    audio_pcm[ch] = pcm_table[i].song;
    adpcm_set_control(audio_rate, 1, 1, 0, 0);
    audio_pcm_enable();
}

static void audio_jingle_end(void)
{
    if (!audio_jingle) return;
    audio_jingle = 0;
    pe_soundbox_stop();
    chip_pcm_stop(0);
    chip_pcm_stop(1);
    chip_lane = audio_jingle_lane;
    chip_kram = audio_jingle_kram;
    if (chip_song) pe_soundbox_start(chip_data, &audio_jingle_place, 2);
    else if (audio_cdda_ok) eris_cdda_music_set_volume(SA2_CDDA_VOLUME);
}

static const u8 *audio_jingle_data(unsigned song)
{
    return song == CHIP_ONE_UP ? chip_one_up : song == CHIP_DROWNING ? chip_drowning
        : song == CHIP_INVINCIBILITY ? chip_invincibility : song == CHIP_FANFARE ? chip_fanfare
        : song == CHIP_VS_SUCCESS ? chip_vs_success : song == CHIP_VS_MISS ? chip_vs_miss
        : audio_special && song == CHIP_ACHIEVEMENT ? audio_special
        : audio_special && song == CHIP_CHAOS_EMERALD ? audio_special + 2048 : 0;
}

static void audio_jingle_start(unsigned song)
{
    audio_jingle_end();
    if (chip_song) pe_soundbox_place(&audio_jingle_place);
    else if (audio_cdda_ok) eris_cdda_music_set_volume(0);
    chip_pcm_stop(0);
    chip_pcm_stop(1);
    audio_jingle_lane = chip_lane;
    audio_jingle_kram = chip_kram;
    chip_lane_stop();
    audio_jingle = song;
    pe_soundbox_start(audio_jingle_data(song), 0, 2);
    unsigned half = audio_rate == 2;
    if (!audio_sfx_ok || audio_jingle_half != half) return;
    for (unsigned n = 0; n < JINGLE_SAMPLED; n++)
        for (unsigned i = 0; i < sizeof chip_tracks / sizeof chip_tracks[0]; i++) {
            if (song != audio_jingle_songs[n] || chip_tracks[i].song != song || !audio_jingle_clips[n]) continue;
            chip_kram = audio_jingle_clips[n];
            chip_lane_start(audio_jingle_data(song) + chip_tracks[i].pcm, half);
        }
}

// The game asks for its music again: the loaded one may still be running.
void PcfxAudioResume(void) { audio_jingle_end(); }

/* Zero is the dummy song, reserved here for m4aMPlayAllStop. */
static void audio_stop_psg(unsigned song)
{
    for (unsigned ch = 0; ch < 6; ch++) {
        if ((!song || audio_psg[ch].song == song) && audio_psg_busy(ch)) {
            audio_psg[ch].next = audio_psg[ch].end;
            audio_psg[ch].left = 0;
            psg_set_channel(ch);
            psg_set_volume(0, 0, 0);
        }
    }
}

void PcfxAudioStop(unsigned song)
{
    if (!song || song == audio_jingle) audio_jingle_end();
    if (audio_music_song && (!song || song == audio_music_song)) {
        if (chip_song) chip_music_stop();
        else eris_cdda_music_stop();
        audio_music_song = audio_cued = 0;
    }
    audio_stop_psg(song);
    if (!audio_sfx_ok) return;
    for (unsigned ch = 0; ch < 2; ch++) {
        if (!song || audio_pcm[ch] == song) {
            audio_pcm_status();
            audio_pcm[ch] = 0;
            audio_pcm_enable();
            adpcm_set_volume(ch, 0, 0);
        }
    }
}

/* A pending CD seek counts as active playback. Continuous effects
 * such as grinding still have a running SoundBox program across game ticks. */
int PcfxAudioPlaying(unsigned song)
{
    if (song && song == audio_jingle) return !pe_soundbox_over();
    if (song && song == audio_music_song) return chip_song ? !pe_soundbox_over() : !eris_cdda_music_over();
    for (unsigned ch = 0; ch < 6; ch++)
        if (audio_psg[ch].song == song && audio_psg_busy(ch)) return 1;
    if (audio_sfx_ok && song && (audio_pcm[0] == song || audio_pcm[1] == song)) {
        audio_pcm_status();
        return audio_pcm[0] == song || audio_pcm[1] == song;
    }
    return 0;
}

// A stage load: fetch the jingles' clips while the drive is ours anyway.
static COLD void audio_jingle_load(u8 *special, int wanted)
{
    audio_jingle_end();
    audio_special = 0;
    audio_jingle_half = ~0u;
    if (!audio_sfx_ok || !BINARY_LBA_CHIP_BIN) return;
    if (chip_song) { chip_music_stop(); audio_music_song = 0; } // chip_data stages
    if (!wanted) return;
    unsigned half = audio_rate == 2, kram = KRAM_JINGLE_ADDR;
    for (unsigned n = 0; n < JINGLE_SAMPLED; n++) {
        audio_jingle_clips[n] = 0;
        unsigned fanfare = audio_jingle_songs[n] == CHIP_FANFARE;
        if ((audio_jingle_songs[n] == CHIP_ACHIEVEMENT) != !!special) continue;
        if (fanfare && !PcfxLocal) continue; // The objects' patterns are there.
        for (unsigned i = 0; i < sizeof chip_tracks / sizeof chip_tracks[0]; i++) {
            if (chip_tracks[i].song != audio_jingle_songs[n]) continue;
            unsigned sectors = chip_tracks[i].clips[half];
            unsigned at = fanfare ? KRAM_FANFARE_ADDR : kram;
            unsigned end = fanfare ? KRAM_FANFARE_ADDR + KRAM_FANFARE_WORDS : KRAM_JINGLE_ADDR + KRAM_JINGLE_WORDS;
            if (at + sectors * 1024 > end
                || !audio_stage(BINARY_LBA_CHIP_BIN + chip_tracks[i].sector + chip_tracks[i].count
                                + (half ? chip_tracks[i].clips[0] : 0), sectors, at, chip_data, CHIP_SECTORS))
                return;
            audio_jingle_clips[n] = at;
            if (!fanfare) kram += sectors * 1024;
        }
    }
    audio_jingle_half = half;
    if (!special) return;
    for (unsigned i = 0; i < sizeof chip_tracks / sizeof chip_tracks[0]; i++) {
        unsigned emerald = chip_tracks[i].song == CHIP_CHAOS_EMERALD;
        if (!emerald && chip_tracks[i].song != CHIP_ACHIEVEMENT) continue;
        u8 *program = special + emerald * 2048;
        if (chip_tracks[i].count > 1 + emerald
            || !load_bank(BINARY_LBA_CHIP_BIN + chip_tracks[i].sector, program, program + chip_tracks[i].count * 2048)) return;
    }
    audio_special = special;
}

/* The chiptunes that can start during play, read with the stage: a read would stop
 * the raster effects and hold the game. The clips wait in spare KRAM or, if they do
 * not fit there, in RAM. */
enum { READY_SONGS = 4 };
static struct { unsigned song, kram; const u8 *program, *clips; } audio_ready[READY_SONGS];
static unsigned audio_ready_count, audio_ready_half;
static unsigned chip_room = CHIP_SECTORS;   /* chip_data's sectors below the waiting programs */

typedef struct { unsigned at, end; } AudioSpace;

/* The next screen may take their memory. */
static COLD void audio_forget_ready(void)
{
    if (audio_ready_count && chip_song && !chip_clips) {
        chip_lane_stop();
        chip_pcm_stop(0);
        chip_pcm_stop(1);
    }
    audio_ready_count = 0;
    chip_room = CHIP_SECTORS;
}

static int audio_cdda_index(unsigned song_id);

static COLD void audio_load_ready(const u8 *songs, AudioSpace *kram, unsigned spaces, u8 *ram, u8 *ram_end)
{
    audio_forget_ready();
    if (!audio_sfx_ok || !BINARY_LBA_CHIP_BIN) return;
    unsigned half = audio_ready_half = audio_rate == 2;
    for (; *songs && audio_ready_count < READY_SONGS; songs++) {
        /* Clear and result songs are numbered from 401. Bytes hold them from 201. */
        unsigned song = *songs > 200 ? *songs + 200u : *songs, i = 0, s = 0;
        if (audio_cdda_index(song) >= 0) continue;
        while (i < sizeof chip_tracks / sizeof chip_tracks[0] && chip_tracks[i].song != song) i++;
        if (i == sizeof chip_tracks / sizeof chip_tracks[0]) continue;
        unsigned lba = BINARY_LBA_CHIP_BIN + chip_tracks[i].sector, count = chip_tracks[i].count;
        unsigned sectors = chip_tracks[i].clips[half];
        u8 *program = ram, *clips = 0;
        unsigned room = chip_room;
        if (ram + count * 2048 <= ram_end) ram += count * 2048;
        else if (room > count) program = chip_data + (room -= count) * 2048;
        else continue;
        while (s < spaces && kram[s].at + sectors * 1024 > kram[s].end) s++;
        if (s < spaces) {
            if (!audio_stage(lba + count + (half ? chip_tracks[i].clips[0] : 0), sectors, kram[s].at, chip_data, room)) return;
        } else {
            clips = ram;
            if (ram + sectors * 2048 > ram_end) continue;
            ram += sectors * 2048;
            if (!load_bank(lba + count + (half ? chip_tracks[i].clips[0] : 0), clips, ram)) return;
        }
        if (!load_bank(lba, program, program + count * 2048)) return;
        chip_room = room;
        audio_ready[audio_ready_count].song = song;
        audio_ready[audio_ready_count].kram = s < spaces ? kram[s].at : 0;
        audio_ready[audio_ready_count].program = program;
        audio_ready[audio_ready_count++].clips = clips;
        if (s < spaces) kram[s].at += sectors * 1024;
    }
}

static COLD int chip_play_ready(unsigned i)
{
    unsigned song = chip_tracks[i].song, count = chip_tracks[i].count, n = 0;
    while (n < audio_ready_count && audio_ready[n].song != song) n++;
    if (n == audio_ready_count || audio_ready_half != (audio_rate == 2) || count > chip_room) return 0;
    chip_music_stop();
    /* The next screen takes the program's place, and may do so before the song ends. */
    memcpy(chip_data, audio_ready[n].program, count * 2048);
    chip_clips = 0;
    chip_kram = audio_ready[n].kram;
    if (audio_ready[n].clips) {
        chip_kram = KRAM_MUSIC_ADDR;
        upload(chip_kram, (const u16 *)audio_ready[n].clips, chip_tracks[i].clips[audio_ready_half] * 2048);
        chip_clips = song;
    }
    if (!pe_soundbox_start(chip_data, 0, 2)) return 0;
    chip_lane_start(chip_data + chip_tracks[i].pcm, audio_ready_half);
    audio_music_song = chip_song = song;
    return 1;
}

static COLD void chip_play(unsigned i)
{
    if (chip_play_ready(i)) return;
    unsigned song = chip_tracks[i].song, title = song == 1 || song == 2;
    unsigned lba = BINARY_LBA_CHIP_BIN + chip_tracks[i].sector, count = chip_tracks[i].count;
    if (!BINARY_LBA_CHIP_BIN) return;
    chip_music_stop();
    /* Techno Base only comes at 7.9 kHz; the Sound Test plays it as well. */
    if (!chip_tracks[i].clips[0] && audio_rate != 2)
        audio_switch_bank(audio_bank == SFX_MENU ? SFX_MENU_LOW : SFX_STAGE_LOW, chip_data, chip_room);
    else if (chip_tracks[i].clips[0] && audio_bank == SFX_MENU_LOW)
        audio_switch_bank(SFX_MENU, chip_data, chip_room);
    unsigned half = audio_rate == 2, sectors = chip_tracks[i].clips[half];
    int sampled = audio_sfx_ok && (!title || audio_bank == SFX_MENU);
    if (count > chip_room) audio_forget_ready();
    if (sampled) chip_kram = title ? KRAM_TITLE_MUSIC_ADDR : KRAM_MUSIC_ADDR;
    if (sampled && chip_clips != song) {
        chip_clips = 0;
        sampled = audio_stage(lba + count + (half ? chip_tracks[i].clips[0] : 0), sectors,
                              chip_kram, chip_data, chip_room);
        if (sampled) chip_clips = song;
    }
    if (!load_bank(lba, chip_data, chip_data + count * 2048) || !pe_soundbox_start(chip_data, 0, 2)) return;
    if (sampled) chip_lane_start(chip_data + chip_tracks[i].pcm, half);
    audio_music_song = chip_song = song;
}

static int audio_cdda_index(unsigned song_id)
{
    if (!chip_mode && audio_cdda_ok)
        for (unsigned i = 0; i < sizeof cdda_tracks / sizeof cdda_tracks[0]; i++)
            if (cdda_tracks[i].song_id == song_id) return (int)i;
    return -1;
}

/* The game knows what follows the jingle: let the drive seek under it. */
void PcfxAudioCue(unsigned song_id)
{
    int i = audio_cdda_index(song_id);
    if (i < 0 || !audio_jingle || chip_song || song_id == audio_music_song) return;
    if (cdda_tracks[i].track > eris_cdda_last_track()) return;
    eris_cdda_music_cue(cdda_tracks[i].track, cdda_tracks[i].loop);
    audio_music_song = audio_cued = song_id;
}

void PcfxAudioTrigger(unsigned song_id)
{
    if (audio_jingle_data(song_id)) {
        /* The emerald's comes after the stage's music has ended. */
        if (song_id == CHIP_CHAOS_EMERALD && audio_music_song) PcfxAudioStop(audio_music_song);
        audio_jingle_start(song_id);
        audio_covered = song_id == CHIP_ACHIEVEMENT ? audio_music_song : 0;
        return;
    }
    if (audio_music_song == song_id && (audio_cued == song_id || audio_covered == song_id)) {
        /* Ready, or still running under the jingle: no seek and no read. */
        audio_jingle_end();
        if (audio_cued) eris_cdda_music_release();
        audio_cued = audio_covered = 0;
        return;
    }
    int cdda = audio_cdda_index(song_id);
    if (cdda >= 0 && cdda_tracks[cdda].track <= eris_cdda_last_track()) {
        audio_jingle_end();
        chip_music_stop();
        audio_music_song = song_id;
        audio_cued = audio_covered = 0;
        eris_cdda_music_play(cdda_tracks[cdda].track, cdda_tracks[cdda].loop);
        return;
    }
    for (unsigned i = 0; i < sizeof chip_tracks / sizeof chip_tracks[0]; i++) {
        if (chip_tracks[i].song != song_id) continue;
        audio_jingle_end();
        if (audio_music_song) PcfxAudioStop(audio_music_song);
        chip_play(i);
        return;
    }
    for (unsigned i = 0; i < sizeof psg_table / sizeof psg_table[0]; i++) {
        if (psg_table[i].song != song_id) continue;
        unsigned ch = psg_table[i].channel;
        pe_soundbox_effect(ch, 1);
        psg_set_channel(ch);
        psg_set_balance(15, 15);
        psg_set_volume(0, 0, 1);
        psg_set_volume(0, 0, 0);
        if (ch < 4) {
            /* A 75% pulse is a 25% one upside down and sounds the same, but its
             * level is far from a silent channel's: the console thumps. */
            static const u8 widths[] = {4, 8, 16, 8};
            for (unsigned j = 0; j < 32; j++) psg_waveform_data(j < widths[ch] ? 31 : 0);
        }
        audio_psg[ch].song = song_id;
        audio_psg[ch].next = psg_table[i].first;
        audio_psg[ch].end = psg_table[i].first + psg_table[i].count;
        audio_psg[ch].wait = audio_psg[ch].left = 0;
        audio_psg_tick(ch);
    }
    if (!audio_sfx_ok) return;
    for (unsigned i = sfx_banks[audio_bank].first; i < sfx_banks[audio_bank].end; i++) {
        if (pcm_table[i].song != song_id) continue;
        if (song_id == 102 || song_id == 117) {
            if (fields - audio_last_ring_field < 3u) return;
            audio_last_ring_field = fields;
        }
        audio_play_sample(i);
        return;
    }
}

static inline void audio_pump(void)
{
    chip_lane_tick();
    pe_soundbox_tick();
    if (audio_jingle && pe_soundbox_over()) audio_jingle_end();
    for (unsigned ch = 0; ch < 6; ch++) audio_psg_tick(ch);
    if (chip_lane.next[0] || chip_lane.next[1]) {
        /* Two lines for the resets to take over. */
        for (volatile int hold = 0; hold < 300; hold++) {}
        chip_lane_play();
        adpcm_set_control(audio_rate, 1, 1, 0, 0);
        audio_pcm_enable();
    }
    if (audio_cdda_ok) eris_cdda_music_pump_fields(fields);
}
