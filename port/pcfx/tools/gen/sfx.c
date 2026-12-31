/* SA2 Direct Sound one-shots and PSG tracks for the HuC6230. */
#include "gen.h"

#define SOUND "../../sound/sa2"
#define RATE 15734
#define PI 3.14159265358979323846

/* HuC6230 / PC-FX ADPCM step table (identical to pcfxemu soundbox.c). */
static const int STEP_TABLE[] = {
    16, 17, 19, 21, 23, 25, 28, 31, 34, 37, 41, 45, 50, 55, 60, 66, 73, 80, 88, 97, 107, 118, 130, 143, 157, 173,
    190, 209, 230, 253, 279, 307, 337, 371, 408, 449, 494, 544, 598, 658, 724, 796, 876, 963, 1060, 1166, 1282,
    1411, 1552 };
static const int STEP_SHIFT[] = { -1, -1, -1, -1, 2, 4, 6, 8 };

/* Signed 16-bit mono to low-nibble-first KING words, starting at reset. */
static void encode_king_adpcm(const int *pcm, int n, Buf *o) {
    int pred = 0, index = 0;
    size_t start = o->n;
    for (int i = 0; i < n; i++) {
        int diff = (pcm[i] >> 1) - pred, step = STEP_TABLE[index];
        /* Interpolation divides the delta across ticks, preserving the full sum. */
        int magnitude = imin(7, imax(0, ((diff < 0 ? -diff : diff) + step/2) / step - 1));
        int delta = step * (magnitude + 1);
        pred = imax(-16384, imin(16383, pred + (diff < 0 ? -delta : delta)));
        index = imax(0, imin(48, index + STEP_SHIFT[magnitude]));
        int code = magnitude | (diff < 0 ? 8 : 0);
        if (i % 2) o->p[o->n - 1] |= code << 4;
        else put8(o, code);
    }
    if ((o->n - start) % 2) put8(o, 0x80);
}

typedef struct { double *s; int n; int hz; } Wave;

static u32 be32(const u8 *p) { return (u32)p[0] << 24 | p[1] << 16 | p[2] << 8 | p[3]; }

/* 8 and 16 bit mono AIFF. */
static Wave aiff(const char *path) {
    Data d = fs_read(path);
    check(d.n > 12 && !memcmp(d.p, "FORM", 4) && !memcmp(d.p + 8, "AIFF", 4));
    const u8 *comm = 0, *ssnd = 0;
    for (size_t at = 12; at + 8 <= d.n;) {
        u32 size = be32(d.p + at + 4);
        if (!memcmp(d.p + at, "COMM", 4)) comm = d.p + at + 8;
        if (!memcmp(d.p + at, "SSND", 4)) ssnd = d.p + at + 8;
        at += 8 + size + (size & 1);
    }
    check(comm && ssnd);
    int channels = comm[0] << 8 | comm[1], frames = be32(comm + 2), bits = comm[6] << 8 | comm[7];
    check(channels == 1 && (bits == 8 || bits == 16));
    int exponent = comm[8] << 8 | comm[9];
    u64 mantissa = (u64)be32(comm + 10) << 32 | be32(comm + 14);
    double hz = (double)mantissa;
    for (int e = (exponent & 0x7fff) - 16383 - 63; e; e += e < 0 ? 1 : -1) hz *= e < 0 ? 0.5 : 2;
    const u8 *p = ssnd + 8 + be32(ssnd);
    Wave w = { alloc(frames * sizeof(double)), frames, (int)hz };
    for (int i = 0; i < frames; i++)
        w.s[i] = bits == 8 ? (signed char)p[i] / 128.0 : (short)(p[2*i] << 8 | p[2*i+1]) / 32768.0;
    return w;
}

