// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Gridworkz
// -----------------------------------------------------------------------------
// grx_dpi.h / grx_dpi.c -- the in-process transport over sim/npu_dpi_shim.c.
//
// This is the carrier the A1 test (and A9 in CI) runs on: a register-accurate
// model of the NPU, with no Verilator and no hardware.  It is NOT the phase
// A2 MMIO/UIO transport and must not be presented as one: it is the test
// model the acceptance suite is defined against.
//
// The model only advances when it is told to, so this transport supplies the
// optional advance hook; grx_npu_drain() calls it while waiting.
// -----------------------------------------------------------------------------

#ifndef GRX_DPI_H
#define GRX_DPI_H

#include "grx_npu.h"

#ifdef __cplusplus
extern "C" {
#endif

// The shared model transport.  open() resets the model (npu_dpi_init), which
// is what a board reset does.  Not thread-safe, and there is deliberately
// only one instance: the shim has global state.
grx_transport *grx_dpi_transport(void);

// Choose the build the model presents (NPU_DPI_TILE_NONE or
// NPU_DPI_TILE_MODEL), before opening.  Returns 0, or -1 if this build of
// the shim has no tile.
int grx_dpi_set_tile(int kind);

#ifdef __cplusplus
}
#endif

#endif // GRX_DPI_H
