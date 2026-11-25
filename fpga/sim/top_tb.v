// top_tb.v — top (Asama 3: metin modu + SPI komutlari) icin kendini kontrol eden testbench
//
// Uctan uca: SPI pinlerinden komut gonderilir, sonuc VGA cikisinda aranir.
// VGA cikislari, vga_checker'daki monitor modeliyle (yalnizca hs/vs/rgb
// kullanarak) piksel piksel karsilastirilir. Beklenen ekran icerigi burada
// elle hesaplanir; DUT'un belleginden KOPYALANMAZ.
//
//   Kare 0: acilis ekrani (bootscreen.hex). PPM dosyasina dokulur.
//   (dusey boslukta SPI: CLEAR, STATUS ile mesgul bekleme, WRITE, PUTC_AT,
//    SCROLL 2, CURSOR sabit)
//   Kare 1: komutlarin sonucu: mavi zemin, yazi 2 satir yukari kaymis, imlec.
//           PPM dosyasina dokulur.
//   Kare 2: test butonu basili -> renk cubuklari (imlec gorunmemeli).
//   Kare 3-4: buton birakildi; imlec yanip sonen moda alinir (BLINK_FRAMES = 1:
//           her karede durum degistirir).
// Ayrica:
//   - STATUS cevabi ust seviyede MISO pininden okunur (0xD4 mesgul, 0x54 bosta)
//   - PS/2'den gonderilen scancode'lar key_irq'yu yukseltir ve SPI'dan NOP ile okunur
//   - buzzer her zaman BUZZER_OFF seviyesinde, led HEARTBEAT_HALF'ta bir degisir
//   - reset sirasinda cikislar: senkronlar pasif (1), renk siyah, LED sonuk

