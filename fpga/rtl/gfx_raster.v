// gfx_raster.v — rasterizer: komut FIFO'sundan okur, ARKA tampona cizer
//
// Komutlar (FIFO'da opcode + argumanlar; cmd_decoder yalnizca tam komut koyar):
//   0x11 GFX_CLEAR color                       tamponun tamami tek renk
//   0x12 LINE      x0 y0 x1 y1 color           Bresenham cizgi
//   0x13 TRI       x0 y0 x1 y1 x2 y2 color     dolu ucgen
//   0x14 SWAP                                  sonraki vsync'te on/arka degisir
//
// Saat cevrimi basina en fazla 1 piksel yazilir. Koordinatlar 0..255 gelir;
// ekran 160 x 120'dir, disarida kalan pikseller yazilmaz (kirpma).
//
// --- Cizgi (Bresenham) ---
//   dx = |x1 - x0|, dy = |y1 - y0|, err = dx - dy. Her adimda piksel yazilir;
//   2*err > -dy ise x ilerler (err -= dy), 2*err < dx ise y ilerler (err += dx).
//   Iki uc da cizilir.
//
// --- Ucgen (kenar fonksiyonlari) ---
//   a'dan b'ye giden kenar icin  E(x, y) = A*(x - xa) + B*(y - ya),
//   A = ya - yb, B = xb - xa.  E'nin isareti noktanin kenarin hangi yaninda
//   oldugunu soyler. Bir piksel, uc kenarin ucunde de ic taraftaysa ucgenin
//   icindedir. E dogrusal oldugu icin bir piksel saga gidince A, bir satir
//   asagi inince B eklenir: CARPMA GEREKMEZ.
//
//   Adimlar:
//   1. Yon: E01 degeri v0'da 0'dir; v2'ye kadar "yurunerek" (her adimda +-A ya
//      da +-B) alan isareti bulunur. 0 ise ucgen yoktur (dejenere). Negatifse
//      v1 ile v2 yer degistirir; boylece ic taraf her kenar icin E > 0 olur ve
//      ucgen hangi sirayla verilirse verilsin cizilir.
//   2. Uc kenarin E degeri, sinir kutusunun sol ust kosesine kadar ayni
//      sekilde yurunerek bulunur (en fazla ~510 adim / kenar).
//   3. Sinir kutusu satir satir taranir; ucu de >= 0 olan pikseller yazilir.
//
//   "Top-left" kurali: tam kenarin ustundeki (E = 0) piksel yalnizca kenar bir
//   SOL kenarsa (A > 0) ya da UST kenarsa (A = 0, B > 0) cizilir. Diger
//   kenarlarda baslangic degerinden 1 cikarilir; boylece "E >= 0" denetimi
//   onlarda "E > 0" anlamina gelir. Sonuc: kenar paylasan iki ucgen arasinda
//   ne bosluk kalir ne de bir piksel iki kez cizilir.
//
// --- SWAP ---
//   swap_pending = 1 olur; vsync_start gelince front degisir. O ana kadar
//   baska komut islenmez (yoksa hala gorunen tampona cizilirdi).

