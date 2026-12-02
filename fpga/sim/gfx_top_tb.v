// gfx_top_tb.v — grafik modu icin uctan uca, kendini kontrol eden testbench
//
// SPI pinlerinden grafik komutlari gonderilir; sonuc yalnizca VGA pinlerinden
// (hs, vs, r, g, b) okunur. Bir kare 640 x 480 piksel olarak yakalanir ve
// burada BAGIMSIZ hesaplanan beklenen goruntuyle karsilastirilir:
//   beklenen piksel (px, py) = model[(py / 4) * 160 + px / 4]   (4 x 4 buyutme)
// Model: GFX_CLEAR -> tek renk; TRI -> carpmayla hesaplanan kenar fonksiyonlari
// (DUT carpma kullanmaz); yatay LINE -> acik piksel kumesi.
//
// Adimlar:
//   1. Mod 0 (acilis): metin ekrani gorunur; grafik komutlari gonderilir ama
//      SWAP'a kadar hicbir sey degismez
//   2. GFX_MODE 1 + SWAP: cizilen goruntu ekranda (mavi zemin, kirmizi ucgen,
//      yesil cizgi). GFX_STATUS: SWAP beklerken bit 1, sonra 0
//   3. Cift tampon: SWAP'siz GFX_CLEAR ekrani DEGISTIRMEZ
//   4. SWAP: yeni goruntu gelir (beyaz zemin + ucgen)
//   5. GFX_MODE 2: bosluk olmayan hucreler grafigin ustunde, bosluklar saydam
//   6. GFX_MODE 0: yalnizca metin
// Kareler PPM olarak dokulur (sim/build/gfx_frame.ppm: adim 5).

