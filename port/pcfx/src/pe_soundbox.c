/* Music on the PSG channels: see pe_soundbox.h. Songs are FXM3 (tools/audio/soundbox/fxm3.py makes them from FXM2): each PSG channel has a stream of its own, one byte for most changes, read as it plays; nothing is unpacked first.
 * 0 'FXM3', 4 waves, 5 flags (1 = loops), 6 sets, 8 u16 start[6], 20 u16 loop[6], 32 u16 loop field, 34 u16 fields, 36 112 x (gap, step), 260 sets x 6
 * (flags, low, high, control, balance, wave or noise), waves x 32, streams.
 * F2 u16 place, u16 bytes: those bytes from the start of the song, then go on here (never one within another).
 * 00..6F gap[], then volume += step[]; 70..EF gap 0..127, then set n (FF: flags and values follow); F0 u16 wait more; F1 u16 the end: loop or stop. */
#include "pe_soundbox.h"
#ifdef PE_HOST_TEST
void host_out(unsigned port, unsigned v);
#define PORT8(port, v) host_out(port, (unsigned)(v))
#else
#define PORT8(port, v) __asm__ volatile("out.b %0, " #port "[r0]" : : "r"((unsigned)(v)) : "memory")
#endif
static unsigned effects, muted;
#define SELECT(v) do { muted = effects & (1u << (v)); PORT8(0x100, v); } while (0)
#define MAIN(v)    PORT8(0x102, v)
#define LOW(v)     if (!muted) PORT8(0x104, v)
#define HIGH(v)    if (!muted) PORT8(0x106, v)
#define CONTROL(v) if (!muted) PORT8(0x108, v)
#define BALANCE(v) if (!muted) PORT8(0x10A, v)
#define WAVE(v)    if (!muted) PORT8(0x10C, v)
#define NOISE(v)   if (!muted) PORT8(0x10E, v)
#define SILENT 63u
typedef struct { const uint8_t *p; uint32_t wait; uint8_t low, high, control, balance, noise, wave, pad[2]; } Channel;
struct Box { Channel ch[6]; const uint8_t *steps_; uint32_t cut; volatile uint32_t steps, shown; volatile int32_t on, over; uint32_t at, played, broken; } pe_fx3;
#ifdef PE_HOST_TEST
uint32_t g_pe_box[2];
#define broken_song() (g_pe_box[1]++)
#else
__asm__(".global _g_pe_box\n_g_pe_box = _pe_fx3 + 124");        /* played, broken */
#define broken_song() (pe_fx3.broken++)
#endif
_Static_assert(sizeof(void *) != 4 || (sizeof(Channel) == 16 && __builtin_offsetof(struct Box, played) == 124), "pe_soundbox_hot.S");
#define ch pe_fx3.ch
#define steps_ pe_fx3.steps_
#define cut pe_fx3.cut
#define steps pe_fx3.steps
#define shown pe_fx3.shown
#define on pe_fx3.on
#define over pe_fx3.over
#define at pe_fx3.at
static const uint8_t *data, *sets, *waves; static unsigned softer;
static inline unsigned rd16(const uint8_t *p) { return p[0] | p[1] << 8; }
static const uint8_t *stop[6], *back[6];       /* the end of a channel's phrase, and where it goes on */
static void control(unsigned v) { unsigned l = v & 31u; CONTROL((v & 0xE0u) | (l > cut ? l - cut : 0)); }
static __attribute__((noinline)) void wave(const Channel *c)
{
    const uint8_t *w = waves + 32u * c->wave; int i;
    CONTROL(0x40); CONTROL(0);
    for (i = 0; i < 32; i++) WAVE(w[i]);
}
static void attenuate(void)
{
    static const uint8_t level[16] = { 31, 28, 26, 24, 22, 20, 18, 16, 15, 12, 10, 8, 6, 4, 2, 0 };
    unsigned k = steps + softer, m = 15;
    shown = steps;
    if (steps >= SILENT || k > 31u) k = 31u;
    while (m && level[m - 1] <= k) m--;
    cut = k - level[m]; MAIN(m << 4 | m);
}
static inline uint32_t gap(Channel *c)          /* to the next event; p stays on its code */
{
    uint32_t g = 0; const uint8_t *p = c->p; unsigned b, i = (unsigned)(c - ch);
    for (;;) {
        if (p == stop[i]) { p = back[i]; stop[i] = 0; }
        b = *p;
        if (b == 0xF0u) { g += rd16(p + 1); p += 3; }
        else if (b == 0xF2u) { back[i] = p + 5; p = data + rd16(p + 1); stop[i] = p + rd16(back[i] - 2); }
        else break;
    }
    c->p = p;
    return g + (b < 0x70u ? steps_[2 * b] : b < 0xF0u ? b - 0x70u : rd16(p + 1));
}
static __attribute__((noinline)) void set(Channel *c, unsigned n)    /* registers of a set, or those that follow */
{
    unsigned f; const uint8_t *p = c->p;
    if (n != 0xFFu) {
        const uint8_t *s = sets + 2u * n + 4u * n; f = s[0];
        if (f & 8u) { c->low = s[1]; c->high = s[2]; }
        if (f & 16u) c->control = s[3];
        if (f & 32u) c->balance = s[4];
        if (f & 64u) c->wave = s[5]; else if (f & 128u) c->noise = s[5];
    } else {
        f = *p++;
        if (f & 64u) c->wave = *p++;
        if (f & 128u) c->noise = *p++;
        if (f & 8u) { c->low = *p++; c->high = *p++; }
        if (f & 16u) c->control = *p++;
        if (f & 32u) c->balance = *p++;
        c->p = p;
    }
    if (f & 64u) wave(c);
    if (f & 128u) NOISE(c->noise);
    if (f & 8u) { LOW(c->low); HIGH(c->high); }
    if (f & 32u) BALANCE(c->balance);
    if (f & (16u | 64u)) control(c->control);
}
/* one channel's event of any kind and what follows in the same field; returns 1 at the end of a song without a loop */
int pe_fx3_rare(Channel *c, unsigned i);
int pe_fx3_rare(Channel *c, unsigned i)
{
    uint32_t g;
    do {
        unsigned b = *c->p++;
        if (b < 0x70u) { unsigned v = c->control + steps_[2 * b + 1]; c->control = (uint8_t)v; control(v & 255u); }
        else if (b < 0xF0u) set(c, *c->p++);
        else { if (!(data[5] & 1u)) { over = 1; return 1; } c->p = data + rd16(data + 20 + 2 * i); at = rd16(data + 32) + 1u; }
    } while (!(g = gap(c)));
    c->wait = g - 1u;
    return 0;
}
void pe_fx3_gap(Channel *c);
void pe_fx3_gap(Channel *c) { c->wait = gap(c) - 1u; }
static void silence(void) { unsigned c; for (c = 0; c < 6u; c++) { SELECT(c); CONTROL(0); NOISE(0); } }
void pe_fx3_louder(void);
void pe_fx3_louder(void) { unsigned c; attenuate(); for (c = 0; c < 6u; c++) { SELECT(c); control(ch[c].control); } }
void pe_fx3_ends(void);
void pe_fx3_ends(void) { on = 0; silence(); }
void pe_soundbox_tick(void)                     /* pe_soundbox_hot.S in C */
{
    unsigned i; Channel *c = ch;
    if (!on) return;
    if (shown != steps) pe_fx3_louder();
    at++; pe_fx3.played++;
    for (i = 0; i < 6u; i++, c++) {
        if (c->wait) { c->wait--; continue; }
        SELECT(i);
        if (pe_fx3_rare(c, i)) { pe_fx3_ends(); return; }
    }
}
void pe_soundbox_init(void) { on = 0; over = 0; silence();
    /* The LFO's R09 is undefined after a reset and can hold channel 2's wave still. R08 may not be 0. */
    PORT8(0x112, 0); PORT8(0x110, 1); }
