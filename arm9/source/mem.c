// =====================================================================================
// Copyright (c) 2025-2026 Dave Bernazzani (wavemotion-dave)
//
// Copying and distribution of this emulator, its source code and associated
// readme files, with or without modification, are permitted in any medium without
// royalty provided this copyright notice is used and wavemotion-dave and eyalabraham
// (Dragon 32 emu core) are thanked profusely.
//
// The Micro-DS emulator is offered as-is, without any warranty. Please see readme.md
// =====================================================================================
#include <nds.h>
#include <string.h>

#include "mem.h"
#include "tape.h"
#include "MicroDS.h"
#include "MicroUtils.h"

// ------------------------------------------------------------------------
// RAM on the MC-10 in general is laid out as follows:
//
// 0000-001F Internal MC6803 Registers (Ports, Timers, etc)
// 0020-007F Unmapped
// 0080-00FF Internal MC6803 RAM (128 bytes built into the CPU)
// 0100-3FFF Unmapped - a real MC-10 returns floating address back as data
// 4000-41FF External RAM (Main video RAM area sits in these 512 bytes)
// 4200-4FFF External RAM for BASIC and program use
// 5000-8FFF Expanded RAM - the 16K RAM module maps here
// 9000-BFFF IO Map though generally only BFFF is used (could map RAM)
// C000-DFFF Mirror of the MICROBASIC ROM (unless 16K ROM loaded)
// E000-FFFF MICROBASIC ROM sits here with the vectors in the last area
// ------------------------------------------------------------------------

uint8_t  Memory[MEMORY_SIZE] __attribute__((aligned(8)));                       // 64K Memory Space for the MC-10
uint8_t  MCX128_SHADOW_RAM[MCX128_SHADOW_RAM_SIZE] __attribute__((aligned(8))); // MC-10 RAM hidden while P1 selects bank 1 for the MCX-128 expansion
uint8_t  *Memory_MCX128;                                                        // The 128K of MCX-128 backing RAM (on DSi this will be NWRAM else heap)

uint16_t io_start             __attribute__((section(".dtcm"))) = 0x9000;   // Will be moved up closer to BFFF to allow for more RAM expansion on MCX machines
uint8_t  counter_read_latch   __attribute__((section(".dtcm"))) = 0x00;     // Reading the high-byte of the Timer-Counter latches the low byte

uint8_t mcx128_ram_bank0      __attribute__((section(".dtcm"))) = 0x00;     // For management of MCX RAM banking
uint8_t mcx128_ram_bank1      __attribute__((section(".dtcm"))) = 0x00;     // For management of MCX RAM banking
uint8_t mcx128_rom_bank       __attribute__((section(".dtcm"))) = 0x00;     // For management of MCX ROM banking

uint8_t mcx_sd_bank_c000      __attribute__((section(".dtcm"))) = 0x00;     // For management of MCX32-SD ROM banking
uint8_t mcx_sd_bank_e000      __attribute__((section(".dtcm"))) = 0x00;     // For management of MCX32-SD ROM banking

uint8_t mcx_remap_enabled     __attribute__((section(".dtcm"))) = 0;        // MCX32-SD: $4200-$43FF reads from $0200-$03FF
uint8_t tcsr_armed            __attribute__((section(".dtcm"))) = 0;        // Flags (OCF/TOF) that were set when TCSR was last read
uint8_t mcx_control_status    __attribute__((section(".dtcm"))) = 0;        // MCX32-SD status/control register (not yet fully emulated)

u8 beeper_cyc[BEEP_MAX] __attribute__((section(".dtcm")));
u8 beeper_cnt   __attribute__((section(".dtcm"))) = 0;
u8 beeper_start __attribute__((section(".dtcm"))) = 0;  // level at start of this scanline
u8 beeper_now   __attribute__((section(".dtcm"))) = 0;  // current level

// Upper byte = column mask
// Lower byte = row mask

#define KBD_MAP(col, row) (((col) << 8) | (row))

