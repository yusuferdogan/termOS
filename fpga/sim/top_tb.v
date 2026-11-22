// top_tb.v — top (Asama 1 test deseni) icin kendini kontrol eden testbench
//
// Bir tam karenin HER saat cevriminde, top'un VGA cikislarini bagimsiz bir
// referans modelle karsilastirir:
//   - renk: gorunur alanda cerceve beyaz, icerisi x/80'e gore 8 cubuk;
//           gorunur alan disinda siyah
//   - vga_hs / vga_vs: zamanlama sinyallerinin 1 cevrim gecikmis hali
//     (renk ile ayni gecikme)
//   - buzzer: her zaman BUZZER_OFF seviyesinde (reset sirasinda da)
//   - led: HEARTBEAT_HALF cevrimde bir degisiyor
// Sonunda PASS ya da FAIL yazdirir.

`timescale 1ns / 1ps

module top_tb;

    localparam HB_HALF    = 1000;
    localparam FRAME_CLKS = 525 * 800 * 2;

    reg clk = 1'b0;
    reg rst_n = 1'b0;
    always #10 clk = ~clk;

    wire vga_hs, vga_vs, buzzer, led;
    wire [0:0] vga_r, vga_g, vga_b;

    top #(
        .COLOR_BITS     (1),
        .HEARTBEAT_HALF (HB_HALF)
    ) dut (   // BUZZER_OFF: top.v'deki varsayilan deger sinanir
        .clk_50m (clk),
        .rst_n   (rst_n),
        .vga_hs  (vga_hs),
        .vga_vs  (vga_vs),
        .vga_r   (vga_r),
        .vga_g   (vga_g),
        .vga_b   (vga_b),
        .buzzer  (buzzer),
        .led     (led)
    );

    // DUT ic sinyalleri (yalnizca konum bilgisi icin)
    wire [9:0] x       = dut.u_timing.x;
    wire [9:0] y       = dut.u_timing.y;
    wire       visible = dut.u_timing.visible;
    wire       hsync   = dut.u_timing.hsync;
    wire       vsync   = dut.u_timing.vsync;
    wire       running = dut.rst_sync_n;

    // Referans model: {r, g, b}. Cubuk numarasi bolme ile hesaplanir (DUT
    // karsilastirma zinciri kullaniyor; iki yontem birbirinden bagimsiz).
    function [2:0] ref_rgb;
        input [9:0] px;
        input [9:0] py;
        input       vis;
        integer     bar;
        begin
            if (!vis)
                ref_rgb = 3'b000;
            else if (px < 4 || px >= 636 || py < 4 || py >= 476)
                ref_rgb = 3'b111;                    // beyaz cerceve
            else begin
                bar = px / 80;
                case (bar)
                    0: ref_rgb = 3'b111;             // beyaz
                    1: ref_rgb = 3'b110;             // sari
                    2: ref_rgb = 3'b011;             // camgobegi
                    3: ref_rgb = 3'b010;             // yesil
                    4: ref_rgb = 3'b101;             // mor
                    5: ref_rgb = 3'b100;             // kirmizi
                    6: ref_rgb = 3'b001;             // mavi
                    default: ref_rgb = 3'b000;       // siyah
                endcase
            end
        end
    endfunction

    integer errors = 0;
    integer checks = 0;
    integer vis_checked = 0;
    integer color_seen [0:7];
    integer i;

    // Bir onceki cevrimde ornekleneen beklenen degerler
    reg [2:0] exp_rgb;
    reg       exp_hs, exp_vs, exp_vis;
    reg [9:0] exp_x, exp_y;
    reg       exp_valid;

    reg       vs_d;
    integer   vs_falls;
    reg       measuring;

    reg       led_d;
    integer   led_clks, led_toggles;

    initial begin
        exp_valid = 1'b0; vs_d = 1'b1; vs_falls = 0; measuring = 1'b0;
        led_d = 1'b1; led_clks = 0; led_toggles = 0;
        for (i = 0; i < 8; i = i + 1) color_seen[i] = 0;
    end

    always @(posedge clk) begin
        // --- buzzer hicbir zaman pasif seviyeden ayrilmamali
        checks = checks + 1;
        if (buzzer !== dut.BUZZER_OFF) begin
            errors = errors + 1;
            if (errors <= 20) $display("  HATA t=%0t: buzzer = %b, beklenen %b", $time, buzzer, dut.BUZZER_OFF);
        end

        if (running) begin
            // --- cikislar, bir onceki cevrimin beklenen degerleriyle eslesmeli
            if (exp_valid && measuring) begin
                checks = checks + 1;
                if ({vga_r, vga_g, vga_b} !== exp_rgb || vga_hs !== exp_hs || vga_vs !== exp_vs) begin
                    errors = errors + 1;
                    if (errors <= 20)
                        $display("  HATA t=%0t: (x=%0d y=%0d) rgb=%b hs=%b vs=%b, beklenen rgb=%b hs=%b vs=%b",
                                 $time, exp_x, exp_y, {vga_r, vga_g, vga_b}, vga_hs, vga_vs,
                                 exp_rgb, exp_hs, exp_vs);
                end
                if (exp_vis) begin
                    vis_checked = vis_checked + 1;
                    color_seen[exp_rgb] = color_seen[exp_rgb] + 1;
                end
            end

            // --- kare sayimi: ilk vsync dusen kenarindan sonraki tam kareyi olc
            if (vs_d && !vsync) begin
                vs_falls = vs_falls + 1;
                measuring = (vs_falls == 1);
            end
            vs_d = vsync;

            exp_rgb   = ref_rgb(x, y, visible);
            exp_hs    = hsync;
            exp_vs    = vsync;
            exp_vis   = visible;
            exp_x     = x;
            exp_y     = y;
            exp_valid = 1'b1;

            // --- LED periyodu
            led_clks = led_clks + 1;
            if (led !== led_d) begin
                if (led_toggles > 0) begin
                    checks = checks + 1;
                    if (led_clks != HB_HALF) begin
                        errors = errors + 1;
                        if (errors <= 20)
                            $display("  HATA t=%0t: LED yari periyodu %0d clk, beklenen %0d",
                                     $time, led_clks, HB_HALF);
                    end
                end
                led_toggles = led_toggles + 1;
                led_clks = 0;
            end
            led_d = led;
        end
    end

    initial begin
        // Reset sirasinda cikislar: senkronlar pasif, renk siyah, LED sonuk
        repeat (5) @(posedge clk);
        #1;
        if (vga_hs !== 1'b1 || vga_vs !== 1'b1 || {vga_r, vga_g, vga_b} !== 3'b000 || led !== 1'b1) begin
            errors = errors + 1;
            $display("  HATA: reset'te cikislar hs=%b vs=%b rgb=%b led=%b",
                     vga_hs, vga_vs, {vga_r, vga_g, vga_b}, led);
        end
        @(negedge clk);
        rst_n = 1'b1;

        wait (vs_falls == 2);
        @(posedge clk);

        // Bir karede 640x480 gorunur piksel, her biri 2 saat cevrimi
        checks = checks + 1;
        if (vis_checked != 640 * 480 * 2) begin
            errors = errors + 1;
            $display("  HATA: kontrol edilen gorunur cevrim %0d, beklenen %0d", vis_checked, 640 * 480 * 2);
        end
        // 8 rengin hepsi gorulmus olmali
        for (i = 0; i < 8; i = i + 1) begin
            checks = checks + 1;
            if (color_seen[i] == 0) begin
                errors = errors + 1;
                $display("  HATA: rgb=%b rengi hic gorulmedi", i[2:0]);
            end
        end
        checks = checks + 1;
        if (led_toggles < 100) begin
            errors = errors + 1;
            $display("  HATA: LED yalnizca %0d kez degisti", led_toggles);
        end

        $display("top_tb: %0d kontrol, %0d gorunur cevrim, %0d LED degisimi, %0d hata",
                 checks, vis_checked, led_toggles, errors);
        if (errors == 0)
            $display("PASS: top_tb");
        else
            $display("FAIL: top_tb");
        $finish;
    end

    initial begin
        #(4 * FRAME_CLKS * 20);
        $display("FAIL: top_tb (zaman asimi)");
        $finish;
    end

endmodule
