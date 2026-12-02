#!/usr/bin/env python3
"""termkey.py — PC klavyesinden TermOS'a tus gonderir (PS/2 klavye yokken).

Yol:  bu terminal -> OpenOCD -> ST-LINK (USB) -> STM32 RAM'indeki kbd_inject kutusu
      -> klavye gorevi (drivers/kbd.S) -> karakter kuyrugu

Kullanim (USB kablosu Discovery kartta takili olmali):
    python tools/termkey.py                  etkilesimli: bastigin her tus karta gider
    python tools/termkey.py --send "ls\\n"    verilen metni gonderir ve cikar
    python tools/termkey.py --status         kutunun ve konsolun sayaclarini yazar

Etkilesimli kipten cikis: Ctrl+] . (Ctrl+C karta 0x03 olarak gonderilir.)

Notlar:
  - Bu arac calisirken OpenOCD ST-LINK'i tutar; "make flash" oncesi kapat.
  - Her tus icin islemci birkac milisaniye durdurulur (bkz. OpenOcd sinifi).
  - Kutunun adresi stm32/build/termos.elf'ten okunur; kartta AYNI derleme
    yuklu olmali (once "make flash").
  - Etkilesimli kip yalnizca Windows'ta calisir (msvcrt).
"""
import argparse
import os
import shutil
import socket
import struct
import subprocess
import sys
import tempfile
import time

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
ELF_DEFAULT = os.path.join(ROOT, "stm32", "build", "termos.elf")
MSYS_BIN = r"C:\msys64\ucrt64\bin"
TCL_PORT = 6666
TCL_END = b"\x1a"

# kernel_layout.h ile ayni olmali (KBD_INJ_*, KEY_*)
INJ_LEN = 16
INJ_WR = 0
INJ_RD = 4
INJ_BUF = 8
KEY_ENTER = 0x0A
KEY_BACKSPACE = 0x08
POLL_S = 0.03           # kutu doluyken yeniden deneme araligi (kart 20 ms'de bir okur)
EXIT_KEY = "\x1d"       # Ctrl+]

# Windows konsolunda ozel tuslar iki parca gelir: 0x00 ya da 0xE0, sonra kod
WIN_SPECIAL = {
    "H": 0x80,  # yukari
    "P": 0x81,  # asagi
    "K": 0x82,  # sol
    "M": 0x83,  # sag
    "G": 0x84,  # Home
    "O": 0x85,  # End
    "S": 0x86,  # Delete
    "I": 0x87,  # Page Up
    "Q": 0x88,  # Page Down
}


def find_tool(name):
    path = shutil.which(name)
    if path:
        return path
    path = os.path.join(MSYS_BIN, name + ".exe")
    if os.path.exists(path):
        return path
    sys.exit(f"HATA: {name} bulunamadi (PATH'te de {MSYS_BIN} altinda da yok)")


def elf_symbols(elf, names):
    """ELF32 simge tablosundan adresleri okur (harici arac gerekmez)."""
    with open(elf, "rb") as f:
        data = f.read()
    if data[:4] != b"\x7fELF" or data[4] != 1:
        sys.exit(f"HATA: {elf} bir ELF32 dosyasi degil")
    shoff, = struct.unpack_from("<I", data, 0x20)
    shentsize, shnum = struct.unpack_from("<HH", data, 0x2E)
    sections = [struct.unpack_from("<10I", data, shoff + i * shentsize) for i in range(shnum)]
    found = {}
    for sec in sections:
        if sec[1] != 2:                 # SHT_SYMTAB
            continue
        sym_off, sym_size, str_sec = sec[4], sec[5], sec[6]
        str_off = sections[str_sec][4]
        for pos in range(sym_off, sym_off + sym_size, 16):
            name_idx, value = struct.unpack_from("<II", data, pos)
            end = data.index(b"\0", str_off + name_idx)
            name = data[str_off + name_idx:end].decode("ascii", "replace")
            if name in names:
                found[name] = value
    return found


