// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Gridworkz
//
// SoC-level smoke test: GRX930 Verilator SoC + AxiTlmBridge + public DDR4
// DRAMSys config. The SoC DDR master pins drive the bridge, and the bridge's
// TLM socket connects to DRAMSys. Firmware is loaded into the DRAMSys backing
// store; DDR reads and writes cross the real SoC fabric into DRAMSys.
//
// Five modes are supported:
// - cpu: CPU firmware reads inputs, writes outputs, and exercises partial strobes.
// - npu: CPU firmware launches a 3x3x12 INT8 NPU GEMM. A/B live in DRAMSys
//   backing memory; the harness checks C and both 64-byte-split NPU DMA bursts.
// - video: fixed video and keyboard smoke firmware. The harness injects three
//   scripted key events, dumps PPM frames from DRAMSys memory, and checks the
//   pixels, palette, frame count, and key log.
// - doom: free-running video mode for a Doom-class firmware. Firmware can be
//   larger than 64 KB, an optional WAD is preloaded into DRAM, frames are
//   captured at the controller's live geometry (320x200 works), host keys come
//   from stdin, and --max-cycles sets the run length (0 = no limit).
// - doom_smoke: permanent harness check for the Doom path. It loads the
//   >64 KB smoke image and test WAD, feeds host keys through stdin, verifies
//   the 320x200 frames and key log, and requires a run past 500,000 cycles.

#include "axi_tlm_bridge.h"
#include "Vc930_soc_axi_verilator.h"

#include <DRAMSys/common/PhysicalStorage.h>
#include <DRAMSys/configuration/json/DRAMSysConfiguration.h>

#include <systemc>
#include <verilated.h>

#include <cerrno>
#include <csignal>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <fcntl.h>
#include <fstream>
#include <iostream>
#include <memory>
#include <sstream>
#include <string>
#include <termios.h>
#include <unistd.h>
#include <vector>

using namespace sc_core;

