// gfx_raster_tb.v — gfx_fifo + gfx_raster icin kendini kontrol eden testbench
//
// Komutlar FIFO'ya yazilir; rasterizer'in yazma portu burada iki tampon
// modeline (buf0 / buf1) ve piksel basina yazma sayacina (cnt) islenir.
// Beklenen goruntu BAGIMSIZ referans modellerle hesaplanir:
//   - ucgen: her piksel icin kenar fonksiyonlari CARPMAYLA hesaplanir (DUT
//     carpma kullanmaz, yuruyerek bulur) + top-left kurali
//   - eksenlere paralel dikdortgen: iki ucgene bolunur; cizilen kume tam olarak
//     [x0, x1) x [y0, y1) olmali ve her piksel TAM BIR KEZ yazilmali
//     (top-left kuralinin tanimi; referans ucgen modelinden bagimsiz)
//   - cizgi: yatay / dikey / 45 derece icin acik piksel kumesi; genel cizgide
//     uc noktalar, piksel sayisi = max(dx, dy) + 1, her adimda komsuluk
//
// Senaryolar:
//   1. GFX_CLEAR: 19200 pikselin hepsi
//   2. Ucgenler: elle secilmis (iki yon, dejenere, kirpilan, ekran disi) + 300 rastgele
//   3. Dikdortgenler: 60 rastgele, kosegenin iki yonu
//   4. Ortak kenarli rastgele ucgen ciftleri: hicbir piksel iki kez yazilmaz
//   5. Cizgiler: ozel durumlar + 300 rastgele
//   6. SWAP: vsync'e kadar bekler, sonra oteki tampona cizilir
//   7. FIFO: onaylanmayan (iptal edilen) komut islenmez; dolu FIFO

