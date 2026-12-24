#!/usr/bin/env python3
"""Download OSM slippy-map tiles for Scooby Deck and write the SD layout.

The T-Deck firmware reads:
  /maps/{z}/{x}/{y}.png     standard OSM PNG (8-bit RGB/RGBA)
  /maps/{z}/{x}/{y}.rgb     raw 256x256 RGB565 little-endian (fastest)
  /maps/{z}/{x}/{y}.bmp     256x256 16/24/32-bit BMP

Examples:
  python3 scripts/fetch_map_tiles.py --lat 40.7128 --lon -74.0060 --radius-km 4 --zoom 13-15
  python3 scripts/fetch_map_tiles.py --lat 51.05 --lon 3.72 --radius-km 3 --zoom 14 --format rgb

Copy the generated maps/ folder to the root of the microSD card.
Respect the OSM tile usage policy: this script sends a descriptive User-Agent
and sleeps between requests. For large areas, use a local tile source.
"""
from __future__ import annotations

import argparse
import math
import os
import struct
import sys
import time
import urllib.request
import zlib

UA = "ScoobyDeck-offline-maps/3.0 (T-Deck Plus; personal offline use)"
TILE = 256


def latlon_to_tile(lat: float, lon: float, z: int) -> tuple[int, int]:
    n = 1 << z
    x = int((lon + 180.0) / 360.0 * n)
    lat_r = math.radians(lat)
    y = int((1.0 - math.log(math.tan(lat_r) + 1.0 / math.cos(lat_r)) / math.pi) / 2.0 * n)
    x = max(0, min(n - 1, x))
    y = max(0, min(n - 1, y))
    return x, y


def bbox_tiles(lat: float, lon: float, radius_km: float, z: int) -> list[tuple[int, int, int]]:
    dlat = radius_km / 111.0
    dlon = radius_km / (111.0 * max(0.2, math.cos(math.radians(lat))))
    x0, y1 = latlon_to_tile(lat - dlat, lon - dlon, z)
    x1, y0 = latlon_to_tile(lat + dlat, lon + dlon, z)
    if x0 > x1:
        x0, x1 = x1, x0
    if y0 > y1:
        y0, y1 = y1, y0
    out = []
    for x in range(x0, x1 + 1):
        for y in range(y0, y1 + 1):
            out.append((z, x, y))
    return out


def fetch_png(z: int, x: int, y: int) -> bytes:
    url = f"https://tile.openstreetmap.org/{z}/{x}/{y}.png"
    req = urllib.request.Request(url, headers={"User-Agent": UA})
    with urllib.request.urlopen(req, timeout=30) as r:
        return r.read()


