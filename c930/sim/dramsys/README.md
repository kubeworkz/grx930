# AXI-to-TLM bridge (DDR5 work branch)

`AxiTlmBridge` connects the GRX930 AXI4 64-bit slave port to the DRAMSys
TLM-2.0 non-blocking target socket. It is a pin-level SystemC test bridge, not
synthesizable RTL. The full SoC Verilator model can drive this bridge through
an external DDR AXI4 master port.

## Current scope

- INCR bursts with 8-byte beats (`SIZE=3`) on the 64-bit AXI bus, from 1 to
  256 beats. The start address can be unaligned to 64 bytes or to the 8-byte
  beat size. Bytes map contiguously from the exact start address, matching
  `c930_ddr` and the NPU DMA.
- Each burst is split into the 64-byte aligned lines it touches. Each line
  maps to one 64-byte DRAMSys TLM transaction.
  - A read fetches every touched line and then streams the AXI R beats from
    the line buffers.
  - A write buffers the whole burst, then sends one 64-byte TLM write for each
    touched line. `WSTRB` becomes the TLM byte enable mask, so bytes outside
    the burst or masked by `WSTRB` keep their previous data. Partial strobes,
    including a partial last beat, are supported.
- Up to 4 outstanding reads and 4 writes. `ARREADY` and `AWREADY` go low when
  the slots are full.
- Write data is accepted after the matching AW. `WSTRB` becomes the TLM byte
  enable mask, including partial strobes.
- Each TLM request finishes its `END_REQ` handshake before the bridge sends the
  next request. Responses overlap.
- All TLM chunks of one burst must complete before that burst returns its R or
  B response.
- Responses are matched by AXI ID. Different IDs can complete out of order.
  Same-ID responses stay in request order.
- R and B outputs stay stable while `RREADY` or `BREADY` is low.
- Unsupported beat sizes or burst types get `SLVERR`.

## SoC wiring

- `c930/rtl/c930_soc_top.sv` has a new `EXTERNAL_DDR` parameter (default 0)
  and external DDR AXI4 master pins `m_ddr_*`:
  - `EXTERNAL_DDR=0` keeps the existing internal `c930_ddr` model and ties the
    external master outputs to zero.
  - `EXTERNAL_DDR=1` routes the SoC DDR master port (from the L2 or L2 bypass
    path) to `m_ddr_*` and feeds the `m_ddr_*` slave responses back into the
    SoC. The internal `u_ddr` instance stays in place with its AXI slave tied
    off, so existing hierarchical testbench references to `u_ddr.mem` keep
    working.
- `c930/sim/c930_soc_axi_verilator.sv` is the Verilator wrapper. It instantiates
  `c930_soc_top` with `EXTERNAL_DDR=1` and exposes the DDR AXI master, UART,
  and NPU0 status pins.
- `c930/rtl/c930_l2.sv` has two AXI master fixes needed by the bridge:
  - It drops `AWVALID` after the AW handshake instead of holding it while the
    write data is forwarded.
  - It waits for the downstream DDR `B` response before returning `BVALID` to
    the upstream master. Without this wait, a write completes in the SoC
    before DRAMSys returns `B`, and the next write can start while the bridge
    still holds the previous `B`.
  - The per-transaction AW/B handshake flags clear when a new L2 write starts.

## SoC-level smoke test

`tb_soc_dramsys.cpp` runs the Verilator SoC and `AxiTlmBridge` as SystemC
modules against the public DDR4 DRAMSys config:

- The Verilator top is clocked at 100 MHz (10 ns per cycle). The bridge is
  stepped on each rising edge and SystemC time advances between edges so
  DRAMSys TLM callbacks can run.
- Firmware is loaded at the addresses in its hex image in DRAMSys backing
  store, up to the 256 MB DDR window. There is no 64 KB loader cap. The CPU
  boots through the SoC fabric, fetches its code (32-byte cache-line reads),
  and drives the selected test.
- `MODE=cpu` (default) runs the CPU DDR smoke firmware. It loads eight 64-bit
  input words at `0x9000`, writes XORed copies to `0x8800`, does byte and word
  stores at `0x8F40`/`0x8F48` to exercise partial `WSTRB`, then writes a
  checksum and PASS marker at `0x8F00`. It also writes and reads the widened
  DDR window at `0x0001_0000` (the old Boot ROM address) and `0x0080_0000`,
  and reads the preloaded word at `0x0080_0100`. The harness checks the
  DRAMSys backing store for the output words, checksum, PASS marker,
  untouched bytes around the partial stores, and the high DRAM values.
- `MODE=video` runs the virtual display and keyboard smoke firmware. The
  firmware fills a 64x32 8-bit-index framebuffer at `0x0002_0000` with 8 colour
  bands, loads a 16-entry `0x00RRGGBB` palette at `0x0001_FC00`, and enables
  the video controller at `0x4000_2000`. It publishes the first frame by
  writing `FRAME`, then polls the keyboard controller at `0x4000_3000`.
  The harness injects three host key events (`'A'` pressed, `'A'` released,
  extended key `0x74` pressed) after frame 0 is visible. Each event draws an
  8x8 block at x=8, 16, 24 and publishes a new frame. The harness dumps each
  frame to `frame_0.ppm` ... `frame_3.ppm` in the run directory, decodes the
  palette from DRAMSys memory, and checks every pixel of all four frames, the
  palette entries, the frame count readback, and the key log at `0x8F30`.
  Firmware writes the `VIDK` tag and `PASS` marker at `0x8F00`.