/* Python's Fraction(x).limit_denominator(2048). */
static void limit_denominator(double x, int *num, int *den) {
    union { double d; u64 u; } v = { x };
    int e = (int)(v.u >> 52 & 0x7ff) - 1075;
    u64 m = (v.u & 0x000fffffffffffffull) | 1ull << 52;
    while (e < 0 && !(m & 1)) m >>= 1, e++;
    check(e < 0 && e > -63);
    u64 N = m, D = 1ull << -e, n = N, d = D;
    const u64 max = 2048;
    if (D <= max) { *num = (int)N, *den = (int)D; return; }
    u64 p0 = 0, q0 = 1, p1 = 1, q1 = 0;
    for (;;) {
        u64 a = n / d;
        if (q1 && a > (max - q0) / q1) break;
        u64 p2 = p0 + a*p1, q2 = q0 + a*q1;
        p0 = p1, q0 = q1, p1 = p2, q1 = q2;
        u64 next = n - a*d;
        n = d, d = next;
    }
    u64 k = (max - q0) / q1, q = q0 + k*q1;
    /* The closer of the convergent and the semiconvergent. */
    if (d <= D / (2*q)) *num = (int)p1, *den = (int)q1;
    else *num = (int)(p0 + k*p1), *den = (int)q;
}

/* numpy's pairwise summation. */
static double pairwise(const double *a, int n) {
    if (n < 8) {
        double r = -0.0;
        for (int i = 0; i < n; i++) r += a[i];
        return r;
    }
    if (n <= 128) {
        double r[8];
        int i;
        for (int k = 0; k < 8; k++) r[k] = a[k];
        for (i = 8; i < n - n%8; i += 8)
            for (int k = 0; k < 8; k++) r[k] += a[i+k];
        double s = ((r[0] + r[1]) + (r[2] + r[3])) + ((r[4] + r[5]) + (r[6] + r[7]));
        for (; i < n; i++) s += a[i];
        return s;
    }
    int half = n / 2;
    half -= half % 8;
    return pairwise(a, half) + pairwise(a + half, n - half);
}

/* scipy.signal.firwin(n, cutoff, window=('kaiser', 5.0)) * up */
static const double *design(int up, int down, int *taps) {
    static Map seen;
    static double *done[4096];
    int key[2] = { up, down }, i = map_find(&seen, key, sizeof key);
    int rate = imax(up, down), n = 2*10*rate + 1;
    *taps = n;
    if (i >= 0) return done[i];
    double *h = alloc(n * sizeof *h), alpha = 0.5 * (n - 1), cutoff = 1. / rate, i0beta = m_i0(5.0);
    for (int k = 0; k < n; k++) {
        double m = k - alpha, x = cutoff * m, y = PI * (x == 0 ? 1.0e-20 : x), sinc = m_sin(y) / y;
        double r = (k - alpha) / alpha, win = m_i0(5.0 * m_sqrt(1 - r*r)) / i0beta;
        h[k] = (cutoff * sinc) * win;
    }
    double s = pairwise(h, n);
    for (int k = 0; k < n; k++) h[k] /= s, h[k] *= up;
    i = map_add(&seen, key, sizeof key, 0);
    check(i < 4096);
    return done[i] = h;
}

/* scipy.signal.resample_poly of a whole sample. */
static Wave resample(Wave in, int up, int down) {
    if (up == 1 && down == 1) return in;
    int taps;
    const double *h = design(up, down, &taps);
    int half = (taps - 1) / 2;
    i64 total = (i64)in.n * up;
    int n_out = total / down + (total % down != 0);
    int pre_pad = down - half % down, pre_remove = (half + pre_pad) / down;
    Wave o = { alloc(n_out * sizeof(double)), n_out, 0 };
    i64 len = (i64)taps + pre_pad;
    for (int i = 0; i < n_out; i++) {
        /* y = sum over x of in[x] * h'[t - x*up], h' being h after the pre-pad. */
        i64 t = (i64)(i + pre_remove) * down;
        i64 first = t - len + 1 <= 0 ? 0 : (t - len + 1 + up - 1) / up, last = t / up;
        if (last >= in.n) last = in.n - 1;
        double sum = 0;
        for (i64 x = first; x <= last; x++) {
            i64 at = t - x*up - pre_pad;
            if (at >= 0 && at < taps) sum += in.s[x] * h[at];
        }
        o.s[i] = sum;
    }
    return o;
}

typedef struct { double start; int key, velocity; } Note;
typedef struct { Note *n; int count, cap; } Notes;