class OpenOcd:
    """OpenOCD'yi baslatir ve TCL portundan komut gonderir.

    Islemci calisirken ST-LINK, RAM'in ilk 16 KB'inin otesini dogru okuyamiyor
    (bayat deger donuyor; kartta olculdu 2026-12-02, nedeni bilinmiyor). Bu yuzden
    bellek erisimleri "with ocd.paused():" icinde yapilir: islemci birkac
    milisaniye durdurulur, erisim yapilir, yeniden baslatilir."""

    def __init__(self):
        exe = find_tool("openocd")
        # Baska bir OpenOCD (ornegin acik bir termkey oturumu) zaten calisiyorsa ona
        # baglanip cikarken onu kapatmayalim: hic baslamadan dur.
        try:
            socket.create_connection(("127.0.0.1", TCL_PORT), timeout=0.3).close()
            sys.exit("HATA: baska bir OpenOCD zaten calisiyor (acik bir termkey.py olabilir). "
                     "Once onu kapat.")
        except OSError:
            pass
        # OpenOCD her "halt" icin bir satir yazar. Cikti okunmayan bir boruya
        # baglanirsa boru dolunca OpenOCD kilitlenir; bu yuzden gecici dosyaya gider.
        self.log = tempfile.TemporaryFile()
        self.proc = subprocess.Popen(
            [exe, "-f", "board/stm32f4discovery.cfg", "-c", "init"],
            stdout=subprocess.DEVNULL, stderr=self.log)
        self.sock = None
        deadline = time.time() + 10
        while time.time() < deadline:
            if self.proc.poll() is not None:
                self.log.seek(0)
                err = self.log.read().decode("utf-8", "replace")
                sys.exit("HATA: OpenOCD baslamadi. USB kablosu Discovery'de mi, baska bir "
                         "OpenOCD acik mi?\n" + err[-600:])
            try:
                self.sock = socket.create_connection(("127.0.0.1", TCL_PORT), timeout=1)
                break
            except OSError:
                time.sleep(0.1)
        if self.sock is None:
            self.close()
            sys.exit("HATA: OpenOCD'nin TCL portuna baglanilamadi")
        self.sock.settimeout(5)

    def cmd(self, text):
        self.sock.sendall(text.encode("ascii") + TCL_END)
        buf = b""
        while not buf.endswith(TCL_END):
            chunk = self.sock.recv(4096)
            if not chunk:
                raise ConnectionError("OpenOCD baglantisi koptu")
            buf += chunk
        return buf[:-1].decode("ascii", "replace").strip()

    def paused(self):
        return _Paused(self)

    def read32(self, addr, count=1):
        words = [int(w, 0) for w in self.cmd(f"read_memory 0x{addr:08x} 32 {count}").split()]
        if len(words) != count:
            raise IOError("bellek okunamadi")
        return words

    def read8(self, addr, count):
        return [int(w, 0) for w in self.cmd(f"read_memory 0x{addr:08x} 8 {count}").split()]

    def write32(self, addr, value):
        self.cmd(f"write_memory 0x{addr:08x} 32 {{0x{value & 0xFFFFFFFF:x}}}")

    def write8(self, addr, value):
        self.cmd(f"write_memory 0x{addr:08x} 8 {{0x{value & 0xFF:x}}}")

    def close(self):
        try:
            if self.sock:
                self.cmd("shutdown")
        except (OSError, ConnectionError):
            pass
        try:
            self.proc.wait(timeout=3)
        except subprocess.TimeoutExpired:
            self.proc.kill()


class _Paused:
    def __init__(self, ocd):
        self.ocd = ocd

    def __enter__(self):
        self.ocd.cmd("halt")
        return self.ocd

    def __exit__(self, *exc):
        try:
            self.ocd.cmd("resume")
        except (OSError, ConnectionError):
            pass
        return False


class Injector:
    def __init__(self, ocd, base):
        self.ocd = ocd
        self.base = base

    def send(self, code, timeout=1.0):
        """Bir karakter gonderir. Kutu doluysa kart okuyana kadar bekler."""
        deadline = time.time() + timeout
        while True:
            with self.ocd.paused():
                wr, rd = self.ocd.read32(self.base + INJ_WR, 2)
                if (wr - rd) & 0xFFFFFFFF < INJ_LEN:
                    # once bayt, sonra sayac: kart yarim yazilmis girdiyi goremez
                    self.ocd.write8(self.base + INJ_BUF + (wr & (INJ_LEN - 1)), code)
                    self.ocd.write32(self.base + INJ_WR, wr + 1)
                    return True
            if time.time() > deadline:
                return False
            time.sleep(POLL_S)

    def wait_empty(self, timeout=1.0):
        deadline = time.time() + timeout
        while time.time() < deadline:
            with self.ocd.paused():
                wr, rd = self.ocd.read32(self.base + INJ_WR, 2)
            if wr == rd:
                return True
            time.sleep(POLL_S)
        return False