static uint16_t kbd_lookup[256] __attribute__((section(".dtcm"))) =
{
    [KBD_ATSIGN] = KBD_MAP(0x01, 0x01),
    [KBD_H]      = KBD_MAP(0x01, 0x02),
    [KBD_P]      = KBD_MAP(0x01, 0x04),
    [KBD_X]      = KBD_MAP(0x01, 0x08),
    [KBD_0]      = KBD_MAP(0x01, 0x10),
    [KBD_8]      = KBD_MAP(0x01, 0x20),

    [KBD_A]      = KBD_MAP(0x02, 0x01),
    [KBD_I]      = KBD_MAP(0x02, 0x02),
    [KBD_Q]      = KBD_MAP(0x02, 0x04),
    [KBD_Y]      = KBD_MAP(0x02, 0x08),
    [KBD_1]      = KBD_MAP(0x02, 0x10),
    [KBD_9]      = KBD_MAP(0x02, 0x20),

    [KBD_B]      = KBD_MAP(0x04, 0x01),
    [KBD_J]      = KBD_MAP(0x04, 0x02),
    [KBD_R]      = KBD_MAP(0x04, 0x04),
    [KBD_Z]      = KBD_MAP(0x04, 0x08),
    [KBD_2]      = KBD_MAP(0x04, 0x10),
    [KBD_COLON]  = KBD_MAP(0x04, 0x20),

    [KBD_C]      = KBD_MAP(0x08, 0x01),
    [KBD_K]      = KBD_MAP(0x08, 0x02),
    [KBD_S]      = KBD_MAP(0x08, 0x04),
    [KBD_3]      = KBD_MAP(0x08, 0x10),
    [KBD_SEMI]   = KBD_MAP(0x08, 0x20),

    [KBD_D]      = KBD_MAP(0x10, 0x01),
    [KBD_L]      = KBD_MAP(0x10, 0x02),
    [KBD_T]      = KBD_MAP(0x10, 0x04),
    [KBD_4]      = KBD_MAP(0x10, 0x10),
    [KBD_COMMA]  = KBD_MAP(0x10, 0x20),

    [KBD_E]      = KBD_MAP(0x20, 0x01),
    [KBD_M]      = KBD_MAP(0x20, 0x02),
    [KBD_U]      = KBD_MAP(0x20, 0x04),
    [KBD_5]      = KBD_MAP(0x20, 0x10),
    [KBD_DASH]   = KBD_MAP(0x20, 0x20),

    [KBD_F]      = KBD_MAP(0x40, 0x01),
    [KBD_N]      = KBD_MAP(0x40, 0x02),
    [KBD_V]      = KBD_MAP(0x40, 0x04),
    [KBD_ENTER]  = KBD_MAP(0x40, 0x08),
    [KBD_6]      = KBD_MAP(0x40, 0x10),
    [KBD_PERIOD] = KBD_MAP(0x40, 0x20),

    [KBD_G]      = KBD_MAP(0x80, 0x01),
    [KBD_O]      = KBD_MAP(0x80, 0x02),
    [KBD_W]      = KBD_MAP(0x80, 0x04),
    [KBD_SPACE]  = KBD_MAP(0x80, 0x08),
    [KBD_7]      = KBD_MAP(0x80, 0x10),
    [KBD_SLASH]  = KBD_MAP(0x80, 0x20)
};

// -------------------------------------------------------------
// MCX window buffers and copy lengths are all 8-byte aligned
// so we perform the copy as fast as we can in 64-bit chunks...
// -------------------------------------------------------------
__attribute__((noinline)) ITCM_CODE static void mcx_copy_u64(void *destination, const void *source, size_t bytes)
{
    u32 *dst = destination;
    const u32 *src = source;

    size_t count = bytes >> 5;

    while (count--)
    {
        asm volatile(
            "ldmia %0!, {r2, r3}\n"
            "stmia %1!, {r2, r3}\n"
            "ldmia %0!, {r2, r3}\n"
            "stmia %1!, {r2, r3}\n"
            "ldmia %0!, {r2, r3}\n"
            "stmia %1!, {r2, r3}\n"
            "ldmia %0!, {r2, r3}\n"
            "stmia %1!, {r2, r3}\n"
            : "+r"(src), "+r"(dst)
            :
            : "r2", "r3", "memory"
        );
    }
}

