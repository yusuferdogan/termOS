// top.v — TermOS GPU ust modulu (Asama 6: metin modu + SPI komutlari + PS/2 klavye)
//
// 80x30 hucreli metin ekrani uretir. Metin bellegi acilista
// tools/make_bootscreen.py ile uretilen icerikle dolar; sonrasinda STM32, SPI
// uzerinden komut gondererek ekrani degistirir (CLAUDE.md bolum 3).
//
//   SPI pinleri -> spi_slave -> cmd_decoder -> text_ram yazma portu
//                                           -> scroll ofseti, imlec -> text_renderer
//   PS/2 pinleri -> ps2_rx -> key_fifo -> (MISO'dan tus, key_irq)
//
// Ayrica:
//   - btn_test_n : K5 (DEV-OE) butonu. Basiliyken (0) metin yerine Asama 1'in
//                  renk cubuklari gosterilir (monitor/sinyal testi).
//   - buzzer     : kartin buzzer'i (BELL). Surekli BUZZER_OFF seviyesinde tutulur.
//                  DIKKAT: bu kartta FPGA buzzer'i tamamen SUSTURAMIYOR. Donanim
//                  testi: 0 = en yuksek ses, bosta = orta, 1 = en zayif (ince) ses.
//                  1 secildi; kalan ses icin bkz. docs/PIN_CHECKLIST.md.
//   - led        : "tasarim calisiyor" gostergesi, 1 Hz yanip soner (LED aktif
//                  dusuk; 0 = yanar).
//
// Gecikme: text_renderer 3 cevrim, cikis kaydedicileri 1 cevrim; toplam 4.
// Test deseni de ayni 4 cevrimden gecirilir, senkronlar renderer'dan alinir.

