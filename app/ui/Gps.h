// Scooby Deck v3 — onboard GPS (T-Deck Plus, NMEA on Serial1 at 38400): on/off, fix readout,
// system time from GPS, and optionally our own position on Meshtastic (/dm_gps3.bin).
// Copyright (C) 2026 Scooby Deck contributors. GPL-3.0-or-later.
#pragma once
#include <stdint.h>

namespace sd {
namespace gps {

struct Prefs {
  uint8_t version;   // 1
  uint8_t on;        // receiver parsing on (default on)
  uint8_t share;     // our position on TASTIC: 0 OFF, 1 AREA (~730 m), 2 EXACT
  uint8_t reserved[5];
};
static_assert(sizeof(Prefs) == 8, "gps Prefs layout");
Prefs&      prefs();
void        savePrefs();
const char* shareName(uint8_t s);

struct Status {
  bool     on;          // parsing enabled
  bool     uart;        // NMEA bytes seen in the last 5 s
  bool     valid;       // a fix
  long     sats;
  int32_t  latE6, lonE6;   // millionths of a degree
  int32_t  altM;
  uint32_t utc;         // GPS time (Unix), 0 if none
  uint32_t uartBytes;   // since boot
  uint32_t fixAgeMs;    // 0xFFFFFFFF = never
  // Course / speed from successive fixes (T-Deck Plus has no magnetometer).
  bool     moving;      // speed above ~0.7 m/s
  uint16_t cogDeg;      // 0..359 true, valid when moving
  uint16_t speedCms;    // cm/s
};
Status   status();
uint32_t lastShareMs();   // 0 = never
void     begin();         // after the UI prefs: apply on/off
void     apply();         // prefs().on -> the receiver
void     tick(uint32_t now);

}  // namespace gps
}  // namespace sd