/*------------------------------------------------
 * mem_init()
 *
 *  Initialize the memory module. Clear RAM and
 *  setup the memory boundary based on machine type.
 *
 */
void mem_init(void)
{
    // ----------------------------------------------------------------------------------
    // Initialize the memory map... fill with FF and then clear out RAM areas.
    // Technically the RAM areas would be random, but we use the zero value which
    // helps save state compression and really no program should rely on random values.
    // ----------------------------------------------------------------------------------
    memset(Memory, 0xFF, sizeof(Memory));   // Fill with FF and clear below
    Memory[0xBFFF] = 0x00;                  // For the MC-10 IO/VDG port
    memset(Memory+0x0000, 0x00, 0x100);     // CPU on-chip RAM and CPU registers
    memset(Memory+0x4000, 0x00, 0x1000);    // Internal RAM / VDG Memory

    if (myConfig.machine == MACHINE_MCX128)
    {
        memset(Memory+0x0000, 0x00, 0xC000); // Clear pretty much everything not ROM
        memset(MCX128_RAM, 0, MCX128_RAM_SIZE);
        memset(MCX128_SHADOW_RAM, 0, sizeof(MCX128_SHADOW_RAM));
    }
    else if (myConfig.machine == MACHINE_MCX32SD)
    {
        memset(Memory+0x4000, 0x00, 0x1000); // Clear pretty much everything up to IO space
    }
    else if (myConfig.machine == MACHINE_32K)
    {
        memset(Memory+0x0000, 0x00, 0xC000); // Clear pretty much everything not ROM
    }
    else // We are a 20K machine
    {
        memset(Memory+0x5000, 0x00, 0x4000); // Clear 16K Expansion RAM
    }

    // -------------------------------------------------------------
    // Default machine is 20K (4K internal + 16K RAM expansion)
    // but we allow an expanded 32K version that maps RAM up
    // to the last 256 byte page of memory before the ROM starts.
    // We also support the MCX-128 and MCX32-SD with their RAM maps.
    // -------------------------------------------------------------
    if (myConfig.machine == MACHINE_MCX128)
    {
        io_start = 0xBF00;
    }
    else if (myConfig.machine == MACHINE_MCX32SD)
    {
        io_start = 0xB000;  // Technically 0xB800 with deadspace below, but nothing well-behaved should care
    }
    else if (myConfig.machine == MACHINE_32K)
    {
        io_start = 0xBFF0;
    }
    else // Standard 20K or 4K machine...
    {
        io_start = 0x9000;
    }

    mcx128_ram_bank0 = 0x00;
    mcx128_ram_bank1 = 0x00;
    mcx128_rom_bank  = 0x00;

    mcx_sd_bank_c000 = 0x00;
    mcx_sd_bank_e000 = 0x00;

    counter_read_latch = 0x00;

    mcx_remap_enabled = 0;
    mcx_control_status = 0;

    tcsr_armed = 0;

    mcx32_sd_reset();
}


// ------------------------------------------------------------------------
// For the MCX32-SD, there is a remap area at $4200-$43FF that is shifted
// down to $200-$3FF. This cause the reads to fetch from $200-$3FF but 
// writes go to both $4200-$43FF as well as $200-$3FF.
// ------------------------------------------------------------------------
void mcx32_sd_set_remap(uint8_t enabled)
{
    if (myConfig.allowRemap)
    {
        mcx_remap_enabled = (myConfig.machine == MACHINE_MCX32SD && enabled) ? 1 : 0;
    }
}


// ------------------------------------------------------------------------
// Port 2 (memory address 0x0003) has 3 special keyboard keys mapped into
// it... SHIFT, CONTROL and BREAK. Depending on what value was written to
// Memory[2], we could be scanning for one or more of these special keys.
// ------------------------------------------------------------------------
ITCM_CODE uint8_t read_kbd_lo(void)
{
    uint8_t ret = 0x04; // No RS232 input

    for (int i=0; i<kbd_keys_pressed; i++)
    {
        uint8_t scan_code = (uint8_t) kbd_keys[i];

        if (((Memory[2] & 0x01) == 0))
        {
            if ((scan_code == KBD_CTRL) || ctrl_key) ret |= 0x02;
        }

        if ((Memory[2] & 0x04) == 0)
        {
            if (scan_code == KBD_BREAK) ret |= 0x02;
        }

        if (((Memory[2] & 0x80) == 0))
        {
            if ((scan_code == KBD_SHIFT) || shift_key) ret |= 0x02;
        }
    }

    return ~ret;
}

