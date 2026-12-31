#pragma once

// The disc links these tables below the program, where a load or store reaches
// them from r0. The BIOS only keeps its vectors there, from 0x7F00.
#ifdef __v810__
#define LOW_RAM __attribute__((section(".zbss"), aligned(4)))
#else
#define LOW_RAM __attribute__((aligned(4)))
#endif

// Runs once a screen: small code matters more than speed.
#define COLD __attribute__((cold, minsize, noinline))
