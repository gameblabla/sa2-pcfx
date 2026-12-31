#include <stddef.h>

// The SDK's versions work a byte at a time. These take their place at link
// time and move words when the addresses allow it.
typedef unsigned __attribute__((may_alias)) Word;
typedef unsigned short __attribute__((may_alias)) Half;

void *memset(void *dest, int value, size_t bytes)
{
    unsigned char *p = dest, *end = p + bytes;
    unsigned fill = (value & 255) * 0x01010101u;
    while (p < end && ((size_t)p & 3)) *p++ = (unsigned char)value;
    for (; end - p >= 32; p += 32) {
        Word *w = (Word *)p;
        w[0] = fill; w[1] = fill; w[2] = fill; w[3] = fill;
        w[4] = fill; w[5] = fill; w[6] = fill; w[7] = fill;
    }
    for (; end - p >= 4; p += 4) *(Word *)p = fill;
    while (p < end) *p++ = (unsigned char)value;
    return dest;
}

void *memcpy(void *restrict dest, const void *restrict source, size_t bytes)
{
    unsigned char *p = dest, *end = p + bytes;
    const unsigned char *s = source;
    unsigned skew = ((size_t)p ^ (size_t)s) & 3;
    if (!skew) {
        while (p < end && ((size_t)p & 3)) *p++ = *s++;
        for (; end - p >= 16; p += 16, s += 16) {
            unsigned a = ((const Word *)s)[0], b = ((const Word *)s)[1];
            unsigned c = ((const Word *)s)[2], d = ((const Word *)s)[3];
            ((Word *)p)[0] = a; ((Word *)p)[1] = b;
            ((Word *)p)[2] = c; ((Word *)p)[3] = d;
        }
        for (; end - p >= 4; p += 4, s += 4) *(Word *)p = *(const Word *)s;
    } else if (skew == 2) {
        while (p < end && ((size_t)p & 1)) *p++ = *s++;
        for (; end - p >= 2; p += 2, s += 2) *(Half *)p = *(const Half *)s;
    }
    while (p < end) *p++ = *s++;
    return dest;
}
