// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Gridworkz
//
// Bridge-level test for AxiTlmBridge against the public DDR4 DRAMSys config.
// Covers 64-byte, 32-byte, and 8-byte bursts, split multi-line bursts,
// non-power-of-two and unaligned 8-byte-beat bursts, partial strobes,
// R/B/W/AW/AR backpressure, and out-of-order reads.

#include "axi_tlm_bridge.h"

#include <DRAMSys/common/PhysicalStorage.h>
#include <DRAMSys/configuration/json/DRAMSysConfiguration.h>

#include <systemc>

#include <array>
#include <cstdint>
#include <cstring>
#include <iostream>
#include <memory>
#include <string>
#include <vector>

using namespace sc_core;

namespace
{

constexpr std::size_t kNumTx = 5;
constexpr std::array<std::uint64_t, kNumTx> kWriteAddrs = {
    0x4000, 0x6000, 0x8000, 0x12000, 0x10000};
constexpr std::array<std::uint64_t, kNumTx> kReadAddrs = {
    0x4000, 0x6000, 0x8000, 0x10000, 0x12000};
// 1 ns test clock: lets all four reads reach DRAMSys before the first
// precharge decision, so the public FrFcfs config returns a row hit first.
const sc_time kClockPeriod(1, SC_NS);

std::array<std::uint8_t, 64> makePattern(std::size_t seed)
{
    std::array<std::uint8_t, 64> data{};
    const std::uint64_t base =
        0x0123456789abcdefULL + seed * 0x1111111111111111ULL;
    for (std::size_t beat = 0; beat < 8; ++beat) {
        const std::uint64_t word =
            base ^ (beat * 0x9e3779b97f4a7c15ULL) ^ (seed << 56);
        for (std::size_t byte = 0; byte < 8; ++byte) {
            data[beat * 8 + byte] =
                static_cast<std::uint8_t>((word >> (byte * 8)) & 0xffu);
        }
    }
    return data;
}

std::uint64_t loadBeat(const std::array<std::uint8_t, 64>& data,
                       std::size_t beat)
{
    std::uint64_t value = 0;
    for (std::size_t byte = 0; byte < 8; ++byte) {
        value |= static_cast<std::uint64_t>(data[beat * 8 + byte]) << (byte * 8);
    }
    return value;
}

constexpr std::array<std::uint8_t, 8> kAllStrobes = {
    0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff};
constexpr std::uint64_t kSizeLineA = 0x20000;
constexpr std::uint64_t kSizeLineB = 0x20100;

std::array<std::uint8_t, 64>
sliceLine(const std::array<std::uint8_t, 64>& line, std::size_t offset,
          std::size_t bytes)
{
    std::array<std::uint8_t, 64> out{};
    for (std::size_t i = 0; i < bytes; ++i) {
        out[i] = line[offset + i];
    }
    return out;
}

void applyStrobedWrite(std::array<std::uint8_t, 64>& line,
                       std::size_t lineOffset,
                       const std::array<std::uint8_t, 64>& burstData,
                       const std::array<std::uint8_t, 8>& strobes,
                       std::size_t beats)
{
    for (std::size_t beat = 0; beat < beats; ++beat) {
        for (std::size_t byte = 0; byte < 8; ++byte) {
            if ((strobes[beat] & (1u << byte)) != 0u) {
                line[lineOffset + beat * 8 + byte] = burstData[beat * 8 + byte];
            }
        }
    }
}

class BridgeTest : public sc_module
{
public:
    grx930::dramsys::AxiTlmBridge bridge;
    bool ok = true;

    explicit BridgeTest(const sc_module_name& name)
        : sc_module(name), bridge("bridge")
    {
        SC_THREAD(run);
    }

private:
    struct WriteReq
    {
        std::uint32_t id = 0;
        std::uint64_t addr = 0;
        std::array<std::uint8_t, 64> data{};
        bool awDone = false;
        bool wDone = false;
        bool bDone = false;
        std::uint64_t awCycle = 0;
        std::uint64_t bCycle = 0;
        std::uint8_t bresp = 0;
    };

    struct ReadReq
    {
        std::uint32_t id = 0;
        std::uint64_t addr = 0;
        std::array<std::uint8_t, 64> expected{};
        std::array<std::uint8_t, 64> got{};
        bool arDone = false;
        bool done = false;
        std::uint64_t issueCycle = 0;
        std::uint64_t doneCycle = 0;
        std::uint8_t rresp = 0;
    };

    struct Edge
    {
        std::uint64_t index = 0;
        bool ar = false;
        bool r = false;
        bool aw = false;
        bool w = false;
        bool b = false;
        std::uint32_t rid = 0;
        std::uint64_t rdata = 0;
        std::uint8_t rresp = 0;
        bool rlast = false;
        std::uint32_t bid = 0;
        std::uint8_t bresp = 0;
    };

    std::array<WriteReq, kNumTx> writes{};
    std::array<ReadReq, kNumTx> reads{};
    std::vector<std::uint32_t> readCompletionOrder;
    std::uint64_t cycles = 0;
    std::uint64_t errorCount = 0;
    std::uint64_t arStallCycles = 0;
    std::uint64_t awStallCycles = 0;
    std::uint64_t rStallCycles = 0;
    std::uint64_t bStallCycles = 0;
    std::uint64_t wGapCycles = 0;

    bool rHold = false;
    std::uint32_t holdRid = 0;
    std::uint64_t holdRdata = 0;
    std::uint8_t holdRresp = 0;
    bool holdRlast = false;
    bool bHold = false;
    std::uint32_t holdBid = 0;
    std::uint8_t holdBresp = 0;

    void error(const std::string& message)
    {
        ok = false;
        ++errorCount;
        std::cerr << "[tb] FAIL: " << message << "\n";
    }

    Edge cycle()
    {
        grx930::dramsys::AxiSlavePins& p = bridge.pins;

        if (rHold &&
            !(p.rvalid && p.rid == holdRid && p.rdata == holdRdata &&
              p.rresp == holdRresp && p.rlast == holdRlast)) {
            error("R channel changed while RREADY was low");
        }
        if (bHold &&
            !(p.bvalid && p.bid == holdBid && p.bresp == holdBresp)) {
            error("B channel changed while BREADY was low");
        }

        if (p.arvalid && !p.arready) {
            ++arStallCycles;
        }
        if (p.awvalid && !p.awready) {
            ++awStallCycles;
        }
        if (p.rvalid && !p.rready) {
            ++rStallCycles;
            if (!rHold) {
                rHold = true;
                holdRid = p.rid;
                holdRdata = p.rdata;
                holdRresp = p.rresp;
                holdRlast = p.rlast;
            }
        } else {
            rHold = false;
        }
        if (p.bvalid && !p.bready) {
            ++bStallCycles;
            if (!bHold) {
                bHold = true;
                holdBid = p.bid;
                holdBresp = p.bresp;
            }
        } else {
            bHold = false;
        }

        Edge edge;
        edge.index = cycles;
        edge.ar = p.arvalid && p.arready;
        edge.aw = p.awvalid && p.awready;
        edge.w = p.wvalid && p.wready;
        edge.r = p.rvalid && p.rready;
        if (edge.r) {
            edge.rid = p.rid;
            edge.rdata = p.rdata;
            edge.rresp = p.rresp;
            edge.rlast = p.rlast;
        }
        edge.b = p.bvalid && p.bready;
        if (edge.b) {
            edge.bid = p.bid;
            edge.bresp = p.bresp;
        }

        bridge.posedge();
        ++cycles;
        wait(kClockPeriod);
        return edge;
    }