namespace
{

constexpr std::size_t kLowMemoryBytes = 65536;
constexpr std::uint64_t kDramWindowBytes = 0x10000000ULL;
constexpr std::uint64_t kDefaultWadAddr = 0x00800000ULL;
constexpr std::uint64_t kDefaultHostKeyHoldCycles = 1000000ULL;
constexpr std::size_t kMaxCapturePixels = 4u * 1024u * 1024u;
constexpr std::size_t kMaxHostKeyQueue = 1024;
constexpr std::uint32_t kInputAddr = 0x9000;
constexpr std::uint32_t kOutputAddr = 0x8800;
constexpr std::uint32_t kByteAddr = 0x8F40;
constexpr std::uint32_t kWordAddr = 0x8F48;
constexpr std::uint32_t kResultAddr = 0x8F00;
constexpr std::uint64_t kXorConst = 0x0123456789ABCDEFULL;
constexpr std::uint32_t kResultTag = 0x534F4353u; // "SOCS"
constexpr std::uint32_t kPassTag = 0x50415353u;   // "PASS"
constexpr std::uint32_t kWordValue = 0x5A5A1234u;
constexpr std::uint32_t kHighRomAddr = 0x00010000;
constexpr std::uint32_t kHighDramAddr = 0x00800000;
constexpr std::uint32_t kHighReadAddr = 0x00800100;
constexpr std::uint32_t kHighReadResultAddr = 0x8F20;
constexpr std::uint64_t kHighRomValue = 0x1122334455667788ULL;
constexpr std::uint64_t kHighDramValue = 0x99AABBCCDDEEFF00ULL;
constexpr std::uint64_t kHighReadSeed = 0x0F1E2D3C4B5A6978ULL;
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
constexpr std::uint32_t kVideoFbBase = 0x00020000;
constexpr std::uint32_t kVideoPaletteBase = 0x0001FC00;
constexpr std::uint32_t kVideoWidth = 64;
constexpr std::uint32_t kVideoHeight = 32;
constexpr std::uint32_t kVideoStride = 64;
constexpr std::uint32_t kVideoResultAddr = 0x8F00;
constexpr std::uint32_t kVideoResultTag = 0x5649444Bu; // "VIDK"
constexpr std::uint32_t kVideoFrameReadbackAddr = 0x8F20;
constexpr std::uint32_t kVideoKeyLogAddr = 0x8F30;
constexpr std::uint32_t kVideoFrameTotal = 4;
constexpr std::uint32_t kVideoKeyEvents[] = {
    0x00000141u, // 'A' pressed
    0x00000041u, // 'A' released
    0x00000374u, // extended key 0x74 pressed
};
constexpr std::size_t kVideoKeyCount =
    sizeof(kVideoKeyEvents) / sizeof(kVideoKeyEvents[0]);
constexpr std::uint32_t kVideoPalette[16] = {
    0x000000u, 0xFF0000u, 0x00FF00u, 0x0000FFu,
    0xFFFF00u, 0x00FFFFu, 0xFF00FFu, 0xFFFFFFu,
    0x404040u, 0x00FF80u, 0xCC6600u, 0xFF8000u,
    0x0080FFu, 0x8000FFu, 0x808080u, 0x80FF80u,
};
constexpr std::uint64_t kDefaultMaxCycles = 500000ULL;
constexpr std::uint64_t kDefaultDoomSmokeMaxCycles = 2000000ULL;
constexpr std::uint32_t kDoomResultAddr = 0x00008F00u;
constexpr std::uint32_t kDoomResultTag = 0x4D4F4F44u; // "DOOM"
constexpr std::uint32_t kDoomKeyLogAddr = 0x00008F30u;
constexpr std::uint32_t kDoomWadAddr = 0x00800000u;
constexpr std::uint32_t kDoomWadSize = 70001u;
constexpr std::uint32_t kDoomSentinelAddr = 0x00100000u;
constexpr std::uint64_t kDoomSentinel = 0x1122334455667788ULL;
constexpr std::uint32_t kDoomWidth = 320u;
constexpr std::uint32_t kDoomHeight = 200u;
constexpr std::uint32_t kDoomKeyEvents[] = {
    0x00000141u, // 'A' pressed
    0x00000041u, // 'A' released
    0x00000374u, // extended key 0x74 pressed (right arrow)
    0x00000274u, // extended key 0x74 released
};
constexpr std::size_t kDoomKeyCount =
    sizeof(kDoomKeyEvents) / sizeof(kDoomKeyEvents[0]);
const sc_time kClockPeriod(10, SC_NS); // 100 MHz core clock

struct HarnessOptions
{
    std::uint64_t maxCycles = kDefaultMaxCycles;
    std::uint64_t frameLimit = 0;
    std::uint64_t keyHoldCycles = kDefaultHostKeyHoldCycles;
};

volatile std::sig_atomic_t gStopRequested = 0;

void handleStopSignal(int)
{
    gStopRequested = 1;
}

bool parseU64(const std::string& text, std::uint64_t& value)
{
    if (text.empty() || text[0] == '-')
        return false;
    char* end = nullptr;
    errno = 0;
    const unsigned long long parsed =
        std::strtoull(text.c_str(), &end, 0);
    if (errno != 0 || end == text.c_str() || *end != '\0')
        return false;
    value = static_cast<std::uint64_t>(parsed);
    return true;
}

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
                     std::uint64_t memBytes, std::size_t& bytesLoaded)
{
    std::ifstream in(path);
    if (!in) {
        std::cerr << "[soc-smoke] cannot open firmware " << path << "\n";
        return false;
    }
    std::uint64_t addr = 0;
    std::string line;
    bytesLoaded = 0;
    while (std::getline(in, line)) {
        std::istringstream iss(line);
        std::string tok;
        while (iss >> tok) {
            if (!tok.empty() && tok[0] == '@') {
                addr = std::strtoull(tok.c_str() + 1, nullptr, 16);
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
            if (addr >= memBytes) {
                std::cerr << "[soc-smoke] firmware address 0x" << std::hex
                          << addr << " exceeds loadable DRAM (0x" << memBytes
                          << ")\n" << std::dec;
                return false;
            }
            mem[addr++] = static_cast<std::uint8_t>(value & 0xffu);
            ++bytesLoaded;
        }
    }
    return bytesLoaded > 0;
}

bool loadWad(const std::string& path, std::uint8_t* mem, std::uint64_t addr,
             std::uint64_t memBytes, std::uint64_t& bytesLoaded)
{
    std::ifstream in(path, std::ios::binary | std::ios::ate);
    if (!in) {
        std::cerr << "[soc-smoke] cannot open WAD " << path << "\n";
        return false;
    }
    const std::streamoff end = in.tellg();
    if (end < 0) {
        std::cerr << "[soc-smoke] cannot size WAD " << path << "\n";
        return false;
    }
    const std::uint64_t size = static_cast<std::uint64_t>(end);
    if (addr >= memBytes || size > memBytes - addr) {
        std::cerr << "[soc-smoke] WAD does not fit in loadable DRAM\n";
        return false;
    }
    in.seekg(0, std::ios::beg);
    if (size > 0) {
        in.read(reinterpret_cast<char*>(mem + addr),
                static_cast<std::streamsize>(size));
        if (!in) {
            std::cerr << "[soc-smoke] failed reading WAD " << path << "\n";
            return false;
        }
    }
    bytesLoaded = size;
    return true;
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

void fillNpuOperands(std::uint8_t* image, std::vector<std::uint8_t>& expected)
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

    expected.assign(image, image + kLowMemoryBytes);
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
            put32(expected.data(), kNpuCAddr + (m * kNpuN + n) * 4u,
                  static_cast<std::uint32_t>(sum));
        }
    }
}

enum class SmokeMode
{
    Cpu,
    Npu,
    Video,
    Doom,
    DoomSmoke
};

bool isHostVideoMode(SmokeMode mode)
{
    return mode == SmokeMode::Doom || mode == SmokeMode::DoomSmoke;
}