// -------------------------------------------------------------------------
// This is the keyboard port that is normally read at 0xbfff and contains
// all pressable keys on the MC-10 except SHIFT, CONTROL and BREAK which
// are handled by the read at port Memory[3]. The value written to Memory[2]
// will indicate which columns are being scanned (a 0-bit represents an
// active column). Here is the layout of the keymap:
//
//   Column 0   1   2   3   4   5   6   7
//Row-0:    @   A   B   C   D   E   F   G
//Row-1:    H   I   J   K   L   M   N   O
//Row-2:    P   Q   R   S   T   U   V   W
//Row-3:    X   Y   Z              ENT SPC
//Row-4:    0   1   2   3   4   5   6   7
//Row-5:    8   9   :   ;   ,   -   .   /
// -------------------------------------------------------------------------
ITCM_CODE uint8_t read_kbd_hi(void)
{
    uint8_t ret = 0;
    uint8_t select = Memory[2];

    for (int i = 0; i < kbd_keys_pressed; i++)
    {
        uint16_t key = kbd_lookup[(uint8_t)kbd_keys[i]];

        if (!(select & (key >> 8)))
            ret |= key;
    }

    return ~ret;
}

// --------------------------------------------------------------
// This is called whenever a memory address has been accessed
// that is normally unmapped. This generally returns the low
// byte of the address so accessed - essentially a floating bus.
// --------------------------------------------------------------
__attribute__((noinline)) ITCM_CODE uint8_t read_mem_slow(int address)
{
    if ((address & 0xFE00) == 0x4200) // Potentially in the remap area...
    {
        if (mcx_remap_enabled) return Memory[address & 0x3FF];
    }
    
    if ((address >= 0x100 && address < 0x2000) && ((myConfig.machine != MACHINE_MCX128 && myConfig.machine != MACHINE_MCX32SD)))
    {
        return address & 0xFF; // Floating bus
    }
    
    return Memory[address]; // Otherwise return the memory contents
}


// ------------------------------------------------------------------------
// This is called whenever non zero-page memory is written to sort out if
// the area is actually writable. It's kept in ITCM but not inlined as the
// CPU core will expand past the ITCM limits if this is inlined... 
// ------------------------------------------------------------------------
__attribute__((noinline)) ITCM_CODE void write_mem_slow(int address, int data)
{
    if (address >= 0x4000 && address < io_start)
    {
        Memory[address] = (uint8_t)data;
        if ((address & 0xFE00) == 0x4200)
        {
            if (mcx_remap_enabled)
            {
                Memory[address & 0x3FF] = (uint8_t)data;
            }
        }
    }
    else if (address >= io_start && address <= 0xbfff)
    {
        io_write(address, data);
    }
    else // Check the MCX machines...
    {
        if (myConfig.machine == MACHINE_MCX128 || myConfig.machine == MACHINE_MCX32SD)
        {
            if (myConfig.machine == MACHINE_MCX128)
            {
                if (address >= 0xC000) // In the 'ROM' area?
                {
                    // Writes always reach the MCX-128 backing RAM
                    uint8_t bank = (address >= 0xFF00) ? 0 : mcx128_ram_bank0;
                    MCX128_RAM[(bank * 0x10000) + address] = (uint8_t)data;

                    // MCX-128 might have RAM in one or both upper 8K banks...
                    if (mcx128_rom_bank == 3 ||
                        ((mcx128_rom_bank == 1 || mcx128_rom_bank == 2) && address < 0xE000))
                    {
                        Memory[address] = (uint8_t)data;
                    }
                    // Otherwise we have ROM here so don't update main memory...
                }
                else // On the MCX-128, we allow the write pretty much anywhere else...
                {
                    Memory[address] = (uint8_t)data;
                }
            }
            else // For MCX32-SD
            {
                // ------------------------------------------------------------------
                // These ranges are writable for 32K:  $0020-$1FFF, $5000-$AFFF
                // The main mem_write() routine already handled < $80 and $4000-IO
                // start so all we have to allow here is any address below $2000
                // ------------------------------------------------------------------
                if (address <= 0x1FFF)
                {
                    Memory[address] = data;
                }
            }
        }    
    }
}

