// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Gridworkz
// -----------------------------------------------------------------------------
// grx_dpi.c -- the transport over sim/npu_dpi_shim.c.
//
// The shim is register-model accurate and has a flat 64 KB DDR array, so the
// register window and the bulk path both reach it directly.  Byte writes are
// expressed through the shim's 4-byte write strobe, because that is the only
// DDR write the model has -- exactly as the RTL's DMA writes it.
// -----------------------------------------------------------------------------

#include "grx_dpi.h"
#include "npu_dpi_shim.h"   // -I c930/sim

typedef struct {
    grx_transport base;
} grx_dpi;

static grx_dpi s_dpi;

static grx_status dpi_open(grx_transport *t, const char *path)
{
    (void)t;
    (void)path;
    npu_dpi_init();
    return GRX_OK;
}

static void dpi_close(grx_transport *t)
{
    (void)t;
}

static grx_status dpi_read32(grx_transport *t, uint32_t addr, uint32_t *out)
{
    (void)t;
    if (!out)
        return GRX_E_ARG;
    *out = npu_dpi_csr_read(addr);
    return GRX_OK;
}

static grx_status dpi_write32(grx_transport *t, uint32_t addr, uint32_t val)
{
    (void)t;
    npu_dpi_csr_write(addr, val);
    return GRX_OK;
}

static grx_status dpi_upload(grx_transport *t, uint32_t addr,
                             const void *buf, uint32_t len)
{
    const uint8_t *p = (const uint8_t *)buf;
    uint32_t i;

    (void)t;
    if (!p || len == 0u || len > GRX_NPU_DDR_WINDOW)
        return GRX_E_ARG;

    for (i = 0; i < len; i++) {
        uint32_t byte_addr = addr + i;
        uint32_t word = byte_addr & ~3u;
        uint32_t lane = (byte_addr & 3u) * 8u;

        if (byte_addr >= GRX_NPU_DDR_WINDOW)
            return GRX_E_RANGE;

        npu_dpi_mem_write(word, (uint32_t)p[i] << lane, 1u << (byte_addr & 3u));
    }
    return GRX_OK;
}

static grx_status dpi_download(grx_transport *t, uint32_t addr,
                               void *buf, uint32_t len)
{
    uint8_t *p = (uint8_t *)buf;
    uint32_t i;

    (void)t;
    if (!p || len == 0u || len > GRX_NPU_DDR_WINDOW)
        return GRX_E_ARG;

    for (i = 0; i < len; i++) {
        uint32_t byte_addr = addr + i;

        if (byte_addr >= GRX_NPU_DDR_WINDOW)
            return GRX_E_RANGE;

        p[i] = (uint8_t)npu_dpi_mem_read(byte_addr);
    }
    return GRX_OK;
}

static grx_status dpi_advance(grx_transport *t, uint32_t cycles)
{
    (void)t;
    npu_dpi_run((int)cycles);
    return GRX_OK;
}

grx_transport *grx_dpi_transport(void)
{
    s_dpi.base.name     = "dpi";
    s_dpi.base.open     = dpi_open;
    s_dpi.base.close    = dpi_close;
    s_dpi.base.read32   = dpi_read32;
    s_dpi.base.write32  = dpi_write32;
    s_dpi.base.upload   = dpi_upload;
    s_dpi.base.download = dpi_download;
    s_dpi.base.advance  = dpi_advance;
    s_dpi.base.ctx      = NULL;
    return &s_dpi.base;
}

int grx_dpi_set_tile(int kind)
{
    return npu_dpi_set_tile(kind);
}