- `MODE=doom` runs a free-running video firmware for a Doom-class workload.
  It does not wait for a firmware PASS marker. It runs until `--max-cycles`
  is reached (0 or omitted means no limit; the default is no limit in this
  mode), until Ctrl+C, or until a stop signal. The firmware image can be any
  size that fits the 256 MB DDR window.
  - `--wad PATH` preloads a WAD file into DRAM at `--wad-addr` (default
    `0x00800000`). The WAD and the base address must fit in the DDR window.
    The harness prints the WAD size and address before the run.
  - Frame capture reads the live `FB_BASE`, `PALETTE_BASE`, `WIDTH`, `HEIGHT`,
    and `STRIDE` registers from the video controller. A 320x200 8-bit frame
    with a 256-entry palette works. Each published frame is written as
    `frame_<n>.ppm` in the run directory. `--frame-limit N` caps the number
    of PPM files (0 means no limit).
  - Host keys come from standard input. On a terminal the harness disables
    canonical input and echo for the run. Printable bytes and Enter map to
    key code bytes; arrow keys, Home, End, Insert, Delete, PageUp, and
    PageDown map to extended key codes (`0x74` right, `0x75` up, `0x72`
    down, `0x6B` left, `0x6C` home, `0x69` end, `0x70` insert, `0x71`
    delete, `0x7D` page up, `0x7A` page down). Each key sends a press event
    and a release event. The release waits for the next published frame or
    `--key-hold-cycles N` cycles (default 1000000).
  - The harness prints a summary with the cycle count, published frame
    count, key presses, key events, and PPM dump count.
- `MODE=doom_smoke` is the permanent check for the Doom path. The firmware
  `firmware/soc_doom_smoke.hex` carries a sentinel at `0x0010_0000`, so loading
  it covers images larger than 64 KB. The test WAD `firmware/soc_doom_smoke.wad`
  (70,001 bytes) is preloaded at `0x0080_0000`. The run script feeds the host
  keys `'A'` and Right arrow on stdin. The firmware draws 320x200 frames,
  waits for four host key events, and holds until the CPU cycle counter passes
  520,000. The harness checks the `DOOM` result tag, PASS marker, status flags
  (high firmware sentinel, WAD header, and WAD tail), key log, all five
  320x200 frames pixel by pixel, and that the run went past 500,000 cycles.
- `MODE=npu` runs the NPU GEMM smoke firmware. The NPU computes a `3x3x12`
  INT8 GEMM with A at `0xA000`, B at `0xA030`, and C at `0xA078`. The harness
  preloads A and B in DRAMSys backing memory, computes the reference C matrix
  on the CPU side, and fills the rest of the 256-byte region with sentinel
  bytes. Firmware programs the NPU CSRs, starts the NPU, polls `STATUS`, and
  writes `NPUG`/`PASS` (or `NPUG`/`FAIL`) at `0x8F00`.
  - The NPU DMA patterns in this mode include:
    - 2-beat A-row prefetch reads, including unaligned addresses `0xA00C` and
      `0xA018`.
    - A non-power-of-two 5-beat B read at `0xA030` that crosses a 64-byte line
      boundary.
    - A non-power-of-two 5-beat C write at `0xA078` that crosses a 64-byte
      line boundary and ends with `WSTRB=0x0F`.
  - The harness checks the NPU result bytes against the reference, checks that
    the rest of the region is unchanged (including A/B and bytes around C),
    checks the NPU status/error bits and PASS marker, and checks that the AXI
    monitor observed the unaligned A reads, the 5-beat B read, the 5-beat C
    write, the line-crossing reads/writes, the partial last write beat, and
    only OKAY responses.
- All modes check that AXI AR/R/AW/W/B handshakes happened, all responses
  were OKAY, and the bridge reported no internal error.

The public DRAMSys repository has no DDR5 model. The local minimal DDR5 model
adds `MemSpecDDR5` and `CheckerDDR5` to the DRAMSys 5.7.0 checkout. It covers
multiple ranks per channel, all-bank and same-bank refresh, refresh management,
power-down, and power analysis. It does not model per-bank, per-2-bank, and
dual-bank refresh. Unsupported commands stop the simulation.
The model also stops at startup when the controller config uses an unsupported
refresh policy or enables refresh management with zero RAA values. Self-refresh
entry and exit (`SREFEN`, `SREFEX`) are reachable with a closed page policy and
work with power analysis on: the patch pins DRAMPower to a v6.3.1-based commit
that adds the missing DDR5 `SREFEX` command-bus pattern.

