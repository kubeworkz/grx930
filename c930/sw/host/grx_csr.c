// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Gridworkz
// -----------------------------------------------------------------------------
// grx_csr.c -- decode what the device says about itself.
//
// Two different things arrive here, and they must not be conflated:
//
//   * the four PTA words (PTA_ID/CAPS0/CAPS1/CAPS2), which describe the
//     tile: its geometry, its impairments, whether a calibration engine or
//     the activation stage is built;
//   * the G3 descriptor page at 0x9C00, which describes the SoC instantiation:
//     MAX_M/N/K buffer sizes, the command-queue depth, the bulk chunk and
//     the DDR window.
//
// The descriptor is read over 'D' because a host cannot read MAX_M/N/K from
// the CSR map: PTA_CAPS0 reports the array's rows and columns, not the
// SoC's buffer sizes (doc/G3_bulk_ddr_upload.md).
//
// The constants are not restated: grx_bulk.h is the normative shared copy
// the firmware compiles, and c930_npu_driver.h is the register map.
// -----------------------------------------------------------------------------

#include "grx_npu.h"

#include "c930_npu_driver.h"   // -I c930/sw
#include "grx_bulk.h"          // -I c930/sw/firmware

#include <string.h>

// ---- PTA identity and caps -------------------------------------------------

grx_status grx_caps_decode(uint32_t id, uint32_t c0, uint32_t c1,
                           uint32_t c2, grx_npu_caps *c)
{
    if (!c)
        return GRX_E_ARG;

    memset(c, 0, sizeof *c);
    c->id = id;

    if (!PTA_ID_IS_PTA(id))
        return GRX_E_PROTO;
    if (PTA_ID_VERSION(id) != 1u)
        return GRX_E_PROTO;

    c->rows    = PTA_CAPS0_ROWS(c0);
    c->cols    = PTA_CAPS0_COLS(c0);
    c->din_w   = PTA_CAPS0_DIN_W(c0);
    c->acc_w   = PTA_CAPS0_ACC_W(c0);

    c->built   = PTA_CAPS1_BUILT(c1);
    c->banks   = PTA_CAPS1_BANKS(c1);
    c->abits   = PTA_CAPS1_ABITS(c1);
    c->wbits   = PTA_CAPS1_WBITS(c1);
    c->adcbits = PTA_CAPS1_ADCBITS(c1);

    c->shot_mhz = PTA_CAPS2_SHOT_MHZ(c2);
    c->has_cal  = (c2 & PTA_CAPS2_HAS_CAL) ? 1 : 0;
    c->has_act  = (c2 & PTA_CAPS2_HAS_ACT) ? 1 : 0;
    c->tile     = PTA_CAPS2_TILE(c2);
    c->emulated = (c2 & PTA_CAPS2_EMULATED) ? 1 : 0;

    // A geometry of zero is a register file that predates the block, which
    // the header says to treat as unknown rather than as "no tile".
    if (c->rows == 0u || c->cols == 0u)
        return GRX_E_PROTO;

    return GRX_OK;
}

// ---- Device descriptor -----------------------------------------------------

grx_status grx_desc_decode(const uint32_t *w, grx_npu_desc *d)
{
    if (!w || !d)
        return GRX_E_ARG;

    memset(d, 0, sizeof *d);
    memcpy(d->words, w, GRX_DESC_WORDS * sizeof *w);

    if (d->words[GRX_DESC_W_MAGIC] != GRX_DESC_MAGIC)
        return GRX_E_PROTO;
    if (d->words[GRX_DESC_W_VERSION] != GRX_DESC_VERSION)
        return GRX_E_PROTO;
    if (d->words[GRX_DESC_W_PROTO] != GRX_BULK_PROTO_VERSION)
        return GRX_E_PROTO;

    d->version      = d->words[GRX_DESC_W_VERSION];
    d->proto        = d->words[GRX_DESC_W_PROTO];
    d->max_m        = d->words[GRX_DESC_W_MAX_M];
    d->max_n        = d->words[GRX_DESC_W_MAX_N];
    d->max_k        = d->words[GRX_DESC_W_MAX_K];
    d->queue_depth  = d->words[GRX_DESC_W_QUEUE];
    d->ddr_window   = d->words[GRX_DESC_W_DDR];
    d->chunk        = d->words[GRX_DESC_W_CHUNK];
    d->bulk_start   = d->words[GRX_DESC_W_START];
    d->bulk_end     = d->words[GRX_DESC_W_END];
    d->comp_page    = d->words[GRX_DESC_W_COMP];
    d->comp_version = d->words[GRX_DESC_W_COMPVER];
    d->flags        = d->words[GRX_DESC_W_FLAGS];
    d->a_base       = d->words[GRX_DESC_W_A];
    d->b_base       = d->words[GRX_DESC_W_B];
    d->c_base       = d->words[GRX_DESC_W_C];

    // The descriptor has to be self-consistent before anything trusts it.
    if (d->max_m == 0u || d->max_n == 0u || d->max_k == 0u)
        return GRX_E_PROTO;
    if (d->queue_depth == 0u || d->queue_depth > 64u)
        return GRX_E_PROTO;
    if (d->chunk == 0u || d->chunk > GRX_BULK_CHUNK)
        return GRX_E_PROTO;
    if (d->ddr_window != GRX_NPU_DDR_WINDOW)
        return GRX_E_PROTO;
    if (d->bulk_start < GRX_BULK_START || d->bulk_end > GRX_BULK_END ||
        d->bulk_start >= d->bulk_end)
        return GRX_E_PROTO;
    if (d->comp_page < d->bulk_start || d->comp_page >= d->bulk_end)
        return GRX_E_PROTO;
    if (d->comp_page + GRX_COMP_WORDS * 4u > d->bulk_end)
        return GRX_E_PROTO;

    return GRX_OK;
}

// ---- Status names ---------------------------------------------------------

const char *grx_status_name(grx_status st)
{
    switch (st) {
        case GRX_OK:            return "ok";
        case GRX_E_ARG:         return "invalid argument";
        case GRX_E_ABSENT:      return "device absent";
        case GRX_E_TIMEOUT:     return "timeout";
        case GRX_E_BUS:         return "bus error";
        case GRX_E_PROTO:       return "protocol mismatch";
        case GRX_E_RANGE:       return "out of range";
        case GRX_E_CRC:         return "bulk CRC mismatch";
        case GRX_E_CHUNK:       return "bulk chunk too large";
        case GRX_E_FULL:        return "queue full";
        case GRX_E_DEVICE:      return "device refused the command";
        case GRX_E_UNSUPPORTED: return "unsupported by this carrier";
        case GRX_E_NOMEM:       return "out of memory";
    }
    return "unknown";
}