// ----------------------------------------------------------------------------
// The MCX-128 allows different chunks of memory to be made available in the
// 0xC000-0xFFFF memory area. By default, the 16K MCXBASIC 2.1 is resident.
// ----------------------------------------------------------------------------
__attribute__((noinline)) void mcx128_sync_memory_map(void)
{
    uint32_t bank_offset = mcx128_ram_bank0 * 0x10000;

    switch (mcx128_rom_bank)
    {
        case 0:
            mem_load_rom(0xc000, MCXBASIC, sizeof(MCXBASIC));
            break;

        case 1:
            mcx_copy_u64(Memory + 0xc000, MCX128_RAM + bank_offset + 0xc000, 0x2000);
            mem_load_rom(0xe000, MCXBASIC + 0x2000, 0x2000);
            break;

        case 2:
            mcx_copy_u64(Memory + 0xc000, MCX128_RAM + bank_offset + 0xc000, 0x2000);
            mem_load_rom(0xe000, MC10BASIC, sizeof(MC10BASIC));
            break;

        case 3:
            mcx_copy_u64(Memory + 0xc000, MCX128_RAM + bank_offset + 0xc000, 0x3F00);
            mcx_copy_u64(Memory + 0xff00, MCX128_RAM + 0xff00, 0x0100);
            break;
    }
}

/*
 * MCX-128 Memory Map looks as follows:
 * -------------------------------------------------
 * 0000 - 0003 : 6803 Ports
 * 0004 - 0007 : Expansion RAM
 * 0008 - 000E : 6803 Status / Control
 * 000F        : Expansion RAM
 * 0010 - 0013 : 6803 UART
 * 0014        : 6803 RAM Control Reg
 * 0015 - 001F : Unused
 * 0020 - 007F : Expansion RAM
 * 0080 - 00FF : On-chip CPU RAM / Expansion RAM
 * 0100 - 3FFF : Expansion RAM
 * 4000 - 4FFF : Built-In RAM / Expansion RAM
 * 5000 - BEFF : Expansion RAM
 * BF00        : RAM Bank Control Reg
 * BF01        : ROM Map Control Reg
 * BF80 - BFFF : Keyboard / VDG / Sound
 * C000 - DFFF : EPROM or Expansion RAM
 * E000 - FFFF : Built-in ROM, EPROM or Expansion RAM
 *
 * MCX-128 RAM windows copied by this handler:
 * -------------------------------------------------
 * Address range     Mapping                                      Copy size
 * $0020-$007F       P0 RAM                                       hole fills (MAME and vmc10-linux differ here)
 * $0100-$3FFF       P0 RAM (CPU registers/on-chip RAM are below) 0x3F00
 * $4000-$4FFF       Internal RAM when P1=0 (4K mode)
 * $4000-$5FFF       Internal RAM when P1=0 (8K mode)
 * $5000/$6000-BEFF  P1 RAM when P1=0, after internal RAM         variable
 * $4000-$BEFF       P1 RAM when P1=1                             0x7F00
 * $C000-$FEFF       P0 RAM backing; reads depend on ROM mode     0x3F00
 * $FF00-$FFFF       P0 bank 0 backing; reads depend on ROM mode  0x0100
 * $BF00-$BFFF       I/O, not banked RAM                          -
 *
 * P0 and P1 independently select A16 in their respective windows.
 * The backing store has 64K strides, but these mapped windows are smaller.\
 *
 * We purposely move chunks of memory in and out of the main Memory[] which is
 * not very efficient - we could just set a pointer and use the pointer when
 * reading RAM or we could let the RAM read routine sort out if we are an MCX-128
 * and figure out where to pull the byte from... but all that takes time away
 * from the emulation and the decision was made to not harm performance for the
 * multitude of games for the odd game or two that uses the MCX-128 banking.
 */