def png_to_rgb565(png: bytes) -> bytes:
    if png[:8] != b"\x89PNG\r\n\x1a\n":
        raise ValueError("not a PNG")
    off = 8
    w = h = depth = ctype = inter = None
    pal = b""
    idat = bytearray()
    while off + 8 <= len(png):
        ln = struct.unpack(">I", png[off : off + 4])[0]
        typ = png[off + 4 : off + 8]
        dat = png[off + 8 : off + 8 + ln]
        if typ == b"IHDR":
            w, h, depth, ctype, _, _, inter = struct.unpack(">IIBBBBB", dat)
        elif typ == b"PLTE":
            pal = dat
        elif typ == b"IDAT":
            idat.extend(dat)
        elif typ == b"IEND":
            break
        off += 12 + ln
    if w != TILE or h != TILE or depth != 8 or inter != 0 or ctype not in (0, 2, 3, 6):
        raise ValueError(f"unsupported PNG {w}x{h} depth={depth} ctype={ctype} inter={inter}")
    if ctype == 3 and len(pal) < 3:
        raise ValueError("palette PNG missing PLTE")
    bpp = 3 if ctype == 2 else 4 if ctype == 6 else 1
    raw = zlib.decompress(bytes(idat))
    stride = w * bpp
    prev = bytearray(stride)
    rgb = bytearray(w * h * 2)
    p = 0
    for y in range(h):
        filt = raw[p]
        p += 1
        cur = bytearray(raw[p : p + stride])
        p += stride
        for i in range(stride):
            a = cur[i - bpp] if i >= bpp else 0
            b = prev[i]
            c = prev[i - bpp] if i >= bpp else 0
            v = cur[i]
            if filt == 1:
                v = (v + a) & 255
            elif filt == 2:
                v = (v + b) & 255
            elif filt == 3:
                v = (v + ((a + b) >> 1)) & 255
            elif filt == 4:
                pa, pb, pc = abs(b - c), abs(a - c), abs(a + b - 2 * c)  # placeholder replaced below
                # Paeth
                p0 = a + b - c
                pa, pb, pc = abs(p0 - a), abs(p0 - b), abs(p0 - c)
                pr = a if pa <= pb and pa <= pc else (b if pb <= pc else c)
                v = (v + pr) & 255
            elif filt != 0:
                raise ValueError(f"bad filter {filt}")
            cur[i] = v
        for x in range(w):
            if ctype == 3:
                i = cur[x] * 3
                r, g, b = pal[i], pal[i + 1], pal[i + 2]
            elif ctype == 0:
                r = g = b = cur[x]
            else:
                r, g, b = cur[x * bpp], cur[x * bpp + 1], cur[x * bpp + 2]
            rgb[(y * w + x) * 2 : (y * w + x) * 2 + 2] = struct.pack("<H", ((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3))
        prev = cur
    return bytes(rgb)


def write_bmp565(path: str, rgb565: bytes) -> None:
    # 16-bit BI_BITFIELDS RGB565 BMP, bottom-up
    row = TILE * 2
    pixel_off = 14 + 40 + 12
    size = pixel_off + row * TILE
    hdr = struct.pack("<2sIHHI", b"BM", size, 0, 0, pixel_off)
    dib = struct.pack("<IiiHHIIiiII", 40, TILE, TILE, 1, 16, 3, row * TILE, 2835, 2835, 0, 0)
    masks = struct.pack("<III", 0xF800, 0x07E0, 0x001F)
    with open(path, "wb") as f:
        f.write(hdr + dib + masks)
        for y in range(TILE - 1, -1, -1):
            f.write(rgb565[y * row : (y + 1) * row])


def parse_zoom(s: str) -> list[int]:
    if "-" in s:
        a, b = s.split("-", 1)
        lo, hi = int(a), int(b)
        return list(range(min(lo, hi), max(lo, hi) + 1))
    return [int(s)]


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--lat", type=float, required=True)
    ap.add_argument("--lon", type=float, required=True)
    ap.add_argument("--radius-km", type=float, default=3.0)
    ap.add_argument("--zoom", default="13-15")
    ap.add_argument("--out", default="maps")
    ap.add_argument("--format", choices=("png", "rgb", "bmp", "all"), default="all")
    ap.add_argument("--sleep", type=float, default=0.2)
    args = ap.parse_args()

    tiles = []
    for z in parse_zoom(args.zoom):
        tiles.extend(bbox_tiles(args.lat, args.lon, args.radius_km, z))
    print(f"{len(tiles)} tiles -> {args.out}/{{z}}/{{x}}/{{y}}.(png|rgb|bmp)")
    ok = 0
    for i, (z, x, y) in enumerate(tiles, 1):
        folder = os.path.join(args.out, str(z), str(x))
        os.makedirs(folder, exist_ok=True)
        try:
            png = fetch_png(z, x, y)
        except Exception as e:
            print(f"FAIL {z}/{x}/{y}: {e}", file=sys.stderr)
            continue
        if args.format in ("png", "all"):
            with open(os.path.join(folder, f"{y}.png"), "wb") as f:
                f.write(png)
        if args.format in ("rgb", "bmp", "all"):
            rgb = png_to_rgb565(png)
            if args.format in ("rgb", "all"):
                with open(os.path.join(folder, f"{y}.rgb"), "wb") as f:
                    f.write(rgb)
            if args.format in ("bmp", "all"):
                write_bmp565(os.path.join(folder, f"{y}.bmp"), rgb)
        ok += 1
        print(f"  {i}/{len(tiles)}  {z}/{x}/{y}")
        time.sleep(args.sleep)
    print(f"wrote {ok} tiles. Copy the '{args.out}' folder to the SD card root.")
    return 0 if ok else 1


if __name__ == "__main__":
    raise SystemExit(main())