`timescale 1ns / 1ps

module top_tb;

    localparam HB_HALF    = 1000;
    localparam FRAME_CLKS = 525 * 800 * 2;
    localparam SPI_HALF   = 83;         // ~6 MHz

    reg clk = 1'b0;
    reg rst_n = 1'b0;
    reg btn_test_n = 1'b1;
    always #10 clk = ~clk;

    reg  sck = 1'b0, mosi = 1'b0, nss = 1'b1;
    wire miso, key_irq;
    reg  ps2_clk = 1'b1, ps2_data = 1'b1;
    reg  exp_irq = 1'b0;        // key_irq'nun beklenen degeri
    reg  irq_check = 1'b1;      // gecis anlarinda denetim kapatilir

    wire vga_hs, vga_vs, buzzer, led;
    wire [0:0] vga_r, vga_g, vga_b;

    top #(
        .COLOR_BITS     (1),
        .HEARTBEAT_HALF (HB_HALF),
        .FONT_FILE      ("quartus/font8x16.hex"),
        .TEXT_FILE      ("quartus/bootscreen.hex"),
        .BLINK_FRAMES   (1)
    ) dut (   // BUZZER_OFF: top.v'deki varsayilan deger sinanir
        .clk_50m    (clk),
        .rst_n      (rst_n),
        .btn_test_n (btn_test_n),
        .spi_sck    (sck),
        .spi_mosi   (mosi),
        .spi_nss    (nss),
        .spi_miso   (miso),
        .key_irq    (key_irq),
        .ps2_clk    (ps2_clk),
        .ps2_data   (ps2_data),
        .vga_hs     (vga_hs),
        .vga_vs     (vga_vs),
        .vga_r      (vga_r),
        .vga_g      (vga_g),
        .vga_b      (vga_b),
        .buzzer     (buzzer),
        .led        (led)
    );

    reg pattern_mode = 1'b0;

    // Kare 0: acilis ekrani dokumu
    vga_checker #(
        .FONT_FILE    ("quartus/font8x16.hex"),
        .BLINK_FRAMES (1),
        .DUMP_FRAME   (0),
        .DUMP_FILE    ("sim/build/boot_frame.ppm")
    ) chk (
        .clk (clk), .enable (rst_n), .hs (vga_hs), .vs (vga_vs),
        .r (vga_r[0]), .g (vga_g[0]), .b (vga_b[0]), .pattern_mode (pattern_mode)
    );

    initial $readmemh("quartus/bootscreen.hex", chk.text);

    // Ikinci bir kontrolcu yalnizca kare 1'i dosyaya dokmek icin (kontrolu chk yapar)
    vga_checker #(
        .FONT_FILE    ("quartus/font8x16.hex"),
        .BLINK_FRAMES (1),
        .CHECK        (0),
        .DUMP_FRAME   (1),
        .DUMP_FILE    ("sim/build/spi_frame.ppm")
    ) dump1 (
        .clk (clk), .enable (rst_n), .hs (vga_hs), .vs (vga_vs),
        .r (vga_r[0]), .g (vga_g[0]), .b (vga_b[0]), .pattern_mode (1'b1)
    );

    integer errors = 0;
    reg     led_d;
    integer led_clks, led_toggles;
    reg [7:0] q;
    integer i, polls;

    initial begin
        led_d = 1'b1; led_clks = 0; led_toggles = 0;
    end

    always @(posedge clk) begin
        if (buzzer !== dut.BUZZER_OFF) begin
            errors = errors + 1;
            if (errors <= 20) $display("  HATA t=%0t: buzzer = %b, beklenen %b", $time, buzzer, dut.BUZZER_OFF);
        end
        if (irq_check && key_irq !== exp_irq) begin
            errors = errors + 1;
            if (errors <= 20) $display("  HATA t=%0t: key_irq = %b, beklenen %b", $time, key_irq, exp_irq);
        end
        if (dut.rst_sync_n) begin
            led_clks = led_clks + 1;
            if (led !== led_d) begin
                if (led_toggles > 0 && led_clks != HB_HALF) begin
                    errors = errors + 1;
                    if (errors <= 20)
                        $display("  HATA t=%0t: LED yari periyodu %0d clk, beklenen %0d", $time, led_clks, HB_HALF);
                end
                led_toggles = led_toggles + 1;
                led_clks = 0;
            end
            led_d = led;
        end
    end

    // --- SPI master
    task spi_begin;
        begin
            #7;
            nss = 1'b0;
            #(SPI_HALF);
        end
    endtask

    task spi_xfer;
        input [7:0] d;
        integer b;
        begin
            for (b = 7; b >= 0; b = b - 1) begin
                mosi = d[b];
                #(SPI_HALF);
                q[b] = miso;
                sck  = 1'b1;
                #(SPI_HALF);
                sck  = 1'b0;
            end
        end
    endtask

    task spi_end;
        begin
            #(SPI_HALF);
            nss = 1'b1;
            #(SPI_HALF + 100);
        end
    endtask

    // --- PS/2 klavye modeli: bir cerceve (12,5 kHz)
    task ps2_send;
        input [7:0] d;
        reg [10:0] f;
        integer k;
        begin
            f = {1'b1, ~(^d), d, 1'b0};        // bitis, tek parite, veri, baslangic
            for (k = 0; k < 11; k = k + 1) begin
                ps2_data = f[k];
                #20000; ps2_clk = 1'b0;
                #40000; ps2_clk = 1'b1;
                #20000;
            end
            ps2_data = 1'b1;
            #40000;
        end
    endtask

    // Yazilacak metin: "TermOS SPI"
    reg [8*10:1] msg;

    initial begin
        msg = "TermOS SPI";

        // Reset sirasinda cikislar
        repeat (5) @(posedge clk);
        #1;
        if (vga_hs !== 1'b1 || vga_vs !== 1'b1 || {vga_r, vga_g, vga_b} !== 3'b000 || led !== 1'b1) begin
            errors = errors + 1;
            $display("  HATA: reset'te cikislar hs=%b vs=%b rgb=%b led=%b",
                     vga_hs, vga_vs, {vga_r, vga_g, vga_b}, led);
        end
        if (miso !== 1'bz) begin
            errors = errors + 1;
            $display("  HATA: NSS pasifken MISO = %b, beklenen z", miso);
        end
        @(negedge clk);
        rst_n = 1'b1;

        // ---- Kare 0: acilis ekrani
        wait (chk.frames == 1);

        // ---- Dusey bosluktayiz (33 satir ~ 1 ms): SPI komutlari
        // CLEAR 0x17 (mavi zemin, beyaz yazi)
        spi_begin; spi_xfer(8'h03); spi_xfer(8'h17); spi_end;
        // STATUS: hemen ardindan mesgul olmali
        spi_begin; spi_xfer(8'h07); spi_xfer(8'h00); spi_end;
        if (q !== 8'hD4) begin
            errors = errors + 1;
            $display("  HATA: CLEAR'dan hemen sonra STATUS = %h, beklenen D4", q);
        end
        // mesgul biti inene kadar sorgula
        polls = 0;
        while (q[7] && polls < 200) begin
            spi_begin; spi_xfer(8'h07); spi_xfer(8'h00); spi_end;
            polls = polls + 1;
        end
        if (q !== 8'h54) begin
            errors = errors + 1;
            $display("  HATA: bosta STATUS = %h, beklenen 54 (%0d sorgu)", q, polls);
        end
        // WRITE (10, 5) attr 0x4E (kirmizi zemin, sari yazi) "TermOS SPI"
        spi_begin; spi_xfer(8'h02); spi_xfer(8'd10); spi_xfer(8'd5); spi_xfer(8'h4E); spi_xfer(8'd10);
        for (i = 10; i >= 1; i = i - 1) spi_xfer(msg[i*8 -: 8]);
        spi_end;
        // PUTC_AT (0, 0) 'X' attr 0x70: SCROLL 2 ile ekrandan cikacak
        spi_begin; spi_xfer(8'h01); spi_xfer(8'd0); spi_xfer(8'd0); spi_xfer(8'h58); spi_xfer(8'h70); spi_end;
        // PUTC_AT (79, 29) dolu blok attr 0x02: SCROLL 2 ile (79, 27)'ye cikacak
        spi_begin; spi_xfer(8'h01); spi_xfer(8'd79); spi_xfer(8'd29); spi_xfer(8'hDB); spi_xfer(8'h02); spi_end;
        // SCROLL 2
        spi_begin; spi_xfer(8'h04); spi_xfer(8'd2); spi_end;
        // CURSOR (3, 4) sabit
        spi_begin; spi_xfer(8'h05); spi_xfer(8'd3); spi_xfer(8'd4); spi_xfer(8'd1); spi_end;

        // ---- Beklenen ekran (bellek adresiyle; elle hesaplanir)
        for (i = 0; i < 2400; i = i + 1) chk.text[i] = {8'h17, 8'h20};         // CLEAR
        for (i = 0; i < 10; i = i + 1)                                         // WRITE: bellek satiri 5
            chk.text[5 * 80 + 10 + i] = {8'h4E, msg[(10 - i) * 8 -: 8]};
        chk.text[29 * 80 + 79] = {8'h02, 8'hDB};                               // PUTC_AT (79, 29)
        // 'X' (bellek satiri 0) SCROLL ile temizlenen satirda kaldi: {0x17, bosluk}
        // SCROLL 2: ofset 2; bellek satirlari 0 ve 1 CLEAR rengiyle temizlendi (zaten oyle)
        chk.exp_scroll   = 2;
        chk.exp_cur_x    = 3;
        chk.exp_cur_y    = 4;
        chk.exp_cur_mode = 1;

        if (chk.frames != 1) begin
            errors = errors + 1;
            $display("  HATA: SPI komutlari dusey bosluga sigmadi (kare %0d)", chk.frames);
        end

        // ---- Kare 1: komutlarin sonucu
        wait (chk.frames == 2);
        @(negedge clk);
        btn_test_n   = 1'b0;
        pattern_mode = 1'b1;

        // ---- Kare 2: renk cubuklari
        wait (chk.frames == 3);
        @(negedge clk);
        btn_test_n   = 1'b1;
        pattern_mode = 1'b0;
        // imleci yanip sonen moda al: CURSOR (3, 4) mod 2
        spi_begin; spi_xfer(8'h05); spi_xfer(8'd3); spi_xfer(8'd4); spi_xfer(8'd2); spi_end;
        chk.exp_cur_mode = 2;

        // ---- PS/2 -> FIFO -> SPI: 'A' bas (1C), birak (F0 1C)
        irq_check = 1'b0;
        ps2_send(8'h1C);
        #1000;
        exp_irq = 1'b1; irq_check = 1'b1;       // ilk koddan sonra key_irq = 1 ve oyle kalir
        ps2_send(8'hF0);
        ps2_send(8'h1C);
        #1000;
        // baska bir komut tusu tuketmez (CURSOR ayni degerlerle), STATUS da tuketmez
        spi_begin; spi_xfer(8'h05); spi_xfer(8'd3); spi_xfer(8'd4); spi_xfer(8'd2); spi_end;
        spi_begin; spi_xfer(8'h07); spi_xfer(8'h00); spi_end;
        if (q !== 8'h54) begin errors = errors + 1; $display("  HATA: tus beklerken STATUS = %h", q); end
        // NOP'larla oku: 1C, F0, 1C, sonra bos (00)
        spi_begin;
        spi_xfer(8'h00); if (q !== 8'h1C) begin errors = errors + 1; $display("  HATA: 1. tus = %h, beklenen 1c", q); end
        spi_xfer(8'h00); if (q !== 8'hF0) begin errors = errors + 1; $display("  HATA: 2. tus = %h, beklenen f0", q); end
        irq_check = 1'b0;                       // son tus okunurken key_irq duser
        spi_xfer(8'h00); if (q !== 8'h1C) begin errors = errors + 1; $display("  HATA: 3. tus = %h, beklenen 1c", q); end
        exp_irq = 1'b0;
        spi_xfer(8'h00); if (q !== 8'h00) begin errors = errors + 1; $display("  HATA: bos FIFO = %h, beklenen 00", q); end
        irq_check = 1'b1;
        spi_end;

        // ---- Kare 3 ve 4: yanip sonen imlec (her karede durum degistirir)
        wait (chk.frames == 5);
        @(posedge clk);

        if (led_toggles < 100) begin
            errors = errors + 1;
            $display("  HATA: LED yalnizca %0d kez degisti", led_toggles);
        end

        errors = errors + chk.errors;
        $display("top_tb: %0d kare, %0d kontrol, %0d STATUS sorgusu, %0d LED degisimi, %0d hata",
                 chk.frames, chk.checks, polls, led_toggles, errors);
        if (errors == 0 && chk.frames == 5) $display("PASS: top_tb");
        else                                $display("FAIL: top_tb");
        $finish;
    end

    initial begin
        #(9 * FRAME_CLKS * 20);
        $display("FAIL: top_tb (zaman asimi, %0d kare)", chk.frames);
        $finish;
    end

endmodule
