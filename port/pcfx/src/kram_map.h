#pragma once

/*
 * Single source of truth for PC-FX KRAM and VDC VRAM layouts.
 *
 * KING owns 1 MiB of KRAM: two pages of 262,144 x 16-bit words (512 KiB each).
 * On real hardware, keep SCSI/CD DMA on the opposite page from active BG/CG
 * fetches (page 0 = BG/CG and ADPCM, page 1 = resident player bank / SCSI DMA).
 */

/* --- KING KRAM Page 0 (BG/CG fetches, 262,144 words = 512 KiB) --- */
#define KRAM_PAGE0_WORDS        0x40000u

#define KRAM_BG1_BAT_ADDR       0x00000u  /* 512x512 FG0 BAT: 4,096 words */
#define KRAM_BG1_BAT_WORDS      0x01000u
#define KRAM_BG2_BAT_ADDR       0x01000u  /* 512x512 FG1 BAT: 4,096 words */
#define KRAM_BG2_BAT_WORDS      0x01000u
#define KRAM_TERRAIN_CG_ADDR    0x02000u  /* Shared FG0/FG1 CG: up to 2048 4bpp tiles */
#define KRAM_TERRAIN_CG_WORDS   0x08000u  /* 32,768 words (64 KiB) */
#define KRAM_MUSIC_ADDR         0x0A000u  /* Samples of the current chiptune, 64 KiB */
#define KRAM_MUSIC_WORDS        0x08000u  /* The title's water needs them for CG: */
#define KRAM_TITLE_MUSIC_ADDR   0x19C00u  /* its music goes behind the menus' effects */
#define KRAM_LOW_ADPCM_ADDR     0x19000u  /* 7.9 kHz effects, 0xA000 up to here for Techno Base */
#define KRAM_ADPCM_ADDR         0x12000u  /* Resident HuC6230 ADPCM SFX bank (Bank A) */
#define KRAM_ADPCM_WORDS        0x0E000u  /* 57,344 words = 112 KiB (~14.5s @ 15.7 kHz) */

#define KRAM_BG0_BAT_ADDR       0x20000u  /* 512x512 clouds / extra BAT: 4,096 words */
#define KRAM_BG0_BAT_WORDS      0x01000u
#define KRAM_BG3_BAT_ADDR       0x21000u  /* 512x512 scenery BAT: 4,096 words */
#define KRAM_BG3_BAT_WORDS      0x01000u
#define KRAM_BG0_CG_ADDR        0x22000u  /* Clouds / title logo CG: 32,768 words */
#define KRAM_BG0_CG_WORDS       0x08000u
#define KRAM_BG3_CG_ADDR        0x2A000u  /* Scenery CG: up to 2048 4bpp tiles */
#define KRAM_BG3_CG_WORDS       0x08000u
#define KRAM_VDC1_OVERFLOW_ADDR 0x32000u  /* Free tail of Page 0: VDC1 overflow pool */
#define KRAM_VDC1_OVERFLOW_WORDS 0x0E000u /* 57,344 words = 112 KiB (896 patterns) */

/* A stage's resident jingle clips, in the gap above the longest scenery (below
 * 0x2C000). Split screen keeps its player poses out of both. */
#define KRAM_JINGLE_ADDR        0x2C000u
#define KRAM_JINGLE_WORDS       0x06000u
#define KRAM_FANFARE_ADDR       0x3E400u  /* Split screen only */
#define KRAM_FANFARE_WORDS      0x01C00u

/* Behind the clouds and the zone card, which are one bank of 8 KiB. */
#define KRAM_READY_ADDR         0x25000u  /* Samples of a chiptune that follows */
#define KRAM_READY_END          0x2A000u

