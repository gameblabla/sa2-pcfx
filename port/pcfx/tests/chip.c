#include <assert.h>
#include <stdio.h>
#include <stdint.h>
#include "pe_soundbox.h"
typedef uint16_t u16;
typedef uint8_t u8;
#include "chip.h"
#include "chip_pcm.h"
#include "kram_map.h"

static unsigned armed, hits, room;
static void chip_pcm_arm(unsigned ch) { armed |= 1u << ch; }
static void chip_pcm_stop(unsigned ch) { assert(ch < 2); }
static void chip_pcm_volume(unsigned ch, unsigned l, unsigned r) { assert(ch < 2 && l < 64 && r < 64); }
static void chip_pcm_play(unsigned ch, unsigned start, unsigned words, unsigned l, unsigned r)
{
    assert(armed & 1u << ch);
    armed &= ~(1u << ch);
    assert(!(start & 255) && words && start + words <= room && l < 64 && r < 64);
    hits++;
}

static unsigned notes;
static unsigned lfo_control = ~0u;
void host_out(unsigned port, unsigned value)
{
    if (port == 0x108 && (value & 128)) notes++;
    assert(port <= 0x112);
    if (port == 0x110) assert(value);       /* the manual forbids 0 */
    if (port == 0x112) lfo_control = value;
}

int main(void)
{
    FILE *bank = fopen("build/chip.bin", "rb");
    static uint8_t song[CHIP_SECTORS * 2048];
    assert(bank);
    pe_soundbox_init();
    assert(lfo_control == 0);               /* channel 2 is a tone */
    unsigned next = 0;
    for (unsigned i = 0; i < sizeof chip_tracks / sizeof *chip_tracks; i++) {
        assert(chip_tracks[i].sector == next);
        next += chip_tracks[i].count + chip_tracks[i].clips[0] + chip_tracks[i].clips[1];
        fseek(bank, chip_tracks[i].sector * 2048L, SEEK_SET);
        unsigned size = chip_tracks[i].count * 2048;
        assert(size <= sizeof song && fread(song, 1, size, bank) == size);
        assert(pe_soundbox_start(song, NULL, 2));
        unsigned frames = song[34] + 256 * song[35];
        unsigned loop = song[32] + 256 * song[33];
        notes = 0;
        for (unsigned f = 0; f < frames; f++) {
            pe_soundbox_tick();
            assert(!pe_soundbox_over());
        }
        assert(notes);
        pe_soundbox_tick();
        if (song[5]) {
            assert(loop < frames);
            PeBoxPlace pos;
            pe_soundbox_place(&pos);
            assert(!pe_soundbox_over() && pos.field == loop + 1);
        } else assert(pe_soundbox_over());
        // The samples keep to their memory at both rates, twice around the loop.
        for (unsigned half = !chip_tracks[i].clips[0]; half < 2; half++) {
            unsigned title = chip_tracks[i].song == 1 || chip_tracks[i].song == 2;
            room = chip_tracks[i].clips[half] * 1024u;
            assert(room <= (title ? 0x20000 - KRAM_TITLE_MUSIC_ADDR : !chip_tracks[i].clips[0]
                            ? KRAM_LOW_ADPCM_ADDR - KRAM_MUSIC_ADDR : KRAM_MUSIC_WORDS));
            chip_lane_start(song + chip_tracks[i].pcm, half);
            unsigned first = hits = 0;
            for (unsigned f = 0; f < 2 * frames - loop; f++) {
                if (f == frames) first = hits;
                chip_lane_tick();
                chip_lane_play();
                assert(chip_lane.stream < song + size);
            }
            chip_lane_stop();
            assert(!armed && (!first || !song[5] || hits > first));
        }
    }
    fseek(bank, 0, SEEK_END);
    assert(ftell(bank) == next * 2048L);
    fclose(bank);
}
