#pragma once
#include <eris/cdda.h>
#include <pcfx/sound.h>
#include "audio_map.h"
#include "sfx.h"
#include "kram_map.h"

#ifndef BINARY_LBA_SFX_BIN
#define BINARY_LBA_SFX_BIN 0
#endif

_Static_assert(SFX_BANK_BYTES <= KRAM_ADPCM_WORDS * 2u, "ADPCM bank overflow");
static struct {
    unsigned next, end, frame, song;
} audio_psg[6];
static unsigned audio_pcm[2];

enum {
    SA2_ADPCM_RATE_CODE = 1, /* ~15,734.25 Hz (half of 31,468.5 Hz) */
    SA2_CDDA_VOLUME = 48
};

static int audio_cdda_ok;
static int audio_sfx_ok;
static int audio_cur_track = -1;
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
    audio_king_reg16(0x50, (SA2_ADPCM_RATE_CODE << 2)
                      | !!audio_pcm[0] | (!!audio_pcm[1] << 1));
}

static void audio_psg_tick(unsigned ch)
{
    unsigned i = audio_psg[ch].next;
    if (i == audio_psg[ch].end) return;
    if (psg_writes[i].frame == audio_psg[ch].frame) {
        psg_set_channel(ch);
        if (ch >= 4) psg_set_noise(psg_writes[i].freq, 1);
        else psg_set_freq(psg_writes[i].freq);
        psg_set_volume(psg_writes[i].volume, !!psg_writes[i].volume, 0);
        audio_psg[ch].next++;
    }
    audio_psg[ch].frame++;
}

static int audio_init(void)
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
    /* Load the sector-aligned ADPCM SFX bank into KRAM Page 0 (0x12000). */
    audio_sfx_ok = 0;
    if (BINARY_LBA_SFX_BIN && SFX_BANK_BYTES <= KRAM_ADPCM_WORDS * 2u) {
        if (eris_cd_read(BINARY_LBA_SFX_BIN, level_start, SFX_BANK_BYTES) == SFX_BANK_BYTES) {
            upload(KRAM_ADPCM_ADDR, (const u16 *)level_start, SFX_BANK_BYTES);
            audio_pcm_enable();
            audio_king_reg16(0x51, 0);
            audio_king_reg16(0x52, 0);
            adpcm_set_control(SA2_ADPCM_RATE_CODE, 1, 1, 1, 1);
            audio_sfx_ok = 1;
        }
    }
    return audio_cdda_ok || audio_sfx_ok;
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
    adpcm_set_control(SA2_ADPCM_RATE_CODE, 1, 1, !audio_pcm[0], !audio_pcm[1]);
    audio_king_reg16(reg, addr >> 8);
    audio_king_reg32(reg + 1, addr + pcm_table[i].words - 1);
    adpcm_set_volume(ch, vol, vol);
    for (volatile int hold = 0; hold < 600; hold++) {}
    audio_pcm_status();
    audio_pcm[ch] = pcm_table[i].song;
    adpcm_set_control(SA2_ADPCM_RATE_CODE, 1, 1, 0, 0);
    audio_pcm_enable();
}

/* Zero is the dummy song, reserved here for m4aMPlayAllStop. */
void PcfxAudioStop(unsigned song)
{
    for (unsigned ch = 0; ch < 6; ch++) {
        if ((!song || audio_psg[ch].song == song) && audio_psg[ch].next < audio_psg[ch].end) {
            audio_psg[ch].next = audio_psg[ch].end;
            psg_set_channel(ch);
            psg_set_volume(0, 0, 0);
        }
    }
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

void PcfxAudioTrigger(unsigned song_id)
{
    /* 1. Check CD-DA music map. */
    if (audio_cdda_ok) {
        for (unsigned i = 0; i < sizeof cdda_tracks / sizeof cdda_tracks[0]; i++) {
            if (cdda_tracks[i].song_id == song_id) {
                int track = cdda_tracks[i].track;
                if (track != audio_cur_track && track <= eris_cdda_last_track()) {
                    audio_cur_track = track;
                    eris_cdda_music_play(track, 1);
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
        audio_psg[ch].frame = 0;
        audio_psg_tick(ch);
    }
    if (!audio_sfx_ok) return;
    for (unsigned i = 0; i < sizeof pcm_table / sizeof pcm_table[0]; i++) {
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