/* Render the supplied instrument at each MIDI pitch before encoding. */
static void sample(const char *path, const Notes *notes, int rate, double limit, Buf *o) {
    Wave source = aiff(path);
    double *pcm = 0;
    int n = 0, cap = 0;
    for (int k = 0; k < notes->count; k++) {
        const Note *t = &notes->n[k];
        /* M4A melodic Direct Sound plays the stored frequency at C4. */
        int num, den;
        limit_denominator((double)rate / source.hz * m_pow2((60 - t->key) / 12.0), &num, &den);
        Wave note = resample(source, num, den);
        int offset = (int)m_round(t->start * rate), end = offset + note.n;
        if (end > n) {
            if (end > cap) {
                double *q = alloc((cap = end * 2) * sizeof *q);
                if (n) memcpy(q, pcm, n * sizeof *q);
                pcm = q;
            }
            n = end;
        }
        for (int i = 0; i < note.n; i++) pcm[offset + i] += note.s[i] * t->velocity / notes->n[0].velocity;
    }
    if (notes->count > 1) {
        double top = 1;
        for (int i = 0; i < n; i++) top = dmax(top, __builtin_fabs(pcm[i]));
        for (int i = 0; i < n; i++) pcm[i] /= top;
    }
    int fade = 64;
    if (limit && n > (int)m_round(limit * rate)) n = (int)m_round(limit * rate), fade = rate / 8;
    check(n >= fade);
    /* KING holds the last level after a one-shot. Settle the predictor near zero. */
    double step = -1.0 / (fade - 1);
    for (int i = 0; i < fade; i++) pcm[n - fade + i] *= i == fade - 1 ? 0.0 : i * step + 1.0;
    int padded = n + 64 + (-n & 3);
    int *q = alloc(padded * sizeof *q);
    for (int i = 0; i < n; i++) q[i] = (int)m_round(dmin(1, dmax(-1, pcm[i])) * 32767);
    encode_king_adpcm(q, padded, o);
}

enum { CONTROL, BEND, NOTE_ON, NOTE_OFF, PROGRAM };
typedef struct { int frame, type, a, b; } Event;
typedef struct { Event *e; int n, cap; Notes notes; } Track;

static void add_event(Track *t, int frame, int type, int a, int b) {
    if (t->n == t->cap) {
        Event *q = alloc((t->cap = t->cap*2 + 64) * sizeof *q);
        if (t->n) memcpy(q, t->e, t->n * sizeof *q);
        t->e = q;
    }
    t->e[t->n++] = (Event){ frame, type, a, b };
}
static void add_note(Notes *s, double start, int key, int velocity) {
    if (s->count == s->cap) {
        Note *q = alloc((s->cap = s->cap*2 + 16) * sizeof *q);
        if (s->count) memcpy(q, s->n, s->count * sizeof *q);
        s->n = q;
    }
    s->n[s->count++] = (Note){ start, key, velocity };
}

typedef struct { u32 tick; int order, status, a, b; u32 tempo; } Midi;
static int by_tick(i32 a, i32 b, void *ctx) {
    const Midi *m = ctx;
    return m[a].tick < m[b].tick ? -1 : m[a].tick > m[b].tick;
}

