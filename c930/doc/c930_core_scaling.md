# Scaling the c930 core count: what actually stops it

**Question.** Production datacenter server sockets ship somewhere between 8 and
64 cores. The c930 has 4. What would it take to go to 32 or 64, and what would
it buy?

**Short answer.** The core count is not what is holding the c930 back from
being a server part, and raising it first would make the SoC slower rather than
faster. Four things in the uncore are sized for 4 cores, and one of them — the
L1/L2 coherence protocol — is not a parameter but a design decision whose cost
grows linearly with core count. This document names each ceiling with the line
of RTL that sets it, gives the one measurement worth taking before deciding
anything, and orders the work.

This is analysis, not a plan of record. Nothing here is built.

---

## 1. What the SoC is today

Four RV64IMAC cores and two NPUs, behind a 4-master × 4-slave shared AXI4
crossbar. The important part is how ten bus masters reach four ports:

| Crossbar port | Masters behind it | Arbiter |
|---|---|---|
| M0 | CPU0 I-cache | none — dedicated |
| M1 | CPU0 D-cache | none — dedicated |
| M2 | NPU0 DMA, NPU1 DMA, CPU3 I-cache, CPU3 D-cache | `c930_axi_dma_arb` 4:1 |
| M3 | CPU1 I-cache, CPU1 D-cache, CPU2 I-cache, CPU2 D-cache | `c930_axi_dma_arb` 4:1 |

Two facts follow, and both matter more than they look.

**CPU0 is privileged.** It owns two crossbar ports outright; CPU1–3 share one
port between four cache masters, and CPU3 shares its port with both NPU DMA
engines. The cores are not symmetric, so any multi-core measurement taken today
will show CPU0 faster than the rest for reasons that have nothing to do with
the software.

**The last doubling was paid for by oversubscription, not by growing the
fabric.** `c930_axi_dma_arb`'s own header records it: *"Originally a 2-input NPU
DMA merge; widened to 4 inputs so the shared crossbar ports can also carry
CPU2/CPU3 cache traffic."* Going 2 → 4 cores did not add fabric; it packed more
masters onto what was there. That trick is now spent — the arbiters are full at
4:1 and there are no spare crossbar ports.

The coherence point is `c930_l2.sv`: a shared 64 KB 4-way L2 with a directory,
MSI-lite, sitting between the crossbar's DDR slave and the DDR. It is a real
protocol and it is correct. It is also unambiguously a small-core-count design.

---

## 2. The four ceilings

### 2.1 Fabric — 10 masters, 4 ports, one transaction at a time

`c930_axi_dma_arb` is explicit: *"Only one transaction is active at a time; the
others wait."* Round-robin keeps it fair, not fast. Behind M3, four cache
masters serialize; behind M2, four masters including both NPUs serialize.

The crossbar itself is a shared bus with round-robin per channel and a grant
held until the transaction completes. The grx930 team's own notes already flag
it: *"the AXI crossbar uses round-robin arbitration with combinational decode —
timing may need attention at higher clock frequencies."*

A shared bus does not extend to 32 masters at any clock rate. This is a NoC or
a hierarchical fabric, and it is a rewrite rather than a widening.

### 2.2 Directory capacity — 16 source IDs, and 10 are spent

```systemverilog
parameter int NUM_SRC    = 16,      // SOURCE_ID space
parameter int INV_PORTS  = 8,       // L1 caches (I0,D0,I1,D1,I2,D2,I3,D3)
```

The sharer vector is `NUM_SRC` bits wide per line per way per set. The ID map
lives in `c930_axi_dma_arb`'s parameter comment:

```
2'b01 -> 4..7   = CPU1-I/D, CPU2-I/D   (arb1)
2'b10 -> 8..11  = NPU0, NPU1, CPU3-I/D (dma arb)
```

plus CPU0's two caches in the 0..3 range. That is ten of sixteen IDs used, and
**two of them are NPUs rather than cores** — so the free space is about six IDs,
which is three more cores, not four. Seven cores is the ceiling before the
directory itself has to grow, and getting there still needs a third arbiter and
a crossbar port that does not exist.

(An earlier off-the-cuff estimate in conversation said "room for 8 cores." That
was wrong: it forgot the NPUs consume source IDs.)

Widening `NUM_SRC` is easy to type and not free to build. The sharer vector is
per line per way per set: at `NUM_SRC = 64` that is 64 × 4 × 512 = 128 Kb of
directory bits attached to a 64 KB data array. The directory starts to rival the
cache.

### 2.3 The protocol — this is the real blocker

Three properties of `c930_l2.sv`, each stated in its own header, combine into a
ceiling that does not move when you add cores:

- **L1s are write-through, no-allocate.** *"Every L1 line is a clean copy of an
  L2 line"*, and this is exactly what buys the simplification to MSI with no
  Modified state. It also means **every store from every core crosses the
  fabric**. The L1 absorbs no write traffic at all.
- **Every write broadcast-invalidates all sharers and waits for acks.**
  *"Before the write becomes visible, every L1 sharer of the line is invalidated
  (asserted on the per-L1 invalidation ports until acked)."* That is O(N) work
  and O(N) latency per store, in N cores.
- **The write path serializes one transaction at a time.** The header depends on
  this for correctness, not just simplicity: the write-log race fix works
  *"because the write path serializes one transaction at a time, so at most one
  log entry is in flight."*

