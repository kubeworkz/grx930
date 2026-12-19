// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Gridworkz
//
// SoC-level smoke test: GRX930 Verilator SoC + AxiTlmBridge + public DDR4
// DRAMSys config. The SoC DDR master pins drive the bridge, and the bridge's
// TLM socket connects to DRAMSys. Firmware is loaded into the DRAMSys backing
// store; DDR reads and writes cross the real SoC fabric into DRAMSys.
//
// Two modes are supported:
// - cpu: CPU firmware reads inputs, writes outputs, and exercises partial strobes.
// - npu: CPU firmware launches a 3x3x12 INT8 NPU GEMM. A/B live in DRAMSys
//   backing memory; the harness checks C and both 64-byte-split NPU DMA bursts.

#include "axi_tlm_bridge.h"
#include "Vc930_soc_axi_verilator.h"

#include <DRAMSys/common/PhysicalStorage.h>
#include <DRAMSys/configuration/json/DRAMSysConfiguration.h>

#include <systemc>
#include <verilated.h>

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iostream>
#include <memory>
#include <sstream>
#include <string>
#include <vector>

using namespace sc_core;

namespace
{

constexpr std::size_t kMemoryBytes = 65536;
constexpr std::uint32_t kInputAddr = 0x9000;
constexpr std::uint32_t kOutputAddr = 0x8800;
constexpr std::uint32_t kByteAddr = 0x8F40;
constexpr std::uint32_t kWordAddr = 0x8F48;
constexpr std::uint32_t kResultAddr = 0x8F00;
constexpr std::uint64_t kXorConst = 0x0123456789ABCDEFULL;
constexpr std::uint32_t kResultTag = 0x534F4353u; // "SOCS"
constexpr std::uint32_t kPassTag = 0x50415353u;   // "PASS"
constexpr std::uint32_t kWordValue = 0x5A5A1234u;
constexpr std::uint32_t kNpuRegionBase = 0xA000;
constexpr std::uint32_t kNpuRegionBytes = 0x100;
constexpr std::uint32_t kNpuAAddr = 0xA000;
constexpr std::uint32_t kNpuBAddr = 0xA030;
constexpr std::uint32_t kNpuCAddr = 0xA078;
constexpr std::uint32_t kNpuM = 3;
constexpr std::uint32_t kNpuN = 3;
constexpr std::uint32_t kNpuK = 12;
constexpr std::uint32_t kNpuResultAddr = 0x8F00;
constexpr std::uint32_t kNpuResultTag = 0x4E505547u; // "NPUG"
constexpr std::uint32_t kFailTag = 0x4641494Cu;      // "FAIL"
constexpr std::uint64_t kMaxCycles = 500000;
const sc_time kClockPeriod(10, SC_NS); // 100 MHz core clock

std::uint32_t load32(const std::uint8_t* mem, std::size_t addr)
{
    return static_cast<std::uint32_t>(mem[addr]) |
           (static_cast<std::uint32_t>(mem[addr + 1]) << 8) |
           (static_cast<std::uint32_t>(mem[addr + 2]) << 16) |
           (static_cast<std::uint32_t>(mem[addr + 3]) << 24);
}

std::uint64_t load64(const std::uint8_t* mem, std::size_t addr)
{
    return static_cast<std::uint64_t>(load32(mem, addr)) |
           (static_cast<std::uint64_t>(load32(mem, addr + 4)) << 32);
}

bool loadFirmwareHex(const std::string& path, std::uint8_t* mem,
                     std::size_t& bytesLoaded)
{
    std::ifstream in(path);
    if (!in) {
        std::cerr << "[soc-smoke] cannot open firmware " << path << "\n";
        return false;
    }
    std::uint32_t addr = 0;
    std::string line;
    bytesLoaded = 0;
    while (std::getline(in, line)) {
        std::istringstream iss(line);
        std::string tok;
        while (iss >> tok) {
            if (!tok.empty() && tok[0] == '@') {
                addr = static_cast<std::uint32_t>(
                    std::strtoul(tok.c_str() + 1, nullptr, 16));
                continue;
            }
            if (tok[0] == '/' || tok[0] == '#') {
                continue;
            }
            char* end = nullptr;
            const unsigned long value = std::strtoul(tok.c_str(), &end, 16);
            if (end == tok.c_str()) {
                continue;
            }
            if (addr >= kMemoryBytes) {
                std::cerr << "[soc-smoke] firmware exceeds memory\n";
                return false;
            }
            mem[addr++] = static_cast<std::uint8_t>(value & 0xffu);
            ++bytesLoaded;
        }
    }
    return bytesLoaded > 0;
}

void fillInputs(std::uint8_t* mem)
{
    for (std::size_t i = 0; i < 8; ++i) {
        const std::uint64_t value =
            0x1111222233334444ULL + i * 0x0101010101010101ULL;
        for (std::size_t b = 0; b < 8; ++b) {
            mem[kInputAddr + i * 8 + b] =
                static_cast<std::uint8_t>((value >> (b * 8)) & 0xffu);
        }
    }
}


std::int32_t signExtend8(std::uint8_t value)
{
    return (value & 0x80u) != 0u
               ? static_cast<std::int32_t>(value) - 256
               : static_cast<std::int32_t>(value);
}

void put32(std::uint8_t* mem, std::uint32_t addr, std::uint32_t value)
{
    mem[addr] = static_cast<std::uint8_t>(value & 0xffu);
    mem[addr + 1] = static_cast<std::uint8_t>((value >> 8) & 0xffu);
    mem[addr + 2] = static_cast<std::uint8_t>((value >> 16) & 0xffu);
    mem[addr + 3] = static_cast<std::uint8_t>((value >> 24) & 0xffu);
}

void fillNpuOperands(std::uint8_t* image, std::uint8_t* expected)
{
    // A/B/C share one 256-byte region. The sentinel fills bytes that the NPU
    // reads as padding or must leave untouched around the C write.
    std::memset(image + kNpuRegionBase, 0xE7, kNpuRegionBytes);
    for (std::uint32_t m = 0; m < kNpuM; ++m) {
        for (std::uint32_t k = 0; k < kNpuK; ++k) {
            const int value =
                static_cast<int>((m * 17u + k * 5u + 3u) % 11u) - 5;
            image[kNpuAAddr + m * kNpuK + k] =
                static_cast<std::uint8_t>(value & 0xff);
        }
    }
    for (std::uint32_t k = 0; k < kNpuK; ++k) {
        for (std::uint32_t n = 0; n < kNpuN; ++n) {
            const int value =
                static_cast<int>((k * 7u + n * 13u + 1u) % 9u) - 4;
            image[kNpuBAddr + k * kNpuN + n] =
                static_cast<std::uint8_t>(value & 0xff);
        }
    }

    std::memcpy(expected, image, kMemoryBytes);
    for (std::uint32_t m = 0; m < kNpuM; ++m) {
        for (std::uint32_t n = 0; n < kNpuN; ++n) {
            std::int32_t sum = 0;
            for (std::uint32_t k = 0; k < kNpuK; ++k) {
                const std::int32_t a =
                    signExtend8(image[kNpuAAddr + m * kNpuK + k]);
                const std::int32_t b =
                    signExtend8(image[kNpuBAddr + k * kNpuN + n]);
                sum += a * b;
            }
            put32(expected, kNpuCAddr + (m * kNpuN + n) * 4u,
                  static_cast<std::uint32_t>(sum));
        }
    }
}

enum class SmokeMode
{
    Cpu,
    Npu
};

class SocSmoke : public sc_module
{
public:
    grx930::dramsys::AxiTlmBridge bridge;
    Vc930_soc_axi_verilator& top;
    std::uint8_t* memory;
    bool ok = true;
    std::vector<std::uint8_t> expectedRegion;

