// text_renderer.v — 80x30 hucreli metin modu piksel ureteci
//
// Her piksel icin: hangi hucre -> o hucredeki karakter ve renk -> karakterin
// font satiri -> o satirdaki bit -> yazi rengi ya da arka plan rengi.
//
// Hucre 8x16 piksel:  sutun = x / 8,  satir = y / 16,
//                     hucre ici konum = (x % 8, y % 16)
// Bellek adresi = satir * 80 + sutun;  80 = 64 + 16 oldugu icin carpici
// yerine iki kaydirma ve toplama kullanilir.
//
// Boru hatti ve gecikme hesabi (saat cevrimi cinsinden):
//
//   cevrim 0 : x, y gecerli -> ram_addr (kombinasyonel)
//   cevrim 1 : text_ram cikisi (karakter, attr) gecerli -> font_addr (kombinasyonel)
//   cevrim 2 : font_rom cikisi (font satiri) gecerli -> bit secimi, renk secimi
//   cevrim 3 : r, g, b cikis kaydedicilerinde
//
// Yani renk, (x, y)'den LATENCY = 3 cevrim sonra cikar. hsync, vsync ve
// visible de tam 3 kaydediciden gecirilir; boylece goruntu senkron
// sinyallerine gore kaymaz. Hucre ici konum (x % 8, y % 16) ve attr de
// kullanildiklari asamaya kadar ayni sekilde geciktirilir.
//
// Renk: attr[2:0] yazi, attr[6:4] arka plan; bit 2 = kirmizi, bit 1 = yesil,
// bit 0 = mavi. attr[3] ve attr[7] bu kartta kullanilmaz (kanal basina 1 bit).
//
// Donanimsal scroll: bellekteki satir = (ekran satiri + scroll_offset) mod 30.
// Ekrani kaydirmak icin bellek kopyalanmaz, yalnizca ofset degisir.
//
// Imlec: (cursor_x, cursor_y) EKRAN koordinatindadir (scroll'dan bagimsiz).
// Imlecin bulundugu hucrede yazi ve arka plan rengi yer degistirir (blok
// imlec). cursor_mode: 0 gizli, 1 sabit, 2 yanip sonen. Yanip sonme, her
// BLINK_FRAMES karede bir (vsync darbesinin basinda) durum degistirir:
// 16 kare -> 60 / 32 = ~1,9 Hz.
//
// opaque (Asama 14): bu piksel bosluk OLMAYAN bir hucreye (ya da imlec
// hucresine) aitse 1. Grafik + metin modunda (mod 2) yalnizca bu pikseller
// grafigin ustune cizilir; bosluk hucreleri "saydam"dir. r/g/b ile ayni anda
// (3 cevrim gecikmeyle) cikar.

