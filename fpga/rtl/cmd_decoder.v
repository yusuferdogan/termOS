// cmd_decoder.v — SPI bayt akisini GPU komutlarina cevirir (CLAUDE.md bolum 3)
//
// Desteklenen komutlar (metin modu):
//   0x00 NOP        -            (tus okur: asagida "Tus okuma")
//   0x01 PUTC_AT    x, y, ch, attr
//   0x02 WRITE      x, y, attr, len, ch[len]
//   0x03 CLEAR      attr
//   0x04 SCROLL     n
//   0x05 CURSOR     x, y, mode
//   0x06 FILL_RECT  x, y, w, h, ch, attr
//   0x07 STATUS     -            (cevap bir sonraki baytta: {mesgul, 7'h54})
// Grafik komutlari (Asama 14):
//   0x10 GFX_MODE   mode         (0 metin, 1 grafik, 2 grafik + metin; > 2 yok sayilir)
//   0x11 GFX_CLEAR  color                       | burada islenmez: opcode ve
//   0x12 LINE       x0 y0 x1 y1 color           | argumanlar komut FIFO'suna
//   0x13 TRI        x0 y0 x1 y1 x2 y2 color     | yazilir, gfx_raster isler
//   0x14 SWAP       -                           |
//   0x15 GFX_STATUS -            (cevap bir sonraki baytta: bit 0 FIFO yaridan
//                                 fazla dolu, bit 1 SWAP bekliyor, bit 2 rasterizer mesgul)
//
// FIFO'ya yazma "onayli"dir: komutun son bayti gelince gfx_commit, komut yarida
// kalirsa (NSS yukseldi) ya da FIFO dolduysa gfx_abort verilir. Yani bir grafik
// komutu ya tumuyle FIFO'ya girer ya da hic girmez (dolu FIFO'ya gelen komut
// sessizce atilir; master GFX_STATUS bit 0'a bakarak bunu onler).
//
// Durum makinesi:
//
//                 rx: opcode
//        +-----------------------------+
//        |                             v
//      S_OP --(arguman gerekiyorsa)--> S_ARG --(son arguman: komutu uygula)--> S_OP
//        |                               |
//        |                               +--(WRITE ve len > 0)--> S_DATA --(len bayt)--> S_OP
//        |
//        +--(bilinmeyen opcode)--> S_IGNORE  (NSS yukselene kadar her seyi yut)
//
//        +--(grafik 0x11-0x14)--> S_GFX  (argumanlar FIFO'ya) --(son arguman)--> S_OP
//
//      Her durumdan: NSS yukselirse (frame_end) -> S_OP, yarim komut iptal.
//      NOP ve STATUS arguman almaz, S_OP'ta kalinir. Bir NSS cercevesinde
//      art arda birden fazla komut gonderilebilir.
//
// Tus okuma: STATUS cevabi disindaki her baytta MISO'dan tus FIFO'sunun basi
// gider (FIFO bossa 0x00). FIFO yalnizca su durumda ilerler: master'in
// gonderdigi bayt bir NOP opcode'u ise VE o baytta master'a gercekten bir tus
// gonderilmisse. Yani bir tusu "tuketmenin" tek yolu NOP gondermektir; diger
// komutlarin baytlari sirasinda MISO'da gorunen tus FIFO'da kalir, kaybolmaz.
//
// Koordinatlar MANTIKSAL'dir (ekrandaki satir/sutun). Donanimsal scroll icin
// bellekteki satir = (y + scroll_offset) mod 30; ayni ofseti renderer da
// kullanir. Gecersiz koordinat (x >= 80, y >= 30) yok sayilir, dikdortgenler
// ekran sinirina kirpilir.
//
// Doldurma motoru: CLEAR, SCROLL (yeni satirlarin temizlenmesi) ve FILL_RECT
// saat cevrimi basina 1 hucre yazar (tam ekran: 2400 cevrim = 48 us). Bu
// sirada busy = 1'dir ve yeni bir CLEAR / SCROLL / FILL_RECT YOK SAYILIR;
// master, STATUS'un mesgul biti inene kadar beklemelidir. Tek hucre yazmalari
// (PUTC_AT, WRITE) mesgulken de yapilir (motor 1 cevrim bekler), ama motor
// ayni hucrenin uzerine sonradan yazabilir; bu yuzden master yine beklemelidir.

