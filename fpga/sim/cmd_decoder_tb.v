// cmd_decoder_tb.v — cmd_decoder icin kendini kontrol eden testbench
//
// spi_slave + cmd_decoder + text_ram birlikte calistirilir. Bir SPI master
// modeli komutlari bit bit gonderir; her komut ayni anda testbench'teki
// BAGIMSIZ bir referans modele (mantiksal 80x30 ekran dizisi) uygulanir.
// Sonra bellegin tamami (2400 hucre) mantiksal gorunum uzerinden modelle
// karsilastirilir: bellek[((y + scroll_offset) mod 30) * 80 + x] == model[y][x].
//
// Butun senaryolar iki hizda kosulur: SCK = 1 MHz ve ~6 MHz.
//
// Senaryolar:
//   1. STATUS: bosta 0x54; cevap bir sonraki baytta; sonraki baytta tus bayti
//   2. NOP akisi: MISO'da tus bayti
//   3. PUTC_AT: koseler, orta; gecersiz x / y yok sayilir
//   4. WRITE: normal, satir sonunda kirpma, len = 0, len = 80, gecersiz y
//   5. CLEAR: tum ekran; hemen ardindan STATUS mesgul (0xD4), sonra bosta
//   6. FILL_RECT: icte, kirpilan, w = 0 / h = 0, gecersiz baslangic
//   7. SCROLL: 1, 5, 0, ofsetin 30'u asip sarmasi, n >= 30; scroll'dan sonra
//      mantiksal koordinatla yazma
//   8. CURSOR: gecerli, gecersiz x / y / mode
//   9. Yarim komut: NSS arguman ortasinda yukselir -> hicbir sey degismez
//  10. Bilinmeyen opcode: NSS yukselene kadar her sey yutulur
//  11. Tek cercevede birden fazla komut
//      (len = 0 olan WRITE'in ve WRITE verisinin hemen ardindan gelen komut dahil)
//  12. Mesgulken gelen FILL_RECT yok sayilir (yalnizca 6 MHz'de sinanabilir)
//  13. 300 rastgele komut (gecersiz ve sinir disi argumanlar dahil)
//  14. Grafik komutlari (gfx_fifo ile birlikte): GFX_MODE; GFX_CLEAR / LINE /
//      TRI / SWAP baytlarinin FIFO'ya aynen girmesi; yarim komutun FIFO'ya hic
//      girmemesi; GFX_STATUS cevabi (ve tus tuketmemesi); dolu FIFO'da komutun
//      tumden atilmasi; metin ekraninin bunlardan etkilenmemesi

