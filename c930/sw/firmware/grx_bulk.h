// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Gridworkz
// -----------------------------------------------------------------------------
// grx_bulk.h - the shared half of the firmware's bulk DDR access (G3), its
// device descriptor, and its completion page (G4).
//
// This header is included by the firmware (free-standing C, RV64) and by the
// host-side protocol test, so everything in it is plain integer arithmetic:
// no libc, no allocation, no MMIO.
//
// The wire protocol is specified in doc/G3_bulk_ddr_upload.md; the completion
// contract in doc/G4_completion_contract.md.  The constants here are the
// normative copies -- the spec quotes them.
// -----------------------------------------------------------------------------

#ifndef GRX_BULK_H
#define GRX_BULK_H

#include <stdint.h>

// Version of the host protocol.  1 was 'E'/'P'/'V'/'G'/'Q'; 2 adds 'U'/'D'
// and the descriptor and completion pages.
#define GRX_BULK_PROTO_VERSION 2u

// ---- Fixed DDR pages -------------------------------------------------------
// Both pages sit above the firmware's A/B/C buffers and in the window that the
// bulk commands can read, so a host reaches them with 'D' and no separate
// command.
#define GRX_DESC_ADDR    0x9C00u    // device descriptor, read-only to 'U'
#define GRX_DESC_WORDS   20u
#define GRX_DESC_MAGIC   0x47524431u   // "GRD1"
#define GRX_DESC_VERSION 1u

#define GRX_COMP_ADDR    0x9E00u    // completion page, read-only to 'U'
#define GRX_COMP_WORDS   10u
#define GRX_COMP_MAGIC   0x47524331u   // "GRC1"
#define GRX_COMP_VERSION 1u

// Descriptor flag bits (word 13).
#define GRX_DESC_FLAG_IRQ        0x1u  // completion is serviced from an IRQ
#define GRX_DESC_FLAG_COMP_PAGE  0x2u  // the completion page is maintained
#define GRX_DESC_FLAG_TILE_LIMITS 0x4u // words 3..5 are the real tile limits

// Completion page word indices.
#define GRX_COMP_W_MAGIC   0u
#define GRX_COMP_W_VERSION 1u
#define GRX_COMP_W_SEQ     2u   // written by the IRQ handler
#define GRX_COMP_W_STATUS  3u   // STATUS snapshot, written by the IRQ handler
#define GRX_COMP_W_OPS     4u
#define GRX_COMP_W_CYCLE   5u
#define GRX_COMP_W_STALL   6u
#define GRX_COMP_W_QUEUE   7u
#define GRX_COMP_W_IRQ     8u   // completions serviced
#define GRX_COMP_W_SPUR    9u   // claims of a source other than NPU0

// Descriptor word indices.
#define GRX_DESC_W_MAGIC     0u
#define GRX_DESC_W_VERSION   1u
#define GRX_DESC_W_PROTO     2u
#define GRX_DESC_W_MAX_M     3u
#define GRX_DESC_W_MAX_N     4u
#define GRX_DESC_W_MAX_K     5u
#define GRX_DESC_W_QUEUE     6u
#define GRX_DESC_W_DDR       7u
#define GRX_DESC_W_CHUNK     8u
#define GRX_DESC_W_START     9u
#define GRX_DESC_W_END      10u
#define GRX_DESC_W_COMP     11u
#define GRX_DESC_W_COMPVER  12u
#define GRX_DESC_W_FLAGS    13u
#define GRX_DESC_W_A        14u
#define GRX_DESC_W_B        15u
#define GRX_DESC_W_C        16u

// ---- Bulk window -----------------------------------------------------------
// Writes are refused below 0x8000 (firmware, stack) and above 0xF000 (end of
// the 64 KB DDR model).  Descriptor and completion page are read-only.
#define GRX_BULK_START  0x8000u
#define GRX_BULK_END    0xF000u
#define GRX_BULK_RO_LO  GRX_DESC_ADDR
#define GRX_BULK_RO_HI  0xA000u   // covers both fixed pages and their padding

// One command moves at most this many bytes, so the firmware can stage a
// payload and write nothing unless its CRC matches.
#define GRX_BULK_CHUNK  256u

// Error codes carried after "ERR_BULK" and in front of the 'E' terminator.
#define GRX_BULK_OK         0u
#define GRX_BULK_ERR_RANGE  1u
#define GRX_BULK_ERR_CRC    2u
#define GRX_BULK_ERR_CHUNK  3u

// ---- CRC-16/CCITT-FALSE ----------------------------------------------------
// init 0xFFFF, polynomial 0x1021, no reflection, no final xor.  Check value:
// "123456789" -> 0x29B1.
#define GRX_CRC16_INIT 0xFFFFu

static inline uint16_t grx_crc16_update(uint16_t crc, uint8_t byte)
{
    crc ^= (uint16_t)((uint16_t)byte << 8);
    for (int i = 0; i < 8; i++)
        crc = (crc & 0x8000u) ? (uint16_t)((crc << 1) ^ 0x1021u)
                              : (uint16_t)(crc << 1);
    return crc;
}

static inline uint16_t grx_crc16(const uint8_t *p, uint32_t len)
{
    uint16_t crc = GRX_CRC16_INIT;
    for (uint32_t i = 0; i < len; i++)
        crc = grx_crc16_update(crc, p[i]);
    return crc;
}

// CRC over the frame header a command carries (address then length, both
// little-endian) followed by its payload.  Both 'U' and 'D' use this, so the
// same bytes produce the same CRC in either direction.
static inline uint16_t grx_crc16_frame(uint32_t addr, uint32_t len,
                                       const uint8_t *payload)
{
    uint16_t crc = GRX_CRC16_INIT;
    for (int i = 0; i < 4; i++) crc = grx_crc16_update(crc, (uint8_t)(addr >> (8 * i)));
    for (int i = 0; i < 4; i++) crc = grx_crc16_update(crc, (uint8_t)(len  >> (8 * i)));
    for (uint32_t i = 0; i < len; i++) crc = grx_crc16_update(crc, payload[i]);
    return crc;
}

// ---- Window rules ----------------------------------------------------------
// Readable: any non-empty chunk inside the window, including both fixed pages.
static inline int grx_bulk_readable(uint32_t addr, uint32_t len)
{
    if (len == 0u || len > GRX_BULK_CHUNK) return 0;
    if (addr < GRX_BULK_START) return 0;
    if (addr >= GRX_BULK_END) return 0;
    if (len > GRX_BULK_END - addr) return 0;   // addr < END, so no wrap
    return 1;
}

// Writable: readable, and does not touch either read-only page.
static inline int grx_bulk_writable(uint32_t addr, uint32_t len)
{
    if (!grx_bulk_readable(addr, len)) return 0;
    if (addr < GRX_BULK_RO_HI && addr + len > GRX_BULK_RO_LO) return 0;
    return 1;
}

#endif // GRX_BULK_H