module top #(
    parameter COLOR_BITS     = 1,                   // kanal basina bit (bu kartta 1)
    parameter HEARTBEAT_HALF = 25_000_000,          // LED yari periyodu, saat cevrimi (0,5 sn)
    parameter BUZZER_OFF     = 1'b1,                // buzzer'in en zayif ottugu seviye (tam susmuyor; 0 daha yuksek, iki kez denendi)
    parameter FONT_FILE      = "font8x16.hex",      // Quartus proje klasorune gore
    parameter TEXT_FILE      = "bootscreen.hex",
    parameter BLINK_FRAMES   = 16,                  // imlec yari periyodu, kare
    parameter PS2_FILTER     = 256,                 // PS/2 saat filtresi, saat cevrimi (~5 us)
    parameter PS2_TIMEOUT    = 100_000              // yarim PS/2 cercevesi zaman asimi (2 ms)
) (
    input  wire                  clk_50m,
    input  wire                  rst_n,      // K4 DEV-CLR butonu, basili = 0 (asenkron)
    input  wire                  btn_test_n, // K5 DEV-OE butonu, basili = 0 (asenkron)
    // STM32 baglantisi (SPI mod 0; girislerde FPGA ici zayif pull-up var)
    input  wire                  spi_sck,
    input  wire                  spi_mosi,
    input  wire                  spi_nss,
    output wire                  spi_miso,   // NSS pasifken yuksek empedans
    output wire                  key_irq,    // tus FIFO'su bos degil
    // PS/2 klavye (yalnizca dinlenir; FPGA bu hatlari hic surmez)
    input  wire                  ps2_clk,
    input  wire                  ps2_data,
    output reg                   vga_hs,
    output reg                   vga_vs,
    output reg  [COLOR_BITS-1:0] vga_r,
    output reg  [COLOR_BITS-1:0] vga_g,
    output reg  [COLOR_BITS-1:0] vga_b,
    output wire                  buzzer,
    output reg                   led
);

    // -----------------------------------------------------------------------
    // Reset senkronizasyonu: asenkron gir, senkron birak (2 FF).
    // -----------------------------------------------------------------------
    reg [1:0] rst_sync;
    wire      rst_sync_n = rst_sync[1];

    always @(posedge clk_50m or negedge rst_n) begin
        if (!rst_n)
            rst_sync <= 2'b00;
        else
            rst_sync <= {rst_sync[0], 1'b1};
    end

    // -----------------------------------------------------------------------
    // Test butonu senkronizasyonu (2 FF)
    // -----------------------------------------------------------------------
    reg [1:0] btn_sync;
    wire      show_pattern = ~btn_sync[1];

    always @(posedge clk_50m or negedge rst_sync_n) begin
        if (!rst_sync_n)
            btn_sync <= 2'b11;
        else
            btn_sync <= {btn_sync[0], btn_test_n};
    end

    // -----------------------------------------------------------------------
    // Zamanlama
    // -----------------------------------------------------------------------
    wire       pix_en;      // bu asamada kullanilmiyor (boru hatti her cevrim calisir)
    wire       hsync;
    wire       vsync;
    wire       visible;
    wire [9:0] x;
    wire [9:0] y;

    vga_timing u_timing (
        .clk_50m (clk_50m),
        .rst_n   (rst_sync_n),
        .pix_en  (pix_en),
        .hsync   (hsync),
        .vsync   (vsync),
        .visible (visible),
        .x       (x),
        .y       (y)
    );

    // -----------------------------------------------------------------------
    // Metin modu: bellek + font + renderer
    // -----------------------------------------------------------------------
    wire [11:0] ram_addr;
    wire [15:0] ram_data;
    wire [11:0] font_addr;
    wire [7:0]  font_data;

    // -----------------------------------------------------------------------
    // SPI slave + komut cozucu
    // -----------------------------------------------------------------------
    wire [7:0]  rx_byte;
    wire        rx_valid;
    wire [7:0]  tx_byte;
    wire        spi_active;
    wire        tx_load;
    wire        frame_end;

    spi_slave u_spi (
        .clk_50m   (clk_50m),
        .rst_n     (rst_sync_n),
        .spi_sck   (spi_sck),
        .spi_mosi  (spi_mosi),
        .spi_nss   (spi_nss),
        .spi_miso  (spi_miso),
        .rx_byte   (rx_byte),
        .rx_valid  (rx_valid),
        .tx_byte   (tx_byte),
        .active    (spi_active),
        .tx_load   (tx_load),
        .frame_end (frame_end)
    );

    wire        ram_we;
    wire [11:0] ram_waddr;
    wire [15:0] ram_wdata;
    wire [4:0]  scroll_offset;
    wire [6:0]  cursor_x;
    wire [4:0]  cursor_y;
    wire [1:0]  cursor_mode;
    wire        gpu_busy;
    wire [1:0]  gfx_mode;
    wire        gfx_wr, gfx_commit, gfx_abort, gfx_full, gfx_half;
    wire [7:0]  gfx_wdata;
    wire        gfx_swap_pending, gfx_busy;
    wire [7:0]  key_byte;       // tus FIFO'sunun basi
    wire        key_valid;      // FIFO bos degil
    wire        key_pop;        // bastaki tus okundu

    cmd_decoder u_decoder (
        .clk_50m       (clk_50m),
        .rst_n         (rst_sync_n),
        .rx_valid      (rx_valid),
        .rx_byte       (rx_byte),
        .frame_end     (frame_end),
        .tx_byte       (tx_byte),
        .tx_load       (tx_load),
        .key_byte      (key_byte),
        .key_valid     (key_valid),
        .key_pop       (key_pop),
        .ram_we        (ram_we),
        .ram_waddr     (ram_waddr),
        .ram_wdata     (ram_wdata),
        .scroll_offset (scroll_offset),
        .cursor_x      (cursor_x),
        .cursor_y      (cursor_y),
        .cursor_mode   (cursor_mode),
        .busy          (gpu_busy),
        .gfx_mode      (gfx_mode),
        .gfx_wr        (gfx_wr),
        .gfx_wdata     (gfx_wdata),
        .gfx_commit    (gfx_commit),
        .gfx_abort     (gfx_abort),
        .gfx_full      (gfx_full),
        .gfx_half      (gfx_half),
        .gfx_swap_pending (gfx_swap_pending),
        .gfx_busy      (gfx_busy)
    );

    // -----------------------------------------------------------------------
    // Grafik: komut FIFO'su -> rasterizer -> iki tampon (on / arka)
    // -----------------------------------------------------------------------
    wire        gfx_rd, gfx_empty;
    wire [7:0]  gfx_rdata;
    wire        gfx_front;          // gosterilen tampon
    wire        gfx_we;
    wire [14:0] gfx_waddr;
    wire [3:0]  gfx_wpix;
    wire [14:0] gfx_raddr;
    wire [3:0]  gfx_rpix0, gfx_rpix1;

    // vsync darbesinin basi (gorunur alan bitti): tampon degisimi burada yapilir
    reg  vsync_d;
    wire vsync_start = vsync_d && !vsync;

    always @(posedge clk_50m or negedge rst_sync_n) begin
        if (!rst_sync_n)
            vsync_d <= 1'b1;
        else
            vsync_d <= vsync;
    end

    gfx_fifo u_gfx_fifo (
        .clk_50m   (clk_50m),
        .rst_n     (rst_sync_n),
        .wr        (gfx_wr),
        .wr_data   (gfx_wdata),
        .wr_commit (gfx_commit),
        .wr_abort  (gfx_abort),
        .wr_full   (gfx_full),
        .half_full (gfx_half),
        .rd        (gfx_rd),
        .rd_data   (gfx_rdata),
        .empty     (gfx_empty)
    );

    gfx_raster u_gfx_raster (
        .clk_50m      (clk_50m),
        .rst_n        (rst_sync_n),
        .fifo_empty   (gfx_empty),
        .fifo_rd      (gfx_rd),
        .fifo_data    (gfx_rdata),
        .vsync_start  (vsync_start),
        .front        (gfx_front),
        .we           (gfx_we),
        .waddr        (gfx_waddr),
        .wdata        (gfx_wpix),
        .busy         (gfx_busy),
        .swap_pending (gfx_swap_pending)
    );

    // Rasterizer yalnizca GOSTERILMEYEN tampona yazar: front = 0 iken tampon 1'e
    gfx_ram u_gfx_ram0 (
        .clk_50m (clk_50m),
        .we      (gfx_we && gfx_front),
        .waddr   (gfx_waddr),
        .wdata   (gfx_wpix),
        .raddr   (gfx_raddr),
        .rdata   (gfx_rpix0)
    );

    gfx_ram u_gfx_ram1 (
        .clk_50m (clk_50m),
        .we      (gfx_we && !gfx_front),
        .waddr   (gfx_waddr),
        .wdata   (gfx_wpix),
        .raddr   (gfx_raddr),
        .rdata   (gfx_rpix1)
    );

    // -----------------------------------------------------------------------
    // PS/2 klavye -> tus FIFO'su
    // -----------------------------------------------------------------------
    wire [7:0] ps2_code;
    wire       ps2_valid;

    ps2_rx #(
        .FILTER_CYCLES  (PS2_FILTER),
        .TIMEOUT_CYCLES (PS2_TIMEOUT)
    ) u_ps2 (
        .clk_50m  (clk_50m),
        .rst_n    (rst_sync_n),
        .ps2_clk  (ps2_clk),
        .ps2_data (ps2_data),
        .code     (ps2_code),
        .valid    (ps2_valid)
    );

    key_fifo u_key_fifo (
        .clk_50m  (clk_50m),
        .rst_n    (rst_sync_n),
        .wr       (ps2_valid),
        .wr_data  (ps2_code),
        .rd       (key_pop),
        .rd_data  (key_byte),
        .not_empty(key_valid),
        .irq      (key_irq)
    );

    text_ram #(
        .INIT_FILE (TEXT_FILE)
    ) u_text_ram (
        .clk_50m (clk_50m),
        .we      (ram_we),
        .waddr   (ram_waddr),
        .wdata   (ram_wdata),
        .raddr   (ram_addr),
        .rdata   (ram_data)
    );

    font_rom #(
        .INIT_FILE (FONT_FILE)
    ) u_font_rom (
        .clk_50m (clk_50m),
        .addr    (font_addr),
        .data    (font_data)
    );

    wire                  txt_hs, txt_vs, txt_vis;
    wire [COLOR_BITS-1:0] txt_r, txt_g, txt_b;
    wire                  txt_opaque;

    text_renderer #(
        .COLOR_BITS   (COLOR_BITS),
        .BLINK_FRAMES (BLINK_FRAMES)
    ) u_renderer (
        .clk_50m       (clk_50m),
        .rst_n         (rst_sync_n),
        .hsync_in      (hsync),
        .vsync_in      (vsync),
        .visible_in    (visible),
        .x             (x),
        .y             (y),
        .scroll_offset (scroll_offset),
        .cursor_x      (cursor_x),
        .cursor_y      (cursor_y),
        .cursor_mode   (cursor_mode),
        .ram_addr   (ram_addr),
        .ram_data   (ram_data),
        .font_addr  (font_addr),
        .font_data  (font_data),
        .hsync      (txt_hs),
        .vsync      (txt_vs),
        .visible    (txt_vis),
        .r          (txt_r),
        .g          (txt_g),
        .b          (txt_b),
        .opaque     (txt_opaque)
    );

    // -----------------------------------------------------------------------
    // Grafik katmani + mod secimi (renderer ile ayni 3 cevrim gecikme)
    // -----------------------------------------------------------------------
    wire [COLOR_BITS-1:0] mix_r, mix_g, mix_b;

    gfx_mixer #(
        .COLOR_BITS (COLOR_BITS)
    ) u_gfx_mixer (
        .clk_50m    (clk_50m),
        .rst_n      (rst_sync_n),
        .x          (x),
        .y          (y),
        .mode       (gfx_mode),
        .front      (gfx_front),
        .raddr      (gfx_raddr),
        .rpix0      (gfx_rpix0),
        .rpix1      (gfx_rpix1),
        .txt_vis    (txt_vis),
        .txt_opaque (txt_opaque),
        .txt_r      (txt_r),
        .txt_g      (txt_g),
        .txt_b      (txt_b),
        .r          (mix_r),
        .g          (mix_g),
        .b          (mix_b)
    );

    // -----------------------------------------------------------------------
    // Test deseni: renderer ile ayni 3 cevrim geciktirilir
    // -----------------------------------------------------------------------
    wire pat_r, pat_g, pat_b;

    test_pattern u_pattern (
        .visible (visible),
        .x       (x),
        .y       (y),
        .r       (pat_r),
        .g       (pat_g),
        .b       (pat_b)
    );

    reg [2:0] pat_d1, pat_d2, pat_d3;   // {r, g, b}

    // -----------------------------------------------------------------------
    // Cikis kaydedicileri (+1 cevrim)
    // -----------------------------------------------------------------------
    always @(posedge clk_50m or negedge rst_sync_n) begin
        if (!rst_sync_n) begin
            pat_d1 <= 3'b000;
            pat_d2 <= 3'b000;
            pat_d3 <= 3'b000;
            vga_hs <= 1'b1;
            vga_vs <= 1'b1;
            vga_r  <= {COLOR_BITS{1'b0}};
            vga_g  <= {COLOR_BITS{1'b0}};
            vga_b  <= {COLOR_BITS{1'b0}};
        end else begin
            pat_d1 <= {pat_r, pat_g, pat_b};
            pat_d2 <= pat_d1;
            pat_d3 <= pat_d2;
            vga_hs <= txt_hs;
            vga_vs <= txt_vs;
            if (show_pattern) begin
                vga_r <= {COLOR_BITS{pat_d3[2]}};
                vga_g <= {COLOR_BITS{pat_d3[1]}};
                vga_b <= {COLOR_BITS{pat_d3[0]}};
            end else begin
                vga_r <= mix_r;
                vga_g <= mix_g;
                vga_b <= mix_b;
            end
        end
    end

    // -----------------------------------------------------------------------
    // Buzzer: surekli pasif
    // -----------------------------------------------------------------------
    assign buzzer = BUZZER_OFF;

    // -----------------------------------------------------------------------
    // Kalp atisi LED'i
    // -----------------------------------------------------------------------
    reg [24:0] hb_cnt;    // 25 bit: 25.000.000'a kadar sayar

    always @(posedge clk_50m or negedge rst_sync_n) begin
        if (!rst_sync_n) begin
            hb_cnt <= 25'd0;
            led    <= 1'b1;    // sonuk
        end else if (hb_cnt == HEARTBEAT_HALF - 1) begin
            hb_cnt <= 25'd0;
            led    <= ~led;
        end else begin
            hb_cnt <= hb_cnt + 25'd1;
        end
    end

endmodule