class SocSmoke : public sc_module
{
public:
    grx930::dramsys::AxiTlmBridge bridge;
    Vc930_soc_axi_verilator& top;
    std::uint8_t* memory;
    std::uint64_t memoryBytes;
    HarnessOptions opts;
    bool ok = true;
    std::vector<std::uint8_t> expectedRegion;

    SocSmoke(const sc_module_name& name, Vc930_soc_axi_verilator& topModel,
             std::uint8_t* ddr, std::uint64_t ddrBytes, SmokeMode smokeMode,
             const HarnessOptions& options)
        : sc_module(name), bridge("bridge"), top(topModel), memory(ddr),
          memoryBytes(ddrBytes), opts(options), mode(smokeMode)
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
    std::vector<std::vector<std::uint8_t>> frames;
    std::uint32_t lastFrameCount = 0;
    std::uint32_t frameDumpIndex = 0;
    int frameDumpCountdown = -1;
    std::size_t nextKeyEvent = 0;
    int keyGap = 0;
    bool keyPushPending = false;
    std::deque<std::uint16_t> hostKeyQueue;
    std::string hostInputPending;
    bool hostInputEof = false;
    int hostEscPolls = 0;
    bool hostKeyActive = false;
    bool hostKeyPressed = false;
    std::uint16_t hostKeyCode = 0;
    std::uint32_t hostKeyPressFrame = 0;
    std::uint64_t hostKeyPressCycle = 0;
    std::uint64_t hostKeyPressCount = 0;
    std::uint64_t keyEventsInjected = 0;
    std::uint64_t ppmDumps = 0;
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

    void driveHostInputs()
    {
        keyPushPending = false;
        top.i_key_valid = 0;
        top.i_key_data = 0;
        if (isHostVideoMode(mode)) {
            if (keyGap > 0) {
                --keyGap;
                return;
            }
            if (!top.o_key_ready)
                return;
            if (!hostKeyActive) {
                if (hostKeyQueue.empty())
                    return;
                hostKeyCode = hostKeyQueue.front();
                hostKeyQueue.pop_front();
                hostKeyActive = true;
                hostKeyPressed = false;
            }
            std::uint32_t data =
                (static_cast<std::uint32_t>(hostKeyCode & 0x100u) << 1) |
                static_cast<std::uint32_t>(hostKeyCode & 0xffu);
            if (!hostKeyPressed) {
                data |= 0x100u;
            } else if (top.o_video_frame_count == hostKeyPressFrame &&
                       (cycles - hostKeyPressCycle) < opts.keyHoldCycles) {
                return;
            }
            top.i_key_valid = 1;
            top.i_key_data = data;
            keyPushPending = true;
            return;
        }
        if (mode != SmokeMode::Video)
            return;
        if (keyGap > 0) {
            --keyGap;
            return;
        }
        if (top.o_video_frame_count == 0)
            return;
        if (nextKeyEvent >= kVideoKeyCount)
            return;
        if (!top.o_key_ready)
            return;
        top.i_key_valid = 1;
        top.i_key_data = kVideoKeyEvents[nextKeyEvent];
        keyPushPending = true;
    }

    void enqueueHostKey(unsigned char code, bool extended)
    {
        if (hostKeyQueue.size() >= kMaxHostKeyQueue)
            return;
        hostKeyQueue.push_back(static_cast<std::uint16_t>(
            code | (extended ? 0x100u : 0u)));
    }

    void mapHostKeySequence(const std::string& seq)
    {
        if (seq.size() == 3 && (seq[1] == '[' || seq[1] == 'O')) {
            const char final = seq[2];
            if (seq[1] == 'O') {
                switch (final) {
                case 'P': enqueueHostKey(0x05, false); break;
                case 'Q': enqueueHostKey(0x06, false); break;
                case 'R': enqueueHostKey(0x04, false); break;
                case 'S': enqueueHostKey(0x0C, false); break;
                default: break;
                }
                return;
            }
            switch (final) {
            case 'A': enqueueHostKey(0x75, true); break;
            case 'B': enqueueHostKey(0x72, true); break;
            case 'C': enqueueHostKey(0x74, true); break;
            case 'D': enqueueHostKey(0x6B, true); break;
            case 'H': enqueueHostKey(0x6C, true); break;
            case 'F': enqueueHostKey(0x69, true); break;
            default: break;
            }
            return;
        }
        if (seq.size() >= 4 && seq[1] == '[' && seq.back() == '~') {
            const std::string param = seq.substr(2, seq.size() - 3);
            const int number = std::atoi(param.c_str());
            switch (number) {
            case 1:
            case 7: enqueueHostKey(0x6C, true); break;
            case 2: enqueueHostKey(0x70, true); break;
            case 3: enqueueHostKey(0x71, true); break;
            case 4:
            case 8: enqueueHostKey(0x69, true); break;
            case 5: enqueueHostKey(0x7D, true); break;
            case 6: enqueueHostKey(0x7A, true); break;
            default: break;
            }
        }
    }

