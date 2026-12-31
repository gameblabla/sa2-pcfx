/* The PC-FX asset converters. One source for both builds: native (make cd) and
 * WebAssembly (the web builder). Floating point is IEEE only, with no libm, so
 * the two give the same bytes. */
#ifndef GEN_H
#define GEN_H
#include <stddef.h>
#include <stdint.h>

typedef uint8_t u8; typedef uint16_t u16; typedef uint32_t u32; typedef uint64_t u64;
typedef int32_t i32; typedef int64_t i64;

void *memcpy(void *, const void *, size_t);
void *memmove(void *, const void *, size_t);
void *memset(void *, int, size_t);
int memcmp(const void *, const void *, size_t);
size_t strlen(const char *);

/* Memory is never freed; a build is one run. */
void *alloc(size_t n); /* zeroed, 16 byte aligned */
void die(const char *msg) __attribute__((noreturn));
#define check(x) ((x) ? (void)0 : die(__FILE__ ":" STR(__LINE__) ": " #x))
#define STR(x) STR_(x)
#define STR_(x) #x

typedef struct { u8 *p; size_t n, cap; } Buf;
void put(Buf *, const void *, size_t);
void put8(Buf *, u32);
void put16(Buf *, u32);
void put32(Buf *, u32);
void zeros(Buf *, size_t);
void align(Buf *, size_t);
void puts_(Buf *, const char *);
void putd(Buf *, i64);
/* printf with %d (i64 or int as given by putfmt's long long), %s only. */
void putf(Buf *, const char *fmt, ...);
static inline u32 get16(const u8 *p) { return p[0] | p[1] << 8; }
static inline u32 get32(const u8 *p) { return get16(p) | (u32)get16(p + 2) << 16; }
static inline void set16(u8 *p, u32 v) { p[0] = v; p[1] = v >> 8; }
static inline void set32(u8 *p, u32 v) { set16(p, v); set16(p + 2, v >> 16); }

/* A growing array of ints. */
typedef struct { i32 *v; int n, cap; } Ints;
void push(Ints *, i32);
/* Stable sort of indices or values. */
void sort(i32 *v, int n, int (*cmp)(i32, i32, void *), void *ctx);

/* A dictionary of byte strings in insertion order. */
typedef struct { const u8 *key; u32 len; i32 value; } Entry;
typedef struct { Entry *e; int n, cap; int *slot; int slots; } Map;
int map_find(const Map *, const void *key, size_t len); /* index or -1 */
int map_add(Map *, const void *key, size_t len, i32 value); /* index; keeps an old value */

/* Files, with paths relative to port/pcfx. */
typedef struct { const u8 *p; size_t n; } Data;
Data fs_read(const char *path); /* followed by a zero byte */
int fs_exists(const char *path);
void fs_write(const char *path, const void *p, size_t n);
void out(const char *path, const Buf *);
void say(const char *fmt, ...);

/* An indexed or grey image: one byte per pixel, and up to 256 RGB colors. */
typedef struct { int w, h, grey, ncolors; u8 *pix; u8 pal[768]; } Image;
Image img_read(const char *path);
Image img_new(int w, int h);
Image img_crop(const Image *, int x, int y, int w, int h);
void img_paste(Image *, const Image *, int x, int y);

/* Text. */
const char *find(const char *s, const char *needle); /* or NULL */
const char *skip_past(const char *s, const char *needle); /* dies if absent */
int parse_int(const char **s); /* the next number, decimal or 0x */
int next_number(const char **s, const char *end, i64 *value); /* not part of a word */
char *fmt(const char *f, ...);

/* The GBA palette line "r g b" as a Tetsu YUV word. */
int color(int r, int g, int b);
void pal_colors(const char *path, int first, int count, u16 *out); /* JASC lines */
int color_555(u32 rgb555);

/* math.c */
double m_sin(double), m_cos(double), m_exp(double), m_log10(double), m_pow2(double), m_i0(double);
static inline double m_sqrt(double x) { return __builtin_sqrt(x); }
static inline double m_round(double x) { return __builtin_rint(x); } /* half to even */
static inline double m_floor(double x) { return __builtin_floor(x); }
static inline int imin(int a, int b) { return a < b ? a : b; }
static inline int imax(int a, int b) { return a > b ? a : b; }
static inline double dmin(double a, double b) { return a < b ? a : b; }
static inline double dmax(double a, double b) { return a > b ? a : b; }

/* Shared by several converters. */
typedef struct { u32 key, off, size; u16 anim, w, h, pad; } Record;
typedef struct { const u8 *archive; size_t bytes; Record *r; int n; } Objects;
Objects objects_load(void);
/* 16x16 VDC cells to color indices: cw*16 by ch*16. */
u8 *cell_pixels(const u8 *cells, int w, int h);
/* A frame as hardware sprite pieces; see tiling.c. */
typedef struct { int flag, x, y, ncells; const u8 *cells; } Piece;
int tile_frame(const u8 *cells, int w, int h, int wide, const Piece **pieces);
typedef struct { int x, y; u8 data[128]; } Cell;
int encode_vdc_pieces(const u8 *buf, int w, int h, int empty, Cell **cells);
/* GBA 4bpp tiles to KING characters: 4096 lookup words, then patterns. */
void terrain_bank(const u8 *tiles, size_t bytes, const int *desc, int n, Buf *out);
void animated_bank(const u8 *tiles, size_t bytes, const int *desc, int n, int stride, int count, int delay,
                   const u8 *extra, size_t extra_bytes, Buf *bank, Buf *animation);
void scenery_bank(const u8 *data, size_t bytes, u32 base, u32 bg, const char *root, const char *name,
                  const int *fg, int nfg, Buf *out);
void waves(Buf *out);
/* actors.c, also used by the scenes. */
typedef struct { u32 key, off, size; int anim, w, h; } Sprite;
typedef struct { int desc, palettes, patterns, pieces; } BankSizes;
BankSizes make_bank(const u8 *selected, const Sprite *, int n, const u8 *art, int blocks, Buf *out);
int screen_sector(int id);

/* The converters, in dependency order. core and linker are "-" when the
 * linked screen and act images already exist. */
void gen_objects(void);
void gen_pack(const char *root, const char *header);
void gen_screens(const char *core, const char *linker);
void gen_acts(const char *core, const char *linker);
void gen_actors(void);
void gen_title(void);
void gen_charsel(void);
void gen_coursesel(void);
void gen_menus(void);
void gen_race(void);
void gen_scenes(void);
void gen_sfx(void);
#endif