    SocSmoke(const sc_module_name& name, Vc930_soc_axi_verilator& topModel,
             std::uint8_t* ddr, SmokeMode smokeMode)
        : sc_module(name), bridge("bridge"), top(topModel), memory(ddr),
          mode(smokeMode)
    {
        SC_THREAD(run);
    }

private:
    SmokeMode mode;
    std::uint64_t cycles = 0;
    std::uint64_t arFires = 0;
    std::uint64_t rBeats = 0;
    std::uint64_t awFires = 0;
    std::uint64_t wBeats = 0;
    std::uint64_t bFires = 0;
    std::uint64_t rErrors = 0;
    std::uint64_t bErrors = 0;
    std::uint64_t errorCount = 0;
    std::uint64_t npuArFires = 0;
    std::uint64_t npuAwFires = 0;
    std::uint64_t npuWBeats = 0;
    bool sawNpuARead = false;
    bool sawNpuBRead = false;
    bool sawNpuReadMultiBeat = false;
    bool sawNpuReadNonPow2 = false;
    bool sawNpuReadCross64 = false;
    bool sawNpuUnalignedRead = false;
    bool sawNpuCWrite = false;
    bool sawNpuCWriteNonPow2 = false;
    bool sawNpuCWriteCross64 = false;
    bool npuWriteActive = false;
    bool npuLastWriteSeen = false;
    bool npuLastWriteStrobeLow = false;
    bool debug = std::getenv("SOC_SMOKE_DEBUG") != nullptr;

