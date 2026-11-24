#!/usr/bin/env python3
"""
make_bootscreen.py — FPGA metin belleginin acilis icerigini uretir.

Cikti: 2400 satirlik hex dosyasi ($readmemh bicimi). Her satir bir hucre:
       16 bit = {attr[7:0], karakter[7:0]}, adres = satir * 80 + sutun.
Attr : [6:4] arka plan, [2:0] yazi rengi; bit 2 = kirmizi, bit 1 = yesil, bit 0 = mavi.
       (bit 7 ve bit 3 bu kartta kullanilmiyor: kanal basina 1 bit renk var.)
Karakter kodlari CP437'dir.

Kullanim:  python tools/make_bootscreen.py fpga/quartus/bootscreen.hex
"""
import sys

COLS, ROWS = 80, 30

BLACK, BLUE, GREEN, CYAN, RED, MAGENTA, YELLOW, WHITE = range(8)
COLOR_NAMES = ["siyah", "mavi", "yesil", "turkuaz", "kirmizi", "mor", "sari", "beyaz"]


def attr(fg, bg=BLACK):
    return (bg << 4) | fg


class Screen:
    def __init__(self):
        self.ch = [[0x20] * COLS for _ in range(ROWS)]
        self.at = [[attr(WHITE)] * COLS for _ in range(ROWS)]

    def put(self, x, y, code, a):
        self.ch[y][x] = code
        self.at[y][x] = a

    def text(self, x, y, s, a):
        for i, c in enumerate(s):
            self.put(x + i, y, ord(c.encode("cp437")), a)

    def center(self, y, s, a):
        self.text((COLS - len(s)) // 2, y, s, a)

    def box(self, x0, y0, x1, y1, a, double=True):
        tl, tr, bl, br, h, v = (0xC9, 0xBB, 0xC8, 0xBC, 0xCD, 0xBA) if double else \
                               (0xDA, 0xBF, 0xC0, 0xD9, 0xC4, 0xB3)
        for x in range(x0 + 1, x1):
            self.put(x, y0, h, a)
            self.put(x, y1, h, a)
        for y in range(y0 + 1, y1):
            self.put(x0, y, v, a)
            self.put(x1, y, v, a)
        self.put(x0, y0, tl, a)
        self.put(x1, y0, tr, a)
        self.put(x0, y1, bl, a)
        self.put(x1, y1, br, a)


def build():
    s = Screen()

    # Ekranin tamamini cevreleyen cift cizgili cerceve
    s.box(0, 0, COLS - 1, ROWS - 1, attr(CYAN))

    # Baslik
    title = "  TermOS v0.1 - FPGA GPU  "
    s.center(2, " " * len(title), attr(YELLOW, BLUE))
    s.center(3, title, attr(YELLOW, BLUE))
    s.center(4, " " * len(title), attr(YELLOW, BLUE))
    s.center(6, "STM32F407 Discovery + Cyclone IV EP4CE10", attr(WHITE))
    s.center(7, "80x30 metin modu, 640x480 @ 60 Hz", attr(GREEN))

    # Renk ornekleri: 8 arka plan rengi, her biri 9 sutun
    s.text(4, 9, "Renkler (arka plan / yazi):", attr(WHITE))
    for c in range(8):
        x = 4 + c * 9
        fg = WHITE if c in (BLACK, BLUE, RED, MAGENTA) else BLACK
        s.text(x, 10, f"{c} {COLOR_NAMES[c]:<7}"[:9], attr(fg, c))
        s.text(x, 11, f"{COLOR_NAMES[c]:<9}"[:9], attr(c if c != BLACK else WHITE, BLACK))

    # Karakter tablosu: 256 karakter, 8 satir x 32 karakter, tek cizgili kutu icinde
    s.text(4, 13, "Karakter tablosu (CP437):", attr(WHITE))
    bx, by = 4, 14
    s.box(bx, by, bx + 5 + 32 * 2, by + 9, attr(YELLOW), double=False)
    for r in range(8):
        s.text(bx + 2, by + 1 + r, f"{r * 32:02X}", attr(CYAN))
        for i in range(32):
            s.put(bx + 5 + i * 2, by + 1 + r, r * 32 + i, attr(WHITE))

    # Alt bilgi
    s.text(4, 25, "Font: Spleen 8x16 (BSD 2-Clause)", attr(MAGENTA))
    s.text(4, 26, "Kutu: \xda\xc4\xc4\xbf \xc9\xcd\xcd\xbb   Blok: \xb0\xb1\xb2\xdb \xdc\xdf\xdd\xde".encode("latin-1").decode("cp437"),
           attr(WHITE))
    s.center(28, "K5 (DEV-OE) basili: renk cubuklari", attr(BLACK, WHITE))
    return s


def main():
    if len(sys.argv) != 2:
        print(__doc__)
        return 2
    s = build()
    with open(sys.argv[1], "w", encoding="ascii", newline="\n") as f:
        f.write("// bootscreen.hex - tools/make_bootscreen.py ile uretildi, elle duzenleme\n")
        f.write("// 2400 hucre, her satir {attr[7:0], karakter[7:0]}, adres = satir*80 + sutun\n")
        for y in range(ROWS):
            f.write(f"// satir {y}\n")
            for x in range(COLS):
                f.write(f"{s.at[y][x]:02X}{s.ch[y][x]:02X}\n")
    print(f"make_bootscreen: {COLS}x{ROWS} = {COLS * ROWS} hucre -> {sys.argv[1]}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
