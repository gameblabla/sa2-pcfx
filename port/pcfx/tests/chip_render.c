/* Plays compiled songs with the game's own players into a model of the
 * SoundBox (as pcfxemu's) and writes 48 kHz WAVs: chip_render OUTDIR HALF [CHANNELS] */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include "pe_soundbox.h"
typedef uint8_t u8;
typedef uint16_t u16;
#include "chip.h"
#include "chip_pcm.h"

enum { RATE = 48000, OVER = 4 };
static struct { u8 wave[32], index, control, balance, noise; unsigned period; double phase; unsigned lfsr; } psg[6];
static unsigned selected, global = 0xee, heard = 0xff, half;
static u8 bank[1 << 17];
static struct { unsigned pos, end; int level, step, delta, left, right, vl, vr; double phase; } pcm[2];
static const int steps[49] = { 16, 17, 19, 21, 23, 25, 28, 31, 34, 37, 41, 45, 50, 55, 60, 66, 73, 80, 88, 97, 107, 118, 130,
    143, 157, 173, 190, 209, 230, 253, 279, 307, 337, 371, 408, 449, 494, 544, 598, 658, 724, 796, 876, 963, 1060, 1166, 1282, 1411, 1552 };
static const int moves[8] = { -1, -1, -1, -1, 2, 4, 6, 8 };

void host_out(unsigned port, unsigned v)
{
    v &= 255;
    unsigned c = selected;
    switch (port) {
    case 0x100: selected = v & 7; break;
    case 0x102: global = v; break;
    case 0x104: psg[c].period = (psg[c].period & 0xf00) | v; break;
    case 0x106: psg[c].period = (psg[c].period & 0xff) | (v & 15) << 8; break;
    case 0x108: if (psg[c].control & 0x40 && !(v & 0x40)) psg[c].index = 0, psg[c].phase = 0; psg[c].control = v; break;
    case 0x10a: psg[c].balance = v; break;
    case 0x10c: if (!(psg[c].control & 0xc0)) { psg[c].wave[psg[c].index] = v & 31; psg[c].index = (psg[c].index + 1) & 31; } break;
    case 0x10e: psg[c].noise = v; break;
    }
}
static void chip_pcm_arm(unsigned ch) { memset(&pcm[ch], 0, sizeof pcm[ch]); }
static void chip_pcm_stop(unsigned ch) { pcm[ch].vl = pcm[ch].vr = 0; }
static void chip_pcm_volume(unsigned ch, unsigned l, unsigned r) { pcm[ch].vl = l; pcm[ch].vr = r; }
static void chip_pcm_play(unsigned ch, unsigned start, unsigned words, unsigned l, unsigned r)
{
    pcm[ch].pos = start * 4;
    pcm[ch].end = (start + words) * 4;
    chip_pcm_volume(ch, l, r);
}
static double gain(unsigned c, int right)
{
    static const int scale[16] = { 0, 3, 5, 7, 9, 11, 13, 15, 16, 19, 21, 23, 25, 27, 29, 31 };
    int s = right ? 0 : 4, cut = 31 - scale[global >> s & 15] + 31 - scale[psg[c].balance >> s & 15] + 31 - (psg[c].control & 31);
    return cut >= 31 ? 0 : pow(2, -cut / 4.);
}