module cmd_decoder (
    input  wire        clk_50m,
    input  wire        rst_n,
    // spi_slave'den
    input  wire        rx_valid,
    input  wire [7:0]  rx_byte,
    input  wire        frame_end,
    output wire [7:0]  tx_byte,
    input  wire        tx_load,         // spi_slave tx_byte'i bu cevrimde yukluyor
    // tus FIFO'su
    input  wire [7:0]  key_byte,        // FIFO'nun basi; bos ise 0x00
    input  wire        key_valid,       // FIFO bos degil
    output wire        key_pop,         // 1 cevrim: bastaki tus okundu, FIFO ilerlesin
    // text_ram yazma portu
    output reg         ram_we,
    output reg  [11:0] ram_waddr,
    output reg  [15:0] ram_wdata,       // {attr, karakter}
    // renderer'a
    output reg  [4:0]  scroll_offset,   // 0..29
    output reg  [6:0]  cursor_x,        // 0..79
    output reg  [4:0]  cursor_y,        // 0..29
    output reg  [1:0]  cursor_mode,     // 0 gizli, 1 sabit, 2 yanip sonen
    output wire        busy,
    // grafik: mod yazmaci, komut FIFO'su (yazma tarafi), rasterizer durumu
    output reg  [1:0]  gfx_mode,        // 0 metin, 1 grafik, 2 grafik + metin
    output wire        gfx_wr,
    output wire [7:0]  gfx_wdata,
    output wire        gfx_commit,
    output wire        gfx_abort,
    input  wire        gfx_full,
    input  wire        gfx_half,        // FIFO yaridan fazla dolu
    input  wire        gfx_swap_pending,
    input  wire        gfx_busy
);

    localparam COLS = 80;
    localparam ROWS = 30;
    localparam LAST_ROW_BASE = (ROWS - 1) * COLS;   // 2320

    localparam [7:0] OP_NOP       = 8'h00,
                     OP_PUTC_AT   = 8'h01,
                     OP_WRITE     = 8'h02,
                     OP_CLEAR     = 8'h03,
                     OP_SCROLL    = 8'h04,
                     OP_CURSOR    = 8'h05,
                     OP_FILL_RECT = 8'h06,
                     OP_STATUS    = 8'h07,
                     OP_GFX_MODE  = 8'h10,
                     OP_GFX_CLEAR = 8'h11,
                     OP_LINE      = 8'h12,
                     OP_TRI       = 8'h13,
                     OP_SWAP      = 8'h14,
                     OP_GFX_STATUS = 8'h15;

    localparam [6:0] STATUS_ID    = 7'h54;      // 'T'; STATUS cevabi = {busy, STATUS_ID}
    localparam [7:0] CH_SPACE     = 8'h20;
    localparam [7:0] DEFAULT_ATTR = 8'h07;      // siyah zemin, beyaz yazi

    localparam [2:0] S_OP = 3'd0, S_ARG = 3'd1, S_DATA = 3'd2, S_IGNORE = 3'd3, S_GFX = 3'd4;

    // Opcode'un arguman sayisi (WRITE icin veri baytlari haric). 7 = bilinmeyen.
    function [2:0] arg_count;
        input [7:0] op;
        begin
            case (op)
                OP_NOP:       arg_count = 3'd0;
                OP_PUTC_AT:   arg_count = 3'd4;
                OP_WRITE:     arg_count = 3'd4;
                OP_CLEAR:     arg_count = 3'd1;
                OP_SCROLL:    arg_count = 3'd1;
                OP_CURSOR:    arg_count = 3'd3;
                OP_FILL_RECT: arg_count = 3'd6;
                OP_STATUS:    arg_count = 3'd0;
                OP_GFX_MODE:  arg_count = 3'd1;
                OP_GFX_STATUS: arg_count = 3'd0;
                default:      arg_count = 3'd7;
            endcase
        end
    endfunction

    // Komut FIFO'suna giden grafik komutlari ve arguman sayilari
    function is_gfx_op;
        input [7:0] op;
        begin
            is_gfx_op = (op == OP_GFX_CLEAR) || (op == OP_LINE) || (op == OP_TRI) || (op == OP_SWAP);
        end
    endfunction

    function [2:0] gfx_arg_count;
        input [7:0] op;
        begin
            case (op)
                OP_GFX_CLEAR: gfx_arg_count = 3'd1;
                OP_LINE:      gfx_arg_count = 3'd5;
                OP_TRI:       gfx_arg_count = 3'd7;
                default:      gfx_arg_count = 3'd0;     // SWAP
            endcase
        end
    endfunction

    // Mantiksal satirin bellekteki baslangic adresi: ((y + off) mod 30) * 80.
    // 80 = 64 + 16: iki kaydirma ve toplama.
    function [11:0] row_base;
        input [4:0] y;
        input [4:0] off;
        reg   [5:0] p;
        begin
            p = {1'b0, y} + {1'b0, off};
            if (p >= ROWS)
                p = p - ROWS;
            row_base = {1'b0, p[4:0], 6'b0} + {3'b0, p[4:0], 4'b0};
        end
    endfunction

    // --- durum makinesi yazmaclari
    reg [2:0] state;
    reg [7:0] op;
    reg [2:0] arg_idx;
    reg [7:0] a0, a1, a2, a3, a4;       // ilk 5 arguman (sonuncusu rx_byte'tan alinir)

    // --- WRITE veri akisi
    reg [7:0] wx;                       // 8 bit: x 255'e kadar gelebilir, 80'den buyukse yazilmaz
    reg [7:0] wy;
    reg [7:0] wattr;
    reg [7:0] wlen;

    // --- STATUS / GFX_STATUS cevabi bir sonraki baytta
    reg       status_sel;
    reg       gstatus_sel;

    // --- grafik komutu FIFO'ya aktariliyor
    reg [2:0] gfx_left;                 // kalan arguman sayisi
    reg       gfx_drop;                 // FIFO doldu: komut bitince atilacak

    // --- o an gonderilmekte olan bayt bir tus mu (yuklenirken FIFO doluydu ve
    //     STATUS cevabi secili degildi)
    reg       sent_key;

    // --- tek hucre yazma istegi
    reg        sw_pending;
    reg [11:0] sw_addr;
    reg [15:0] sw_data;

    // --- doldurma motoru
    reg        eng_active;
    reg [11:0] eng_base;                // gecerli satirin bellek baslangici
    reg [6:0]  eng_x0;                  // dikdortgenin ilk sutunu
    reg [6:0]  eng_x;                   // gecerli sutun
    reg [6:0]  eng_w;                   // genislik (1..80)
    reg [6:0]  eng_col;                 // satir icinde yazilan hucre sayaci
    reg [4:0]  eng_rows;                // kalan satir (1..30)
    reg [15:0] eng_val;
    reg [7:0]  fill_attr;               // son CLEAR'in rengi; SCROLL yeni satirlari bununla temizler

    assign busy    = eng_active;
    assign tx_byte = status_sel  ? {busy, STATUS_ID} :
                     gstatus_sel ? {5'b0, gfx_busy, gfx_swap_pending, gfx_half} : key_byte;

    // Komut FIFO'su: opcode (S_OP'ta) ve argumanlar (S_GFX'te) geldikleri cevrimde yazilir
    wire gfx_first = (state == S_OP) && is_gfx_op(rx_byte);
    wire gfx_last  = gfx_first ? (gfx_arg_count(rx_byte) == 3'd0) : (gfx_left == 3'd1);
    wire gfx_lost  = gfx_full || (!gfx_first && gfx_drop);

    assign gfx_wr     = rx_valid && !frame_end && (gfx_first || state == S_GFX);
    assign gfx_wdata  = rx_byte;
    assign gfx_commit = gfx_wr && gfx_last && !gfx_lost;
    assign gfx_abort  = (frame_end && state == S_GFX) || (gfx_wr && gfx_last && gfx_lost);
    assign key_pop = rx_valid && !frame_end && (state == S_OP) &&
                     (rx_byte == OP_NOP) && sent_key;

    // Kirpma icin yardimci degerler (FILL_RECT: x = a0, y = a1, w = a2, h = a3)
    wire [6:0] max_w = 7'd80 - a0[6:0];
    wire [4:0] max_h = 5'd30 - a1[4:0];

    // SCROLL sonrasi ofset
    wire [5:0] off_sum = {1'b0, scroll_offset} + {1'b0, rx_byte[4:0]};
    wire [4:0] off_new = (off_sum >= ROWS) ? (off_sum - ROWS) : off_sum[4:0];

    always @(posedge clk_50m or negedge rst_n) begin
        if (!rst_n) begin
            state         <= S_OP;
            op            <= OP_NOP;
            arg_idx       <= 3'd0;
            a0 <= 8'd0; a1 <= 8'd0; a2 <= 8'd0; a3 <= 8'd0; a4 <= 8'd0;
            wx <= 8'd0; wy <= 8'd0; wattr <= 8'd0; wlen <= 8'd0;
            status_sel    <= 1'b0;
            gstatus_sel   <= 1'b0;
            gfx_left      <= 3'd0;
            gfx_drop      <= 1'b0;
            gfx_mode      <= 2'd0;
            sent_key      <= 1'b0;
            sw_pending    <= 1'b0;
            sw_addr       <= 12'd0;
            sw_data       <= 16'd0;
            eng_active    <= 1'b0;
            eng_base      <= 12'd0;
            eng_x0        <= 7'd0;
            eng_x         <= 7'd0;
            eng_w         <= 7'd1;
            eng_col       <= 7'd0;
            eng_rows      <= 5'd1;
            eng_val       <= 16'd0;
            fill_attr     <= DEFAULT_ATTR;
            ram_we        <= 1'b0;
            ram_waddr     <= 12'd0;
            ram_wdata     <= 16'd0;
            scroll_offset <= 5'd0;
            cursor_x      <= 7'd0;
            cursor_y      <= 5'd0;
            cursor_mode   <= 2'd0;
        end else begin
            // ---------------------------------------------------------------
            // Bellek yazma portu: tek hucre yazmasi oncelikli, yoksa motor
            // ---------------------------------------------------------------
            ram_we <= 1'b0;
            if (sw_pending) begin
                ram_we     <= 1'b1;
                ram_waddr  <= sw_addr;
                ram_wdata  <= sw_data;
                sw_pending <= 1'b0;
            end else if (eng_active) begin
                ram_we    <= 1'b1;
                ram_waddr <= eng_base + {5'b0, eng_x};
                ram_wdata <= eng_val;
                if (eng_col == eng_w - 7'd1) begin
                    // satir bitti
                    eng_col  <= 7'd0;
                    eng_x    <= eng_x0;
                    eng_base <= (eng_base == LAST_ROW_BASE) ? 12'd0 : (eng_base + 12'd80);
                    eng_rows <= eng_rows - 5'd1;
                    if (eng_rows == 5'd1)
                        eng_active <= 1'b0;
                end else begin
                    eng_col <= eng_col + 7'd1;
                    eng_x   <= eng_x + 7'd1;
                end
            end

            // ---------------------------------------------------------------
            // Gonderilen baytin tus olup olmadigini yukleme aninda kaydet
            // ---------------------------------------------------------------
            if (tx_load)
                sent_key <= key_valid && !status_sel && !gstatus_sel;

            // ---------------------------------------------------------------
            // Komut cozucu
            // ---------------------------------------------------------------
            if (frame_end) begin
                // NSS yukseldi: yarim komutu iptal et
                state      <= S_OP;
                arg_idx    <= 3'd0;
                status_sel <= 1'b0;
                gstatus_sel <= 1'b0;
            end else if (rx_valid) begin
                // STATUS cevabi yalnizca STATUS opcode'undan hemen sonraki baytta gider
                status_sel  <= (state == S_OP) && (rx_byte == OP_STATUS);
                gstatus_sel <= (state == S_OP) && (rx_byte == OP_GFX_STATUS);

                case (state)
                    // ---------------------------------------------------
                    S_OP: begin
                        op      <= rx_byte;
                        arg_idx <= 3'd0;
                        if (is_gfx_op(rx_byte)) begin
                            // grafik komutu: opcode bu cevrimde FIFO'ya yazildi
                            gfx_left <= gfx_arg_count(rx_byte);
                            gfx_drop <= gfx_full;
                            state    <= (gfx_arg_count(rx_byte) == 3'd0) ? S_OP : S_GFX;
                        end else begin
                            case (arg_count(rx_byte))
                                3'd0:    state <= S_OP;         // NOP, STATUS, GFX_STATUS
                                3'd7:    state <= S_IGNORE;     // bilinmeyen opcode
                                default: state <= S_ARG;
                            endcase
                        end
                    end

                    // ---------------------------------------------------
                    // Grafik komutunun argumanlari: FIFO'ya (gfx_wr kombinasyonel)
                    S_GFX: begin
                        if (gfx_full)
                            gfx_drop <= 1'b1;
                        gfx_left <= gfx_left - 3'd1;
                        if (gfx_left == 3'd1)
                            state <= S_OP;
                    end

                    // ---------------------------------------------------
                    S_ARG: begin
                        if (arg_idx != arg_count(op) - 3'd1) begin
                            // ara arguman: sakla
                            case (arg_idx)
                                3'd0: a0 <= rx_byte;
                                3'd1: a1 <= rx_byte;
                                3'd2: a2 <= rx_byte;
                                3'd3: a3 <= rx_byte;
                                default: a4 <= rx_byte;
                            endcase
                            arg_idx <= arg_idx + 3'd1;
                        end else begin
                            // son arguman rx_byte'ta: komutu uygula
                            state <= S_OP;
                            case (op)
                                // PUTC_AT x=a0 y=a1 ch=a2 attr=rx
                                OP_PUTC_AT: begin
                                    if (a0 < COLS && a1 < ROWS) begin
                                        sw_pending <= 1'b1;
                                        sw_addr    <= row_base(a1[4:0], scroll_offset) + {5'b0, a0[6:0]};
                                        sw_data    <= {rx_byte, a2};
                                    end
                                end

                                // WRITE x=a0 y=a1 attr=a2 len=rx, ardindan len bayt
                                OP_WRITE: begin
                                    wx    <= a0;
                                    wy    <= a1;
                                    wattr <= a2;
                                    wlen  <= rx_byte;
                                    if (rx_byte != 8'd0)
                                        state <= S_DATA;
                                end

                                // CLEAR attr=rx
                                OP_CLEAR: begin
                                    if (!eng_active) begin
                                        fill_attr     <= rx_byte;
                                        scroll_offset <= 5'd0;
                                        eng_active    <= 1'b1;
                                        eng_base      <= 12'd0;
                                        eng_x0        <= 7'd0;
                                        eng_x         <= 7'd0;
                                        eng_w         <= 7'd80;
                                        eng_col       <= 7'd0;
                                        eng_rows      <= 5'd30;
                                        eng_val       <= {rx_byte, CH_SPACE};
                                    end
                                end

                                // SCROLL n=rx: n satir yukari; alttaki n satir temizlenir
                                OP_SCROLL: begin
                                    if (!eng_active && rx_byte != 8'd0) begin
                                        eng_active <= 1'b1;
                                        eng_x0     <= 7'd0;
                                        eng_x      <= 7'd0;
                                        eng_w      <= 7'd80;
                                        eng_col    <= 7'd0;
                                        eng_val    <= {fill_attr, CH_SPACE};
                                        if (rx_byte >= ROWS) begin
                                            // butun ekran kayip gitti: tam temizlik
                                            scroll_offset <= 5'd0;
                                            eng_base      <= 12'd0;
                                            eng_rows      <= 5'd30;
                                        end else begin
                                            // Eski ust n satir, yeni ofsetle ekranin alt n
                                            // satiri olur; bellekte eski ofsetten baslar.
                                            scroll_offset <= off_new;
                                            eng_base      <= row_base(5'd0, scroll_offset);
                                            eng_rows      <= rx_byte[4:0];
                                        end
                                    end
                                end

                                // CURSOR x=a0 y=a1 mode=rx
                                OP_CURSOR: begin
                                    if (a0 < COLS && a1 < ROWS && rx_byte < 8'd3) begin
                                        cursor_x    <= a0[6:0];
                                        cursor_y    <= a1[4:0];
                                        cursor_mode <= rx_byte[1:0];
                                    end
                                end

                                // FILL_RECT x=a0 y=a1 w=a2 h=a3 ch=a4 attr=rx
                                OP_FILL_RECT: begin
                                    if (!eng_active && a0 < COLS && a1 < ROWS &&
                                        a2 != 8'd0 && a3 != 8'd0) begin
                                        eng_active <= 1'b1;
                                        eng_base   <= row_base(a1[4:0], scroll_offset);
                                        eng_x0     <= a0[6:0];
                                        eng_x      <= a0[6:0];
                                        eng_w      <= (a2 > {1'b0, max_w}) ? max_w : a2[6:0];
                                        eng_col    <= 7'd0;
                                        eng_rows   <= (a3 > {3'b0, max_h}) ? max_h : a3[4:0];
                                        eng_val    <= {rx_byte, a4};
                                    end
                                end

                                // GFX_MODE mode=rx
                                OP_GFX_MODE: begin
                                    if (rx_byte < 8'd3)
                                        gfx_mode <= rx_byte[1:0];
                                end

                                default: ;
                            endcase
                        end
                    end

                    // ---------------------------------------------------
                    // WRITE verisi: satir boyunca ardisik hucreler
                    S_DATA: begin
                        if (wx < COLS && wy < ROWS) begin
                            sw_pending <= 1'b1;
                            sw_addr    <= row_base(wy[4:0], scroll_offset) + {5'b0, wx[6:0]};
                            sw_data    <= {wattr, rx_byte};
                        end
                        if (wx != 8'hFF)
                            wx <= wx + 8'd1;        // 80'i gecince yazma durur, bayt yutulur
                        wlen <= wlen - 8'd1;
                        if (wlen == 8'd1)
                            state <= S_OP;
                    end

                    // ---------------------------------------------------
                    // Bilinmeyen opcode: NSS yukselene kadar her seyi yut
                    default: begin
                        state <= S_IGNORE;
                    end
                endcase
            end
        end
    end

endmodule