    void initRequests()
    {
        for (std::size_t i = 0; i < kNumTx; ++i) {
            writes[i].id = static_cast<std::uint32_t>(i);
            writes[i].addr = kWriteAddrs[i];
            writes[i].data = makePattern(i);
        }
        for (std::size_t i = 0; i < kNumTx; ++i) {
            reads[i].id = static_cast<std::uint32_t>(i);
            reads[i].addr = kReadAddrs[i];
            for (std::size_t w = 0; w < kNumTx; ++w) {
                if (writes[w].addr == reads[i].addr) {
                    reads[i].expected = writes[w].data;
                    break;
                }
            }
        }
    }

    void runWritePhase()
    {
        grx930::dramsys::AxiSlavePins& p = bridge.pins;
        p.arvalid = false;
        p.rready = false;
        p.awvalid = false;
        p.wvalid = false;
        p.bready = false;
        p.wdata = 0;
        p.wstrb = 0;
        p.wlast = false;

        std::size_t nextAw = 0;
        std::size_t wIdx = 0;
        std::size_t bDone = 0;
        std::size_t wBeat = 0;
        int gap = 0;
        int bStallBudget = 2;

        while (bDone < kNumTx) {
            p.awvalid = nextAw < kNumTx;
            if (p.awvalid) {
                p.awid = writes[nextAw].id;
                p.awaddr = writes[nextAw].addr;
                p.awlen = 7;
                p.awsize = 3;
                p.awburst = 1;
            }
            while (wIdx < kNumTx && writes[wIdx].wDone) {
                ++wIdx;
            }
            const bool canW = wIdx < kNumTx && writes[wIdx].awDone &&
                              !writes[wIdx].wDone;
            if (canW) {
                if (gap > 0) {
                    p.wvalid = false;
                    p.wdata = 0;
                    p.wstrb = 0;
                    p.wlast = false;
                    --gap;
                    ++wGapCycles;
                } else {
                    p.wvalid = true;
                    p.wdata = loadBeat(writes[wIdx].data, wBeat);
                    p.wstrb = 0xff;
                    p.wlast = (wBeat == 7);
                }
            } else {
                p.wvalid = false;
                p.wdata = 0;
                p.wstrb = 0;
                p.wlast = false;
            }

            if (p.bvalid) {
                if (bStallBudget > 0) {
                    p.bready = false;
                    --bStallBudget;
                } else {
                    p.bready = true;
                }
            } else {
                p.bready = false;
                bStallBudget = 2;
            }

            const Edge edge = cycle();
            if (edge.aw) {
                writes[nextAw].awDone = true;
                writes[nextAw].awCycle = edge.index;
                ++nextAw;
            }
            if (edge.w) {
                if (wBeat == 7) {
                    writes[wIdx].wDone = true;
                    ++wIdx;
                    wBeat = 0;
                    gap = 2;
                } else {
                    ++wBeat;
                    if (wBeat == 4) {
                        gap = 1;
                    }
                }
            }
            if (edge.b) {
                int found = -1;
                for (std::size_t i = 0; i < kNumTx; ++i) {
                    if (writes[i].id == edge.bid && writes[i].awDone &&
                        !writes[i].bDone) {
                        found = static_cast<int>(i);
                        break;
                    }
                }
                if (found < 0) {
                    error("B response for an unknown or duplicate write ID");
                } else {
                    WriteReq& req = writes[static_cast<std::size_t>(found)];
                    req.bDone = true;
                    req.bCycle = edge.index;
                    req.bresp = edge.bresp;
                    if (edge.bresp != grx930::dramsys::AxiTlmBridge::kRespOkay) {
                        error("write returned a non-OKAY B response");
                    }
                    ++bDone;
                }
                bStallBudget = 2;
            }
            if (cycles > 20000) {
                error("write phase timeout");
                break;
            }
        }

        p.awvalid = false;
        p.wvalid = false;
        p.bready = false;
        for (std::size_t i = 0; i < kNumTx; ++i) {
            if (!writes[i].awDone || !writes[i].wDone || !writes[i].bDone) {
                error("write phase did not complete every burst");
            }
        }
    }

    void runReadPhase()
    {
        grx930::dramsys::AxiSlavePins& p = bridge.pins;
        p.awvalid = false;
        p.wvalid = false;
        p.wdata = 0;
        p.wstrb = 0;
        p.wlast = false;
        p.bready = false;
        p.arvalid = false;
        p.rready = false;

        std::size_t nextAr = 0;
        std::size_t readDone = 0;
        std::size_t rBeat = 0;
        std::size_t burstIdx = 0;
        bool waitingForBurst = true;
        bool burstActive = false;
        int rStallBudget = 2;

        while (readDone < kNumTx) {
            p.arvalid = nextAr < kNumTx;
            if (p.arvalid) {
                p.arid = reads[nextAr].id;
                p.araddr = reads[nextAr].addr;
                p.arlen = 7;
                p.arsize = 3;
                p.arburst = 1;
            }

            if (p.rvalid && waitingForBurst) {
                waitingForBurst = false;
                rStallBudget = 2;
            }
            if (!waitingForBurst && rStallBudget > 0 && p.rvalid) {
                p.rready = false;
                --rStallBudget;
            } else if (!waitingForBurst) {
                p.rready = true;
            } else {
                p.rready = false;
            }

            const Edge edge = cycle();
            if (edge.ar) {
                reads[nextAr].arDone = true;
                reads[nextAr].issueCycle = edge.index;
                ++nextAr;
            }
            if (edge.r) {
                if (!burstActive) {
                    burstActive = true;
                    bool found = false;
                    for (std::size_t i = 0; i < kNumTx; ++i) {
                        if (reads[i].id == edge.rid && reads[i].arDone &&
                            !reads[i].done) {
                            burstIdx = i;
                            found = true;
                            break;
                        }
                    }
                    if (!found) {
                        error("R beat for an unknown or duplicate read ID");
                        burstIdx = 0;
                    }
                    rBeat = 0;
                }
                if (edge.rid != reads[burstIdx].id) {
                    error("interleaved R beats from different read IDs");
                }
                if (edge.rresp != grx930::dramsys::AxiTlmBridge::kRespOkay) {
                    error("read returned a non-OKAY RRESP");
                }
                const std::size_t offset = rBeat * 8;
                for (std::size_t byte = 0; byte < 8; ++byte) {
                    reads[burstIdx].got[offset + byte] = static_cast<std::uint8_t>(
                        (edge.rdata >> (byte * 8)) & 0xffu);
                }
                const bool expectedLast = (rBeat == 7);
                if (edge.rlast != expectedLast) {
                    error("RLAST mismatch on a 64-byte read burst");
                }
                if (expectedLast) {
                    reads[burstIdx].done = true;
                    reads[burstIdx].doneCycle = edge.index;
                    reads[burstIdx].rresp = edge.rresp;
                    readCompletionOrder.push_back(reads[burstIdx].id);
                    ++readDone;
                    burstActive = false;
                    waitingForBurst = true;
                    rStallBudget = 2;
                    rBeat = 0;
                } else {
                    ++rBeat;
                }
            }
            if (cycles > 40000) {
                error("read phase timeout");
                break;
            }
        }

        p.arvalid = false;
        p.rready = false;
        for (std::size_t i = 0; i < kNumTx; ++i) {
            if (!reads[i].arDone || !reads[i].done) {
                error("read phase did not complete every burst");
            }
        }
    }

