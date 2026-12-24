// Scooby Deck v3 — SPECTRUM: live SX1262 RSSI trace + waterfall (US915 / CORE / TASTIC).
// Copyright (C) 2026 Scooby Deck contributors. GPL-3.0-or-later.
#include <Arduino.h>
#include <stdio.h>
#include <math.h>
#include <esp_heap_caps.h>
#include "Ui.h"
#include "Spectrum.h"
#include "Gfx.h"

namespace sd {

static const int kPlotW = 320, kTraceH = 70, kWfH = spectrum::WF_H;
static uint16_t* s_pix = nullptr;
static lv_obj_t* s_img = nullptr;
static lv_image_dsc_t s_dsc;
static lv_obj_t* s_read = nullptr;
static bool s_built = false;

static uint16_t* pix() {
  if (!s_pix) {
    s_pix = (uint16_t*)heap_caps_malloc((size_t)kPlotW * (kTraceH + kWfH) * 2, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!s_pix) s_pix = (uint16_t*)malloc((size_t)kPlotW * (kTraceH + kWfH) * 2);
  }
  return s_pix;
}

static int yOf(int16_t dbm, int16_t yMin, int16_t yMax, int h) {
  if (yMax <= yMin) return h - 1;
  int y = (int)((yMax - dbm) * (h - 1) / (yMax - yMin));
  if (y < 0) y = 0;
  if (y >= h) y = h - 1;
  return y;
}

static void draw() {
  uint16_t* p = pix();
  if (!p || !spectrum::active()) return;
  const spectrum::View& v = spectrum::view();
  const uint16_t bg = gfx::hex565(pal().bg);
  const uint16_t ink = gfx::hex565(pal().ink);
  const uint16_t dim = gfx::hex565(pal().dim);
  const uint16_t warn = gfx::hex565(pal().warn);
  const uint16_t ok = gfx::hex565(pal().ok);
  const int H = kTraceH + kWfH;
  gfx::fill(p, kPlotW, H, bg);

  // grid
  for (int g = 0; g < 4; g++) {
    const int y = g * (kTraceH - 1) / 3;
    gfx::hline(p, kPlotW, H, 0, y, kPlotW, dim);
  }

  auto xOfMHz = [&](float mhz) -> int {
    if (v.f1 <= v.f0) return 0;
    int x = (int)lroundf((mhz - v.f0) * (kPlotW - 1) / (v.f1 - v.f0));
    if (x < 0) x = 0;
    if (x >= kPlotW) x = kPlotW - 1;
    return x;
  };

  // mesh frequency markers
  if (v.coreMHz >= v.f0 && v.coreMHz <= v.f1)
    gfx::vline(p, kPlotW, H, xOfMHz(v.coreMHz), 0, kTraceH, ok);
  if (v.tasticMHz >= v.f0 && v.tasticMHz <= v.f1)
    gfx::vline(p, kPlotW, H, xOfMHz(v.tasticMHz), 0, kTraceH, warn);

  // advancing live trace: measured bins solid, the rest dim from the previous sweep
  int px = -1, py = 0;
  for (int i = 0; i < spectrum::BINS; i++) {
    const int x = i * (kPlotW - 1) / (spectrum::BINS - 1);
    const int y = yOf(v.rssi[i], v.yMin, v.yMax, kTraceH);
    const bool fresh = i < v.sweepBin || v.sweepBin == 0;
    if (px >= 0) gfx::line(p, kPlotW, H, px, py, x, y, fresh ? ink : dim);
    px = x; py = y;
    if (v.peakOn) {
      const int hy = yOf(v.peakHold[i], v.yMin, v.yMax, kTraceH);
      gfx::pixel(p, kPlotW, H, x, hy, warn);
    }
  }

  // cursor
  const int cx = v.cursor * (kPlotW - 1) / (spectrum::BINS - 1);
  gfx::vline(p, kPlotW, H, cx, 0, kTraceH, warn);

  // waterfall, newest row at the top
  for (int row = 0; row < kWfH; row++) {
    const int src = (v.wfHead + kWfH - row) % kWfH;
    for (int i = 0; i < spectrum::BINS; i++) {
      const int x0 = i * kPlotW / spectrum::BINS;
      const int x1 = (i + 1) * kPlotW / spectrum::BINS;
      const uint16_t c = gfx::heat(v.wf[src][i]);
      gfx::hline(p, kPlotW, H, x0, kTraceH + row, x1 - x0, c);
    }
  }
  gfx::vline(p, kPlotW, H, cx, kTraceH, kWfH, warn);

  if (s_img) lv_obj_invalidate(s_img);
}

static void fillReadout() {
  if (!s_read || !spectrum::active()) return;
  const spectrum::View& v = spectrum::view();
  char b[96];
  snprintf(b, sizeof b, "PK %.3f %d  FL %d  MK %.3f %d\n%s  RBW %gk  %s",
           (double)v.peakMHz, (int)v.peakDbm, (int)v.noiseDbm,
           (double)spectrum::binMHz(v.cursor), (int)v.rssi[v.cursor],
           spectrum::spanName(v.span), (double)v.rbwKHz, v.peakOn ? "HOLD" : "LIVE");
  if (strcmp(lv_label_get_text(s_read), b)) lv_label_set_text(s_read, b);
}

void spectrumEnter() {
  if (!spectrum::start()) toast("Spectrum: radio busy");
}
void spectrumLeave() { spectrum::stop(); }

bool spectrumKey(uint32_t key) {
  if (!spectrum::active()) return false;
  if (key == 'u') { spectrum::setSpan(spectrum::SPAN_US915); return true; }
  if (key == 'c') { spectrum::setSpan(spectrum::SPAN_CORE); return true; }
  if (key == 't') { spectrum::setSpan(spectrum::SPAN_TASTIC); return true; }
  if (key == 'z') { spectrum::cycleSpan(); return true; }
  if (key == 'p') { spectrum::togglePeak(); return true; }
  if (key == ',' || key == 'a') { spectrum::moveCursor(-2); return true; }
  if (key == '.' || key == 'd') { spectrum::moveCursor(2); return true; }
  return false;
}

bool spectrumBall(int16_t dx, int16_t dy, bool click) {
  if (!spectrum::active()) return false;
  if (dx) spectrum::moveCursor(dx > 0 ? 2 : -2);
  if (dy) spectrum::moveCursor(dy > 0 ? 2 : -2);
  if (click) spectrum::cycleSpan();
  return true;
}

void spectrumTouch(int16_t x, int16_t y) {
  if (!spectrum::active() || y > 22 + 28 + kTraceH + kWfH) return;
  int bin = x * (spectrum::BINS - 1) / 319;
  spectrum::setCursorBin(bin);
}

void refreshSpectrum(uint32_t) {
  if (!s_built) return;
  spectrum::tick();
  draw();
  fillReadout();
}

void buildSpectrum(lv_obj_t* b) {
  s_built = false;
  spectrumEnter();
  s_read = label(b, "", FONT_S);
  lv_obj_set_pos(s_read, 2, 0);
  lv_obj_set_width(s_read, 316);

  uint16_t* p = pix();
  memset(&s_dsc, 0, sizeof s_dsc);
  s_dsc.header.magic = LV_IMAGE_HEADER_MAGIC;
  s_dsc.header.cf = LV_COLOR_FORMAT_RGB565;
  s_dsc.header.w = kPlotW;
  s_dsc.header.h = kTraceH + kWfH;
  s_dsc.header.stride = kPlotW * 2;
  s_dsc.data_size = (uint32_t)kPlotW * (kTraceH + kWfH) * 2;
  s_dsc.data = (const uint8_t*)p;
  s_img = lv_image_create(b);
  lv_image_set_src(s_img, &s_dsc);
  lv_obj_set_pos(s_img, 0, 28);
  lv_obj_add_flag(s_img, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_add_event_cb(s_img, [](lv_event_t* e) {
    lv_point_t pt;
    lv_indev_get_point(lv_indev_active(), &pt);
    lv_area_t a;
    lv_obj_get_coords(lv_event_get_target_obj(e), &a);
    spectrumTouch((int16_t)(pt.x - a.x1), (int16_t)(pt.y - a.y1 + 50));
  }, LV_EVENT_CLICKED, nullptr);

  lv_obj_t* hint = label(b, "Z span  P hold  ball cursor  B back", FONT_S, pal().dim);
  lv_obj_set_pos(hint, 2, 28 + kTraceH + kWfH + 2);
  s_built = true;
  refreshSpectrum(millis());
}

}  // namespace sd
