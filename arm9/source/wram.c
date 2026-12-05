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

#include <nds.h>
#include "wram.h"

// --------------------------------------------------------------------------------
// Calculate the 256K mapping range.
// --------------------------------------------------------------------------------
static inline u32 nwRange256K(u32 base)
{
    u32 start = (base - NWRAM_BASE) / NWRAM_SLOT_SIZE;
    u32 end   = start + 8;

    return (start << 3) | (3u << 12) | (end << 19);
}

// --------------------------------------------------------------------------------
// Check whether NWRAM-A overlaps the requested address range.
// --------------------------------------------------------------------------------
static bool nwAOverlaps(u32 base, u32 size)
{
    u32 v      = NW_MBK6_A_RANGE;
    u32 aStart = NWRAM_BASE + (((v >> 4)  & 0x0FF) << 16);
    u32 aEnd   = NWRAM_BASE + (((v >> 20) & 0x1FF) << 16);

    return aStart < base + size && aEnd > base;
}

// --------------------------------------------------------------------------------
// Verify the mapped memory.
// Tests the first and last word of every 32K bank.
// --------------------------------------------------------------------------------
static bool nwVerify(u32 base, u32 size)
{
    const u32 banks = size / NWRAM_SLOT_SIZE;
    const u32 words = NWRAM_SLOT_SIZE / 4;

    vu32 *p = (vu32 *)base;

    for (u32 i = 0; i < banks; i++)
    {
        u32 sig = 0xA5000000u | (i * 0x010101u);

        p[i * words]             = sig;
        p[i * words + words - 1] = ~sig;
    }

    for (u32 i = 0; i < banks; i++)
    {
        DC_FlushRange((void *)&p[i * words], 4);
        DC_FlushRange((void *)&p[i * words + words - 1], 4);

        DC_InvalidateRange((void *)&p[i * words], 4);
        DC_InvalidateRange((void *)&p[i * words + words - 1], 4);
    }

    for (u32 i = 0; i < banks; i++)
    {
        u32 sig = 0xA5000000u | (i * 0x010101u);

        if (p[i * words]             != sig) return false;
        if (p[i * words + words - 1] != ~sig) return false;
    }

    return true;
}

// --------------------------------------------------------------------------------
// Read/write the appropriate range register.
// --------------------------------------------------------------------------------
static inline u32 nwGetRange(bool bankB)
{
    return bankB ? NW_MBK7_B_RANGE : NW_MBK8_C_RANGE;
}

// --------------------------------------------------------------------------------
// Set the address mapping range for NWRAM Bank B or C.
// --------------------------------------------------------------------------------
static inline void nwSetRange(bool bankB, u32 value)
{
    if (bankB)
        NW_MBK7_B_RANGE = value;
    else
        NW_MBK8_C_RANGE = value;
}

// --------------------------------------------------------------------------------
// Assign all eight physical banks to ARM9.
// --------------------------------------------------------------------------------
static inline void nwSetSlots(bool bankB)
{
    vu8 *slots = bankB ? NW_MBK_B_SLOTS : NW_MBK_C_SLOTS;

    for (int i = 0; i < 8; i++)
        slots[i] = NW_SLOT(i);
}

// --------------------------------------------------------------------------------
// Restore a bank's original slot configuration.
// --------------------------------------------------------------------------------
static inline void nwRestoreSlots(bool bankB, const u8 *saved)
{
    vu8 *slots = bankB ? NW_MBK_B_SLOTS : NW_MBK_C_SLOTS;

    for (int i = 0; i < 8; i++)
        slots[i] = saved[i];
}

// --------------------------------------------------------------------------------
// Check that all eight slot registers accepted their configuration.
// --------------------------------------------------------------------------------
static inline bool nwCheckSlots(bool bankB)
{
    vu8 *slots = bankB ? NW_MBK_B_SLOTS : NW_MBK_C_SLOTS;

    for (int i = 0; i < 8; i++)
        if (slots[i] != NW_SLOT(i))
            return false;

    return true;
}

