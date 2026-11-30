// Scooby Deck v3 — message alerts: tone, banner, light flash, unread badges (SETUP > ALERTS).
// Copyright (C) 2026 Scooby Deck contributors. GPL-3.0-or-later.
#pragma once
#include <stdint.h>
#include <stddef.h>

namespace sd {

// /dm_alert3.bin
struct AlertPrefs {
  uint8_t version;    // 1
  uint8_t on;         // master switch
  uint8_t trigger;    // 0 DMs only, 1 DMs + mentions, 2 every message
  uint8_t mc;         // MeshCore (CORE) messages alert
  uint8_t mt;         // Meshtastic (TASTIC) messages alert
  uint8_t tone;       // beep::toneName(); 0 = SILENT
  uint8_t vol;        // 0 LOW, 1 MED, 2 HIGH
  uint8_t banner;     // on-screen banner with sender + text (never on the lock screen)
  uint8_t flash;      // blink the screen / keyboard light
  uint8_t offMode;    // screen off or locked: 0 stay dark (count only), 1 wake the screen
  uint8_t reserved[6];
};
static_assert(sizeof(AlertPrefs) == 16, "AlertPrefs layout");
AlertPrefs& alertPrefs();
void        loadAlertPrefs();
void        saveAlertPrefs();

enum AlertKind : uint8_t { AK_CHANNEL = 0, AK_MENTION, AK_DM };
enum AlertMesh : uint8_t { AM_CORE = 0, AM_TASTIC };

// A new incoming message (called from the stores). Signals are given from alertsTick().
//   chan: channel slot, -1 for a DM; mcPeer6 / mtPeer: the DM peer
void alertIncoming(AlertMesh mesh, AlertKind kind, int16_t chan, const uint8_t* mcPeer6, uint32_t mtPeer,
                   const char* from, const char* where, const char* text);
void alertsTick(uint32_t now);
// "@name" / "@[name]" anywhere in text (case-insensitive)
bool mentions(const char* text, const char* name);
uint16_t unreadAll();   // CORE + TASTIC

}  // namespace sd