__attribute__((noinline)) void mcx128_io_write(int address, int data)
{
    Memory[address] = data; // These ports can be read back

    switch (address & 1)
    {
        case 0x00:  // RAM Banking
            if (mcx128_ram_bank0 != (data & 1))
            {
                uint8_t  new_bank = (uint8_t)(data & 1);
                uint32_t old_off  = mcx128_ram_bank0 * 0x10000;
                uint32_t new_off  = new_bank * 0x10000;

                // $04-$07 and $0F are banked RAM on the MCX-128 (not 8-byte aligned, so byte copies)
                for (int a = 0x04; a <= 0x07; a++)
                {
                    MCX128_RAM[old_off + a] = Memory[a];
                    Memory[a] = MCX128_RAM[new_off + a];
                }
                MCX128_RAM[old_off + 0x0F] = Memory[0x0F];
                Memory[0x0F] = MCX128_RAM[new_off + 0x0F];

                // $20-$7F is banked RAM (but $80-$FF is the shared on-chip RAM and is never banked)
                mcx_copy_u64(MCX128_RAM + old_off + 0x0020, Memory + 0x0020, 0x60);
                mcx_copy_u64(Memory + 0x0020, MCX128_RAM + new_off + 0x0020, 0x60);

                // $0100-$3FFF is banked RAM
                mcx_copy_u64(MCX128_RAM + old_off + 0x0100, Memory + 0x0100, 0x3F00);
                mcx_copy_u64(Memory + 0x0100, MCX128_RAM + new_off + 0x0100, 0x3F00);

                mcx128_ram_bank0 = new_bank;
                if (mcx128_rom_bank != 0) mcx128_sync_memory_map();
            }

            if (mcx128_ram_bank1 != ((data & 2) >> 1))
            {
                uint8_t new_bank = (uint8_t)((data & 2) >> 1);
                uint32_t old_offset = mcx128_ram_bank1 * 0x10000;
                uint32_t new_offset = new_bank * 0x10000;
                uint32_t internal_ram_size = (myConfig.videoMemory == VIDEO_8K) ? MCX128_SHADOW_RAM_SIZE : MCX128_SHADOW_RAM_SIZE / 2;
                uint32_t external_ram_start = 0x4000 + internal_ram_size;
                uint32_t external_ram_size = 0xBF00 - external_ram_start;

                if (mcx128_ram_bank1)
                {
                    mcx_copy_u64(MCX128_RAM + old_offset + 0x4000, Memory + 0x4000, 0x7F00);
                }
                else
                {
                    mcx_copy_u64(MCX128_RAM + old_offset + external_ram_start, Memory + external_ram_start, external_ram_size);
                    mcx_copy_u64(MCX128_SHADOW_RAM, Memory + 0x4000, internal_ram_size);
                }

                if (new_bank)
                {
                    mcx_copy_u64(Memory + 0x4000, MCX128_RAM + new_offset + 0x4000, 0x7F00);
                }
                else
                {
                    mcx_copy_u64(Memory + 0x4000, MCX128_SHADOW_RAM, internal_ram_size);
                    mcx_copy_u64(Memory + external_ram_start, MCX128_RAM + new_offset + external_ram_start, external_ram_size);
                }

                mcx128_ram_bank1 = new_bank;
            }
            break;

        case 0x01:  // ROM Banking
        {
            uint8_t new_rom_bank = (uint8_t)(data & 3);

            if (mcx128_rom_bank != new_rom_bank)
            {
                mcx128_rom_bank = new_rom_bank;
                mcx128_sync_memory_map();
            }
            break;
        }
    }
}

uint8_t io_read(int address)
{
    if (myConfig.machine == MACHINE_MCX128)
    {
        // 0xBF00 - RAM banking readback
        // 0xBF01 - ROM banking readback
        if ((address & 0xFF) <= 0x01)
        {
            return (address & 1) ? mcx128_rom_bank : (uint8_t)(mcx128_ram_bank0 | (mcx128_ram_bank1 << 1));
        }
    }

    return read_kbd_hi();
}