def text_to_codes(text):
    """--send metni: \\n Enter, \\b Backspace, \\t Tab, \\e Esc, \\xNN ham kod."""
    codes = []
    i = 0
    while i < len(text):
        ch = text[i]
        if ch == "\\" and i + 1 < len(text):
            nxt = text[i + 1]
            simple = {"n": KEY_ENTER, "b": KEY_BACKSPACE, "t": 0x09, "e": 0x1B, "\\": 0x5C}
            if nxt in simple:
                codes.append(simple[nxt])
                i += 2
                continue
            if nxt == "x" and i + 3 < len(text):
                codes.append(int(text[i + 2:i + 4], 16))
                i += 4
                continue
        if ch in "\r\n":
            codes.append(KEY_ENTER)
        elif 0x20 <= ord(ch) <= 0x7E:
            codes.append(ord(ch))
        else:
            print(f"uyari: '{ch}' gonderilemez (yalnizca ASCII), atlandi", file=sys.stderr)
        i += 1
    return codes


def interactive(inj):
    try:
        import msvcrt
    except ImportError:
        sys.exit("HATA: etkilesimli kip yalnizca Windows'ta calisir; --send kullan")
    print("TermOS'a bagli. Bastigin tuslar karta gider (monitore bak). Cikis: Ctrl+]")
    while True:
        ch = msvcrt.getwch()
        if ch == EXIT_KEY:
            break
        if ch in ("\x00", "\xe0"):
            code = WIN_SPECIAL.get(msvcrt.getwch())
            if code is None:
                continue
        elif ch == "\r":
            code = KEY_ENTER
        elif ord(ch) == 0x7F:
            code = KEY_BACKSPACE
        elif 0 < ord(ch) <= 0x7E:
            code = ord(ch)
        else:
            continue                    # ASCII disi (Turkce harfler): font ve cevirici ABD duzeni
        if not inj.send(code):
            print("\nuyari: kart kutuyu okumuyor (calisiyor mu? dogru derleme mi yuklu?)")


def main():
    ap = argparse.ArgumentParser(description="PC klavyesinden TermOS'a tus gonderir")
    ap.add_argument("--elf", default=ELF_DEFAULT)
    ap.add_argument("--send", metavar="METIN", help="metni gonder ve cik (\\n, \\b, \\t, \\e, \\xNN)")
    ap.add_argument("--status", action="store_true", help="sayaclari yaz ve cik")
    args = ap.parse_args()

    if not os.path.exists(args.elf):
        sys.exit(f"HATA: {args.elf} yok; once stm32 klasorunde 'make'")
    syms = elf_symbols(args.elf, {"kbd_inject", "tty_stat_keys", "tty_stat_out",
                                  "demo_lines", "demo_last", "demo_last_len", "demo_cmds_done"})
    if "kbd_inject" not in syms:
        sys.exit("HATA: ELF'te kbd_inject simgesi yok")

    ocd = OpenOcd()
    try:
        inj = Injector(ocd, syms["kbd_inject"])
        if args.send is not None:
            for code in text_to_codes(args.send):
                if not inj.send(code):
                    sys.exit("HATA: kart kutuyu okumuyor")
            if not inj.wait_empty():
                sys.exit("HATA: kart son karakterleri okumadi")
        if args.status or args.send is not None:
            time.sleep(0.3)             # son komutun islenmesi icin
            with ocd.paused():
                wr, rd = ocd.read32(syms["kbd_inject"], 2)
                print(f"kutu: wr={wr} rd={rd}")
                if "tty_stat_keys" in syms:
                    keys, = ocd.read32(syms["tty_stat_keys"])
                    out, = ocd.read32(syms["tty_stat_out"])
                    print(f"konsol: {keys} tus okundu, {out} bayt yazildi")
                if "demo_lines" in syms:
                    lines, = ocd.read32(syms["demo_lines"])
                    length, = ocd.read32(syms["demo_last_len"])
                    last = bytes(ocd.read8(syms["demo_last"], 16)).split(b"\0")[0]
                    print(f"demo: {lines} satir okudu; son satir ({length} karakter): "
                          f"{last.decode('ascii', 'replace')!r}")
                if "demo_cmds_done" in syms:
                    done, = ocd.read32(syms["demo_cmds_done"])
                    print(f"demo: {done} komut tamamlandi")
        else:
            interactive(inj)
    finally:
        ocd.close()


if __name__ == "__main__":
    main()