    void clearInputs()
    {
        grx930::dramsys::AxiSlavePins& p = bridge.pins;
        p.arvalid = false;
        p.rready = false;
        p.awvalid = false;
        p.wvalid = false;
        p.wdata = 0;
        p.wstrb = 0;
        p.wlast = false;
        p.bready = false;
    }

    bool writeBurst(std::uint32_t id, std::uint64_t addr, unsigned len,
                    const std::array<std::uint8_t, 64>& data,
                    const std::array<std::uint8_t, 8>& strobes)
    {
        grx930::dramsys::AxiSlavePins& p = bridge.pins;
        clearInputs();
        p.awvalid = true;
        p.awid = id;
        p.awaddr = addr;
        p.awlen = static_cast<std::uint8_t>(len);
        p.awsize = 3;
        p.awburst = 1;
        bool accepted = false;
        for (int guard = 0; guard < 5000 && !accepted; ++guard) {
            const Edge edge = cycle();
            accepted = edge.aw;
        }
        if (!accepted) {
            error("write burst AW timeout");
            clearInputs();
            return false;
        }
        p.awvalid = false;

        const unsigned beats = len + 1u;
        for (unsigned beat = 0; beat < beats; ++beat) {
            p.wvalid = true;
            p.wdata = loadBeat(data, beat);
            p.wstrb = strobes[beat];
            p.wlast = (beat + 1u == beats);
            bool written = false;
            for (int guard = 0; guard < 5000 && !written; ++guard) {
                const Edge edge = cycle();
                written = edge.w;
            }
            if (!written) {
                error("write burst W timeout");
                clearInputs();
                return false;
            }
        }
        p.wvalid = false;
        p.wdata = 0;
        p.wstrb = 0;
        p.wlast = false;

        for (int guard = 0; guard < 5000; ++guard) {
            p.bready = true;
            const Edge edge = cycle();
            if (!edge.b) {
                continue;
            }
            p.bready = false;
            if (edge.bid != id) {
                error("write burst BID mismatch");
                return false;
            }
            if (edge.bresp != grx930::dramsys::AxiTlmBridge::kRespOkay) {
                error("write burst non-OKAY B response");
                return false;
            }
            return true;
        }
        error("write burst B timeout");
        clearInputs();
        return false;
    }

    bool readBurst(std::uint32_t id, std::uint64_t addr, unsigned len,
                   const std::array<std::uint8_t, 64>& expected)
    {
        grx930::dramsys::AxiSlavePins& p = bridge.pins;
        clearInputs();
        p.arvalid = true;
        p.arid = id;
        p.araddr = addr;
        p.arlen = static_cast<std::uint8_t>(len);
        p.arsize = 3;
        p.arburst = 1;
        bool accepted = false;
        for (int guard = 0; guard < 5000 && !accepted; ++guard) {
            const Edge edge = cycle();
            accepted = edge.ar;
        }
        if (!accepted) {
            error("read burst AR timeout");
            clearInputs();
            return false;
        }
        p.arvalid = false;

        p.rready = true;
        const unsigned beats = len + 1u;
        std::array<std::uint8_t, 64> got{};
        for (unsigned beat = 0; beat < beats; ++beat) {
            bool received = false;
            for (int guard = 0; guard < 5000 && !received; ++guard) {
                const Edge edge = cycle();
                if (!edge.r) {
                    continue;
                }
                received = true;
                if (edge.rid != id) {
                    error("read burst RID mismatch");
                    p.rready = false;
                    return false;
                }
                const bool expectedLast = (beat + 1u == beats);
                if (edge.rlast != expectedLast) {
                    error("read burst RLAST mismatch");
                    p.rready = false;
                    return false;
                }
                if (edge.rresp != grx930::dramsys::AxiTlmBridge::kRespOkay) {
                    error("read burst non-OKAY RRESP");
                    p.rready = false;
                    return false;
                }
                for (std::size_t byte = 0; byte < 8; ++byte) {
                    got[beat * 8 + byte] = static_cast<std::uint8_t>(
                        (edge.rdata >> (byte * 8)) & 0xffu);
                }
            }
            if (!received) {
                error("read burst R timeout");
                clearInputs();
                return false;
            }
        }
        p.rready = false;

        for (std::size_t i = 0; i < beats * 8u; ++i) {
            if (got[i] != expected[i]) {
                error("read burst data mismatch");
                return false;
            }
        }
        return true;
    }


    static std::uint64_t packBeat(const std::vector<std::uint8_t>& data,
                                  unsigned beat)
    {
        std::uint64_t value = 0;
        for (std::size_t byte = 0; byte < 8; ++byte) {
            value |= static_cast<std::uint64_t>(data[beat * 8 + byte])
                     << (byte * 8);
        }
        return value;
    }