Put together: **the SoC's aggregate store throughput is a fixed number of stores
per second, set by one serialized write path plus an invalidation round trip,
and it does not improve when cores are added.** Thirty-two cores would queue
behind the same path that four cores queue behind. The scaling is not sublinear;
past the saturation point it is flat, and the per-core rate is 1/N.

The L1 data cache confirms the shape from the other side:
`riscv_core_dcache_controller.sv` is direct-mapped, `INDEX_WIDTH = 7` over 32-byte
lines — 4 KB per core, write-through. At 32 cores that is 128 KB of L1D in front
of a 64 KB L2, an inverted hierarchy, with none of it absorbing stores.

### 2.4 Boot, interrupts, memory

Smaller, but each is a literal 4:

- `c930_mmio_bridge.sv` takes `input logic [1:0] i_hart_id` and decodes exactly
  three release registers, `CORE1/2/3_RELEASE` at `0x4000_0FF4/8/C`. Secondary
  cores are started by writing an entry address to a magic MMIO location. That
  is a bring-up mechanism, not a boot architecture; 32 harts want ACLINT.
- The APLIC is a 3-source interrupt controller. Server-class needs the full AIA
  — APLIC plus IMSIC with per-hart interrupt files.
- DDR is `0x0000_0000`–`0x0000_FFFF`. **The entire system has 64 KB of memory.**
  Whatever else is true, 32 cores against 64 KB is not a server.

---

## 3. Why the order is inverted

The instinct is to raise the core count and then fix what breaks. Here that
produces a measurement nobody can interpret, because the first thing to break is
the store path, and it breaks into a flat line rather than an error.

The honest order:

| # | Step | Nature | Why it comes here |
|---|---|---|---|
| 1 | Writeback L1s + MESI/MOESI | Protocol rewrite | Removes the store-crosses-the-fabric property. Everything else is bounded by this. |
| 2 | Fabric: NoC or hierarchical crossbar | Rewrite | 10-into-4 has no more slack; also unblocks the CXL/GRXIConnect work already designed. |
| 3 | ACLINT + AIA, parameterised hart count | New IP, mechanical | Cheap once 1 and 2 exist; pointless before. |
| 4 | Real memory controller | New IP | 64 KB is the binding constraint on any workload claim. |
| 5 | Core count | Synthesis parameter | This is the goal: that raising it is a config change, not a project. |

Step 1 is the expensive one and it is expensive in a specific way: the current
write-log race fix is correct *because* writes serialize. Introducing dirty data
and concurrent writes invalidates that reasoning, and the replacement is a
genuinely harder protocol to get right. Budget for verification, not for RTL.

---

## 4. The measurement to take first

Before any of that, one experiment settles how much of this is real.

**Store throughput versus core count, at 1, 2 and 4 cores.** A microbenchmark
that does nothing but store to private, non-shared lines, run on 1, 2 and 4
cores, reporting aggregate stores per cycle. The infrastructure exists —
`sw/gen_quadcore_test.py` and `tb/tb_quad_isolated.sv`.

Two predictions worth falsifying:

- Aggregate store rate is roughly flat from 2 cores upward, because the
  serialized write path saturates.
- CPU0 outperforms CPU1–3 measurably on the same code, because it owns two
  dedicated crossbar ports while they share one 4:1 arbiter.

If the first prediction is wrong, the write path has more headroom than its
description suggests and the ordering above should be revisited. If it is right,
the curve is the argument for step 1, and it costs a day rather than a quarter
to produce.

Run it with `BYPASS_L2` both ways: the L2 has a debug bypass, so the same
benchmark separates "the L2 protocol is the limit" from "the crossbar is the
limit."

---

## 5. The fork this exposes

There are two coherent futures and they want different work.

**A server host for the G100.** Then the coherence rework is on the critical
path, and so is the fabric, and 8–16 cores is the realistic near-term target
rather than 32. This is also the same rework that the GRXIConnect and GRX_GCPU
documents are already circling from the interconnect side — coherent access
between the CPU and the GPU needs a coherence protocol worth extending off-die.

**An accelerator slice.** Then core count is close to irrelevant. Per GEMM the
CPU writes seven CSRs and polls a status bit, against 71,168 cycles of NPU work
measured at M=64, N=8, K=256. One core saturates several NPUs. The performance
lever is the array: it currently retires one useful MAC per PE per 18-cycle
`S_RUN`, about 5.6% utilisation, and streaming rows through the pipeline is
worth roughly 14× for no additional PEs. That is a fraction of the work of the
coherence rework and a much larger number.

Both are legitimate. The point is that the coherence rework is the fork itself:
squarely on the critical path for one, entirely off it for the other. Deciding
it explicitly is cheaper than discovering it through a core-count experiment
that flattens.

---

## 6. What this does not answer

- **Current FPGA utilisation for the 4-core, 2-NPU configuration is not
  recorded anywhere reachable.** The 78,750/134,600 LUT figure in circulation
  predates this SoC; the ECP5 note in the Makefile puts the real netlist near
  424K LUTs, far over that fabric, and the `synth-fit` target shrinks the caches
  (`INDEX_WIDTH` 7→4) to get a P&R estimate at all. Someone should record a
  current Nexys Video number before any core-count discussion, because it may
  already be the binding constraint.
- **No store latency is measured here**, so the saturation point is argued from
  structure rather than from cycles. §4 is how to fix that.
- **Nothing about the ASIC.** Everything above is about what the RTL says. The
  question of whether a 32-core RISC-V server part is worth building at all is a
  product question this document does not touch.
