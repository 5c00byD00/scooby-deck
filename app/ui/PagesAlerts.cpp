// Scooby Deck v3 — SETUP > ALERTS: what alerts, and how (tone, volume, banner, light flash,
// screen-off / locked behaviour). Stored in /dm_alert3.bin.
// Copyright (C) 2026 Scooby Deck contributors. GPL-3.0-or-later.
#include <Arduino.h>
#include "Ui.h"
#include "Alerts.h"
#include "Beeper.h"

namespace sd {

static const char* const kTrig[] = { "DMs ONLY", "DMs + @ME", "ALL MSGS" };

static void changed() { saveAlertPrefs(); go(P_SET_ALERTS); }
static const char* onOff(uint8_t v) { return v ? "ON" : "OFF"; }

static void onCb(lv_event_t*)     { AlertPrefs& a = alertPrefs(); a.on = !a.on; changed(); }
static void trigCb(lv_event_t*)   { AlertPrefs& a = alertPrefs(); a.trigger = (uint8_t)((a.trigger + 1) % 3); changed(); }
static void mcCb(lv_event_t*)     { AlertPrefs& a = alertPrefs(); a.mc = !a.mc; changed(); }
static void mtCb(lv_event_t*)     { AlertPrefs& a = alertPrefs(); a.mt = !a.mt; changed(); }
static void toneCb(lv_event_t*) {
  AlertPrefs& a = alertPrefs();
  a.tone = (uint8_t)((a.tone + 1) % beep::toneCount());
  beep::play(a.tone, a.vol);   // preview (nothing for SILENT)
  changed();
}
static void volCb(lv_event_t*) {
  AlertPrefs& a = alertPrefs();
  a.vol = (uint8_t)((a.vol + 1) % beep::volumeCount());
  beep::play(a.tone, a.vol);
  changed();
}
static void testCb(lv_event_t*) {
  const AlertPrefs& a = alertPrefs();
  beep::play(a.tone, a.vol);
  if (a.flash) halAlertFlash();
  if (a.banner) toast("NEW DM  CORE  Scooby\nRuh-roh! This is a test alert.", 3000, true);
}
static void bannerCb(lv_event_t*) { AlertPrefs& a = alertPrefs(); a.banner = !a.banner; changed(); }
static void flashCb(lv_event_t*)  { AlertPrefs& a = alertPrefs(); a.flash = !a.flash; changed(); }
static void offCb(lv_event_t*)    { AlertPrefs& a = alertPrefs(); a.offMode = !a.offMode; changed(); }

void buildSetAlerts(lv_obj_t* b) {
  lv_obj_t* l = list(b, 0, 0, 320, 218);
  const AlertPrefs& a = alertPrefs();
  section(l, "MESSAGE ALERTS");
  lv_obj_t* first = row(l, "ALERTS", onOff(a.on), onCb);
  row(l, "ALERT ON", kTrig[a.trigger < 3 ? a.trigger : 1], trigCb);
  row(l, "CORE (MeshCore)", onOff(a.mc), mcCb);
  row(l, "TASTIC (Meshtastic)", onOff(a.mt), mtCb);
  section(l, "SOUND");
  row(l, "TONE", beep::toneName(a.tone), toneCb);
  row(l, "VOLUME", beep::volumeName(a.vol), volCb);
  row(l, "TEST ALERT", ">", testCb);
  section(l, "SCREEN");
  row(l, "BANNER", onOff(a.banner), bannerCb);
  row(l, "FLASH LIGHTS", onOff(a.flash), flashCb);
  row(l, "SCREEN OFF/LOCKED", a.offMode ? "WAKE UP" : "STAY DARK", offCb);
  lv_obj_t* h = label(l,
      "DMs + @ME: DMs, and channel messages\n"
      "that mention your name (@name).\n"
      "TONE cycles the retro tones (it plays\n"
      "each one); SILENT = no sound.\n"
      "BANNER: sender + start of the text at\n"
      "the top for 4 s (not for the chat you\n"
      "are reading).\n"
      "FLASH LIGHTS: the screen and keyboard\n"
      "light blink (keyboard only when dark).\n"
      "SCREEN OFF/LOCKED: STAY DARK = tone +\n"
      "keyboard blink only; WAKE UP = the\n"
      "screen comes on. The lock screen only\n"
      "ever shows how many are unread.",
      FONT_S, pal().dim);
  lv_obj_set_width(h, lv_pct(100));
  lv_group_focus_obj(first);
}

}  // namespace sd
