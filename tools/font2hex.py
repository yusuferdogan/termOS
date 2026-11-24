#!/usr/bin/env python3
"""
font2hex.py — BDF bitmap fontunu FPGA font ROM'u icin .hex dosyasina cevirir.

Girdi : 8x16 hucreli bir BDF font (Unicode kodlu), or. tools/fonts/spleen-8x16.bdf
Cikti : 4096 satirlik hex dosyasi ($readmemh bicimi). Adres = {karakter[7:0], satir[3:0]},
        her satir bir bayt, bit 7 = en soldaki piksel.

Karakter yerlesimi CP437'dir (DOS / klasik PC metin modu): 0x20-0x7E ASCII,
0xB0-0xDF kutu cizme ve blok karakterleri, 0x01-0x1F ve 0x7F simgeler.

Kullanim:
  python tools/font2hex.py tools/fonts/spleen-8x16.bdf fpga/quartus/font8x16.hex
Kutu/blok bolgesinde (0xB0-0xDF) eksik karakter varsa hata verir.
"""
import sys

CELL_W, CELL_H = 8, 16

# CP437'nin 0x00-0x1F ve 0x7F konumlarindaki simgelerin Unicode karsiliklari
# (Python'un cp437 codec'i bu konumlari kontrol karakteri olarak verir).
CP437_LOW = [
    0x0000, 0x263A, 0x263B, 0x2665, 0x2666, 0x2663, 0x2660, 0x2022,
    0x25D8, 0x25CB, 0x25D9, 0x2642, 0x2640, 0x266A, 0x266B, 0x263C,
    0x25BA, 0x25C4, 0x2195, 0x203C, 0x00B6, 0x00A7, 0x25AC, 0x21A8,
    0x2191, 0x2193, 0x2192, 0x2190, 0x221F, 0x2194, 0x25B2, 0x25BC,
]


# Fontta bulunmayan bir karakter icin denenecek esdeger Unicode karakterleri
ALTERNATES = {
    0x25BA: [0x25B6],   # saga bakan ucgen
    0x25C4: [0x25C0],   # sola bakan ucgen
}


def cp437_to_unicode(code):
    if code < 0x20:
        return CP437_LOW[code]
    if code == 0x7F:
        return 0x2302
    return ord(bytes([code]).decode("cp437"))


def parse_bdf(path):
    """BDF dosyasini okur: {unicode: [16 satir bayt]} ve font ust bilgisi dondurur."""
    glyphs = {}
    info = {}
    ascent = None
    with open(path, encoding="latin-1") as f:
        lines = [ln.rstrip("\n") for ln in f]
    i = 0
    font_bbx = None
    while i < len(lines):
        ln = lines[i]
        if ln.startswith("FONTBOUNDINGBOX"):
            font_bbx = [int(v) for v in ln.split()[1:5]]
            if font_bbx[0] != CELL_W or font_bbx[1] != CELL_H:
                raise SystemExit(f"HATA: font {font_bbx[0]}x{font_bbx[1]}, 8x16 bekleniyor")
            ascent = font_bbx[1] + font_bbx[3]      # taban cizgisinin ustundeki satir sayisi
        elif ln.startswith(("FAMILY_NAME", "FONT_VERSION", "COPYRIGHT")):
            key, _, val = ln.partition(" ")
            info[key] = val.strip('"')
        elif ln.startswith("STARTCHAR"):
            enc = None
            bbx = None
            rows = []
            i += 1
            while not lines[i].startswith("ENDCHAR"):
                c = lines[i]
                if c.startswith("ENCODING"):
                    enc = int(c.split()[1])
                elif c.startswith("BBX"):
                    bbx = [int(v) for v in c.split()[1:5]]
                elif c.startswith("BITMAP"):
                    i += 1
                    while not lines[i].startswith("ENDCHAR"):
                        rows.append(lines[i].strip())
                        i += 1
                    break
                i += 1
            if enc is not None and enc >= 0 and bbx is not None:
                w, h, xoff, yoff = bbx
                cell = [0] * CELL_H
                top = ascent - (yoff + h)           # hucre icinde ilk satirin konumu
                for r, hexrow in enumerate(rows[:h]):
                    bits = int(hexrow, 16) << (8 * ((CELL_W + 7) // 8)) >> (4 * len(hexrow))
                    bits = (bits >> xoff) & 0xFF if xoff >= 0 else (bits << -xoff) & 0xFF
                    y = top + r
                    if 0 <= y < CELL_H:
                        cell[y] = bits
                glyphs[enc] = cell
        i += 1
    return glyphs, info


def main():
    if len(sys.argv) != 3:
        print(__doc__)
        return 2
    glyphs, info = parse_bdf(sys.argv[1])
    out = []
    missing = []
    for code in range(256):
        uni = cp437_to_unicode(code)
        if code == 0x00 or code == 0xFF:
            cell = [0] * CELL_H                     # NUL ve 0xFF (bolunmez bosluk): bos
        elif uni in glyphs:
            cell = glyphs[uni]
        elif any(alt in glyphs for alt in ALTERNATES.get(uni, [])):
            cell = next(glyphs[alt] for alt in ALTERNATES[uni] if alt in glyphs)
        else:
            cell = [0] * CELL_H
            missing.append((code, uni))
        out.extend(cell)

    with open(sys.argv[2], "w", encoding="ascii", newline="\n") as f:
        f.write(f"// font8x16.hex - tools/font2hex.py ile uretildi, elle duzenleme\n")
        f.write(f"// Kaynak: {info.get('FAMILY_NAME', '?')} {info.get('FONT_VERSION', '?')}, "
                f"{info.get('COPYRIGHT', '?')}\n")
        f.write("// Yerlesim: CP437. Adres = {karakter[7:0], satir[3:0]}, bit 7 = sol piksel\n")
        for code in range(256):
            f.write(f"// 0x{code:02X}\n")
            for r in range(CELL_H):
                f.write(f"{out[code * CELL_H + r]:02X}\n")

    print(f"font2hex: {info.get('FAMILY_NAME', '?')} {info.get('FONT_VERSION', '?')}, "
          f"{len(glyphs)} karakterli BDF -> 256 karakter, {len(out)} bayt")
    if missing:
        print("  eksik (bos birakildi): " + ", ".join(f"0x{c:02X}=U+{u:04X}" for c, u in missing))
    box_missing = [c for c, _ in missing if 0xB0 <= c <= 0xDF]
    ascii_missing = [c for c, _ in missing if 0x20 <= c <= 0x7E]
    if box_missing or ascii_missing:
        print("HATA: ASCII ya da kutu/blok bolgesinde eksik karakter var")
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
