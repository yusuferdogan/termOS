#!/usr/bin/env python3
"""
ppm2png.py — simulasyonun yazdigi duz metin PPM (P3) dosyasini PNG'ye cevirir.

Ek kutuphane gerektirmez (yalnizca zlib). Renk degerleri 0..maxval araligindan
0..255'e olceklenir.

Kullanim:  python tools/ppm2png.py girdi.ppm cikti.png
"""
import struct
import sys
import zlib


def read_ppm(path):
    with open(path, encoding="ascii") as f:
        tokens = []
        for line in f:
            line = line.split("#", 1)[0]
            tokens.extend(line.split())
    if tokens[0] != "P3":
        raise SystemExit("HATA: yalnizca P3 (duz metin) PPM desteklenir")
    w, h, maxval = int(tokens[1]), int(tokens[2]), int(tokens[3])
    vals = tokens[4:]
    if len(vals) != w * h * 3:
        raise SystemExit(f"HATA: {w}x{h} icin {w * h * 3} deger bekleniyor, {len(vals)} var")
    data = bytes(int(v) * 255 // maxval for v in vals)
    return w, h, data


def write_png(path, w, h, rgb):
    def chunk(tag, payload):
        body = tag + payload
        return struct.pack(">I", len(payload)) + body + struct.pack(">I", zlib.crc32(body) & 0xFFFFFFFF)

    raw = b"".join(b"\x00" + rgb[y * w * 3:(y + 1) * w * 3] for y in range(h))
    png = (b"\x89PNG\r\n\x1a\n"
           + chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 2, 0, 0, 0))
           + chunk(b"IDAT", zlib.compress(raw, 9))
           + chunk(b"IEND", b""))
    with open(path, "wb") as f:
        f.write(png)


def main():
    if len(sys.argv) != 3:
        print(__doc__)
        return 2
    w, h, rgb = read_ppm(sys.argv[1])
    write_png(sys.argv[2], w, h, rgb)
    print(f"ppm2png: {w}x{h} -> {sys.argv[2]}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
