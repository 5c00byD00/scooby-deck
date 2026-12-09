// Scooby Deck v3 — LINK / SIGNAL recorder (see Link.h). Fed by DualMeshRadioWrapper on the main
// loop task: MeshCore frames from recvRaw / startSendRaw, Meshtastic frames from
// popMeshtastic / queueMeshtastic. Only headers are parsed; nothing is sent.
// Copyright (C) 2026 Scooby Deck contributors. GPL-3.0-or-later.
#include <Arduino.h>
#include <string.h>
#include "Link.h"
#include "DualMeshRadioWrapper.h"
#include "lora_meshtastic.h"

namespace sd {
namespace link {

static Frame    s_f[2][2];
static uint32_t s_n[2][2];
static uint32_t s_seq = 0;

const Frame& last(uint8_t mesh, uint8_t dir) { return s_f[mesh & 1][dir & 1]; }
uint32_t seq() { return s_seq; }
uint32_t count(uint8_t mesh, uint8_t dir) { return s_n[mesh & 1][dir & 1]; }

const char* mcTypeName(uint8_t t) {
  static const char* const k[16] = { "REQ", "RESPONSE", "TXT", "ACK", "ADVERT", "GRP TXT", "GRP DATA",
                                     "ANON REQ", "PATH", "TRACE", "MULTIPART", "CONTROL", "T12", "T13",
                                     "T14", "RAW" };
  return k[t & 15];
}
const char* mcRouteName(uint8_t r) {
  switch (r & 3) { case 0: return "T-FLOOD"; case 1: return "FLOOD"; case 2: return "DIRECT"; default: return "T-DIRECT"; }
}

static void mcParse(Frame& f, const uint8_t* d, uint16_t n) {
  f.valid = false;
  if (n < 2) return;
  uint16_t i = 0;
  const uint8_t hdr = d[i++];
  f.route = hdr & 3;
  f.ptype = (hdr >> 2) & 15;
  if (f.route == 0 || f.route == 3) i += 4;   // transport codes
  if (i >= n) return;
  const uint8_t pl = d[i++];
  f.hashSize = (uint8_t)((pl >> 6) + 1);
  f.hops = pl & 63;
  const uint16_t bl = (uint16_t)f.hops * f.hashSize;
  if (f.hashSize > 3 || bl > sizeof f.path || i + bl > n) { f.hops = 0; return; }
  memcpy(f.path, d + i, bl);
  f.valid = true;
}

static void mtParse(Frame& f, const uint8_t* d, uint16_t n) {
  Meshtastic::Header h;
  f.valid = Meshtastic::parseHeader(d, (uint8_t)(n > 255 ? 255 : n), h);
  if (!f.valid) return;
  f.from = h.from; f.to = h.to; f.id = h.id;
  f.hopLimit = h.hopLimit; f.hopStart = h.hopStart;
  f.relay = h.relayNode; f.nextHop = h.nextHop; f.chanHash = h.channelHash;
}

}  // namespace link
}  // namespace sd

namespace DualMesh {
void onLinkFrame(uint8_t mesh, bool tx, const uint8_t* d, uint16_t n, int16_t rssi, int8_t snr4) {
  using namespace sd::link;
  if (!d || !n) return;
  mesh &= 1;
  Frame& f = s_f[mesh][tx ? 1 : 0];
  memset(&f, 0, sizeof f);
  f.ms = millis() | 1;
  f.len = n;
  f.rssi = rssi;
  f.snr4 = snr4;
  if (mesh == 0) mcParse(f, d, n); else mtParse(f, d, n);
  s_n[mesh][tx ? 1 : 0]++;
  s_seq++;
}
}