/* The channels of a MIDI file in the order mido plays it, as tracks. */
static int midi_tracks(const char *path, Track *tracks, int *channels) {
    Data d = fs_read(path);
    check(d.n > 14 && !memcmp(d.p, "MThd", 4));
    int ntracks = d.p[10] << 8 | d.p[11], tpb = d.p[12] << 8 | d.p[13];
    Midi *m = alloc(d.n * sizeof *m);
    int n = 0;
    size_t at = 8 + be32(d.p + 4);
    for (int t = 0; t < ntracks; t++) {
        check(!memcmp(d.p + at, "MTrk", 4));
        size_t i = at + 8, end = i + be32(d.p + at + 4);
        at = end;
        u32 tick = 0;
        int running = 0;
#define VLQ(v) do { v = 0; u8 c_; do c_ = d.p[i++], v = v << 7 | (c_ & 127); while (c_ & 128); } while (0)
        while (i < end) {
            u32 delta, len;
            VLQ(delta);
            tick += delta;
            int status = d.p[i];
            if (status & 0x80) i++;
            else status = running, check(status);
            Midi x = { tick, n, status, 0, 0, 0 };
            if (status == 0xff) {
                int type = d.p[i++];
                VLQ(len);
                if (type == 0x2f) break; /* mido keeps one end of track, after all else */
                if (type == 0x51) x.tempo = d.p[i] << 16 | d.p[i+1] << 8 | d.p[i+2];
                i += len;
            } else if (status == 0xf0 || status == 0xf7) {
                VLQ(len);
                i += len;
            } else {
                running = status;
                x.a = d.p[i++];
                if ((status & 0xe0) != 0xc0) x.b = d.p[i++];
            }
            m[n++] = x;
        }
#undef VLQ
    }
    i32 *order = alloc(n * sizeof *order);
    for (int i = 0; i < n; i++) order[i] = i;
    sort(order, n, by_tick, m);
    u32 tempo = 500000, previous = 0;
    double elapsed = 0;
    int count = 0;
    int index[16];
    for (int i = 0; i < 16; i++) index[i] = -1;
    for (int i = 0; i < n; i++) {
        const Midi *x = &m[order[i]];
        u32 delta = x->tick - previous;
        previous = x->tick;
        if (delta) elapsed += delta * (tempo * 1e-6 / tpb);
        if (x->tempo) tempo = x->tempo;
        if (x->status >= 0xf0) continue;
        int ch = x->status & 15, kind = x->status & 0xf0;
        if (index[ch] < 0) index[ch] = count, channels[count] = ch, tracks[count] = (Track){0}, count++;
        Track *t = &tracks[index[ch]];
        int frame = (int)m_round(elapsed * 60);
        if (kind == 0x90) {
            add_event(t, frame, NOTE_ON, x->a, x->b);
            if (x->b) add_note(&t->notes, elapsed, x->a, x->b);
        } else if (kind == 0x80) add_event(t, frame, NOTE_OFF, x->a, x->b);
        else if (kind == 0xb0) add_event(t, frame, CONTROL, x->a, x->b);
        else if (kind == 0xc0) add_event(t, frame, PROGRAM, x->a, 0);
        else if (kind == 0xe0) add_event(t, frame, BEND, (x->a | x->b << 7) - 8192, 0);
    }
    return count;
}

typedef struct { char *word[16]; int n; } Voice;
typedef struct { int frame, freq, level; } Change;

/* Bake pitch bends, gain and the GB envelope into field-timed writes. */
static int psg_events(const Track *t, const Voice *voice, int gain, int *channel, Change *changes) {
    const char *kind = voice->word[0];
    int noise = !memcmp(kind, "voice_noise", 12);
    check(noise || !__builtin_strncmp(kind, "voice_square", 12));
    const char *s;
    int params[5];
    for (int i = 0; i < 5; i++) s = voice->word[voice->n - 5 + i], params[i] = parse_int(&s);
    int duty = params[0], attack = params[1], decay = params[2], sustain = params[3];
    *channel = noise ? 4 + duty : duty;
    int key = -1, velocity = 0, volume = 127, span = 2, depth = 0, phase = 0, delay = 0, wait = 0, speed = 22;
    int start = 0, n = 0, last = 0, prev_freq = -1, prev_level = -1;
    double bend = 0;
    for (int i = 0; i < t->n; i++) last = imax(last, t->e[i].frame);
    /* Events are in time order. */
    int next = 0;
    for (int frame = 0; frame < last + 2; frame++) {
        for (; next < t->n && t->e[next].frame <= frame; next++) {
            const Event *e = &t->e[next];
            if (e->type == CONTROL) {
                if (e->a == 1) depth = e->b;
                else if (e->a == 21) speed = e->b;
                else if (e->a == 22) delay = e->b;
                else if (e->a == 7) volume = e->b;
                else if (e->a == 20) span = e->b;
            } else if (e->type == BEND) bend = e->a / 8192.0;
            else if (e->type == NOTE_ON && e->b) {
                if (delay) phase = 0, wait = delay;
                start = frame, key = e->a, velocity = e->b;
            } else if ((e->type == NOTE_OFF || e->type == NOTE_ON) && e->a == key) velocity = 0;
        }
        int freq = 0, level = 0;
        if (velocity && frame <= last) {
            /* MP2K triangle LFO, in sixteenths of a semitone. */
            double modulation = 0;
            if (wait) wait--;
            else if (speed && depth) {
                phase = (phase + speed) & 255;
                int d = ((phase + 64) & 255) - 128, triangle = 64 - (d < 0 ? -d : d), v = triangle * depth;
                modulation = (v >= 0 ? v / 64 : -((-v + 63) / 64)) / 16.0;
            }
            double note = key + bend * span + modulation;
            /* Approximate the GB noise clock with the 5-bit PSG divider. */
            if (noise) freq = imax(0, imin(31, 32 - (int)m_round(16 * m_pow2((60 - note) / 12))));
            else freq = imax(1, imin(4095, (int)m_round(3579545 / (32 * (440 * m_pow2((note - 69) / 12))))));
            double age = (frame - start + 1) * 64 / 60.0, env;
            if (age < attack * 15) env = age / attack;
            else if (decay) env = imax(sustain, 15 - (int)((age - attack * 15) / decay));
            else env = sustain;
            double amp = (double)gain * velocity * volume * env / (double)(127 * 127 * 127 * 15);
            if (amp) level = imax(0, (int)m_round(22 + 20 * m_log10(amp) / 1.5));
        }
        if (freq != prev_freq || level != prev_level) {
            changes[n++] = (Change){ frame, freq, level };
            prev_freq = freq, prev_level = level;
        }
    }
    return n;
}