    void parseHostInput()
    {
        std::size_t pos = 0;
        while (pos < hostInputPending.size()) {
            const unsigned char c =
                static_cast<unsigned char>(hostInputPending[pos]);
            if (c != 0x1Bu) {
                if (c == '\n')
                    enqueueHostKey(0x0D, false);
                else if (c == 0x7Fu)
                    enqueueHostKey(0x08, false);
                else
                    enqueueHostKey(c, false);
                ++pos;
                continue;
            }
            if (pos + 1 >= hostInputPending.size()) {
                if (hostInputEof) {
                    enqueueHostKey(0x1B, false);
                    ++pos;
                }
                break;
            }
            const unsigned char next =
                static_cast<unsigned char>(hostInputPending[pos + 1]);
            if (next != '[' && next != 'O') {
                enqueueHostKey(0x1B, false);
                ++pos;
                continue;
            }
            std::size_t end = pos + 2;
            while (end < hostInputPending.size()) {
                const unsigned char b =
                    static_cast<unsigned char>(hostInputPending[end]);
                if (b >= 0x40u && b <= 0x7Eu)
                    break;
                ++end;
            }
            if (end >= hostInputPending.size()) {
                if (hostInputEof) {
                    enqueueHostKey(0x1B, false);
                    ++pos;
                    continue;
                }
                break;
            }
            mapHostKeySequence(hostInputPending.substr(pos, end - pos + 1));
            pos = end + 1;
        }
        hostInputPending.erase(0, pos);
        if (!hostInputPending.empty() && hostInputPending[0] == '\x1b') {
            if (hostInputPending.size() == 1 && ++hostEscPolls >= 4) {
                enqueueHostKey(0x1B, false);
                hostInputPending.clear();
                hostEscPolls = 0;
            }
        } else {
            hostEscPolls = 0;
        }
    }

    void pollHostInput()
    {
        if (!isHostVideoMode(mode) || hostInputEof)
            return;
        char buf[256];
        bool gotData = false;
        for (int i = 0; i < 16; ++i) {
            const ssize_t n = ::read(STDIN_FILENO, buf, sizeof buf);
            if (n > 0) {
                hostInputPending.append(buf, static_cast<std::size_t>(n));
                gotData = true;
                continue;
            }
            if (n == 0) {
                hostInputEof = true;
                break;
            }
            if (errno == EINTR)
                continue;
            if (errno == EAGAIN || errno == EWOULDBLOCK)
                break;
            hostInputEof = true;
            break;
        }
        if (gotData)
            hostEscPolls = 0;
        parseHostInput();
    }

    void captureFrame(std::uint32_t count)
    {
        const std::uint32_t fb = top.o_video_fb_base;
        const std::uint32_t paletteBase = top.o_video_palette_base;
        const std::uint32_t width = top.o_video_width;
        const std::uint32_t height = top.o_video_height;
        const std::uint32_t stride = top.o_video_stride;
        if (width == 0 || height == 0 || stride < width) {
            error("invalid video geometry");
            return;
        }
        const std::uint64_t pixels =
            static_cast<std::uint64_t>(width) * height;
        if (pixels > kMaxCapturePixels) {
            error("video frame is too large to capture");
            return;
        }
        const std::uint64_t fbSpan =
            (static_cast<std::uint64_t>(height) - 1u) * stride + width;
        if (fb >= memoryBytes || fbSpan > memoryBytes - fb) {
            error("framebuffer is outside DRAM");
            return;
        }
        const std::uint64_t paletteBytes = 256u * 4u;
        if (paletteBase >= memoryBytes ||
            paletteBytes > memoryBytes - paletteBase) {
            error("palette is outside DRAM");
            return;
        }
        if (mode == SmokeMode::Doom && opts.frameLimit != 0 &&
            ppmDumps >= opts.frameLimit)
            return;

        std::uint32_t palette[256];
        for (std::uint32_t i = 0; i < 256; ++i) {
            palette[i] = load32(
                memory, static_cast<std::size_t>(paletteBase) + i * 4u);
        }

        std::vector<std::uint8_t> rgb(
            static_cast<std::size_t>(pixels) * 3u, 0);
        for (std::uint32_t y = 0; y < height; ++y) {
            for (std::uint32_t x = 0; x < width; ++x) {
                const std::size_t offset =
                    static_cast<std::size_t>(fb) +
                    static_cast<std::size_t>(y) * stride + x;
                const std::uint32_t index = memory[offset];
                const std::uint32_t color = palette[index];
                const std::size_t off =
                    (static_cast<std::size_t>(y) * width + x) * 3u;
                rgb[off] = static_cast<std::uint8_t>((color >> 16) & 0xffu);
                rgb[off + 1] = static_cast<std::uint8_t>((color >> 8) & 0xffu);
                rgb[off + 2] = static_cast<std::uint8_t>(color & 0xffu);
            }
        }
        if (mode == SmokeMode::Video || mode == SmokeMode::DoomSmoke) {
            if (frames.size() < count)
                frames.resize(count);
            frames[count - 1] = rgb;
        }
        const std::string name =
            "frame_" + std::to_string(count - 1) + ".ppm";
        std::ofstream out(name, std::ios::binary);
        if (!out) {
            error("cannot write " + name);
            return;
        }
        out << "P6\n" << width << " " << height << "\n255\n";
        out.write(reinterpret_cast<const char*>(rgb.data()),
                  static_cast<std::streamsize>(rgb.size()));
        if (!out)
            error("failed writing " + name);
        else
            ++ppmDumps;
    }

