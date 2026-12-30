#ifndef PCFX_ACT_H
#define PCFX_ACT_H

enum ActStream { ACT_INTERACTABLES, ACT_ENEMIES, ACT_ITEMS, ACT_RINGS, ACT_STREAM_COUNT };

int PcfxPrepareStage(unsigned level);

// Managers mutate entity markers. Keep the CD image intact for retries.
void *PcfxCreateStream(enum ActStream kind);
void PcfxRestoreStream(enum ActStream kind, void *dest);

#endif
