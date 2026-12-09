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

#ifndef __MEM_H__
#define __MEM_H__

#include <stdbool.h>
#include <stdint.h>
#include "cpu.h"

#define MEMORY_SIZE            0x10000      // 64K Byte for the full M6803 memory map (RAM + Registers + MICROBASIC)
#define MCX128_RAM_SIZE        0x20000      // 128K of memory for the MCX-128 expansion
#define MCX128_SHADOW_RAM_SIZE 0x2000       // RAM that preserves/shadows the internal MC-10 RAM when the MCX-128 is in use (4K or 8K)
#define MCX128_RAM (Memory_MCX128)          // 128K of RAM for the MCX-128
#define MCX32SD_REMAP_START    0x4200
#define MCX32SD_REMAP_END      0x4400
#define MCX32SD_REMAP_SOURCE   0x0200

extern unsigned int debug[];
extern uint8_t  *Memory_MCX128;

extern uint8_t  Memory[MEMORY_SIZE];                       // 64K RAM for main memory
extern uint8_t  MCX128_SHADOW_RAM[MCX128_SHADOW_RAM_SIZE]; // MC-10 RAM hidden while P1 selects bank 1 for the MCX-128 expansion
extern uint8_t  counter_read_latch;
extern uint8_t  mcx128_ram_bank0;
extern uint8_t  mcx128_ram_bank1;
extern uint8_t  mcx128_rom_bank;
extern uint8_t  mcx_sd_bank_c000;
extern uint8_t  mcx_sd_bank_e000;
extern uint16_t io_start;
extern uint8_t  mcx_remap_enabled;
extern uint8_t  tcsr_armed;
extern uint8_t  mcx_control_status;

#define BEEP_MAX 12   // a toggle needs >= ~5 cycles (STA), so 57 cycles can't exceed this
extern u8 beeper_cyc[BEEP_MAX];
extern u8 beeper_cnt;
extern u8 beeper_start;
extern u8 beeper_now;

// These are for Register at Memory[8]
#define TCSR_OLVL   0x01  // Output Level
#define TCSR_IEDG   0x02  // Input Edge
#define TCSR_ETOI   0x04  // Enable Timer Overflow Interrupt
#define TCSR_EOCI   0x08  // Enable Output Compare Interrupt
#define TCSR_EICI   0x10  // Enable Input Capture Interrupt
#define TCSR_TOF    0x20  // Timer Overflow Flag
#define TCSR_OCF    0x40  // Output Compare Flag
#define TCSR_ICF    0x80  // Input Capture Flag

extern void     mem_init(void);
extern void     mem_load_rom(int addr_start, const uint8_t *buffer, int length);
extern void     cpu_reg_write(int address, int data);
extern uint8_t  cpu_reg_read(int address);
extern uint8_t  read_kbd_lo(void);
extern uint8_t  read_kbd_hi(void);
extern uint8_t  read_mem_slow(int address);
extern void     write_mem_slow(int address, int data);
extern void     io_write(int address, int data);
extern uint8_t  io_read(int address);
extern void     mcx128_sync_memory_map(void);
extern void     mcx32_sd_reset(void);
extern uint8_t  mcx32_sd_status(void);
extern uint8_t  mcx32_sd_data_read(void);
extern void     mcx32_sd_control_write(uint8_t data);
extern void     mcx32_sd_data_write(uint8_t data);
extern uint8_t  mcx32_sd_process(void);
extern bool     mcx32_sd_unpack_installer(const char *filename);
extern void     mcx32_sd_set_remap(uint8_t enabled);

#define LIKELY( x ) __builtin_expect( x, 1 )
#define UNLIKELY( x ) __builtin_expect( x, 0 )


// For when we know it's a PC read and won't be registers...
inline __attribute__((always_inline)) uint8_t mem_read_pc(int address)
{
    if (UNLIKELY(mcx_remap_enabled)) return read_mem_slow(address);
    else return Memory[address];
}

/*------------------------------------------------
 * mem_read()
 *
 *  Read memory address
 *
 *  param:  Memory address
 *  return: Memory content at address
 */
inline __attribute__((always_inline)) uint8_t mem_read(int address)
{
    if (address & 0xFF80)
    {
        if (address >= io_start && address <= 0xbfff) return io_read(address);
        else if (address >= 0x4400) return Memory[address];
        else if (address < 0x100) return Memory[address];
        else return read_mem_slow(address);
    }
    else // Within the first 32 bytes, we're in the CPU register area
    {
        return cpu_reg_read(address);
    }
}


/*------------------------------------------------
 * mem_write()
 *
 *  Write to memory address
 *
 *  param:  Memory address and data to write
 *  return: Nothing
 */
inline __attribute__((always_inline)) void mem_write(int address, int data)
{
    if (address & 0xFF80)
    {
        // ----------------------------------------------------------------------
        // We simply can't fit most of the write work inlined into the CPU ITCM 
        // so we call out to a non-inlined version for that work. We keep the
        // zero page below in fast memory as it's hit often enough...
        // ----------------------------------------------------------------------
         if (address >= 0x4400 && address < io_start)
         {
            Memory[address] = (uint8_t) data;
         }
         else if (address < 0x100)
         {
            Memory[address] = (uint8_t) data;
         }
         else write_mem_slow(address, data);
    }
    else // Zero page handled here... this is registers and internal CPU RAM
    {
        cpu_reg_write(address, data);       // CPU Registers
    }
}

#endif  /* __MEM_H__ */