    bool writeBurstVec(std::uint32_t id, std::uint64_t addr,
                       const std::vector<std::uint8_t>& data,
                       const std::vector<std::uint8_t>& strobes)
    {
        if (data.empty() || (data.size() % 8u) != 0u ||
            data.size() > 256u * 8u || strobes.size() < data.size() / 8u) {
            error("invalid vector write burst request");
            return false;
        }
        const unsigned beats = static_cast<unsigned>(data.size() / 8u);
        grx930::dramsys::AxiSlavePins& p = bridge.pins;
        clearInputs();
        p.awvalid = true;
        p.awid = id;
        p.awaddr = addr;
        p.awlen = static_cast<std::uint8_t>(beats - 1u);
        p.awsize = 3;
        p.awburst = 1;
        bool accepted = false;
        for (int guard = 0; guard < 5000 && !accepted; ++guard) {
            const Edge edge = cycle();
            accepted = edge.aw;
        }
        if (!accepted) {
            error("vector write burst AW timeout");
            clearInputs();
            return false;
        }
        p.awvalid = false;

        for (unsigned beat = 0; beat < beats; ++beat) {
            p.wvalid = true;
            p.wdata = packBeat(data, beat);
            p.wstrb = strobes[beat];
            p.wlast = (beat + 1u == beats);
            bool written = false;
            for (int guard = 0; guard < 5000 && !written; ++guard) {
                const Edge edge = cycle();
                written = edge.w;
            }
            if (!written) {
                error("vector write burst W timeout");
                clearInputs();
                return false;
            }
        }
        p.wvalid = false;
        p.wdata = 0;
        p.wstrb = 0;
        p.wlast = false;

        for (int guard = 0; guard < 5000; ++guard) {
            p.bready = true;
            const Edge edge = cycle();
            if (!edge.b) {
                continue;
            }
            p.bready = false;
            if (edge.bid != id) {
                error("vector write burst BID mismatch");
                clearInputs();
                return false;
            }
            if (edge.bresp != grx930::dramsys::AxiTlmBridge::kRespOkay) {
                error("vector write burst non-OKAY B response");
                clearInputs();
                return false;
            }
            return true;
        }
        error("vector write burst B timeout");
        clearInputs();
        return false;
    }

    bool readBurstVec(std::uint32_t id, std::uint64_t addr, std::size_t bytes,
                      std::vector<std::uint8_t>& got)
    {
        if (bytes == 0 || (bytes % 8u) != 0u || bytes > 256u * 8u) {
            error("invalid vector read burst request");
            return false;
        }
        const unsigned beats = static_cast<unsigned>(bytes / 8u);
        got.assign(bytes, 0);
        grx930::dramsys::AxiSlavePins& p = bridge.pins;
        clearInputs();
        p.arvalid = true;
        p.arid = id;
        p.araddr = addr;
        p.arlen = static_cast<std::uint8_t>(beats - 1u);
        p.arsize = 3;
        p.arburst = 1;
        bool accepted = false;
        for (int guard = 0; guard < 5000 && !accepted; ++guard) {
            const Edge edge = cycle();
            accepted = edge.ar;
        }
        if (!accepted) {
            error("vector read burst AR timeout");
            clearInputs();
            return false;
        }
        p.arvalid = false;
        p.rready = true;
        for (unsigned beat = 0; beat < beats; ++beat) {
            bool received = false;
            for (int guard = 0; guard < 5000 && !received; ++guard) {
                const Edge edge = cycle();
                if (!edge.r) {
                    continue;
                }
                received = true;
                if (edge.rid != id) {
                    error("vector read burst RID mismatch");
                    p.rready = false;
                    clearInputs();
                    return false;
                }
                const bool expectedLast = (beat + 1u == beats);
                if (edge.rlast != expectedLast) {
                    error("vector read burst RLAST mismatch");
                    p.rready = false;
                    clearInputs();
                    return false;
                }
                if (edge.rresp != grx930::dramsys::AxiTlmBridge::kRespOkay) {
                    error("vector read burst non-OKAY RRESP");
                    p.rready = false;
                    clearInputs();
                    return false;
                }
                for (std::size_t byte = 0; byte < 8; ++byte) {
                    got[beat * 8 + byte] = static_cast<std::uint8_t>(
                        (edge.rdata >> (byte * 8)) & 0xffu);
                }
            }
            if (!received) {
                error("vector read burst R timeout");
                clearInputs();
                return false;
            }
        }
        p.rready = false;
        return true;
    }

    void runSplitBurstTests()
    {
        constexpr std::uint64_t kSplitBase = 0x30000;
        constexpr std::size_t kLineBytes = 64;
        constexpr std::size_t kSplitLines = 4;
        constexpr std::size_t kSplitBytes = kSplitLines * kLineBytes;
        std::vector<std::uint8_t> model(kSplitBytes);
        for (std::size_t line = 0; line < kSplitLines; ++line) {
            const auto pattern = makePattern(60 + line);
            for (std::size_t byte = 0; byte < kLineBytes; ++byte) {
                model[line * kLineBytes + byte] = pattern[byte];
            }
            writeBurst(200 + static_cast<std::uint32_t>(line),
                       kSplitBase + line * kLineBytes, 7, pattern,
                       kAllStrobes);
        }

        auto makeVec = [](std::size_t bytes, std::size_t seed) {
            std::vector<std::uint8_t> data(bytes);
            for (std::size_t i = 0; i < bytes; ++i) {
                data[i] = static_cast<std::uint8_t>(
                    (seed * 37u + i * 13u + (i >> 3) * 7u) & 0xffu);
            }
            return data;
        };
        auto applyToModel = [&](std::size_t offset,
                                const std::vector<std::uint8_t>& data,
                                const std::vector<std::uint8_t>& strobes) {
            for (std::size_t beat = 0; beat < strobes.size(); ++beat) {
                for (std::size_t byte = 0; byte < 8; ++byte) {
                    if ((strobes[beat] & (1u << byte)) != 0u) {
                        model[offset + beat * 8 + byte] =
                            data[beat * 8 + byte];
                    }
                }
            }
        };
        auto checkRead = [&](std::uint32_t id, std::size_t offset,
                             std::size_t bytes, const char* label) {
            std::vector<std::uint8_t> got;
            if (!readBurstVec(id, kSplitBase + offset, bytes, got)) {
                return;
            }
            const std::vector<std::uint8_t> expected(
                model.begin() + static_cast<std::ptrdiff_t>(offset),
                model.begin() + static_cast<std::ptrdiff_t>(offset + bytes));
            if (got != expected) {
                error(std::string("split read mismatch: ") + label);
            }
        };
        auto checkFull = [&](std::uint32_t id, const char* label) {
            checkRead(id, 0, kSplitBytes, label);
        };

        // Non-power-of-two 5-beat read crossing a 64-byte line boundary.
        checkRead(210, 0x38, 40, "5-beat line-crossing read");
        // 3-beat read starting 4 bytes past an 8-byte boundary and crossing a line.
        checkRead(211, 0x3C, 24, "3-beat unaligned line-crossing read");
        // 12-beat read across the last two lines.
        checkRead(212, 0x88, 96, "12-beat multi-line read");

        // 5-beat write with a partial last beat (same shape as the NPU C write).
        std::vector<std::uint8_t> data5 = makeVec(40, 1);
        const std::vector<std::uint8_t> strb5 = {
            0x0f, 0xf0, 0xaa, 0x55, 0x0f};
        if (writeBurstVec(220, kSplitBase + 0x38, data5, strb5)) {
            applyToModel(0x38, data5, strb5);
            checkFull(221, "5-beat strobed line-crossing write");
        }

        // 3-beat write at an address unaligned to 8 bytes, crossing a line.
        std::vector<std::uint8_t> data3 = makeVec(24, 2);
        const std::vector<std::uint8_t> strb3 = {0x81, 0x3c, 0x0f};
        if (writeBurstVec(222, kSplitBase + 0x7C, data3, strb3)) {
            applyToModel(0x7C, data3, strb3);
            checkFull(223, "3-beat unaligned strobed write");
        }

        // 17-beat write with a partial last beat across multiple lines.
        std::vector<std::uint8_t> data17 = makeVec(17 * 8, 3);
        std::vector<std::uint8_t> strb17(17, 0xff);
        strb17[4] = 0x5a;
        strb17[12] = 0xa5;
        strb17[16] = 0x0f;
        if (writeBurstVec(224, kSplitBase + 0x20, data17, strb17)) {
            applyToModel(0x20, data17, strb17);
            checkFull(225, "17-beat strobed multi-line write");
        }

        // 12-beat write across the last two lines with mixed strobes.
        std::vector<std::uint8_t> data12 = makeVec(12 * 8, 4);
        std::vector<std::uint8_t> strb12(12, 0xff);
        for (std::size_t beat = 0; beat < strb12.size(); ++beat) {
            strb12[beat] = static_cast<std::uint8_t>(0x3c ^ (beat * 17u));
        }
        strb12[11] = 0x0f;
        if (writeBurstVec(226, kSplitBase + 0x88, data12, strb12)) {
            applyToModel(0x88, data12, strb12);
            checkFull(227, "12-beat strobed multi-line write");
        }

        // 32-beat write and read over four aligned 64-byte lines.
        constexpr std::uint64_t kLongBase = 0x30400;
        constexpr std::size_t kLongBytes = 32 * 8;
        std::vector<std::uint8_t> longData = makeVec(kLongBytes, 5);
        std::vector<std::uint8_t> longStrb(32, 0xff);
        if (writeBurstVec(230, kLongBase, longData, longStrb)) {
            std::vector<std::uint8_t> got;
            if (readBurstVec(231, kLongBase, kLongBytes, got) &&
                got != longData) {
                error("32-beat multi-line write/read mismatch");
            }
        }
    }