`timescale 1ns / 1ps

module gfx_raster_tb;

    localparam W = 160;
    localparam H = 120;
    localparam N = W * H;

    reg clk = 1'b0;
    reg rst_n = 1'b0;
    always #10 clk = ~clk;

    reg        wr = 1'b0, wr_commit = 1'b0, wr_abort = 1'b0;
    reg  [7:0] wr_data = 8'd0;
    wire       wr_full, half_full, empty, fifo_rd;
    wire [7:0] fifo_data;
    reg        vsync_start = 1'b0;
    wire       front, we, busy, swap_pending;
    wire [14:0] waddr;
    wire [3:0]  wdata;

    gfx_fifo u_fifo (
        .clk_50m (clk), .rst_n (rst_n),
        .wr (wr), .wr_data (wr_data), .wr_commit (wr_commit), .wr_abort (wr_abort),
        .wr_full (wr_full), .half_full (half_full),
        .rd (fifo_rd), .rd_data (fifo_data), .empty (empty)
    );

    gfx_raster dut (
        .clk_50m (clk), .rst_n (rst_n),
        .fifo_empty (empty), .fifo_rd (fifo_rd), .fifo_data (fifo_data),
        .vsync_start (vsync_start), .front (front),
        .we (we), .waddr (waddr), .wdata (wdata),
        .busy (busy), .swap_pending (swap_pending)
    );

    // ------------------------------------------------------------------
    // Tampon modeli
    // ------------------------------------------------------------------
    reg [3:0] buf0 [0:N-1];
    reg [3:0] buf1 [0:N-1];
    integer   cnt  [0:N-1];
    integer   writes = 0;
    integer   bad_addr = 0;

    always @(posedge clk) begin
        if (we) begin
            writes = writes + 1;
            if (waddr >= N) begin
                bad_addr = bad_addr + 1;
            end else begin
                if (front) buf0[waddr] = wdata;         // cizilen tampon = gosterilmeyen
                else       buf1[waddr] = wdata;
                cnt[waddr] = cnt[waddr] + 1;
            end
        end
    end

    integer errors = 0;
    integer checks = 0;
    integer seed = 20261202;
    integer i, j, k, n;

    task fail;
        input [8*40:1] what;
        input integer  p0, p1, p2;
        begin
            errors = errors + 1;
            if (errors <= 25)
                $display("  HATA t=%0t: %0s (%0d, %0d, %0d)", $time, what, p0, p1, p2);
        end
    endtask

    function [3:0] back_pixel;
        input integer x, y;
        begin
            back_pixel = front ? buf0[y * W + x] : buf1[y * W + x];
        end
    endfunction

    task clear_counts;
        integer q;
        begin
            for (q = 0; q < N; q = q + 1) cnt[q] = 0;
        end
    endtask

    // ------------------------------------------------------------------
    // FIFO'ya komut yazma
    // ------------------------------------------------------------------
    task push;
        input [7:0] b;
        input       last;
        begin
            @(negedge clk);
            wr = 1'b1; wr_data = b; wr_commit = last;
            @(negedge clk);
            wr = 1'b0; wr_commit = 1'b0;
        end
    endtask

    task wait_idle;
        integer t;
        begin
            t = 0;
            @(negedge clk);
            while (busy && t < 200000) begin
                @(negedge clk);
                t = t + 1;
            end
            if (busy) fail("rasterizer bitmedi", t, 0, 0);
        end
    endtask

    task cmd_clear;
        input [3:0] c;
        begin
            push(8'h11, 1'b0); push({4'd0, c}, 1'b1);
        end
    endtask

    task cmd_line;
        input integer ax, ay, bx, by;
        input [3:0]   c;
        begin
            push(8'h12, 1'b0); push(ax[7:0], 1'b0); push(ay[7:0], 1'b0);
            push(bx[7:0], 1'b0); push(by[7:0], 1'b0); push({4'd0, c}, 1'b1);
        end
    endtask

    task cmd_tri;
        input integer ax, ay, bx, by, cx, cy;
        input [3:0]   c;
        begin
            push(8'h13, 1'b0); push(ax[7:0], 1'b0); push(ay[7:0], 1'b0);
            push(bx[7:0], 1'b0); push(by[7:0], 1'b0);
            push(cx[7:0], 1'b0); push(cy[7:0], 1'b0); push({4'd0, c}, 1'b1);
        end
    endtask

    // ------------------------------------------------------------------
    // Referans: nokta ucgenin icinde mi (carpmayla; top-left kurali)
    // ------------------------------------------------------------------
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
        input integer ax, ay, bx, by, cx, cy, x, y;
        integer area;
        begin
            area = (bx - ax) * (cy - ay) - (by - ay) * (cx - ax);
            if (area == 0)
                tri_in = 0;
            else if (area > 0)
                tri_in = edge_in(ax, ay, bx, by, x, y) && edge_in(bx, by, cx, cy, x, y) && edge_in(cx, cy, ax, ay, x, y);
            else
                tri_in = edge_in(ax, ay, cx, cy, x, y) && edge_in(cx, cy, bx, by, x, y) && edge_in(bx, by, ax, ay, x, y);
        end
    endfunction

    // Bir ucgen ciz ve butun ekrani referansla karsilastir.
    task check_tri;
        input integer ax, ay, bx, by, cx, cy;
        integer x, y, want, bad;
        begin
            cmd_clear(4'd0);
            wait_idle;
            clear_counts;
            cmd_tri(ax, ay, bx, by, cx, cy, 4'd5);
            wait_idle;
            bad = 0;
            for (y = 0; y < H; y = y + 1)
                for (x = 0; x < W; x = x + 1) begin
                    want = tri_in(ax, ay, bx, by, cx, cy, x, y);
                    if ((back_pixel(x, y) == 4'd5) != (want != 0)) begin
                        if (bad == 0) fail("ucgen pikseli yanlis", x, y, want);
                        bad = bad + 1;
                    end
                    if (cnt[y * W + x] > 1) begin
                        if (bad == 0) fail("piksel iki kez yazildi", x, y, cnt[y * W + x]);
                        bad = bad + 1;
                    end
                end
            checks = checks + 1;
            if (bad != 0 && errors <= 25)
                $display("    ucgen (%0d,%0d) (%0d,%0d) (%0d,%0d): %0d yanlis piksel", ax, ay, bx, by, cx, cy, bad);
        end
    endtask

    // Dikdortgen [xa, xb) x [ya, yb): iki ucgen, kosegen yonu diag'a gore.
    task check_rect;
        input integer xa, ya, xb, yb;
        input integer diag;
        integer x, y, want, bad;
        begin
            cmd_clear(4'd0);
            wait_idle;
            clear_counts;
            if (diag) begin
                cmd_tri(xa, ya, xb, ya, xb, yb, 4'd3);
                cmd_tri(xb, yb, xa, yb, xa, ya, 4'd3);          // ters sirada verilmis kose
            end else begin
                cmd_tri(xa, ya, xb, ya, xa, yb, 4'd3);
                cmd_tri(xa, yb, xb, ya, xb, yb, 4'd3);
            end
            wait_idle;
            bad = 0;
            for (y = 0; y < H; y = y + 1)
                for (x = 0; x < W; x = x + 1) begin
                    want = (x >= xa && x < xb && y >= ya && y < yb) ? 1 : 0;
                    if (cnt[y * W + x] != want) begin
                        if (bad == 0) fail("dikdortgen: yazma sayisi", x, y, cnt[y * W + x]);
                        bad = bad + 1;
                    end
                end
            checks = checks + 1;
        end
    endtask

    // Cizgi: uc noktalar, sayi, komsuluk. Ekranin icinde kalan cizgiler icin.
    integer lw_n;
    integer lw_x [0:511];
    integer lw_y [0:511];
    always @(posedge clk) begin
        if (we && lw_n < 512) begin
            lw_x[lw_n] = waddr % W;
            lw_y[lw_n] = waddr / W;
            lw_n = lw_n + 1;
        end
    end

    function integer iabs;
        input integer v;
        begin
            iabs = (v < 0) ? -v : v;
        end
    endfunction

    task check_line;
        input integer ax, ay, bx, by;
        integer dx, dy, want_n, q, sx, sy, ex, ey;
        begin
            @(negedge clk);
            lw_n = 0;
            cmd_line(ax, ay, bx, by, 4'd6);
            wait_idle;
            dx = iabs(bx - ax);
            dy = iabs(by - ay);
            want_n = ((dx > dy) ? dx : dy) + 1;
            checks = checks + 1;
            if (lw_n != want_n) fail("cizgi piksel sayisi", lw_n, want_n, 0);
            else begin
                if (lw_x[0] != ax || lw_y[0] != ay) fail("cizgi baslangici", lw_x[0], lw_y[0], 0);
                if (lw_x[lw_n - 1] != bx || lw_y[lw_n - 1] != by) fail("cizgi sonu", lw_x[lw_n - 1], lw_y[lw_n - 1], 0);
                sx = (bx >= ax) ? 1 : -1;
                sy = (by >= ay) ? 1 : -1;
                for (q = 1; q < lw_n; q = q + 1) begin
                    ex = (lw_x[q] - lw_x[q - 1]) * sx;      // her adim 0 ya da 1, hep ayni yone
                    ey = (lw_y[q] - lw_y[q - 1]) * sy;
                    if (ex < 0 || ex > 1 || ey < 0 || ey > 1 || (ex == 0 && ey == 0))
                        fail("cizgi adimi", q, lw_x[q], lw_y[q]);
                    // ideal dogrudan sapma yarim pikseli gecmez: |dy*(x-ax) - dx*(y-ay)| * 2 <= max(dx, dy)
                    if (2 * iabs(dy * (lw_x[q] - ax) * sx - dx * (lw_y[q] - ay) * sy) > ((dx > dy) ? dx : dy))
                        fail("cizgi dogrudan sapti", q, lw_x[q], lw_y[q]);
                end
            end
        end
    endtask

    integer ax, ay, bx, by, cx, cy, dx_, dy_;
    integer w0;

    initial begin
        for (i = 0; i < N; i = i + 1) begin
            buf0[i] = 4'hF; buf1[i] = 4'hF; cnt[i] = 0;
        end
        lw_n = 0;
        repeat (4) @(posedge clk);
        rst_n = 1'b1;
        repeat (2) @(posedge clk);

        if (busy !== 1'b0 || front !== 1'b0 || swap_pending !== 1'b0 || empty !== 1'b1)
            fail("reset sonrasi durum", busy, front, swap_pending);

        // ---- 1. GFX_CLEAR
        cmd_clear(4'd9);
        @(negedge clk); @(negedge clk);
        if (!busy) fail("CLEAR sirasinda busy 0", 0, 0, 0);
        wait_idle;
        n = 0;
        for (i = 0; i < N; i = i + 1) if (buf1[i] !== 4'd9 || cnt[i] != 1) n = n + 1;
        checks = checks + 1;
        if (n != 0) fail("CLEAR: yanlis piksel sayisi", n, 0, 0);
        if (buf0[0] !== 4'hF) fail("CLEAR on tampona yazdi", 0, 0, 0);

        // ---- 2. Ucgenler
        check_tri(10, 10, 100, 20, 40, 90);             // saat yonu
        check_tri(10, 10, 40, 90, 100, 20);             // ters yon: ayni ucgen
        check_tri(0, 0, 159, 0, 0, 119);                // ekranin yarisi
        check_tri(159, 119, 159, 0, 0, 119);
        check_tri(50, 50, 50, 50, 50, 50);              // nokta
        check_tri(10, 10, 20, 20, 30, 30);              // dogru parcasi (dejenere)
        check_tri(10, 30, 50, 30, 90, 30);              // yatay dejenere
        check_tri(20, 20, 21, 20, 20, 21);              // tek piksel
        check_tri(100, 60, 250, 60, 100, 200);          // sag ve alt kirpilir
        check_tri(200, 10, 250, 10, 220, 100);          // tamamen sagda
        check_tri(10, 130, 100, 130, 50, 255);          // tamamen altta
        check_tri(0, 0, 255, 0, 0, 255);                // ekrani orter
        check_tri(80, 0, 159, 119, 0, 119);
        check_tri(5, 60, 155, 61, 5, 62);               // cok ince
        check_tri(80, 5, 81, 115, 79, 115);
        for (k = 0; k < 300; k = k + 1) begin
            if (k % 4 == 0) begin                       // bazilari ekran disina tasar
                ax = $urandom(seed) % 256; ay = $urandom(seed) % 256;
                bx = $urandom(seed) % 256; by = $urandom(seed) % 256;
                cx = $urandom(seed) % 256; cy = $urandom(seed) % 256;
            end else if (k % 4 == 1) begin              // kucuk ucgenler: kenar durumlari sik
                ax = $urandom(seed) % 150; ay = $urandom(seed) % 110;
                bx = ax + $urandom(seed) % 10; by = ay + $urandom(seed) % 10;
                cx = ax + $urandom(seed) % 10; cy = ay + $urandom(seed) % 10;
            end else begin
                ax = $urandom(seed) % 160; ay = $urandom(seed) % 120;
                bx = $urandom(seed) % 160; by = $urandom(seed) % 120;
                cx = $urandom(seed) % 160; cy = $urandom(seed) % 120;
            end
            check_tri(ax, ay, bx, by, cx, cy);
        end

        // ---- 3. Dikdortgenler (top-left kuralinin bagimsiz denetimi)
        check_rect(0, 0, 159, 119, 0);
        check_rect(10, 10, 11, 11, 1);
        check_rect(30, 40, 31, 100, 0);
        for (k = 0; k < 60; k = k + 1) begin
            ax = $urandom(seed) % 150; ay = $urandom(seed) % 110;
            bx = ax + 1 + $urandom(seed) % (159 - ax);
            by = ay + 1 + $urandom(seed) % (119 - ay);
            check_rect(ax, ay, bx, by, k % 2);
        end

        // ---- 4. Ortak kenarli ucgen ciftleri: hicbir piksel iki kez yazilmaz, ortak kenarda bosluk kalmaz
        for (k = 0; k < 100; k = k + 1) begin
            ax = $urandom(seed) % 160; ay = $urandom(seed) % 120;
            bx = $urandom(seed) % 160; by = $urandom(seed) % 120;
            cx = $urandom(seed) % 160; cy = $urandom(seed) % 120;
            dx_ = $urandom(seed) % 160; dy_ = $urandom(seed) % 120;
            // c ve d, a-b dogrusunun AYRI yanlarindaysa iki ucgen yalnizca a-b kenarini paylasir
            if (((bx - ax) * (cy - ay) - (by - ay) * (cx - ax)) * ((bx - ax) * (dy_ - ay) - (by - ay) * (dx_ - ax)) < 0) begin
                cmd_clear(4'd0);
                wait_idle;
                clear_counts;
                cmd_tri(ax, ay, bx, by, cx, cy, 4'd2);
                cmd_tri(bx, by, ax, ay, dx_, dy_, 4'd4);
                wait_idle;
                n = 0;
                for (i = 0; i < N; i = i + 1) begin
                    if (cnt[i] > 1) n = n + 1;
                    // ortak kenarin ustundeki piksel iki ucgenden TAM BIRINE ait olmali
                    if ((by - ay) * ((i % W) - ax) == (bx - ax) * ((i / W) - ay) &&
                        (i % W) > ((ax < bx) ? ax : bx) && (i % W) < ((ax > bx) ? ax : bx) &&
                        cnt[i] != 1)
                        n = n + 1;
                end
                checks = checks + 1;
                if (n != 0) fail("ortak kenar: cift / eksik piksel", n, ax, ay);
            end
        end

        // ---- 5. Cizgiler
        cmd_clear(4'd0);
        wait_idle;
        check_line(0, 0, 159, 0);
        check_line(159, 119, 0, 119);
        check_line(0, 0, 0, 119);
        check_line(159, 119, 159, 0);
        check_line(0, 0, 119, 119);
        check_line(119, 0, 0, 119);
        check_line(77, 33, 77, 33);                     // tek nokta
        check_line(10, 10, 11, 10);
        check_line(0, 0, 159, 119);
        check_line(159, 0, 0, 119);
        check_line(3, 100, 150, 101);
        check_line(100, 3, 101, 118);
        for (k = 0; k < 300; k = k + 1)
            check_line($urandom(seed) % 160, $urandom(seed) % 120, $urandom(seed) % 160, $urandom(seed) % 120);
        // yatay cizginin pikselleri tam olarak o satirda
        cmd_clear(4'd0);
        wait_idle;
        cmd_line(20, 50, 60, 50, 4'd7);
        wait_idle;
        n = 0;
        for (i = 0; i < N; i = i + 1)
            if ((back_pixel(i % W, i / W) == 4'd7) != ((i / W) == 50 && (i % W) >= 20 && (i % W) <= 60)) n = n + 1;
        checks = checks + 1;
        if (n != 0) fail("yatay cizgi kumesi", n, 0, 0);
        // ekran disina tasan cizgi: icerideki kisim cizilir, adres hic tasmaz
        w0 = writes;
        cmd_line(150, 110, 250, 210, 4'd7);
        wait_idle;
        checks = checks + 1;
        if (writes - w0 != 10) fail("kirpilan cizgi yazma sayisi", writes - w0, 10, 0);
        w0 = writes;
        cmd_line(200, 200, 255, 130, 4'd7);             // tamamen disarida
        wait_idle;
        if (writes != w0) fail("ekran disi cizgi yazdi", writes - w0, 0, 0);

        // ---- 6. SWAP
        cmd_clear(4'd1);
        wait_idle;
        if (front !== 1'b0) fail("SWAP'tan once front", front, 0, 0);
        push(8'h14, 1'b1);
        cmd_clear(4'd2);                                // SWAP'tan sonra islenmeli
        repeat (40) @(negedge clk);
        checks = checks + 1;
        if (swap_pending !== 1'b1 || busy !== 1'b1 || front !== 1'b0) fail("SWAP beklemiyor", swap_pending, busy, front);
        w0 = writes;
        repeat (500) @(negedge clk);
        if (writes != w0) fail("SWAP beklerken cizim yapildi", writes - w0, 0, 0);
        vsync_start = 1'b1;
        @(negedge clk);
        vsync_start = 1'b0;
        @(negedge clk);
        if (front !== 1'b1 || swap_pending !== 1'b0) fail("vsync'te SWAP olmadi", front, swap_pending, 0);
        wait_idle;
        n = 0;
        for (i = 0; i < N; i = i + 1) if (buf1[i] !== 4'd1 || buf0[i] !== 4'd2) n = n + 1;
        checks = checks + 1;
        if (n != 0) fail("SWAP sonrasi tamponlar", n, 0, 0);
        vsync_start = 1'b1;                             // bekleyen SWAP yokken vsync: hicbir sey olmaz
        @(negedge clk);
        vsync_start = 1'b0;
        @(negedge clk);
        if (front !== 1'b1) fail("SWAP'siz vsync front'u degistirdi", front, 0, 0);
        push(8'h14, 1'b1);
        repeat (10) @(negedge clk);
        vsync_start = 1'b1;
        @(negedge clk);
        vsync_start = 1'b0;
        wait_idle;
        if (front !== 1'b0) fail("ikinci SWAP", front, 0, 0);

        // ---- 7. FIFO: onay ve iptal
        w0 = writes;
        push(8'h11, 1'b0);                              // onaylanmamis CLEAR
        repeat (20) @(negedge clk);
        checks = checks + 1;
        if (!empty || busy) fail("onaysiz bayt okuyucuya gorundu", empty, busy, 0);
        @(negedge clk);
        wr_abort = 1'b1;
        @(negedge clk);
        wr_abort = 1'b0;
        cmd_line(5, 5, 9, 5, 4'd3);                     // iptalden sonra gelen komut saglam islenir
        wait_idle;
        if (writes - w0 != 5) fail("iptal sonrasi komut", writes - w0, 5, 0);
        // dolu FIFO: SWAP bekletirken 256 bayt doldur
        push(8'h14, 1'b1);
        repeat (10) @(negedge clk);
        n = 0;
        while (!wr_full && n < 400) begin
            push(8'h14, 1'b0);
            n = n + 1;
        end
        checks = checks + 1;
        if (n != 256 || !half_full) fail("FIFO dolulugu", n, half_full, 0);
        push(8'h14, 1'b0);                              // dolu: yok sayilir
        @(negedge clk);
        wr_abort = 1'b1;
        @(negedge clk);
        wr_abort = 1'b0;
        @(negedge clk);
        if (wr_full || half_full || !empty) fail("iptal FIFO'yu bosaltmadi", wr_full, half_full, empty);
        vsync_start = 1'b1;
        @(negedge clk);
        vsync_start = 1'b0;
        wait_idle;
        if (front !== 1'b1) fail("son SWAP", front, 0, 0);

        if (bad_addr != 0) fail("tampon disi adrese yazma", bad_addr, 0, 0);

        $display("gfx_raster_tb: %0d kontrol, %0d piksel yazmasi, %0d hata", checks, writes, errors);
        if (errors == 0) $display("PASS: gfx_raster_tb");
        else             $display("FAIL: gfx_raster_tb");
        $finish;
    end

    initial begin
        #2_000_000_000;
        $display("FAIL: gfx_raster_tb (zaman asimi)");
        $finish;
    end

endmodule
