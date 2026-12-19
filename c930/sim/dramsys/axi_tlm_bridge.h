// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Gridworkz
//
// AXI4 slave to DRAMSys TLM-2.0 bridge.
//
// Supported AXI requests are INCR bursts with 8-byte beats (size = 3) on a
// 64-bit AXI bus, from 1 to 256 beats. The start address can be unaligned to
// 64 bytes or to the 8-byte beat size; bytes are mapped contiguously from the
// exact start address, matching c930_ddr and the NPU DMA.
//
// Each burst is split into the 64-byte aligned lines it touches. Each line
// maps to one 64-byte DRAMSys TLM transaction. A write sends one TLM write per
// touched line with byte enables from WSTRB, so bytes outside the burst or
// masked by WSTRB keep their previous data. A read fetches every touched line
// and then streams the AXI R beats from those line buffers.
//
// Read and write channels each hold up to kMaxReads / kMaxWrites outstanding
// requests. Responses are matched by AXI ID and may complete out of order
// across IDs; same-ID responses stay ordered. All TLM chunks of one burst must
// complete before that burst returns its R or B response.
//
// Unsupported sizes or burst types get SLVERR.
//
// The AXI side is a pin-level synchronous slave. The caller sets input pins,
// calls posedge() once per AXI clock edge, and advances SystemC time between
// edges so DRAMSys TLM callbacks can run.

#ifndef C930_SIM_DRAMSYS_AXI_TLM_BRIDGE_H
#define C930_SIM_DRAMSYS_AXI_TLM_BRIDGE_H

#include <DRAMSys/DRAMSys.h>
#include <DRAMSys/common/MemoryManager.h>

#include <systemc>
#include <tlm>
#include <tlm_utils/peq_with_cb_and_phase.h>
#include <tlm_utils/simple_initiator_socket.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <unordered_map>

namespace grx930::dramsys
{

struct AxiSlavePins
{
    // Inputs: AXI master -> bridge.
    bool arvalid = false;
    std::uint32_t arid = 0;
    std::uint64_t araddr = 0;
    std::uint8_t arlen = 0;
    std::uint8_t arsize = 3;
    std::uint8_t arburst = 1;
    bool rready = false;

    bool awvalid = false;
    std::uint32_t awid = 0;
    std::uint64_t awaddr = 0;
    std::uint8_t awlen = 0;
    std::uint8_t awsize = 3;
    std::uint8_t awburst = 1;
    bool wvalid = false;
    std::uint64_t wdata = 0;
    std::uint8_t wstrb = 0;
    bool wlast = false;
    bool bready = false;

    // Outputs: bridge -> AXI master.
    bool arready = false;
    bool rvalid = false;
    std::uint32_t rid = 0;
    std::uint64_t rdata = 0;
    std::uint8_t rresp = 0;
    bool rlast = false;

    bool awready = false;
    bool wready = false;
    bool bvalid = false;
    std::uint32_t bid = 0;
    std::uint8_t bresp = 0;
};

class AxiTlmBridge : public sc_core::sc_module
{
public:
    static constexpr std::size_t kDataBytes = 64;
    static constexpr std::size_t kMaxBurstBeats = 256;
    // A 256-beat burst can start at line offset 63 and touch 33 lines.
    static constexpr std::size_t kMaxChunks = 34;
    static constexpr std::size_t kMaxReads = 4;
    static constexpr std::size_t kMaxWrites = 4;
    static constexpr std::uint8_t kRespOkay = 0;
    static constexpr std::uint8_t kRespSlverr = 2;

    tlm_utils::simple_initiator_socket<AxiTlmBridge> tlmSocket;
    AxiSlavePins pins;
    bool ok = true;

    explicit AxiTlmBridge(const sc_core::sc_module_name& name);

    // Process one rising AXI clock edge using the current pins, then drive the
    // output pins for the next cycle.
    void posedge();

private:
    struct ReadSlot
    {
        bool active = false;
        bool respReady = false;
        bool malformed = false;
        std::uint32_t id = 0;
        std::uint64_t address = 0;
        std::uint64_t seq = 0;
        std::uint8_t beat = 0;
        std::uint16_t beats = 1;
        std::uint64_t firstLine = 0;
        std::uint16_t lineCount = 0;
        std::uint16_t completedChunks = 0;
        std::uint8_t resp = kRespOkay;
        std::array<std::array<std::uint8_t, kDataBytes>, kMaxChunks> chunks{};
    };

    struct WriteSlot
    {
        bool active = false;
        bool dataComplete = false;
        bool respReady = false;
        bool malformed = false;
        std::uint32_t id = 0;
        std::uint64_t address = 0;
        std::uint64_t seq = 0;
        std::uint8_t beat = 0;
        std::uint16_t beats = 1;
        std::uint64_t firstLine = 0;
        std::uint16_t lineCount = 0;
        std::uint16_t completedChunks = 0;
        std::uint8_t resp = kRespOkay;
        std::array<std::array<std::uint8_t, kDataBytes>, kMaxChunks> chunks{};
        std::array<std::array<std::uint8_t, kDataBytes>, kMaxChunks>
            byteEnable{};
    };

    struct PayloadRef
    {
        bool isWrite = false;
        std::size_t slot = 0;
        std::uint16_t chunk = 0;
    };

    tlm_utils::peq_with_cb_and_phase<AxiTlmBridge> peq;
    DRAMSys::MemoryManager memoryManager;

    std::array<ReadSlot, kMaxReads> readSlots{};
    std::array<WriteSlot, kMaxWrites> writeSlots{};
    std::deque<std::size_t> readReadyOrder;
    std::deque<std::size_t> writeDataOrder;
    std::deque<std::size_t> writeReadyOrder;
    std::unordered_map<tlm::tlm_generic_payload*, PayloadRef> payloadRefs;
    std::deque<tlm::tlm_generic_payload*> tlmRequests;
    tlm::tlm_generic_payload* awaitingEndReq = nullptr;

    int currentRead = -1;
    int currentWriteResponse = -1;
    std::uint64_t nextSeq = 1;

    tlm::tlm_sync_enum nbTransportBw(tlm::tlm_generic_payload& payload,
                                     tlm::tlm_phase& phase,
                                     sc_core::sc_time& delay);
    void peqCallback(tlm::tlm_generic_payload& payload, const tlm::tlm_phase& phase);
    void pumpTlmRequests();

    void acceptAr();
    void acceptAw();
    void acceptW();
    void onReadBeat();
    void onWriteResponse();
    void refreshOutputs();

    std::size_t freeReadSlot() const;
    std::size_t freeWriteSlot() const;
    int selectRead();
    int selectWriteResponse();
    bool burstShapeValid(std::uint8_t size, std::uint8_t burst) const;
    bool burstSpan(std::uint64_t address, std::uint16_t beats,
                   std::uint64_t& firstLine, std::uint16_t& lineCount) const;
    std::uint64_t readBeatData(const ReadSlot& tx, std::uint8_t beat) const;
    void enqueueReadChunks(std::size_t slot);
    void enqueueWriteChunks(std::size_t slot);
    void fail(const char* message);
};

} // namespace grx930::dramsys

#endif // C930_SIM_DRAMSYS_AXI_TLM_BRIDGE_H
