#pragma once
#include <eris/cdda.h>
#include <pcfx/sound.h>
#include "audio_map.h"
#include "kram_map.h"

#ifndef BINARY_LBA_SFX_BIN
#define BINARY_LBA_SFX_BIN 0
#endif

/*
 * Native PC-FX audio driver:
 *   - Music: field-pumped CD-DA via libgamefx <eris/cdda.h> (zero CPU/RAM cost)
 *   - SFX: 2-voice HuC6230 ADPCM bank resident in KRAM Page 0 (0x12000..0x1FFFF)
 *     at 15,734.25 Hz (rate code 1), with dual-decoder reset rule and ring-burst
 *     coalescing.
 */

enum {
    SA2_ADPCM_RATE_CODE = 1, /* ~15,734.25 Hz (half of 31,468.5 Hz) */
    SA2_ADPCM_VOLUME = 48u,
    SA2_CDDA_VOLUME = 48
};

static int audio_cdda_ok;
static int audio_sfx_ok;
static int audio_cur_track = -1;
static unsigned audio_last_ring_field;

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

static void audio_reset_both_decoders(void)
{
    audio_king_reg16(0x50, 0);
    adpcm_set_control(SA2_ADPCM_RATE_CODE, 1, 1, 1, 1);
    /* Short hold (decoders sample reset at -HSYNC). */
    for (volatile int i = 0; i < 600; i++) {}
    adpcm_set_control(SA2_ADPCM_RATE_CODE, 1, 1, 0, 0);
}

static int audio_init(void)
{
    audio_cdda_ok = eris_cdda_music_init() && eris_cdda_first_track() > 0;
    if (audio_cdda_ok) eris_cdda_music_set_volume(SA2_CDDA_VOLUME);

    /* Load the sector-aligned ADPCM SFX bank into KRAM Page 0 (0x12000). */
    audio_sfx_ok = 0;
    if (BINARY_LBA_SFX_BIN && SFX_BANK_BYTES <= KRAM_ADPCM_WORDS * 2u) {
        if (eris_cd_read(BINARY_LBA_SFX_BIN, level_start, SFX_BANK_BYTES) == SFX_BANK_BYTES) {
            upload(KRAM_ADPCM_ADDR, (const u16 *)level_start, SFX_BANK_BYTES);
            audio_reset_both_decoders();
            audio_sfx_ok = 1;
        }
    }
    return audio_cdda_ok || audio_sfx_ok;
}

static void audio_play_sfx(unsigned start_word, unsigned word_count, unsigned voice)
{
    if (!audio_sfx_ok || !word_count) return;
    unsigned addr = KRAM_ADPCM_ADDR + start_word;
    unsigned end_addr = addr + word_count - 1u;
    if (voice == 0) {
        audio_king_reg16(0x51, 0); /* sequential one-shot, no end interrupt */
        audio_king_reg16(0x58, (u16)(addr >> 8));
        audio_king_reg32(0x59, end_addr);
        adpcm_set_volume(0, SA2_ADPCM_VOLUME, SA2_ADPCM_VOLUME);
        audio_king_reg16(0x50, (u16)(0x0001u | (SA2_ADPCM_RATE_CODE << 2)));
    } else {
        audio_king_reg16(0x52, 0);
        audio_king_reg16(0x5C, (u16)(addr >> 8));
        audio_king_reg32(0x5D, end_addr);
        adpcm_set_volume(1, SA2_ADPCM_VOLUME, SA2_ADPCM_VOLUME);
        audio_king_reg16(0x50, (u16)(0x0002u | (SA2_ADPCM_RATE_CODE << 2)));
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
    /* 2. Check ADPCM SFX map (coalesce ring bursts within 3 fields). */
    if (audio_sfx_ok) {
        for (unsigned i = 0; i < sizeof sfx_table / sizeof sfx_table[0]; i++) {
            if (sfx_table[i].song_id == song_id) {
                if (song_id == 102u) {
                    if (fields - audio_last_ring_field < 3u) return;
                    audio_last_ring_field = fields;
                }
                audio_play_sfx(sfx_table[i].start_word, sfx_table[i].word_count, sfx_table[i].voice);
                return;
            }
        }
    }
}

static inline void audio_pump(void)
{
    if (audio_cdda_ok) eris_cdda_music_pump_fields(fields);
}
