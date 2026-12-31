#pragma once
#include <eris/cdda.h>
#include <pcfx/sound.h>
#include "audio_map.h"
#include "sfx.h"
#include "kram_map.h"

#ifndef BINARY_LBA_SFX_BIN
#define BINARY_LBA_SFX_BIN 0
#endif

static unsigned audio_bank, audio_rate;
static struct {
    unsigned next, end, wait, song;
} audio_psg[6];
static unsigned audio_pcm[2];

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
    unsigned i = audio_psg[ch].next;
    if (i == audio_psg[ch].end) return;
    if (audio_psg[ch].wait) {
        audio_psg[ch].wait--;
        return;
    }
    unsigned command = psg_writes[i];
    audio_psg[ch].next++;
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

/* Only switch while level_start is free for staging a CD read. */
static void audio_load_bank(unsigned bank)
{
    if (audio_sfx_ok && bank == audio_bank) return;
    audio_sfx_ok = 0;
    audio_bank = bank;
    audio_rate = sfx_banks[bank].rate;
    audio_pcm[0] = audio_pcm[1] = 0;
    audio_pcm_enable();
    adpcm_set_control(audio_rate, 1, 1, 1, 1);
    unsigned bytes = sfx_banks[bank].sectors * 2048u;
    if (!BINARY_LBA_SFX_BIN || bytes > KRAM_ADPCM_WORDS * 2u) return;
    if (!load_bank(BINARY_LBA_SFX_BIN + sfx_banks[bank].sector, level_start, level_start + bytes)) return;
    upload(KRAM_ADPCM_ADDR, (const u16 *)level_start, bytes);
    audio_king_reg16(0x51, 0);
    audio_king_reg16(0x52, 0);
    audio_sfx_ok = 1;
}

static void audio_init(void)
{
    audio_cdda_ok = eris_cdda_music_init() && eris_cdda_first_track() > 0;
    if (audio_cdda_ok) eris_cdda_music_set_volume(SA2_CDDA_VOLUME);

    psg_set_main_volume(12, 12);
    for (unsigned ch = 0; ch < 6; ch++) {
        psg_set_channel(ch);
        psg_set_balance(15, 15);
        psg_set_volume(0, 0, 0);
        if (ch < 4) {
            static const u8 widths[] = {4, 8, 16, 24};
            for (unsigned i = 0; i < 32; i++) psg_waveform_data(i < widths[ch] ? 31 : 0);
        }
    }
}

static void audio_play_sample(unsigned i)
{
    unsigned ch = pcm_table[i].channel;
    unsigned reg = 0x58 + 4 * ch;
    unsigned addr = KRAM_ADPCM_ADDR + pcm_table[i].start;
    unsigned vol = pcm_table[i].volume;
    audio_pcm_status();
    audio_pcm[ch] = 0;
    audio_pcm_enable();
    /* Assert reset across -HSYNC. Reset the common nibble phase only
     * when idle, otherwise preserve the other channel's predictor. */
    adpcm_set_control(audio_rate, 1, 1, !audio_pcm[0], !audio_pcm[1]);
    audio_king_reg16(reg, addr >> 8);
    audio_king_reg32(reg + 1, addr + pcm_table[i].words - 1);
    adpcm_set_volume(ch, vol, vol);
    for (volatile int hold = 0; hold < 600; hold++) {}
    audio_pcm_status();
    audio_pcm[ch] = pcm_table[i].song;
    adpcm_set_control(audio_rate, 1, 1, 0, 0);
    audio_pcm_enable();
}

/* Zero is the dummy song, reserved here for m4aMPlayAllStop. */
static void audio_stop_psg(unsigned song)
{
    for (unsigned ch = 0; ch < 6; ch++) {
        if ((!song || audio_psg[ch].song == song) && audio_psg[ch].next < audio_psg[ch].end) {
            audio_psg[ch].next = audio_psg[ch].end;
            psg_set_channel(ch);
            psg_set_volume(0, 0, 0);
        }
    }
}

void PcfxAudioStop(unsigned song)
{
    if (audio_music_song && (!song || song == audio_music_song)) {
        eris_cdda_music_stop();
        audio_music_song = 0;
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
    if (song && song == audio_music_song) return !eris_cdda_music_over();
    for (unsigned ch = 0; ch < 6; ch++)
        if (audio_psg[ch].song == song && audio_psg[ch].next < audio_psg[ch].end) return 1;
    if (audio_sfx_ok && song && (audio_pcm[0] == song || audio_pcm[1] == song)) {
        audio_pcm_status();
        return audio_pcm[0] == song || audio_pcm[1] == song;
    }
    return 0;
}

void PcfxAudioTrigger(unsigned song_id)
{
    /* 1. Check CD-DA music map. */
    if (audio_cdda_ok) {
        for (unsigned i = 0; i < sizeof cdda_tracks / sizeof cdda_tracks[0]; i++) {
            if (cdda_tracks[i].song_id == song_id) {
                int track = cdda_tracks[i].track;
                if (track <= eris_cdda_last_track()) {
                    audio_music_song = song_id;
                    eris_cdda_music_play(track, cdda_tracks[i].loop);
                }
                return;
            }
        }
    }
    for (unsigned i = 0; i < sizeof psg_table / sizeof psg_table[0]; i++) {
        if (psg_table[i].song != song_id) continue;
        unsigned ch = psg_table[i].channel;
        audio_psg[ch].song = song_id;
        audio_psg[ch].next = psg_table[i].first;
        audio_psg[ch].end = psg_table[i].first + psg_table[i].count;
        audio_psg[ch].wait = 0;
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
    for (unsigned ch = 0; ch < 6; ch++) audio_psg_tick(ch);
    if (audio_cdda_ok) eris_cdda_music_pump_fields(fields);
}