DRAMUtils v1.16.0 has no DDR5 self-refresh, mode-register, RCD, DIMM,
on-die ECC, or PHY timing fields. The patch adds
`cmake/patches/ApplyDramutilsDdr5Timing.cmake` and runs it from the CMake
fetch step. It adds `CSL`, `DLLK`, `MRR`, `MRR_p`, `MRW`, `MRD`, `DFE`,
`MPC_Delay`, `MPC_CS`, `VrefCA_Delay`, `VrefCS_Delay`, `ZQCAL`, `ZQLAT`,
`RCD_LatencyAdder`, `DB_ReadLatency`, `DB_WriteLatency`, `ECSc`, `ECSint`,
`PHY_CA_Latency`, `PHY_Read_Latency`, and `PHY_Write_Latency`, plus optional
`PHY_CA_Latency_PerDIMM`, `PHY_Read_Latency_PerDIMM`, and
`PHY_Write_Latency_PerDIMM` lists,
to the fetched DRAMUtils `MemSpecDDR5` timing spec, and `dimmType`,
`nbrOfDIMMsPerChannel`, `RCD_CAMode`, `maxWriteDiesPerChannel`,
`maxRefreshDiesPerChannel`, `maxWriteDiesPerDIMM`, and
`maxRefreshDiesPerDIMM` to the architecture spec. It also splits the timing
spec JSON field list so it stays under the preprocessor argument limit. DDR5
memory spec files must set all required fields above. The three `*_PerDIMM`
lists are optional: when present, each list must have one entry per DIMM and
overrides the matching scalar value for that timing; when absent, the scalar
value applies to every DIMM. The provided DDR5 config uses
`CSL = 24`, `DLLK = 1536`, `MRR = 34`, `MRR_p = 8`, `MRW = 12`, `MRD = 34`,
`DFE = 192`, `MPC_Delay = 34`, `MPC_CS = 4`, `VrefCA_Delay = 34`,
`VrefCS_Delay = 34`, `ZQCAL = 2400`, `ZQLAT = 72`, `RCD_LatencyAdder = [0]`,
`DB_ReadLatency = 0`, `DB_WriteLatency = 0`, `PHY_CA_Latency = 0`,
`PHY_Read_Latency = 0`, `PHY_Write_Latency = 0`, `ECSc = 264`,
`ECSint = 1545600`, `dimmType = "UDIMM"`, `nbrOfDIMMsPerChannel = 1`,
`RCD_CAMode = "DDR"`, and zero module die limits (automatic defaults).
`ECSc` is the ECS operation time in nCK and `ECSint` is the maximum periodic
ECS interval in nCK. At DDR5-4800, `ECSc = 264` is `max(176 nCK, 110 ns)`,
and `ECSint = 1545600` is 0.644 ms for a 16Gb device. `MPC_CS` must be
between 3.5 and 8 nCK. `ECSc` and `ECSint` must be nonzero. The default
bridge and SoC smoke tests still use DDR4.

`CheckerDDR5` checks these DDR5 timings:

- Reads use `tCCD_L` to the same bank, `tCCD_M` to a different bank in the same
  bank group, and `tCCD_S` at rank level.
- Writes use `tCCD_L_WR2` for unmasked writes (`WR`, `WRA`) and `tCCD_L_WR`
  for masked writes (`MWR`, `MWRA`) to the same bank on x8/x16 devices. On
  x4 devices every BL16 write needs a read-modify-write, so `tCCD_L_WR`
  applies to all write commands. Writes use `tCCD_M_WR` to a different bank in
  the same bank group, and `tCCD_S_WR` at rank level. The delay depends on the
  second write command.
- Write-to-read uses `tWRRD_L` to the same bank, `tWRRD_M` to a different bank
  in the same bank group, and `tWRRD_S` at rank level. Read-to-write uses
  `tRDWR` inside one rank.
- Across ranks, a read or write followed by a read or write on another rank
  uses `tBURST + tRTRS`. A read followed by a write on another rank uses
  `tRDWR_R = ((RL + burst + RTRS) - WL) + WPRE`. A write followed by a read on
  another rank uses `tWRRD_R = ((WL + burst + RTRS) - RL) + RPRE`.
- Activates use `tRRD_L` in one bank group, `tRRD_S` at rank level, and
  `tFAW` across four activates.
- Precharges (`PREPB`, `PRESB`, `PREAB`) use `tPPD` to another precharge at
  rank level.
- Auto-precharge commands use `tRDAACT` (`tRTP + tRP`) for `RDA` to
  `REFAB`/`RFMAB`, and `tWRAACT` (`tWL + tBURST + tWR + tRP`) for
  `WRA`/`MWRA` to `REFAB`/`RFMAB`. A same-bank `RDA` after a write uses
  `max(tWRRD_L, tWRPRE - tRTP)`. `ACT` constrains `RFMAB` with `tRC`, and all
  precharge commands constrain `RFMAB` with `tRP`. `REFAB` and `RFMAB`
  constrain `PRESB` with `tRFC`.
- Self-refresh entry (`SREFEN`) uses `tCSL` to `SREFEX`. Self-refresh exit
  (`SREFEX`) uses `tXS` (`RFC1_slr`) to `ACT`, precharge, refresh, power-down,
  self-refresh, `MRW`, `MPC`, and Vref commands, and `tXS_DLL` (`DLLK`) to
  read, write, and `MRR` commands.
- Row, refresh, and power-down checks use `tRCD`, `tRP`, `tRAS`, `tRC`, `tRTP`,
  `tWR`, `tRFC`, `tRFCsb`, `tREFSBRD`, `tPD`, `tXP`, `tCPDED`, `tACTPDEN`,
  `tPRPDEN`, `tREFPDEN`, `tRDPDEN`, `tWRPDEN`, and `tWRAPDEN`.
- Mode commands are `MRR`, `MRW`, `MPC`, `VREFCA`, and `VREFCS`. `MRR`, `MRW`,
  `VREFCA`, and `VREFCS` require all banks idle. MPC opcodes that need idle
  banks (CS training mode entry/exit, `CATM`, DLL reset, PDA, ECS, Vref/RTT
  apply, DQS/RTT park, and CS gear-down) also require all banks idle.
  State-independent MPC opcodes (ZQ calibration start/latch, DQS oscillator,
  1N/2N, RTT CA/CS/CK configuration, and tDLLK configuration) are allowed
  while banks are active.
- `MRR` to `MRR` uses `tMRR`. In the read training pattern (`MRR` address 31)
  `MRR` to `MRR` uses `tMRR_p`. `MRR` to any other command uses `tMRD`, except
  `MRW`, `MPC`, Vref, and power-down entry, which use `tRDPDEN`.