module gfx_raster (
    input  wire        clk_50m,
    input  wire        rst_n,
    // komut FIFO'su
    input  wire        fifo_empty,
    output wire        fifo_rd,
    input  wire [7:0]  fifo_data,       // fifo_rd'den 1 cevrim sonra gecerli
    // goruntuleme
    input  wire        vsync_start,     // 1 cevrim: gorunur alan bitti, vsync basladi
    output reg         front,           // gosterilen tampon (0 / 1); cizilen = ~front
    // arka tampon yazma portu
    output reg         we,
    output reg  [14:0] waddr,
    output reg  [3:0]  wdata,
    // durum (GFX_STATUS)
    output wire        busy,            // bir komut isleniyor ya da FIFO'da bekleyen var
    output reg         swap_pending
);

    localparam GFX_W  = 160;
    localparam GFX_H  = 120;
    localparam [14:0] LAST_PIXEL = GFX_W * GFX_H - 1;

    localparam [7:0] OP_GFX_CLEAR = 8'h11,
                     OP_LINE      = 8'h12,
                     OP_TRI       = 8'h13,
                     OP_SWAP      = 8'h14;

    localparam [3:0] S_FETCH   = 4'd0,  // FIFO'dan bayt iste
                     S_LATCH   = 4'd1,  // gelen bayti opcode / arguman olarak sakla
                     S_EXEC    = 4'd2,  // komutu baslat
                     S_CLEAR   = 4'd3,
                     S_LINE    = 4'd4,
                     S_TAREA   = 4'd5,  // ucgen: yon bulundu, gerekirse v1 <-> v2
                     S_TSETUP  = 4'd6,  // sinir kutusu, ilk kenarin yuruyusu
                     S_WALK    = 4'd7,  // kenar fonksiyonunu hedef noktaya yurut
                     S_TSCAN   = 4'd8,  // sinir kutusunu tara
                     S_SWAP    = 4'd9;

    reg [3:0] state;
    reg       have_op;                  // opcode okundu, argumanlar bekleniyor
    reg [7:0] op;
    reg [2:0] arg_idx;
    reg [7:0] a0, a1, a2, a3, a4, a5, a6;

    function [2:0] arg_count;
        input [7:0] o;
        begin
            case (o)
                OP_GFX_CLEAR: arg_count = 3'd1;
                OP_LINE:      arg_count = 3'd5;
                OP_TRI:       arg_count = 3'd7;
                default:      arg_count = 3'd0;     // SWAP
            endcase
        end
    endfunction

    assign fifo_rd = (state == S_FETCH) && !fifo_empty;
    // we: son pikselin yazmasi durum makinesi S_FETCH'e dondukten 1 cevrim sonra olur
    assign busy    = (state != S_FETCH) || have_op || !fifo_empty || we;

    // --- ortak: gecerli piksel ve renk
    reg [7:0] px, py;
    reg [3:0] color;
    wire      on_screen = (px < GFX_W) && (py < GFX_H);
    // y * 160 = y * 128 + y * 32
    wire [14:0] pix_addr = {py[6:0], 7'b0} + {2'b0, py[6:0], 5'b0} + {7'b0, px};

    // --- temizleme
    reg [14:0] caddr;

    // --- cizgi
    reg  [7:0] lx1, ly1;
    reg  [8:0] ldx, ldy;                // mutlak farklar (0..255)
    reg        lsx, lsy;                // 1: artan yon
    reg  signed [10:0] lerr;
    wire signed [11:0] le2    = {lerr, 1'b0};               // 2 * err
    wire signed [11:0] ldx_s  = {3'b000, ldx};
    wire signed [11:0] ldy_s  = {3'b000, ldy};
    wire               lstepx = (le2 > -ldy_s);
    wire               lstepy = (le2 < ldx_s);

    // --- ucgen
    reg [7:0] x0, y0, x1, y1, x2, y2;
    reg [7:0] minx, maxx, miny, maxy;
    reg [1:0] phase;                    // 0: yon, 1..3: kenar 0..2
    reg [7:0] wx, wy, tx, ty;           // yuruyus: bulunulan nokta ve hedef
    reg signed [9:0]  wA, wB;
    reg signed [19:0] acc;
    reg signed [19:0] r0, r1, r2;       // satir basindaki kenar degerleri
    reg signed [19:0] c0, c1, c2;       // gecerli pikseldeki kenar degerleri

    // kenar katsayilari (kose yazmaclarindan kombinasyonel)
    wire signed [9:0] eA0 = $signed({2'b00, y0}) - $signed({2'b00, y1});
    wire signed [9:0] eB0 = $signed({2'b00, x1}) - $signed({2'b00, x0});
    wire signed [9:0] eA1 = $signed({2'b00, y1}) - $signed({2'b00, y2});
    wire signed [9:0] eB1 = $signed({2'b00, x2}) - $signed({2'b00, x1});
    wire signed [9:0] eA2 = $signed({2'b00, y2}) - $signed({2'b00, y0});
    wire signed [9:0] eB2 = $signed({2'b00, x0}) - $signed({2'b00, x2});

    // top-left kurali: sol ya da ust kenar degilse baslangic -1
    function signed [19:0] bias;
        input signed [9:0] A;
        input signed [9:0] B;
        begin
            if (A > 0 || (A == 0 && B > 0))
                bias = 20'sd0;
            else
                bias = -20'sd1;
        end
    endfunction

    function [7:0] min3;
        input [7:0] p, q, r;
        reg   [7:0] m;
        begin
            m = (p < q) ? p : q;
            min3 = (m < r) ? m : r;
        end
    endfunction

    function [7:0] max3;
        input [7:0] p, q, r;
        reg   [7:0] m;
        begin
            m = (p > q) ? p : q;
            max3 = (m > r) ? m : r;
        end
    endfunction

    wire [7:0] bb_minx = min3(x0, x1, x2);
    wire [7:0] bb_maxx = max3(x0, x1, x2);
    wire [7:0] bb_miny = min3(y0, y1, y2);
    wire [7:0] bb_maxy = max3(y0, y1, y2);

    wire signed [19:0] wA_x = {{10{wA[9]}}, wA};
    wire signed [19:0] wB_x = {{10{wB[9]}}, wB};
    wire inside = !c0[19] && !c1[19] && !c2[19];

    always @(posedge clk_50m or negedge rst_n) begin
        if (!rst_n) begin
            state        <= S_FETCH;
            have_op      <= 1'b0;
            op           <= 8'd0;
            arg_idx      <= 3'd0;
            a0 <= 8'd0; a1 <= 8'd0; a2 <= 8'd0; a3 <= 8'd0; a4 <= 8'd0; a5 <= 8'd0; a6 <= 8'd0;
            front        <= 1'b0;
            swap_pending <= 1'b0;
            we           <= 1'b0;
            waddr        <= 15'd0;
            wdata        <= 4'd0;
            px <= 8'd0; py <= 8'd0; color <= 4'd0;
            caddr        <= 15'd0;
            lx1 <= 8'd0; ly1 <= 8'd0; ldx <= 9'd0; ldy <= 9'd0; lsx <= 1'b0; lsy <= 1'b0; lerr <= 11'sd0;
            x0 <= 8'd0; y0 <= 8'd0; x1 <= 8'd0; y1 <= 8'd0; x2 <= 8'd0; y2 <= 8'd0;
            minx <= 8'd0; maxx <= 8'd0; miny <= 8'd0; maxy <= 8'd0;
            phase <= 2'd0;
            wx <= 8'd0; wy <= 8'd0; tx <= 8'd0; ty <= 8'd0;
            wA <= 10'sd0; wB <= 10'sd0; acc <= 20'sd0;
            r0 <= 20'sd0; r1 <= 20'sd0; r2 <= 20'sd0;
            c0 <= 20'sd0; c1 <= 20'sd0; c2 <= 20'sd0;
        end else begin
            we <= 1'b0;

            case (state)
                // -----------------------------------------------------------
                S_FETCH: begin
                    if (!fifo_empty)
                        state <= S_LATCH;       // fifo_rd bu cevrimde 1; veri gelecek cevrimde
                end

                S_LATCH: begin
                    if (!have_op) begin
                        op      <= fifo_data;
                        arg_idx <= 3'd0;
                        if (arg_count(fifo_data) == 3'd0) begin
                            state <= S_EXEC;
                        end else begin
                            have_op <= 1'b1;
                            state   <= S_FETCH;
                        end
                    end else begin
                        case (arg_idx)
                            3'd0: a0 <= fifo_data;
                            3'd1: a1 <= fifo_data;
                            3'd2: a2 <= fifo_data;
                            3'd3: a3 <= fifo_data;
                            3'd4: a4 <= fifo_data;
                            3'd5: a5 <= fifo_data;
                            default: a6 <= fifo_data;
                        endcase
                        arg_idx <= arg_idx + 3'd1;
                        if (arg_idx == arg_count(op) - 3'd1) begin
                            have_op <= 1'b0;
                            state   <= S_EXEC;
                        end else begin
                            state <= S_FETCH;
                        end
                    end
                end

                // -----------------------------------------------------------
                S_EXEC: begin
                    case (op)
                        OP_GFX_CLEAR: begin
                            color <= a0[3:0];
                            caddr <= 15'd0;
                            state <= S_CLEAR;
                        end
                        OP_LINE: begin
                            px    <= a0;
                            py    <= a1;
                            lx1   <= a2;
                            ly1   <= a3;
                            color <= a4[3:0];
                            ldx   <= (a2 >= a0) ? ({1'b0, a2} - {1'b0, a0}) : ({1'b0, a0} - {1'b0, a2});
                            ldy   <= (a3 >= a1) ? ({1'b0, a3} - {1'b0, a1}) : ({1'b0, a1} - {1'b0, a3});
                            lsx   <= (a2 >= a0);
                            lsy   <= (a3 >= a1);
                            lerr  <= $signed({3'b000, (a2 >= a0) ? (a2 - a0) : (a0 - a2)}) -
                                     $signed({3'b000, (a3 >= a1) ? (a3 - a1) : (a1 - a3)});
                            state <= S_LINE;
                        end
                        OP_TRI: begin
                            x0 <= a0; y0 <= a1;
                            x1 <= a2; y1 <= a3;
                            x2 <= a4; y2 <= a5;
                            color <= a6[3:0];
                            // yon: E01'i v0'dan (deger 0) v2'ye yurut
                            phase <= 2'd0;
                            wx <= a0; wy <= a1;
                            tx <= a4; ty <= a5;
                            wA <= $signed({2'b00, a1}) - $signed({2'b00, a3});
                            wB <= $signed({2'b00, a2}) - $signed({2'b00, a0});
                            acc <= 20'sd0;
                            state <= S_WALK;
                        end
                        OP_SWAP: begin
                            swap_pending <= 1'b1;
                            state        <= S_SWAP;
                        end
                        default: state <= S_FETCH;
                    endcase
                end

                // -----------------------------------------------------------
                S_CLEAR: begin
                    we    <= 1'b1;
                    waddr <= caddr;
                    wdata <= color;
                    caddr <= caddr + 15'd1;
                    if (caddr == LAST_PIXEL)
                        state <= S_FETCH;
                end

                // -----------------------------------------------------------
                S_LINE: begin
                    we    <= on_screen;
                    waddr <= pix_addr;
                    wdata <= color;
                    if (px == lx1 && py == ly1) begin
                        state <= S_FETCH;
                    end else begin
                        case ({lstepx, lstepy})
                            2'b10:   lerr <= lerr - $signed({2'b00, ldy});
                            2'b01:   lerr <= lerr + $signed({2'b00, ldx});
                            2'b11:   lerr <= lerr - $signed({2'b00, ldy}) + $signed({2'b00, ldx});
                            default: ;
                        endcase
                        if (lstepx) px <= lsx ? (px + 8'd1) : (px - 8'd1);
                        if (lstepy) py <= lsy ? (py + 8'd1) : (py - 8'd1);
                    end
                end

                // -----------------------------------------------------------
                // Kenar fonksiyonunu (wx, wy)'den (tx, ty)'ye yurut: once x, sonra y
                S_WALK: begin
                    if (wx < tx) begin
                        wx <= wx + 8'd1;  acc <= acc + wA_x;
                    end else if (wx > tx) begin
                        wx <= wx - 8'd1;  acc <= acc - wA_x;
                    end else if (wy < ty) begin
                        wy <= wy + 8'd1;  acc <= acc + wB_x;
                    end else if (wy > ty) begin
                        wy <= wy - 8'd1;  acc <= acc - wB_x;
                    end else begin
                        // hedefe varildi
                        case (phase)
                            2'd0: state <= S_TAREA;
                            2'd1: begin
                                r0 <= acc;
                                phase <= 2'd2;
                                wx <= x1; wy <= y1;
                                wA <= eA1; wB <= eB1;
                                acc <= bias(eA1, eB1);
                            end
                            2'd2: begin
                                r1 <= acc;
                                phase <= 2'd3;
                                wx <= x2; wy <= y2;
                                wA <= eA2; wB <= eB2;
                                acc <= bias(eA2, eB2);
                            end
                            default: begin
                                r2 <= acc;
                                c0 <= r0;  c1 <= r1;  c2 <= acc;
                                px <= minx;
                                py <= miny;
                                state <= S_TSCAN;
                            end
                        endcase
                    end
                end

                // acc = v2'deki E01 = alanin iki kati (isaretli)
                S_TAREA: begin
                    if (acc == 20'sd0) begin
                        state <= S_FETCH;               // dejenere: hicbir sey cizilmez
                    end else begin
                        if (acc[19]) begin              // ters yon: v1 <-> v2
                            x1 <= x2;  y1 <= y2;
                            x2 <= x1;  y2 <= y1;
                        end
                        state <= S_TSETUP;
                    end
                end

                S_TSETUP: begin
                    minx <= bb_minx;
                    miny <= bb_miny;
                    maxx <= (bb_maxx > GFX_W - 1) ? (GFX_W - 1) : bb_maxx;
                    maxy <= (bb_maxy > GFX_H - 1) ? (GFX_H - 1) : bb_maxy;
                    if (bb_minx > GFX_W - 1 || bb_miny > GFX_H - 1) begin
                        state <= S_FETCH;               // tamamen ekran disinda
                    end else begin
                        phase <= 2'd1;
                        wx <= x0; wy <= y0;
                        tx <= bb_minx; ty <= bb_miny;
                        wA <= eA0; wB <= eB0;
                        acc <= bias(eA0, eB0);
                        state <= S_WALK;
                    end
                end

                // -----------------------------------------------------------
                S_TSCAN: begin
                    we    <= inside;                    // sinir kutusu ekrana kirpildi
                    waddr <= pix_addr;
                    wdata <= color;
                    if (px == maxx) begin
                        if (py == maxy) begin
                            state <= S_FETCH;
                        end else begin
                            px <= minx;
                            py <= py + 8'd1;
                            r0 <= r0 + {{10{eB0[9]}}, eB0};
                            r1 <= r1 + {{10{eB1[9]}}, eB1};
                            r2 <= r2 + {{10{eB2[9]}}, eB2};
                            c0 <= r0 + {{10{eB0[9]}}, eB0};
                            c1 <= r1 + {{10{eB1[9]}}, eB1};
                            c2 <= r2 + {{10{eB2[9]}}, eB2};
                        end
                    end else begin
                        px <= px + 8'd1;
                        c0 <= c0 + {{10{eA0[9]}}, eA0};
                        c1 <= c1 + {{10{eA1[9]}}, eA1};
                        c2 <= c2 + {{10{eA2[9]}}, eA2};
                    end
                end

                // -----------------------------------------------------------
                S_SWAP: begin
                    if (vsync_start) begin
                        front        <= ~front;
                        swap_pending <= 1'b0;
                        state        <= S_FETCH;
                    end
                end

                default: state <= S_FETCH;
            endcase
        end
    end

endmodule