// -------------------------------------------------------------------------------------------
// In theory the MC-10 responds to all unmapped addresses between 0x8000 and 0xBFFF but the
// convention is for programmers to only use 0xBFFF to allow for future IO mapping (such as
// can be found in the MCX handling which utilizes two registers for RAM/ROM banking.
// -------------------------------------------------------------------------------------------
ITCM_CODE void io_write(int address, int data)
{
    // The MCX-128 bank and ROM-map registers occupy the lower half of this I/O range.
    if (myConfig.machine == MACHINE_MCX128)
    {
        // ---------------------------------------------
        // Is this a write to the I/O space of the MCX.
        // There are two registers in play here:
        // 0xBF00 - RAM banking
        // 0xBF01 - ROM banking
        // ---------------------------------------------
        if ((address & 0xFF) <= 0x01)
        {
            mcx128_io_write(address, data);
            return;
        }
    }

    // -------------------------------------------------------
    // Otherwise this is the normal MC-10 VDG/Keyboard port
    // and the high bit indicates the state of the DAC/Beeper.
    // -------------------------------------------------------
    Memory[0xbfff] = (uint8_t) data;    // Save the last IO value for readback

    // ---------------------------------------------------------------------
    // Handle beeper... we allow up to 2 changes per scanline. Good enough
    // as it is exceedingly rare to hit the beeper more than occasionally.
    // ---------------------------------------------------------------------
    // in the io_write path:
    u8 b = data >> 7;
    if (b != beeper_now)
    {
        extern int cycles_this_scanline;
        beeper_now = b;
        if (beeper_cnt < BEEP_MAX) beeper_cyc[beeper_cnt++] = cycles_this_scanline;  // cycles into this scanline
    }
}

// =========================================================
// MC6803 REGISTERS SUMMARY
//
// 00 Direction register associated with I/O port 1
// 01 Direction register associated with I/O port 2
// 02 I/O port 1 (data)
// 03 I/O port 2 (data)
// 04 MCX32-SD flash status
// 05 MCX32-SD flash command
// 06 MCX32-SD bank mapped at 0xC000
// 07 MCX32-SD bank mapped at 0xE000
// 08 Timer status register
// 09 Counter high byte
// OA Counter low byte
// OB Timer out high byte
// OC Timer out low byte
// 0D Timer in high byte
// 0E Timer in low byte
// 10 Serial interface format and rate control register
// 11 Serial interface status register
// 12 Serial receive register
// 13 Serial transmit register
// 14 RAM control register
// 15-1F Reserved (MCX128 and MCX32-SD use some of these)
// =========================================================