void pe_soundbox_stop(void) { if (on) { on = 0; silence(); } over = 0; }
int  pe_soundbox_over(void) { return over; }
/* No held notes while the disc is read; the next field brings them back. */
void pe_soundbox_hush(void) { unsigned c; if (!on) return; for (c = 0; c < 6u; c++) { SELECT(c); CONTROL(0); } shown = ~0u; }
void pe_soundbox_volume(unsigned s) { steps = s; }
void pe_soundbox_place(PeBoxPlace *o)
{
    unsigned i;
    do {                                     /* the interrupt may play a field meanwhile: once more */
        o->field = at;
        for (i = 0; i < 6u; i++) {
            const Channel *c = &ch[i];
            o->channel[i].wait = c->wait; o->channel[i].p = (uint16_t)(c->p - data);
            o->channel[i].low = c->low; o->channel[i].high = c->high; o->channel[i].control = c->control; o->channel[i].balance = c->balance; o->channel[i].noise = c->noise; o->channel[i].wave = c->wave;
        }
    } while (o->field != at);
}
int pe_soundbox_start(const uint8_t *d, const PeBoxPlace *from, unsigned less)
{
    unsigned i;
    pe_soundbox_stop();
    if (d[0] != 'F' || d[1] != 'X' || d[2] != 'M' || d[3] != '3') { broken_song(); return 0; }
    data = d; steps_ = d + 36; sets = d + 260; waves = sets + 6u * d[6]; at = from ? from->field : 0; softer = less;
    attenuate();
    for (i = 0; i < 6u; i++) {
        Channel *c = &ch[i];
        stop[i] = 0;
        if (from && from->field) *c = (Channel){ d + from->channel[i].p, from->channel[i].wait, from->channel[i].low, from->channel[i].high, from->channel[i].control, from->channel[i].balance, from->channel[i].noise, from->channel[i].wave, { 0, 0 } };
        else { *c = (Channel){ d + rd16(d + 8 + 2 * i), 0, 0, 0, 0, 0xFF, 0, 0xFF, { 0, 0 } }; c->wait = gap(c); }
        SELECT(i);
        if (c->wave != 0xFFu) wave(c); else { CONTROL(0); }
        LOW(c->low); HIGH(c->high); BALANCE(c->balance); NOISE(c->noise); control(c->control);
    }
    on = 1;
    return 1;
}

// Keep advancing the muted voice so it rejoins at the current note.
void pe_soundbox_effect(unsigned i, int busy)
{
    if (busy) {
        effects |= 1u << i;
    } else if (effects & (1u << i)) {
        effects &= ~(1u << i);
        SELECT(i);
        CONTROL(0);
        NOISE(0);
        Channel *c = &ch[i];
        if (on) {
            if (c->wave != 255) wave(c);
            NOISE(c->noise);
            LOW(c->low);
            HIGH(c->high);
            BALANCE(c->balance);
            control(c->control);
        }
    }
}
