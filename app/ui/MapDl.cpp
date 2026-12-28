// Scooby Deck v3 — on-demand Wi-Fi offline map tile downloader.
// Pauses DualMesh radio on the shared SPI bus, connects Wi-Fi STA, syncs NTP if needed,
// fetches OSM PNG tiles into /maps/{z}/{x}/{y}.png via atomic .tmp rename, then tears
// down Wi-Fi and resumes the radio on every exit path.
// Copyright (C) 2026 Scooby Deck contributors. GPL-3.0-or-later.
#include <Arduino.h>
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <HTTPClient.h>
#include <SD.h>
#include <time.h>
#include <math.h>
#include <string.h>
#include <stdio.h>
#include <esp_heap_caps.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <target.h>
#include "MapDl.h"
#include "Map.h"
#include "Gps.h"
#include "Ui.h"
#include "DualMeshStore.h"

namespace sd {
namespace mapdl {

static const uint8_t kRadii[RADIUS_COUNT] = { 1, 2, 4, 8 };
struct ZoomPreset { uint8_t zMin, zMax; const char* label; };
static const ZoomPreset kZooms[ZOOM_COUNT] = {
  { 12, 14, "12-14" },
  { 13, 15, "13-15" },
  { 14, 16, "14-16" },
};

static const char* kStoreKey = "wifi3";
static const char* kUserAgent = "ScoobyDeck-offline-maps/3.0 (T-Deck Plus; personal offline use)";
static const time_t kMinValidEpoch = 1704067200;  // 2024-01-01 00:00:00 UTC
static const size_t kBufSize = 16384;             // 16 KB PSRAM streaming buffer
static const uint32_t kTileDelayMs = 250;

// ISRG Root X1 (Let's Encrypt / tile.openstreetmap.org), valid until 2035-06-04
static const char kIsrgRootX1Pem[] =
"-----BEGIN CERTIFICATE-----\n"
"MIIFazCCA1OgAwIBAgIRAIIQz7DSQONZRGPgu2OCiwAwDQYJKoZIhvcNAQELBQAw\n"
"TzELMAkGA1UEBhMCVVMxKTAnBgNVBAoTIEludGVybmV0IFNlY3VyaXR5IFJlc2Vh\n"
"cmNoIEdyb3VwMRUwEwYDVQQDEwxJU1JHIFJvb3QgWDEwHhcNMTUwNjA0MTEwNDM4\n"
"WhcNMzUwNjA0MTEwNDM4WjBPMQswCQYDVQQGEwJVUzEpMCcGA1UEChMgSW50ZXJu\n"
"ZXQgU2VjdXJpdHkgUmVzZWFyY2ggR3JvdXAxFTATBgNVBAMTDElTUkcgUm9vdCBY\n"
"MTCCAiIwDQYJKoZIhvcNAQEBBQADggIPADCCAgoCggIBAK3oJHP0FDfzm54rVygc\n"
"h77ct984kIxuPOZXoHj3dcKi/vVqbvYATyjb3miGbESTtrFj/RQSa78f0uoxmyF+\n"
"0TM8ukj13Xnfs7j/EvEhmkvBioZxaUpmZmyPfjxwv60pIgbz5MDmgK7iS4+3mX6U\n"
"A5/TR5d8mUgjU+g4rk8Kb4Mu0UlXjIB0ttov0DiNewNwIRt18jA8+o+u3dpjq+sW\n"
"T8KOEUt+zwvo/7V3LvSye0rgTBIlDHCNAymg4VMk7BPZ7hm/ELNKjD+Jo2FR3qyH\n"
"B5T0Y3HsLuJvW5iB4YlcNHlsdu87kGJ55tukmi8mxdAQ4Q7e2RCOFvu396j3x+UC\n"
"B5iPNgiV5+I3lg02dZ77DnKxHZu8A/lJBdiB3QW0KtZB6awBdpUKD9jf1b0SHzUv\n"
"KBds0pjBqAlkd25HN7rOrFleaJ1/ctaJxQZBKT5ZPt0m9STJEadao0xAH0ahmbWn\n"
"OlFuhjuefXKnEgV4We0+UXgVCwOPjdAvBbI+e0ocS3MFEvzG6uBQE3xDk3SzynTn\n"
"jh8BCNAw1FtxNrQHusEwMFxIt4I7mKZ9YIqioymCzLq9gwQbooMDQaHWBfEbwrbw\n"
"qHyGO0aoSCqI3Haadr8faqU9GY/rOPNk3sgrDQoo//fb4hVC1CLQJ13hef4Y53CI\n"
"rU7m2Ys6xt0nUW7/vGT1M0NPAgMBAAGjQjBAMA4GA1UdDwEB/wQEAwIBBjAPBgNV\n"
"HRMBAf8EBTADAQH/MB0GA1UdDgQWBBR5tFnme7bl5AFzgAiIyBpY9umbbjANBgkq\n"
"hkiG9w0BAQsFAAOCAgEAVR9YqbyyqFDQDLHYGmkgJykIrGF1XIpu+ILlaS/V9lZL\n"
"ubhzEFnTIZd+50xx+7LSYK05qAvqFyFWhfFQDlnrzuBZ6brJFe+GnY+EgPbk6ZGQ\n"
"3BebYhtF8GaV0nxvwuo77x/Py9auJ/GpsMiu/X1+mvoiBOv/2X/qkSsisRcOj/KK\n"
"NFtY2PwByVS5uCbMiogziUwthDyC3+6WVwW6LLv3xLfHTjuCvjHIInNzktHCgKQ5\n"
"ORAzI4JMPJ+GslWYHb4phowim57iaztXOoJwTdwJx4nLCgdNbOhdjsnvzqvHu7Ur\n"
"TkXWStAmzOVyyghqpZXjFaH3pO3JLF+l+/+sKAIuvtd7u+Nxe5AW0wdeRlN8NwdC\n"
"jNPElpzVmbUq4JUagEiuTDkHzsxHpFKVK7q4+63SM1N95R1NbdWhscdCb+ZAJzVc\n"
"oyi3B43njTOQ5yOf+1CceWxG1bQVs5ZufpsMljq4Ui0/1lvh+wjChP4kqKOJ2qxq\n"
"4RgqsahDYVvTH9w7jXbyLeiNdd8XM2w9U/t7y0Ff/9yi0GE44Za4rF2LN9d11TPA\n"
"mRGunUHBcnWEvgJBQl9nJEiU0Zsnvgc/ubhPgXRR4Xq37Z0j4r7g1SgEEzwxA57d\n"
"emyPxgcYxn/eR44/KJ4EBs+lVDR3veyJm+kXQ99b21/+jh5Xos1AnX5iItreGCc=\n"
"-----END CERTIFICATE-----\n";

static Config s_cfg {};
static bool s_cfgLoaded = false;

static portMUX_TYPE s_mux = portMUX_INITIALIZER_UNLOCKED;
static Progress s_prog { ST_IDLE, 0, 0, 0, 0, false, "Idle" };
static volatile bool s_running = false;
static volatile bool s_cancel = false;
static volatile bool s_radioPaused = false;
static volatile bool s_needsCacheClear = false;
static TaskHandle_t s_task = nullptr;

struct Job {
  char     ssid[33];
  char     pass[65];
  int32_t  latE6;
  int32_t  lonE6;
  uint8_t  radiusIdx;
  uint8_t  zoomIdx;
  uint16_t total;
};
static Job s_job {};

static void* psAlloc(size_t n) {
  void* p = heap_caps_malloc(n, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  if (!p) p = malloc(n);
  return p;
}

static void setProg(State st, uint16_t done, uint16_t total, uint16_t skipped, uint16_t failed,
                    bool insecure, const char* msg) {
  portENTER_CRITICAL(&s_mux);
  s_prog.state = st;
  s_prog.done = done;
  s_prog.total = total;
  s_prog.skipped = skipped;
  s_prog.failed = failed;
  s_prog.tlsInsecure = insecure;
  snprintf(s_prog.status, sizeof s_prog.status, "%s", msg ? msg : "");
  portEXIT_CRITICAL(&s_mux);
}

static void setStatus(State st, const char* msg) {
  portENTER_CRITICAL(&s_mux);
  s_prog.state = st;
  snprintf(s_prog.status, sizeof s_prog.status, "%s", msg ? msg : "");
  portEXIT_CRITICAL(&s_mux);
}

// ---------------------------------------------------------------- config
static void defaultConfig() {
  memset(&s_cfg, 0, sizeof s_cfg);
  s_cfg.version = 1;
  s_cfg.radiusIdx = 1;   // 2 km
  s_cfg.zoomIdx = 1;     // 13-15
  s_cfg.centerMode = 0;  // GPS (fallback to Map)
}

void loadConfig() {
  if (s_cfgLoaded) return;
  defaultConfig();
  Config tmp {};
  if (DualMesh::Store::get(kStoreKey, &tmp, sizeof tmp) == (long)sizeof tmp && tmp.version == 1) {
    if (tmp.radiusIdx >= RADIUS_COUNT) tmp.radiusIdx = 1;
    if (tmp.zoomIdx >= ZOOM_COUNT) tmp.zoomIdx = 1;
    if (tmp.centerMode > 1) tmp.centerMode = 0;
    tmp.ssid[sizeof tmp.ssid - 1] = 0;
    tmp.pass[sizeof tmp.pass - 1] = 0;
    s_cfg = tmp;
  }
  s_cfgLoaded = true;
}

void saveConfig() {
  loadConfig();
  s_cfg.version = 1;
  s_cfg.ssid[sizeof s_cfg.ssid - 1] = 0;
  s_cfg.pass[sizeof s_cfg.pass - 1] = 0;
  DualMesh::Store::put(kStoreKey, &s_cfg, sizeof s_cfg);
}

void forgetCreds() {
  loadConfig();
  memset(s_cfg.ssid, 0, sizeof s_cfg.ssid);
  memset(s_cfg.pass, 0, sizeof s_cfg.pass);
  DualMesh::Store::remove(kStoreKey);
}

Config& config() {
  loadConfig();
  return s_cfg;
}

uint8_t radiusKm(uint8_t idx) { return kRadii[idx < RADIUS_COUNT ? idx : 1]; }
const char* zoomLabel(uint8_t idx) { return kZooms[idx < ZOOM_COUNT ? idx : 1].label; }
void zoomBounds(uint8_t idx, uint8_t* zMin, uint8_t* zMax) {
  const ZoomPreset& zp = kZooms[idx < ZOOM_COUNT ? idx : 1];
  if (zMin) *zMin = zp.zMin;
  if (zMax) *zMax = zp.zMax;
}

// ---------------------------------------------------------------- tile math
static void latLonToTile(double lat, double lon, int z, int* tx, int* ty) {
  if (lat > 85.0511) lat = 85.0511;
  if (lat < -85.0511) lat = -85.0511;
  const int n = 1 << z;
  int x = (int)floor((lon + 180.0) / 360.0 * n);
  const double lr = lat * 0.017453292519943295;
  int y = (int)floor((1.0 - log(tan(lr) + 1.0 / cos(lr)) / 3.141592653589793) * 0.5 * n);
  if (x < 0) x = 0;
  if (x >= n) x = n - 1;
  if (y < 0) y = 0;
  if (y >= n) y = n - 1;
  *tx = x;
  *ty = y;
}

static void bboxForZoom(double lat, double lon, double radKm, int z,
                        int* x0Out, int* x1Out, int* y0Out, int* y1Out) {
  const double dlat = radKm / 111.0;
  double cosLat = cos(lat * 0.017453292519943295);
  if (cosLat < 0.2) cosLat = 0.2;
  const double dlon = radKm / (111.0 * cosLat);
  int x0, y1, x1, y0;
  latLonToTile(lat - dlat, lon - dlon, z, &x0, &y1);
  latLonToTile(lat + dlat, lon + dlon, z, &x1, &y0);
  if (x0 > x1) { int t = x0; x0 = x1; x1 = t; }
  if (y0 > y1) { int t = y0; y0 = y1; y1 = t; }
  *x0Out = x0; *x1Out = x1; *y0Out = y0; *y1Out = y1;
}

bool resolveCenter(int32_t* latE6, int32_t* lonE6, bool* usingGps) {
  loadConfig();
  const gps::Status g = gps::status();
  if (s_cfg.centerMode == 0 && g.valid && (g.latE6 || g.lonE6)) {
    if (latE6) *latE6 = g.latE6;
    if (lonE6) *lonE6 = g.lonE6;
    if (usingGps) *usingGps = true;
    return true;
  }
  const int32_t ml = maps::centerLatE6();
  const int32_t mn = maps::centerLonE6();
  if (ml || mn) {
    if (latE6) *latE6 = ml;
    if (lonE6) *lonE6 = mn;
    if (usingGps) *usingGps = false;
    return true;
  }
  if (g.valid && (g.latE6 || g.lonE6)) {
    if (latE6) *latE6 = g.latE6;
    if (lonE6) *lonE6 = g.lonE6;
    if (usingGps) *usingGps = true;
    return true;
  }
  if (latE6) *latE6 = 0;
  if (lonE6) *lonE6 = 0;
  if (usingGps) *usingGps = false;
  return false;
}

int estimateTiles(int32_t latE6, int32_t lonE6, uint8_t radiusIdx, uint8_t zoomIdx) {
  if (!latE6 && !lonE6) return 0;
  const double lat = latE6 / 1e6;
  const double lon = lonE6 / 1e6;
  const double rKm = (double)radiusKm(radiusIdx);
  uint8_t zMin = 13, zMax = 15;
  zoomBounds(zoomIdx, &zMin, &zMax);
  int total = 0;
  for (int z = zMin; z <= zMax; z++) {
    int x0, x1, y0, y1;
    bboxForZoom(lat, lon, rKm, z, &x0, &x1, &y0, &y1);
    total += (x1 - x0 + 1) * (y1 - y0 + 1);
  }
  return total;
}

// ---------------------------------------------------------------- worker
static bool sleepCancelable(uint32_t ms) {
  const uint32_t t0 = millis();
  while (!s_cancel && (uint32_t)(millis() - t0) < ms) {
    vTaskDelay(pdMS_TO_TICKS(25));
  }
  return !s_cancel;
}

static bool fetchTileToSd(HTTPClient& http, WiFiClientSecure& client,
                          uint8_t* buf, size_t bufCap,
                          int z, int x, int y, int* httpCodeOut) {
  char url[96];
  snprintf(url, sizeof url, "https://tile.openstreetmap.org/%d/%d/%d.png", z, x, y);
  if (!http.begin(client, url)) {
    if (httpCodeOut) *httpCodeOut = -1;
    return false;
  }
  http.setReuse(true);
  http.setConnectTimeout(10000);
  http.setTimeout(15000);
  http.setUserAgent(kUserAgent);

  const int code = http.GET();
  if (httpCodeOut) *httpCodeOut = code;
  if (code != HTTP_CODE_OK) {
    http.end();
    return false;
  }

  const int contentLen = http.getSize();  // -1 if chunked
  WiFiClient* stream = http.getStreamPtr();
  if (!stream) {
    http.end();
    return false;
  }

  char tmpPath[48], dstPath[48];
  snprintf(tmpPath, sizeof tmpPath, "/maps/%d/%d/%d.tmp", z, x, y);
  snprintf(dstPath, sizeof dstPath, "/maps/%d/%d/%d.png", z, x, y);
  if (SD.exists(tmpPath)) SD.remove(tmpPath);

  File f = SD.open(tmpPath, FILE_WRITE);
  if (!f) {
    http.end();
    return false;
  }

  static const uint8_t kPngSig[8] = { 0x89, 'P', 'N', 'G', 0x0D, 0x0A, 0x1A, 0x0A };
  size_t totalRead = 0;
  bool sigOk = false;
  bool writeOk = true;
  uint32_t lastDataMs = millis();

  while (!s_cancel) {
    if (contentLen > 0 && (int)totalRead >= contentLen) break;
    const size_t avail = stream->available();
    if (avail > 0) {
      size_t want = avail < bufCap ? avail : bufCap;
      if (contentLen > 0 && (int)(totalRead + want) > contentLen) {
        want = (size_t)(contentLen - (int)totalRead);
      }
      const int n = stream->readBytes(buf, want);
      if (n <= 0) break;
      if (totalRead == 0) {
        sigOk = (n >= 8 && memcmp(buf, kPngSig, 8) == 0);
        if (!sigOk) { writeOk = false; break; }
      }
      if (f.write(buf, (size_t)n) != (size_t)n) {
        writeOk = false;
        break;
      }
      totalRead += (size_t)n;
      lastDataMs = millis();
    } else {
      if (!http.connected()) break;
      if ((uint32_t)(millis() - lastDataMs) > 12000) {
        writeOk = false;
        break;
      }
      vTaskDelay(pdMS_TO_TICKS(10));
    }
  }

  f.close();
  http.end();

  const bool complete = writeOk && sigOk && !s_cancel && totalRead >= 8 &&
                        (contentLen <= 0 || (int)totalRead == contentLen);
  if (!complete) {
    SD.remove(tmpPath);
    return false;
  }
  if (SD.exists(dstPath)) SD.remove(dstPath);
  if (!SD.rename(tmpPath, dstPath)) {
    SD.remove(tmpPath);
    return false;
  }
  return true;
}

static void workerTask(void*) {
  uint8_t* buf = (uint8_t*)psAlloc(kBufSize);
  uint16_t done = 0, skipped = 0, failed = 0;
  const uint16_t total = s_job.total;
  bool tlsInsecure = false;

  if (!buf) {
    setProg(ST_ERROR, 0, total, 0, 0, false, "Out of memory");
    goto cleanup;
  }

  // 1. Connect Wi-Fi STA
  setProg(ST_WIFI, 0, total, 0, 0, false, "Connecting Wi-Fi...");
  WiFi.mode(WIFI_STA);
  WiFi.setAutoReconnect(false);
  WiFi.begin(s_job.ssid, s_job.pass);

  {
    const uint32_t t0 = millis();
    while (!s_cancel && WiFi.status() != WL_CONNECTED && (uint32_t)(millis() - t0) < 15000) {
      vTaskDelay(pdMS_TO_TICKS(100));
    }
  }
  if (s_cancel) {
    setProg(ST_CANCELLED, 0, total, 0, 0, false, "Cancelled");
    goto cleanup;
  }
  if (WiFi.status() != WL_CONNECTED) {
    setProg(ST_ERROR, 0, total, 0, 0, false, "Wi-Fi connect failed");
    goto cleanup;
  }

  // 2. Sync NTP if RTC looks unset (< 2024) so TLS cert expiry verification works
  if (time(nullptr) < kMinValidEpoch) {
    setProg(ST_NTP, 0, total, 0, 0, false, "Syncing clock (NTP)...");
    configTime(0, 0, "pool.ntp.org", "time.nist.gov");
    const uint32_t t0 = millis();
    while (!s_cancel && time(nullptr) < kMinValidEpoch && (uint32_t)(millis() - t0) < 5000) {
      vTaskDelay(pdMS_TO_TICKS(100));
    }
  }
  if (s_cancel) {
    setProg(ST_CANCELLED, 0, total, 0, 0, false, "Cancelled");
    goto cleanup;
  }

  {
    WiFiClientSecure client;
    if (time(nullptr) >= kMinValidEpoch) {
      client.setCACert(kIsrgRootX1Pem);
      tlsInsecure = false;
    } else {
      client.setInsecure();
      tlsInsecure = true;
    }
    HTTPClient http;

    if (!SD.exists("/maps")) SD.mkdir("/maps");

    const double lat = s_job.latE6 / 1e6;
    const double lon = s_job.lonE6 / 1e6;
    const double rKm = (double)radiusKm(s_job.radiusIdx);
    uint8_t zMin = 13, zMax = 15;
    zoomBounds(s_job.zoomIdx, &zMin, &zMax);

    uint32_t lastFetchMs = 0;
    bool anyFetched = false;
    int lastZ = -1, lastX = -1;

    for (int z = zMin; z <= zMax && !s_cancel; z++) {
      int x0, x1, y0, y1;
      bboxForZoom(lat, lon, rKm, z, &x0, &x1, &y0, &y1);
      for (int x = x0; x <= x1 && !s_cancel; x++) {
        for (int y = y0; y <= y1 && !s_cancel; y++) {
          char path[48];
          snprintf(path, sizeof path, "/maps/%d/%d/%d.png", z, x, y);
          if (SD.exists(path)) {
            done++;
            skipped++;
            char msg[48];
            snprintf(msg, sizeof msg, "z%d %u/%u (cached)", z, (unsigned)done, (unsigned)total);
            setProg(ST_DOWNLOADING, done, total, skipped, failed, tlsInsecure, msg);
            continue;
          }

          // Create parent dirs lazily
          if (z != lastZ) {
            char d[24];
            snprintf(d, sizeof d, "/maps/%d", z);
            if (!SD.exists(d)) SD.mkdir(d);
            lastZ = z;
            lastX = -1;
          }
          if (x != lastX) {
            char d[36];
            snprintf(d, sizeof d, "/maps/%d/%d", z, x);
            if (!SD.exists(d)) SD.mkdir(d);
            lastX = x;
          }

          // Polite OSM tile rate-limit delay (>= 250 ms between network fetches)
          if (anyFetched) {
            const uint32_t elapsed = (uint32_t)(millis() - lastFetchMs);
            if (elapsed < kTileDelayMs) {
              if (!sleepCancelable(kTileDelayMs - elapsed)) break;
            }
          }

          char msg[48];
          snprintf(msg, sizeof msg, "z%d %u/%u%s", z, (unsigned)(done + 1), (unsigned)total,
                   tlsInsecure ? " (no-NTP)" : "");
          setProg(ST_DOWNLOADING, done, total, skipped, failed, tlsInsecure, msg);

          int code = 0;
          const bool ok = fetchTileToSd(http, client, buf, kBufSize, z, x, y, &code);
          lastFetchMs = millis();
          anyFetched = true;

          done++;
          if (!ok) {
            failed++;
            if (code == 429) sleepCancelable(2000);
          }
          snprintf(msg, sizeof msg, "z%d %u/%u%s", z, (unsigned)done, (unsigned)total,
                   tlsInsecure ? " (no-NTP)" : "");
          setProg(ST_DOWNLOADING, done, total, skipped, failed, tlsInsecure, msg);
        }
      }
    }

    http.end();
  }

  if (s_cancel) {
    setProg(ST_CANCELLED, done, total, skipped, failed, tlsInsecure, "Cancelled");
  } else if (failed > 0 && failed == (done - skipped) && skipped == 0) {
    setProg(ST_ERROR, done, total, skipped, failed, tlsInsecure, "Download failed");
  } else if (failed > 0) {
    char msg[48];
    snprintf(msg, sizeof msg, "Done (%u failed)%s", (unsigned)failed,
             tlsInsecure ? " no-NTP" : "");
    setProg(ST_DONE, done, total, skipped, failed, tlsInsecure, msg);
  } else {
    setProg(ST_DONE, done, total, skipped, failed, tlsInsecure,
            tlsInsecure ? "Done (TLS unverified)" : "Done");
  }

cleanup:
  if (buf) free(buf);
  WiFi.disconnect(true);
  WiFi.mode(WIFI_OFF);
  if (s_radioPaused) {
    radio_driver.pauseForSpectrum(false);
    s_radioPaused = false;
  }
  s_needsCacheClear = true;
  s_running = false;
  s_task = nullptr;
  vTaskDelete(nullptr);
}

// ---------------------------------------------------------------- public API
bool active() { return s_running; }

Progress progress() {
  Progress p;
  portENTER_CRITICAL(&s_mux);
  p = s_prog;
  portEXIT_CRITICAL(&s_mux);
  return p;
}

bool start(const char* ssid, const char* pass) {
  if (s_running) return false;
  loadConfig();

  if (!ssid || !ssid[0]) {
    setStatus(ST_ERROR, "Enter Wi-Fi SSID");
    return false;
  }
  int32_t latE6 = 0, lonE6 = 0;
  if (!resolveCenter(&latE6, &lonE6)) {
    setStatus(ST_ERROR, "No GPS fix or map center");
    return false;
  }
  const int est = estimateTiles(latE6, lonE6, s_cfg.radiusIdx, s_cfg.zoomIdx);
  if (est <= 0) {
    setStatus(ST_ERROR, "No tiles in range");
    return false;
  }
  if (est > MAX_TILES) {
    setStatus(ST_ERROR, "Over 500 tile cap");
    return false;
  }

  // Save creds & prefs to internal SPIFFS ("wifi3")
  strncpy(s_cfg.ssid, ssid, sizeof s_cfg.ssid - 1);
  s_cfg.ssid[sizeof s_cfg.ssid - 1] = 0;
  strncpy(s_cfg.pass, pass ? pass : "", sizeof s_cfg.pass - 1);
  s_cfg.pass[sizeof s_cfg.pass - 1] = 0;
  saveConfig();

  // Pause DualMesh radio on the shared SPI bus before SD / Wi-Fi activity
  radio_driver.pauseForSpectrum(true);
  if (!radio_driver.parked()) {
    radio_driver.pauseForSpectrum(false);
    setStatus(ST_ERROR, "Radio failed to park");
    return false;
  }
  s_radioPaused = true;

  // Mount SD on UI thread so display->reinitSpi() stays on the UI thread
  if (!sdBegin()) {
    radio_driver.pauseForSpectrum(false);
    s_radioPaused = false;
    setStatus(ST_ERROR, "No SD card");
    return false;
  }

  memset(&s_job, 0, sizeof s_job);
  strncpy(s_job.ssid, s_cfg.ssid, sizeof s_job.ssid - 1);
  strncpy(s_job.pass, s_cfg.pass, sizeof s_job.pass - 1);
  s_job.latE6 = latE6;
  s_job.lonE6 = lonE6;
  s_job.radiusIdx = s_cfg.radiusIdx;
  s_job.zoomIdx = s_cfg.zoomIdx;
  s_job.total = (uint16_t)est;

  s_cancel = false;
  s_running = true;
  setProg(ST_WIFI, 0, (uint16_t)est, 0, 0, false, "Starting...");

  const BaseType_t ok = xTaskCreatePinnedToCore(
      workerTask, "mapdl", 16384, nullptr, 1, &s_task, 1);
  if (ok != pdPASS) {
    s_running = false;
    s_task = nullptr;
    radio_driver.pauseForSpectrum(false);
    s_radioPaused = false;
    setStatus(ST_ERROR, "Worker task failed");
    return false;
  }
  return true;
}

void cancel() {
  if (s_running) {
    s_cancel = true;
    setStatus(ST_CANCELLED, "Cancelling...");
  }
}

void waitStop(uint32_t timeoutMs) {
  const uint32_t t0 = millis();
  while (s_running && (uint32_t)(millis() - t0) < timeoutMs) {
    delay(10);
  }
}

void tick() {
  if (s_needsCacheClear && !s_running) {
    s_needsCacheClear = false;
    maps::clearTileCache();
  }
}

}  // namespace mapdl
}  // namespace sd
