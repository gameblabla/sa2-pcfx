/* match SOURCE TARGET OPS LITERALS: express TARGET as copies from SOURCE.
 * OPS holds little-endian triples {literal bytes, copy bytes, copy offset}. */
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#define HB 22
#define MIN 12
static unsigned char *load(const char *p, long *n) {
    FILE *f = fopen(p, "rb");
    if (!f) { perror(p); exit(1); }
    fseek(f, 0, SEEK_END); *n = ftell(f); rewind(f);
    unsigned char *b = malloc(*n + 16);
    if (fread(b, 1, *n, f) != (size_t)*n) { perror(p); exit(1); }
    fclose(f);
    return b;
}
static uint32_t hash(const unsigned char *p) {
    uint64_t v; memcpy(&v, p, 8);
    return (v * 0x9E3779B97F4A7C15ull) >> (64 - HB);
}
int main(int argc, char **argv) {
    if (argc != 5) return 2;
    long n, m;
    unsigned char *s = load(argv[1], &n), *t = load(argv[2], &m);
    int *head = malloc(sizeof *head << HB), *next = malloc(sizeof *next * (n + 1));
    memset(head, -1, sizeof *head << HB);
    for (long i = n - 8; i >= 0; i--) { uint32_t k = hash(s + i); next[i] = head[k]; head[k] = i; }
    FILE *ops = fopen(argv[3], "wb"), *lit = fopen(argv[4], "wb");
    long start = 0, i = 0, expect = -1;
    while (i < m) {
        long best = 0, at = 0;
        if (i + 8 <= m) {
            /* Data usually continues where the last copy left off. */
            if (expect >= 0 && expect + (i - start) < n) {
                long p = expect + (i - start), l = 0;
                while (i + l < m && p + l < n && t[i + l] == s[p + l]) l++;
                best = l; at = p;
            }
            int tries = 128;
            for (int p = head[hash(t + i)]; p >= 0 && tries--; p = next[p]) {
                long l = 0;
                while (i + l < m && p + l < n && t[i + l] == s[p + l]) l++;
                if (l > best) { best = l; at = p; }
            }
        }
        if (best >= MIN) {
            uint32_t r[3] = { i - start, best, at };
            fwrite(r, 4, 3, ops);
            fwrite(t + start, 1, i - start, lit);
            i += best; start = i; expect = at + best;
        } else i++;
    }
    if (start < m) {
        uint32_t r[3] = { m - start, 0, 0 };
        fwrite(r, 4, 3, ops);
        fwrite(t + start, 1, m - start, lit);
    }
    return fclose(ops) || fclose(lit);
}
