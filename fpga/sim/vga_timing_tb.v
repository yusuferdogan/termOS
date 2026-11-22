// vga_timing_tb.v — vga_timing icin kendini kontrol eden testbench
//
// Iki tam kare boyunca, DUT'un sayaclarindan bagimsiz olarak saat cevrimi
// sayarak sunlari kontrol eder (1 piksel = 2 saat cevrimi):
//   - satir uzunlugu 800 piksel, hsync darbesi 96 piksel, negatif polarite
//   - kare uzunlugu 525 satir, vsync darbesi 2 satir, negatif polarite
//   - satir basina 640 gorunur piksel, kare basina 480 gorunur satir
//   - senkron kenarlarinin beklenen x / y konumlari (on/arka bosluklar)
//   - pix_en her cevrimde degisiyor
// Sonunda PASS ya da FAIL yazdirir.

`timescale 1ns / 1ps

module vga_timing_tb;

    localparam CLK_PER_PIX   = 2;
    localparam LINE_CLKS     = 800 * CLK_PER_PIX;          // 1600
    localparam HS_LOW_CLKS   = 96  * CLK_PER_PIX;          // 192
    localparam VIS_CLKS      = 640 * CLK_PER_PIX;          // 1280
    localparam FRAME_LINES   = 525;
    localparam VIS_LINES     = 480;
    localparam VS_LOW_CLKS   = 2 * LINE_CLKS;              // 3200
    localparam FRAME_CLKS    = FRAME_LINES * LINE_CLKS;    // 840000
    localparam FRAMES        = 2;

    reg clk = 1'b0;
    reg rst_n = 1'b0;
    always #10 clk = ~clk;    // 50 MHz

    wire       pix_en, hsync, vsync, visible;
    wire [9:0] x, y;

    vga_timing dut (
        .clk_50m (clk),
        .rst_n   (rst_n),
        .pix_en  (pix_en),
        .hsync   (hsync),
        .vsync   (vsync),
        .visible (visible),
        .x       (x),
        .y       (y)
    );

    integer errors = 0;
    integer checks = 0;

    task check;
        input         cond;
        input [8*40:1] name;
        input integer got;
        input integer expected;
        begin
            checks = checks + 1;
            if (!cond) begin
                errors = errors + 1;
                if (errors <= 20)
                    $display("  HATA t=%0t: %0s = %0d, beklenen %0d (x=%0d y=%0d)",
                             $time, name, got, expected, x, y);
            end
        end
    endtask

    // Onceki cevrimdeki degerler
    reg hs_d, vs_d, pe_d;
    reg have_prev;

    integer line_clks, hs_low, vis_clks;
    integer hs_falls, hs_pulses;
    integer lines_in_frame, vis_lines, frame_clks, vs_low;
    integer vs_falls, frames_checked;

    initial begin
        hs_d = 1'b1; vs_d = 1'b1; pe_d = 1'b0; have_prev = 1'b0;
        line_clks = 0; hs_low = 0; vis_clks = 0;
        hs_falls = 0; hs_pulses = 0;
        lines_in_frame = 0; vis_lines = 0; frame_clks = 0; vs_low = 0;
        vs_falls = 0; frames_checked = 0;
    end

    always @(posedge clk) begin
        if (rst_n) begin
            // --- pix_en her cevrimde degismeli
            if (have_prev)
                check(pix_en !== pe_d, "pix_en degisimi", pix_en, !pe_d);

            // --- gorunur alan x/y sinirlari icinde olmali
            if (visible)
                check((x < 640) && (y < 480), "gorunur alanda x", x, 639);

            line_clks  = line_clks + 1;
            frame_clks = frame_clks + 1;
            if (visible) vis_clks = vis_clks + 1;

            // --- hsync dusen kenar: satir sonu olcumleri
            if (hs_d && !hsync) begin
                if (hs_falls > 0)
                    check(line_clks == LINE_CLKS, "satir uzunlugu (clk)", line_clks, LINE_CLKS);
                check(x == 656, "hsync dusen kenar x", x, 656);
                // Bu satirin gorunur kismi ya tam 640 piksel ya da hic yok
                if (vis_clks == VIS_CLKS)
                    vis_lines = vis_lines + 1;
                else
                    check(vis_clks == 0, "satirdaki gorunur clk", vis_clks, 0);
                vis_clks       = 0;
                line_clks      = 0;
                hs_low         = 0;
                hs_falls       = hs_falls + 1;
                lines_in_frame = lines_in_frame + 1;
            end
            if (!hsync) hs_low = hs_low + 1;

            // --- hsync yukselen kenar: darbe genisligi
            if (!hs_d && hsync && hs_falls > 0) begin
                check(hs_low == HS_LOW_CLKS, "hsync darbesi (clk)", hs_low, HS_LOW_CLKS);
                check(x == 752, "hsync yukselen kenar x", x, 752);
                hs_pulses = hs_pulses + 1;
            end

            // --- vsync dusen kenar: kare sonu olcumleri
            if (vs_d && !vsync) begin
                check(y == 490, "vsync dusen kenar y", y, 490);
                check(x == 0,   "vsync dusen kenar x", x, 0);
                if (vs_falls > 0) begin
                    check(lines_in_frame == FRAME_LINES, "karedeki satir", lines_in_frame, FRAME_LINES);
                    check(vis_lines == VIS_LINES, "gorunur satir", vis_lines, VIS_LINES);
                    check(frame_clks == FRAME_CLKS, "kare uzunlugu (clk)", frame_clks, FRAME_CLKS);
                    frames_checked = frames_checked + 1;
                end
                lines_in_frame = 0;
                vis_lines      = 0;
                frame_clks     = 0;
                vs_low         = 0;
                vs_falls       = vs_falls + 1;
            end
            if (!vsync) vs_low = vs_low + 1;

            // --- vsync yukselen kenar: darbe genisligi
            if (!vs_d && vsync && vs_falls > 0) begin
                check(vs_low == VS_LOW_CLKS, "vsync darbesi (clk)", vs_low, VS_LOW_CLKS);
                check(y == 492, "vsync yukselen kenar y", y, 492);
            end

            hs_d      = hsync;
            vs_d      = vsync;
            pe_d      = pix_en;
            have_prev = 1'b1;
        end
    end

    // Reset sonrasi ilk durum: sayaclar sifir, senkronlar pasif (1)
    initial begin
        repeat (5) @(posedge clk);
        #1;
        check(x == 0 && y == 0, "reset'te x", x, 0);
        check(hsync === 1'b1 && vsync === 1'b1, "reset'te hsync", hsync, 1);
        check(visible === 1'b1, "reset'te visible", visible, 1);
        @(negedge clk);
        rst_n = 1'b1;

        wait (frames_checked == FRAMES);
        @(posedge clk);

        $display("vga_timing_tb: %0d kare, %0d satir darbesi, %0d kontrol, %0d hata",
                 frames_checked, hs_pulses, checks, errors);
        if (errors == 0 && hs_pulses >= FRAMES * FRAME_LINES)
            $display("PASS: vga_timing_tb");
        else
            $display("FAIL: vga_timing_tb");
        $finish;
    end

    // Zaman asimi: 4 kare suresi
    initial begin
        #(4 * FRAME_CLKS * 20);
        $display("FAIL: vga_timing_tb (zaman asimi, %0d kare olculdu)", frames_checked);
        $finish;
    end

endmodule