/* Append a program; words that came before as 0xC000 | count, first. */
static u16 writes[1 << 17];
static u8 plain[1 << 17];
static int nwrites;
typedef struct { Ints at; } Places;
static Map places;
static Places *place_list;
static int place_cap;

static void share(const int *program, int len) {
    int i = 0;
    while (i < len) {
        int best = 0, where = 0;
        if (i + 3 <= len) {
            u16 key[3] = { program[i], program[i+1], program[i+2] };
            int p = map_find(&places, key, sizeof key);
            if (p >= 0)
                for (int k = 0; k < place_list[p].at.n; k++) {
                    int at = place_list[p].at.v[k], n = 3;
                    while (i + n < len && at + n < nwrites && plain[at + n] && writes[at + n] == program[i + n]) n++;
                    if (n > best || (n == best && at > where)) best = n, where = at;
                }
        }
        check(nwrites < (1 << 17) - 2);
        if (best) {
            writes[nwrites] = 0xC000 | best, writes[nwrites+1] = where;
            plain[nwrites] = plain[nwrites+1] = 0;
            nwrites += 2;
            i += best;
            continue;
        }
        writes[nwrites] = program[i], plain[nwrites] = 1, nwrites++;
        if (nwrites > 2 && plain[nwrites-1] && plain[nwrites-2] && plain[nwrites-3]) {
            int p = map_add(&places, writes + nwrites - 3, 6, 0);
            if (p >= place_cap) {
                Places *q = alloc((place_cap = place_cap*2 + 1024) * sizeof *q);
                if (p) memcpy(q, place_list, p * sizeof *q);
                place_list = q;
            }
            push(&place_list[p].at, nwrites - 3);
        }
        i++;
    }
}

static int voices_of(int group, Voice *v) {
    int n = 0;
    /* Group 3 indexes past its last entry into the adjoining group 4. */
    for (int g = group; g <= (group == 3 ? 4 : group); g++) {
        const char *s = (const char *)fs_read(fmt(SOUND "/voicegroups/voicegroup%s%d.inc", g < 10 ? "00" : g < 100 ? "0" : "", g)).p;
        while (*s) {
            while (*s == ' ' || *s == '\t' || *s == '\r') s++;
            int voice = !__builtin_strncmp(s, "voice_", 6);
            Voice x = { .n = 0 };
            while (*s && *s != '\n') {
                while (*s == ' ' || *s == '\t' || *s == ',' || *s == '\r') s++;
                if (*s == '@') while (*s && *s != '\n') s++;
                if (!*s || *s == '\n') break;
                const char *e = s;
                while (*e && !find(" \t,\r\n@", (char[2]){ *e, 0 })) e++;
                if (voice && x.n < 16) {
                    x.word[x.n] = alloc(e - s + 1);
                    memcpy(x.word[x.n++], s, e - s);
                }
                s = e;
            }
            if (*s) s++;
            if (voice) check(n < 512), v[n++] = x;
        }
    }
    return n;
}

typedef struct { int song; char *path; Notes notes; int gain; } Instrument;