    void error(const std::string& message)
    {
        ok = false;
        ++errorCount;
        std::cerr << "[soc-smoke] FAIL: " << message << "\n";
    }

    void driveSlaveInputs()
    {
        const grx930::dramsys::AxiSlavePins& p = bridge.pins;
        top.m_ddr_awready = p.awready ? 1 : 0;
        top.m_ddr_wready = p.wready ? 1 : 0;
        top.m_ddr_bid = p.bid & 0xf;
        top.m_ddr_bresp = p.bresp & 0x3;
        top.m_ddr_bvalid = p.bvalid ? 1 : 0;
        top.m_ddr_arready = p.arready ? 1 : 0;
        top.m_ddr_rid = p.rid & 0xf;
        top.m_ddr_rdata = p.rdata;
        top.m_ddr_rresp = p.rresp & 0x3;
        top.m_ddr_rlast = p.rlast ? 1 : 0;
        top.m_ddr_rvalid = p.rvalid ? 1 : 0;
    }

    void sampleMasterOutputs()
    {
        grx930::dramsys::AxiSlavePins& p = bridge.pins;
        p.arvalid = top.m_ddr_arvalid != 0;
        p.arid = top.m_ddr_arid & 0xf;
        p.araddr = top.m_ddr_araddr;
        p.arlen = top.m_ddr_arlen & 0xff;
        p.arsize = top.m_ddr_arsize & 0x7;
        p.arburst = top.m_ddr_arburst & 0x3;
        p.rready = top.m_ddr_rready != 0;

        p.awvalid = top.m_ddr_awvalid != 0;
        p.awid = top.m_ddr_awid & 0xf;
        p.awaddr = top.m_ddr_awaddr;
        p.awlen = top.m_ddr_awlen & 0xff;
        p.awsize = top.m_ddr_awsize & 0x7;
        p.awburst = top.m_ddr_awburst & 0x3;
        p.wvalid = top.m_ddr_wvalid != 0;
        p.wdata = top.m_ddr_wdata;
        p.wstrb = top.m_ddr_wstrb & 0xff;
        p.wlast = top.m_ddr_wlast != 0;
        p.bready = top.m_ddr_bready != 0;
    }