    void runConcurrentSplitReadTests()
    {
        struct SplitReadReq
        {
            std::uint32_t id = 0;
            std::uint64_t addr = 0;
            std::uint32_t beats = 0;
            std::vector<std::uint8_t> data;
            std::vector<std::uint8_t> got;
            bool arDone = false;
            bool done = false;
        };
        constexpr std::size_t kReqCount = 4;
        std::array<SplitReadReq, kReqCount> reqs{};
        // Slow rows first, then two row-hit bursts in the open row. Req 3 has
        // a different ID from req 0; req 2 reuses req 0's ID and is shorter,
        // so a wrong same-ID order shows up as an RLAST and data mismatch.
        reqs[0].id = 3;
        reqs[0].addr = 0x4000;
        reqs[0].beats = 17; // 3 lines
        reqs[1].id = 4;
        reqs[1].addr = 0x6000;
        reqs[1].beats = 12; // 2 lines
        reqs[2].id = 3;
        reqs[2].addr = 0x10100;
        reqs[2].beats = 12; // 2 lines
        reqs[3].id = 5;
        reqs[3].addr = 0x10000;
        reqs[3].beats = 12; // 2 lines

        auto makeVec = [](std::size_t bytes, std::size_t seed) {
            std::vector<std::uint8_t> data(bytes);
            for (std::size_t i = 0; i < bytes; ++i) {
                data[i] = static_cast<std::uint8_t>(
                    (seed * 53u + i * 29u + (i >> 3) * 11u) & 0xffu);
            }
            return data;
        };
        for (std::size_t i = 0; i < kReqCount; ++i) {
            reqs[i].data = makeVec(reqs[i].beats * 8u, 70 + i);
            reqs[i].got.assign(reqs[i].data.size(), 0);
        }

        // Write slow regions first and the open-row bursts last.
        for (std::size_t i = 0; i < kReqCount; ++i) {
            std::vector<std::uint8_t> strobes(reqs[i].beats, 0xff);
            writeBurstVec(240 + static_cast<std::uint32_t>(i), reqs[i].addr,
                          reqs[i].data, strobes);
        }

        grx930::dramsys::AxiSlavePins& p = bridge.pins;
        clearInputs();
        std::size_t nextAr = 0;
        const std::uint64_t issueStart = cycles;
        while (nextAr < kReqCount) {
            p.arvalid = true;
            p.arid = reqs[nextAr].id;
            p.araddr = reqs[nextAr].addr;
            p.arlen = static_cast<std::uint8_t>(reqs[nextAr].beats - 1u);
            p.arsize = 3;
            p.arburst = 1;
            const Edge edge = cycle();
            if (edge.ar) {
                reqs[nextAr].arDone = true;
                ++nextAr;
            }
            if (cycles - issueStart > 1000) {
                error("concurrent split read AR issue timeout");
                clearInputs();
                return;
            }
        }
        p.arvalid = false;

        p.rready = true;
        std::vector<std::size_t> completionOrder;
        int active = -1;
        std::size_t activeBeat = 0;
        const std::uint64_t drainStart = cycles;
        while (completionOrder.size() < kReqCount) {
            const Edge edge = cycle();
            if (!edge.r) {
                if (cycles - drainStart > 20000) {
                    error("concurrent split read drain timeout");
                    break;
                }
                continue;
            }
            if (edge.rresp != grx930::dramsys::AxiTlmBridge::kRespOkay) {
                error("concurrent split read returned non-OKAY RRESP");
            }
            if (active < 0) {
                int found = -1;
                for (std::size_t i = 0; i < kReqCount; ++i) {
                    if (reqs[i].arDone && !reqs[i].done &&
                        reqs[i].id == edge.rid) {
                        found = static_cast<int>(i);
                        break;
                    }
                }
                if (found < 0) {
                    error("concurrent split read R beat for an unknown ID");
                    p.rready = false;
                    clearInputs();
                    return;
                }
                active = found;
                activeBeat = 0;
            } else if (edge.rid != reqs[active].id) {
                error("concurrent split read interleaved different read IDs");
                p.rready = false;
                clearInputs();
                return;
            }

            SplitReadReq& req = reqs[active];
            if (activeBeat < req.beats) {
                for (std::size_t byte = 0; byte < 8; ++byte) {
                    const std::size_t offset = activeBeat * 8u + byte;
                    req.got[offset] = static_cast<std::uint8_t>(
                        (edge.rdata >> (byte * 8)) & 0xffu);
                }
            } else {
                error("concurrent split read received an extra R beat");
            }

            const bool expectedLast =
                (activeBeat + 1u == static_cast<std::size_t>(req.beats));
            if (edge.rlast != expectedLast) {
                error("concurrent split read RLAST mismatch");
            }
            if (edge.rlast) {
                if (req.got != req.data) {
                    error("concurrent split read data mismatch");
                }
                req.done = true;
                completionOrder.push_back(static_cast<std::size_t>(active));
                active = -1;
                activeBeat = 0;
            } else {
                ++activeBeat;
            }
        }
        p.rready = false;

        for (std::size_t i = 0; i < kReqCount; ++i) {
            if (!reqs[i].arDone || !reqs[i].done) {
                error("concurrent split read did not complete every burst");
            }
        }

        auto orderOf = [&](std::size_t idx) {
            for (std::size_t i = 0; i < completionOrder.size(); ++i) {
                if (completionOrder[i] == idx) {
                    return i;
                }
            }
            return completionOrder.size();
        };
        const std::size_t orderReq0 = orderOf(0);
        const std::size_t orderReq2 = orderOf(2);
        if (!(orderReq0 < orderReq2)) {
            error("same-ID split reads completed out of issue order");
        }
        bool differentIdOutOfOrder = false;
        for (std::size_t i = 0; i < completionOrder.size(); ++i) {
            for (std::size_t j = i + 1; j < completionOrder.size(); ++j) {
                const std::size_t completedFirst = completionOrder[i];
                const std::size_t completedLater = completionOrder[j];
                if (completedFirst > completedLater &&
                    reqs[completedFirst].id != reqs[completedLater].id) {
                    differentIdOutOfOrder = true;
                }
            }
        }
        if (!differentIdOutOfOrder) {
            error("no out-of-order completion across different split-burst IDs");
        }

        std::cout << "[tb] concurrent_split_completion_order=";
        for (std::size_t i = 0; i < completionOrder.size(); ++i) {
            if (i != 0) {
                std::cout << ",";
            }
            std::cout << "req" << completionOrder[i] << "/id"
                      << reqs[completionOrder[i]].id;
        }
        std::cout << "\n";
        std::cout << "[tb] concurrent_split_same_id_order="
                  << (orderReq0 < orderReq2 ? "ordered" : "VIOLATION")
                  << " out_of_order_different_ids="
                  << (differentIdOutOfOrder ? "yes" : "no") << "\n";
    }


