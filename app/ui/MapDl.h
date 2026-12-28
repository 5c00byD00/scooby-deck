// Scooby Deck v3 — on-demand Wi-Fi offline map tile downloader (/maps/{z}/{x}/{y}.png).
// Copyright (C) 2026 Scooby Deck contributors. GPL-3.0-or-later.
#pragma once
#include <stdint.h>
#include <stddef.h>

namespace sd {
namespace mapdl {

static const uint16_t MAX_TILES = 500;
static const uint8_t  RADIUS_COUNT = 4;
static const uint8_t  ZOOM_COUNT = 3;

struct Config {
  uint8_t version;     // 1
  uint8_t radiusIdx;   // 0..3 -> 1, 2, 4, 8 km
  uint8_t zoomIdx;     // 0..2 -> 12-14, 13-15, 14-16
  uint8_t centerMode;  // 0 = GPS (fallback to Map), 1 = Map center
  char    ssid[33];
  char    pass[65];
};

enum State : uint8_t {
  ST_IDLE = 0,
  ST_WIFI,
  ST_NTP,
  ST_DOWNLOADING,
  ST_DONE,
  ST_CANCELLED,
  ST_ERROR
};

struct Progress {
  State    state;
  uint16_t done;
  uint16_t total;
  uint16_t skipped;
  uint16_t failed;
  bool     tlsInsecure;
  char     status[48];
};

Config&     config();
void        loadConfig();
void        saveConfig();
void        forgetCreds();

uint8_t     radiusKm(uint8_t idx);
const char* zoomLabel(uint8_t idx);
void        zoomBounds(uint8_t idx, uint8_t* zMin, uint8_t* zMax);

// Resolve active center based on config().centerMode; returns false if no valid coord (0,0).
bool        resolveCenter(int32_t* latE6, int32_t* lonE6, bool* usingGps = nullptr);
int         estimateTiles(int32_t latE6, int32_t lonE6, uint8_t radiusIdx, uint8_t zoomIdx);

bool        active();
Progress    progress();
bool        start(const char* ssid, const char* pass);
void        cancel();
void        waitStop(uint32_t timeoutMs);
void        tick();  // called on UI thread to apply deferred cache clears

}  // namespace mapdl
}  // namespace sd