int main(int argc, char **argv)
{
    FILE *f = fopen("build/chip.bin", "rb");
    static u8 song[CHIP_SECTORS * 2048];
    unsigned rate = argc > 2 && atoi(argv[2]);
    if (argc > 3) heard = strtoul(argv[3], 0, 0);
    if (!f) return 1;
    for (unsigned i = 0; i < sizeof chip_tracks / sizeof *chip_tracks; i++) {
        char path[512];
        if (argc > 4) {
            int wanted = 0;
            for (int a = 4; a < argc; a++) wanted |= atoi(argv[a]) == chip_tracks[i].song;
            if (!wanted) continue;
        }
        half = rate || !chip_tracks[i].clips[0];
        fseek(f, chip_tracks[i].sector * 2048L, SEEK_SET);
        if (fread(song, 2048, chip_tracks[i].count, f) != chip_tracks[i].count) return 1;
        fseek(f, (chip_tracks[i].sector + chip_tracks[i].count + (half ? chip_tracks[i].clips[0] : 0)) * 2048L, SEEK_SET);
        memset(bank, 0x80, sizeof bank);
        if (fread(bank, 2048, chip_tracks[i].clips[half], f) != chip_tracks[i].clips[half]) return 1;
        memset(psg, 0, sizeof psg);
        memset(pcm, 0, sizeof pcm);
        for (int c = 0; c < 6; c++) psg[c].lfsr = 1;
        pe_soundbox_init();
        if (!pe_soundbox_start(song, 0, 2)) return 1;
        chip_lane_start(song + chip_tracks[i].pcm, half);
        snprintf(path, sizeof path, "%s/%u.wav", argv[1], chip_tracks[i].song);
        FILE *out = fopen(path, "wb");
        if (!out) return 1;
        u8 head[44] = { 0 };
        fwrite(head, 1, 44, out);
        unsigned fields = (song[34] | song[35] << 8) + (song[5] & 1 ? 1400 : 0); /* and round the loop */
        double done = 0, low[2] = { 0, 0 };
        for (unsigned n = 0; n < fields; n++) {
            chip_lane_tick();
            pe_soundbox_tick();
            chip_lane_play();
            double next = (n + 1) * RATE / 60.; /* as gbasong */
            for (; done < next; done++) {
                double mix[2] = { 0, 0 };
                for (int c = 0; c < 6; c++) {
                    if (!(heard >> c & 1)) continue;
                    double sum = 0;
                    int noisy = c >= 4 && psg[c].noise & 128;
                    if (!(psg[c].control & 128)) continue;
                    for (int o = 0; o < OVER; o++) {
                        double hz = noisy ? 3579545 / 64. / ((psg[c].noise & 31) == 31 ? .5 : 31 - (psg[c].noise & 31))
                                          : 3579545. / (psg[c].period ? psg[c].period : 4096);
                        psg[c].phase += hz / (RATE * OVER);
                        while (noisy && psg[c].phase >= 1) {
                            unsigned l = psg[c].lfsr;
                            psg[c].phase--;
                            psg[c].lfsr = l >> 1 | ((l ^ l >> 1 ^ l >> 11 ^ l >> 12 ^ l >> 17) & 1) << 17;
                        }
                        if (!noisy) psg[c].phase = fmod(psg[c].phase, 32);
                        sum += (noisy ? psg[c].lfsr & 1 ? 31 : 0 : psg[c].wave[(int)psg[c].phase]) * 2 - 31;
                    }
                    for (int s = 0; s < 2; s++) mix[s] += sum / OVER * 128 * .681 / 6 * gain(c, s);
                }
                for (int c = 0; c < 2; c++) {
                    if (pcm[c].pos < pcm[c].end) {
                        pcm[c].phase += 31468.5 / (half ? 4 : 2) / RATE;
                        if (pcm[c].phase >= 1 || !pcm[c].delta) {
                            if (pcm[c].phase >= 1) pcm[c].phase--;
                            pcm[c].level += pcm[c].delta;
                            if (pcm[c].level > 16383) pcm[c].level = 16383;
                            if (pcm[c].level < -16384) pcm[c].level = -16384;
                            unsigned code = bank[pcm[c].pos / 2] >> (pcm[c].pos % 2 * 4) & 15;
                            pcm[c].pos++;
                            pcm[c].delta = steps[pcm[c].step] * ((code & 7) + 1) * (code & 8 ? -1 : 1);
                            pcm[c].step += moves[code & 7];
                            if (pcm[c].step < 0) pcm[c].step = 0;
                            if (pcm[c].step > 48) pcm[c].step = 48;
                        }
                    } else pcm[c].delta = 0;
                    if (!(heard >> (6 + c) & 1)) continue;
                    double v = pcm[c].level + pcm[c].delta * pcm[c].phase;
                    int vol[2] = { pcm[c].vl, pcm[c].vr };
                    for (int s = 0; s < 2; s++) if (vol[s] > 27) mix[s] += v / 16 * pow(2, -(63 - vol[s]) / 4.);
                }
                int16_t w[2];
                for (int s = 0; s < 2; s++) {
                    low[s] += (mix[s] - low[s]) * .0005; /* no DC */
                    double v = (mix[s] - low[s]) * 16;
                    w[s] = v > 32767 ? 32767 : v < -32768 ? -32768 : v;
                }
                fwrite(w, 4, 1, out);
            }
        }
        uint32_t bytes = ftell(out) - 44, h[11] = { 0x46464952, bytes + 36, 0x45564157, 0x20746d66, 16, 1 | 2 << 16, RATE, RATE * 4, 4 | 16 << 16, 0x61746164, bytes };
        fseek(out, 0, SEEK_SET);
        fwrite(h, 1, 44, out);
        fclose(out);
    }
}