- `MRW` to `MRW` uses `tMRW`; `MRW` to any other command uses `tMRD`. A DFE
  mode register write (address `0x70` through `0xF8`) to `RD`, `RDA`, `WR`,
  `MWR`, `WRA`, or `MWRA` uses `tDFE`.
- `MPC` to any command uses `tMPC_Delay`, except `MPC_ECS`. ECS requires all
  banks idle and blocks every supported command on its rank for the ECS
  operation time. That time is
  `max(tECSc, tMPC_Delay + tRCD + tWL + tWR + tRP)`, which covers the internal
  ACT to RD to WR to PRE sequence plus the `ntCK` needed to meet `tECSc`.
  `PREPB`, `PRESB`, and `PREAB` to `ZQCST` use 1 tCK. `ZQCST` to `ZQCST` or
  `ZQCLH` uses `tZQCAL`. `ZQCLH` to any command uses `tZQLAT`.
- On-die ECC scrubbing requires a trigger at least every `tECSint`. The
  checker tracks the deadline per rank and stops if a command arrives after
  it. `REFAB`, `SREFEN`, and `MPC_ECS` reset the deadline.
- `VREFCA` and `VREFCS` to any command use `tVrefCA_Delay` and
  `tVrefCS_Delay`. `RD`/`RDA` to `MRR`, `MRW`, idle-only `MPC`, or Vref use
  `tRTP + tRP`; `WR`/`MWR`/`WRA`/`MWRA` use `tWL + tBURST + tWR + tRP`.
  Precharge uses `tRP`; refresh uses `tRFC` (`tRFCsb` for same-bank refresh).
- Controller MRR: a host read request with `CommandExtension` set to
  `Command(Command::MRR, modeRegister)` makes the controller issue `MRR`. The
  payload address selects the channel and rank through the normal address map,
  and the payload supplies the read data buffer. If the rank still has earlier
  requests, the MRR waits until they finish. If any bank on that rank is still
  open, the controller sends `PREAB` first and waits `tRP` before `MRR`. The
  controller sends `MRR` through the PHY and schedules the response at the end
  of the MRR host read window plus `ThinkDelayBw`, so the response includes
  `PHY_CA_Latency`, RCD latency, `tRL`, `tRDDQS`, `DB_ReadLatency`,
  `PHY_Read_Latency`, the burst, and `tRPST`. MRR returns a read response for
  timing only; mode-register contents are not modeled. The blocking
  `b_transport` path also forwards MRR through the PHY and adds the same read
  PHY delays as a normal read. The strict command muxes count MRR as an ordered
  payload, so a later read does not stall under `CmdMux: Strict`. A pending
  MRR takes its payload ID when it is ready to issue, so reads that arrive
  while MRR is pending drain before it instead of stalling behind it.
- Other memory checkers reject the DDR5 mode commands and Vref commands.
  The controller issues `MRR` for host MRR requests and does not issue `MRW`,
  `MPC`, `VREFCA`, or `VREFCS`.
- RCD and DIMM fields:
  - `dimmType` is `UDIMM`, `RDIMM`, or `LRDIMM`. `RCD_CAMode` is `DDR`,
    `SDR1`, or `SDR2`. `nbrOfRanks` must equal `nbrOfDIMMRanks *
    nbrOfDIMMsPerChannel`.
  - `RCD_CAMode` sets command-bus timing. `DDR` uses 2 nCK per command on the
    shared host command bus and on each DIMM's QCA bus. `SDR1` and `SDR2` use
    4 nCK on the shared host command bus because the host DCA runs at single
    data rate. On QCA, the 2N command takes 4 nCK. `SDR1` adds one nCK of
    extra setup before the command; `SDR2` adds one nCK of extra hold after
    the command. The QCA command window is therefore 5 nCK in both SDR modes,
    with SDR1 one nCK earlier than SDR2. Host command-bus timing is shared
    across DIMMs; QCA command-bus timing is tracked per DIMM.
  - `RCD_LatencyAdder` has one 0 to 4 nCK value per DIMM. The checker treats
    command timestamps as host time and delivers commands to DRAM at host time
    plus the target DIMM's RCD latency adder and `PHY_CA_Latency`. It tracks
    host command-bus timing and per-DIMM QCA command-bus timing separately, and
    converts DRAM-side bank, group, rank, MPC, and mode constraints back to
    host time by subtracting the target DIMM's RCD latency adder and
    `PHY_CA_Latency`. Same-DIMM timing spacing stays unchanged; commands to a
    DIMM with a smaller delay must wait until the DRAM-side constraint from a
    DIMM with a larger delay is met.
  - UDIMM requires zero RCD latency adders and `RCD_CAMode = "DDR"`. UDIMM
    and RDIMM must not set `DB_ReadLatency` or `DB_WriteLatency`; LRDIMM may
    set both. An LRDIMM data buffer delay shifts the host-visible read/write
    data strobe interval and `getDataBufferDelay` result; DRAM-side burst and
    turnaround checks use the original timings.
  - Module die limits apply to overlapping write bursts and all-bank refresh
    (`REFAB` until `tRFC` ends). Zero selects JEDEC defaults for double-rank
    modules: DR x16 has 2 dies per channel and 4 per DIMM, DR x8 has 5 and 10,
    and DR x4 has 10 and 20. Single-rank modules have no default limit. A
    nonzero limit must be at least devices per rank, and a per-DIMM limit must
    be at least the matching per-channel limit. The checker delays the next
    command until its activity fits both limits; per-DIMM limits aggregate both
    subchannels.
