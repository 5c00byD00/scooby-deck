// Scooby Deck v3 — terminal UI (LVGL 9.3), shared declarations.
// Copyright (C) 2026 Scooby Deck contributors. GPL-3.0-or-later.
#pragma once
#include <lvgl.h>
#include <stdint.h>
#include <stddef.h>

namespace sd {

// ---------------------------------------------------------------- theme
// A theme. Only these presets exist (no mix-and-match, so no green-on-green by accident).
struct Palette {
  uint32_t bg;                // screen / box background
  uint32_t ink;               // text
  uint32_t dim;               // secondary text, hints, outgoing messages
  uint32_t line;              // borders, header rule, scrollbar, text cursor
  uint32_t focusBg, focusFg;  // the trackball selection (FOCUS_KEY)
  uint32_t pressBg, pressFg;  // a button while pressed (touch flash)
  uint32_t warn;              // prompts like LOCKED, notes
  uint32_t ok, err;           // delivery OK / failed
  const char* name;
};
const Palette& pal();
uint8_t schemeCount();
const char* schemeName(uint8_t i);
void    themeResetDefault();   // back to CLASSIC CYBER (boot screen: BACKSPACE or hold the trackball)
extern const lv_font_t* const FONT_S;   // unscii 8  (status dump)
extern const lv_font_t* const FONT_M;   // unscii-16, 8x16 (everything else)
extern const lv_font_t* const FONT_L;   // unscii-16 doubled, 16x32: digits only (charging screen)

// ---------------------------------------------------------------- UI preferences (/dm_ui3.bin)
struct UiPrefs {
  uint8_t  version;
  uint8_t  brightness;   // 10..100 %
  uint16_t sleep_s;      // 0 = never
  uint8_t  kb_bl;        // 0..255
  uint8_t  lock_on;      // lock screen on wake
  uint8_t  names_done;   // first-boot name setup finished
  uint8_t  scheme;       // theme: 0 CLASSIC CYBER, 1 NIGHT MODE, 2 WIN98, 3 HIGH CONTRAST
  uint8_t  mc_preset;    // last MeshCore NA preset picked (0xFF custom)
  uint8_t  clock24;      // v2: 1 = 24 h clock, 0 = 12 h
  int8_t   tz_q;         // v2: UTC offset in quarter hours (-20 = UTC-5)
  uint8_t  pad;
  uint16_t batt_full_mv; // v2: battery reading at full charge (0 = not calibrated)
  uint8_t  reserved[2];
};
static_assert(sizeof(UiPrefs) == 16, "UiPrefs layout");
UiPrefs& prefs();
void     loadPrefs();
void     savePrefs();

// ---------------------------------------------------------------- hardware hooks (UITask.cpp)
void     halSetBrightness(uint8_t pct);
void     halSetKbBacklight(uint8_t v);
void     halSleepNow(bool lock);       // screen + keyboard light off now
uint16_t battMv();                     // as read (5 s cache)
uint8_t  battPct();                    // calibrated when SETUP > BATTERY was reset at full charge
bool     battCalibrate(uint16_t* mvOut);   // store the current reading as 100 %; false if not near full
void     halChargingMode(bool on);     // charging screen: 30 % backlight, no screen sleep
bool     sdBegin();                    // SD card mounted (lazily)
bool     halScreenOff();               // panel asleep
void     halWakeScreen();              // wake the panel (as a key would); the lock overlay stays
void     halAlertFlash();              // blink the screen + keyboard light (keyboard only when dark)
// SETUP > SELF TEST
struct HwInfo {
  bool     displayOk, touchOk, keyboardOk;  // begin() results
  uint32_t flushes;                         // LVGL -> panel transfers since boot
  uint32_t keys, balls, clicks, touches;    // input events since boot
};
HwInfo   halInfo();
bool     halI2cProbe(uint8_t addr);

// ---------------------------------------------------------------- pages
enum Page : uint8_t {
  P_NONE = 0, P_BOOT, P_NAMES_FIRST, P_HOME,
  P_CORE, P_CORE_DMS, P_CORE_EDIT, P_CORE_CHAT, P_CORE_HEARD,
  P_TASTIC, P_MT_DMS, P_MT_EDIT, P_MT_CHAT, P_MT_HEARD,
  P_SETUP, P_SET_NAME, P_SET_MT, P_SET_MC, P_SET_DISPLAY,
  P_SET_BATTERY, P_CHARGING, P_SET_TIME, P_SET_ALERTS,
  P_SET_GPS, P_LINK, P_SELFTEST,
  P_SPECTRUM, P_MAP, P_COMPASS, P_MAP_DL,
  P_COUNT
};
struct Ctx {
  int16_t  chan = -1;         // channel slot of a chat, -1 = DM
  uint8_t  mcPeer[32] = {0};  // MeshCore DM peer (public key)
  uint32_t mtPeer = 0;        // Meshtastic DM peer (node number)
};
extern Ctx ctx;

void        begin();
void        tick(uint32_t now);        // main loop
void        go(Page p);                // switch page on the next tick (never inside an event)
void        back();
Page        page();
lv_group_t* group();
bool        typing();                  // a text field has the focus
bool        handleKey(uint32_t key);   // hotkeys when not typing; true = eaten
bool        handleBall(int16_t dx, int16_t dy, bool click);  // map / spectrum consume 2-axis ball
void        toast(const char* text, uint32_t ms = 1600, bool top = false);   // top: under the header
void        noteActivity();
bool        keyNav();                  // last input was the trackball (highlight on)
void        setKeyNav(bool on);        // touch: false
bool        showFocus();               // highlight the focused object; false if it already was

// lock screen
bool        locked();
void        lockEngage();              // show the lock overlay now
void        lockHold(uint32_t held_ms);// trackball held this long (0 = released)

// ---------------------------------------------------------------- widgets (Term.cpp)
lv_obj_t* frame(const char* title, bool backArrow);    // clean screen + header; returns the body
lv_obj_t* body();                                       // body of the current frame
lv_obj_t* headerRight();                                // clock / battery label
void      setTitle(const char* title);                  // replace the header title (keeps the < arrow)
void      setHeaderText(const char* text);              // replace the whole header title text
lv_obj_t* box(lv_obj_t* parent, int x, int y, int w, int h);
lv_obj_t* label(lv_obj_t* parent, const char* text, const lv_font_t* f = nullptr, uint32_t color = 0xFFFFFFFF);
lv_obj_t* button(lv_obj_t* parent, const char* text, int x, int y, int w, int h, lv_event_cb_t cb, void* ud = nullptr);
lv_obj_t* list(lv_obj_t* parent, int x, int y, int w, int h);   // scrolling column
lv_obj_t* row(lv_obj_t* list, const char* left, const char* right, lv_event_cb_t cb, void* ud = nullptr, bool hot = false);
lv_obj_t* section(lv_obj_t* list, const char* title);
void      rowSet(lv_obj_t* row, const char* right);           // live-update a row's right-hand value
lv_obj_t* textField(lv_obj_t* parent, int x, int y, int w, const char* text, size_t maxLen);
void      styleFocus(lv_obj_t* o);
void      popupClose();
lv_obj_t* popup(const char* title, int h);                      // modal card on the top layer
lv_obj_t* popupButton(lv_obj_t* card, int slot, int slots, const char* text, lv_event_cb_t cb, void* ud = nullptr);
bool      popupOpen();
bool      symPickerOpen();                                     // #2: Alt+C symbol picker
void      symPickerClose();
void      confirm(const char* question, const char* yes, void (*onYes)(void*), void* ud = nullptr);
void      ageText(uint32_t secs, char* out, size_t cap);

// page builders (Pages*.cpp)
void buildBoot(lv_obj_t* b);      void refreshBoot(uint32_t now);
void buildNamesFirst(lv_obj_t* b);
void buildHome(lv_obj_t* b);      void refreshHome(uint32_t now);
void buildCore(lv_obj_t* b);      void buildCoreDms(lv_obj_t* b);  void buildCoreEdit(lv_obj_t* b);
void buildCoreChat(lv_obj_t* b);  void buildCoreHeard(lv_obj_t* b);
void buildTastic(lv_obj_t* b);    void buildMtDms(lv_obj_t* b);    void buildMtEdit(lv_obj_t* b);
void buildMtChat(lv_obj_t* b);    void buildMtHeard(lv_obj_t* b);
uint32_t meshSignature(Page p);   // changes when the page's data changed
void buildSetup(lv_obj_t* b);     void buildSetName(lv_obj_t* b);  void buildSetMt(lv_obj_t* b);
void buildSetMc(lv_obj_t* b);     void buildSetDisplay(lv_obj_t* b);
void buildSetBattery(lv_obj_t* b); void buildCharging(lv_obj_t* b); void refreshCharging(uint32_t now);
void buildSetTime(lv_obj_t* b);
void buildSetAlerts(lv_obj_t* b);
void buildSetGps(lv_obj_t* b);    void refreshGps(uint32_t now);
void buildLink(lv_obj_t* b);      void refreshLink(uint32_t now);
void buildSelfTest(lv_obj_t* b);  void refreshSelfTest(uint32_t now);
void buildSpectrum(lv_obj_t* b);  void refreshSpectrum(uint32_t now);
void spectrumLeave();
bool spectrumKey(uint32_t key);
bool spectrumBall(int16_t dx, int16_t dy, bool click);
void buildMap(lv_obj_t* b);       void refreshMap(uint32_t now);
void buildCompass(lv_obj_t* b);
void buildMapDl(lv_obj_t* b);     void refreshMapDl(uint32_t now);
void mapDlLeave();
void mapLeave();
bool mapKey(uint32_t key);
bool mapBall(int16_t dx, int16_t dy, bool click);

// MeshCore advert: popup asking FLOOD or LOCAL (zero hop), then sends it (PagesMesh.cpp)
void advertPopup();
bool mcAdvert(bool flood);

// names (PagesSetup.cpp)
void defaultNames(char* longOut, size_t lcap, char* shortOut, size_t scap);
void applyNames(const char* longName, const char* shortName);
bool namesSetupNeeded();

}  // namespace sd