    void pollVideo()
    {
        if (mode != SmokeMode::Video && !isHostVideoMode(mode))
            return;
        const std::uint32_t fc = top.o_video_frame_count;
        if (fc != lastFrameCount) {
            // Caches are write-through, so the framebuffer stores have already
            // reached DRAM before the MMIO FRAME write completes. The short
            // delay only lets the last bridge response land.
            if (frameDumpCountdown > 0)
                captureFrame(frameDumpIndex);
            lastFrameCount = fc;
            frameDumpIndex = fc;
            frameDumpCountdown = 16;
        }
        if (frameDumpCountdown > 0) {
            --frameDumpCountdown;
            if (frameDumpCountdown == 0)
                captureFrame(frameDumpIndex);
        }
    }

    void step()
    {
        top.i_clk = 0;
        top.eval();
        driveHostInputs();
        top.eval();
        sampleMasterOutputs();
        countHandshakes();
        bridge.posedge();
        top.i_clk = 1;
        top.eval();
        top.i_clk = 0;
        top.eval();
        if (keyPushPending) {
            if (isHostVideoMode(mode)) {
                if (!hostKeyPressed) {
                    hostKeyPressed = true;
                    hostKeyPressFrame = top.o_video_frame_count;
                    hostKeyPressCycle = cycles;
                    ++hostKeyPressCount;
                } else {
                    hostKeyActive = false;
                    hostKeyPressed = false;
                    keyGap = 48;
                }
            } else {
                ++nextKeyEvent;
                keyGap = 48;
            }
            ++keyEventsInjected;
        }
        top.i_key_valid = 0;
        top.i_key_data = 0;
        driveSlaveInputs();
        top.eval();
        ++cycles;
        if (isHostVideoMode(mode) && (cycles & 0xffu) == 0u)
            pollHostInput();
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
        const std::uint32_t marker = load32(memory, kResultAddr + 16);
        return marker == kPassTag || marker == kFailTag;
    }