    void countHandshakes()
    {
        const grx930::dramsys::AxiSlavePins& p = bridge.pins;
        if (p.arvalid && p.arready) {
            ++arFires;
            if (p.araddr >= kNpuRegionBase &&
                p.araddr < kNpuRegionBase + kNpuRegionBytes) {
                ++npuArFires;
                const unsigned beats = static_cast<unsigned>(p.arlen) + 1u;
                const bool nonPow2 = (beats & (beats - 1u)) != 0u;
                const std::uint64_t endOffset =
                    (p.araddr % 64u) + static_cast<std::uint64_t>(beats) * 8u;
                if (beats > 1u) {
                    sawNpuReadMultiBeat = true;
                }
                if (nonPow2) {
                    sawNpuReadNonPow2 = true;
                }
                if (endOffset > 64u) {
                    sawNpuReadCross64 = true;
                }
                if ((p.araddr % 8u) != 0u) {
                    sawNpuUnalignedRead = true;
                }
                if (p.araddr >= kNpuAAddr &&
                    p.araddr < kNpuAAddr + kNpuM * kNpuK) {
                    sawNpuARead = true;
                }
                if (p.araddr == kNpuBAddr && p.arlen == 4u) {
                    sawNpuBRead = true;
                }
            }
            if (debug) {
                std::cout << "[dbg] cyc=" << cycles << " AR id=" << p.arid
                          << " addr=0x" << std::hex << p.araddr << std::dec
                          << " len=" << static_cast<unsigned>(p.arlen)
                          << " size=" << static_cast<unsigned>(p.arsize)
                          << " burst=" << static_cast<unsigned>(p.arburst)
                          << "\n";
            }
        }
        if (p.rvalid && p.rready) {
            ++rBeats;
            if (p.rresp != grx930::dramsys::AxiTlmBridge::kRespOkay) {
                ++rErrors;
            }
            if (debug) {
                std::cout << "[dbg] cyc=" << cycles << " R id=" << p.rid
                          << " data=0x" << std::hex << p.rdata << std::dec
                          << " resp=" << static_cast<unsigned>(p.rresp)
                          << " last=" << (p.rlast ? 1 : 0) << "\n";
            }
        }
        if (p.awvalid && p.awready) {
            ++awFires;
            if (p.awaddr >= kNpuRegionBase &&
                p.awaddr < kNpuRegionBase + kNpuRegionBytes) {
                ++npuAwFires;
                const unsigned beats = static_cast<unsigned>(p.awlen) + 1u;
                if (p.awaddr == kNpuCAddr) {
                    sawNpuCWrite = true;
                    if ((beats & (beats - 1u)) != 0u) {
                        sawNpuCWriteNonPow2 = true;
                    }
                    const std::uint64_t endOffset =
                        (p.awaddr % 64u) +
                        static_cast<std::uint64_t>(beats) * 8u;
                    if (endOffset > 64u) {
                        sawNpuCWriteCross64 = true;
                    }
                    npuWriteActive = true;
                }
            }
            if (debug) {
                std::cout << "[dbg] cyc=" << cycles << " AW id=" << p.awid
                          << " addr=0x" << std::hex << p.awaddr << std::dec
                          << " len=" << static_cast<unsigned>(p.awlen)
                          << " size=" << static_cast<unsigned>(p.awsize)
                          << " burst=" << static_cast<unsigned>(p.awburst)
                          << "\n";
            }
        }
        if (p.wvalid && p.wready) {
            ++wBeats;
            if (npuWriteActive) {
                ++npuWBeats;
                if (p.wlast) {
                    npuWriteActive = false;
                    npuLastWriteSeen = true;
                    npuLastWriteStrobeLow = (p.wstrb == 0x0fu);
                }
            }
            if (debug) {
                std::cout << "[dbg] cyc=" << cycles << " W data=0x"
                          << std::hex << p.wdata << std::dec << " strb=0x"
                          << std::hex << static_cast<unsigned>(p.wstrb)
                          << std::dec << " last=" << (p.wlast ? 1 : 0)
                          << "\n";
            }
        }
        if (p.bvalid && p.bready) {
            ++bFires;
            if (p.bresp != grx930::dramsys::AxiTlmBridge::kRespOkay) {
                ++bErrors;
            }
            if (debug) {
                std::cout << "[dbg] cyc=" << cycles << " B id=" << p.bid
                          << " resp=" << static_cast<unsigned>(p.bresp) << "\n";
            }
        }
    }

    void step()
    {
        top.i_clk = 0;
        top.eval();
        sampleMasterOutputs();
        countHandshakes();
        bridge.posedge();
        top.i_clk = 1;
        top.eval();
        top.i_clk = 0;
        top.eval();
        driveSlaveInputs();
        top.eval();
        ++cycles;
        wait(kClockPeriod);
        if (debug && (cycles % 10000) == 0) {
            const grx930::dramsys::AxiSlavePins& p = bridge.pins;
            std::cout << "[dbg] cyc=" << cycles
                      << " arv=" << p.arvalid << " arr=" << p.arready
                      << " awv=" << p.awvalid << " awr=" << p.awready
                      << " wv=" << p.wvalid << " wr=" << p.wready
                      << " bv=" << p.bvalid << " br=" << p.bready
                      << " rv=" << p.rvalid << " rr=" << p.rready
                      << " bridge_ok=" << bridge.ok << "\n";
        }
    }

    bool resultReady() const
    {
        if (mode == SmokeMode::Npu) {
            const std::uint32_t marker = load32(memory, kNpuResultAddr + 16);
            return marker == kPassTag || marker == kFailTag;
        }
        return load32(memory, kResultAddr + 16) == kPassTag;
    }

