/* Plays SA2's songs with the decomp's own m4a driver on the host and logs what
 * every GBA voice does in each frame. chip.py turns the log into PC-FX voices.
 *
 *   gbasong OUTDIR SONG:LOOPTICK:ENDTICK...   (ticks of 0: play once)
 *
 * A looping song runs on for up to AFTER frames of its second pass.
 * SONG.log: "GSG2", frames, loop frame or -1, end of the first pass, samples, the
 * samples (rate in 1/1024 Hz, loop start or -1, length, bytes), then a Frame
 * each. SONG.wav: the same as the console mixes it, 48 kHz.
 */
#include "../../../src/platform/shared/audio/cgb_audio.c"
#include "lib/m4a/m4a.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>


typedef struct {
    u8 on, vol, pan, duty;   /* pan: 1 = right, 2 = left */
    u16 freq;                /* the frequency register; NR43 for noise */
    u8 start, track;
    u8 wave[16];
} Cgb;
typedef struct {
    u8 on, start, left, right;
    u8 track, key, fixed, env;
    s32 wave, freq;
} Direct;
typedef struct { Cgb cgb[4]; Direct direct[MAX_DIRECTSOUND_CHANNELS]; } Frame;

unsigned char REG_BASE[IO_SIZE] __attribute__((aligned(16)));
enum { AFTER = 1500 };
static Frame now;
static struct MP2KPlayerState *player; /* jingles do not all run on the BGM's */
static struct WaveData *waves[512];
static unsigned wave_count;
static void (*cgb_sound)(void);
extern struct SoundMixerState *SOUND_INFO_PTR;

void Platform_QueueAudio(const void *data, u32 bytes) { (void)data; (void)bytes; }

static u8 track_of(const struct MP2KTrack *t)
{
    return t >= player->tracks && t < player->tracks + 16 ? t - player->tracks : 255;
}

/* Between the sequencer and the mixer: new notes still carry their start flag. */
static void watch(void)
{
    for (int i = 0; i < 4; i++) {
        now.cgb[i].start = !!(gCgbChans[i].status & SOUND_CHANNEL_SF_START) && !(gCgbChans[i].status & SOUND_CHANNEL_SF_STOP);
        now.cgb[i].track = track_of(gCgbChans[i].track);
    }
    cgb_sound();
    for (int i = 0; i < SOUND_INFO_PTR->numChans; i++) {
        struct MixerSource *c = &SOUND_INFO_PTR->chans[i];
        Direct *d = &now.direct[i];
        d->start = (c->status & SOUND_CHANNEL_SF_START) && !(c->status & SOUND_CHANNEL_SF_STOP);
        d->track = track_of(c->track);
        d->on = !!(c->status & SOUND_CHANNEL_SF_ON);
    }
}

static int wave_index(struct WaveData *w)
{
    unsigned i;
    for (i = 0; i < wave_count; i++) if (waves[i] == w) return i;
    if (wave_count == 512) abort();
    waves[wave_count++] = w;
    return i;
}

static void w32(FILE *f, u32 v) { fwrite(&v, 4, 1, f); }

