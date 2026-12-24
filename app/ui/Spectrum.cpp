// Scooby Deck v3 — live SX1262 RSSI sweep (Wadamesh-style advancing trace).
// Mesh RX is paused for the sweep and restored on stop.
// Copyright (C) 2026 Scooby Deck contributors. GPL-3.0-or-later.
#include <Arduino.h>
#include <math.h>
#include <string.h>
#include <esp_heap_caps.h>
#include <MyMesh.h>
#include <target.h>
#include "Spectrum.h"
#include "DualMeshConfig.h"

namespace sd {
namespace spectrum {

static View* s = nullptr;
static bool s_on = false;

static void* psAlloc(size_t n) {
  void* p = heap_caps_calloc(1, n, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  if (!p) p = calloc(1, n);
  return p;
}

static void applySpan() {
  const float core = the_mesh.getNodePrefs()->freq;
  const float mt = DualMesh::mtFreqMHz();
  s->coreMHz = core;
  s->tasticMHz = mt;
  if (s->span == SPAN_CORE) {
    s->f0 = core - 1.0f; s->f1 = core + 1.0f; s->rbwKHz = 62.5f;
  } else if (s->span == SPAN_TASTIC) {
    s->f0 = mt - 1.5f; s->f1 = mt + 1.5f; s->rbwKHz = DualMesh::mtBw() > 200 ? 250.0f : 125.0f;
  } else {
    s->f0 = 902.0f; s->f1 = 928.0f; s->rbwKHz = 125.0f;
  }
  if (s->f0 < 902.0f) s->f0 = 902.0f;
  if (s->f1 > 928.0f) s->f1 = 928.0f;
  if (s->cursor < 0 || s->cursor >= BINS) s->cursor = BINS / 2;
}

float binMHz(int bin) {
  if (!s) return 0;
  if (bin < 0) bin = 0;
  if (bin >= BINS) bin = BINS - 1;
  return s->f0 + (s->f1 - s->f0) * (float)bin / (float)(BINS - 1);
}

const char* spanName(Span sp) {
  return sp == SPAN_CORE ? "CORE 2M" : sp == SPAN_TASTIC ? "TASTIC 3M" : "US915 26M";
}

bool start() {
  if (s_on) return true;
  if (!s) s = (View*)psAlloc(sizeof(View));
  if (!s) return false;
  memset(s, 0, sizeof(View));
  s->span = SPAN_US915;
  s->peakOn = true;
  s->yMin = -130;
  s->yMax = -70;
  s->cursor = BINS / 2;
  for (int i = 0; i < BINS; i++) { s->rssi[i] = -130; s->peakHold[i] = -140; }
  applySpan();
  if (!radio_driver.spectrumBegin(s->rbwKHz)) {
    radio_driver.spectrumEnd();
    return false;
  }
  s->running = true;
  s_on = true;
  return true;
}

void stop() {
  if (!s_on) return;
  radio_driver.spectrumEnd();
  s_on = false;
  if (s) s->running = false;
}

bool active() { return s_on; }
const View& view() { return *s; }

void setSpan(Span sp) {
  if (!s) return;
  s->span = sp;
  applySpan();
  s->sweepBin = 0;
  for (int i = 0; i < BINS; i++) { s->rssi[i] = -130; s->peakHold[i] = -140; }
  radio_driver.spectrumBegin(s->rbwKHz);
}

void cycleSpan() {
  if (!s) return;
  setSpan((Span)((s->span + 1) % SPAN_COUNT));
}

void togglePeak() { if (s) s->peakOn = !s->peakOn; }

void moveCursor(int delta) {
  if (!s) return;
  s->cursor += delta;
  if (s->cursor < 0) s->cursor = 0;
  if (s->cursor >= BINS) s->cursor = BINS - 1;
}

void setCursorBin(int bin) {
  if (!s) return;
  if (bin < 0) bin = 0;
  if (bin >= BINS) bin = BINS - 1;
  s->cursor = bin;
}

static void finishSweep() {
  int16_t mn = 0, mx = -200, peak = -200;
  int peakBin = 0;
  int32_t sum = 0;
  for (int i = 0; i < BINS; i++) {
    const int16_t v = s->rssi[i];
    sum += v;
    if (i == 0 || v < mn) mn = v;
    if (v > mx) { mx = v; peak = v; peakBin = i; }
    if (s->peakOn && v > s->peakHold[i]) s->peakHold[i] = v;
    else if (s->peakOn && s->peakHold[i] > -140) s->peakHold[i]--;   // slow decay
  }
  s->peakDbm = peak;
  s->peakMHz = binMHz(peakBin);
  s->noiseDbm = (int16_t)(sum / BINS);
  // Auto-scale: expand immediately on a strong signal, ease back, min 30 dB span.
  int16_t wantMax = (int16_t)(mx + 6);
  int16_t wantMin = (int16_t)(mn - 4);
  if (wantMax > -20) wantMax = -20;
  if (wantMin < -140) wantMin = -140;
  if (wantMax - wantMin < 30) {
    const int16_t mid = (int16_t)((wantMax + wantMin) / 2);
    wantMin = (int16_t)(mid - 15);
    wantMax = (int16_t)(mid + 15);
  }
  if (wantMax > s->yMax) s->yMax = wantMax;
  else s->yMax = (int16_t)((s->yMax * 7 + wantMax) / 8);
  if (wantMin < s->yMin) s->yMin = wantMin;
  else s->yMin = (int16_t)((s->yMin * 7 + wantMin) / 8);
  if (s->yMax - s->yMin < 30) s->yMax = (int16_t)(s->yMin + 30);

  s->wfHead = (uint8_t)((s->wfHead + 1) % WF_H);
  const int span = s->yMax - s->yMin;
  for (int i = 0; i < BINS; i++) {
    int v = (s->rssi[i] - s->yMin) * 255 / (span > 0 ? span : 1);
    if (v < 0) v = 0;
    if (v > 255) v = 255;
    s->wf[s->wfHead][i] = (uint8_t)v;
  }
  s->sweeps++;
}

void tick() {
  if (!s_on || !s) return;
  // A handful of bins per UI turn keeps the trace advancing without stalling input.
  const int slice = 12;
  for (int n = 0; n < slice; n++) {
    int16_t rssi = -130;
    radio_driver.spectrumSample(binMHz(s->sweepBin), &rssi);
    s->rssi[s->sweepBin] = rssi;
    s->sweepBin++;
    if (s->sweepBin >= BINS) {
      s->sweepBin = 0;
      finishSweep();
    }
  }
}

}  // namespace spectrum
}  // namespace sd
