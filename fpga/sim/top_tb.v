// top_tb.v — top (Asama 2: metin modu) icin kendini kontrol eden testbench
//
// top'un VGA cikislari, vga_checker'daki monitor modeliyle (yalnizca hs/vs/rgb
// kullanarak) piksel piksel karsilastirilir:
//   Kare 0: metin modu, acilis ekrani (bootscreen.hex). PPM dosyasina dokulur.
//   Kare 1: test butonu basili -> renk cubuklari + beyaz cerceve.
//   Kare 2: buton birakildi -> yine metin modu.
// Ayrica:
//   - buzzer her zaman BUZZER_OFF seviyesinde (reset sirasinda da)
//   - led HEARTBEAT_HALF cevrimde bir degisiyor
//   - reset sirasinda cikislar: senkronlar pasif (1), renk siyah, LED sonuk

`timescale 1ns / 1ps

module top_tb;

    localparam HB_HALF    = 1000;
    localparam FRAME_CLKS = 525 * 800 * 2;

    reg clk = 1'b0;
    reg rst_n = 1'b0;
    reg btn_test_n = 1'b1;
    always #10 clk = ~clk;

    wire vga_hs, vga_vs, buzzer, led;
    wire [0:0] vga_r, vga_g, vga_b;

    top #(
        .COLOR_BITS     (1),
        .HEARTBEAT_HALF (HB_HALF),
        .FONT_FILE      ("quartus/font8x16.hex"),
        .TEXT_FILE      ("quartus/bootscreen.hex")
    ) dut (   // BUZZER_OFF: top.v'deki varsayilan deger sinanir
        .clk_50m    (clk),
        .rst_n      (rst_n),
        .btn_test_n (btn_test_n),
        .vga_hs     (vga_hs),
        .vga_vs     (vga_vs),
        .vga_r      (vga_r),
        .vga_g      (vga_g),
        .vga_b      (vga_b),
        .buzzer     (buzzer),
        .led        (led)
    );

    reg pattern_mode = 1'b0;

    vga_checker #(
        .FONT_FILE  ("quartus/font8x16.hex"),
        .DUMP_FRAME (0),
        .DUMP_FILE  ("sim/build/boot_frame.ppm")
    ) chk (
        .clk (clk), .enable (rst_n), .hs (vga_hs), .vs (vga_vs),
        .r (vga_r[0]), .g (vga_g[0]), .b (vga_b[0]), .pattern_mode (pattern_mode)
    );

    initial $readmemh("quartus/bootscreen.hex", chk.text);

    integer errors = 0;
    reg     led_d;
    integer led_clks, led_toggles;

    initial begin
        led_d = 1'b1; led_clks = 0; led_toggles = 0;
    end

    always @(posedge clk) begin
        // --- buzzer hicbir zaman pasif seviyeden ayrilmamali
        if (buzzer !== dut.BUZZER_OFF) begin
            errors = errors + 1;
            if (errors <= 20) $display("  HATA t=%0t: buzzer = %b, beklenen %b", $time, buzzer, dut.BUZZER_OFF);
        end
        // --- LED periyodu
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

    initial begin
        // Reset sirasinda cikislar
        repeat (5) @(posedge clk);
        #1;
        if (vga_hs !== 1'b1 || vga_vs !== 1'b1 || {vga_r, vga_g, vga_b} !== 3'b000 || led !== 1'b1) begin
            errors = errors + 1;
            $display("  HATA: reset'te cikislar hs=%b vs=%b rgb=%b led=%b",
                     vga_hs, vga_vs, {vga_r, vga_g, vga_b}, led);
        end
        @(negedge clk);
        rst_n = 1'b1;

        // Kare 0: metin modu
        wait (chk.frames == 1);
        // Dusey bosluktayiz: test butonuna bas
        @(negedge clk);
        btn_test_n   = 1'b0;
        pattern_mode = 1'b1;

        // Kare 1: renk cubuklari
        wait (chk.frames == 2);
        @(negedge clk);
        btn_test_n   = 1'b1;
        pattern_mode = 1'b0;

        // Kare 2: yine metin modu
        wait (chk.frames == 3);
        @(posedge clk);

        if (led_toggles < 100) begin
            errors = errors + 1;
            $display("  HATA: LED yalnizca %0d kez degisti", led_toggles);
        end

        errors = errors + chk.errors;
        $display("top_tb: %0d kare, %0d kontrol, %0d LED degisimi, %0d hata",
                 chk.frames, chk.checks, led_toggles, errors);
        if (errors == 0 && chk.frames == 3) $display("PASS: top_tb");
        else                                $display("FAIL: top_tb");
        $finish;
    end

    initial begin
        #(6 * FRAME_CLKS * 20);
        $display("FAIL: top_tb (zaman asimi, %0d kare)", chk.frames);
        $finish;
    end

endmodule