    void run()
    {
        top.i_clk = 0;
        top.i_rst_n = 0;
        top.i_uart_rxd = 0;
        top.i_key_valid = 0;
        top.i_key_data = 0;
        driveSlaveInputs();
        top.eval();

        for (int i = 0; i < 8; ++i) {
            step();
        }
        top.i_rst_n = 1;
        top.eval();

        if (mode == SmokeMode::Doom) {
            while (!gStopRequested &&
                   (opts.maxCycles == 0 || cycles < opts.maxCycles)) {
                step();
                pollVideo();
            }
            // Let a pending frame dump finish after the cycle limit.
            for (int i = 0; i < 16 && frameDumpCountdown > 0; ++i) {
                step();
                pollVideo();
            }
        } else {
            bool sawResult = false;
            while (!sawResult &&
                   (opts.maxCycles == 0 || cycles < opts.maxCycles)) {
                step();
                pollVideo();
                if ((cycles & 0x3f) == 0 && resultReady())
                    sawResult = true;
            }
            if (!sawResult) {
                error("timeout waiting for firmware PASS marker in DRAMSys memory");
            }

            // Give the final store response time to finish before checking memory.
            for (int i = 0; i < 64; ++i) {
                step();
                pollVideo();
            }
        }

        std::uint64_t expectedChecksum = 0;
        std::uint64_t gotChecksum = 0;
        if (mode == SmokeMode::Cpu) {
            const std::uint32_t marker = load32(memory, kResultAddr + 16);
            if (marker == kFailTag) {
                error("firmware reported FAIL");
            } else if (marker != kPassTag) {
                error("missing PASS marker");
            }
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
            if (load64(memory, kHighRomAddr) != kHighRomValue) {
                error("wide DRAM write at the old Boot ROM address failed");
            }
            if (load64(memory, kHighDramAddr) != kHighDramValue) {
                error("wide DRAM write at 0x00800000 failed");
            }
            if (load64(memory, kHighReadResultAddr) !=
                (kHighReadSeed ^ kXorConst)) {
                error("wide DRAM read at 0x00800100 failed");
            }
        } else if (mode == SmokeMode::Video) {
            if (load32(memory, kVideoResultAddr) != kVideoResultTag) {
                error("missing VIDK result tag");
            }
            if (load32(memory, kVideoResultAddr + 8) != kVideoKeyCount) {
                error("unexpected key event count");
            }
            if (load32(memory, kVideoResultAddr + 16) != kPassTag) {
                error("video firmware did not write PASS marker");
            }
            if (load32(memory, kVideoFrameReadbackAddr) != kVideoFrameTotal) {
                error("video frame count readback mismatch");
            }
            for (std::size_t i = 0; i < kVideoKeyCount; ++i) {
                const std::uint32_t got =
                    load32(memory, kVideoKeyLogAddr + i * 4u);
                if (got != kVideoKeyEvents[i]) {
                    std::ostringstream msg;
                    msg << "key log mismatch at index " << i << " got=0x"
                        << std::hex << got << " expected=0x"
                        << kVideoKeyEvents[i];
                    error(msg.str());
                }
            }
            for (std::size_t i = 0; i < 16; ++i) {
                const std::uint32_t got =
                    load32(memory, kVideoPaletteBase + i * 4u);
                if (got != kVideoPalette[i]) {
                    error("palette mismatch at index " + std::to_string(i));
                    break;
                }
            }
            if (lastFrameCount != kVideoFrameTotal) {
                error("did not observe four published frames");
            }
            if (frames.size() != kVideoFrameTotal) {
                error("captured frame count mismatch");
            }
            for (std::uint32_t f = 0; f < kVideoFrameTotal && f < frames.size();
                 ++f) {
                if (frames[f].size() != kVideoWidth * kVideoHeight * 3u) {
                    error("frame " + std::to_string(f) + " size mismatch");
                    break;
                }
                bool mismatch = false;
                for (std::uint32_t y = 0; y < kVideoHeight && !mismatch; ++y) {
                    for (std::uint32_t x = 0; x < kVideoWidth; ++x) {
                        std::uint32_t index = (y >> 2) & 7u;
                        for (std::uint32_t e = 0; e < f && e < kVideoKeyCount;
                             ++e) {
                            const std::uint32_t bx = 8u * (e + 1u);
                            if (y < 8u && x >= bx && x < bx + 8u)
                                index = 8u + (kVideoKeyEvents[e] & 7u);
                        }
                        const std::uint32_t color = kVideoPalette[index];
                        const std::size_t off = (y * kVideoWidth + x) * 3u;
                        if (frames[f][off] !=
                                static_cast<std::uint8_t>((color >> 16) & 0xffu) ||
                            frames[f][off + 1] !=
                                static_cast<std::uint8_t>((color >> 8) & 0xffu) ||
                            frames[f][off + 2] !=
                                static_cast<std::uint8_t>(color & 0xffu)) {
                            std::ostringstream msg;
                            msg << "frame " << f << " pixel mismatch at ("
                                << x << "," << y << ")";
                            error(msg.str());
                            mismatch = true;
                            break;
                        }
                    }
                }
            }
        } else if (mode == SmokeMode::DoomSmoke) {
            if (cycles <= 500000) {
                error("doom smoke ended before 500000 cycles");
            }
            if (load32(memory, kDoomResultAddr) != kDoomResultTag) {
                error("missing DOOM result tag");
            }
            if (load32(memory, kDoomResultAddr + 8) != kDoomKeyCount) {
                error("unexpected doom key event count");
            }
            if (load32(memory, kDoomResultAddr + 16) != kPassTag) {
                error("doom firmware did not write PASS marker");
            }
            const std::uint32_t status =
                load32(memory, kDoomResultAddr + 32);
            if (status != 7u) {
                std::ostringstream msg;
                msg << "doom status flags mismatch: 0x" << std::hex << status;
                error(msg.str());
            }
            if (load32(memory, kDoomWadAddr) != 0x44415749u ||
                memory[kDoomWadAddr + kDoomWadSize - 1u] != 0xA5u) {
                error("WAD preload check failed");
            }
            if (load64(memory, kDoomSentinelAddr) != kDoomSentinel) {
                error("high firmware sentinel check failed");
            }
            for (std::size_t i = 0; i < kDoomKeyCount; ++i) {
                const std::uint32_t got =
                    load32(memory, kDoomKeyLogAddr + i * 4u);
                if (got != kDoomKeyEvents[i]) {
                    std::ostringstream msg;
                    msg << "doom key log mismatch at index " << i
                        << " got=0x" << std::hex << got
                        << " expected=0x" << kDoomKeyEvents[i];
                    error(msg.str());
                }
            }
            const std::uint32_t totalFrames = 1u + kDoomKeyCount;
            if (lastFrameCount != totalFrames) {
                error("did not observe the expected doom frames");
            }
            if (frames.size() != totalFrames) {
                error("captured doom frame count mismatch");
            }
            for (std::uint32_t f = 0;
                 f < totalFrames && f < frames.size(); ++f) {
                const std::size_t expectedBytes =
                    kDoomWidth * kDoomHeight * 3u;
                if (frames[f].size() != expectedBytes) {
                    error("doom frame " + std::to_string(f) +
                          " size mismatch");
                    break;
                }
                bool mismatch = false;
                for (std::uint32_t y = 0; y < kDoomHeight && !mismatch;
                     ++y) {
                    for (std::uint32_t x = 0; x < kDoomWidth; ++x) {
                        std::uint32_t red = 0xFFu;
                        std::uint32_t green = 0u;
                        std::uint32_t blue = 0u;
                        if (y >= 16u && y < 32u) {
                            for (std::uint32_t e = 0;
                                 e < f && e < kDoomKeyCount; ++e) {
                                const std::uint32_t bx = e * 16u;
                                if (x >= bx && x < bx + 16u) {
                                    const std::uint32_t gray =
                                        ((((kDoomKeyEvents[e] >> 8) & 7u) +
                                          1u) * 0x10u);
                                    red = gray;
                                    green = gray;
                                    blue = gray;
                                    break;
                                }
                            }
                        }
                        const std::size_t off =
                            (static_cast<std::size_t>(y) * kDoomWidth + x) *
                            3u;
                        if (frames[f][off] !=
                                static_cast<std::uint8_t>(red) ||
                            frames[f][off + 1] !=
                                static_cast<std::uint8_t>(green) ||
                            frames[f][off + 2] !=
                                static_cast<std::uint8_t>(blue)) {
                            std::ostringstream msg;
                            msg << "doom frame " << f
                                << " pixel mismatch at (" << x << "," << y
                                << ")";
                            error(msg.str());
                            mismatch = true;
                            break;
                        }
                    }
                }
            }
        } else if (mode == SmokeMode::Npu) {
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
        } else if (mode == SmokeMode::Video) {
            std::cout << "[soc-smoke] video frames=" << lastFrameCount
                      << " keys=" << nextKeyEvent
                      << " ppm_dumps=" << frames.size() << "\n";
        } else if (mode == SmokeMode::Cpu) {
            std::cout << "[soc-smoke] checksum=0x" << std::hex << gotChecksum
                      << " expected=0x" << expectedChecksum << std::dec << "\n";
        } else if (mode == SmokeMode::DoomSmoke) {
            std::cout << "[soc-smoke] doom_smoke cycles=" << cycles
                      << " frames=" << lastFrameCount
                      << " keys=" << hostKeyPressCount
                      << " events=" << keyEventsInjected
                      << " ppm_dumps=" << ppmDumps << "\n";
        } else {
            std::cout << "[soc-smoke] doom cycles=" << cycles
                      << " frames=" << lastFrameCount
                      << " keys=" << hostKeyPressCount
                      << " events=" << keyEventsInjected
                      << " ppm_dumps=" << ppmDumps << "\n";
        }
        if (ok) {
            std::cout << "[soc-smoke] PASS\n";
        } else {
            std::cout << "[soc-smoke] FAIL\n";
        }
        sc_stop();
    }
};

