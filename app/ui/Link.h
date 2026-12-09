// Scooby Deck v3 — LINK / SIGNAL: the last frame heard and sent on each mesh.
// Copyright (C) 2026 Scooby Deck contributors. GPL-3.0-or-later.
#pragma once
#include <stdint.h>

namespace sd {
namespace link {

struct Frame {
  uint32_t ms;          // millis() when seen, 0 = never
  uint16_t len;
  int16_t  rssi;        // RX only
  int8_t   snr4;        // RX only, SNR x4
  // MeshCore
  uint8_t  route;       // ROUTE_TYPE_* (0 TFLOOD, 1 FLOOD, 2 DIRECT, 3 TDIRECT)
  uint8_t  ptype;       // PAYLOAD_TYPE_*
  uint8_t  hashSize;    // bytes per path hop
  uint8_t  hops;        // path hash count
  uint8_t  path[64];    // path bytes (hops * hashSize)
  // Meshtastic
  uint32_t from, to, id;
  uint8_t  hopLimit, hopStart, relay, nextHop, chanHash;
  bool     valid;       // header parsed
};
// index: mesh 0 = CORE, 1 = TASTIC; dir 0 = RX, 1 = TX
const Frame& last(uint8_t mesh, uint8_t dir);
uint32_t     seq();                     // bumps on every frame
uint32_t     count(uint8_t mesh, uint8_t dir);
const char*  mcTypeName(uint8_t t);     // "TXT", "ADVERT", ...
const char*  mcRouteName(uint8_t r);    // "FLOOD", "DIRECT"

}  // namespace link
}  // namespace sd
