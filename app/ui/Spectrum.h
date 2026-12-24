// Scooby Deck v3 — SX1262 RSSI sweep for the Spectrum page.
// Copyright (C) 2026 Scooby Deck contributors. GPL-3.0-or-later.
#pragma once
#include <stdint.h>

namespace sd {
namespace spectrum {

static const int BINS = 160;
static const int WF_H = 72;

enum Span : uint8_t { SPAN_US915 = 0, SPAN_CORE, SPAN_TASTIC, SPAN_COUNT };

struct View {
  float    f0, f1;          // MHz
  float    rbwKHz;
  int16_t  rssi[BINS];
  int16_t  peakHold[BINS];
  uint8_t  wf[WF_H][BINS];  // newest row at wfHead
  uint8_t  wfHead;
  int      cursor;          // bin
  int      sweepBin;        // next bin to measure
  bool     peakOn;
  bool     running;
  Span     span;
  int16_t  yMin, yMax;      // auto-scale, dBm
  int16_t  peakDbm;
  float    peakMHz;
  int16_t  noiseDbm;
  float    coreMHz, tasticMHz;
  uint32_t sweeps;
};

bool start();
void stop();
bool active();
void setSpan(Span s);
void cycleSpan();
void togglePeak();
void moveCursor(int delta);
void setCursorBin(int bin);
void tick();                 // measure a slice of bins, push waterfall
const View& view();
float binMHz(int bin);
const char* spanName(Span s);

}  // namespace spectrum
}  // namespace sd
