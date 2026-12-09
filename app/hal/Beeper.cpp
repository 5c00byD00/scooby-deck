// Scooby Deck v3 — retro alert tones (see Beeper.h).
// Copyright (C) 2026 Scooby Deck contributors. GPL-3.0-or-later.
#include <Arduino.h>
#include <driver/i2s.h>
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>
#include "Beeper.h"

namespace beep {

// T-Deck / T-Deck Plus speaker amp (LilyGO utilities.h: BOARD_I2S_WS 5, BCK 7, DOUT 6)
static const int kPinWs = 5, kPinBck = 7, kPinDout = 6;
static const i2s_port_t kPort = I2S_NUM_1;   // I2S0 left alone
static const uint32_t kRate = 22050;

struct Note { uint16_t hz; uint16_t ms; };   // hz 0 = rest
struct Tone { const char* name; const Note* notes; uint8_t n; };

// Our own little sequences, in the spirit of old pagers, phones and terminals.
static const Note kPager[]  = { {2900,70},{0,45},{2900,70},{0,45},{2900,70},{0,170},
                                {2900,70},{0,45},{2900,70},{0,45},{2900,70} };          // beeper triple chirp x2
static const Note kMorse[]  = { {1800,60},{0,60},{1800,60},{0,60},{1800,60},{0,180},     // S
                                {1800,180},{0,60},{1800,180},{0,180},                    // M
                                {1800,60},{0,60},{1800,60},{0,60},{1800,60} };           // S  (SMS in Morse)
static const Note kBell[]   = { {750,190} };                                             // terminal BEL
static const Note kArcade[] = { {1047,50},{1319,50},{1568,50},{2093,120} };              // rising 8-bit blip
static const Note kBoop[]   = { {2400,90},{0,40},{1600,150} };                           // two-tone beeper
static const Tone kTones[] = {
  { "SILENT",      nullptr, 0 },
  { "PAGER CHIRP", kPager,  sizeof kPager / sizeof kPager[0] },
  { "SMS MORSE",   kMorse,  sizeof kMorse / sizeof kMorse[0] },
  { "TERM BELL",   kBell,   sizeof kBell / sizeof kBell[0] },
  { "ARCADE BLIP", kArcade, sizeof kArcade / sizeof kArcade[0] },
  { "BEEPER BOOP", kBoop,   sizeof kBoop / sizeof kBoop[0] },
};
static const char* const kVol[] = { "LOW", "MED", "HIGH" };
static const int16_t kAmp[] = { 1800, 5000, 12000 };

uint8_t toneCount() { return sizeof kTones / sizeof kTones[0]; }
const char* toneName(uint8_t i) { return kTones[i < toneCount() ? i : 0].name; }
uint8_t volumeCount() { return 3; }
const char* volumeName(uint8_t v) { return kVol[v < 3 ? v : 0]; }

struct Req { uint8_t tone, vol; };
static QueueHandle_t s_q = nullptr;
static volatile bool s_busy = false;
static volatile uint32_t s_played = 0, s_failed = 0;
bool busy() { return s_busy; }
uint32_t played() { return s_played; }
uint32_t failed() { return s_failed; }

static bool i2sUp() {
  i2s_config_t c = {};
  c.mode = (i2s_mode_t)(I2S_MODE_MASTER | I2S_MODE_TX);
  c.sample_rate = kRate;
  c.bits_per_sample = I2S_BITS_PER_SAMPLE_16BIT;
  c.channel_format = I2S_CHANNEL_FMT_RIGHT_LEFT;
  c.communication_format = I2S_COMM_FORMAT_STAND_I2S;
  c.intr_alloc_flags = 0;
  c.dma_buf_count = 4;
  c.dma_buf_len = 256;
  c.use_apll = false;
  c.tx_desc_auto_clear = true;   // underrun = silence, never a stuck buzz
  if (i2s_driver_install(kPort, &c, 0, nullptr) != ESP_OK) return false;
  i2s_pin_config_t p = {};
  p.mck_io_num = I2S_PIN_NO_CHANGE;
  p.bck_io_num = kPinBck;
  p.ws_io_num = kPinWs;
  p.data_out_num = kPinDout;
  p.data_in_num = I2S_PIN_NO_CHANGE;
  if (i2s_set_pin(kPort, &p) != ESP_OK) { i2s_driver_uninstall(kPort); return false; }
  i2s_zero_dma_buffer(kPort);
  return true;
}

static void render(const Tone& t, int16_t amp) {
  static int16_t buf[128 * 2];   // stereo frames
  const uint32_t ramp = kRate / 400;   // 2.5 ms fade in / out: no clicks
  for (uint8_t k = 0; k < t.n; k++) {
    const Note& n = t.notes[k];
    const uint32_t total = (uint32_t)n.ms * kRate / 1000;
    const uint32_t inc = n.hz ? (uint32_t)(((uint64_t)n.hz << 32) / kRate) : 0;   // phase step
    uint32_t ph = 0, i = 0;
    while (i < total) {
      const uint32_t chunk = total - i < 128 ? total - i : 128;
      for (uint32_t j = 0; j < chunk; j++, i++) {
        int32_t s = 0;
        if (inc) {
          int32_t a = amp;
          if (i < ramp) a = a * (int32_t)i / (int32_t)ramp;
          else if (total - i < ramp) a = a * (int32_t)(total - i) / (int32_t)ramp;
          s = (ph & 0x80000000u) ? -a : a;
          ph += inc;
        }
        buf[2 * j] = buf[2 * j + 1] = (int16_t)s;
      }
      size_t w = 0;
      i2s_write(kPort, buf, chunk * 4, &w, pdMS_TO_TICKS(200));
    }
  }
  // flush the DMA ring with silence before the driver goes away
  memset(buf, 0, sizeof buf);
  size_t w = 0;
  for (int r = 0; r < 8; r++) i2s_write(kPort, buf, sizeof buf, &w, pdMS_TO_TICKS(100));
}

static void task(void*) {
  Req r;
  for (;;) {
    if (xQueueReceive(s_q, &r, portMAX_DELAY) != pdTRUE) continue;
    if (!r.tone || r.tone >= toneCount()) continue;
    s_busy = true;
    if (i2sUp()) {
      render(kTones[r.tone], kAmp[r.vol < 3 ? r.vol : 0]);
      i2s_driver_uninstall(kPort);
      s_played++;
    } else {
      Serial.println("[beep] I2S init failed");
      s_failed++;
    }
    s_busy = false;
  }
}

void play(uint8_t tone, uint8_t vol) {
  if (!tone || tone >= toneCount()) return;
  if (!s_q) {
    s_q = xQueueCreate(1, sizeof(Req));
    if (!s_q) return;
    xTaskCreatePinnedToCore(task, "beep", 3072, nullptr, 2, nullptr, 1);
  }
  const Req r = { tone, vol };
  s_busy = true;   // until the task has played it
  xQueueOverwrite(s_q, &r);
}

}  // namespace beep
