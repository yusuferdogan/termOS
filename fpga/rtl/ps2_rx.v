// ps2_rx.v — PS/2 klavye alicisi (yalnizca dinler; hatlari hic surmez)
//
// PS/2'de saati KLAVYE uretir (10-16,7 kHz). Her tus olayi 11 bitlik bir
// cercevedir; veri, saatin DUSEN kenarinda gecerlidir:
//
//   ps2_data  ‾‾\_S_/D0\/D1\/D2\/D3\/D4\/D5\/D6\/D7\/ P\/‾‾‾‾   (bosta 1)
//   ps2_clk   ‾‾‾‾\_/‾\_/‾\_/‾\_/‾\_/‾\_/‾\_/‾\_/‾\_/‾\_/‾\_/‾‾
//                  0   1   2   3   4   5   6   7   8   9   10
//   S = baslangic biti (0), D0..D7 = veri (en dusuk bit once),
//   P = tek parite (veri + P icindeki 1'lerin sayisi tek), son bit = bitis (1)
//
// Islem:
//   1. Iki hat da 2 FF ile senkronize edilir (asenkron girisler).
//   2. Saat filtrelenir: senkronize deger FILTER_CYCLES cevrim boyunca ayni
//      kalmadikca filtrelenmis saat degismez. Hat acik kollektorlu ve yavas
//      yukseldigi icin kenarlardaki parazit boylece tek kenar sayilir.
//   3. Filtrelenmis saatin her dusen kenarinda veri hatti kaydirilir.
//   4. 11. bitte cerceve denetlenir: baslangic = 0, bitis = 1, parite tek.
//      Dogruysa code gecerli olur ve valid 1 cevrim 1 olur; degilse cerceve atilir.
//   5. Cerceve ortasinda TIMEOUT_CYCLES boyunca kenar gelmezse (kablo cekildi,
//      parazit yarim cerceve baslatti) bit sayaci sifirlanir; yoksa sonraki
//      butun cerceveler kayik okunurdu.
//
// Cikan bayt ham "scancode"dur (set 2); harfe cevirme STM32'de yapilir.

module ps2_rx #(
    parameter FILTER_CYCLES  = 256,     // saat filtresi (256 x 20 ns = ~5 us)
    parameter TIMEOUT_CYCLES = 100_000  // yarim cerceve zaman asimi (2 ms)
) (
    input  wire       clk_50m,
    input  wire       rst_n,
    input  wire       ps2_clk,          // asenkron
    input  wire       ps2_data,         // asenkron
    output reg  [7:0] code,
    output reg        valid             // 1 cevrimlik darbe
);

    localparam FRAME_BITS = 11;

    // --- 1. senkronizasyon
    reg [1:0] clk_s;
    reg [1:0] dat_s;

    // --- 2. saat filtresi
    reg        clk_f;           // filtrelenmis saat
    reg        clk_f_d;         // bir onceki degeri (kenar bulmak icin)
    reg [15:0] flt_cnt;

    wire clk_fall = clk_f_d && !clk_f;

    // --- 3-5. cerceve
    reg [3:0]  bit_cnt;         // 0..10
    reg [10:0] shift;           // shift[10] en son gelen bit
    reg [19:0] idle_cnt;

    // 11. bit geldigi cevrimde cercevenin tamami: {yeni bit, shift[10:1]}
    //   [0] baslangic, [8:1] veri, [9] parite, [10] bitis
    wire [10:0] frame    = {dat_s[1], shift[10:1]};
    wire        frame_ok = (frame[0] == 1'b0) && (frame[10] == 1'b1) &&
                           (^frame[9:1] == 1'b1);       // veri + parite: tek sayida 1

    always @(posedge clk_50m or negedge rst_n) begin
        if (!rst_n) begin
            clk_s    <= 2'b11;
            dat_s    <= 2'b11;
            clk_f    <= 1'b1;
            clk_f_d  <= 1'b1;
            flt_cnt  <= 16'd0;
            bit_cnt  <= 4'd0;
            shift    <= 11'd0;
            idle_cnt <= 20'd0;
            code     <= 8'd0;
            valid    <= 1'b0;
        end else begin
            clk_s   <= {clk_s[0], ps2_clk};
            dat_s   <= {dat_s[0], ps2_data};
            clk_f_d <= clk_f;
            valid   <= 1'b0;

            // filtre: farkli deger FILTER_CYCLES cevrim kesintisiz surerse kabul et
            if (clk_s[1] == clk_f) begin
                flt_cnt <= 16'd0;
            end else if (flt_cnt == FILTER_CYCLES - 1) begin
                clk_f   <= clk_s[1];
                flt_cnt <= 16'd0;
            end else begin
                flt_cnt <= flt_cnt + 16'd1;
            end

            if (clk_fall) begin
                idle_cnt <= 20'd0;
                shift    <= frame;
                if (bit_cnt == FRAME_BITS - 1) begin
                    bit_cnt <= 4'd0;
                    if (frame_ok) begin
                        code  <= frame[8:1];
                        valid <= 1'b1;
                    end
                end else begin
                    bit_cnt <= bit_cnt + 4'd1;
                end
            end else if (bit_cnt != 4'd0) begin
                // cerceve ortasinda: kenar gelmezse sifirla
                if (idle_cnt == TIMEOUT_CYCLES - 1) begin
                    bit_cnt  <= 4'd0;
                    idle_cnt <= 20'd0;
                end else begin
                    idle_cnt <= idle_cnt + 20'd1;
                end
            end else begin
                idle_cnt <= 20'd0;
            end
        end
    end

endmodule