module text_renderer #(
    parameter COLOR_BITS   = 1,
    parameter BLINK_FRAMES = 16         // imlec yari periyodu, kare (1..256)
) (
    input  wire                  clk_50m,
    input  wire                  rst_n,
    // vga_timing'den (gecikmesiz)
    input  wire                  hsync_in,
    input  wire                  vsync_in,
    input  wire                  visible_in,
    input  wire [9:0]            x,
    input  wire [9:0]            y,
    // cmd_decoder'dan
    input  wire [4:0]            scroll_offset, // 0..29
    input  wire [6:0]            cursor_x,      // 0..79
    input  wire [4:0]            cursor_y,      // 0..29
    input  wire [1:0]            cursor_mode,   // 0 gizli, 1 sabit, 2 yanip sonen
    // text_ram okuma portu (1 cevrim gecikmeli)
    output wire [11:0]           ram_addr,
    input  wire [15:0]           ram_data,      // {attr, karakter}
    // font_rom (1 cevrim gecikmeli)
    output wire [11:0]           font_addr,
    input  wire [7:0]            font_data,
    // LATENCY cevrim gecikmis cikislar
    output reg                   hsync,
    output reg                   vsync,
    output reg                   visible,
    output reg  [COLOR_BITS-1:0] r,
    output reg  [COLOR_BITS-1:0] g,
    output reg  [COLOR_BITS-1:0] b,
    output reg                   opaque
);

    localparam LATENCY = 3;

    // --- cevrim 0: hucre adresi -------------------------------------------
    wire [6:0]  col = x[9:3];                   // 0..79 (gorunur alanda)
    wire [4:0]  row = y[8:4];                   // 0..29 (gorunur alanda)
    // bellekteki satir = (row + scroll_offset) mod 30
    wire [5:0]  prow_sum = {1'b0, row} + {1'b0, scroll_offset};
    wire [4:0]  prow     = (prow_sum >= 6'd30) ? (prow_sum - 6'd30) : prow_sum[4:0];
    // prow * 80 = prow * 64 + prow * 16
    assign ram_addr = {1'b0, prow, 6'b0} + {3'b0, prow, 4'b0} + {5'b0, col};

    // --- imlec ---------------------------------------------------------------
    reg       vs_prev;
    reg [7:0] blink_cnt;
    reg       blink_on;

    always @(posedge clk_50m or negedge rst_n) begin
        if (!rst_n) begin
            vs_prev   <= 1'b1;
            blink_cnt <= 8'd0;
            blink_on  <= 1'b1;
        end else begin
            vs_prev <= vsync_in;
            if (vs_prev && !vsync_in) begin         // vsync darbesinin basi: kare bitti
                if (blink_cnt == BLINK_FRAMES - 1) begin
                    blink_cnt <= 8'd0;
                    blink_on  <= ~blink_on;
                end else begin
                    blink_cnt <= blink_cnt + 8'd1;
                end
            end
        end
    end

    wire cursor_show = (cursor_mode == 2'd1) || (cursor_mode == 2'd2 && blink_on);
    wire cursor_hit  = cursor_show && visible_in && (col == cursor_x) && (row == cursor_y);

    // --- cevrim 1: karakter geldi, font adresi ------------------------------
    reg [2:0] px_d1;        // x % 8
    reg [3:0] py_d1;        // y % 16
    reg       hs_d1, vs_d1, vis_d1;
    reg       cur_d1;

    wire [7:0] ch   = ram_data[7:0];
    wire [7:0] attr = ram_data[15:8];
    assign font_addr = {ch, py_d1};

    // --- cevrim 2: font satiri geldi ----------------------------------------
    reg [2:0] px_d2;
    reg [7:0] attr_d2;
    reg       hs_d2, vs_d2, vis_d2;
    reg       cur_d2;
    reg       solid_d2;     // hucredeki karakter bosluk degil

    // bit 7 en soldaki piksel; imlec hucresinde yazi ve arka plan yer degistirir
    wire       pixel_on = font_data[3'd7 - px_d2];
    wire [2:0] color    = (pixel_on ^ cur_d2) ? attr_d2[2:0] : attr_d2[6:4];

    always @(posedge clk_50m or negedge rst_n) begin
        if (!rst_n) begin
            px_d1 <= 3'd0;  py_d1 <= 4'd0;
            hs_d1 <= 1'b1;  vs_d1 <= 1'b1;  vis_d1 <= 1'b0;  cur_d1 <= 1'b0;
            px_d2 <= 3'd0;  attr_d2 <= 8'd0;
            hs_d2 <= 1'b1;  vs_d2 <= 1'b1;  vis_d2 <= 1'b0;  cur_d2 <= 1'b0;
            solid_d2 <= 1'b0;  opaque <= 1'b0;
            hsync <= 1'b1;  vsync <= 1'b1;  visible <= 1'b0;
            r <= {COLOR_BITS{1'b0}};
            g <= {COLOR_BITS{1'b0}};
            b <= {COLOR_BITS{1'b0}};
        end else begin
            // cevrim 0 -> 1
            px_d1   <= x[2:0];
            py_d1   <= y[3:0];
            hs_d1   <= hsync_in;
            vs_d1   <= vsync_in;
            vis_d1  <= visible_in;
            cur_d1  <= cursor_hit;
            // cevrim 1 -> 2
            px_d2   <= px_d1;
            attr_d2 <= attr;
            hs_d2   <= hs_d1;
            vs_d2   <= vs_d1;
            vis_d2  <= vis_d1;
            cur_d2  <= cur_d1;
            solid_d2 <= (ch != 8'h20);
            // cevrim 2 -> 3
            hsync   <= hs_d2;
            vsync   <= vs_d2;
            visible <= vis_d2;
            r       <= {COLOR_BITS{vis_d2 & color[2]}};
            g       <= {COLOR_BITS{vis_d2 & color[1]}};
            b       <= {COLOR_BITS{vis_d2 & color[0]}};
            opaque  <= vis_d2 & (solid_d2 | cur_d2);
        end
    end

endmodule