- Command-level DDR5 PHY timing:
  - `PHY_CA_Latency`, `PHY_Read_Latency`, and `PHY_Write_Latency` are fixed
    delays in nCK. They default to 0. The optional per-DIMM lists
    `PHY_CA_Latency_PerDIMM`, `PHY_Read_Latency_PerDIMM`, and
    `PHY_Write_Latency_PerDIMM` override them per DIMM; a list with the wrong
    number of entries stops at startup. `McConfig` `PhyDelayFw` and
    `PhyDelayBw` must stay 0 for DDR5; a nonzero value stops at startup.
  - The checker treats command timestamps as host time and reaches each DIMM's
    DRAM at host time plus that DIMM's `PHY_CA_Latency` and RCD latency.
    DRAM-side spacing is preserved; with per-DIMM CA skew, host command spacing
    shifts to keep the same DRAM arrival spacing. ECS deadlines and module die
    limits use the same per-DIMM DRAM time.
  - `MemSpecDDR5::getHostDataStrobeInterval(command, dimm)` returns the
    host-visible read, MRR, or write burst window for that DIMM. `MRR` uses the
    same host read window as `RD`/`RDA` and returns a BL16 burst. A read or MRR
    window includes the DIMM's PHY delays, RCD latency, data buffer latency,
    `tRDDQS`, and read DQS preamble and postamble (`tRPRE`, `tRPST`); a write
    window includes the write PHY, RCD, data-buffer, and write DQS terms
    (`tWPRE`, `tWPST`). The controller uses this window for MRR response
    timing. `getIntervalOnDataStrobe` keeps the DRAM-side data interval;
    `MRR` has the same DRAM-side read interval as `RD`.
  - The `Phy` TLM block applies per-DIMM DDR5 PHY timing on the transport path:
    it adds `PHY_CA_Latency` to every forwarded command before it reaches the
    DRAM and adds `PHY_Read_Latency` to read and MRR returns, so paths that
    bypass the normal controller timing still carry PHY delay. The controller
    passes only the RCD latency to the `Phy` and uses the `Phy` host-interval
    and write-delay helpers for response timing. Read completion includes the
    DIMM's `PHY_Read_Latency`; write completion also includes its
    `PHY_Write_Latency` after the host write window so the data reaches the DRAM
    first. The write PHY delay is a launch offset and is not added to the
    command path delay.
  - The checker records all host-side read, MRR, and write windows on a channel
    and delays a command when its window would overlap any earlier window in
    either direction, even when the DRAM-side checks pass. This check runs when
    any DIMM has a nonzero `PHY_Read_Latency` or `PHY_Write_Latency`; zero PHY
    data latency keeps the existing timing constraints. Per-DIMM read, MRR, or
    write skew can make same-direction windows overlap, so those windows are
    checked too. A `PHY_Write_Latency` that would make write data leave before
    the write command stops with an error.

- Behavioral signal integrity and analog training:
  - `PHY_DriveImpedance`, `PHY_Crosstalk`, `PHY_Jitter`, `PHY_MinEyeHeight`,
    `PHY_MinEyeWidth`, and `PHY_AnalogTraining` default to 0. A positive
    `PHY_DriveImpedance` enables the signal-integrity check;
    `PHY_AnalogTraining = 1` enables the training sequence. The provided
    configs set all six fields to 0.
  - For a terminated pin group, the drive/termination divider factor is
    `R_eq / (PHY_DriveImpedance + R_eq)`; an unterminated group has factor 1.
    CA uses the `ca` fields, read uses `rdq`/`rdqs`, and write uses
    `wdq`/`wdqs`. Each terminated group used by the check needs positive
    `R_eq`.
  - Eye height is `vddq * min(group factors) * (1 - PHY_Crosstalk)` volts.
    Eye width is `bitTime - tCK * PHY_Jitter` seconds, with
    `bitTime = tCK / dataRate`. Margins subtract `PHY_MinEyeHeight` and
    `tCK * PHY_MinEyeWidth`. Dynamic current is the sum of the group's
    `*_dyn_E` values divided by `vddq * bitTime`. The constructor stops with
    `PHY signal integrity check failed for <CA|read|write> link.` if an
    enabled margin is negative. `MemSpecDDR5::evaluateSignalIntegrity` exposes
    the computed metrics.
  - With `PHY_AnalogTraining = 1`, the controller sends a fixed 10-command
    sequence once per rank before the first request on that rank: `MPC_CSTMX`,
    `MPC_CSTMN`, `MPC_CATM`, `MPC_DQSOSCSP`, `MPC_DQSOSCST`, `VREFCA`,
    `VREFCS`, `MRW` (opcode/address `0x70`), `MPC_ZQCST`, and `MPC_ZQCLH`.
    Normal traffic, refresh, and power-down for that rank wait until training
    finishes, and existing checker timing applies to every training command.
    The blocking `b_transport` path does not run the training sequence.
  - `configs/ddr5-bridge-smoke-si-train.json` enables analog training, nonzero
    signal-integrity fields, and nonzero PHY delays, with database recording
    on. `run_ddr5_si_training_bridge_test.sh` runs it and checks the recorded
    command order and the golden bridge latency cycles.

IBIS/SPICE simulation, waveforms, BER analysis, adaptive eye or Vref search,
on-die ECC error reporting and transparency registers, RCD parity/error
handling, and fine output delay are out of scope. The signal-integrity model
is a static per-link formula and the training model is a fixed deterministic
sequence; neither is a sign-off electrical simulation. The checker is still
not a full JEDEC DDR5 timing model. The patch's DDR5 unit tests cover each of
the timing groups above.

