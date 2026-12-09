// Scooby Deck v3 — LINK / SIGNAL: the last frame heard on each mesh (SNR, RSSI, a margin bar,
// hops, route / path) and the last one we sent. Live (4x a second). Hotkey L.
// Copyright (C) 2026 Scooby Deck contributors. GPL-3.0-or-later.
#include <Arduino.h>
#include <string.h>
#include <MyMesh.h>
#include <target.h>
#include "Ui.h"
#include "Link.h"
#include "DualMeshMt.h"

namespace sd {

// one 40-column line each (FONT_M, 8 px)
static const int kLines = 12;
static lv_obj_t* s_ln[kLines];

// LoRa demodulation floor per SF (dB): the margin above it is what the bar shows.
static float snrFloor(uint8_t sf) {
  static const float k[] = { -5.0f, -7.5f, -10.0f, -12.5f, -15.0f, -17.5f, -20.0f };   // SF6..SF12
  return (sf >= 6 && sf <= 12) ? k[sf - 6] : -10.0f;
}
static void bar(char* out, size_t cap, float snr, uint8_t sf) {
  float m = snr - snrFloor(sf);
  int f = (int)(m / 2.0f + 0.5f);   // 2 dB a cell, 10 cells = 20 dB margin
  if (f < 0) f = 0;
  if (f > 10) f = 10;
  char cells[11];
  for (int i = 0; i < 10; i++) cells[i] = i < f ? '#' : '-';
  cells[10] = 0;
  const char* q = m < 3 ? "WEAK" : m < 8 ? "FAIR" : m < 14 ? "GOOD" : "STRONG";
  snprintf(out, cap, " [%s] %s %+.0fdB", cells, q, (double)m);
}
static void ago(char* out, size_t cap, uint32_t ms, uint32_t now) {
  if (!ms) { snprintf(out, cap, "never"); return; }
  char a[8];
  ageText((now - ms) / 1000, a, sizeof a);
  snprintf(out, cap, "%s ago", a);
}
static void setLine(int i, const char* t) {
  if (i < kLines && s_ln[i] && strcmp(lv_label_get_text(s_ln[i]), t)) lv_label_set_text(s_ln[i], t);
}

// MeshCore path: each hop's hash, named when a contact (repeater) has that key prefix.
static void mcPath(char* out, size_t cap, const link::Frame& f) {
  size_t n = snprintf(out, cap, " PATH ");
  if (!f.hops) { snprintf(out + n, cap - n, "direct to us (0 hops)"); return; }
  for (uint8_t h = 0; h < f.hops && n < cap - 1; h++) {
    const uint8_t* p = f.path + h * f.hashSize;
    const ContactInfo* c = the_mesh.lookupContactByPubKey(p, f.hashSize);
    if (h) n += snprintf(out + n, cap - n, ">");
    if (c && c->name[0]) n += snprintf(out + n, cap - n, "%.8s", c->name);
    else for (uint8_t k = 0; k < f.hashSize && n < cap - 1; k++) n += snprintf(out + n, cap - n, "%02X", p[k]);
  }
}

static void mtName(char* out, size_t cap, uint32_t num) {
  if (num == DualMesh::Mt::myNum()) { snprintf(out, cap, "ME"); return; }
  DualMesh::Mt::nodeName(num, out, cap);
}
// relay_node is the last byte of the relayer's node number: name it if we know one.
static void mtRelay(char* out, size_t cap, uint8_t relay) {
  if (!relay) { snprintf(out, cap, "-"); return; }
  const uint8_t n = DualMesh::Mt::nodeCount();
  for (uint8_t i = 0; i < n; i++) {
    DualMesh::Mt::Node nd;
    if (DualMesh::Mt::nodeAt(i, nd) && (nd.num & 0xFF) == relay) {
      char nm[24];
      DualMesh::Mt::nodeName(nd.num, nm, sizeof nm);
      snprintf(out, cap, "%.10s(..%02x)", nm, relay);
      return;
    }
  }
  snprintf(out, cap, "..%02x", relay);
}

void refreshLink(uint32_t now) {
  if (!s_ln[0]) return;
  char b[64], a[16];
  // ---- CORE, heard
  const link::Frame& cr = link::last(0, 0);
  ago(a, sizeof a, cr.ms, now);
  snprintf(b, sizeof b, "CORE RX  %-9s #%lu", a, (unsigned long)link::count(0, 0));
  setLine(0, b);
  if (cr.ms) {
    snprintf(b, sizeof b, " SNR %+5.1f dB   RSSI %4d dBm", cr.snr4 / 4.0, cr.rssi);
    setLine(1, b);
    bar(b, sizeof b, cr.snr4 / 4.0f, radio_driver.mcProfile().sf);
    setLine(2, b);
    if (cr.valid) {
      snprintf(b, sizeof b, " %u HOP%s %s %s", cr.hops, cr.hops == 1 ? "" : "S", link::mcRouteName(cr.route),
               link::mcTypeName(cr.ptype));
      setLine(3, b);
      mcPath(b, sizeof b, cr);
      setLine(4, b);
    } else { setLine(3, " (header not parsed)"); setLine(4, ""); }
  } else {
    setLine(1, " nothing heard yet"); setLine(2, ""); setLine(3, ""); setLine(4, "");
  }
  // ---- TASTIC, heard
  const link::Frame& tr = link::last(1, 0);
  ago(a, sizeof a, tr.ms, now);
  snprintf(b, sizeof b, "TASTIC RX %-8s #%lu", a, (unsigned long)link::count(1, 0));
  setLine(5, b);
  if (tr.ms) {
    snprintf(b, sizeof b, " SNR %+5.1f dB   RSSI %4d dBm", tr.snr4 / 4.0, tr.rssi);
    setLine(6, b);
    bar(b, sizeof b, tr.snr4 / 4.0f, radio_driver.mtProfile().sf);
    setLine(7, b);
    if (tr.valid) {
      char nm[24], rl[24];
      mtName(nm, sizeof nm, tr.from);
      if (tr.hopStart) snprintf(b, sizeof b, " %u HOP%s (of %u) FROM %.14s", tr.hopStart - tr.hopLimit,
                                tr.hopStart - tr.hopLimit == 1 ? "" : "S", tr.hopStart, nm);
      else snprintf(b, sizeof b, " ? HOPS FROM %.20s", nm);
      setLine(8, b);
      mtRelay(rl, sizeof rl, tr.relay);
      snprintf(b, sizeof b, " VIA %s  LEFT %u", rl, tr.hopLimit);
      setLine(9, b);
    } else { setLine(8, " (not a Meshtastic header)"); setLine(9, ""); }
  } else {
    setLine(6, " nothing heard yet"); setLine(7, ""); setLine(8, ""); setLine(9, "");
  }
  // ---- sent
  const link::Frame& ct = link::last(0, 1);
  ago(a, sizeof a, ct.ms, now);
  if (ct.ms && ct.valid)
    snprintf(b, sizeof b, "SENT CORE %s %s %s %uh", a, link::mcRouteName(ct.route), link::mcTypeName(ct.ptype), ct.hops);
  else snprintf(b, sizeof b, "SENT CORE   %s", a);
  setLine(10, b);
  const link::Frame& tt = link::last(1, 1);
  ago(a, sizeof a, tt.ms, now);
  if (tt.ms && tt.valid) snprintf(b, sizeof b, "SENT TASTIC %s  hop limit %u", a, tt.hopLimit);
  else snprintf(b, sizeof b, "SENT TASTIC %s", a);
  setLine(11, b);
}

void buildLink(lv_obj_t* b) {
  for (int i = 0; i < kLines; i++) {
    const bool head = i == 0 || i == 5;
    const bool sent = i >= 10;
    s_ln[i] = label(b, "", FONT_M, head ? pal().ink : sent ? pal().dim : pal().ink);
    lv_obj_set_pos(s_ln[i], 2, 1 + i * 18);
    lv_obj_set_width(s_ln[i], 316);
    lv_label_set_long_mode(s_ln[i], LV_LABEL_LONG_CLIP);
    if (head) {   // inverted title bars
      lv_obj_set_style_bg_color(s_ln[i], lv_color_hex(pal().ink), 0);
      lv_obj_set_style_bg_opa(s_ln[i], LV_OPA_COVER, 0);
      lv_obj_set_style_text_color(s_ln[i], lv_color_hex(pal().bg), 0);
    }
  }
  refreshLink(millis());
}

}  // namespace sd
