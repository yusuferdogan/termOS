#!/usr/bin/env python3
"""demo_play.py — sunum videosu için gösterimi kendiliğinden oynatır.

Komutları termkey.py ile aynı yoldan (OpenOCD -> ST-LINK -> kbd_inject) insan
hızında yazar; kullanıcı yalnızca kamerayla çeker. Akış docs/DEMO.md'nin kısa
hali: açılış (RESET) -> dosyalar -> LED -> edit + reboot -> cube -> snake.

Kullanım (USB kablosu Discovery'de, termkey.py KAPALI):
    python tools/demo_play.py              hazırlık + 5 sn geri sayım + gösterim
    python tools/demo_play.py --from cube  yalnızca o bölümden başlar
    python tools/demo_play.py --list       bölümleri yazar

Hazırlık bölümü (çekimden önce) eski demo dosyalarını siler ve ekranı temizler.
"""
import argparse
import os
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import termkey  # noqa: E402

UP, DOWN, LEFT, RIGHT = 0x80, 0x81, 0x82, 0x83
CTRL_S, CTRL_Q = 0x13, 0x11
ENTER = 0x0A

TYPE_DELAY = 0.08      # harf arası (insan yazıyor gibi)
BOOT_WAIT = 9.0        # RESET'ten istem gelene kadar (testler + /etc/rc)

# Her adım: ("type", metin) / ("key", kod) / ("wait", sn) / ("reset",) / ("say", ekrana not)
SECTIONS = [
    ("hazirlik", [
        ("type", "rm not.txt\n"), ("wait", 0.5),
        ("type", "rm demo.txt\n"), ("wait", 0.5),
        ("type", "clear\n"), ("wait", 0.5),
    ]),
    ("acilis", [
        ("say", "Kart yeniden başlatılıyor: 17 test, sonra istem"),
        ("reset",), ("wait", BOOT_WAIT),
    ]),
    ("dosyalar", [
        ("type", "echo merhaba dunya > not.txt\n"), ("wait", 1.5),
        ("type", "cat not.txt\n"), ("wait", 2.0),
        ("type", "ls -l\n"), ("wait", 3.0),
    ]),
    ("led", [
        ("say", "Mavi LED yanmalı"),
        ("type", "echo on > /dev/led_blue\n"), ("wait", 3.0),
        ("type", "echo off > /dev/led_blue\n"), ("wait", 2.0),
    ]),
    ("edit", [
        ("type", "edit demo.txt\n"), ("wait", 1.5),
        ("type", "Bu dosya resetten sonra da duracak.\n"),
        ("type", "TermOS: kendi editorumuz.\n"), ("wait", 1.5),
        ("key", CTRL_S), ("wait", 1.5),
        ("key", CTRL_Q), ("wait", 1.5),
        ("say", "reboot: önce kaydeder, sonra yeniden başlatır"),
        ("type", "reboot\n"), ("wait", BOOT_WAIT + 2.0),
        ("type", "cat demo.txt\n"), ("wait", 3.0),
    ]),
    ("cube", [
        ("type", "cube\n"), ("wait", 4.0),
        ("key", RIGHT), ("key", RIGHT), ("wait", 3.0),
        ("key", UP), ("key", UP), ("wait", 3.0),
        ("type", "w"), ("wait", 4.0),          # tel kafes
        ("type", "w"), ("wait", 2.0),          # dolu küp
        ("type", "q"), ("wait", 1.5),
    ]),
    ("snake", [
        # Alan 38 x 26, yılan ortadan (x ~19) sağa başlar, adım 150 ms. "snake" komutunun
        # Enter'ından ~0,5 sn sonra aşağı döner; sonra 1 sn'de bir (~7 hücre) döner:
        # x ~15..26, y ~13..20 arasında kare çizer, duvara ve kendine çarpmaz.
        ("type", "snake\n"), ("wait", 0.5), ("type", "s"),
        *[step for _ in range(4) for step in (
            ("wait", 1.0), ("type", "a"), ("wait", 1.0), ("type", "w"),
            ("wait", 1.0), ("type", "d"), ("wait", 1.0), ("type", "s"))],
        ("wait", 0.8), ("type", "q"), ("wait", 1.0),
    ]),
]


def run(steps, inj, ocd):
    for step in steps:
        kind = step[0]
        if kind == "type":
            for code in termkey.text_to_codes(step[1]):
                if not inj.send(code, timeout=3.0):
                    sys.exit("HATA: kart tuşları okumuyor (çalışıyor mu?)")
                time.sleep(TYPE_DELAY)
        elif kind == "key":
            if not inj.send(step[1], timeout=3.0):
                sys.exit("HATA: kart tuşları okumuyor")
            time.sleep(TYPE_DELAY)
        elif kind == "wait":
            time.sleep(step[1])
        elif kind == "reset":
            ocd.cmd("reset run")
        elif kind == "say":
            print(f"   -> {step[1]}")


def main():
    ap = argparse.ArgumentParser(description="Sunum gösterimini kendiliğinden oynatır")
    ap.add_argument("--elf", default=termkey.ELF_DEFAULT)
    ap.add_argument("--from", dest="start", help="bu bölümden başla (hazırlık atlanır)")
    ap.add_argument("--only", help="yalnızca bu bölümü oynat")
    ap.add_argument("--list", action="store_true")
    args = ap.parse_args()
    names = [n for n, _ in SECTIONS]
    if args.list:
        print(" ".join(names))
        return
    for opt in (args.start, args.only):
        if opt and opt not in names:
            sys.exit(f"HATA: bölüm yok: {opt} (seçenekler: {' '.join(names)})")

    syms = termkey.elf_symbols(args.elf, {"kbd_inject"})
    if "kbd_inject" not in syms:
        sys.exit("HATA: ELF'te kbd_inject yok")
    ocd = termkey.OpenOcd()
    try:
        inj = termkey.Injector(ocd, syms["kbd_inject"])
        if args.only:
            todo = [s for s in SECTIONS if s[0] == args.only]
        elif args.start:
            todo = SECTIONS[names.index(args.start):]
        else:
            todo = SECTIONS
        for name, steps in todo:
            if name == "hazirlik":
                print("[hazirlik] eski demo dosyaları siliniyor")
                run(steps, inj, ocd)
                for n in range(5, 0, -1):
                    print(f"Kayda başla! {n}...", flush=True)
                    time.sleep(1)
                continue
            print(f"[{name}]", flush=True)
            run(steps, inj, ocd)
        print("Bitti. Kaydı durdurabilirsin.")
    finally:
        ocd.close()


if __name__ == "__main__":
    main()