static void play(const char *dir, unsigned song, unsigned loop_tick, unsigned end_tick)
{
    char path[512];
    memset(&gSoundInfo, 0, sizeof gSoundInfo);
    memset(gCgbChans, 0, 4 * sizeof *gCgbChans);
    m4aSoundInit();
    cgb_audio_init(48000);
    player = gMPlayTable[gSongTable[song].ms].info;
    cgb_sound = SOUND_INFO_PTR->CgbSound;
    SOUND_INFO_PTR->CgbSound = watch;
    wave_count = 0;
    m4aSongNumStart(song);

    Frame *frames = NULL;
    unsigned count = 0, room = 0;
    int loop = -1, end = -1, silent = 0;
    snprintf(path, sizeof path, "%s/%u.wav", dir, song);
    FILE *wav = fopen(path, "wb");
    if (!wav) { perror(path); exit(1); }
    u8 head[44] = {0};
    fwrite(head, 1, 44, wav);
    for (;;) {
        /* The CPU never gets late here, so the mixer never drops a voice. */
        *(vu16 *)REG_ADDR_VCOUNT = 160;
        SoundMain();
        unsigned clock = player->clock;
        if (end_tick) {
            if (loop < 0 && clock > loop_tick) loop = count;
            if (end < 0 && clock > end_tick) end = count;
            if (end >= 0 && count >= end + AFTER) break;
        } else if (player->status & MUSICPLAYER_STATUS_PAUSE || !(player->status & MUSICPLAYER_STATUS_TRACK)) {
            int busy = 0;
            for (int i = 0; i < 4; i++) busy |= gCgbChans[i].status;
            for (int i = 0; i < SOUND_INFO_PTR->numChans; i++) busy |= SOUND_INFO_PTR->chans[i].status;
            if (!busy && ++silent > 2) break;
        }
        if (count > 40000) { fprintf(stderr, "song %u never ends\n", song); exit(1); }

        const u8 on = REG_NR52, pan = REG_NR51;
        const u16 freq[4] = { REG_SOUND1CNT_X & 2047, REG_SOUND2CNT_H & 2047, REG_SOUND3CNT_X & 2047, REG_NR43 };
        for (int i = 0; i < 4; i++) {
            Cgb *c = &now.cgb[i];
            c->on = (on >> i & 1) && (i == 2 ? !!(REG_NR30 & 0x80) : gb.DAC[i]) && gb.Vol[i];
            c->vol = gb.Vol[i];
            c->pan = (pan >> i & 1) | (pan >> (i + 4) & 1) << 1;
            c->freq = freq[i];
            c->duty = i == 0 ? REG_NR11 >> 6 : i == 1 ? REG_NR21 >> 6 : 0;
        }
        memcpy(now.cgb[2].wave, (const void *)REG_ADDR_WAVE_RAM0, 16);
        for (int i = 0; i < SOUND_INFO_PTR->numChans; i++) {
            struct MixerSource *c = &SOUND_INFO_PTR->chans[i];
            Direct *d = &now.direct[i];
            if (!d->on) continue;
            if (!c->status && !d->start) { d->on = 0; continue; }
            d->left = c->data.sound.envelopeVolL;
            d->right = c->data.sound.envelopeVolR;
            d->env = c->data.sound.envelopeVol;
            d->key = c->data.sound.key;
            d->fixed = !!(c->type & TONEDATA_TYPE_FIX);
            d->freq = c->data.sound.freq;
            d->wave = wave_index(c->wav);
        }
        if (count == room) frames = realloc(frames, (room = room * 2 + 4096) * sizeof *frames);
        frames[count++] = now;

        struct SoundMixerState *m = SOUND_INFO_PTR;
        s32 n = m->samplesPerFrame;
        fixed8_24 *pcm = m->pcmBuffer, *psg = cgb_get_buffer();
        s16 out[2 * 1024];
        if (m->dmaCounter > 1) pcm += n * (m->framesPerDmaCycle - (m->dmaCounter - 1)) * 2;
        for (int i = 0; i < 2 * n; i++) {
            s32 v = ((s64)pcm[i] + psg[i]) >> 10; /* full scale of one FIFO is half of ours */
            out[i] = v > 32767 ? 32767 : v < -32768 ? -32768 : v;
        }
        fwrite(out, 4, n, wav);
        if ((s8)(--m->dmaCounter) <= 0) m->dmaCounter = m->framesPerDmaCycle;
    }
    u32 bytes = ftell(wav) - 44;
    struct { char riff[4]; u32 size; char wave[8]; u32 fmt; u16 pcm, ch; u32 rate, bps; u16 align, bits; char data[4]; u32 n; }
        h = { "RIFF", bytes + 36, "", 16, 1, 2, 48000, 192000, 4, 16, "", bytes };
    memcpy(h.wave, "WAVEfmt ", 8);
    memcpy(h.data, "data", 4);
    fseek(wav, 0, SEEK_SET);
    fwrite(&h, 1, 44, wav);
    fclose(wav);

    snprintf(path, sizeof path, "%s/%u.log", dir, song);
    FILE *f = fopen(path, "wb");
    if (!f) { perror(path); exit(1); }
    fwrite("GSG2", 1, 4, f);
    w32(f, count);
    w32(f, loop);
    w32(f, end);
    w32(f, wave_count);
    for (unsigned i = 0; i < wave_count; i++) {
        w32(f, waves[i]->freq);
        w32(f, waves[i]->status & 0xC000 ? waves[i]->loopStart : -1u);
        w32(f, waves[i]->size);
        fwrite(waves[i]->data, 1, waves[i]->size, f);
    }
    fwrite(frames, sizeof *frames, count, f);
    fclose(f);
    free(frames);
    printf("%u %u frames, loop %d to %d, %u samples\n", song, count, end, loop, wave_count);
}

int main(int argc, char **argv)
{
    for (int i = 2; i < argc; i++) {
        unsigned song, a, b;
        if (sscanf(argv[i], "%u:%u:%u", &song, &a, &b) != 3) return 1;
        play(argv[1], song, a, b);
    }
}
