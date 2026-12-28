// DualMesh — one SX1262, two meshes. A drop-in WRAPPER_CLASS for WadaMesh's
// MeshCore stack: MeshCore's Dispatcher sees an ordinary radio, while a task
// on core 0 owns the chip and time-slices it between the MeshCore profile
// ("home") and the Meshtastic profile ("peek"), the way SquachWatch-CYD's
// T-Deck BOTH mode does (lora_sniffer.cpp homeAndPeek(), GPL-3.0).
//
// Modes: DUAL (home MeshCore + CAD peeks at Meshtastic), MESHCORE only,
// MESHTASTIC only (continuous RX on that profile, the other stack's TX off).
#pragma once
#include <helpers/radiolib/CustomSX1262Wrapper.h>
#include "lora_pkt.h"

namespace DualMesh {
struct RadioProfile {
    float    freq;       // MHz
    float    bw;         // kHz
    uint8_t  sf;
    uint8_t  cr;         // 5..8
    uint8_t  sync;       // RadioLib one-byte form: 0x12 MeshCore, 0x2B Meshtastic
    uint16_t preamble;   // symbols
    bool operator==(const RadioProfile& o) const {
        return freq == o.freq && bw == o.bw && sf == o.sf && cr == o.cr && sync == o.sync && preamble == o.preamble;
    }
};
enum OnProfile : uint8_t { ON_NONE = 0, ON_MESHCORE = 1, ON_MESHTASTIC = 2, ON_TX = 3, ON_PAUSED = 4 };
struct RadioStats {
    uint32_t mcRx, mtRx, mcTx, mtTx, mcTxFail, mtTxFail, peeks, cadHits, peekFrames, crcErr, txDeferred;
    int16_t  noise;
    // v0.1.1 RX diagnostics, Meshtastic profile only
    uint32_t mtPre;        // PREAMBLE_DETECTED while on the Meshtastic profile
    uint32_t mtHdr;        // HEADER_VALID
    uint32_t mtHdrErr;     // HEADER_ERR
    uint32_t mtCrcErr;     // CRC_ERR / read error (frame dropped)
    uint32_t mcCrcErr;     // same, MeshCore profile
    uint32_t cadMiss;      // CAD hit, but no preamble/header followed
    uint32_t rearms;       // watchdog / level-poll RX re-arms
    uint32_t levelIrqs;    // IRQs found by polling DIO1 (no edge seen)
    int16_t  mtLastRssi;   // dBm, last Meshtastic frame (good or bad CRC)
    int16_t  mtLastSnr4;   // SNR x4
    uint8_t  mtLastLen;
    uint32_t mtLastMs;     // millis() of that frame, 0 = never
};
}

namespace DualMesh {
// v3: every frame that goes on / comes off the air through this wrapper (main loop task only):
// mesh 0 = MeshCore, 1 = Meshtastic. Implemented by the UI (ui/Link.cpp, LINK / SIGNAL page).
void onLinkFrame(uint8_t mesh, bool tx, const uint8_t* d, uint16_t n, int16_t rssi, int8_t snr4);
}

class DualMeshRadioWrapper : public CustomSX1262Wrapper {
public:
    DualMeshRadioWrapper(CustomSX1262& radio, mesh::MainBoard& board) : CustomSX1262Wrapper(radio, board) {}