_Static_assert(KRAM_BG1_BAT_ADDR + KRAM_BG1_BAT_WORDS <= KRAM_BG2_BAT_ADDR, "BG1/BG2 BAT overlap");
_Static_assert(KRAM_BG2_BAT_ADDR + KRAM_BG2_BAT_WORDS <= KRAM_TERRAIN_CG_ADDR, "BG2 BAT/terrain CG overlap");
_Static_assert(KRAM_TERRAIN_CG_ADDR + KRAM_TERRAIN_CG_WORDS <= KRAM_MUSIC_ADDR, "terrain CG/music overlap");
_Static_assert(KRAM_MUSIC_ADDR + KRAM_MUSIC_WORDS <= KRAM_ADPCM_ADDR, "music/ADPCM overlap");
_Static_assert(KRAM_ADPCM_ADDR + KRAM_ADPCM_WORDS <= KRAM_BG0_BAT_ADDR, "ADPCM/BG0 BAT overlap");
_Static_assert(KRAM_BG0_BAT_ADDR + KRAM_BG0_BAT_WORDS <= KRAM_BG3_BAT_ADDR, "BG0/BG3 BAT overlap");
_Static_assert(KRAM_BG3_BAT_ADDR + KRAM_BG3_BAT_WORDS <= KRAM_BG0_CG_ADDR, "BG3 BAT/BG0 CG overlap");
_Static_assert(KRAM_BG0_CG_ADDR + KRAM_BG0_CG_WORDS <= KRAM_BG3_CG_ADDR, "BG0/BG3 CG overlap");
_Static_assert(KRAM_BG3_CG_ADDR + KRAM_BG3_CG_WORDS <= KRAM_VDC1_OVERFLOW_ADDR, "BG3 CG/overflow overlap");
_Static_assert(KRAM_VDC1_OVERFLOW_ADDR + KRAM_VDC1_OVERFLOW_WORDS <= KRAM_PAGE0_WORDS, "Page 0 overflow");

/* --- KING KRAM Page 1 (Player + rotated sprite bank, 262,144 words = 512 KiB) --- */
#define KRAM_PAGE1_BASE         0x80000000u
#define KRAM_PAGE1_WORDS        0x40000u
#define KRAM_PLAYER_ADDR        0x00000u
#define KRAM_PLAYER_MAX_WORDS   0x40000u  /* Full 512 KiB available for player + rotated frames */

/* --- HuC6270 VDC0 & VDC1 VRAM (65,536 words = 128 KiB each) --- */
#define VDC_VRAM_WORDS          0x10000u
#define VDC_SATB_ADDR           0x0FF00u  /* 64 sprites x 4 words = 256 words */
#define VDC_PATTERN_WORDS       64u       /* One 16x16 4bpp sprite pattern = 128 bytes */
#define VDC_MAX_PATTERNS        (VDC_SATB_ADDR / VDC_PATTERN_WORDS) /* 1020 patterns */

/* VDC1 object bank partitioning:
 * The 32x32 map and the font of the HUD layer take the first 32 patterns.
 * Banks with <= 904 patterns stay 100% resident in VDC1.
 * Larger banks pin the first FIXED_OBJECTS patterns in VDC1 and stream the
 * remainder from overflow_tiles[] into a generation-tagged LRU cache.
 */
#define VDC1_SHARED_PATTERNS    52u /* Mirrored HUD and ring tiles */
#define VDC1_OBJECT_BASE        32u /* Multiple of 8 for 32x64 sprites */
#define VDC1_SHARED_BASE        (VDC_MAX_PATTERNS - VDC1_SHARED_PATTERNS - 32)
#define VDC1_OBJECT_PATTERNS    (VDC1_SHARED_BASE - VDC1_OBJECT_BASE)
#define VDC1_OBJECT_LIMIT       1728u
#define VDC1_CACHE_SLOTS        64u
#define VDC1_FIXED_OBJECTS      (VDC1_OBJECT_PATTERNS - VDC1_CACHE_SLOTS) /* 840 patterns */

_Static_assert((VDC1_OBJECT_LIMIT - VDC1_FIXED_OBJECTS) * VDC_PATTERN_WORDS <= KRAM_VDC1_OVERFLOW_WORDS, "VDC1 overflow exceeds KRAM tail");
_Static_assert(VDC1_FIXED_OBJECTS + VDC1_CACHE_SLOTS == VDC1_OBJECT_PATTERNS, "VDC1 partition mismatch");
_Static_assert(VDC_MAX_PATTERNS * VDC_PATTERN_WORDS <= VDC_SATB_ADDR, "VDC patterns overlap SATB");
_Static_assert(VDC_SATB_ADDR + 64u * 4u == VDC_VRAM_WORDS, "SATB size mismatch");