    void runConcurrentSplitWriteTests()
    {
        struct SplitWriteReq
        {
            std::uint32_t id = 0;
            std::uint64_t addr = 0;
            std::uint32_t beats = 0;
            std::size_t lines = 0;
            std::vector<std::uint8_t> data;
            std::vector<std::uint8_t> expected;
            bool awDone = false;
            bool wDone = false;
            bool bDone = false;
        };
        constexpr std::size_t kReqCount = 4;
        std::array<SplitWriteReq, kReqCount> reqs{};
        // All four writes stay outstanding together. Req 1 reuses req 0's ID
        // and hits an open row, so its chunks complete before req 0's slow
        // row. Req 2 hits a different open bank and completes between req 1
        // and req 0. The bridge must hold req 1's B until older req 0 is
        // served, which lets req 2's different ID pass first.
        reqs[0].id = 6;
        reqs[0].addr = 0x40004000;
        reqs[0].beats = 17; // 3 lines, bank 1 closed row
        reqs[0].lines = 3;
        reqs[1].id = 6;
        reqs[1].addr = 0x10100;
        reqs[1].beats = 9; // 2 lines, bank 0 open row, same ID as req 0
        reqs[1].lines = 2;
        reqs[2].id = 7;
        reqs[2].addr = 0x80006000;
        reqs[2].beats = 9; // 2 lines, bank 2 open row
        reqs[2].lines = 2;
        reqs[3].id = 8;
        reqs[3].addr = 0xC0004000;
        reqs[3].beats = 9; // 2 lines, bank 3 closed row
        reqs[3].lines = 2;

        auto makeVec = [](std::size_t bytes, std::size_t seed) {
            std::vector<std::uint8_t> data(bytes);
            for (std::size_t i = 0; i < bytes; ++i) {
                data[i] = static_cast<std::uint8_t>(
                    (seed * 59u + i * 31u + (i >> 3) * 13u) & 0xffu);
            }
            return data;
        };
        for (std::size_t i = 0; i < kReqCount; ++i) {
            reqs[i].data = makeVec(reqs[i].beats * 8u, 90 + i);
            reqs[i].expected.assign(reqs[i].lines * 64u, 0xD3u);
            for (std::size_t b = 0; b < reqs[i].data.size(); ++b) {
                reqs[i].expected[b] = reqs[i].data[b];
            }
        }

        // Preload all footprint lines with a sentinel so readback checks both
        // the split chunks and untouched bytes. Slow regions are written
        // first and the open-row pair last.
        const std::vector<std::uint8_t> sentinel(64, 0xD3u);
        const std::vector<std::uint8_t> allStrobes(8, 0xffu);
        for (std::size_t i = 0; i < kReqCount; ++i) {
            for (std::size_t line = 0; line < reqs[i].lines; ++line) {
                writeBurstVec(250 + static_cast<std::uint32_t>(i * 4 + line),
                              reqs[i].addr + line * 64u, sentinel,
                              allStrobes);
            }
        }

        // Moving banks 1 and 3 to other rows makes req 0 and req 3 miss;
        // banks 0 and 2 keep the req 1 and req 2 rows open.
        writeBurstVec(260, 0x40006000ULL, sentinel, allStrobes);
        writeBurstVec(261, 0xC0006000ULL, sentinel, allStrobes);

        grx930::dramsys::AxiSlavePins& p = bridge.pins;
        clearInputs();
        std::size_t nextAw = 0;
        const std::uint64_t issueStart = cycles;
        while (nextAw < kReqCount) {
            p.awvalid = true;
            p.awid = reqs[nextAw].id;
            p.awaddr = reqs[nextAw].addr;
            p.awlen = static_cast<std::uint8_t>(reqs[nextAw].beats - 1u);
            p.awsize = 3;
            p.awburst = 1;
            const Edge edge = cycle();
            if (edge.aw) {
                reqs[nextAw].awDone = true;
                ++nextAw;
            }
            if (cycles - issueStart > 1000) {
                error("concurrent split write AW issue timeout");
                clearInputs();
                return;
            }
        }
        p.awvalid = false;

        for (std::size_t i = 0; i < kReqCount; ++i) {
            for (std::uint32_t beat = 0; beat < reqs[i].beats; ++beat) {
                p.wvalid = true;
                p.wdata = packBeat(reqs[i].data, beat);
                p.wstrb = 0xff;
                p.wlast = (beat + 1u == reqs[i].beats);
                bool written = false;
                for (int guard = 0; guard < 5000 && !written; ++guard) {
                    const Edge edge = cycle();
                    written = edge.w;
                }
                if (!written) {
                    error("concurrent split write W timeout");
                    clearInputs();
                    return;
                }
            }
            reqs[i].wDone = true;
        }
        p.wvalid = false;
        p.wdata = 0;
        p.wstrb = 0;
        p.wlast = false;

        p.bready = true;
        std::vector<std::size_t> completionOrder;
        std::vector<std::uint32_t> rawBidOrder;
        const std::uint64_t drainStart = cycles;
        while (completionOrder.size() < kReqCount) {
            const Edge edge = cycle();
            if (!edge.b) {
                if (cycles - drainStart > 20000) {
                    error("concurrent split write B drain timeout");
                    break;
                }
                continue;
            }
            if (edge.bresp != grx930::dramsys::AxiTlmBridge::kRespOkay) {
                error("concurrent split write returned non-OKAY BRESP");
            }
            rawBidOrder.push_back(edge.bid);
            int found = -1;
            for (std::size_t i = 0; i < kReqCount; ++i) {
                if (reqs[i].awDone && reqs[i].wDone && !reqs[i].bDone &&
                    reqs[i].id == edge.bid) {
                    found = static_cast<int>(i);
                    break;
                }
            }
            if (found < 0) {
                error("concurrent split write B for an unknown ID");
                p.bready = false;
                clearInputs();
                return;
            }
            reqs[found].bDone = true;
            completionOrder.push_back(static_cast<std::size_t>(found));
        }
        p.bready = false;

        for (std::size_t i = 0; i < kReqCount; ++i) {
            if (!reqs[i].awDone || !reqs[i].wDone || !reqs[i].bDone) {
                error("concurrent split write did not complete every burst");
                continue;
            }
            std::vector<std::uint8_t> got;
            const std::size_t bytes = reqs[i].lines * 64u;
            if (!readBurstVec(300 + static_cast<std::uint32_t>(i),
                              reqs[i].addr, bytes, got)) {
                continue;
            }
            if (got != reqs[i].expected) {
                error("concurrent split write readback mismatch");
            }
        }

        auto orderOf = [&](std::size_t idx) {
            for (std::size_t i = 0; i < completionOrder.size(); ++i) {
                if (completionOrder[i] == idx) {
                    return i;
                }
            }
            return completionOrder.size();
        };
        const std::size_t orderReq0 = orderOf(0);
        const std::size_t orderReq1 = orderOf(1);
        if (!(orderReq0 < orderReq1)) {
            error("same-ID split writes completed out of issue order");
        }
        bool differentIdOutOfOrder = false;
        for (std::size_t i = 0; i < completionOrder.size(); ++i) {
            for (std::size_t j = i + 1; j < completionOrder.size(); ++j) {
                const std::size_t completedFirst = completionOrder[i];
                const std::size_t completedLater = completionOrder[j];
                if (completedFirst > completedLater &&
                    reqs[completedFirst].id != reqs[completedLater].id) {
                    differentIdOutOfOrder = true;
                }
            }
        }
        if (!differentIdOutOfOrder) {
            error("no out-of-order completion across different split-write IDs");
        }

        // DRAMSys completes req 1, then req 2, then req 0. With the same-ID
        // block, req 2's different ID is served before the first pair ID.
        // Without the block, req 1's pair ID would be served before req 2.
        const std::uint32_t pairId = reqs[0].id;
        std::size_t differentIdsBeforePair = 0;
        bool pairSeen = false;
        for (const std::uint32_t bid : rawBidOrder) {
            if (bid == pairId) {
                pairSeen = true;
            } else if (!pairSeen) {
                ++differentIdsBeforePair;
            }
        }
        if (differentIdsBeforePair < 1) {
            error("same-ID split write B response jumped ahead of "
                  "different-ID response");
        }

        std::cout << "[tb] concurrent_split_write_completion_order=";
        for (std::size_t i = 0; i < completionOrder.size(); ++i) {
            if (i != 0) {
                std::cout << ",";
            }
            std::cout << "req" << completionOrder[i] << "/id"
                      << reqs[completionOrder[i]].id;
        }
        std::cout << " raw_bids=";
        for (std::size_t i = 0; i < rawBidOrder.size(); ++i) {
            if (i != 0) {
                std::cout << ",";
            }
            std::cout << rawBidOrder[i];
        }
        std::cout << "\n";
        std::cout << "[tb] concurrent_split_write_same_id_order="
                  << (orderReq0 < orderReq1 ? "ordered" : "VIOLATION")
                  << " out_of_order_different_ids="
                  << (differentIdOutOfOrder ? "yes" : "no")
                  << " different_ids_before_pair=" << differentIdsBeforePair
                  << "\n";
    }