    // mesh::Radio / RadioLibWrapper overrides (MeshCore's side)
    void     begin() override;
    int      recvRaw(uint8_t* bytes, int sz) override;
    uint32_t getEstAirtimeFor(int len_bytes) override;
    bool     startSendRaw(const uint8_t* bytes, int len) override;
    bool     isSendComplete() override;
    void     onSendFinished() override;
    bool     isInRecvMode() const override;
    bool     isReceiving() override;
    void     setParams(float freq, float bw, uint8_t sf, uint8_t cr) override;
    float    getCurrentRSSI() override;
    float    getLastRSSI() const override;
    float    getLastSNR() const override;
    float    packetScore(float snr, int packet_len) override;
    uint8_t  getSpreadingFactor() const override;
    void     powerOff() override;
    void     loop() override;
    void     resetAGC() override;
    bool     setRxBoostedGainMode(bool en) override;
    bool     getRxBoostedGainMode() const override { return _boosted; }
    // Hide the base's direct-SPI helpers: the radio task applies them.
    void     setTxPower(int8_t dbm);
    uint32_t getRngSeed();
    // v3: upstream MeshCore has no radio mutex (WadaMesh's core had one); the
    // wrapper keeps its own recursive lock around out-of-task chip access.
    void     radioAcquire();
    void     radioRelease();

    // DualMesh side
    // The spectrum analyser drives the chip itself: park the task first.
    void     pauseForSpectrum(bool on);
    bool     paused() const { return _paused; }
    bool     parked() const { return _parked; }
    // Sweep helpers (UI thread). spectrumBegin parks DualMesh and puts the SX1262
    // in RX; spectrumSample retunes and returns instantaneous RSSI in dBm.
    // spectrumEnd restores the MeshCore / Meshtastic profiles.
    bool     spectrumBegin(float bwKHz);
    bool     spectrumSample(float freqMHz, int16_t* rssiDbm);
    void     spectrumEnd();
    // A ready Meshtastic frame; false when the queue is full or Meshtastic is off.
    bool     queueMeshtastic(const uint8_t* f, uint16_t n);
    // The next Meshtastic frame heard, false when none.
    bool     popMeshtastic(Lora::Packet& pk);
    // Re-read DualMesh::cfg() (mode, profiles) on the task's next turn.
    void     configChanged() { _cfgDirty = true; }
    uint8_t  onProfile() const { return _on; }
    DualMesh::RadioStats stats() const { return _st; }
    DualMesh::RadioProfile mcProfile() const { return _mc; }
    DualMesh::RadioProfile mtProfile() const { return _mt; }
    uint32_t homeMs() const;
    uint32_t mtWindowMs() const;   // Dual: Meshtastic RX window
    bool     cadLooks() const;     // Dual: legacy CAD peeks instead of RX windows

    // internal, used by the task
    void     taskBody();

private:
    bool applyProfile(const DualMesh::RadioProfile& p);
    bool startRx();
    bool waitIrq(uint32_t ms);
    void listen(uint8_t which, uint32_t ms);
    void peek();
    void doTx(uint8_t which);
    void readFrame(uint8_t which);
    void refreshProfiles();
    bool mcTxWanted() const;

    DualMesh::RadioProfile _mc { 910.525f, 62.5f, 7, 5, 0x12, 32 };
    DualMesh::RadioProfile _mt { 913.875f, 250.0f, 10, 5, 0x2B, 16 };
    DualMesh::RadioProfile _applied { 0, 0, 0, 0, 0, 0 };
    float   _calFreq = 0;         // band the image calibration was last run for
    uint32_t _lastIrqMs = 0;      // last radio event, for the re-arm watchdog
    float   _mcFreq = 910.525f, _mcBw = 62.5f;
    uint8_t _mcSf = 7, _mcCr = 5;
    volatile bool    _cfgDirty = true;
    volatile bool    _paused = false;
    volatile bool    _parked = false;
    volatile bool    _off = false;
    volatile bool    _agc = false;
    volatile bool    _boosted = false;
    volatile bool    _boostDirty = false;
    volatile int8_t  _txDbm = 22;
    volatile bool    _txDbmDirty = true;
    volatile uint8_t _on = DualMesh::ON_NONE;
    volatile uint8_t _mode = 0;
    volatile uint32_t _busyUntil = 0;
    bool     _rxOn = false;
    float    _lastRssi = 0, _lastSnr = 0;
    volatile float _curRssi = -120;
    DualMesh::RadioStats _st {};
};
