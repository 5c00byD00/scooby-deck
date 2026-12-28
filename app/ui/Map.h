// Scooby Deck v3 — offline slippy-map tiles, mesh node plot, waypoints, orienteering.
// Copyright (C) 2026 Scooby Deck contributors. GPL-3.0-or-later.
#pragma once
#include <stdint.h>
#include <stddef.h>

namespace sd {
namespace maps {

static const int MAX_PINS = 80;
static const int MAX_WPT = 16;
static const int MAX_TRAIL = 96;

enum PinKind : uint8_t { PIN_ME = 0, PIN_CORE, PIN_TASTIC, PIN_WPT, PIN_CURSOR };

struct Pin {
  PinKind  kind;
  int32_t  latE6, lonE6;
  int16_t  rssi;
  int8_t   snr4;
  uint32_t lastMs;       // millis last heard; 0 = n/a
  uint32_t id;           // Meshtastic node number, or waypoint index
  uint8_t  mcKey[6];     // MeshCore pubkey prefix
  char     name[18];
};

struct Waypoint {
  char    name[16];
  int32_t latE6, lonE6;
};

struct Nav {
  bool     active;
  int32_t  latE6, lonE6;
  char     name[18];
  float    distM;
  uint16_t bearDeg;      // true bearing to target
  int16_t  steerDeg;     // relative: + = turn right; valid when GPS moving
  bool     steerValid;
};

void begin();
void collectPins();
int  pinCount();
const Pin& pinAt(int i);
int  selected();
void select(int i);
void selectNext(int delta);

uint8_t zoom();
void    setZoom(int z);
void    zoomBy(int d);
void    panPx(int dx, int dy);
void    recenter();
bool    follow();
void    setFollow(bool on);
int32_t centerLatE6();
int32_t centerLonE6();
bool    haveTiles();
const char* tileStatus();

bool loadTile(int z, int x, int y, uint16_t* rgb565_256);  // true if a tile was decoded
uint16_t* tilePixels(int z, int x, int y);                 // cached, nullptr if missing
void      clearTileCache();                                // drop cached tiles/misses and refresh SD status

void dropWaypointHere();          // at map cursor / centre
bool addWaypoint(const char* name, int32_t latE6, int32_t lonE6);
int  waypointCount();
const Waypoint& waypointAt(int i);
void saveWaypoints();

void navToSelected();
void navTo(int32_t latE6, int32_t lonE6, const char* name);
void navClear();
const Nav& nav();
void navTick();

bool trailOn();
void toggleTrail();
void trailTick();
int  trailCount();
void trailAt(int i, int32_t* latE6, int32_t* lonE6);

void cursorLatLon(int32_t* latE6, int32_t* lonE6);
void setCursorLatLon(int32_t latE6, int32_t lonE6);

float distM(int32_t lat1, int32_t lon1, int32_t lat2, int32_t lon2);
uint16_t bearDeg(int32_t lat1, int32_t lon1, int32_t lat2, int32_t lon2);
const char* cardinal(uint16_t deg);

// Web-mercator helpers (tile 256 px)
void   latLonToWorld(int32_t latE6, int32_t lonE6, uint8_t z, int32_t* wx, int32_t* wy);
void   worldToLatLon(int32_t wx, int32_t wy, uint8_t z, int32_t* latE6, int32_t* lonE6);

}  // namespace maps
}  // namespace sd