## Files

- `axi_tlm_bridge.h`, `axi_tlm_bridge.cpp`: the bridge.
- `tb_axi_tlm_bridge.cpp`: bridge-level SystemC test.
- `tb_checker_ddr5_unsupported.cpp`: sends an unsupported command through
  `CheckerDDR5::insert` or `CheckerDDR5::timeToSatisfyConstraints` and checks
  that the run stops with an error.
- `tb_soc_dramsys.cpp`: SoC-level SystemC/Verilator/DRAMSys smoke harness.
- `firmware/soc_ddr_smoke.S`, `firmware/soc_ddr_smoke.hex`: CPU smoke test
  firmware source and byte-addressed Verilog hex image.
- `firmware/soc_npu_gemm_smoke.S`, `firmware/soc_npu_gemm_smoke.hex`: NPU GEMM
  smoke test firmware source and byte-addressed Verilog hex image.
- `firmware/soc_video_keyboard.S`, `firmware/soc_video_keyboard.hex`: virtual
  display and host keyboard smoke test firmware source and hex image.
- `firmware/soc_doom_smoke.S`, `firmware/soc_doom_smoke.hex`,
  `firmware/soc_doom_smoke.wad`: permanent 320x200 Doom-mode smoke firmware,
  its >64 KB hex image (sentinel at `0x0010_0000`), and its 70,001-byte test
  WAD.
- `firmware/bin2hex.py`: converts a raw firmware binary to the byte-addressed
  hex format used by the smoke harness.
- `run_bridge_test.sh`: builds and runs the bridge-level test in WSL.
- `run_ddr5_phy_bridge_test.sh`: runs the nonzero-PHY DDR5 bridge smoke config
  and checks the golden read and write response latencies.
- `run_ddr5_si_training_bridge_test.sh`: runs the analog-training and
  signal-integrity DDR5 bridge smoke config, checks the golden read and write
  response latencies, and checks the recorded command order: the fixed
  ten-command training sequence on rank 0 runs before the first `ACT`, `WR`,
  and `RD`, and the first read response follows it.
- `run_ddr5_negative_tests.sh`: checks that DDR5 configs with an unsupported
  refresh policy or refresh management with zero RAA values stop with an error.
- `run_checker_ddr5_unsupported_test.sh`: builds and runs the runtime
  unsupported-command check for `CheckerDDR5` in WSL.
- `run_soc_smoke.sh`: builds and runs the SoC-level smoke test in WSL.
- `configs/ddr4-bridge-smoke.json`: DDR4 test config.
- `configs/JEDEC_4Gb_DDR4-1866_8bit_A.json`,
  `configs/am_ddr4_8x4Gbx8_dimm_p1KB_brc.json`,
  `configs/fr_fcfs.json`: unmodified public DRAMSys v5.7.0 DDR4 config files.
- `configs/ddr5-bridge-smoke.json`: minimal DDR5 test config. It reuses
  `fr_fcfs.json`.
-   `configs/ddr5-16Gbx8-4800.json`: DDR5-4800 16Gb x8 memspec for the minimal
  model, with `CSL`, `DLLK`, mode-register, MPC, and Vref timings, on-die ECC
  timings (`ECSc`, `ECSint`), PHY timing fields (`PHY_CA_Latency`,
  `PHY_Read_Latency`, `PHY_Write_Latency` all zero), and the RCD/DIMM fields
  (`UDIMM`, one DIMM per channel, zero RCD and DB latency, automatic module die
  limits, and zero signal-integrity and analog-training fields).
- `configs/ddr5-bridge-smoke-phy.json`: minimal DDR5 bridge test config with
  nonzero PHY delays. It uses `configs/ddr5-16Gbx8-4800-phy.json` and reuses
  `fr_fcfs.json`.
- `configs/ddr5-16Gbx8-4800-phy.json`: DDR5-4800 16Gb x8 memspec copy with
  `PHY_CA_Latency = 4`, `PHY_Read_Latency = 10`, and `PHY_Write_Latency = 6`,
  with signal-integrity and analog-training fields set to 0.
- `configs/ddr5-16Gbx8-4800-si-train.json`: DDR5-4800 16Gb x8 memspec with
  `PHY_CA_Latency = 4`, `PHY_Read_Latency = 10`, `PHY_Write_Latency = 6`,
  nonzero signal-integrity fields (`PHY_DriveImpedance = 50.0`,
  `PHY_Crosstalk = 0.1`, `PHY_Jitter = 0.1`, `PHY_MinEyeHeight = 0.3`,
  `PHY_MinEyeWidth = 0.1`), 50 ohm `R_eq` for the CA, read, and write pin
  groups, and `PHY_AnalogTraining = 1`.
- `configs/ddr5-bridge-smoke-si-train.json`: minimal DDR5 bridge test config
  for `configs/ddr5-16Gbx8-4800-si-train.json` with database recording on.
  It reuses `fr_fcfs.json`.
- `configs/ddr5-am-16Gbx8.json`: DDR5 address mapping for that memspec.
- `patches/ddr5-min-dramsys-5.7.0.patch`: patch for the DRAMSys 5.7.0
  checkout. It adds `MemSpecDDR5`, `CheckerDDR5`, controller MRR handling,
  strict command mux MRR ordering, behavioral signal integrity, per-rank
  analog training, and their tests (including a two-rank config and address
  map), enables
  `DDR5_SIM`, pins DRAMPower to a commit with the DDR5 `SREFEX` interface
  pattern fix, and adds a CMake patch
  script that adds the DDR5 timing fields, including on-die ECC, PHY timing,
  signal-integrity, and analog-training fields, to the fetched DRAMUtils
  v1.16.0 `MemSpecDDR5` header and splits the timing spec JSON field list.

