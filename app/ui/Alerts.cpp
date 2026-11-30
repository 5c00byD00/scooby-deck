// Scooby Deck v3 — message alerts (see Alerts.h).
// Copyright (C) 2026 Scooby Deck contributors. GPL-3.0-or-later.
#include <Arduino.h>
#include <string.h>
#include <ctype.h>
#include <stdio.h>
#include "Ui.h"
#include "Alerts.h"
#include "Beeper.h"
#include "McStore.h"
#include "DualMeshStore.h"
#include "DualMeshMt.h"
#include "DualMeshConfig.h"

namespace sd {

static AlertPrefs s_ap;
AlertPrefs& alertPrefs() { return s_ap; }
void loadAlertPrefs() {
  AlertPrefs p;
  memset(&p, 0, sizeof p);
  const long n = DualMesh::Store::get("alert3", &p, sizeof p);
  if (n != (long)sizeof p || p.version != 1) {
    memset(&p, 0, sizeof p);
    p.version = 1; p.on = 1; p.trigger = 1; p.mc = 1; p.mt = 1;
    p.tone = 1; p.vol = 0;          // PAGER CHIRP, LOW: audible but not startling
    p.banner = 1; p.flash = 1; p.offMode = 0;
  }
  if (p.trigger > 2) p.trigger = 1;
  if (p.tone >= beep::toneCount()) p.tone = 1;
  if (p.vol >= beep::volumeCount()) p.vol = 0;
  if (p.offMode > 1) p.offMode = 0;
  s_ap = p;
}
void saveAlertPrefs() { DualMesh::Store::put("alert3", &s_ap, sizeof s_ap); }

uint16_t unreadAll() { return mc::unreadTotal() + DualMesh::Mt::unreadTotal(); }

bool mentions(const char* text, const char* name) {
  if (!text || !name || !name[0]) return false;
  const size_t nl = strlen(name);
  for (const char* p = strchr(text, '@'); p; p = strchr(p + 1, '@')) {
    const char* q = p + 1;
    if (*q == '[') q++;
    if (strncasecmp(q, name, nl) != 0) continue;
    const char e = q[nl];
    if (!e || e == ']' || !isalnum((unsigned char)e)) return true;   // whole name, not a prefix of another
  }
  return false;
}

// ------------------------------------------------------------------ pending alert
static bool     s_pend = false;
static uint8_t  s_pendKind = 0, s_pendMesh = 0;
static uint8_t  s_pendCount = 0;
static char     s_pendText[120];
static uint32_t s_lastSound = 0;

static bool viewing(AlertMesh mesh, int16_t chan, const uint8_t* p6, uint32_t mtPeer) {
  if (halScreenOff() || locked()) return false;
  const Page pg = page();
  if (mesh == AM_CORE && pg == P_CORE_CHAT) {
    if (chan >= 0) return ctx.chan == chan;
    return ctx.chan < 0 && p6 && !memcmp(ctx.mcPeer, p6, 6);
  }
  if (mesh == AM_TASTIC && pg == P_MT_CHAT) {
    if (chan >= 0) return ctx.chan == chan;
    return ctx.chan < 0 && ctx.mtPeer == mtPeer;
  }
  return false;
}

void alertIncoming(AlertMesh mesh, AlertKind kind, int16_t chan, const uint8_t* mcPeer6, uint32_t mtPeer,
                   const char* from, const char* where, const char* text) {
  const AlertPrefs& a = s_ap;
  if (!a.on || a.version != 1) return;
  if ((mesh == AM_CORE && !a.mc) || (mesh == AM_TASTIC && !a.mt)) return;
  if (kind == AK_CHANNEL && a.trigger < 2) return;
  if (kind == AK_MENTION && a.trigger < 1) return;
  if (viewing(mesh, chan, mcPeer6, mtPeer)) return;   // it is on screen already
  const char* m = mesh == AM_CORE ? "CORE" : "TASTIC";
  if (where && where[0] == '#') where++;   // hashtag channels: no double "##"
  char head[48];
  if (kind == AK_DM) snprintf(head, sizeof head, "NEW DM  %s  %.20s", m, from && from[0] ? from : "?");
  else snprintf(head, sizeof head, "%s %s #%.10s  %.12s", kind == AK_MENTION ? "@YOU" : "NEW", m,
                where && where[0] ? where : "?", from && from[0] ? from : "?");
  // two lines of 35 columns at most: the header, then the start of the text
  char body[72];
  snprintf(body, sizeof body, "%s", text ? text : "");
  if (strlen(body) > 66) { body[63] = '.'; body[64] = '.'; body[65] = '.'; body[66] = 0; }
  for (char* c = body; *c; c++) if (*c == '\n' || *c == '\r') *c = ' ';
  snprintf(s_pendText, sizeof s_pendText, "%.35s\n%s", head, body);
  if (!s_pend || kind > s_pendKind) s_pendKind = kind;
  s_pendMesh = mesh;
  if (s_pendCount < 255) s_pendCount++;
  s_pend = true;
}

void alertsTick(uint32_t now) {
  if (!s_pend) return;
  s_pend = false;
  const AlertPrefs& a = s_ap;
  const uint8_t n = s_pendCount;
  s_pendCount = 0;
  // sound: at most one tone every 2.5 s, however busy the channel
  if (a.tone && now - s_lastSound >= 2500) { beep::play(a.tone, a.vol); s_lastSound = now; }
  bool dark = halScreenOff();
  if (dark && a.offMode == 1) { halWakeScreen(); dark = halScreenOff(); }
  if (a.flash) halAlertFlash();   // screen dark: the keyboard light blinks alone
  // Locked: never the sender or the text, the lock screen shows the unread count only.
  if (dark || locked() || !a.banner) return;
  if (n > 1) {
    char b[sizeof s_pendText + 16];
    snprintf(b, sizeof b, "%s\n(+%u more)", s_pendText, (unsigned)(n - 1));
    toast(b, 4500, true);
  } else {
    toast(s_pendText, 4000, true);
  }
}

}  // namespace sd

// ------------------------------------------------------------------ Meshtastic hook
namespace DualMesh { namespace Mt {
void onIncoming(const Msg& m) {
  using namespace sd;
  char from[32];
  nodeName(m.from, from, sizeof from);
  if (m.chan == DM_CHAN) {
    alertIncoming(AM_TASTIC, AK_DM, -1, nullptr, m.from, from, nullptr, m.text);
    return;
  }
  char sn[5];
  shortName(sn);
  const bool at = mentions(m.text, longName()) || mentions(m.text, sn);
  const uint8_t i = m.chan < 8 ? m.chan : 0;
  const DualMesh::MtChannel& c = DualMesh::cfg().ch[i];
  const char* where = (i == 0 && !c.name[0]) ? DualMesh::mtPrimaryName() : c.name;
  alertIncoming(AM_TASTIC, at ? AK_MENTION : AK_CHANNEL, (int16_t)m.chan, nullptr, 0, from, where, m.text);
}
} }
