# Font lisansı

GPU'nun metin modunda kullanılan 8x16 bitmap font **Spleen**'dir.

| | |
|---|---|
| Font | Spleen 8x16, sürüm 2.3.0 |
| Yazar | Frederic Cambus |
| Kaynak | https://github.com/fcambus/spleen (`spleen-8x16.bdf`) |
| Lisans | BSD 2-Clause |
| İndirilme tarihi | 2026-11-24 |

## Repodaki dosyalar

| Dosya | Ne |
|---|---|
| `tools/fonts/spleen-8x16.bdf` | Fontun değiştirilmemiş kaynak dosyası |
| `tools/fonts/SPLEEN-LICENSE` | Lisans metni (aşağıda da var) |
| `fpga/quartus/font8x16.hex` | `tools/font2hex.py` ile üretilen font ROM içeriği (türetilmiş dosya) |

## Nasıl kullanılıyor

`tools/font2hex.py`, BDF dosyasındaki karakterleri CP437 (klasik PC metin modu)
yerleşimine göre 256 karakterlik bir tabloya dizer ve her karakteri 16 baytlık
(satır başına bir bayt) biçime çevirir. Karakter şekilleri değiştirilmez.

- ASCII (0x20–0x7E) ve kutu çizme / blok karakterleri (0xB0–0xDF) eksiksiz.
- Spleen'de bulunmayan üç simge boş bırakıldı: 0x10 (►), 0x11 (◄), 0x1C (∟).
- 0x00 ve 0xFF boş.

Yeniden üretmek için: `fpga` klasöründe `make gen`.

## Lisans metni

BSD 2-Clause lisansı, kaynak ve ikili dağıtımlarda telif bildiriminin ve lisans
metninin korunmasını şart koşar. Metin değiştirilmeden aşağıdadır.

```
Copyright (c) 2018-2026, Frederic Cambus
All rights reserved.

Redistribution and use in source and binary forms, with or without
modification, are permitted provided that the following conditions are met:

  * Redistributions of source code must retain the above copyright
    notice, this list of conditions and the following disclaimer.

  * Redistributions in binary form must reproduce the above copyright
    notice, this list of conditions and the following disclaimer in the
    documentation and/or other materials provided with the distribution.

THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "AS IS"
AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE
IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE
ARE DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT HOLDER OR CONTRIBUTORS
BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR
CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF
SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS
INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN
CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE)
ARISING IN ANY WAY OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF THE
POSSIBILITY OF SUCH DAMAGE.
```