    void run()
    {
        top.i_clk = 0;
        top.i_rst_n = 0;
        top.i_uart_rxd = 0;
        driveSlaveInputs();
        top.eval();

        for (int i = 0; i < 8; ++i) {
            step();
        }
        top.i_rst_n = 1;
        top.eval();

        bool sawResult = false;
        while (cycles < kMaxCycles) {
            step();
            if ((cycles & 0x3f) == 0 && resultReady()) {
                sawResult = true;
                break;
            }
        }

        if (!sawResult) {
            error("timeout waiting for firmware PASS marker in DRAMSys memory");
        }

        // Give the final store response time to finish before checking memory.
        for (int i = 0; i < 64; ++i) {
            step();
        }

        std::uint64_t expectedChecksum = 0;
        std::uint64_t gotChecksum = 0;
        if (mode == SmokeMode::Cpu) {
            if (load32(memory, kResultAddr) != kResultTag) {
                error("missing SOCS result tag");
            }
            for (std::size_t i = 0; i < 8; ++i) {
                expectedChecksum += load64(memory, kInputAddr + i * 8) ^ kXorConst;
            }
            gotChecksum = load64(memory, kResultAddr + 8);
            if (gotChecksum != expectedChecksum) {
                error("checksum mismatch");
            }

            for (std::size_t i = 0; i < 8; ++i) {
                const std::uint64_t input = load64(memory, kInputAddr + i * 8);
                const std::uint64_t expected = input ^ kXorConst;
                const std::uint64_t got = load64(memory, kOutputAddr + i * 8);
                if (got != expected) {
                    error("output word mismatch at index " + std::to_string(i));
                }
            }

            if (memory[kByteAddr] != 0xA5) {
                error("byte strobe write did not land");
            }
            for (std::size_t i = 1; i < 8; ++i) {
                if (memory[kByteAddr + i] != 0) {
                    error("byte strobe write touched an untouched byte");
                    break;
                }
            }
            if (load32(memory, kWordAddr) != kWordValue) {
                error("word strobe write did not land");
            }
            for (std::size_t i = 4; i < 8; ++i) {
                if (memory[kWordAddr + i] != 0) {
                    error("word strobe write touched an untouched byte");
                    break;
                }
            }
        } else {
            if (load32(memory, kNpuResultAddr) != kNpuResultTag) {
                error("missing NPUG result tag");
            }
            const std::uint32_t npuStatus = load32(memory, kNpuResultAddr + 4);
            if ((npuStatus & 4u) != 0u) {
                error("NPU reported error status");
            }
            if ((npuStatus & 2u) == 0u) {
                error("NPU DONE status not set");
            }
            if (load32(memory, kNpuResultAddr + 16) != kPassTag) {
                error("NPU firmware did not write PASS marker");
            }
            if (expectedRegion.size() != kNpuRegionBytes) {
                error("NPU expected region was not prepared");
            } else {
                for (std::size_t i = 0; i < expectedRegion.size(); ++i) {
                    const std::uint32_t addr = kNpuRegionBase + i;
                    if (memory[addr] != expectedRegion[i]) {
                        std::ostringstream msg;
                        msg << "NPU memory mismatch at 0x" << std::hex << addr
                            << " got=0x" << static_cast<unsigned>(memory[addr])
                            << " expected=0x"
                            << static_cast<unsigned>(expectedRegion[i]);
                        error(msg.str());
                        break;
                    }
                }
            }
            if (npuArFires == 0 || npuAwFires == 0) {
                error("no NPU DMA AXI handshakes observed");
            }
            if (!sawNpuARead) {
                error("no NPU A read burst observed");
            }
            if (!sawNpuBRead) {
                error("no NPU 5-beat B read burst observed at 0xA030");
            }
            if (!sawNpuReadMultiBeat || !sawNpuReadNonPow2 ||
                !sawNpuReadCross64) {
                error("NPU read burst splitting coverage missing");
            }
            if (!sawNpuUnalignedRead) {
                error("no unaligned NPU A row prefetch read observed");
            }
            if (!sawNpuCWrite || !sawNpuCWriteNonPow2 ||
                !sawNpuCWriteCross64) {
                error("NPU 5-beat C write splitting coverage missing");
            }
            if (!npuLastWriteSeen || !npuLastWriteStrobeLow) {
                error("NPU C write did not end with a partial-strobe beat");
            }
            if (npuWBeats != (kNpuM * kNpuN + 1u) / 2u) {
                error("NPU C write beat count mismatch");
            }
        }

        if (arFires == 0 || rBeats == 0 || awFires == 0 || wBeats == 0 ||
            bFires == 0) {
            error("no DDR AXI handshakes observed on the bridge");
        }
        if (rErrors != 0 || bErrors != 0) {
            error("non-OKAY AXI response observed");
        }
        if (!bridge.ok) {
            error("bridge reported an internal error");
        }

        std::cout << "[soc-smoke] cycles=" << cycles
                  << " ar=" << arFires << " r_beats=" << rBeats
                  << " aw=" << awFires << " w_beats=" << wBeats
                  << " b=" << bFires << " r_errors=" << rErrors
                  << " b_errors=" << bErrors << "\n";
        if (mode == SmokeMode::Npu) {
            std::cout << "[soc-smoke] npu=gemm m=3 n=3 k=12 npu_ar="
                      << npuArFires << " npu_aw=" << npuAwFires
                      << " npu_w_beats=" << npuWBeats
                      << " b_read_5beat=" << (sawNpuBRead ? "yes" : "no")
                      << " c_write_5beat=" << (sawNpuCWrite ? "yes" : "no")
                      << " split_read=" << (sawNpuReadCross64 ? "yes" : "no")
                      << " split_write=" << (sawNpuCWriteCross64 ? "yes" : "no")
                      << " partial_last_wstrb="
                      << (npuLastWriteStrobeLow ? "yes" : "no") << "\n";
        } else {
            std::cout << "[soc-smoke] checksum=0x" << std::hex << gotChecksum
                      << " expected=0x" << expectedChecksum << std::dec << "\n";
        }
        if (ok) {
            std::cout << "[soc-smoke] PASS\n";
        } else {
            std::cout << "[soc-smoke] FAIL\n";
        }
        sc_stop();
    }
};

} // namespace

