/*
 * termos.ld — STM32F407VG icin linker script
 *
 * Linker script, derlenen parcalarin (kod, sabitler, degiskenler) hangi
 * adreslere konacagini soyler.
 *
 *   FLASH  kod ve sabitler. Cipte 1 MB var ama uzunluk 768 KB: son iki sektor
 *          (10 ve 11, 0x080C0000'dan itibaren) TermFS snapshot'larina ayrildi
 *          (CLAUDE.md 2.3.4). Kod oraya tasarsa linker hata verir.
 *   RAM    ana SRAM (112 KB + 16 KB bitisik): degiskenler ve acilis yigini.
 *   CCM    cekirdege bagli 64 KB RAM: TermFS goruntusu ve gorev yiginlari
 *          (.ccm_fs: TermFS goruntusu, 48 KB; .ccm_bss: gorev yiginlari).
 */

ENTRY(Reset_Handler)

MEMORY
{
    FLASH (rx)  : ORIGIN = 0x08000000, LENGTH = 768K
    RAM   (rwx) : ORIGIN = 0x20000000, LENGTH = 128K
    CCM   (rw)  : ORIGIN = 0x10000000, LENGTH = 64K
}

/* Acilis yigini (MSP) RAM'in en ustunden asagi dogru buyur */
_estack = ORIGIN(RAM) + LENGTH(RAM);
_min_stack = 0x800;     /* en az 2 KB yigin kalmali; kalmazsa link hatasi */

SECTIONS
{
    /* Vektor tablosu flash'in en basinda olmak zorunda */
    .isr_vector :
    {
        . = ALIGN(4);
        KEEP(*(.isr_vector))
        . = ALIGN(4);
    } > FLASH

    .text :
    {
        . = ALIGN(4);
        *(.text)
        *(.text*)
        . = ALIGN(4);
    } > FLASH

    .rodata :
    {
        . = ALIGN(4);
        *(.rodata)
        *(.rodata*)
        . = ALIGN(4);
    } > FLASH

    /* Baslangic degerli degiskenler: RAM'de yasar, degerleri flash'ta durur;
     * Reset_Handler acilista _sidata'dan _sdata'ya kopyalar. */
    _sidata = LOADADDR(.data);
    .data :
    {
        . = ALIGN(4);
        _sdata = .;
        *(.data)
        *(.data*)
        . = ALIGN(4);
        _edata = .;
    } > RAM AT > FLASH

    /* Baslangic degersiz degiskenler: Reset_Handler sifirlar */
    .bss (NOLOAD) :
    {
        . = ALIGN(4);
        _sbss = .;
        *(.bss)
        *(.bss*)
        *(COMMON)
        . = ALIGN(4);
        _ebss = .;
    } > RAM

    /* CCM RAM: once TermFS goruntusu (48 KB, 0x10000000; fs_init formatlar),
     * sonra gorev yiginlari (sifirlanmaz; os_task_create doldurur) */
    .ccm_bss (NOLOAD) :
    {
        . = ALIGN(8);
        *(.ccm_fs)
        . = ALIGN(8);
        *(.ccm_bss)
        *(.ccm_bss*)
        . = ALIGN(8);
    } > CCM

    /* Yigin icin yer kaldigini denetle */
    ._stack_check (NOLOAD) :
    {
        . = ALIGN(8);
        . = . + _min_stack;
    } > RAM

    /DISCARD/ :
    {
        *(.ARM.exidx*)
        *(.ARM.extab*)
        *(.comment)
        *(.note*)
    }
}
