#ifndef PE_SOUNDBOX_H
#define PE_SOUNDBOX_H
#include <stdint.h>
/* Adapted from ParasiteEve/pcfx. Advance once per video field. */
void pe_soundbox_effect(unsigned channel, int busy);
void pe_soundbox_init(void);
typedef struct { uint32_t field; struct { uint32_t wait; uint16_t p; uint8_t low, high, control, balance, noise, wave; } channel[6]; } PeBoxPlace;     /* a place in a song: field = fields since its beginning, the loop
                                                 counts once; then where each channel is in the song's data and what its registers hold, so that going on costs nothing but six waves */
int  pe_soundbox_start(const uint8_t *fxm, const PeBoxPlace *from, unsigned softer);   /* from: 0, or a place of this song (field = 0: its beginning); softer: steps of 1.5 dB. 0 = not a song */
void pe_soundbox_stop(void);
void pe_soundbox_place(PeBoxPlace *o);       /* of the song that plays */
void pe_soundbox_hush(void);
void pe_soundbox_volume(unsigned steps);     /* 1.5 dB each below full; 63 = silent */
int  pe_soundbox_over(void);                 /* it has ended by itself */
void pe_soundbox_tick(void);
extern uint32_t g_pe_box[2];                 /* for the checks: fields played, data that was no song */
#endif
