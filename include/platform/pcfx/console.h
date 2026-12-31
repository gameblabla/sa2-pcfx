#pragma once
// The local multiplayer modes run the link cable game twice a tick, once per
// pad. Each run is a console: its own tasks, heap and logical tiles behind the
// pointers below, and its own copy of every small variable, which
// port/pcfx/resident.ld gathers in .bss_console and PcfxSelectConsole() swaps.
// Everything the two share is listed there, or marked with PCFX_SHARED.
#define PCFX_SHARED __attribute__((section(".bss.shared")))

extern PCFX_SHARED unsigned PcfxRunner; // The console that is running
extern int PcfxLocal; // Two consoles are linked
extern PCFX_SHARED int PcfxMatchOver; // Set once the last event of a match was exchanged

void PcfxSelectConsole(unsigned id);
