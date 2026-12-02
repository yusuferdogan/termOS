// gfx_mixer.v — grafik katmanini okur ve metin katmaniyla birlestirir
//
// Grafik tamponu 160 x 120'dir; her piksel ekranda 4 x 4 buyutulur:
//   tampon adresi = (y / 4) * 160 + (x / 4)
// 160 = 128 + 32 oldugu icin carpici yerine iki kaydirma ve toplama kullanilir.
//
// Boru hatti text_renderer ile AYNI gecikmeye (3 cevrim) sahiptir; boylece iki
// katman piksel piksel ust uste gelir:
//
//   cevrim 0 : x, y gecerli -> raddr (kombinasyonel; iki tampona da gider)
//   cevrim 1 : iki tamponun cikisi gecerli -> front'a gore secilir
//   cevrim 2 : secilen piksel kaydedicide
//   cevrim 3 : piksel kaydedicide; text_renderer'in r/g/b/opaque/visible
//              cikislariyla ayni cevrim -> mod secimi (kombinasyonel)
//
// Cikis (r, g, b) kaydedilmez; top'taki cikis kaydedicisi (+1 cevrim) kaydeder.
//
// Mod: 0 = yalnizca metin
//      1 = yalnizca grafik
//      2 = grafik + metin: bosluk olmayan hucreler (txt_opaque) grafigin ustunde
//
// Renk: piksel degerinin alt 3 biti {kirmizi, yesil, mavi} (metin attr'siyle
// ayni sira). Bit 3 bu kartta (kanal basina 1 bit) gosterilmez.

module gfx_mixer #(
    parameter COLOR_BITS = 1
) (
    input  wire                  clk_50m,
    input  wire                  rst_n,
    // vga_timing'den (gecikmesiz)
    input  wire [9:0]            x,
    input  wire [9:0]            y,
    // durum
    input  wire [1:0]            mode,
    input  wire                  front,         // gosterilen tampon
    // grafik tamponlari (okuma portu, 1 cevrim gecikmeli)
    output wire [14:0]           raddr,
    input  wire [3:0]            rpix0,
    input  wire [3:0]            rpix1,
    // text_renderer cikislari (3 cevrim gecikmis)
    input  wire                  txt_vis,
    input  wire                  txt_opaque,
    input  wire [COLOR_BITS-1:0] txt_r,
    input  wire [COLOR_BITS-1:0] txt_g,
    input  wire [COLOR_BITS-1:0] txt_b,
    // birlesik cikis (3 cevrim gecikmeli, kaydedilmemis)
    output wire [COLOR_BITS-1:0] r,
    output wire [COLOR_BITS-1:0] g,
    output wire [COLOR_BITS-1:0] b
);

    localparam [1:0] MODE_TEXT = 2'd0, MODE_GFX = 2'd1;

    // --- cevrim 0: tampon adresi
    wire [7:0] gx = x[9:2];             // 0..159 (gorunur alanda)
    wire [6:0] gy = y[8:2];             // 0..119 (gorunur alanda)
    assign raddr = {gy, 7'b0} + {2'b0, gy, 5'b0} + {7'b0, gx};

    // --- cevrim 1 -> 2 -> 3
    wire [3:0] pix_d1 = front ? rpix1 : rpix0;
    reg  [3:0] pix_d2, pix_d3;

    always @(posedge clk_50m or negedge rst_n) begin
        if (!rst_n) begin
            pix_d2 <= 4'd0;
            pix_d3 <= 4'd0;
        end else begin
            pix_d2 <= pix_d1;
            pix_d3 <= pix_d2;
        end
    end

    // --- mod secimi
    wire use_text = (mode == MODE_TEXT) || (mode != MODE_GFX && txt_opaque);

    assign r = use_text ? txt_r : {COLOR_BITS{txt_vis & pix_d3[2]}};
    assign g = use_text ? txt_g : {COLOR_BITS{txt_vis & pix_d3[1]}};
    assign b = use_text ? txt_b : {COLOR_BITS{txt_vis & pix_d3[0]}};

endmodule