void gen_sfx(void) {
    const char *table = (const char *)fs_read(SOUND "/song_table.inc").p;
    char *songs[1024];
    int nsongs = 0;
    while ((table = find(table, "song C_DECL("))) {
        table += 12;
        const char *e = skip_past(table, ")") - 1;
        check(nsongs < 1024);
        songs[nsongs] = alloc(e - table + 1);
        memcpy(songs[nsongs++], table, e - table);
    }
    const char *rules = (const char *)fs_read("../../sa2_songs.mk").p;
    const char *data = (const char *)fs_read(SOUND "/direct_sound_data.inc").p;
    Buf psg = {0};
    Map dividers = {0};
    Instrument *instruments = alloc(1024 * sizeof *instruments);
    int ninstruments = 0;
    Voice *voices = alloc(512 * sizeof *voices);
    for (int song = 102; song < 334; song++) {
        const char *name = songs[song];
        if (find(name, "dummy")) continue;
        const char *r = skip_past(skip_past(rules, fmt("/%s.s:", name)), "\n");
        const char *eol = skip_past(r, "\n");
        const char *g = skip_past(r, "-G"), *v = 0, *scan = g;
        while ((scan = find(scan, " -V")) && scan < eol) v = scan += 3;
        check(g < eol && v);
        int group = parse_int(&g), gain = parse_int(&v);
        int nvoices = voices_of(group, voices);
        Track tracks[16];
        int channels[16], ntracks, programs[16];
        if (!memcmp(name, "se_291", 7)) {
            /* The flying handle is an assembly sequence, with no MIDI counterpart. */
            const char *as = (const char *)fs_read(SOUND "/songs/se_291.s").p;
            check(find(as, "Ds3"));
            int count = 0;
            for (const char *p = as; (p = find(p, "N05")); p += 3) count++;
            check(count == 32);
            tracks[0] = (Track){0};
            for (int i = 0; i < 32; i++)
                for (int k = 0; k < 2; k++) {
                    int frame = (int)m_round((6*i + 5*k) * 60 * 60 / (double)(96 * 24));
                    add_event(&tracks[0], frame, k ? NOTE_OFF : NOTE_ON, 51, 127);
                }
            ntracks = 1, programs[0] = 91;
        } else {
            ntracks = midi_tracks(fmt(SOUND "/songs/midi/%s.mid", name), tracks, channels);
            for (int t = 0; t < ntracks; t++) {
                int found = 0;
                for (int i = 0; i < tracks[t].n; i++)
                    if (tracks[t].e[i].type == PROGRAM) programs[t] = tracks[t].e[i].a, found++;
                check(found == 1);
            }
        }
        for (int t = 0; t < ntracks; t++) {
            check(programs[t] < nvoices);
            const Voice *voice = &voices[programs[t]];
            if (!__builtin_strncmp(voice->word[0], "voice_directsound", 17)) {
                const char *p = data, *path = 0;
                size_t len = strlen(voice->word[3]);
                while ((p = find(p, voice->word[3]))) {
                    if (p[len] == ':') { path = skip_past(p, ".incbin \""); break; }
                    p += len;
                }
                check(path);
                const char *dot = skip_past(path, "\"") - 1;
                while (*dot != '.') dot--;
                char *aif = alloc(dot - path + 16);
                memcpy(aif, "../../", 6);
                memcpy(aif + 6, path, dot - path);
                memcpy(aif + 6 + (dot - path), ".aif", 5);
                int at = 0;
                while (at < ninstruments && instruments[at].song != song) at++;
                if (at == ninstruments) ninstruments++;
                instruments[at] = (Instrument){ song, aif, tracks[t].notes, gain };
            } else {
                int channel, cursor = 0, len = 0;
                int last = 0;
                for (int i = 0; i < tracks[t].n; i++) last = imax(last, tracks[t].e[i].frame);
                Change *changes = alloc((last + 2) * sizeof *changes);
                int n = psg_events(&tracks[t], voice, gain, &channel, changes);
                int *program = alloc((2*n + 1) * sizeof *program);
                /* One word per field. Bit 15 marks a run of unchanged fields. */
                for (int i = 0; i < n; i++) {
                    int frame = changes[i].frame, freq = changes[i].freq, level = changes[i].level;
                    if (frame > cursor) {
                        check(frame - cursor < 0x4000);
                        program[len++] = 0x8000 | (frame - cursor);
                    }
                    int index = map_find(&dividers, &freq, 4);
                    if (index < 0) index = map_add(&dividers, &freq, 4, freq);
                    check(index < 1024 && level >= 0 && level < 32 && cursor <= frame && frame < 32768);
                    program[len++] = index | level << 10;
                    cursor = frame + 1;
                }
                int first = nwrites;
                share(program, len);
                putf(&psg, "    { %d, %d, %d, %d }, /* %s */\n", song, first, nwrites - first, channel, name);
            }
        }
    }
    check(nwrites < 65536);

    Buf archive = {0}, banks = {0}, pcm = {0};
    int npcm = 0;
    static const char *const labels[] = { "MENU", "STAGE", "PLANT", "MENU", "STAGE" };
    for (int index = 0; index < 5; index++) {
        const char *label = labels[index];
        Buf bank = {0};
        Map samples = {0};
        struct { int start, words; } done[512];
        /* The two decoders share a clock. Music Plant has 30 additional pitches,
         * Techno Base's chiptune break beats that need the memory. */
        int rate = index >= 2 ? RATE / 2 : RATE, first = npcm;
        int menu = *label == 'M', plant = *label == 'P';
        for (int i = 0; i < ninstruments; i++) {
            const Instrument *t = &instruments[i];
            int song = t->song, menu_song = song >= 201 && song <= 206;
            if (menu) {
                if (song != 212 && !menu_song) continue;
            } else if (menu_song || (song >= 300 && !plant)) continue;
            if (plant && (song == 135 || song == 212)) continue;
            Buf key = {0};
            puts_(&key, t->path);
            put8(&key, 0);
            put(&key, t->notes.n, t->notes.count * sizeof(Note));
            int s = map_find(&samples, key.p, key.n);
            if (s < 0) {
                double limit = 0;
                if (song >= 300) {
                    limit = song == 320 || song == 322 || song == 323 ? 1.55 : 0.38;
                    if ((song >= 300 && song <= 303) || song == 319 || song == 321 || song == 324 || song == 325) limit = 0.64;
                }
                Buf encoded = {0};
                sample(t->path, &t->notes, rate, limit, &encoded);
                s = map_add(&samples, key.p, key.n, 0);
                check(s < 512);
                done[s].start = bank.n / 2, done[s].words = encoded.n / 2;
                put(&bank, encoded.p, encoded.n);
                align(&bank, 512);
            }
            int volume = (int)m_round(57 + 20 * m_log10(t->gain / 127.0) / 1.5);
            int channel = song == 102 || song == 117 || song == 118 || song == 274 || song >= 300;
            putf(&pcm, "    { %d, %d, %d, %d, %d }, /* %s */\n", song, done[s].start, done[s].words, channel, volume, songs[song]);
            npcm++;
        }
        align(&bank, 2048);
        say("%s %d %d bytes %d PSG writes", label, samples.n, (int)bank.n, nwrites);
        check(bank.n <= (index < 3 ? 0xE000u : 0x7000u) * 2);
        putf(&banks, "    { %d, %d, %d, %d, %d },\n", (int)(archive.n / 2048), (int)(bank.n / 2048), first, npcm, rate == RATE ? 1 : 2);
        put(&archive, bank.p, bank.n);
    }
    out("build/sfx.bin", &archive);
    Buf h = {0};
    puts_(&h, "enum { SFX_MENU, SFX_STAGE, SFX_PLANT, SFX_MENU_LOW, SFX_STAGE_LOW };\n"
              "static const struct { u8 sector, sectors, first, end, rate; } sfx_banks[] = {\n");
    put(&h, banks.p, banks.n);
    puts_(&h, "};\nstatic const struct { u16 song, start, words; u8 channel, volume; } pcm_table[] = {\n");
    put(&h, pcm.p, pcm.n);
    puts_(&h, "};\nstatic const struct { u16 song, first, count; u8 channel; } psg_table[] = {\n");
    put(&h, psg.p, psg.n);
    puts_(&h, "};\nstatic const u16 psg_dividers[] = {\n");
    for (int i = 0; i < dividers.n; i++) putf(&h, i ? ", %d" : "%d", dividers.e[i].value);
    puts_(&h, "\n};\nstatic const u16 psg_writes[] = {\n");
    for (int i = 0; i < nwrites; i++) putf(&h, i ? ", %d" : "%d", writes[i]);
    puts_(&h, "\n};\n");
    out("build/sfx.h", &h);
}
