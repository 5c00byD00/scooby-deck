// Scooby Deck v3 — GPS (see Gps.h). The receiver itself is upstream MeshCore's
// MicroNMEALocationProvider inside EnvironmentSensorManager (`sensors`), polled by main.cpp's
// loop. MeshCore adverts keep advert_loc_policy NONE: no location goes out on MeshCore.
// Copyright (C) 2026 Scooby Deck contributors. GPL-3.0-or-later.
#include <Arduino.h>
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include <target.h>
#include "Gps.h"
#include "Clock.h"
#include "DualMeshStore.h"
#include "DualMeshMt.h"

namespace sd {
namespace gps {

static Prefs s_p;
static bool s_loaded = false;
static uint32_t s_shareAt = 0, s_validSince = 0, s_timeSetAt = 0;
static bool s_shareDue = true;   // first fix after boot / after turning sharing on
static const uint32_t SHARE_EVERY_MS = 15u * 60u * 1000u;
static const uint32_t TIME_EVERY_MS = 30u * 60u * 1000u;

static void load() {
  if (s_loaded) return;
  s_loaded = true;
  Prefs p;
  memset(&p, 0, sizeof p);
  if (DualMesh::Store::get("gps3", &p, sizeof p) != (long)sizeof p || p.version != 1) {
    memset(&p, 0, sizeof p);
    p.version = 1; p.on = 1; p.share = 0;   // receiver on; position stays private until chosen
  }
  if (p.share > 2) p.share = 0;
  s_p = p;
}
Prefs& prefs() { load(); return s_p; }
void savePrefs() { DualMesh::Store::put("gps3", &s_p, sizeof s_p); s_shareDue = true; }
const char* shareName(uint8_t s) { return s == 1 ? "AREA ~730m" : s == 2 ? "EXACT" : "OFF"; }
uint32_t lastShareMs() { return s_shareAt; }

static LocationProvider* loc() { return sensors.getLocationProvider(); }

void apply() { sensors.setSettingValue("gps", prefs().on ? "1" : "0"); }
void begin() { load(); apply(); }

// "en:1 ub:1234 ua:12 ok:.. bad:.. na:.. sat:7 fix:1 fa:345 ..." (MicroNMEALocationProvider)
static uint32_t field(const char* s, const char* key, bool* never) {
  const char* p = strstr(s, key);
  if (never) *never = false;
  if (!p) { if (never) *never = true; return 0; }
  p += strlen(key);
  if (!strncmp(p, "never", 5)) { if (never) *never = true; return 0; }
  return (uint32_t)strtoul(p, nullptr, 10);
}

Status status() {
  Status st;
  memset(&st, 0, sizeof st);
  st.fixAgeMs = 0xFFFFFFFFu;
  LocationProvider* l = loc();
  st.on = prefs().on;
  if (!l) return st;
  char d[160];
  l->formatDiagnostics(d, sizeof d);
  bool never = false;
  st.uartBytes = field(d, " ub:", nullptr);
  const uint32_t ua = field(d, " ua:", &never);
  st.uart = !never && ua < 5000;
  const uint32_t fa = field(d, " fa:", &never);
  if (!never) st.fixAgeMs = fa;
  if (!st.on) return st;
  st.valid = l->isValid();
  st.sats = l->satellitesCount();
  if (st.valid) {
    st.latE6 = (int32_t)l->getLatitude();
    st.lonE6 = (int32_t)l->getLongitude();
    st.altM = (int32_t)(l->getAltitude() / 1000);
    const long t = l->getTimestamp();
    st.utc = t > 1700000000L ? (uint32_t)t : 0;
  }
  return st;
}

void tick(uint32_t now) {
  static uint32_t lastAt = 0;
  if (now - lastAt < 1000) return;
  lastAt = now;
  if (!prefs().on) { s_validSince = 0; return; }
  const Status st = status();
  if (!st.valid) { s_validSince = 0; return; }
  if (!s_validSince) s_validSince = now | 1;
  if (now - s_validSince < 3000) return;   // a few steady seconds first
  // System time from GPS (the provider also sets rtc_clock; this marks the source "GPS").
  if (st.utc && (clockSource() != CLK_GPS || now - s_timeSetAt >= TIME_EVERY_MS)) {
    clockSetUtc(st.utc, CLK_GPS);
    s_timeSetAt = now;
  }
  // Our own position on Meshtastic, only when chosen (SETUP > LOCATION > SHARE ON TASTIC).
  const uint8_t sh = prefs().share;
  if (!sh || !(st.latE6 || st.lonE6)) return;
  if (!s_shareDue && now - s_shareAt < SHARE_EVERY_MS) return;
  if (DualMesh::Mt::sendPosition(st.latE6 * 10, st.lonE6 * 10, st.altM, st.utc,
                                 (uint8_t)(st.sats > 255 ? 255 : (st.sats < 0 ? 0 : st.sats)), sh == 1 ? 15 : 32)) {
    s_shareAt = now | 1;
    s_shareDue = false;
  }
}

}  // namespace gps
}  // namespace sd
