// Scooby Deck v3 — SETUP > SELF TEST: a re-runnable check of the deck's hardware, PASS / FAIL
// per item with the measured value. Inside the firmware, so it works the same whether the deck
// boots it directly or from M5 Launcher. Nothing is transmitted: the radio is only read.
// Copyright (C) 2026 Scooby Deck contributors. GPL-3.0-or-later.
#include <Arduino.h>
#include <SD.h>
#include <esp_chip_info.h>
#include <esp_mac.h>
#include <esp_ota_ops.h>
#include <esp_flash.h>
#include <MyMesh.h>
#include <target.h>
#include "Ui.h"
#include "Alerts.h"
#include "Beeper.h"
#include "Gps.h"
#include "DualMeshConfig.h"
#include "ScoobyVersion.h"

namespace sd {

enum Res : uint8_t { R_WAIT = 0, R_PASS, R_FAIL, R_SKIP, R_INFO };
enum Item : uint8_t { I_LORA = 0, I_GPS, I_DISPLAY, I_KEYS, I_BALL, I_TOUCH, I_SPEAKER, I_BATT, I_SD, I_RADIOS,
                      I_MEM, I_FW, I_COUNT };
static const char* const kName[I_COUNT] = { "LORA SX1262", "GPS", "DISPLAY", "KEYBOARD", "TRACKBALL", "TOUCH",
                                            "SPEAKER", "BATTERY", "SD CARD", "WIFI / BT", "MEMORY", "FIRMWARE" };
static lv_obj_t* s_row[I_COUNT];
static lv_obj_t* s_sum = nullptr;
static Res s_res[I_COUNT];
static uint32_t s_startMs = 0;
static HwInfo s_base;
static uint32_t s_beepPlayed = 0, s_beepFailed = 0;
static bool s_kbI2c = false, s_touchI2c = false;
static Res s_sdRes = R_WAIT; static char s_sdVal[32];

static void put(Item i, Res r, const char* val) {
  s_res[i] = r;
  if (!s_row[i]) return;
  char b[48];
  static const char* const tag[] = { "WAIT", "PASS", "FAIL", "SKIP", "INFO" };
  snprintf(b, sizeof b, "%s %s", tag[r], val);
  rowSet(s_row[i], b);
  lv_obj_t* rr = lv_obj_get_child(s_row[i], 1);
  const uint32_t c = r == R_PASS ? pal().ok : r == R_FAIL ? pal().err : r == R_WAIT ? pal().warn : pal().ink;
  lv_obj_set_style_text_color(rr, lv_color_hex(c), 0);
  lv_obj_set_style_text_opa(rr, LV_OPA_COVER, 0);
}

// The one-shot parts (SD card, I2C probes, test tone) run when the page opens / RUN AGAIN.
static void runOnce() {
  s_startMs = millis();
  s_base = halInfo();
  s_kbI2c = halI2cProbe(0x55);
  s_touchI2c = halI2cProbe(0x5D) || halI2cProbe(0x14);
  // SD card: mount and list the root
  if (sdBegin()) {
    File root = SD.open("/");
    int n = 0;
    if (root) { for (File f = root.openNextFile(); f && n < 999; f = root.openNextFile()) { n++; f.close(); } root.close(); }
    const uint64_t mb = SD.cardSize() / (1024ull * 1024ull);
    if (root || n) { s_sdRes = R_PASS; snprintf(s_sdVal, sizeof s_sdVal, "%lluMB %d files", (unsigned long long)mb, n); }
    else { s_sdRes = R_FAIL; snprintf(s_sdVal, sizeof s_sdVal, "mounted, read failed"); }
  } else {
    s_sdRes = R_FAIL; snprintf(s_sdVal, sizeof s_sdVal, "no card / mount failed");
  }
  // speaker: a short TERM BELL, unless alerts are on SILENT
  s_beepPlayed = beep::played();
  s_beepFailed = beep::failed();
  if (alertPrefs().tone) beep::play(3, alertPrefs().vol);
}

void refreshSelfTest(uint32_t now) {
  if (!s_row[0]) return;
  char b[48];
  const uint32_t t = now - s_startMs;
  // LoRa: the radio task owns the chip; it is alive when a profile is applied and it measures noise
  {
    const DualMesh::RadioStats st = radio_driver.stats();
    const uint8_t on = radio_driver.onProfile();
    const bool ok = on != DualMesh::ON_NONE && st.noise < -40 && st.noise > -150;
    const uint8_t m = DualMesh::cfg().mode;
    if (m == DualMesh::MODE_MESHCORE) snprintf(b, sizeof b, "MC %.3f n%d", (double)radio_driver.mcProfile().freq, st.noise);
    else if (m == DualMesh::MODE_MESHTASTIC) snprintf(b, sizeof b, "MT %.3f n%d", (double)DualMesh::mtFreqMHz(), st.noise);
    else snprintf(b, sizeof b, "%.2f/%.2f", (double)radio_driver.mcProfile().freq, (double)DualMesh::mtFreqMHz());
    put(I_LORA, ok ? R_PASS : (t < 3000 ? R_WAIT : R_FAIL), ok ? b : "no radio activity");
  }
  {
    const gps::Status g = gps::status();
    if (!g.on) put(I_GPS, R_SKIP, "OFF (SETUP>LOCATION)");
    else if (g.valid) { snprintf(b, sizeof b, "FIX %ld sats", g.sats); put(I_GPS, R_PASS, b); }
    else if (g.uart) { snprintf(b, sizeof b, "data, no fix %ld sat", g.sats); put(I_GPS, R_PASS, b); }
    else put(I_GPS, t < 5000 ? R_WAIT : R_FAIL, "no NMEA data");
  }
  const HwInfo h = halInfo();
  {
    snprintf(b, sizeof b, "320x240 %u%% bl", prefs().brightness);
    put(I_DISPLAY, h.displayOk && h.flushes > s_base.flushes ? R_PASS : (h.displayOk ? R_WAIT : R_FAIL), b);
  }
  if (!s_kbI2c) put(I_KEYS, R_FAIL, "no reply at I2C 0x55");
  else if (h.keys > s_base.keys) { snprintf(b, sizeof b, "%lu keys", (unsigned long)(h.keys - s_base.keys)); put(I_KEYS, R_PASS, b); }
  else put(I_KEYS, R_WAIT, "press any key");
  if (h.balls > s_base.balls || h.clicks > s_base.clicks) {
    snprintf(b, sizeof b, "%lu rolls %lu clicks", (unsigned long)(h.balls - s_base.balls), (unsigned long)(h.clicks - s_base.clicks));
    put(I_BALL, R_PASS, b);
  } else put(I_BALL, R_WAIT, "roll the trackball");
  if (!s_touchI2c) put(I_TOUCH, R_FAIL, "no reply 0x5D/0x14");
  else if (h.touches > s_base.touches) { snprintf(b, sizeof b, "%lu taps", (unsigned long)(h.touches - s_base.touches)); put(I_TOUCH, R_PASS, b); }
  else put(I_TOUCH, R_WAIT, "tap the screen");
  if (!alertPrefs().tone) put(I_SPEAKER, R_SKIP, "silent (SETUP>ALERTS)");
  else if (beep::failed() > s_beepFailed) put(I_SPEAKER, R_FAIL, "I2S init failed");
  else if (beep::played() > s_beepPlayed) put(I_SPEAKER, R_PASS, "tone played (heard?)");
  else put(I_SPEAKER, t < 3000 ? R_WAIT : R_FAIL, "playing...");
  {
    const uint16_t mv = battMv();
    snprintf(b, sizeof b, "%u.%02u V %u%%", mv / 1000, mv % 1000 / 10, battPct());
    put(I_BATT, mv >= 3000 && mv <= 4500 ? R_PASS : R_FAIL, mv ? b : "no reading");
  }
  put(I_SD, s_sdRes, s_sdVal);
  {
    esp_chip_info_t ci;
    esp_chip_info(&ci);
    const bool wifi = ci.features & CHIP_FEATURE_WIFI_BGN, ble = ci.features & CHIP_FEATURE_BLE;
    uint8_t mac[6] = {0};
    esp_read_mac(mac, ESP_MAC_WIFI_STA);
    snprintf(b, sizeof b, "%s%s ..%02X%02X%02X", wifi ? "WIFI " : "", ble ? "BLE" : "", mac[3], mac[4], mac[5]);
    put(I_RADIOS, wifi && ble ? R_PASS : R_FAIL, b);
  }
  {
    const uint32_t ps = ESP.getPsramSize();
    snprintf(b, sizeof b, "PSRAM %luK heap %luK", (unsigned long)(ps / 1024), (unsigned long)(ESP.getFreeHeap() / 1024));
    put(I_MEM, ps ? R_PASS : R_FAIL, b);
  }
  {
    const esp_partition_t* p = esp_ota_get_running_partition();
    uint32_t fl = 0;
    esp_flash_get_size(nullptr, &fl);
    snprintf(b, sizeof b, "%s@%lX %luMB", p ? p->label : "?", p ? (unsigned long)p->address : 0UL,
             (unsigned long)(fl / (1024 * 1024)));
    put(I_FW, R_INFO, b);
  }
  int np = 0, nf = 0, nw = 0;
  for (int i = 0; i < I_COUNT; i++) { np += s_res[i] == R_PASS; nf += s_res[i] == R_FAIL; nw += s_res[i] == R_WAIT; }
  snprintf(b, sizeof b, "%d PASS  %d FAIL  %d WAITING", np, nf, nw);
  if (s_sum && strcmp(lv_label_get_text(s_sum), b)) lv_label_set_text(s_sum, b);
}

static void againCb(lv_event_t*) { go(P_SELFTEST); }

void buildSelfTest(lv_obj_t* b) {
  lv_obj_t* l = list(b, 0, 0, 320, 218);
  char v[40];
  snprintf(v, sizeof v, "v%s", SCOOBY_DECK_VERSION);
  lv_obj_t* first = row(l, "RUN AGAIN", v, againCb);
  s_sum = label(l, "", FONT_M);
  lv_obj_set_width(s_sum, lv_pct(100));
  for (int i = 0; i < I_COUNT; i++) { s_res[i] = R_WAIT; s_row[i] = row(l, kName[i], "WAIT ......", nullptr); }
  lv_obj_t* h = label(l,
      "Keyboard / trackball / touch pass\n"
      "once you press, roll and tap. The\n"
      "speaker plays a short TERM BELL\n"
      "(skipped on SILENT): PASS means the\n"
      "amp took the sound - listen for it.\n"
      "LORA only reads the radio; nothing\n"
      "is sent. FIRMWARE: the partition it\n"
      "runs from (M5 Launcher: not app0).",
      FONT_S, pal().dim);
  lv_obj_set_width(h, lv_pct(100));
  lv_group_focus_obj(first);
  runOnce();
  refreshSelfTest(millis());
}

}  // namespace sd
