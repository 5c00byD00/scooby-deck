// Scooby Deck v3 — retro alert tones on the T-Deck Plus speaker (MAX98357A on I2S).
// Copyright (C) 2026 Scooby Deck contributors. GPL-3.0-or-later.
//
// No audio files: every tone is a short list of (frequency, duration) steps rendered on the
// fly as a soft-edged square wave. The I2S driver is installed only while a tone plays.
#pragma once
#include <stdint.h>

namespace beep {

static const uint8_t SILENT = 0;            // tone index 0
uint8_t     toneCount();                    // including SILENT
const char* toneName(uint8_t i);            // "SILENT", "PAGER CHIRP", ...
uint8_t     volumeCount();
const char* volumeName(uint8_t v);          // LOW / MED / HIGH
void        play(uint8_t tone, uint8_t vol); // non-blocking; a new tone replaces a queued one
bool        busy();
uint32_t    played();                       // tones finished since boot (I2S driver came up)
uint32_t    failed();                       // tones whose I2S setup failed

}  // namespace beep
