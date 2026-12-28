// Scooby Deck v3 — offline maps: SD tiles (/maps/z/x/y.png|.bmp|.rgb), node pins,
// waypoints on SPIFFS, GPS trail, navigation maths. PNG: 8-bit RGB/RGBA, no interlace.
// Copyright (C) 2026 Scooby Deck contributors. GPL-3.0-or-later.
#include <Arduino.h>
#include <SD.h>
#include <math.h>
#include <string.h>
#include <stdlib.h>
#include <esp_heap_caps.h>
#include <MyMesh.h>
#include "Map.h"
#include "Gps.h"
#include "Ui.h"
#include "DualMeshMt.h"
#include "DualMeshStore.h"
#include "Gfx.h"

#if defined(ESP32)
#include <rom/miniz.h>
#endif

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

namespace sd {
namespace maps {

static const int TILE = 256;
static const int CACHE = 6;

struct CacheSlot {
  int z, x, y;
  uint32_t used;
  uint16_t* pix;   // TILE*TILE
  bool ok;
};

static CacheSlot s_cache[CACHE];
static Pin s_pins[MAX_PINS];
static int s_nPins = 0, s_sel = 0;
static Waypoint s_wpt[MAX_WPT];
static int s_nWpt = 0;
static uint8_t s_z = 14;
static int32_t s_clat = 0, s_clon = 0;
static bool s_follow = true;
static bool s_tiles = false;
static char s_tileSt[28] = "no SD";
static Nav s_nav {};
static bool s_trailOn = true;
static int32_t s_trLat[MAX_TRAIL], s_trLon[MAX_TRAIL];
static int s_nTrail = 0;
static int32_t s_curLat = 0, s_curLon = 0;
static uint32_t s_cacheTick = 1;

static void* psAlloc(size_t n) {
  void* p = heap_caps_malloc(n, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  if (!p) p = malloc(n);
  return p;
}

float distM(int32_t lat1, int32_t lon1, int32_t lat2, int32_t lon2) {
  const float r = 6371000.0f;
  const float p1 = lat1 * 1e-6f * 0.01745329252f;
  const float p2 = lat2 * 1e-6f * 0.01745329252f;
  const float dp = (lat2 - lat1) * 1e-6f * 0.01745329252f;
  const float dl = (lon2 - lon1) * 1e-6f * 0.01745329252f;
  const float a = sinf(dp * 0.5f) * sinf(dp * 0.5f) + cosf(p1) * cosf(p2) * sinf(dl * 0.5f) * sinf(dl * 0.5f);
  return 2.0f * r * atan2f(sqrtf(a), sqrtf(1.0f - a));
}
uint16_t bearDeg(int32_t lat1, int32_t lon1, int32_t lat2, int32_t lon2) {
  const float p1 = lat1 * 1e-6f * 0.01745329252f;
  const float p2 = lat2 * 1e-6f * 0.01745329252f;
  const float dl = (lon2 - lon1) * 1e-6f * 0.01745329252f;
  const float y = sinf(dl) * cosf(p2);
  const float x = cosf(p1) * sinf(p2) - sinf(p1) * cosf(p2) * cosf(dl);
  int d = (int)lroundf(atan2f(y, x) * 57.2957795f);
  d %= 360; if (d < 0) d += 360;
  return (uint16_t)d;
}
const char* cardinal(uint16_t d) {
  static const char* n[] = { "N","NE","E","SE","S","SW","W","NW" };
  return n[((d + 22) % 360) / 45];
}

void latLonToWorld(int32_t latE6, int32_t lonE6, uint8_t z, int32_t* wx, int32_t* wy) {
  const double lat = latE6 * 1e-6;
  const double lon = lonE6 * 1e-6;
  const double n = (double)(1 << z) * TILE;
  const double x = (lon + 180.0) / 360.0 * n;
  const double s = sin(lat * 0.017453292519943295);
  double y = (0.5 - log((1 + s) / (1 - s)) / (4 * M_PI)) * n;
  *wx = (int32_t)lround(x);
  *wy = (int32_t)lround(y);
}
void worldToLatLon(int32_t wx, int32_t wy, uint8_t z, int32_t* latE6, int32_t* lonE6) {
  const double n = (double)(1 << z) * TILE;
  const double lon = wx / n * 360.0 - 180.0;
  const double m = M_PI * (1.0 - 2.0 * wy / n);
  const double lat = 90.0 - 360.0 * atan(exp(-m)) / M_PI;
  *latE6 = (int32_t)lround(lat * 1e6);
  *lonE6 = (int32_t)lround(lon * 1e6);
}

// ---------------------------------------------------------------- tiles
static bool readAll(File& f, uint8_t* buf, size_t n) {
  size_t got = 0;
  while (got < n) {
    const int r = f.read(buf + got, n - got);
    if (r <= 0) return false;
    got += (size_t)r;
  }
  return true;
}

static bool loadRgb(File& f, uint16_t* out) {
  return readAll(f, (uint8_t*)out, TILE * TILE * 2);
}

static bool loadBmp(File& f, uint16_t* out) {
  uint8_t hdr[54];
  if (!readAll(f, hdr, 54)) return false;
  if (hdr[0] != 'B' || hdr[1] != 'M') return false;
  const uint32_t off = hdr[10] | (hdr[11] << 8) | (hdr[12] << 16) | (hdr[13] << 24);
  const int32_t w = (int32_t)(hdr[18] | (hdr[19] << 8) | (hdr[20] << 16) | (hdr[21] << 24));
  const int32_t h = (int32_t)(hdr[22] | (hdr[23] << 8) | (hdr[24] << 16) | (hdr[25] << 24));
  const uint16_t bpp = (uint16_t)(hdr[28] | (hdr[29] << 8));
  if (w != TILE || (h != TILE && h != -TILE)) return false;
  if (bpp != 16 && bpp != 24 && bpp != 32) return false;
  const int absH = h < 0 ? -h : h;
  const bool topDown = h < 0;
  const int rowBytes = ((w * bpp + 31) / 32) * 4;
  uint8_t* row = (uint8_t*)psAlloc((size_t)rowBytes);
  if (!row) return false;
  if (!f.seek(off)) { free(row); return false; }
  bool ok = true;
  for (int y = 0; y < absH && ok; y++) {
    ok = readAll(f, row, (size_t)rowBytes);
    const int dy = topDown ? y : (absH - 1 - y);
    for (int x = 0; x < w; x++) {
      uint8_t r, g, b;
      if (bpp == 16) {
        const uint16_t v = (uint16_t)(row[x * 2] | (row[x * 2 + 1] << 8));
        // Helper script writes RGB565; stock 16-bit BMP is often RGB555.
        r = (uint8_t)(((v >> 11) & 31) * 255 / 31);
        g = (uint8_t)(((v >> 5) & 63) * 255 / 63);
        b = (uint8_t)((v & 31) * 255 / 31);
        out[dy * TILE + x] = gfx::rgb565(r, g, b);
        continue;
      }
      const int p = x * (bpp / 8);
      b = row[p]; g = row[p + 1]; r = row[p + 2];
      out[dy * TILE + x] = gfx::rgb565(r, g, b);
    }
  }
  free(row);
  return ok;
}

#if defined(ESP32)
static uint32_t be32(const uint8_t* p) {
  return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | p[3];
}
static uint8_t paeth(int a, int b, int c) {
  const int p = a + b - c;
  const int pa = abs(p - a), pb = abs(p - b), pc = abs(p - c);
  if (pa <= pb && pa <= pc) return (uint8_t)a;
  if (pb <= pc) return (uint8_t)b;
  return (uint8_t)c;
}
static bool loadPng(File& f, uint16_t* out) {
  const size_t sz = f.size();
  if (sz < 64 || sz > 400000) return false;
  uint8_t* file = (uint8_t*)psAlloc(sz);
  if (!file) return false;
  f.seek(0);
  if (!readAll(f, file, sz)) { free(file); return false; }
  static const uint8_t sig[8] = { 137,80,78,71,13,10,26,10 };
  if (memcmp(file, sig, 8)) { free(file); return false; }
  int w = 0, h = 0, depth = 0, ctype = 0, inter = 0;
  uint8_t* idat = (uint8_t*)psAlloc(sz);
  uint8_t pal[256 * 3];
  int palN = 0;
  size_t idatN = 0;
  if (!idat) { free(file); return false; }
  memset(pal, 0, sizeof pal);
  size_t off = 8;
  bool ok = true;
  while (off + 12 <= sz) {
    const uint32_t len = be32(file + off);
    if (off + 12 + len > sz) { ok = false; break; }
    const char* typ = (const char*)(file + off + 4);
    const uint8_t* dat = file + off + 8;
    if (!memcmp(typ, "IHDR", 4) && len >= 13) {
      w = (int)be32(dat); h = (int)be32(dat + 4);
      depth = dat[8]; ctype = dat[9]; inter = dat[12];
    } else if (!memcmp(typ, "PLTE", 4) && len >= 3 && len <= 256 * 3) {
      memcpy(pal, dat, len);
      palN = (int)(len / 3);
    } else if (!memcmp(typ, "IDAT", 4)) {
      memcpy(idat + idatN, dat, len);
      idatN += len;
    } else if (!memcmp(typ, "IEND", 4)) break;
    off += 12 + len;
  }
  const int bpp = ctype == 2 ? 3 : ctype == 6 ? 4 : (ctype == 3 || ctype == 0) ? 1 : 0;
  if (!ok || w != TILE || h != TILE || depth != 8 || !bpp || inter || idatN < 8 || (ctype == 3 && palN < 1)) {
    free(idat); free(file); return false;
  }
  const size_t rawN = (size_t)h * (1 + w * bpp);
  uint8_t* raw = (uint8_t*)psAlloc(rawN);
  if (!raw) { free(idat); free(file); return false; }
  // zlib wrapper: skip 2-byte header, drop 4-byte Adler
  const size_t wrote = tinfl_decompress_mem_to_mem(raw, rawN, idat, idatN,
      TINFL_FLAG_PARSE_ZLIB_HEADER | TINFL_FLAG_USING_NON_WRAPPING_OUTPUT_BUF);
  ok = wrote == rawN;
  if (ok) {
    uint8_t* prev = (uint8_t*)psAlloc((size_t)w * bpp);
    uint8_t* cur = (uint8_t*)psAlloc((size_t)w * bpp);
    if (!prev || !cur) ok = false;
    else {
      memset(prev, 0, (size_t)w * bpp);
      size_t rp = 0;
      for (int y = 0; y < h && ok; y++) {
        const uint8_t filter = raw[rp++];
        memcpy(cur, raw + rp, (size_t)w * bpp);
        rp += (size_t)w * bpp;
        for (int i = 0; i < w * bpp; i++) {
          const int a = i >= bpp ? cur[i - bpp] : 0;
          const int b = prev[i];
          const int c = i >= bpp ? prev[i - bpp] : 0;
          uint8_t v = cur[i];
          if (filter == 1) v = (uint8_t)(v + a);
          else if (filter == 2) v = (uint8_t)(v + b);
          else if (filter == 3) v = (uint8_t)(v + ((a + b) >> 1));
          else if (filter == 4) v = (uint8_t)(v + paeth(a, b, c));
          else if (filter != 0) ok = false;
          cur[i] = v;
        }
        for (int x = 0; x < w; x++) {
          uint8_t r, g, b;
          if (ctype == 3) {
            const uint8_t idx = cur[x];
            r = pal[idx * 3]; g = pal[idx * 3 + 1]; b = pal[idx * 3 + 2];
          } else if (ctype == 0) {
            r = g = b = cur[x];
          } else {
            const uint8_t* px = cur + x * bpp;
            r = px[0]; g = px[1]; b = px[2];
          }
          out[y * TILE + x] = gfx::rgb565(r, g, b);
        }
        memcpy(prev, cur, (size_t)w * bpp);
      }
    }
    free(prev); free(cur);
  }
  free(raw); free(idat); free(file);
  return ok;
}
#else
static bool loadPng(File&, uint16_t*) { return false; }
#endif

bool loadTile(int z, int x, int y, uint16_t* rgb565_256) {
  if (!sdBegin()) { snprintf(s_tileSt, sizeof s_tileSt, "no SD"); s_tiles = false; return false; }
  char path[48];
  File f;
  snprintf(path, sizeof path, "/maps/%d/%d/%d.rgb", z, x, y);
  f = SD.open(path, FILE_READ);
  if (f) { const bool ok = loadRgb(f, rgb565_256); f.close(); if (ok) { s_tiles = true; snprintf(s_tileSt, sizeof s_tileSt, "RGB z%d", z); return true; } }
  snprintf(path, sizeof path, "/maps/%d/%d/%d.bmp", z, x, y);
  f = SD.open(path, FILE_READ);
  if (f) { const bool ok = loadBmp(f, rgb565_256); f.close(); if (ok) { s_tiles = true; snprintf(s_tileSt, sizeof s_tileSt, "BMP z%d", z); return true; } }
  snprintf(path, sizeof path, "/maps/%d/%d/%d.png", z, x, y);
  f = SD.open(path, FILE_READ);
  if (f) { const bool ok = loadPng(f, rgb565_256); f.close(); if (ok) { s_tiles = true; snprintf(s_tileSt, sizeof s_tileSt, "PNG z%d", z); return true; } }
  snprintf(s_tileSt, sizeof s_tileSt, "no tile z%d", z);
  return false;
}

static uint16_t* cacheGet(int z, int x, int y) {
  int freeI = -1, oldI = 0;
  uint32_t oldU = 0xFFFFFFFFu;
  for (int i = 0; i < CACHE; i++) {
    if (s_cache[i].ok && s_cache[i].z == z && s_cache[i].x == x && s_cache[i].y == y) {
      s_cache[i].used = s_cacheTick++;
      return s_cache[i].pix;
    }
    if (!s_cache[i].pix) freeI = i;
    if (s_cache[i].used < oldU) { oldU = s_cache[i].used; oldI = i; }
  }
  const int i = freeI >= 0 ? freeI : oldI;
  if (!s_cache[i].pix) {
    s_cache[i].pix = (uint16_t*)psAlloc(TILE * TILE * 2);
    if (!s_cache[i].pix) return nullptr;
  }
  s_cache[i].ok = loadTile(z, x, y, s_cache[i].pix);
  s_cache[i].z = z; s_cache[i].x = x; s_cache[i].y = y;
  s_cache[i].used = s_cacheTick++;
  return s_cache[i].ok ? s_cache[i].pix : nullptr;
}

// used by the page renderer
uint16_t* tilePixels(int z, int x, int y) { return cacheGet(z, x, y); }

void clearTileCache() {
  for (int i = 0; i < CACHE; i++) {
    s_cache[i].ok = false;
    s_cache[i].z = 0;
    s_cache[i].x = 0;
    s_cache[i].y = 0;
    s_cache[i].used = 0;
  }
  s_cacheTick = 1;
  s_tiles = false;
  if (sdBegin()) {
    snprintf(s_tileSt, sizeof s_tileSt, SD.exists("/maps") ? "SD /maps" : "no /maps");
  } else {
    snprintf(s_tileSt, sizeof s_tileSt, "no SD");
  }
}

// ---------------------------------------------------------------- pins / waypoints
static void addPin(PinKind k, int32_t lat, int32_t lon, const char* name, int16_t rssi, int8_t snr4, uint32_t last, uint32_t id) {
  if (s_nPins >= MAX_PINS) return;
  if (!lat && !lon) return;
  Pin& p = s_pins[s_nPins++];
  memset(&p, 0, sizeof p);
  p.kind = k; p.latE6 = lat; p.lonE6 = lon; p.rssi = rssi; p.snr4 = snr4; p.lastMs = last; p.id = id;
  strncpy(p.name, name ? name : "?", sizeof p.name - 1);
}

void collectPins() {
  s_nPins = 0;
  const gps::Status g = gps::status();
  if (g.valid) addPin(PIN_ME, g.latE6, g.lonE6, "ME", 0, 0, millis(), 0);
  ContactsIterator it = the_mesh.startContactsIterator();
  ContactInfo c;
  while (it.hasNext(&the_mesh, c) && s_nPins < MAX_PINS) {
    if (!c.gps_lat && !c.gps_lon) continue;
    addPin(PIN_CORE, c.gps_lat, c.gps_lon, c.name, 0, 0, c.lastmod, 0);
    memcpy(s_pins[s_nPins - 1].mcKey, c.id.pub_key, 6);
  }
  DualMesh::Mt::Node nd;
  for (uint8_t i = 0; i < DualMesh::Mt::nodeCount() && s_nPins < MAX_PINS; i++) {
    if (!DualMesh::Mt::nodeAt(i, nd) || !nd.hasPos) continue;
    char nm[18];
    DualMesh::Mt::nodeName(nd.num, nm, sizeof nm);
    addPin(PIN_TASTIC, nd.latI / 10, nd.lonI / 10, nm, nd.rssi, nd.snr4, nd.lastMs, nd.num);
  }
  for (int i = 0; i < s_nWpt && s_nPins < MAX_PINS; i++)
    addPin(PIN_WPT, s_wpt[i].latE6, s_wpt[i].lonE6, s_wpt[i].name, 0, 0, 0, (uint32_t)i);
  if (s_sel >= s_nPins) s_sel = s_nPins ? s_nPins - 1 : 0;
}

int pinCount() { return s_nPins; }
const Pin& pinAt(int i) { return s_pins[i < 0 ? 0 : i >= s_nPins ? s_nPins - 1 : i]; }
int selected() { return s_sel; }
void select(int i) { if (s_nPins) { if (i < 0) i = 0; if (i >= s_nPins) i = s_nPins - 1; s_sel = i; } }
void selectNext(int delta) {
  if (!s_nPins) return;
  s_sel = (s_sel + delta) % s_nPins;
  if (s_sel < 0) s_sel += s_nPins;
}

uint8_t zoom() { return s_z; }
void setZoom(int z) { if (z < 3) z = 3; if (z > 17) z = 17; s_z = (uint8_t)z; }
void zoomBy(int d) { setZoom((int)s_z + d); }
int32_t centerLatE6() { return s_clat; }
int32_t centerLonE6() { return s_clon; }
bool follow() { return s_follow; }
void setFollow(bool on) { s_follow = on; }
bool haveTiles() { return s_tiles; }
const char* tileStatus() { return s_tileSt; }

void recenter() {
  const gps::Status g = gps::status();
  if (g.valid) { s_clat = g.latE6; s_clon = g.lonE6; s_follow = true; }
  else if (s_nPins) { s_clat = s_pins[0].latE6; s_clon = s_pins[0].lonE6; }
  s_curLat = s_clat; s_curLon = s_clon;
}

void panPx(int dx, int dy) {
  int32_t wx, wy;
  latLonToWorld(s_clat, s_clon, s_z, &wx, &wy);
  wx -= dx; wy -= dy;
  worldToLatLon(wx, wy, s_z, &s_clat, &s_clon);
  s_follow = false;
  s_curLat = s_clat; s_curLon = s_clon;
}

void cursorLatLon(int32_t* lat, int32_t* lon) { *lat = s_curLat; *lon = s_curLon; }
void setCursorLatLon(int32_t lat, int32_t lon) { s_curLat = lat; s_curLon = lon; }

void saveWaypoints() {
  DualMesh::Store::put("wpt3", s_wpt, (size_t)s_nWpt * sizeof(Waypoint));
  if (sdBegin()) {
    SD.mkdir("/maps");
    File f = SD.open("/maps/waypoints.txt", FILE_WRITE);
    if (f) {
      for (int i = 0; i < s_nWpt; i++)
        f.printf("%s,%.6f,%.6f\n", s_wpt[i].name, s_wpt[i].latE6 / 1e6, s_wpt[i].lonE6 / 1e6);
      f.close();
    }
  }
}

void begin() {
  memset(s_wpt, 0, sizeof s_wpt);
  const long n = DualMesh::Store::get("wpt3", s_wpt, sizeof s_wpt);
  s_nWpt = n > 0 ? (int)(n / (long)sizeof(Waypoint)) : 0;
  if (s_nWpt > MAX_WPT) s_nWpt = MAX_WPT;
  recenter();
}

bool addWaypoint(const char* name, int32_t lat, int32_t lon) {
  if (s_nWpt >= MAX_WPT) return false;
  Waypoint& w = s_wpt[s_nWpt++];
  memset(&w, 0, sizeof w);
  strncpy(w.name, name && name[0] ? name : "WPT", sizeof w.name - 1);
  w.latE6 = lat; w.lonE6 = lon;
  saveWaypoints();
  return true;
}
int waypointCount() { return s_nWpt; }
const Waypoint& waypointAt(int i) { return s_wpt[i]; }

void dropWaypointHere() {
  char nm[16];
  snprintf(nm, sizeof nm, "WPT%d", s_nWpt + 1);
  if (addWaypoint(nm, s_curLat, s_curLon)) toast("Waypoint saved");
  else toast("Waypoint list full");
}

void navTo(int32_t lat, int32_t lon, const char* name) {
  s_nav.active = true;
  s_nav.latE6 = lat; s_nav.lonE6 = lon;
  strncpy(s_nav.name, name ? name : "TGT", sizeof s_nav.name - 1);
  navTick();
}
void navToSelected() {
  if (!s_nPins) { toast("No pin selected"); return; }
  const Pin& p = s_pins[s_sel];
  navTo(p.latE6, p.lonE6, p.name);
  toast("Navigating");
}
void navClear() { s_nav.active = false; }
const Nav& nav() { return s_nav; }

void navTick() {
  if (!s_nav.active) return;
  const gps::Status g = gps::status();
  if (!g.valid) { s_nav.distM = 0; s_nav.steerValid = false; return; }
  s_nav.distM = distM(g.latE6, g.lonE6, s_nav.latE6, s_nav.lonE6);
  s_nav.bearDeg = bearDeg(g.latE6, g.lonE6, s_nav.latE6, s_nav.lonE6);
  if (g.moving) {
    int rel = (int)s_nav.bearDeg - (int)g.cogDeg;
    while (rel > 180) rel -= 360;
    while (rel < -180) rel += 360;
    s_nav.steerDeg = (int16_t)rel;
    s_nav.steerValid = true;
  } else s_nav.steerValid = false;
}

bool trailOn() { return s_trailOn; }
void toggleTrail() { s_trailOn = !s_trailOn; }
int trailCount() { return s_nTrail; }
void trailAt(int i, int32_t* lat, int32_t* lon) {
  if (i < 0 || i >= s_nTrail) { *lat = *lon = 0; return; }
  *lat = s_trLat[i]; *lon = s_trLon[i];
}
void trailTick() {
  if (!s_trailOn) return;
  const gps::Status g = gps::status();
  if (!g.valid) return;
  if (s_nTrail) {
    const float d = distM(s_trLat[s_nTrail - 1], s_trLon[s_nTrail - 1], g.latE6, g.lonE6);
    if (d < 8.0f) return;
  }
  if (s_nTrail < MAX_TRAIL) {
    s_trLat[s_nTrail] = g.latE6; s_trLon[s_nTrail] = g.lonE6; s_nTrail++;
  } else {
    memmove(s_trLat, s_trLat + 1, (MAX_TRAIL - 1) * sizeof(int32_t));
    memmove(s_trLon, s_trLon + 1, (MAX_TRAIL - 1) * sizeof(int32_t));
    s_trLat[MAX_TRAIL - 1] = g.latE6; s_trLon[MAX_TRAIL - 1] = g.lonE6;
  }
}

}  // namespace maps
}  // namespace sd