## Bridge test

The test sends five 64-byte writes and reads them back. It also runs 32-byte
cache-line and 8-byte single-beat tests with partial strobes, plus split-burst
tests over multiple 64-byte lines. It checks:

- 64-byte write bursts and read bursts, with data comparison.
- 32-byte writes and reads for both halves of a 64-byte line.
- 8-byte writes and reads at several offsets inside a 64-byte line.
- Partial `WSTRB` on 32-byte, 8-byte, and 64-byte writes, verified by reading
  back the whole 64-byte line and checking that strobe-disabled bytes did not
  change. Printed as `size_and_strobe_tests=PASS`.
- Split bursts: 5-beat read/write crossing a 64-byte boundary, 3-beat
  unaligned-to-8-byte read/write crossing a boundary, 12-beat and 17-beat
  multi-line accesses, a 32-beat four-line write/read, and partial strobes on
  split writes. Printed as `split_burst_tests=PASS`.
- Concurrent multi-line split reads: four outstanding bursts fill all read
  slots. Three bursts have different IDs and one is a same-ID pair. The test
  checks chunk assembly data, no R-beat interleaving, RLAST, same-ID issue
  order, and out-of-order completion across different IDs. Printed as
  `concurrent_split_order_tests=PASS`.
- Concurrent multi-line split writes: four outstanding bursts fill all write
  slots. Three bursts have different IDs and one is a same-ID pair. The test
  sends all W data before draining B, checks split write data and untouched
  bytes by readback, checks different-ID out-of-order completion, and checks
  that the same-ID pair does not let the fast newer burst's B response pass
  the slow older burst. Printed as `concurrent_split_write_tests=PASS`.
- RREADY backpressure, with stable R data while stalled.
- BREADY backpressure, with stable B response while stalled.
- WVALID gaps between and inside write bursts.
- ARREADY and AWREADY backpressure when the four slots are full.
- Out-of-order read completion (`read_completion_order=3,0,1,2,4`),
  verified against the public DDR4 config.

The test uses a 1 ns AXI clock so the four reads reach DRAMSys before the first
precharge decision. With this config, the row-hit read then completes before
older reads. A slower clock can make DRAMSys finish all reads in order for this
sequence.

## Run in WSL

DRAMSys 5.7.0 must be built first as a shared library:

```sh
cd /path/to/DRAMSys
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release \
  -DDRAMSYS_BUILD_CLI=OFF -DDRAMSYS_USE_EXTENSIONS=OFF
cmake --build build -j2
```

To use the minimal DDR5 model, apply the patch before the build:

```sh
cd /path/to/DRAMSys
git apply /path/to/grx930/c930/sim/dramsys/patches/ddr5-min-dramsys-5.7.0.patch
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release \
  -DDRAMSYS_BUILD_CLI=OFF -DDRAMSYS_USE_EXTENSIONS=OFF
cmake --build build -j2
```

To build and run the DDR5 unit tests, enable tests at configure time (tests are
off by default), build `tests_dramsys`, and run the DDR5 tests from the tests
directory:

```sh
cd /path/to/DRAMSys
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release \
  -DDRAMSYS_BUILD_CLI=OFF -DDRAMSYS_USE_EXTENSIONS=OFF \
  -DDRAMSYS_BUILD_TESTS=ON
cmake --build build --target tests_dramsys -j2
cd tests
../build/bin/tests_dramsys --gtest_filter='DDR5*'
```

Run the bridge test on the DDR5 config:

```sh
cd /path/to/grx930/c930/sim/dramsys
DRAMSYS_ROOT="$HOME/DRAMSys" bash run_bridge_test.sh configs/ddr5-bridge-smoke.json
```

Run the bridge test on the nonzero-PHY DDR5 config:

```sh
cd /path/to/grx930/c930/sim/dramsys
DRAMSYS_ROOT="$HOME/DRAMSys" bash run_bridge_test.sh configs/ddr5-bridge-smoke-phy.json
```

Run the automated nonzero-PHY DDR5 bridge latency check:

```sh
cd /path/to/grx930/c930/sim/dramsys
DRAMSYS_ROOT="$HOME/DRAMSys" bash run_ddr5_phy_bridge_test.sh
```

The script requires `[tb] PASS`, checks the exact read and write response
latency cycles for all five transactions, prints `[phy-bridge] PASS`, and
exits 0 on success.

From `c930`, run the same check with Make:

```sh
make dramsys_phy_bridge
```

The target runs in WSL when Make runs on Windows. It builds under the ignored
c930/build tree by default, at c930/build/dramsys_phy_bridge. Set
`DRAMSYS_ROOT` or `BUILD_DIR` to override the defaults.

Run the analog-training and signal-integrity bridge check:

```sh
cd /path/to/grx930/c930/sim/dramsys
DRAMSYS_ROOT="$HOME/DRAMSys" bash run_ddr5_si_training_bridge_test.sh
```

The script requires `[tb] PASS` and the exact golden latency lines for all five
writes and five reads. The first four write latencies include the training
delay: the first write latency rises from 51 to 1195 cycles. The script also
opens the recorded database in the build directory, checks the ten training
commands (`MPC` five times, `VREFCA`, `VREFCS`, `MRW`, `MPC` twice) on rank 0,
checks that the first `ACT`, `WR`, and `RD` begin after the last training
command, and checks that the first read response timestamp also follows it.
It prints `[si-train-bridge] PASS` and exits 0 on success. From `c930`,
`make dramsys_si_training_bridge` runs the same check.