    void runSizeAndStrobeTests()
    {
        auto lineA = makePattern(20);
        auto lineB = makePattern(21);
        writeBurst(100, kSizeLineA, 7, lineA, kAllStrobes);
        writeBurst(101, kSizeLineB, 7, lineB, kAllStrobes);

        auto burstA0 = makePattern(22);
        const std::array<std::uint8_t, 8> strbA0 = {
            0x0f, 0xaa, 0x01, 0x00, 0, 0, 0, 0};
        writeBurst(102, kSizeLineA, 3, burstA0, strbA0);
        applyStrobedWrite(lineA, 0, burstA0, strbA0, 4);
        readBurst(103, kSizeLineA, 3, sliceLine(lineA, 0, 32));

        auto burstA1 = makePattern(23);
        const std::array<std::uint8_t, 8> strbA1 = {
            0xf0, 0x0f, 0x55, 0x80, 0, 0, 0, 0};
        writeBurst(104, kSizeLineA + 32, 3, burstA1, strbA1);
        applyStrobedWrite(lineA, 32, burstA1, strbA1, 4);
        readBurst(105, kSizeLineA, 7, lineA);

        auto burstB0 = makePattern(24);
        const std::array<std::uint8_t, 8> strbB0 = {
            0x3c, 0, 0, 0, 0, 0, 0, 0};
        writeBurst(106, kSizeLineB, 0, burstB0, strbB0);
        applyStrobedWrite(lineB, 0, burstB0, strbB0, 1);

        auto burstB1 = makePattern(25);
        const std::array<std::uint8_t, 8> strbB1 = {
            0x81, 0, 0, 0, 0, 0, 0, 0};
        writeBurst(107, kSizeLineB + 24, 0, burstB1, strbB1);
        applyStrobedWrite(lineB, 24, burstB1, strbB1, 1);

        auto burstB2 = makePattern(26);
        writeBurst(108, kSizeLineB + 56, 0, burstB2, kAllStrobes);
        applyStrobedWrite(lineB, 56, burstB2, kAllStrobes, 1);
        readBurst(109, kSizeLineB, 7, lineB);
        readBurst(110, kSizeLineB, 0, sliceLine(lineB, 0, 8));
        readBurst(111, kSizeLineB + 24, 0, sliceLine(lineB, 24, 8));
        readBurst(112, kSizeLineB + 56, 0, sliceLine(lineB, 56, 8));

        auto burstA2 = makePattern(27);
        const std::array<std::uint8_t, 8> strbA2 = {
            0x01, 0x80, 0x00, 0xff, 0x0f, 0xf0, 0xaa, 0x55};
        writeBurst(113, kSizeLineA, 7, burstA2, strbA2);
        applyStrobedWrite(lineA, 0, burstA2, strbA2, 8);
        readBurst(114, kSizeLineA, 7, lineA);
        readBurst(115, kSizeLineA, 3, sliceLine(lineA, 0, 32));
        readBurst(116, kSizeLineA + 32, 3, sliceLine(lineA, 32, 32));
    }