// --------------------------------------------------------------------------------
// Allocate NWRAM.
// size must be WRAM_SIZE_256K or WRAM_SIZE_512K.
// --------------------------------------------------------------------------------
static void *nwramMap(u32 size)
{
    if (!isDSiMode()) return NULL;

    u32 prot = NW_MBK9_WRPROT;

    // MBK9 bits 8-15 = B, bits 16-23 = C.
    bool canB = !(prot & 0x0000FF00u);
    bool canC = !(prot & 0x00FF0000u);

    if (size == WRAM_SIZE_512K)
    {
        if (!canB || !canC) return NULL;
    } else
    {
        if (!canB && !canC) return NULL;
    }

    // Save original configuration.
    u8 savedB[8], savedC[8];

    for (int i = 0; i < 8; i++)
    {
        savedB[i] = NW_MBK_B_SLOTS[i];
        savedC[i] = NW_MBK_C_SLOTS[i];
    }

    u32 savedBr = NW_MBK7_B_RANGE;
    u32 savedCr = NW_MBK8_C_RANGE;

    // 256K: try B, then C.
    // 512K: use B and C together.
    for (int bank = 0; bank < (size == WRAM_SIZE_512K ? 1 : 2); bank++)
    {
        bool useB = true;

        if (size == WRAM_SIZE_256K)
        {
            // Prefer B, but use C if B isn't available.
            useB = (bank == 0);

            if (useB && !canB) continue;
            if (!useB && !canC) continue;
        }

        // Search for an available address window.
        u32 step = (size == WRAM_SIZE_512K)
                 ? WRAM_SIZE_512K
                 : WRAM_SIZE_256K;

        for (u32 base = NWRAM_BASE; base + size <= 0x04000000u;  base += step) 
        {
            if (nwAOverlaps(base, size))
                continue;

            // Configure the selected physical banks.
            if (size == WRAM_SIZE_512K) 
            {
                nwSetSlots(true);
                nwSetSlots(false);

                nwSetRange(true, nwRange256K(base));
                nwSetRange(false, nwRange256K(base + NWRAM_HALF_SIZE));
            }
            else 
            {
                nwSetSlots(useB);
                nwSetRange(useB, nwRange256K(base));
            }

            // Confirm the slot registers accepted the changes.
            bool ok;

            if (size == WRAM_SIZE_512K)
            {
                ok = nwCheckSlots(true) && nwCheckSlots(false);
            }
            else 
            {
                ok = nwCheckSlots(useB);
            }

            // Verify actual physical memory.
            if (ok && nwVerify(base, size))
            {
                DC_InvalidateRange((void *)base, size);
                return (void *)base;
            }
        }
    }

    // Nothing worked: restore the original configuration.
    nwRestoreSlots(true, savedB);
    nwRestoreSlots(false, savedC);

    NW_MBK7_B_RANGE = savedBr;
    NW_MBK8_C_RANGE = savedCr;

    return NULL;
}

// --------------------------------------------------------------------------
// Unified WRAM allocator.
//
// size:    WRAM_SIZE_256K or WRAM_SIZE_512K
//
// The first allocation determines the cached allocation size.
// Subsequent calls must request that same size. Returns NULL if memory
// could not be properly allocated out of the WRAM pool. If this routine
// is called when running in DS-Compatibility mode (DS-Lite, R4 card, etc)
// then it will return NULL as there would be no WRAM available to grab.
// --------------------------------------------------------------------------
void *WRAM_Allocate(u32 size)
{
    static void *cached = NULL;
    static u32   cachedSize = 0;

    if (size != WRAM_SIZE_256K && size != WRAM_SIZE_512K)
        return NULL;

    if (cached) 
    {
        if (size != cachedSize) return NULL; // Must be same as before...
        return cached;
    }

    cached = nwramMap(size);

    if (!cached) return NULL;   // Couldn't grab the WRAM... maybe not a DSi

    cachedSize = size;

    return cached;
}

// End of file
