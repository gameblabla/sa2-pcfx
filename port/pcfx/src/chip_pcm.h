#pragma once
/*
 * The ADPCM lane of a chiptune, one step a field: drums, breaks and voices from
 * the GBA's samples. tools/chip.py describes the bytes. The hooks below do the
 * hardware's part; a channel that a sound effect holds ignores them.
 */
static void chip_pcm_arm(unsigned ch);  /* silence and reset, a moment ahead of: */
static void chip_pcm_play(unsigned ch, unsigned start, unsigned words, unsigned left, unsigned right);
static void chip_pcm_volume(unsigned ch, unsigned left, unsigned right);
static void chip_pcm_stop(unsigned ch);

static struct {
    const u8 *stream, *loop, *clips, *base;
    const u8 *end, *back;               /* of a phrase that is played again */
    const u8 *next[2];                  /* clip of a channel in reset */
    unsigned second;                    /* first clip of channel 1, in bytes */
    u8 left[2], right[2], wait, half;
} chip_lane;

static unsigned chip_rd16(const u8 *p) { return p[0] | p[1] << 8; }

/* half: the clips at 7.9 kHz, for the banks whose effects run at that rate. */
static void chip_lane_start(const u8 *lane, unsigned half)
{
    chip_lane.clips = lane + 6;
    chip_lane.second = 10 * chip_rd16(lane);
    chip_lane.stream = chip_lane.base = lane + chip_rd16(lane + 2);
    chip_lane.end = 0;
    chip_lane.loop = chip_rd16(lane + 4) ? lane + chip_rd16(lane + 4) : 0;
    chip_lane.next[0] = chip_lane.next[1] = 0;
    chip_lane.wait = 0;
    chip_lane.half = half ? 4 : 0;
}

static void chip_lane_stop(void)
{
    chip_lane.stream = 0;
    chip_lane.next[0] = chip_lane.next[1] = 0;
}

/* The resets take over at a horizontal sync: call this once the rest of the
 * field's sound is done, a line or more after chip_lane_tick. */
static void chip_lane_play(void)
{
    for (unsigned ch = 0; ch < 2; ch++) {
        const u8 *clip = chip_lane.next[ch];
        if (!clip) continue;
        chip_lane.next[ch] = 0;
        chip_pcm_play(ch, chip_rd16(clip + chip_lane.half), chip_rd16(clip + chip_lane.half + 2),
                      chip_lane.left[ch], chip_lane.right[ch]);
    }
}

static void chip_lane_tick(void)
{
    const u8 *p = chip_lane.stream;
    if (!p) return;
    if (chip_lane.wait) { chip_lane.wait--; return; }
    for (;;) {
        if (p == chip_lane.end) { p = chip_lane.back; chip_lane.end = 0; }
        unsigned op = *p++, ch = op & 1;
        if (op < 0x80) { chip_lane.wait = op; break; }
        if (op == 0xff) {
            p = chip_lane.loop;
            if (!p) break;
            continue;
        }
        switch (op & ~1u) {
        case 0x80:
        case 0x88: {
            const u8 *clip = chip_lane.clips + 10 * *p++ + (ch ? chip_lane.second : 0);
            const u8 *volume = op & 8 ? clip + 8 : p;
            if (!(op & 8)) p += 2;
            chip_lane.next[ch] = clip;
            chip_lane.left[ch] = volume[0];
            chip_lane.right[ch] = volume[1];
            chip_pcm_arm(ch);
            break;
        }
        case 0x82: chip_pcm_stop(ch); break;
        case 0x84: chip_pcm_volume(ch, p[0], p[1]); p += 2; break;
        case 0x86:
            chip_lane.back = p + 3;
            chip_lane.end = chip_lane.base + chip_rd16(p) + p[2];
            p = chip_lane.base + chip_rd16(p);
            break;
        }
    }
    chip_lane.stream = p;
}