    void run()
    {
        initRequests();
        runWritePhase();
        runReadPhase();
        const std::uint64_t errorsBeforeSizes = errorCount;
        runSizeAndStrobeTests();
        std::cout << "[tb] size_and_strobe_tests="
                  << (errorCount == errorsBeforeSizes && bridge.ok ? "PASS" : "FAIL")
                  << "\n";
        const std::uint64_t errorsBeforeSplit = errorCount;
        runSplitBurstTests();
        std::cout << "[tb] split_burst_tests="
                  << (errorCount == errorsBeforeSplit && bridge.ok ? "PASS" : "FAIL")
                  << "\n";
        const std::uint64_t errorsBeforeConcurrent = errorCount;
        runConcurrentSplitReadTests();
        std::cout << "[tb] concurrent_split_order_tests="
                  << (errorCount == errorsBeforeConcurrent && bridge.ok ? "PASS" : "FAIL")
                  << "\n";
        const std::uint64_t errorsBeforeConcurrentWrite = errorCount;
        runConcurrentSplitWriteTests();
        std::cout << "[tb] concurrent_split_write_tests="
                  << (errorCount == errorsBeforeConcurrentWrite && bridge.ok ? "PASS" : "FAIL")
                  << "\n";

        bool dataOk = true;
        for (std::size_t i = 0; i < kNumTx; ++i) {
            if (!reads[i].done || reads[i].got != reads[i].expected) {
                dataOk = false;
                error("read data mismatch for ID " + std::to_string(reads[i].id));
            }
        }

        bool outOfOrder = false;
        for (std::size_t i = 0; i < readCompletionOrder.size(); ++i) {
            if (readCompletionOrder[i] != i) {
                outOfOrder = true;
                break;
            }
        }
        if (!outOfOrder) {
            error("no out-of-order read responses observed");
        }
        if (arStallCycles == 0) {
            error("bridge did not backpressure AR when read slots were full");
        }
        if (awStallCycles == 0) {
            error("bridge did not backpressure AW when write slots were full");
        }
        if (rStallCycles == 0) {
            error("test did not apply RREADY backpressure");
        }
        if (bStallCycles == 0) {
            error("test did not apply BREADY backpressure");
        }
        if (wGapCycles == 0) {
            error("test did not insert WVALID gaps");
        }
        if (!bridge.ok) {
            error("bridge reported an internal error");
        }

        for (std::size_t i = 0; i < kNumTx; ++i) {
            const WriteReq& w = writes[i];
            std::cout << "[tb] write id=" << w.id << " addr=0x" << std::hex
                      << w.addr << std::dec << " bresp="
                      << static_cast<int>(w.bresp) << " latency_cycles="
                      << (w.bCycle - w.awCycle) << "\n";
        }
        for (std::size_t i = 0; i < kNumTx; ++i) {
            const ReadReq& r = reads[i];
            std::cout << "[tb] read id=" << r.id << " addr=0x" << std::hex
                      << r.addr << std::dec << " rresp="
                      << static_cast<int>(r.rresp) << " latency_cycles="
                      << (r.doneCycle - r.issueCycle) << " data="
                      << (r.got == r.expected ? "match" : "MISMATCH") << "\n";
        }
        std::cout << "[tb] read_completion_order=";
        for (std::size_t i = 0; i < readCompletionOrder.size(); ++i) {
            if (i != 0) {
                std::cout << ",";
            }
            std::cout << readCompletionOrder[i];
        }
        std::cout << "\n";
        std::cout << "[tb] backpressure ar_stall_cycles=" << arStallCycles
                  << " aw_stall_cycles=" << awStallCycles
                  << " r_stall_cycles=" << rStallCycles
                  << " b_stall_cycles=" << bStallCycles
                  << " w_gap_cycles=" << wGapCycles << "\n";
        std::cout << "[tb] out_of_order=" << (outOfOrder ? "yes" : "no")
                  << " data=" << (dataOk ? "match" : "MISMATCH")
                  << " axi_clock_period_ns="
                  << kClockPeriod.to_seconds() * 1e9
                  << " cycles=" << cycles << " sim_time=" << sc_time_stamp()
                  << "\n";
        if (ok) {
            std::cout << "[tb] PASS\n";
        } else {
            std::cout << "[tb] FAIL\n";
        }
        sc_stop();
    }
};

} // namespace

int sc_main(int argc, char** argv)
{
    const std::string configPath =
        argc > 1 ? argv[1] : "configs/ddr4-bridge-smoke.json";
    try {
        auto config = DRAMSys::Config::from_path(configPath);
        DRAMSys::DRAMSys memory("dramSys", config);
        auto storage = std::make_unique<DRAMSys::PhysicalStorage>(memory.memorySize());
        memory.setBackingStore(storage->data());
        std::cout << "[tb] config=" << configPath
                  << " memorySize=" << memory.memorySize() << " bytes\n";

        BridgeTest test("test");
        test.bridge.tlmSocket.bind(memory.tSocket);
        sc_start();
        if (!test.ok) {
            std::cerr << "[tb] FAIL\n";
            return 1;
        }
        return 0;
    } catch (const std::exception& e) {
        std::cerr << "[tb] FAIL exception: " << e.what() << "\n";
        return 2;
    }
}