`timescale 1ns / 1ps

module gfx_top_tb;

    localparam FRAME_CLKS = 525 * 800 * 2;
    localparam SPI_HALF   = 83;         // ~6 MHz
    localparam GW = 160, GH = 120;

    reg clk = 1'b0;
    reg rst_n = 1'b0;
    always #10 clk = ~clk;

    reg  sck = 1'b0, mosi = 1'b0, nss = 1'b1;
    wire miso, key_irq;
    wire vga_hs, vga_vs, buzzer, led;
    wire [0:0] vga_r, vga_g, vga_b;

    top #(
        .COLOR_BITS     (1),
        .HEARTBEAT_HALF (1000),
        .FONT_FILE      ("quartus/font8x16.hex"),
        .TEXT_FILE      ("quartus/bootscreen.hex"),
        .BLINK_FRAMES   (1)
    ) dut (
        .clk_50m    (clk),
        .rst_n      (rst_n),
        .btn_test_n (1'b1),
        .spi_sck    (sck),
        .spi_mosi   (mosi),
        .spi_nss    (nss),
        .spi_miso   (miso),
        .key_irq    (key_irq),
        .ps2_clk    (1'b1),
        .ps2_data   (1'b1),
        .vga_hs     (vga_hs),
        .vga_vs     (vga_vs),
        .vga_r      (vga_r),
        .vga_g      (vga_g),
        .vga_b      (vga_b),
        .buzzer     (buzzer),
        .led        (led)
    );

    // ------------------------------------------------------------------
    // Kare yakalama (vga_checker ile ayni zamanlama modeli)
    // ------------------------------------------------------------------
    localparam BACK_PORCH_CLKS = 96;
    localparam VISIBLE_CLKS    = 1280;
    localparam V_BACK_LINES    = 33;

    reg [2:0] cap [0:640*480-1];
    reg       hs_d = 1'b1, vs_d = 1'b1;
    reg       synced = 1'b0, have_hs = 1'b0;
    integer   n = 0, c = 0;
    integer   frames = 0;
    integer   blank_errors = 0, pair_errors = 0;
    integer   cx, cy;

    always @(posedge clk) begin
        if (rst_n) begin
            if (!hs_d && vga_hs) begin
                if (synced) begin
                    have_hs = 1'b1;
                    n = n + 1;
                end
                c = 0;
            end else begin
                c = c + 1;
            end
            if (!vs_d && vga_vs) begin
                if (synced) frames = frames + 1;
                synced = 1'b1;
                n = 0;
            end
            if (synced && have_hs) begin
                if (n >= V_BACK_LINES && n < V_BACK_LINES + 480 &&
                    c >= BACK_PORCH_CLKS && c < BACK_PORCH_CLKS + VISIBLE_CLKS) begin
                    cx = (c - BACK_PORCH_CLKS) / 2;
                    cy = n - V_BACK_LINES;
                    if ((c - BACK_PORCH_CLKS) % 2 == 0)
                        cap[cy * 640 + cx] = {vga_r, vga_g, vga_b};
                    else if (cap[cy * 640 + cx] !== {vga_r, vga_g, vga_b})
                        pair_errors = pair_errors + 1;      // bir piksel 2 cevrim surer
                end else if ({vga_r, vga_g, vga_b} !== 3'b000) begin
                    blank_errors = blank_errors + 1;        // bosluklarda siyah
                end
            end
            hs_d = vga_hs;
            vs_d = vga_vs;
        end
    end

    // ------------------------------------------------------------------
    // Beklenen goruntu
    // ------------------------------------------------------------------
    reg [3:0]  model [0:GW*GH-1];
    reg [7:0]  font  [0:4095];
    reg [15:0] text  [0:2399];
    initial $readmemh("quartus/font8x16.hex", font);

    integer errors = 0;
    integer checks = 0;
    reg [7:0] q;
    integer i, k, polls;

    function edge_in;
        input integer xa, ya, xb, yb, x, y;
        integer A, B, E;
        begin
            A = ya - yb;
            B = xb - xa;
            E = A * (x - xa) + B * (y - ya);
            edge_in = (E > 0) || (E == 0 && (A > 0 || (A == 0 && B > 0)));
        end
    endfunction

    function tri_in;
        input integer ax, ay, bx, by, cx_, cy_, x, y;
        integer area;
        begin
            area = (bx - ax) * (cy_ - ay) - (by - ay) * (cx_ - ax);
            if (area == 0)
                tri_in = 0;
            else if (area > 0)
                tri_in = edge_in(ax, ay, bx, by, x, y) && edge_in(bx, by, cx_, cy_, x, y) && edge_in(cx_, cy_, ax, ay, x, y);
            else
                tri_in = edge_in(ax, ay, cx_, cy_, x, y) && edge_in(cx_, cy_, bx, by, x, y) && edge_in(bx, by, ax, ay, x, y);
        end
    endfunction

    task m_clear;
        input [3:0] col;
        integer p;
        begin
            for (p = 0; p < GW * GH; p = p + 1) model[p] = col;
        end
    endtask

    task m_tri;
        input integer ax, ay, bx, by, cx_, cy_;
        input [3:0]   col;
        integer x, y;
        begin
            for (y = 0; y < GH; y = y + 1)
                for (x = 0; x < GW; x = x + 1)
                    if (tri_in(ax, ay, bx, by, cx_, cy_, x, y)) model[y * GW + x] = col;
        end
    endtask

    task m_hline;
        input integer xa, xb, y;
        input [3:0]   col;
        integer x;
        begin
            for (x = xa; x <= xb; x = x + 1) model[y * GW + x] = col;
        end
    endtask

    // Beklenen piksel. mode: 0 metin, 1 grafik, 2 bindirme
    function [2:0] expect_pixel;
        input integer mode, px, py;
        reg [15:0] cellw;
        reg [7:0]  bits;
        reg [2:0]  t, g;
        begin
            cellw = text[(py / 16) * 80 + (px / 8)];
            bits  = font[{cellw[7:0], 4'd0} + (py % 16)];
            t     = bits[7 - (px % 8)] ? cellw[10:8] : cellw[14:12];
            g     = model[(py / 4) * GW + (px / 4)];
            if (mode == 0)      expect_pixel = t;
            else if (mode == 1) expect_pixel = g;
            else                expect_pixel = (cellw[7:0] != 8'h20) ? t : g;
        end
    endfunction

    task compare;
        input [8*40:1] what;
        input integer  mode;
        integer px, py, bad;
        reg [2:0] want;
        begin
            bad = 0;
            for (py = 0; py < 480; py = py + 1)
                for (px = 0; px < 640; px = px + 1) begin
                    want = expect_pixel(mode, px, py);
                    if (cap[py * 640 + px] !== want) begin
                        if (bad < 3)
                            $display("  HATA %0s: piksel (%0d,%0d) = %b, beklenen %b", what, px, py, cap[py * 640 + px], want);
                        bad = bad + 1;
                    end
                end
            checks = checks + 640 * 480;
            if (bad != 0) begin
                errors = errors + 1;
                $display("  HATA %0s: %0d yanlis piksel (kare %0d)", what, bad, frames);
            end
        end
    endtask

    task dump;
        input [8*40:1] name;
        integer fd, p;
        begin
            fd = $fopen(name, "w");
            $fwrite(fd, "P3\n640 480\n1\n");
            for (p = 0; p < 640 * 480; p = p + 1)
                $fwrite(fd, "%0d %0d %0d\n", cap[p][2], cap[p][1], cap[p][0]);
            $fclose(fd);
        end
    endtask

    // Tam bir kare yakala: bir kare basini bekle, o karenin bitmesini bekle
    task grab;
        integer f;
        begin
            f = frames;
            wait (frames == f + 1);
            wait (frames == f + 2);
            @(negedge clk);
        end
    endtask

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

    task gfx_status;
        begin
            spi_begin; spi_xfer(8'h15); spi_xfer(8'h00); spi_end;
        end
    endtask

    task s_tri;
        input integer ax, ay, bx, by, cx_, cy_;
        input [3:0]   col;
        begin
            spi_begin; spi_xfer(8'h13);
            spi_xfer(ax[7:0]); spi_xfer(ay[7:0]); spi_xfer(bx[7:0]); spi_xfer(by[7:0]);
            spi_xfer(cx_[7:0]); spi_xfer(cy_[7:0]); spi_xfer({4'd0, col});
            spi_end;
        end
    endtask

    reg [8*3:1] msg;

    initial begin
        msg = "FPS";
        $readmemh("quartus/bootscreen.hex", text);
        m_clear(4'd0);
        repeat (5) @(posedge clk);
        @(negedge clk);
        rst_n = 1'b1;

        // ---- 1. Mod 0: acilis ekrani; grafik cizilir ama gorunmez
        wait (frames == 1);
        spi_begin; spi_xfer(8'h11); spi_xfer(8'h01); spi_end;                   // GFX_CLEAR mavi
        s_tri(10, 10, 100, 20, 40, 90, 4'd4);                                   // kirmizi ucgen
        spi_begin; spi_xfer(8'h12); spi_xfer(8'd0); spi_xfer(8'd119);
        spi_xfer(8'd159); spi_xfer(8'd119); spi_xfer(8'h02); spi_end;           // yesil alt cizgi
        gfx_status;
        checks = checks + 1;
        if (q[1] !== 1'b0) begin errors = errors + 1; $display("  HATA: SWAP gonderilmeden bekleyen SWAP (%h)", q); end
        polls = 0;
        while (q[2] && polls < 500) begin
            gfx_status;
            polls = polls + 1;
        end
        checks = checks + 1;
        if (q !== 8'h00) begin errors = errors + 1; $display("  HATA: cizim bitince GFX_STATUS = %h", q); end
        grab;
        compare("mod 0, SWAP'tan once", 0);

        // ---- 2. GFX_MODE 1 + SWAP
        spi_begin; spi_xfer(8'h14); spi_end;
        gfx_status;
        checks = checks + 1;
        if (q !== 8'h06) begin errors = errors + 1; $display("  HATA: SWAP beklerken GFX_STATUS = %h, beklenen 06", q); end
        spi_begin; spi_xfer(8'h10); spi_xfer(8'd1); spi_end;
        m_clear(4'd1);
        m_tri(10, 10, 100, 20, 40, 90, 4'd4);
        m_hline(0, 159, 119, 4'd2);
        grab;
        gfx_status;
        checks = checks + 1;
        if (q !== 8'h00) begin errors = errors + 1; $display("  HATA: SWAP'tan sonra GFX_STATUS = %h", q); end
        grab;
        compare("mod 1, ilk goruntu", 1);

        // ---- 3. Cift tampon: SWAP'siz cizim gorunmez
        spi_begin; spi_xfer(8'h11); spi_xfer(8'h07); spi_end;                   // arka tampon beyaz
        s_tri(159, 0, 159, 119, 60, 60, 4'd5);                                  // mor ucgen
        grab;
        compare("SWAP'siz cizim gorunmemeli", 1);

        // ---- 4. SWAP: yeni goruntu
        spi_begin; spi_xfer(8'h14); spi_end;
        m_clear(4'd7);
        m_tri(159, 0, 159, 119, 60, 60, 4'd5);
        grab;
        grab;
        compare("mod 1, ikinci goruntu", 1);

        // ---- 5. Mod 2: metin bindirme (ekran once bosaltilir, sonra "FPS" yazilir)
        spi_begin; spi_xfer(8'h03); spi_xfer(8'h07); spi_end;
        spi_begin; spi_xfer(8'h07); spi_xfer(8'h00); spi_end;
        while (q[7]) begin
            spi_begin; spi_xfer(8'h07); spi_xfer(8'h00); spi_end;
        end
        spi_begin; spi_xfer(8'h02); spi_xfer(8'd2); spi_xfer(8'd1); spi_xfer(8'h1E); spi_xfer(8'd3);
        spi_xfer(msg[24:17]); spi_xfer(msg[16:9]); spi_xfer(msg[8:1]); spi_end;
        spi_begin; spi_xfer(8'h10); spi_xfer(8'd2); spi_end;
        for (i = 0; i < 2400; i = i + 1) text[i] = {8'h07, 8'h20};
        text[1 * 80 + 2] = {8'h1E, msg[24:17]};
        text[1 * 80 + 3] = {8'h1E, msg[16:9]};
        text[1 * 80 + 4] = {8'h1E, msg[8:1]};
        grab;
        compare("mod 2, bindirme", 2);
        dump("sim/build/gfx_frame.ppm");

        // ---- 6. Mod 0: yalnizca metin
        spi_begin; spi_xfer(8'h10); spi_xfer(8'd0); spi_end;
        grab;
        compare("mod 0'a donus", 0);

        checks = checks + 2;
        if (blank_errors != 0) begin errors = errors + 1; $display("  HATA: bosluklarda %0d renkli cevrim", blank_errors); end
        if (pair_errors != 0)  begin errors = errors + 1; $display("  HATA: %0d piksel 2 cevrim sabit kalmadi", pair_errors); end

        $display("gfx_top_tb: %0d kare, %0d kontrol, %0d GFX_STATUS sorgusu, %0d hata", frames, checks, polls, errors);
        if (errors == 0) $display("PASS: gfx_top_tb");
        else             $display("FAIL: gfx_top_tb");
        $finish;
    end

    initial begin
        #(20 * FRAME_CLKS * 20);
        $display("FAIL: gfx_top_tb (zaman asimi, %0d kare)", frames);
        $finish;
    end

endmodule
