// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Gridworkz

#include "axi_tlm_bridge.h"

#include <cstring>
#include <iostream>
#include <limits>

namespace grx930::dramsys
{

namespace
{
constexpr unsigned kAxiBeatBytes = 8;
constexpr unsigned kAxiSizeBytes = 3;
constexpr unsigned kAxiBurstIncr = 1;
} // namespace

AxiTlmBridge::AxiTlmBridge(const sc_core::sc_module_name& name)
    : sc_core::sc_module(name),
      tlmSocket("tlmSocket"),
      peq(this, &AxiTlmBridge::peqCallback),
      memoryManager(true)
{
    tlmSocket.register_nb_transport_bw(this, &AxiTlmBridge::nbTransportBw);
    refreshOutputs();
}

bool AxiTlmBridge::burstShapeValid(std::uint8_t size,
                                   std::uint8_t burst) const
{
    return size == kAxiSizeBytes && burst == kAxiBurstIncr;
}

bool AxiTlmBridge::burstSpan(std::uint64_t address, std::uint16_t beats,
                             std::uint64_t& firstLine,
                             std::uint16_t& lineCount) const
{
    const std::uint64_t bytes =
        static_cast<std::uint64_t>(beats) * kAxiBeatBytes;
    if (bytes == 0 ||
        bytes - 1u > std::numeric_limits<std::uint64_t>::max() - address) {
        return false;
    }
    const std::uint64_t first = address / kDataBytes;
    const std::uint64_t last = (address + bytes - 1u) / kDataBytes;
    const std::uint64_t count = last - first + 1u;
    if (count > kMaxChunks) {
        return false;
    }
    firstLine = first;
    lineCount = static_cast<std::uint16_t>(count);
    return true;
}

std::uint64_t AxiTlmBridge::readBeatData(const ReadSlot& tx,
                                         std::uint8_t beat) const
{
    if (tx.malformed || tx.lineCount == 0) {
        return 0;
    }
    std::uint64_t value = 0;
    const std::uint64_t beatBase =
        tx.address + static_cast<std::uint64_t>(beat) * kAxiBeatBytes;
    for (std::size_t byte = 0; byte < kAxiBeatBytes; ++byte) {
        const std::uint64_t addr = beatBase + byte;
        const std::uint64_t line = addr / kDataBytes;
        if (line < tx.firstLine) {
            continue;
        }
        const std::uint64_t chunk = line - tx.firstLine;
        if (chunk >= tx.lineCount) {
            continue;
        }
        const std::size_t offset = static_cast<std::size_t>(addr % kDataBytes);
        value |= static_cast<std::uint64_t>(
                     tx.chunks[static_cast<std::size_t>(chunk)][offset])
                 << (byte * 8);
    }
    return value;
}

std::size_t AxiTlmBridge::freeReadSlot() const
{
    for (std::size_t i = 0; i < kMaxReads; ++i) {
        if (!readSlots[i].active) {
            return i;
        }
    }
    return kMaxReads;
}

std::size_t AxiTlmBridge::freeWriteSlot() const
{
    for (std::size_t i = 0; i < kMaxWrites; ++i) {
        if (!writeSlots[i].active) {
            return i;
        }
    }
    return kMaxWrites;
}

void AxiTlmBridge::fail(const char* message)
{
    ok = false;
    std::cerr << "[AxiTlmBridge] ERROR: " << message << "\n";
}

tlm::tlm_sync_enum AxiTlmBridge::nbTransportBw(tlm::tlm_generic_payload& payload,
                                               tlm::tlm_phase& phase,
                                               sc_core::sc_time& delay)
{
    peq.notify(payload, phase, delay);
    return tlm::TLM_ACCEPTED;
}

void AxiTlmBridge::pumpTlmRequests()
{
    if (awaitingEndReq != nullptr || tlmRequests.empty()) {
        return;
    }
    tlm::tlm_generic_payload* payload = tlmRequests.front();
    tlmRequests.pop_front();
    awaitingEndReq = payload;
    tlm::tlm_phase phase = tlm::BEGIN_REQ;
    sc_core::sc_time delay = sc_core::SC_ZERO_TIME;
    if (tlmSocket->nb_transport_fw(*payload, phase, delay) != tlm::TLM_ACCEPTED) {
        fail("BEGIN_REQ was not accepted");
    }
}

void AxiTlmBridge::peqCallback(tlm::tlm_generic_payload& payload,
                               const tlm::tlm_phase& phase)
{
    if (phase == tlm::END_REQ) {
        if (awaitingEndReq != &payload) {
            fail("unexpected END_REQ payload");
        } else {
            awaitingEndReq = nullptr;
        }
        pumpTlmRequests();
        return;
    }
    if (phase != tlm::BEGIN_RESP) {
        fail("unexpected TLM backward phase");
        return;
    }

    auto it = payloadRefs.find(&payload);
    if (it == payloadRefs.end()) {
        fail("BEGIN_RESP for an unknown payload");
        return;
    }
    const PayloadRef ref = it->second;
    payloadRefs.erase(it);

    const bool tlmOk = payload.get_response_status() == tlm::TLM_OK_RESPONSE;
    if (ref.isWrite) {
        WriteSlot& tx = writeSlots[ref.slot];
        if (!tx.active) {
            fail("write response for an inactive slot");
        } else {
            if (!tlmOk) {
                tx.resp = kRespSlverr;
            }
            ++tx.completedChunks;
            if (!tx.respReady && tx.completedChunks == tx.lineCount) {
                tx.respReady = true;
                writeReadyOrder.push_back(ref.slot);
            }
        }
    } else {
        ReadSlot& tx = readSlots[ref.slot];
        if (!tx.active) {
            fail("read response for an inactive slot");
        } else {
            if (!tlmOk) {
                tx.resp = kRespSlverr;
            }
            if (ref.chunk < tx.lineCount) {
                if (tlmOk && payload.get_data_ptr() != nullptr) {
                    std::memcpy(tx.chunks[ref.chunk].data(),
                                payload.get_data_ptr(), kDataBytes);
                }
            } else {
                fail("read response chunk index out of range");
            }
            ++tx.completedChunks;
            if (!tx.respReady && tx.completedChunks == tx.lineCount) {
                tx.respReady = true;
                readReadyOrder.push_back(ref.slot);
            }
        }
    }

    tlm::tlm_phase nextPhase = tlm::END_RESP;
    sc_core::sc_time delay = sc_core::sc_time::from_value(1);
    if (tlmSocket->nb_transport_fw(payload, nextPhase, delay) != tlm::TLM_ACCEPTED) {
        fail("END_RESP was not accepted");
    }
    payload.release();
}

void AxiTlmBridge::enqueueReadChunks(std::size_t slot)
{
    ReadSlot& tx = readSlots[slot];
    for (std::uint16_t chunk = 0; chunk < tx.lineCount; ++chunk) {
        tlm::tlm_generic_payload* payload = memoryManager.allocate(kDataBytes);
        if (payload == nullptr) {
            tx.malformed = true;
            tx.resp = kRespSlverr;
            ++tx.completedChunks;
            fail("read payload allocation failed");
            continue;
        }
        payload->acquire();
        payload->set_command(tlm::TLM_READ_COMMAND);
        payload->set_address((tx.firstLine + chunk) * kDataBytes);
        payload->set_data_length(kDataBytes);
        payload->set_streaming_width(kDataBytes);
        payload->set_byte_enable_ptr(nullptr);
        payload->set_byte_enable_length(0);
        payload->set_dmi_allowed(false);
        payload->set_response_status(tlm::TLM_INCOMPLETE_RESPONSE);
        payloadRefs[payload] = PayloadRef{false, slot, chunk};
        tlmRequests.push_back(payload);
    }
    if (!tx.respReady && tx.completedChunks == tx.lineCount) {
        tx.respReady = true;
        readReadyOrder.push_back(slot);
    }
    pumpTlmRequests();
}

void AxiTlmBridge::enqueueWriteChunks(std::size_t slot)
{
    WriteSlot& tx = writeSlots[slot];
    for (std::uint16_t chunk = 0; chunk < tx.lineCount; ++chunk) {
        tlm::tlm_generic_payload* payload = memoryManager.allocate(kDataBytes);
        if (payload == nullptr) {
            tx.resp = kRespSlverr;
            ++tx.completedChunks;
            fail("write payload allocation failed");
            continue;
        }
        payload->acquire();
        payload->set_command(tlm::TLM_WRITE_COMMAND);
        payload->set_address((tx.firstLine + chunk) * kDataBytes);
        payload->set_data_length(kDataBytes);
        payload->set_streaming_width(kDataBytes);
        payload->set_byte_enable_ptr(tx.byteEnable[chunk].data());
        payload->set_byte_enable_length(kDataBytes);
        payload->set_dmi_allowed(false);
        payload->set_response_status(tlm::TLM_INCOMPLETE_RESPONSE);
        std::memcpy(payload->get_data_ptr(), tx.chunks[chunk].data(),
                    kDataBytes);
        payloadRefs[payload] = PayloadRef{true, slot, chunk};
        tlmRequests.push_back(payload);
    }
    if (!tx.respReady && tx.completedChunks == tx.lineCount) {
        tx.respReady = true;
        writeReadyOrder.push_back(slot);
    }
    pumpTlmRequests();
}

void AxiTlmBridge::acceptAr()
{
    const std::size_t slot = freeReadSlot();
    if (slot == kMaxReads) {
        fail("AR accepted without a free read slot");
        return;
    }
    ReadSlot& tx = readSlots[slot];
    tx = ReadSlot{};
    tx.active = true;
    tx.id = pins.arid;
    tx.address = pins.araddr;
    tx.seq = nextSeq++;
    tx.beats = static_cast<std::uint16_t>(static_cast<unsigned>(pins.arlen) + 1u);
    tx.resp = kRespOkay;
    if (!burstShapeValid(pins.arsize, pins.arburst) ||
        !burstSpan(tx.address, tx.beats, tx.firstLine, tx.lineCount)) {
        tx.malformed = true;
        tx.resp = kRespSlverr;
        tx.respReady = true;
        readReadyOrder.push_back(slot);
        return;
    }
    enqueueReadChunks(slot);
}

void AxiTlmBridge::acceptAw()
{
    const std::size_t slot = freeWriteSlot();
    if (slot == kMaxWrites) {
        fail("AW accepted without a free write slot");
        return;
    }
    WriteSlot& tx = writeSlots[slot];
    tx = WriteSlot{};
    tx.active = true;
    tx.id = pins.awid;
    tx.address = pins.awaddr;
    tx.seq = nextSeq++;
    tx.beats = static_cast<std::uint16_t>(static_cast<unsigned>(pins.awlen) + 1u);
    tx.resp = kRespOkay;
    for (auto& enables : tx.byteEnable) {
        enables.fill(TLM_BYTE_DISABLED);
    }
    if (!burstShapeValid(pins.awsize, pins.awburst) ||
        !burstSpan(tx.address, tx.beats, tx.firstLine, tx.lineCount)) {
        tx.malformed = true;
        tx.resp = kRespSlverr;
    }
    writeDataOrder.push_back(slot);
}

void AxiTlmBridge::acceptW()
{
    if (writeDataOrder.empty()) {
        fail("W accepted without an AW slot");
        return;
    }
    const std::size_t slot = writeDataOrder.front();
    WriteSlot& tx = writeSlots[slot];
    if (!tx.active || tx.dataComplete) {
        fail("W accepted for an inactive write slot");
        writeDataOrder.pop_front();
        return;
    }

    if (!tx.malformed) {
        const std::uint64_t beatBase =
            tx.address + static_cast<std::uint64_t>(tx.beat) * kAxiBeatBytes;
        for (std::size_t byte = 0; byte < kAxiBeatBytes; ++byte) {
            if ((pins.wstrb & (1u << byte)) == 0u) {
                continue;
            }
            const std::uint64_t addr = beatBase + byte;
            const std::uint64_t line = addr / kDataBytes;
            if (line < tx.firstLine) {
                continue;
            }
            const std::uint64_t chunk = line - tx.firstLine;
            if (chunk >= tx.lineCount) {
                continue;
            }
            const std::size_t chunkIdx = static_cast<std::size_t>(chunk);
            const std::size_t offset =
                static_cast<std::size_t>(addr % kDataBytes);
            tx.chunks[chunkIdx][offset] = static_cast<std::uint8_t>(
                (pins.wdata >> (byte * 8)) & 0xffu);
            tx.byteEnable[chunkIdx][offset] = TLM_BYTE_ENABLED;
        }
    }

    if (pins.wlast != (static_cast<unsigned>(tx.beat) + 1u == tx.beats)) {
        tx.malformed = true;
        fail("WLAST does not match the AWLEN burst length");
    }

    if (static_cast<unsigned>(tx.beat) + 1u < tx.beats) {
        ++tx.beat;
        return;
    }

    tx.dataComplete = true;
    writeDataOrder.pop_front();
    if (tx.malformed) {
        tx.resp = kRespSlverr;
        tx.respReady = true;
        writeReadyOrder.push_back(slot);
    } else {
        enqueueWriteChunks(slot);
    }
}

void AxiTlmBridge::onReadBeat()
{
    if (currentRead < 0) {
        fail("R beat accepted with no active read");
        return;
    }
    ReadSlot& tx = readSlots[currentRead];
    if (static_cast<unsigned>(tx.beat) + 1u >= tx.beats) {
        tx.active = false;
        tx.respReady = false;
        currentRead = -1;
    } else {
        ++tx.beat;
    }
}

void AxiTlmBridge::onWriteResponse()
{
    if (currentWriteResponse < 0) {
        fail("B response accepted with no active write");
        return;
    }
    WriteSlot& tx = writeSlots[currentWriteResponse];
    tx.active = false;
    tx.respReady = false;
    currentWriteResponse = -1;
}

int AxiTlmBridge::selectRead()
{
    for (auto it = readReadyOrder.begin(); it != readReadyOrder.end();) {
        const std::size_t slot = *it;
        const ReadSlot& tx = readSlots[slot];
        if (!tx.active || !tx.respReady) {
            it = readReadyOrder.erase(it);
            continue;
        }
        bool blocked = false;
        for (std::size_t i = 0; i < kMaxReads; ++i) {
            const ReadSlot& other = readSlots[i];
            if (other.active && other.id == tx.id && other.seq < tx.seq) {
                blocked = true;
                break;
            }
        }
        if (!blocked) {
            readReadyOrder.erase(it);
            return static_cast<int>(slot);
        }
        ++it;
    }
    return -1;
}

int AxiTlmBridge::selectWriteResponse()
{
    for (auto it = writeReadyOrder.begin(); it != writeReadyOrder.end();) {
        const std::size_t slot = *it;
        const WriteSlot& tx = writeSlots[slot];
        if (!tx.active || !tx.respReady) {
            it = writeReadyOrder.erase(it);
            continue;
        }
        bool blocked = false;
        for (std::size_t i = 0; i < kMaxWrites; ++i) {
            const WriteSlot& other = writeSlots[i];
            if (other.active && other.id == tx.id && other.seq < tx.seq) {
                blocked = true;
                break;
            }
        }
        if (!blocked) {
            writeReadyOrder.erase(it);
            return static_cast<int>(slot);
        }
        ++it;
    }
    return -1;
}

void AxiTlmBridge::refreshOutputs()
{
    pins.arready = (freeReadSlot() != kMaxReads);
    pins.awready = (freeWriteSlot() != kMaxWrites);
    pins.wready = false;
    if (!writeDataOrder.empty()) {
        const WriteSlot& tx = writeSlots[writeDataOrder.front()];
        pins.wready = tx.active && !tx.dataComplete;
    }

    if (currentRead < 0) {
        currentRead = selectRead();
    }
    if (currentRead >= 0) {
        const ReadSlot& tx = readSlots[currentRead];
        pins.rvalid = true;
        pins.rid = tx.id;
        pins.rdata = readBeatData(tx, tx.beat);
        pins.rresp = tx.resp;
        pins.rlast = (static_cast<unsigned>(tx.beat) + 1u >= tx.beats);
    } else {
        pins.rvalid = false;
        pins.rid = 0;
        pins.rdata = 0;
        pins.rresp = 0;
        pins.rlast = false;
    }

    if (currentWriteResponse < 0) {
        currentWriteResponse = selectWriteResponse();
    }
    if (currentWriteResponse >= 0) {
        const WriteSlot& tx = writeSlots[currentWriteResponse];
        pins.bvalid = true;
        pins.bid = tx.id;
        pins.bresp = tx.resp;
    } else {
        pins.bvalid = false;
        pins.bid = 0;
        pins.bresp = 0;
    }
}

void AxiTlmBridge::posedge()
{
    const bool rFire = pins.rvalid && pins.rready;
    const bool bFire = pins.bvalid && pins.bready;
    const bool arFire = pins.arvalid && pins.arready;
    const bool awFire = pins.awvalid && pins.awready;
    const bool wFire = pins.wvalid && pins.wready;

    if (rFire) {
        onReadBeat();
    }
    if (bFire) {
        onWriteResponse();
    }
    if (arFire) {
        acceptAr();
    }
    if (awFire) {
        acceptAw();
    }
    if (wFire) {
        acceptW();
    }
    refreshOutputs();
}

} // namespace grx930::dramsys