`timescale 1ns / 1ps

module cmd_decoder_tb;

    reg clk = 1'b0;
    reg rst_n = 1'b0;
    always #10 clk = ~clk;

    reg  sck = 1'b0, mosi = 1'b0, nss = 1'b1;
    wire miso;

    wire [7:0]  rx_byte, tx_byte;
    wire        rx_valid, active, frame_end;
    reg  [7:0]  key_byte = 8'h00;
    reg         key_valid = 1'b0;
    wire        key_pop;
    wire        tx_load;
    integer     pops = 0;
    always @(posedge clk) if (key_pop) pops = pops + 1;

    spi_slave u_spi (
        .clk_50m (clk), .rst_n (rst_n),
        .spi_sck (sck), .spi_mosi (mosi), .spi_nss (nss), .spi_miso (miso),
        .rx_byte (rx_byte), .rx_valid (rx_valid), .tx_byte (tx_byte), .tx_load (tx_load),
        .active (active), .frame_end (frame_end)
    );

    wire        ram_we;
    wire [11:0] ram_waddr;
    wire [15:0] ram_wdata;
    wire [4:0]  scroll_offset;
    wire [6:0]  cursor_x;
    wire [4:0]  cursor_y;
    wire [1:0]  cursor_mode;
    wire        busy;
    wire [1:0]  gfx_mode;
    wire        gfx_wr, gfx_commit, gfx_abort, gfx_full, gfx_half, g_empty;
    wire [7:0]  gfx_wdata, g_rdata;
    reg         g_rd = 1'b0, g_swap = 1'b0, g_busy = 1'b0;
    reg  [7:0]  gq [0:511];         // FIFO'dan okunan baytlar
    integer     gn;

    cmd_decoder dut (
        .clk_50m (clk), .rst_n (rst_n),
        .rx_valid (rx_valid), .rx_byte (rx_byte), .frame_end (frame_end),
        .tx_byte (tx_byte), .tx_load (tx_load),
        .key_byte (key_byte), .key_valid (key_valid), .key_pop (key_pop),
        .ram_we (ram_we), .ram_waddr (ram_waddr), .ram_wdata (ram_wdata),
        .scroll_offset (scroll_offset),
        .cursor_x (cursor_x), .cursor_y (cursor_y), .cursor_mode (cursor_mode),
        .busy (busy),
        .gfx_mode (gfx_mode),
        .gfx_wr (gfx_wr), .gfx_wdata (gfx_wdata), .gfx_commit (gfx_commit), .gfx_abort (gfx_abort),
        .gfx_full (gfx_full), .gfx_half (gfx_half),
        .gfx_swap_pending (g_swap), .gfx_busy (g_busy)
    );

    // Komut FIFO'su gercek modul; okuyan taraf (rasterizer) burada testbench'tir
    gfx_fifo u_gfx_fifo (
        .clk_50m (clk), .rst_n (rst_n),
        .wr (gfx_wr), .wr_data (gfx_wdata), .wr_commit (gfx_commit), .wr_abort (gfx_abort),
        .wr_full (gfx_full), .half_full (gfx_half),
        .rd (g_rd), .rd_data (g_rdata), .empty (g_empty)
    );

    wire [15:0] ram_rdata;
    text_ram #(.INIT_FILE("quartus/bootscreen.hex")) u_ram (
        .clk_50m (clk), .we (ram_we), .waddr (ram_waddr), .wdata (ram_wdata),
        .raddr (12'd0), .rdata (ram_rdata)
    );

    // ------------------------------------------------------------------
    // Referans model: mantiksal ekran
    // ------------------------------------------------------------------
    reg [15:0] scr [0:2399];        // scr[y * 80 + x] = {attr, karakter}
    reg [7:0]  m_fill_attr;
    integer    m_cx, m_cy, m_cm;

    reg [7:0]  wbuf [0:255];        // WRITE verisi

    integer errors = 0;
    integer checks = 0;
    integer commands = 0;
    integer half;                   // SCK yarim periyodu, ns
    reg [7:0] q;                    // master'in MISO'dan okudugu son bayt
    integer seed;
    integer i, j;

    task fail;
        input [8*56:1] what;
        input integer  got;
        input integer  want;
        begin
            errors = errors + 1;
            if (errors <= 25)
                $display("  HATA t=%0t (%0d ns): %0s = %0h, beklenen %0h", $time, half, what, got, want);
        end
    endtask

    // --- model islemleri
    task m_putc;
        input integer x, y;
        input [7:0] ch, attr;
        begin
            if (x < 80 && y < 30) scr[y * 80 + x] = {attr, ch};
        end
    endtask

    task m_write;
        input integer x, y;
        input [7:0] attr;
        input integer len;
        integer k;
        begin
            for (k = 0; k < len; k = k + 1)
                if (x + k < 80 && y < 30) scr[y * 80 + x + k] = {attr, wbuf[k]};
        end
    endtask

    task m_clear;
        input [7:0] attr;
        integer k;
        begin
            for (k = 0; k < 2400; k = k + 1) scr[k] = {attr, 8'h20};
            m_fill_attr = attr;
        end
    endtask

    task m_scroll;
        input integer n;
        integer k;
        begin
            if (n >= 30) begin
                for (k = 0; k < 2400; k = k + 1) scr[k] = {m_fill_attr, 8'h20};
            end else if (n > 0) begin
                for (k = 0; k < (30 - n) * 80; k = k + 1) scr[k] = scr[k + n * 80];
                for (k = (30 - n) * 80; k < 2400; k = k + 1) scr[k] = {m_fill_attr, 8'h20};
            end
        end
    endtask

    task m_cursor;
        input integer x, y, mode;
        begin
            if (x < 80 && y < 30 && mode < 3) begin
                m_cx = x; m_cy = y; m_cm = mode;
            end
        end
    endtask

    task m_fill;
        input integer x, y, w, h;
        input [7:0] ch, attr;
        integer xx, yy;
        begin
            if (x < 80 && y < 30)
                for (yy = y; yy < y + h && yy < 30; yy = yy + 1)
                    for (xx = x; xx < x + w && xx < 80; xx = xx + 1)
                        scr[yy * 80 + xx] = {attr, ch};
        end
    endtask

    // --- SPI master
    task spi_begin;
        begin
            #({$random(seed)} % 20);
            nss = 1'b0;
            #(half);
        end
    endtask

    task spi_xfer;
        input [7:0] d;
        integer b;
        begin
            for (b = 7; b >= 0; b = b - 1) begin
                mosi = d[b];
                #(half);
                q[b] = miso;
                sck  = 1'b1;
                #(half);
                sck  = 1'b0;
            end
        end
    endtask

    task spi_end;
        begin
            #(half);
            nss = 1'b1;
            #(half + 100);
        end
    endtask

    // --- bellek ve imlec karsilastirmasi
    task compare;
        input [8*40:1] where;
        integer x, y, phys, bad;
        begin
            repeat (4) @(posedge clk);      // son yazmanin bellege ulasmasini bekle
            bad = 0;
            for (y = 0; y < 30; y = y + 1)
                for (x = 0; x < 80; x = x + 1) begin
                    phys = ((y + scroll_offset) % 30) * 80 + x;
                    checks = checks + 1;
                    if (u_ram.mem[phys] !== scr[y * 80 + x]) begin
                        bad = bad + 1;
                        errors = errors + 1;
                        if (bad <= 3 && errors <= 25)
                            $display("  HATA t=%0t (%0d ns) [%0s]: hucre (%0d,%0d) = %h, beklenen %h",
                                     $time, half, where, x, y, u_ram.mem[phys], scr[y * 80 + x]);
                    end
                end
            checks = checks + 1;
            if (cursor_x != m_cx || cursor_y != m_cy || cursor_mode != m_cm) begin
                errors = errors + 1;
                if (errors <= 25)
                    $display("  HATA t=%0t [%0s]: imlec (%0d,%0d,%0d), beklenen (%0d,%0d,%0d)",
                             $time, where, cursor_x, cursor_y, cursor_mode, m_cx, m_cy, m_cm);
            end
        end
    endtask

    // STATUS'u SPI uzerinden sorgulayarak mesgul bitinin inmesini bekle
    task wait_idle_spi;
        integer guard;
        begin
            guard = 0;
            q = 8'hFF;
            while (q[7] && guard < 2000) begin
                spi_begin; spi_xfer(8'h07); spi_xfer(8'h00); spi_end;
                checks = checks + 1;
                if (q[6:0] !== 7'h54) fail("STATUS kimligi", q[6:0], 7'h54);
                guard = guard + 1;
            end
            if (guard >= 2000) fail("mesgul biti inmedi", 1, 0);
        end
    endtask

    // --- komut FIFO'sunu bosalt: gq[0..gn-1]
    task g_drain;
        begin
            gn = 0;
            @(negedge clk);
            while (!g_empty && gn < 512) begin
                g_rd = 1'b1;
                @(negedge clk);
                g_rd = 1'b0;
                gq[gn] = g_rdata;
                gn = gn + 1;
            end
        end
    endtask

    task g_expect;
        input integer idx;
        input [7:0]   want;
        begin
            checks = checks + 1;
            if (idx >= gn || gq[idx] !== want) fail("komut FIFO'su bayti", (idx < gn) ? gq[idx] : -1, want);
        end
    endtask

    // --- komut gondericiler (SPI + model)
    task s_putc;
        input integer x, y;
        input [7:0] ch, attr;
        begin
            spi_begin; spi_xfer(8'h01); spi_xfer(x); spi_xfer(y); spi_xfer(ch); spi_xfer(attr); spi_end;
            m_putc(x, y, ch, attr);
            commands = commands + 1;
        end
    endtask

    task s_write;       // veri wbuf[0..len-1]
        input integer x, y;
        input [7:0] attr;
        input integer len;
        integer k;
        begin
            spi_begin; spi_xfer(8'h02); spi_xfer(x); spi_xfer(y); spi_xfer(attr); spi_xfer(len);
            for (k = 0; k < len; k = k + 1) spi_xfer(wbuf[k]);
            spi_end;
            m_write(x, y, attr, len);
            commands = commands + 1;
        end
    endtask

    task s_clear;
        input [7:0] attr;
        begin
            spi_begin; spi_xfer(8'h03); spi_xfer(attr); spi_end;
            m_clear(attr);
            commands = commands + 1;
        end
    endtask

    task s_scroll;
        input integer n;
        begin
            spi_begin; spi_xfer(8'h04); spi_xfer(n); spi_end;
            m_scroll(n);
            commands = commands + 1;
        end
    endtask

    task s_cursor;
        input integer x, y, mode;
        begin
            spi_begin; spi_xfer(8'h05); spi_xfer(x); spi_xfer(y); spi_xfer(mode); spi_end;
            m_cursor(x, y, mode);
            commands = commands + 1;
        end
    endtask

    task s_fill;
        input integer x, y, w, h;
        input [7:0] ch, attr;
        begin
            spi_begin; spi_xfer(8'h06); spi_xfer(x); spi_xfer(y); spi_xfer(w); spi_xfer(h);
            spi_xfer(ch); spi_xfer(attr); spi_end;
            m_fill(x, y, w, h, ch, attr);
            commands = commands + 1;
        end
    endtask

    task fill_wbuf;     // wbuf'u 'A' + (k mod 26) + taban ile doldur
        input integer base;
        integer k;
        begin
            for (k = 0; k < 256; k = k + 1) wbuf[k] = 8'h41 + ((k + base) % 26);
        end
    endtask

    // ------------------------------------------------------------------
    // Senaryolar
    // ------------------------------------------------------------------
    integer op, rx, ry, rw, rh, rn, rlen;

    task run_suite;
        input integer half_ns;
        begin
            half = half_ns;

            // 1. STATUS: bosta 0x54, bir sonraki baytta; ardindan tus bayti.
            //    key_pop yalnizca "NOP gonderildi VE o baytta tus gitti" ise gelir:
            //    STATUS opcode'u NOP degil (pop yok), STATUS cevabinin gittigi
            //    bayt NOP ama giden sey tus degil (pop yok), ucuncu bayt NOP ve
            //    tus gitti (pop var).
            key_byte = 8'hA7; key_valid = 1'b1; pops = 0;
            spi_begin;
            spi_xfer(8'h07);
            checks = checks + 1; if (q !== 8'hA7) fail("STATUS baytinda MISO (tus)", q, 8'hA7);
            #100; checks = checks + 1; if (pops !== 0) fail("STATUS opcode'unda pop", pops, 0);
            spi_xfer(8'h00);
            checks = checks + 1; if (q !== 8'h54) fail("STATUS cevabi", q, 8'h54);
            #100; checks = checks + 1; if (pops !== 0) fail("STATUS cevabi baytinda pop", pops, 0);
            spi_xfer(8'h00);
            checks = checks + 1; if (q !== 8'hA7) fail("STATUS'tan sonraki bayt (tus)", q, 8'hA7);
            #100; checks = checks + 1; if (pops !== 1) fail("NOP + tus: pop sayisi", pops, 1);
            spi_end;

            // 2. NOP akisi: her baytta tus bayti, her NOP bir pop
            key_byte = 8'h3C; pops = 0;
            spi_begin;
            for (i = 0; i < 4; i = i + 1) begin
                spi_xfer(8'h00);
                checks = checks + 1; if (q !== 8'h3C) fail("NOP baytinda MISO", q, 8'h3C);
            end
            spi_end;
            checks = checks + 1; if (pops !== 4) fail("4 NOP: pop sayisi", pops, 4);

            // 2b. FIFO bos: NOP pop uretmez, MISO 0x00
            key_byte = 8'h00; key_valid = 1'b0; pops = 0;
            spi_begin; spi_xfer(8'h00); spi_xfer(8'h00); spi_end;
            checks = checks + 1; if (q !== 8'h00) fail("bos FIFO'da MISO", q, 8'h00);
            checks = checks + 1; if (pops !== 0) fail("bos FIFO'da pop", pops, 0);

            // 2c. Tus beklerken baska komutlar: MISO'da tus gorunur ama pop YOK.
            //     Veri/arguman baytlari 0x00 olsa bile (NOP ile ayni deger) pop olmaz.
            key_byte = 8'h5A; key_valid = 1'b1; pops = 0;
            s_putc(8'd0, 8'd0, 8'h00, 8'h00);
            wbuf[0] = 8'h00; wbuf[1] = 8'h00; wbuf[2] = 8'h00;
            s_write(8'd0, 8'd0, 8'h00, 3);
            s_cursor(8'd0, 8'd0, 8'd0);
            spi_begin; spi_xfer(8'hEE); spi_xfer(8'h00); spi_xfer(8'h00); spi_end;  // bilinmeyen opcode + 0'lar
            checks = checks + 1; if (pops !== 0) fail("komut baytlarinda pop", pops, 0);
            //     Ayni cercevede komuttan sonra NOP: pop var
            spi_begin; spi_xfer(8'h05); spi_xfer(8'd0); spi_xfer(8'd0); spi_xfer(8'd0); spi_xfer(8'h00); spi_end;
            checks = checks + 1; if (q !== 8'h5A) fail("komut + NOP: MISO", q, 8'h5A);
            checks = checks + 1; if (pops !== 1) fail("komut + NOP: pop sayisi", pops, 1);
            //     Yarim kalan NOP bayti (NSS erken yukselir): pop yok
            pops = 0;
            spi_begin;
            mosi = 1'b0;
            for (i = 0; i < 5; i = i + 1) begin #(half); sck = 1'b1; #(half); sck = 1'b0; end
            spi_end;
            checks = checks + 1; if (pops !== 0) fail("yarim NOP baytinda pop", pops, 0);

            key_byte = 8'h00; key_valid = 1'b0;
            s_clear(8'h07);         // 2c'de yazilan hucreleri temizle
            wait_idle_spi;
            compare("NOP/STATUS/tus sonrasi");

            // 5a. CLEAR + mesgul biti
            s_clear(8'h17);
            spi_begin; spi_xfer(8'h07); spi_xfer(8'h00); spi_end;
            checks = checks + 1; if (q !== 8'hD4) fail("CLEAR'dan hemen sonra STATUS", q, 8'hD4);
            wait_idle_spi;
            compare("CLEAR 0x17");

            // 3. PUTC_AT
            s_putc(0, 0, 8'h41, 8'h1E);
            s_putc(79, 0, 8'h42, 8'h2F);
            s_putc(0, 29, 8'h43, 8'h4E);
            s_putc(79, 29, 8'h44, 8'h71);
            s_putc(40, 15, 8'hDB, 8'h06);
            s_putc(80, 5, 8'h58, 8'h07);        // gecersiz x
            s_putc(5, 30, 8'h58, 8'h07);        // gecersiz y
            s_putc(255, 255, 8'h58, 8'h07);     // gecersiz ikisi de
            compare("PUTC_AT");

            // 4. WRITE
            fill_wbuf(0);
            s_write(10, 3, 8'h0A, 20);          // normal
            s_write(70, 4, 8'h0C, 20);          // satir sonunda kirpilir (10 hucre yazilir)
            s_write(5, 5, 8'h0E, 0);            // len = 0
            fill_wbuf(7);
            s_write(0, 6, 8'h30, 80);           // tam satir
            s_write(0, 30, 8'h07, 10);          // gecersiz y: veri yutulur
            s_write(90, 7, 8'h07, 5);           // gecersiz x: veri yutulur
            s_putc(1, 8, 8'h5A, 8'h07);         // WRITE'tan sonra cozucu hizada mi
            compare("WRITE");

            // 6. FILL_RECT
            s_fill(20, 10, 15, 6, 8'hB1, 8'h25);    wait_idle_spi;
            s_fill(70, 25, 30, 20, 8'hB2, 8'h46);   wait_idle_spi;      // sag alt koseye kirpilir
            s_fill(5, 12, 0, 5, 8'h58, 8'h07);      wait_idle_spi;      // w = 0
            s_fill(5, 12, 5, 0, 8'h58, 8'h07);      wait_idle_spi;      // h = 0
            s_fill(80, 0, 5, 5, 8'h58, 8'h07);      wait_idle_spi;      // gecersiz x
            s_fill(0, 30, 5, 5, 8'h58, 8'h07);      wait_idle_spi;      // gecersiz y
            s_fill(0, 0, 1, 1, 8'h2A, 8'h70);       wait_idle_spi;      // tek hucre
            s_fill(0, 0, 255, 255, 8'h2E, 8'h08);   wait_idle_spi;      // tum ekran (kirpilarak)
            s_fill(3, 2, 74, 26, 8'h20, 8'h60);     wait_idle_spi;
            compare("FILL_RECT");

            // 7. SCROLL
            fill_wbuf(3);
            s_write(0, 0, 8'h1F, 40);
            s_write(0, 29, 8'h4F, 40);
            s_scroll(1);    wait_idle_spi;      compare("SCROLL 1");
            s_putc(0, 29, 8'h31, 8'h0F);                // yeni alt satira yaz
            s_scroll(5);    wait_idle_spi;      compare("SCROLL 5");
            s_scroll(0);    wait_idle_spi;      compare("SCROLL 0");
            s_write(2, 28, 8'h2E, 30);
            for (i = 0; i < 9; i = i + 1) begin         // ofset 30'u asip sarar
                s_putc(i, 29, 8'h30 + i, 8'h0B);
                s_scroll(3 + (i % 3));
                wait_idle_spi;
            end
            compare("SCROLL sarma");
            s_fill(10, 20, 30, 10, 8'hB0, 8'h13);  wait_idle_spi;   // sarmis ofsette dikdortgen
            compare("SCROLL sonrasi FILL_RECT");
            s_scroll(29);   wait_idle_spi;      compare("SCROLL 29");
            s_putc(7, 7, 8'h37, 8'h0D);
            s_scroll(30);   wait_idle_spi;      compare("SCROLL 30");
            s_putc(7, 7, 8'h37, 8'h0D);
            s_scroll(200);  wait_idle_spi;      compare("SCROLL 200");

            // 8. CURSOR
            s_cursor(12, 7, 1);     compare("CURSOR 12,7,1");
            s_cursor(79, 29, 2);    compare("CURSOR 79,29,2");
            s_cursor(80, 5, 1);     compare("CURSOR gecersiz x");
            s_cursor(5, 30, 1);     compare("CURSOR gecersiz y");
            s_cursor(5, 5, 3);      compare("CURSOR gecersiz mod");
            s_cursor(0, 0, 0);      compare("CURSOR 0,0,0");

            // 9. Yarim komut: PUTC_AT'in iki argumanindan sonra NSS yukselir
            spi_begin; spi_xfer(8'h01); spi_xfer(8'd9); spi_xfer(8'd9); spi_end;
            compare("yarim PUTC_AT");
            // yarim WRITE: basligi tamam, verinin ortasinda kesilir (yazilanlar kalir)
            fill_wbuf(11);
            spi_begin; spi_xfer(8'h02); spi_xfer(8'd4); spi_xfer(8'd9); spi_xfer(8'h0E); spi_xfer(8'd10);
            spi_xfer(wbuf[0]); spi_xfer(wbuf[1]); spi_xfer(wbuf[2]); spi_end;
            m_write(4, 9, 8'h0E, 3);
            compare("yarim WRITE");
            // ardindan gelen komut dogru cozulmeli (WRITE'in kalan len'i unutulmus olmali)
            s_putc(20, 20, 8'h4F, 8'h0A);
            compare("iptalden sonra PUTC_AT");

            // 10. Bilinmeyen opcode: cercevenin geri kalani yutulur
            spi_begin; spi_xfer(8'hEE); spi_xfer(8'h01); spi_xfer(8'd30); spi_xfer(8'd10);
            spi_xfer(8'h58); spi_xfer(8'h07); spi_end;
            compare("bilinmeyen opcode");
            spi_begin; spi_xfer(8'h16); spi_xfer(8'h03); spi_xfer(8'h55); spi_end;     // 0x15'ten sonrasi tanimsiz
            compare("tanimsiz opcode 0x16");
            s_putc(21, 20, 8'h4B, 8'h0A);
            compare("bilinmeyenden sonra PUTC_AT");

            // 11. Tek cercevede birden fazla komut
            spi_begin;
            spi_xfer(8'h01); spi_xfer(8'd1); spi_xfer(8'd1); spi_xfer(8'h61); spi_xfer(8'h07);
            spi_xfer(8'h00);
            spi_xfer(8'h01); spi_xfer(8'd2); spi_xfer(8'd1); spi_xfer(8'h62); spi_xfer(8'h07);
            spi_xfer(8'h05); spi_xfer(8'd2); spi_xfer(8'd1); spi_xfer(8'd1);
            spi_xfer(8'h07); spi_xfer(8'h00);
            checks = checks + 1; if (q !== 8'h54) fail("cok komutlu cercevede STATUS", q, 8'h54);
            spi_end;
            m_putc(1, 1, 8'h61, 8'h07); m_putc(2, 1, 8'h62, 8'h07); m_cursor(2, 1, 1);
            compare("tek cercevede cok komut");

            // 11b. Ayni cercevede: len = 0 olan WRITE'in hemen ardindan baska komut.
            // (len = 0 iken veri beklenirse sonraki komut veri sanilip yutulur.)
            spi_begin;
            spi_xfer(8'h02); spi_xfer(8'd6); spi_xfer(8'd2); spi_xfer(8'h0E); spi_xfer(8'd0);
            spi_xfer(8'h01); spi_xfer(8'd3); spi_xfer(8'd1); spi_xfer(8'h63); spi_xfer(8'h07);
            spi_end;
            m_putc(3, 1, 8'h63, 8'h07);
            compare("len = 0 WRITE'tan sonra komut");

            // 11c. Ayni cercevede: WRITE verisinin hemen ardindan baska komut
            fill_wbuf(5);
            spi_begin;
            spi_xfer(8'h02); spi_xfer(8'd6); spi_xfer(8'd2); spi_xfer(8'h0B); spi_xfer(8'd3);
            spi_xfer(wbuf[0]); spi_xfer(wbuf[1]); spi_xfer(wbuf[2]);
            spi_xfer(8'h01); spi_xfer(8'd4); spi_xfer(8'd1); spi_xfer(8'h64); spi_xfer(8'h07);
            spi_end;
            m_write(6, 2, 8'h0B, 3); m_putc(4, 1, 8'h64, 8'h07);
            compare("WRITE verisinden sonra komut");

            // 12. Mesgulken gelen FILL_RECT yok sayilir (yalnizca hizli SCK'de)
            if (half < 200) begin
                s_clear(8'h07);
                spi_begin; spi_xfer(8'h06); spi_xfer(8'd0); spi_xfer(8'd0); spi_xfer(8'd80); spi_xfer(8'd30);
                spi_xfer(8'h58); spi_xfer(8'h4F); spi_end;      // modele UYGULANMAZ
                checks = checks + 1; if (!busy) fail("FILL_RECT geldiginde mesgul olmaliydi", busy, 1);
                wait_idle_spi;
                compare("mesgulken FILL_RECT");
            end

            // 14. Grafik komutlari
            // GFX_MODE
            checks = checks + 1; if (gfx_mode !== 2'd0) fail("baslangicta gfx_mode", gfx_mode, 0);
            spi_begin; spi_xfer(8'h10); spi_xfer(8'd1); spi_end;
            checks = checks + 1; if (gfx_mode !== 2'd1) fail("GFX_MODE 1", gfx_mode, 1);
            spi_begin; spi_xfer(8'h10); spi_xfer(8'd2); spi_end;
            checks = checks + 1; if (gfx_mode !== 2'd2) fail("GFX_MODE 2", gfx_mode, 2);
            spi_begin; spi_xfer(8'h10); spi_xfer(8'd3); spi_end;            // gecersiz: yok sayilir
            checks = checks + 1; if (gfx_mode !== 2'd2) fail("GFX_MODE 3 yok sayilmali", gfx_mode, 2);
            spi_begin; spi_xfer(8'h10); spi_xfer(8'hFF); spi_end;
            checks = checks + 1; if (gfx_mode !== 2'd2) fail("GFX_MODE 255 yok sayilmali", gfx_mode, 2);
            spi_begin; spi_xfer(8'h10); spi_xfer(8'd0); spi_end;
            checks = checks + 1; if (gfx_mode !== 2'd0) fail("GFX_MODE 0", gfx_mode, 0);

            // Dort komut, ayri cercevelerde: baytlar FIFO'ya aynen girer
            spi_begin; spi_xfer(8'h11); spi_xfer(8'h05); spi_end;
            spi_begin; spi_xfer(8'h12); spi_xfer(8'd1); spi_xfer(8'd2); spi_xfer(8'd3); spi_xfer(8'd4); spi_xfer(8'h06); spi_end;
            spi_begin; spi_xfer(8'h13); spi_xfer(8'd10); spi_xfer(8'd20); spi_xfer(8'd30); spi_xfer(8'd40);
            spi_xfer(8'd50); spi_xfer(8'd60); spi_xfer(8'h07); spi_end;
            spi_begin; spi_xfer(8'h14); spi_end;
            g_drain;
            checks = checks + 1; if (gn != 17) fail("FIFO'daki bayt sayisi", gn, 17);
            g_expect(0, 8'h11); g_expect(1, 8'h05);
            g_expect(2, 8'h12); g_expect(3, 8'd1); g_expect(6, 8'd4); g_expect(7, 8'h06);
            g_expect(8, 8'h13); g_expect(9, 8'd10); g_expect(14, 8'd60); g_expect(15, 8'h07);
            g_expect(16, 8'h14);

            // Tek cercevede: SWAP, LINE, metin komutu, GFX_CLEAR (araya giren metin komutu FIFO'ya girmez)
            spi_begin;
            spi_xfer(8'h14);
            spi_xfer(8'h12); spi_xfer(8'd9); spi_xfer(8'd8); spi_xfer(8'd7); spi_xfer(8'd6); spi_xfer(8'h03);
            spi_xfer(8'h01); spi_xfer(8'd30); spi_xfer(8'd3); spi_xfer(8'h47); spi_xfer(8'h0E);
            spi_xfer(8'h11); spi_xfer(8'h09);
            spi_end;
            m_putc(30, 3, 8'h47, 8'h0E);
            g_drain;
            checks = checks + 1; if (gn != 9) fail("tek cercevede FIFO bayt sayisi", gn, 9);
            g_expect(0, 8'h14); g_expect(1, 8'h12); g_expect(5, 8'd6); g_expect(6, 8'h03);
            g_expect(7, 8'h11); g_expect(8, 8'h09);
            compare("grafik komutlari arasinda PUTC_AT");

            // Yarim TRI: NSS yukselince FIFO'ya hic girmez; sonraki komut saglam
            spi_begin; spi_xfer(8'h13); spi_xfer(8'd1); spi_xfer(8'd2); spi_xfer(8'd3);
            checks = checks + 1; if (!g_empty) fail("onaysiz baytlar gorundu", g_empty, 1);
            spi_end;
            spi_begin; spi_xfer(8'h11); spi_xfer(8'h0A); spi_end;
            g_drain;
            checks = checks + 1; if (gn != 2) fail("yarim komuttan sonra FIFO", gn, 2);
            g_expect(0, 8'h11); g_expect(1, 8'h0A);

            // GFX_STATUS: cevap bir sonraki baytta; tus tuketmez
            key_byte = 8'hA7; key_valid = 1'b1; pops = 0;
            g_busy = 1'b1; g_swap = 1'b0;
            spi_begin; spi_xfer(8'h15);
            checks = checks + 1; if (q !== 8'hA7) fail("GFX_STATUS baytinda MISO (tus)", q, 8'hA7);
            spi_xfer(8'h00);                // NOP ama gonderilen bayt tus degil: tus tuketilmez
            checks = checks + 1; if (q !== 8'h04) fail("GFX_STATUS: mesgul", q, 8'h04);
            spi_xfer(8'h07);
            checks = checks + 1; if (q !== 8'hA7) fail("GFX_STATUS'tan sonraki bayt (tus)", q, 8'hA7);
            spi_end;
            checks = checks + 1; if (pops != 0) fail("GFX_STATUS dizisinde tuketilen tus", pops, 0);
            g_busy = 1'b0; g_swap = 1'b1;
            spi_begin; spi_xfer(8'h15); spi_xfer(8'h15); spi_end;
            checks = checks + 1; if (q !== 8'h02) fail("GFX_STATUS: SWAP bekliyor", q, 8'h02);
            g_swap = 1'b0;
            key_valid = 1'b0; key_byte = 8'h00;
            spi_begin; spi_xfer(8'h15); spi_xfer(8'h00); spi_end;
            checks = checks + 1; if (q !== 8'h00) fail("GFX_STATUS: bosta", q, 8'h00);
            key_valid = 1'b0; key_byte = 8'h00;

            // Doluluk: 17 TRI = 136 bayt -> yaridan fazla; 32 TRI = 256 bayt -> dolu
            for (i = 0; i < 16; i = i + 1) begin
                spi_begin; spi_xfer(8'h13);
                for (j = 0; j < 6; j = j + 1) spi_xfer(i);
                spi_xfer(8'h01); spi_end;
            end
            spi_begin; spi_xfer(8'h15); spi_xfer(8'h00); spi_end;
            checks = checks + 1; if (q !== 8'h00) fail("128 baytta yari dolu biti", q, 8'h00);
            for (i = 16; i < 32; i = i + 1) begin
                spi_begin; spi_xfer(8'h13);
                for (j = 0; j < 6; j = j + 1) spi_xfer(i);
                spi_xfer(8'h01); spi_end;
            end
            spi_begin; spi_xfer(8'h15); spi_xfer(8'h00); spi_end;
            checks = checks + 1; if (q !== 8'h01) fail("dolu FIFO'da yari dolu biti", q, 8'h01);
            checks = checks + 1; if (!gfx_full) fail("FIFO dolu olmaliydi", gfx_full, 1);
            // dolu FIFO'ya gelen komutlar tumden atilir; cozucu hizasini kaybetmez
            spi_begin; spi_xfer(8'h12); spi_xfer(8'd1); spi_xfer(8'd1); spi_xfer(8'd2); spi_xfer(8'd2); spi_xfer(8'h0F);
            spi_xfer(8'h14);
            spi_xfer(8'h01); spi_xfer(8'd31); spi_xfer(8'd3); spi_xfer(8'h48); spi_xfer(8'h0E);
            spi_end;
            m_putc(31, 3, 8'h48, 8'h0E);
            g_drain;
            checks = checks + 1; if (gn != 256) fail("dolu FIFO'dan okunan", gn, 256);
            g_expect(0, 8'h13); g_expect(1, 8'd0); g_expect(248, 8'h13); g_expect(249, 8'd31); g_expect(255, 8'h01);
            // 255 bayt doluyken gelen 2 baytlik komut: ikinci bayt sigmaz, komut atilir
            for (i = 0; i < 255; i = i + 1) begin
                spi_begin; spi_xfer(8'h14); spi_end;
            end
            spi_begin; spi_xfer(8'h11); spi_xfer(8'h0C); spi_end;
            spi_begin; spi_xfer(8'h14); spi_end;                // 1 bayt: sigar
            g_drain;
            checks = checks + 1; if (gn != 256) fail("sinirda atilan komut", gn, 256);
            g_expect(254, 8'h14); g_expect(255, 8'h14);
            spi_begin; spi_xfer(8'h11); spi_xfer(8'h0D); spi_end;
            g_drain;
            checks = checks + 1; if (gn != 2) fail("bosalan FIFO'ya komut", gn, 2);
            g_expect(1, 8'h0D);
            compare("grafik komutlarindan sonra metin ekrani");

            // 13. Rastgele komutlar
            for (i = 0; i < 300; i = i + 1) begin
                op = 1 + ({$random(seed)} % 6);
                rx = {$random(seed)} % 96;
                ry = {$random(seed)} % 36;
                case (op)
                    1: s_putc(rx, ry, $random(seed), $random(seed));
                    2: begin
                        rlen = {$random(seed)} % 90;
                        for (j = 0; j < rlen; j = j + 1) wbuf[j] = $random(seed);
                        s_write(rx, ry, $random(seed), rlen);
                    end
                    3: if (({$random(seed)} % 8) == 0) s_clear($random(seed));
                    4: begin
                        rn = ({$random(seed)} % 4 != 0) ? ({$random(seed)} % 4) : ({$random(seed)} % 34);
                        s_scroll(rn);
                    end
                    5: s_cursor(rx, ry, {$random(seed)} % 4);
                    default: begin
                        rw = {$random(seed)} % 100;
                        rh = {$random(seed)} % 40;
                        s_fill(rx, ry, rw, rh, $random(seed), $random(seed));
                    end
                endcase
                wait (!busy);
                if (i % 25 == 24) compare("rastgele");
            end
            compare("rastgele son");
        end
    endtask

    initial begin
        seed = 32'hC0DE_0003;
        q = 8'h00;
        $readmemh("quartus/bootscreen.hex", scr);   // reset sonrasi: acilis ekrani, ofset 0
        m_fill_attr = 8'h07;
        m_cx = 0; m_cy = 0; m_cm = 0;

        repeat (5) @(posedge clk);
        rst_n = 1'b1;
        repeat (5) @(posedge clk);
        half = 500;
        compare("reset sonrasi");

        run_suite(500);     // 1 MHz
        run_suite(83);      // ~6 MHz

        $display("cmd_decoder_tb: %0d komut, %0d kontrol, %0d hata", commands, checks, errors);
        if (errors == 0) $display("PASS: cmd_decoder_tb");
        else             $display("FAIL: cmd_decoder_tb");
        $finish;
    end

    initial begin
        #2_000_000_000;
        $display("FAIL: cmd_decoder_tb (zaman asimi)");
        $finish;
    end

endmodule
