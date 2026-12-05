// ===================================================================================================
// NWRAM allocate for DSi homebrew programs. Allocates 256K or 512K block of semi-fast 'New' WRAM.
//
// Copyright (c) 2026 Dave Bernazzani (wavemotion-dave) - you are free to use these routines in any
// way you see fit, including modification of any kind provided wavemotion-dave is thanked profusely.
//
// The DSi has 768K of 'New Working RAM' aka NWRAM. Of this, 512K is generally available to
// homebrew programs. The older DS-Lite/Phat does not have this NWRAM (only the legacy WRAM
// which is much smaller and generally dedicated to the ARM7 processor).
//
// This NWRAM has some benefits - it's 32-bits wide and reasonably fast even when uncached.
// It makes for a great area to store big look-up tables or to store chunks of memory you
// need to copy in/out of main RAM. Because the NWRAM is uncached by default, it also relieves
// some pressure of the main Data line cache of the ARM9 (that is, accessing this NWRAM will
// not push something out of the preciously small ARM9 data cache).
//
// This file has one main API interface: WRAM_Allocate() which will return a pointer to the
// start of 256K or 512K chunk of NWRAM provided it is called on a DSi. On a DS-Lite or
// otherwise running in DS Compatibilty mode (R4 card or similar), it will return NULL.
//
// ARM9 Memory Timings Comparison (Measured in 33.51 MHz Bus Cycles)
// Note: 1 bus cycle = 2 ARM9 CPU cycles @ 67 MHz, or 4 ARM9 CPU cycles @ 134 MHz (DSi Mode)
// Note: in the table, Nxx is Non-Sequential and Sxx is Sequential. So S32 is a 32-bit sequential
// read. Non-sequential means is that the next read is NOT coming right after the last read address.
// =================================================================================================
//
// Attribute         | Main RAM          | Main RAM (Miss /  | LCD VRAM          | DSi NWRAM
//                   | (Cache Hit)       | Uncached)         | (VRAM_x_LCD)      | (Banks A, B, C)
// ------------------+-------------------+-------------------+-------------------+------------------
// Bus Width         | 32-bit (Internal) | 16-bit            | 16-bit            | 32-bit
// Data Read N32/S32 | 0.5 / 0.5 cyc     | 23 cyc (fill) /   | 5 cyc / 2 cyc     | 4 cyc / 1 cyc
//                   | (1 CPU cyc @67MHz)| 10 N32, 2 S32     |                   |
// Data Read N16/S16 | 0.5 / 0.5 cyc     | 23 cyc (fill) /   | 4 cyc / 1 cyc     | 4 cyc / 1 cyc
//                   |                   | 9 N16, 1 S16      |                   |
// Code Fetch (N32)  | 0.5 cyc           | 23 cyc (fill) /   | 5 cyc             | 4 cyc
//                   |                   | 9 cyc (uncached)  |                   |
// CPU Writes (32b)  | ~0.5 cyc          | ~10 N32 / 2 S32   | 5 N32 / 2 S32     | 4 N32 / 1 S32
//                   | (if WB not full)  | (stalls on WB)    | (bypasses WB)     | (bypasses WB)
// 8-bit Writes      | Supported         | Supported         | Ignored on ARM9   | Supported
// Bus Contention    | None              | Yes (ARM7 & DMA)  | None in LCDC mode | None (Exclusive
//                   |                   |                   | (+1 if BG/OBJ/Tex)| to core/DSP)
// MPU Cacheability  | Cached            | Uncached          | Uncached          | Uncached
//                   | (0x02000000)      | (+0x00800000 mir) |                   | (default libnds)
//
// -------------------------------------------------------------------------------------------------
// Key Takeaways:
//  - WB = 8-word Write Buffer (Main RAM is write-through; bulk writes stall to 2 cyc/word).
//  - NWRAM achieves 2x sequential 32-bit throughput vs VRAM/Main RAM (1 cyc vs 2 cyc per word).
//  - Cache misses fetch an entire 8-word (32-byte) line (~23-24 bus cycles).
// ===================================================================================================

#ifndef __WRAM_H__
#define __WRAM_H__

// ------------------------------------------------------
// Supports 256K (Bank B or C) and 512K (Banks B + C).
// ------------------------------------------------------

#define WRAM_SIZE_256K     (256 * 1024)
#define WRAM_SIZE_512K     (512 * 1024)

#define NWRAM_BASE         0x03000000u
#define NWRAM_SLOT_SIZE    0x8000u
#define NWRAM_HALF_SIZE    0x40000u

#define NW_MBK_B_SLOTS     ((vu8 *)0x04004044)
#define NW_MBK_C_SLOTS     ((vu8 *)0x0400404C)
#define NW_MBK6_A_RANGE    (*(vu32 *)0x04004054)
#define NW_MBK7_B_RANGE    (*(vu32 *)0x04004058)
#define NW_MBK8_C_RANGE    (*(vu32 *)0x0400405C)
#define NW_MBK9_WRPROT     (*(vu32 *)0x04004060)

#define NW_SLOT(offset)    (0x80u | ((offset) << 2))

extern void *WRAM_Allocate(u32 size);

#endif  /* __WRAM_H__ */
