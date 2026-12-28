# Offline maps on the T-Deck Plus

Scooby Deck reads slippy-map tiles from the microSD card. With no card, or with
no tiles for the current view, the MAP page draws a north-up coordinate radar
so the screen is usable immediately.

## SD card layout

```
/maps/{z}/{x}/{y}.png     OSM 256x256 PNG (RGB, RGBA, palette, or gray)
/maps/{z}/{x}/{y}.rgb     raw 256x256 RGB565 little-endian (fastest on the deck)
/maps/{z}/{x}/{y}.bmp     256x256 BMP, 16-bit RGB565 or 24/32-bit
/maps/waypoints.txt       optional: name,lat,lon  (the deck also stores waypoints in flash)
```

`z` is zoom 3–17, `x`/`y` are standard OSM tile numbers. Example for New York
at zoom 14: `/maps/14/4823/6160.png`.

The firmware tries `.rgb`, then `.bmp`, then `.png` for each tile.

## Download tiles on the deck (Wi-Fi)

From the **MAP** screen, press **D** to open **MAP  WI-FI DL**:

1. Enter your Wi-Fi **SSID** and **PASS** (masked; saved on internal SPIFFS only, never on the SD card; use **[ FORGET ]** to wipe saved credentials).
2. Pick **CENTER** (**GPS** fix or current **MAP** center), **RADIUS** (1 / 2 / 4 / 8 km), and **ZOOM** range (12-14, 13-15, or 14-16). A live tile count estimate is shown (capped at 500 tiles per run per OSM tile usage policy).
3. Press **[ DOWNLOAD ]**. Mesh receive pauses while downloading so the shared SPI bus stays clean, Wi-Fi connects on demand, NTP syncs the clock if needed for HTTPS certificate verification (ISRG Root X1), and tiles are written atomically to `/maps/{z}/{x}/{y}.png` (skipping tiles already on SD).
4. When finished, cancelled, or when leaving the page, Wi-Fi shuts completely off, the tile cache refreshes immediately, and mesh receive resumes.

## Download tiles (from a computer)

From the repo root, with network access:

```sh
python3 scripts/fetch_map_tiles.py --lat 40.7128 --lon -74.0060 --radius-km 4 --zoom 13-15
```

That writes a `maps/` folder. Copy `maps/` to the root of the microSD card
(so the deck sees `/maps/14/...`).

`--format rgb` writes only the raw RGB565 tiles (smallest decode cost).
`--format png` keeps the original OSM PNGs.

The script uses OpenStreetMap tiles. Keep the radius small, leave the default
pause between requests, and follow the OSM tile usage policy. For a large
region, generate tiles with a local renderer and drop them into the same
`/maps/{z}/{x}/{y}` tree.

## On the deck

SETUP > MAP, or hotkey **M** (when not typing).

| Control | Action |
|---|---|
| Trackball roll | Pan |
| Trackball click | Select nearest pin, or set the map cursor |
| `+` / `-` | Zoom |
| `R` | Recenter on GPS |
| `[` / `]` | Previous / next pin |
| `I` | Inspect selected pin |
| `G` | Navigate to selected pin |
| `W` | Save a waypoint at the cursor |
| `N` | Orienteering compass |
| `K` | Breadcrumb trail on/off |
| `X` | Clear navigation |
| `D` | Download tiles over Wi-Fi |
| `B` / hold ball | Back |

Pins: **ME** (your GPS), **CORE** MeshCore contacts that advertised a location,
**TASTIC** Meshtastic nodes with a position, **WPT** saved waypoints.

The T-Deck Plus has no magnetometer. While you are moving, heading is GPS
course-over-ground and the compass shows a steer-to pointer. When you are
stationary the compass is north-up and shows true bearing only.

## Spectrum

SETUP > SPECTRUM, or hotkey **F**. Mesh receive pauses while the SX1262
sweeps and is restored when you leave the page.

| Control | Action |
|---|---|
| `U` | Full US915 span (902–928 MHz) |
| `C` | Narrow window on the MeshCore frequency |
| `T` | Narrow window on the Meshtastic frequency |
| `Z` / click | Cycle span |
| `P` | Peak-hold overlay |
| Trackball / `,` `.` | Move the cursor |
| Touch | Place the cursor |
