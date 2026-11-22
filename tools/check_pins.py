#!/usr/bin/env python3
"""
check_pins.py — Quartus'un yerlestirdigi pinleri pins.tcl ile karsilastirir.

Neden: pins.tcl'deki bir sinyal adi tasarimdaki port adiyla eslesmezse
(ornegin vga_r yerine vga_r[0]) Quartus hata vermez; o portu KENDI SECTIGI
rastgele bir bacaga koyar. Bu kartta bos bacak yok, rastgele bir bacak baska
bir bilesene bagli olabilir. Bu script, karta yuklemeden once her portun
tam olarak pins.tcl'deki bacakta oldugunu dogrular.

Kullanim:  python tools/check_pins.py fpga/quartus/pins.tcl fpga/quartus/output_files/termos_gpu.pin
Cikis kodu: 0 = hepsi eslesiyor, 1 = uyusmazlik var.
"""
import re
import sys


# Cipin sabit bacaklari: .pin dosyasinda giris/cikis olarak gorunurler ama
# tasarimin portu degillerdir, yerleri degistirilemez.
DEDICATED_PINS = {
    "TCK", "TDI", "TDO", "TMS",
    "nCONFIG", "nSTATUS", "CONF_DONE", "nCE", "DCLK",
    "MSEL0", "MSEL1", "MSEL2",
}


def read_expected(pins_tcl):
    """pins.tcl'deki 'assign_pin <sinyal> PIN_<n>' satirlarini okur."""
    expected = {}
    pat = re.compile(r"^\s*assign_pin\s+(\{[^}]+\}|\S+)\s+(PIN_\w+)")
    with open(pins_tcl, encoding="utf-8") as f:
        for line in f:
            m = pat.match(line)
            if not m:
                continue
            name = m.group(1).strip("{}")
            pin = m.group(2)
            if pin != "PIN_TODO":
                expected[name] = pin[len("PIN_"):]
    return expected


def read_placed(pin_file):
    """Fitter'in .pin dosyasindan kullanici portlarini okur: ad -> (bacak, yon, atama)."""
    placed = {}
    with open(pin_file, encoding="utf-8", errors="replace") as f:
        for line in f:
            parts = [p.strip() for p in line.split(":")]
            if len(parts) < 7:
                continue
            name, pin, direction, user = parts[0], parts[1], parts[2], parts[6]
            if direction not in ("input", "output", "bidir"):
                continue
            # Quartus'un kendi ayirdigi yapilandirma pinleri
            if name.startswith("~") or name.startswith("altera_reserved"):
                continue
            # Cipin sabit (tasarimdan bagimsiz) JTAG / yapilandirma bacaklari
            if name in DEDICATED_PINS:
                continue
            placed[name] = (pin, direction, user)
    return placed


def main():
    if len(sys.argv) != 3:
        print(__doc__)
        return 2
    expected = read_expected(sys.argv[1])
    placed = read_placed(sys.argv[2])
    errors = 0

    for name in sorted(placed):
        pin, direction, user = placed[name]
        if name not in expected:
            print(f"HATA: '{name}' portu pins.tcl'de yok; Quartus onu PIN_{pin} bacagina koydu")
            errors += 1
        elif expected[name] != pin:
            print(f"HATA: '{name}' PIN_{pin} bacaginda, pins.tcl PIN_{expected[name]} diyor")
            errors += 1
        elif user != "Y":
            print(f"HATA: '{name}' PIN_{pin} bacaginda ama kullanici atamasi olarak gorunmuyor")
            errors += 1
        else:
            print(f"  tamam  {name:12s} PIN_{pin:4s} {direction}")

    for name in sorted(set(expected) - set(placed)):
        print(f"  not    {name:12s} pins.tcl'de var, tasarimda boyle bir port yok")

    if not placed:
        print("HATA: .pin dosyasinda hic kullanici portu bulunamadi")
        errors += 1

    print(f"check_pins: {len(placed)} port, {errors} hata")
    print("PASS: check_pins" if errors == 0 else "FAIL: check_pins")
    return 0 if errors == 0 else 1


if __name__ == "__main__":
    sys.exit(main())
