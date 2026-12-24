// Scooby Deck v3 — MAP and COMPASS: offline tiles or a coordinate radar, mesh pins,
// waypoints, orienteering HUD. Heading is GPS course-over-ground (no magnetometer).
// Copyright (C) 2026 Scooby Deck contributors. GPL-3.0-or-later.
#include <Arduino.h>
#include <stdio.h>
#include <math.h>
#include <string.h>
#include <esp_heap_caps.h>
#include <MyMesh.h>
#include "Ui.h"
#include "Map.h"
#include "Gps.h"
#include "Gfx.h"

namespace sd {

static const int kMapW = 320, kMapH = 148;
static uint16_t* s_pix = nullptr;
static lv_obj_t* s_img = nullptr;
static lv_image_dsc_t s_dsc;
static lv_obj_t* s_hud = nullptr;
static bool s_built = false;
static bool s_compass = false;
static int16_t s_touchX = 0, s_touchY = 0;
static bool s_touching = false;

static uint16_t* pix(int) {
  const size_t n = (size_t)kMapW * 196 * 2;   // compass is the taller view
  if (!s_pix) {
    s_pix = (uint16_t*)heap_caps_malloc(n, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!s_pix) s_pix = (uint16_t*)malloc(n);
  }
  return s_pix;
}

static void fmtDist(char* out, size_t cap, float m) {
  if (m < 1000.0f) snprintf(out, cap, "%.0fm", (double)m);
  else snprintf(out, cap, "%.2fkm", (double)(m / 1000.0f));
}

static void worldOfCenter(int32_t* wx, int32_t* wy) {
  maps::latLonToWorld(maps::centerLatE6(), maps::centerLonE6(), maps::zoom(), wx, wy);
}

static void pinScreen(const maps::Pin& p, int* sx, int* sy) {
  int32_t cwx, cwy, pwx, pwy;
  worldOfCenter(&cwx, &cwy);
  maps::latLonToWorld(p.latE6, p.lonE6, maps::zoom(), &pwx, &pwy);
  *sx = kMapW / 2 + (int)(pwx - cwx);
  *sy = kMapH / 2 + (int)(pwy - cwy);
}

static void drawRadar(uint16_t* p) {
  const uint16_t bg = gfx::hex565(pal().bg);
  const uint16_t dim = gfx::hex565(pal().dim);
  const uint16_t ink = gfx::hex565(pal().ink);
  gfx::fill(p, kMapW, kMapH, bg);
  const int cx = kMapW / 2, cy = kMapH / 2;
  gfx::hline(p, kMapW, kMapH, 0, cy, kMapW, dim);
  gfx::vline(p, kMapW, kMapH, cx, 0, kMapH, dim);
  gfx::circle(p, kMapW, kMapH, cx, cy, 24, dim);
  gfx::circle(p, kMapW, kMapH, cx, cy, 48, dim);
  gfx::circle(p, kMapW, kMapH, cx, cy, 70, dim);
  gfx::text(p, kMapW, kMapH, cx + 2, 2, "N", ink);
  char z[12];
  snprintf(z, sizeof z, "Z%u", maps::zoom());
  gfx::text(p, kMapW, kMapH, 2, 2, z, dim);
  gfx::text(p, kMapW, kMapH, 2, kMapH - 10, maps::tileStatus(), dim);
}

static void drawTiles(uint16_t* p) {
  int32_t cwx, cwy;
  worldOfCenter(&cwx, &cwy);
  const int left = (int)cwx - kMapW / 2;
  const int top = (int)cwy - kMapH / 2;
  const int tx0 = left >= 0 ? left / 256 : (left - 255) / 256;
  const int ty0 = top >= 0 ? top / 256 : (top - 255) / 256;
  const int tx1 = (left + kMapW - 1) / 256;
  const int ty1 = (top + kMapH - 1) / 256;
  bool any = false;
  gfx::fill(p, kMapW, kMapH, gfx::hex565(pal().bg));
  const int n = 1 << maps::zoom();
  for (int ty = ty0; ty <= ty1; ty++) {
    for (int tx = tx0; tx <= tx1; tx++) {
      int wx = tx, wy = ty;
      while (wx < 0) wx += n;
      while (wy < 0) wy += n;
      wx %= n; wy %= n;
      uint16_t* tile = maps::tilePixels(maps::zoom(), wx, wy);
      if (!tile) continue;
      any = true;
      for (int y = 0; y < 256; y++) {
        const int dy = ty * 256 + y - top;
        if ((unsigned)dy >= (unsigned)kMapH) continue;
        for (int x = 0; x < 256; x++) {
          const int dx = tx * 256 + x - left;
          if ((unsigned)dx >= (unsigned)kMapW) continue;
          p[dy * kMapW + dx] = tile[y * 256 + x];
        }
      }
    }
  }
  if (!any) drawRadar(p);
}

static void drawPins(uint16_t* p) {
  const uint16_t ink = gfx::hex565(pal().ink);
  const uint16_t warn = gfx::hex565(pal().warn);
  const uint16_t ok = gfx::hex565(pal().ok);
  const uint16_t err = gfx::hex565(pal().err);
  if (maps::trailOn()) {
    int px = 0, py = 0;
    int32_t cwx, cwy;
    worldOfCenter(&cwx, &cwy);
    for (int i = 0; i < maps::trailCount(); i++) {
      int32_t la, lo, wx, wy;
      maps::trailAt(i, &la, &lo);
      maps::latLonToWorld(la, lo, maps::zoom(), &wx, &wy);
      const int x = kMapW / 2 + (int)(wx - cwx);
      const int y = kMapH / 2 + (int)(wy - cwy);
      if (i) gfx::line(p, kMapW, kMapH, px, py, x, y, warn);
      px = x; py = y;
    }
  }
  for (int i = 0; i < maps::pinCount(); i++) {
    const maps::Pin& pin = maps::pinAt(i);
    int x, y;
    pinScreen(pin, &x, &y);
    const uint16_t c = pin.kind == maps::PIN_ME ? ok : pin.kind == maps::PIN_CORE ? ink :
                       pin.kind == maps::PIN_TASTIC ? warn : err;
    gfx::fillRect(p, kMapW, kMapH, x - 2, y - 2, 5, 5, c);
    if (i == maps::selected()) gfx::rect(p, kMapW, kMapH, x - 5, y - 5, 11, 11, ink);
    gfx::text(p, kMapW, kMapH, x + 6, y - 4, pin.name, c);
  }
  // map centre / cursor cross
  gfx::hline(p, kMapW, kMapH, kMapW / 2 - 6, kMapH / 2, 13, ink);
  gfx::vline(p, kMapW, kMapH, kMapW / 2, kMapH / 2 - 6, 13, ink);

  const maps::Nav& n = maps::nav();
  if (n.active) {
    maps::Pin t {};
    t.latE6 = n.latE6; t.lonE6 = n.lonE6;
    int x, y;
    pinScreen(t, &x, &y);
    gfx::circle(p, kMapW, kMapH, x, y, 8, err);
  }
}

static void fillHud() {
  if (!s_hud) return;
  const gps::Status g = gps::status();
  const maps::Nav& n = maps::nav();
  char d[12], line[120];
  if (n.active && g.valid) fmtDist(d, sizeof d, n.distM);
  else snprintf(d, sizeof d, "-");
  const maps::Pin* sel = maps::pinCount() ? &maps::pinAt(maps::selected()) : nullptr;
  char distSel[16] = "-";
  uint16_t brg = 0;
  if (sel && g.valid && sel->kind != maps::PIN_ME) {
    fmtDist(distSel, sizeof distSel, maps::distM(g.latE6, g.lonE6, sel->latE6, sel->lonE6));
    brg = maps::bearDeg(g.latE6, g.lonE6, sel->latE6, sel->lonE6);
  }
  if (n.active) {
    snprintf(line, sizeof line, "NAV %s  %03u* %s  %s\n%s %s  Z%u %s  %s",
             n.name, n.bearDeg, maps::cardinal(n.bearDeg), d,
             g.moving ? "COG" : "NORTH-UP",
             g.moving ? "" : "",
             maps::zoom(), maps::haveTiles() ? "TILES" : "RADAR",
             sel ? sel->name : "-");
    if (g.moving)
      snprintf(line, sizeof line, "NAV %s %03u* %s %s\nCOG %03u* STEER %+d  Z%u %s",
               n.name, n.bearDeg, maps::cardinal(n.bearDeg), d,
               g.cogDeg, (int)n.steerDeg, maps::zoom(), maps::haveTiles() ? "TILES" : "RADAR");
    else
      snprintf(line, sizeof line, "NAV %s %03u* %s %s\nNORTH-UP true  Z%u %s  %s",
               n.name, n.bearDeg, maps::cardinal(n.bearDeg), d,
               maps::zoom(), maps::haveTiles() ? "TILES" : "RADAR", sel ? sel->name : "-");
  } else {
    snprintf(line, sizeof line, "%s %s %03u* %s\nZ%u %s pins %d  %s",
             sel ? sel->name : "NO PIN",
             sel && sel->kind == maps::PIN_CORE ? "CORE" : sel && sel->kind == maps::PIN_TASTIC ? "TASTIC" :
             sel && sel->kind == maps::PIN_ME ? "ME" : sel && sel->kind == maps::PIN_WPT ? "WPT" : "",
             brg, distSel, maps::zoom(), maps::haveTiles() ? maps::tileStatus() : "RADAR",
             maps::pinCount(), g.valid ? "GPS" : "NO FIX");
  }
  if (strcmp(lv_label_get_text(s_hud), line)) lv_label_set_text(s_hud, line);
}

static void drawMap() {
  uint16_t* p = pix(kMapH);
  if (!p) return;
  maps::collectPins();
  maps::navTick();
  maps::trailTick();
  if (maps::follow()) maps::recenter();
  if (sdBegin()) drawTiles(p);
  else drawRadar(p);
  drawPins(p);
  if (s_img) lv_obj_invalidate(s_img);
  fillHud();
}

static void drawCompass() {
  const int H = 196;
  uint16_t* p = pix(H);
  if (!p) return;
  const uint16_t bg = gfx::hex565(pal().bg);
  const uint16_t ink = gfx::hex565(pal().ink);
  const uint16_t dim = gfx::hex565(pal().dim);
  const uint16_t warn = gfx::hex565(pal().warn);
  const uint16_t ok = gfx::hex565(pal().ok);
  gfx::fill(p, kMapW, H, bg);
  maps::navTick();
  const gps::Status g = gps::status();
  const maps::Nav& n = maps::nav();
  const int cx = 160, cy = 92;
  gfx::circle(p, kMapW, H, cx, cy, 78, dim);
  gfx::circle(p, kMapW, H, cx, cy, 76, dim);
  gfx::text(p, kMapW, H, cx - 4, cy - 74, "N", ink);
  gfx::text(p, kMapW, H, cx - 4, cy + 66, "S", dim);
  gfx::text(p, kMapW, H, cx + 68, cy - 4, "E", dim);
  gfx::text(p, kMapW, H, cx - 76, cy - 4, "W", dim);

  auto ray = [&](uint16_t deg, int len, uint16_t c) {
    const float a = (deg - 90) * 0.01745329252f;   // 0 deg = north = up
    const int x = cx + (int)lroundf(cosf(a) * len);
    const int y = cy + (int)lroundf(sinf(a) * len);
    gfx::line(p, kMapW, H, cx, cy, x, y, c);
  };
  if (n.active) ray(n.bearDeg, 70, warn);          // true bearing, north-up
  if (g.moving) ray(g.cogDeg, 58, ok);             // course over ground
  if (n.active && n.steerValid) {
    // steer pointer: rotate so COG is up
    uint16_t rel = (uint16_t)((n.bearDeg + 360 - g.cogDeg) % 360);
    ray(rel, 70, ink);
  }
  char b[40];
  if (n.active) {
    snprintf(b, sizeof b, "%03u* %s", n.bearDeg, maps::cardinal(n.bearDeg));
    gfx::text(p, kMapW, H, 8, 4, b, warn);
    fmtDist(b, sizeof b, n.distM);
    gfx::text(p, kMapW, H, 8, 16, b, ink);
    gfx::text(p, kMapW, H, 8, 28, n.name, ink);
  } else gfx::text(p, kMapW, H, 8, 4, "NO TARGET", dim);
  if (g.moving) {
    snprintf(b, sizeof b, "COG %03u*", g.cogDeg);
    gfx::text(p, kMapW, H, 220, 4, b, ok);
    snprintf(b, sizeof b, "%.1f m/s", g.speedCms / 100.0);
    gfx::text(p, kMapW, H, 220, 16, b, ink);
    if (n.steerValid) {
      snprintf(b, sizeof b, "STEER %+d", (int)n.steerDeg);
      gfx::text(p, kMapW, H, 220, 28, b, warn);
    }
  } else {
    gfx::text(p, kMapW, H, 200, 4, "NORTH-UP", ink);
    gfx::text(p, kMapW, H, 200, 16, "TRUE BRG", dim);
    gfx::text(p, kMapW, H, 200, 28, "NO COG", dim);
  }
  gfx::text(p, kMapW, H, 8, H - 12, "B map   N clear nav", dim);
  if (s_img) lv_obj_invalidate(s_img);
  fillHud();
}

void mapEnter() {
  static bool ready = false;
  if (!ready) { maps::begin(); ready = true; }
}
void mapLeave() {}

bool mapKey(uint32_t key) {
  if (key == '+' || key == '=') { maps::zoomBy(1); return true; }
  if (key == '-' || key == '_') { maps::zoomBy(-1); return true; }
  if (key == 'r') { maps::recenter(); return true; }
  if (key == 'n') { go(P_COMPASS); return true; }
  if (key == 'w') { maps::dropWaypointHere(); return true; }
  if (key == 'g') { maps::navToSelected(); return true; }
  if (key == 'x') { maps::navClear(); toast("Nav cleared"); return true; }
  if (key == 'k') { maps::toggleTrail(); return true; }
  if (key == '[') { maps::selectNext(-1); return true; }
  if (key == ']') { maps::selectNext(1); return true; }
  if (key == 'i' && maps::pinCount()) {
    const maps::Pin& p = maps::pinAt(maps::selected());
    const gps::Status g = gps::status();
    char b[160], d[12] = "-", age[8] = "-";
    uint16_t br = 0;
    if (g.valid) {
      fmtDist(d, sizeof d, maps::distM(g.latE6, g.lonE6, p.latE6, p.lonE6));
      br = maps::bearDeg(g.latE6, g.lonE6, p.latE6, p.lonE6);
    }
    if (p.kind == maps::PIN_CORE && p.lastMs) {
      const uint32_t nows = the_mesh.getRTCClock()->getCurrentTime();
      ageText(nows > p.lastMs ? nows - p.lastMs : 0, age, sizeof age);
    } else if (p.lastMs) ageText((millis() - p.lastMs) / 1000, age, sizeof age);
    snprintf(b, sizeof b, "%s  %s\n%.5f %.5f\n%s  %03u* %s\nRSSI %d SNR %+.1f\nheard %s",
             p.name,
             p.kind == maps::PIN_CORE ? "CORE" : p.kind == maps::PIN_TASTIC ? "TASTIC" :
             p.kind == maps::PIN_ME ? "ME" : "WPT",
             p.latE6 / 1e6, p.lonE6 / 1e6, d, br, maps::cardinal(br),
             p.rssi, p.snr4 / 4.0, age);
    toast(b, 2800, true);
    return true;
  }
  return false;
}

bool mapBall(int16_t dx, int16_t dy, bool click) {
  if (s_compass) {
    if (click) go(P_MAP);
    return true;
  }
  if (dx || dy) maps::panPx(dx * 8, dy * 8);
  if (click) {
    // pick nearest pin to centre, else drop nothing
    int best = -1, bestD = 20 * 20;
    for (int i = 0; i < maps::pinCount(); i++) {
      int x, y;
      pinScreen(maps::pinAt(i), &x, &y);
      const int d = (x - 160) * (x - 160) + (y - kMapH / 2) * (y - kMapH / 2);
      if (d < bestD) { bestD = d; best = i; }
    }
    if (best >= 0) maps::select(best);
    else maps::dropWaypointHere();
  }
  return true;
}

void mapTouch(int16_t x, int16_t y, bool down, bool released) {
  if (s_compass) return;
  if (down && !s_touching) { s_touching = true; s_touchX = x; s_touchY = y; return; }
  if (down && s_touching) {
    maps::panPx(x - s_touchX, y - s_touchY);
    s_touchX = x; s_touchY = y;
    return;
  }
  if (released && s_touching) {
    s_touching = false;
    int best = -1, bestD = 18 * 18;
    for (int i = 0; i < maps::pinCount(); i++) {
      int px, py;
      pinScreen(maps::pinAt(i), &px, &py);
      const int d = (px - x) * (px - x) + (py - y) * (py - y);
      if (d < bestD) { bestD = d; best = i; }
    }
    if (best >= 0) maps::select(best);
    else {
      int32_t cwx, cwy, lat, lon;
      worldOfCenter(&cwx, &cwy);
      maps::worldToLatLon(cwx - kMapW / 2 + x, cwy - kMapH / 2 + y, maps::zoom(), &lat, &lon);
      maps::setCursorLatLon(lat, lon);
    }
  }
}

void refreshMap(uint32_t) {
  if (!s_built) return;
  if (s_compass) drawCompass();
  else drawMap();
}

static void bindImage(lv_obj_t* b, int h, int y) {
  uint16_t* p = pix(h);
  memset(&s_dsc, 0, sizeof s_dsc);
  s_dsc.header.magic = LV_IMAGE_HEADER_MAGIC;
  s_dsc.header.cf = LV_COLOR_FORMAT_RGB565;
  s_dsc.header.w = kMapW;
  s_dsc.header.h = h;
  s_dsc.header.stride = kMapW * 2;
  s_dsc.data_size = (uint32_t)kMapW * h * 2;
  s_dsc.data = (const uint8_t*)p;
  s_img = lv_image_create(b);
  lv_image_set_src(s_img, &s_dsc);
  lv_obj_set_pos(s_img, 0, y);
  lv_obj_add_flag(s_img, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_add_event_cb(s_img, [](lv_event_t* e) {
    lv_point_t pt;
    lv_indev_get_point(lv_indev_active(), &pt);
    lv_area_t a;
    lv_obj_get_coords(lv_event_get_target_obj(e), &a);
    const lv_event_code_t c = lv_event_get_code(e);
    mapTouch((int16_t)(pt.x - a.x1), (int16_t)(pt.y - a.y1), c != LV_EVENT_RELEASED, c == LV_EVENT_RELEASED);
  }, LV_EVENT_PRESSING, nullptr);
  lv_obj_add_event_cb(s_img, [](lv_event_t* e) {
    lv_point_t pt;
    lv_indev_get_point(lv_indev_active(), &pt);
    lv_area_t a;
    lv_obj_get_coords(lv_event_get_target_obj(e), &a);
    mapTouch((int16_t)(pt.x - a.x1), (int16_t)(pt.y - a.y1), false, true);
  }, LV_EVENT_RELEASED, nullptr);
}

void buildMap(lv_obj_t* b) {
  s_built = false;
  s_compass = false;
  mapEnter();
  bindImage(b, kMapH, 0);
  s_hud = label(b, "", FONT_S);
  lv_obj_set_pos(s_hud, 2, kMapH + 1);
  lv_obj_set_width(s_hud, 316);
  lv_obj_t* hint = label(b, "+/- zoom  R me  N compass  G nav  W wpt", FONT_S, pal().dim);
  lv_obj_set_pos(hint, 2, 204);
  s_built = true;
  refreshMap(millis());
}

void buildCompass(lv_obj_t* b) {
  s_built = false;
  s_compass = true;
  bindImage(b, 196, 0);
  s_hud = label(b, "", FONT_S);
  lv_obj_set_pos(s_hud, 2, 198);
  s_built = true;
  refreshMap(millis());
}

}  // namespace sd