class HostInputMode
{
public:
    HostInputMode()
    {
        if (isatty(STDIN_FILENO)) {
            if (tcgetattr(STDIN_FILENO, &savedTermios_) == 0) {
                termios raw = savedTermios_;
                raw.c_lflag &= ~(ICANON | ECHO);
                raw.c_iflag &= ~(ICRNL | IXON);
                raw.c_cc[VMIN] = 0;
                raw.c_cc[VTIME] = 0;
                if (tcsetattr(STDIN_FILENO, TCSANOW, &raw) == 0)
                    rawTermios_ = true;
            }
        }
        savedFlags_ = fcntl(STDIN_FILENO, F_GETFL, 0);
        if (savedFlags_ >= 0)
            fcntl(STDIN_FILENO, F_SETFL, savedFlags_ | O_NONBLOCK);
    }

    ~HostInputMode()
    {
        if (savedFlags_ >= 0)
            fcntl(STDIN_FILENO, F_SETFL, savedFlags_);
        if (rawTermios_)
            tcsetattr(STDIN_FILENO, TCSANOW, &savedTermios_);
    }

private:
    bool rawTermios_ = false;
    termios savedTermios_{};
    int savedFlags_ = -1;
};

} // namespace

int sc_main(int argc, char** argv)
{
    std::vector<std::string> positional;
    std::string wadPath;
    std::uint64_t wadAddr = kDefaultWadAddr;
    std::uint64_t maxCycles = kDefaultMaxCycles;
    std::uint64_t frameLimit = 0;
    std::uint64_t keyHoldCycles = kDefaultHostKeyHoldCycles;
    bool maxCyclesGiven = false;

    auto usage = [&argv]() {
        std::cerr
            << "usage: " << argv[0]
            << " <dramsys-config> <firmware.hex>"
               " [cpu|npu|video|doom|doom_smoke] [options]\n"
               "  --max-cycles N       stop after N cycles (0 = no limit)\n"
               "  --wad PATH           preload a WAD file into DRAM\n"
               "  --wad-addr ADDR      WAD base address (default 0x00800000)\n"
               "  --frame-limit N      write at most N PPM frames (0 = all)\n"
               "  --key-hold-cycles N  release a held host key after N cycles\n";
    };

    for (int i = 1; i < argc; ++i) {
        const std::string arg = argv[i];
        if (arg == "--help" || arg == "-h") {
            usage();
            return 0;
        }
        if (arg == "--max-cycles" || arg == "--wad" ||
            arg == "--wad-addr" || arg == "--frame-limit" ||
            arg == "--key-hold-cycles") {
            if (i + 1 >= argc) {
                std::cerr << "[soc-smoke] missing value for " << arg << "\n";
                return 2;
            }
            const std::string value = argv[++i];
            if (arg == "--wad") {
                wadPath = value;
                continue;
            }
            std::uint64_t parsed = 0;
            if (!parseU64(value, parsed)) {
                std::cerr << "[soc-smoke] invalid value for " << arg
                          << ": " << value << "\n";
                return 2;
            }
            if (arg == "--max-cycles") {
                maxCycles = parsed;
                maxCyclesGiven = true;
            } else if (arg == "--wad-addr") {
                wadAddr = parsed;
            } else if (arg == "--frame-limit") {
                frameLimit = parsed;
            } else {
                keyHoldCycles = parsed;
            }
            continue;
        }
        if (!arg.empty() && arg[0] == '-') {
            std::cerr << "[soc-smoke] unknown option: " << arg << "\n";
            usage();
            return 2;
        }
        positional.push_back(arg);
    }

    if (positional.size() < 2 || positional.size() > 3) {
        usage();
        return 2;
    }
    const std::string configPath = positional[0];
    const std::string firmwarePath = positional[1];
    const std::string modeArg = positional.size() > 2 ? positional[2] : "cpu";
    SmokeMode mode = SmokeMode::Cpu;
    if (modeArg == "npu") {
        mode = SmokeMode::Npu;
    } else if (modeArg == "video") {
        mode = SmokeMode::Video;
    } else if (modeArg == "doom") {
        mode = SmokeMode::Doom;
    } else if (modeArg == "doom_smoke") {
        mode = SmokeMode::DoomSmoke;
    } else if (modeArg != "cpu") {
        std::cerr << "[soc-smoke] unknown mode: " << modeArg << "\n";
        return 2;
    }
    if (!maxCyclesGiven) {
        if (mode == SmokeMode::Doom)
            maxCycles = 0;
        else if (mode == SmokeMode::DoomSmoke)
            maxCycles = kDefaultDoomSmokeMaxCycles;
    }

    Verilated::commandArgs(argc, argv);
    try {
        auto config = DRAMSys::Config::from_path(configPath);
        DRAMSys::DRAMSys memory("dramSys", config);
        auto storage =
            std::make_unique<DRAMSys::PhysicalStorage>(memory.memorySize());
        memory.setBackingStore(storage->data());
        const std::uint64_t memoryBytes = memory.memorySize();
        const std::uint64_t loadLimit =
            memoryBytes < kDramWindowBytes ? memoryBytes : kDramWindowBytes;

        const std::size_t clearBytes =
            memoryBytes < kLowMemoryBytes
                ? static_cast<std::size_t>(memoryBytes)
                : kLowMemoryBytes;
        std::memset(storage->data(), 0, clearBytes);

        std::size_t firmwareBytes = 0;
        if (!loadFirmwareHex(firmwarePath, storage->data(), loadLimit,
                             firmwareBytes)) {
            std::cerr << "[soc-smoke] FAIL: could not load firmware\n";
            return 1;
        }

        if (!wadPath.empty()) {
            std::uint64_t wadBytes = 0;
            if (!loadWad(wadPath, storage->data(), wadAddr, loadLimit,
                         wadBytes)) {
                std::cerr << "[soc-smoke] FAIL: could not load WAD\n";
                return 1;
            }
            std::cout << "[soc-smoke] wad=" << wadPath
                      << " bytes=" << wadBytes
                      << " addr=0x" << std::hex << wadAddr << std::dec
                      << "\n";
        }

        std::vector<std::uint8_t> expected;
        if (mode == SmokeMode::Npu) {
            fillNpuOperands(storage->data(), expected);
        } else if (mode == SmokeMode::Cpu) {
            fillInputs(storage->data());
        }
        if (mode == SmokeMode::Cpu) {
            if (memoryBytes <= kHighReadAddr + sizeof(kHighReadSeed)) {
                std::cerr << "[soc-smoke] FAIL: DRAMSys memory too small "
                             "for the high DRAM test\n";
                return 1;
            }
            for (std::size_t i = 0; i < sizeof(kHighReadSeed); ++i) {
                storage->data()[kHighReadAddr + i] = static_cast<std::uint8_t>(
                    (kHighReadSeed >> (i * 8)) & 0xffu);
            }
        }

        HarnessOptions options;
        options.maxCycles = maxCycles;
        options.frameLimit = frameLimit;
        options.keyHoldCycles = keyHoldCycles;

        std::unique_ptr<HostInputMode> hostInputMode;
        if (isHostVideoMode(mode)) {
            std::signal(SIGINT, handleStopSignal);
            std::signal(SIGTERM, handleStopSignal);
            hostInputMode = std::make_unique<HostInputMode>();
        }

        auto top = std::make_unique<Vc930_soc_axi_verilator>();
        SocSmoke smoke("smoke", *top, storage->data(), memoryBytes, mode,
                       options);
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
                  << " memorySize=" << memoryBytes << "\n";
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