int sc_main(int argc, char** argv)
{
    if (argc < 3) {
        std::cerr << "usage: tb_soc_dramsys <dramsys-config> <firmware.hex> "
                     "[cpu|npu]\n";
        return 2;
    }
    const std::string configPath = argv[1];
    const std::string firmwarePath = argv[2];
    const std::string modeArg = argc > 3 ? argv[3] : "cpu";
    SmokeMode mode = SmokeMode::Cpu;
    if (modeArg == "npu") {
        mode = SmokeMode::Npu;
    } else if (modeArg != "cpu") {
        std::cerr << "[soc-smoke] unknown mode: " << modeArg << "\n";
        return 2;
    }

    Verilated::commandArgs(argc, argv);
    try {
        auto config = DRAMSys::Config::from_path(configPath);
        DRAMSys::DRAMSys memory("dramSys", config);
        auto storage =
            std::make_unique<DRAMSys::PhysicalStorage>(memory.memorySize());
        memory.setBackingStore(storage->data());

        std::vector<std::uint8_t> image(kMemoryBytes, 0);
        std::vector<std::uint8_t> expected(kMemoryBytes, 0);
        std::size_t firmwareBytes = 0;
        if (!loadFirmwareHex(firmwarePath, image.data(), firmwareBytes)) {
            std::cerr << "[soc-smoke] FAIL: could not load firmware\n";
            return 1;
        }
        if (mode == SmokeMode::Npu) {
            fillNpuOperands(image.data(), expected.data());
        } else {
            fillInputs(image.data());
        }
        std::memcpy(storage->data(), image.data(), image.size());

        auto top = std::make_unique<Vc930_soc_axi_verilator>();
        SocSmoke smoke("smoke", *top, storage->data(), mode);
        if (mode == SmokeMode::Npu) {
            smoke.expectedRegion.assign(expected.begin() + kNpuRegionBase,
                                        expected.begin() + kNpuRegionBase +
                                            kNpuRegionBytes);
        }
        smoke.bridge.tlmSocket.bind(memory.tSocket);
        std::cout << "[soc-smoke] config=" << configPath
                  << " mode=" << modeArg
                  << " firmware=" << firmwarePath
                  << " firmware_bytes=" << firmwareBytes
                  << " memorySize=" << memory.memorySize() << "\n";
        sc_start();

        if (!smoke.ok) {
            return 1;
        }
        return 0;
    } catch (const std::exception& e) {
        std::cerr << "[soc-smoke] FAIL exception: " << e.what() << "\n";
        return 2;
    }
}