ITCM_CODE void cpu_reg_write(int address, int data)
{
    if (address > 0x1F) write_mem_slow(address, data);
    
    Memory[address] = data;


    switch (address)
    {
        case 0x04: // MCX32-SD SD-card controller control
            if (myConfig.machine == MACHINE_MCX32SD) mcx32_sd_control_write((uint8_t)data);
            break;

        case 0x05: // MCX32-SD SD-card controller data
            if (myConfig.machine == MACHINE_MCX32SD) mcx32_sd_data_write((uint8_t)data);
            break;

        case 0x06: // MCX32-SD 8K bank mapped at 0xC000 (0 = None)
            if (myConfig.machine == MACHINE_MCX32SD)
            {
                mcx_sd_bank_c000 = data & 0xF;
                mem_load_rom(0xc000, MCX32SD+(mcx_sd_bank_c000*0x2000), 0x2000);
            }
            else if (myConfig.machine == MACHINE_MCX128) Memory[address] = (uint8_t)data;
            break;

        case 0x07: // MCX32-SD 8K bank mapped at 0xE000 (0 = Internal BASIC)
            if (myConfig.machine == MACHINE_MCX32SD)
            {
                mcx_sd_bank_e000 = data & 0xF;
                if (mcx_sd_bank_e000==0) mem_load_rom(0xe000, MC10BASIC, sizeof(MC10BASIC)); // ROM normally runs here
                else mem_load_rom(0xe000, MCX32SD+(mcx_sd_bank_e000*0x2000), 0x2000);
            }
            break;

        case 0x08:  // Timer Control (only bits 0-4 writeable)
            Memory[address] &= ~0x1F;
            Memory[address] |= data & 0x1F;
            break;

        case 0x09:  // Counter High Byte
            cpu.counter = 0xfff8; // Any write to the high-byte sets this as the counter
            break;

        case 0x0A:  // Counter Low Byte
            break;  // The counter is read-only except for the specific write to the high byte directly above

        case 0x0B:  // Compare High Byte
            if (tcsr_armed & TCSR_OCF)   // Only clears OCF if TCSR was read while OCF was set
            {
                Memory[0x08] &= ~TCSR_OCF;
                tcsr_armed   &= ~TCSR_OCF;
            }
            cpu.compare &= 0x00FF;
            cpu.compare |= (uint16_t)data << 8;
            break;

        case 0x0C:  // Compare Low Byte
            if (tcsr_armed & TCSR_OCF)   // Only clears OCF if TCSR was read while OCF was set
            {
                Memory[0x08] &= ~TCSR_OCF;
                tcsr_armed   &= ~TCSR_OCF;
            }
            cpu.compare &= 0xFF00;
            cpu.compare |= data;
            break;
            
        case 0x0F: // Not yet fully emulated
            mcx_control_status = data;
            break;

        case 0x14:  // MCX-128 RAM Control Register
            // Direct Page RAM map not yet modeled... nothing known uses it...
            break;

        case 0x1E:  // MCX32-SD disable remap of $4200 area
            mcx32_sd_set_remap(0);
            break;

        case 0x1F:  // MCX32-SD enable remap of $4200 area
            mcx32_sd_set_remap(1);
            break;
    }
}

// --------------------------------------------------------------------------
// The main things this needs to handle is the keyboard Shift/Control/Break
// reading plus the Cassette input bit and the Timer/Counter read-back.
// --------------------------------------------------------------------------
ITCM_CODE uint8_t cpu_reg_read(int address)
{
    if (address > 0x1f) return read_mem_slow(address); // Possibly floating bus

    switch (address)
    {
        case 0x03: // Keyboard Low and Cassette Input
            return read_kbd_lo() & tape_read();
            break;

        case 0x04: // MCX32-SD SD-card status
            if (myConfig.machine == MACHINE_MCX32SD) return mcx32_sd_status();
            return Memory[address];

        case 0x05: // MCX32-SD SD-card controller data
            if (myConfig.machine == MACHINE_MCX32SD) return mcx32_sd_data_read();
            return Memory[address];
            break;

        case 0x06: // MCX-128 $C000 bank
            if (myConfig.machine == MACHINE_MCX32SD) return mcx_sd_bank_c000;
            return Memory[address];
            break;

        case 0x07: // MCX-128 $E000 bank
            if (myConfig.machine == MACHINE_MCX32SD) return mcx_sd_bank_e000;
            return Memory[address];
            break;

        case 0x08:  // Timer Control/Status - reading it "arms" the flags that are currently set
            tcsr_armed = Memory[0x08] & (TCSR_OCF | TCSR_TOF);
            return Memory[0x08];
            break;

        case 0x09:  // Counter high byte
            if (tcsr_armed & TCSR_TOF)   // Only clears TOF if TCSR was read while TOF was set
            {
                Memory[0x08] &= ~TCSR_TOF;
                tcsr_armed   &= ~TCSR_TOF;
            }
            counter_read_latch = (cpu.counter & 0xFF);
            return (cpu.counter >> 8) & 0xFF;
            break;

        case 0x0A:  // Counter low byte (latched)
            return counter_read_latch;
            break;

        default:
            return Memory[address];
    }
}

/*------------------------------------------------
 * mem_load_rom()
 *
 *  Load a ROM buffer into main Memory[]
 *
 *  param:  Memory address start, source data buffer and
 *          number of data elements to load. 32-bit copy.
 */
ITCM_CODE void mem_load_rom(int addr_start, const uint8_t *buffer, int length)
{
    u32 *dest = (u32 *)(Memory+addr_start);
    const u32 *src = (u32 *)buffer;

    for (int i = 0; i < length>>2; i++)
    {
        dest[i] = src[i];
    }
}
