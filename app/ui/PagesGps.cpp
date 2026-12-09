// Scooby Deck v3 — SETUP > LOCATION: the onboard GPS (fix, satellites, lat/lon, time) and
// whether our own position goes out on Meshtastic. Live: refreshed 4x a second.
// Copyright (C) 2026 Scooby Deck contributors. GPL-3.0-or-later.
#include <Arduino.h>
#include <stdlib.h>
#include "Ui.h"
#include "Gps.h"
#include "Clock.h"

namespace sd {

static lv_obj_t *s_rStat, *s_rSats, *s_rLat, *s_rLon, *s_rAlt, *s_rAge, *s_rUtc, *s_rClk, *s_rData, *s_rSent;

static void onCb(lv_event_t*) {
  gps::Prefs& p = gps::prefs();
  p.on = !p.on;
  gps::savePrefs();
  gps::apply();
  go(P_SET_GPS);
}
static void shareCb(lv_event_t*) {
  gps::Prefs& p = gps::prefs();
  p.share = (uint8_t)((p.share + 1) % 3);
  gps::savePrefs();
  go(P_SET_GPS);
}

static void deg(char* out, size_t cap, int32_t e6, char pos, char neg) {
  const uint32_t a = (uint32_t)labs((long)e6);
  snprintf(out, cap, "%lu.%06lu %c", (unsigned long)(a / 1000000), (unsigned long)(a % 1000000), e6 < 0 ? neg : pos);
}

void refreshGps(uint32_t now) {
  if (!s_rStat) return;
  const gps::Status st = gps::status();
  char b[40];
  if (!st.on) rowSet(s_rStat, "OFF");
  else if (!st.uart) rowSet(s_rStat, "NO DATA (check GPS)");
  else if (!st.valid) rowSet(s_rStat, "SEARCHING...");
  else rowSet(s_rStat, st.sats >= 4 ? "3D FIX" : "2D FIX");
  snprintf(b, sizeof b, "%ld", st.on ? st.sats : 0L);
  rowSet(s_rSats, b);
  if (st.valid) {
    deg(b, sizeof b, st.latE6, 'N', 'S'); rowSet(s_rLat, b);
    deg(b, sizeof b, st.lonE6, 'E', 'W'); rowSet(s_rLon, b);
    snprintf(b, sizeof b, "%ld m", (long)st.altM); rowSet(s_rAlt, b);
  } else {
    rowSet(s_rLat, "-"); rowSet(s_rLon, "-"); rowSet(s_rAlt, "-");
  }
  if (st.fixAgeMs == 0xFFFFFFFFu) rowSet(s_rAge, "never");
  else { char a[8]; ageText(st.fixAgeMs / 1000, a, sizeof a); snprintf(b, sizeof b, "%s ago", a); rowSet(s_rAge, b); }
  if (st.utc) {
    const DateTime d = civilFromEpoch(st.utc);
    snprintf(b, sizeof b, "%04u-%02u-%02u %02u:%02u:%02u", d.year, d.month, d.day, d.hour, d.minute, d.second);
    rowSet(s_rUtc, b);
  } else rowSet(s_rUtc, "-");
  char c[12];
  clockHeader(c, sizeof c);
  const ClockSrc src = clockSource();
  snprintf(b, sizeof b, "%s %s", c, src == CLK_GPS ? "GPS" : src == CLK_MANUAL ? "MANUAL" : src == CLK_RESTORED ? "EST." : "NOT SET");
  rowSet(s_rClk, b);
  snprintf(b, sizeof b, "%lu bytes", (unsigned long)st.uartBytes);
  rowSet(s_rData, b);
  const uint32_t sa = gps::lastShareMs();
  if (!gps::prefs().share) rowSet(s_rSent, "-");
  else if (!sa) rowSet(s_rSent, "not yet (needs fix)");
  else { char a[8]; ageText((now - sa) / 1000, a, sizeof a); snprintf(b, sizeof b, "%s ago", a); rowSet(s_rSent, b); }
}

void buildSetGps(lv_obj_t* b) {
  lv_obj_t* l = list(b, 0, 0, 320, 218);
  const gps::Prefs& p = gps::prefs();
  section(l, "GPS (onboard)");
  lv_obj_t* first = row(l, "GPS", p.on ? "ON" : "OFF", onCb);
  s_rStat = row(l, "STATUS", "-", nullptr);
  s_rSats = row(l, "SATELLITES", "-", nullptr);
  s_rLat  = row(l, "LATITUDE", "-", nullptr);
  s_rLon  = row(l, "LONGITUDE", "-", nullptr);
  s_rAlt  = row(l, "ALTITUDE", "-", nullptr);
  s_rAge  = row(l, "LAST FIX", "-", nullptr);
  s_rUtc  = row(l, "GPS UTC", "-", nullptr);
  s_rClk  = row(l, "CLOCK", "-", nullptr);
  s_rData = row(l, "NMEA DATA", "-", nullptr);
  section(l, "SHARE (TASTIC)");
  row(l, "SHARE POSITION", gps::shareName(p.share), shareCb);
  s_rSent = row(l, "LAST SENT", "-", nullptr);
  lv_obj_t* h = label(l,
      "First fix outdoors: 1-5 min (sky\n"
      "view; street canyons are slow).\n"
      "A fix sets the clock (CLOCK: GPS).\n"
      "SHARE POSITION (OFF by default):\n"
      "AREA = ~730 m grid, EXACT = full fix;\n"
      "sent on the TASTIC primary channel\n"
      "every 15 min while there is a fix.\n"
      "Others' positions are never resent\n"
      "(CLIENT_MUTE). MeshCore adverts never\n"
      "carry a location.\n"
      "Hotkey G (not while typing): here.",
      FONT_S, pal().dim);
  lv_obj_set_width(h, lv_pct(100));
  lv_group_focus_obj(first);
  refreshGps(millis());
}

}  // namespace sd