Run the bridge test:

```sh
cd /path/to/grx930/c930/sim/dramsys
DRAMSYS_ROOT="$HOME/DRAMSys" bash run_bridge_test.sh
```

The script prints `[tb] PASS` and exits 0 when all checks pass. The default
build directory is under the ignored c930/build tree. Use
`BUILD_DIR=/tmp/grx930-bridge-build` to build elsewhere.

Check that DDR5 configs with unsupported controller options stop with an
error:

```sh
cd /path/to/grx930/c930/sim/dramsys
DRAMSYS_ROOT="$HOME/DRAMSys" bash run_ddr5_negative_tests.sh
```

The script creates temporary configs from `configs/ddr5-bridge-smoke.json`
with per-bank refresh or with refresh management and zero RAA values. Each run
must exit non-zero with the expected error message. The script prints
`[neg] PASS` and exits 0 when both cases pass.

Check that `CheckerDDR5` stops the run when it receives an unsupported
command:

```sh
cd /path/to/grx930/c930/sim/dramsys
DRAMSYS_ROOT="$HOME/DRAMSys" bash run_checker_ddr5_unsupported_test.sh
```

The test builds a small harness that creates `CheckerDDR5` from
`configs/ddr5-bridge-smoke.json` and runs two cases. The first sends `REFPB`
through `insert`. The second sends `REFDB` through `timeToSatisfyConstraints`.
Each run must exit non-zero with the unsupported command error. The script
prints `[checker-test] PASS` and exits 0 on success.

Run the SoC smoke test (CPU mode is the default; NPU mode uses `MODE=npu`,
video and keyboard smoke mode uses `MODE=video`, and free-running video mode
uses `MODE=doom`):

```sh
cd /path/to/grx930/c930
VERILATOR_BIN=/path/to/verilator/bin/verilator_bin.exe \
VERILATOR_INC=/path/to/verilator/share/verilator/include \
DRAMSYS_ROOT="$HOME/DRAMSys" \
MODE=npu bash sim/dramsys/run_soc_smoke.sh
```

Run a Doom-class firmware image with a WAD preload, a 320x200 frame capture,
and host keys piped on standard input:

```sh
cd /path/to/grx930/c930
printf 'A\033[C' | \
MODE=doom FIRMWARE=/path/to/firmware.hex WAD=/path/to/DOOM1.WAD \
MAX_CYCLES=600000 FRAME_LIMIT=10 \
DRAMSYS_ROOT="$HOME/DRAMSys" bash sim/dramsys/run_soc_smoke.sh
```

`run_soc_smoke.sh` forwards `MAX_CYCLES`, `WAD`, `WAD_ADDR`, `FRAME_LIMIT`,
and `KEY_HOLD_CYCLES` to the harness. The harness also accepts the same
settings directly as `--max-cycles`, `--wad`, `--wad-addr`, `--frame-limit`,
and `--key-hold-cycles`. Use `--help` for the direct usage text.

Run the permanent Doom-mode check (the script supplies the test keys on
stdin itself):

```sh
cd /path/to/grx930/c930
MODE=doom_smoke \
DRAMSYS_ROOT="$HOME/DRAMSys" bash sim/dramsys/run_soc_smoke.sh
```

Run every DRAMSys smoke mode (`cpu`, `npu`, `video`, `doom_smoke`) with one
command. It runs all four modes even if one fails, then exits nonzero if any
mode failed:

```sh
cd /path/to/grx930/c930
make dramsys_smoke
```

Set `CONFIG=sim/dramsys/configs/ddr5-bridge-smoke.json` to run all four
modes on the minimal DDR5 config:

```sh
cd /path/to/grx930/c930
CONFIG=sim/dramsys/configs/ddr5-bridge-smoke.json make dramsys_smoke
```

`VERILATOR_BIN` can also be a native Linux `verilator`. If it is the Windows
`verilator_bin.exe`, run the script from WSL and keep `BUILD_DIR` on a drive
visible to Windows (the default `c930/build/soc_dramsys_smoke` is). The script
prints `[soc-smoke] PASS` and exits 0 when the smoke test passes. Set
`SOC_SMOKE_DEBUG=1` to print each AXI handshake. The build and the DRAMSys
`.tdb` file stay under `c930/build/soc_dramsys_smoke/`, which is ignored by
git.

Regenerate the firmware hex images with the xPack RISC-V toolchain:

```sh
cd /path/to/grx930/c930
TC=toolchain/xpack-riscv-none-elf-gcc-15.2.0-1/bin
for name in soc_ddr_smoke soc_npu_gemm_smoke soc_video_keyboard soc_doom_smoke; do
  $TC/riscv-none-elf-gcc -march=rv64imac -mabi=lp64 -nostdlib -nostartfiles \
    -Wl,-Ttext=0x0 -Wl,--build-id=none \
    -o /tmp/$name.elf sim/dramsys/firmware/$name.S
  $TC/riscv-none-elf-objcopy -O binary /tmp/$name.elf /tmp/$name.bin
  python3 sim/dramsys/firmware/bin2hex.py /tmp/$name.bin \
    sim/dramsys/firmware/$name.hex
done
# The Doom smoke image needs its high sentinel after bin2hex.
printf '@00100000\n88 77 66 55 44 33 22 11\n' >> \
  sim/dramsys/firmware/soc_doom_smoke.hex
```
