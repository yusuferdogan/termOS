// vga_timing.v — 640x480@60 VGA zamanlama ureteci
//
// 50 MHz saatten ikiye bolunmus bir "pixel enable" (pix_en) uretir; ayri bir
// 25 MHz saat URETMEZ (tek saat alani, CLAUDE.md bolum 2.1).
//
// Bir satir (piksel cinsinden):
//   |<---- 640 gorunur ---->|<16 on>|<-- 96 senk -->|<---- 48 arka ---->|   = 800
// Bir kare (satir cinsinden):
//   |<---- 480 gorunur ---->|<10 on>|<--  2 senk -->|<---- 33 arka ---->|   = 525
// 25 MHz / (800 * 525) = 59,52 Hz. Senkronlar negatif polarite (darbe = 0).
//
// Zamanlama notu: x ve y, pix_en = 1 olan cevrimin sonunda degisir; yani her
// piksel degeri 2 saat cevrimi boyunca sabit kalir. hsync/vsync/visible, x ve
// y'den kombinasyonel uretilir; ust modul bunlari renk ile birlikte ayni
// sayida kaydediciden gecirmelidir.

module vga_timing #(
    parameter H_VISIBLE = 640,
    parameter H_FRONT   = 16,
    parameter H_SYNC    = 96,
    parameter H_BACK    = 48,
    parameter V_VISIBLE = 480,
    parameter V_FRONT   = 10,
    parameter V_SYNC    = 2,
    parameter V_BACK    = 33
) (
    input  wire       clk_50m,
    input  wire       rst_n,     // aktif dusuk; birakilmasi clk_50m'e senkron olmali
    output reg        pix_en,    // her 2 cevrimde bir 1 (25 MHz piksel hizi)
    output wire       hsync,     // negatif polarite
    output wire       vsync,     // negatif polarite
    output wire       visible,   // 1: (x, y) gorunur alanda
    output wire [9:0] x,         // 0..799 (gorunur: 0..639)
    output wire [9:0] y          // 0..524 (gorunur: 0..479)
);

    localparam H_TOTAL      = H_VISIBLE + H_FRONT + H_SYNC + H_BACK;   // 800
    localparam V_TOTAL      = V_VISIBLE + V_FRONT + V_SYNC + V_BACK;   // 525
    localparam H_SYNC_START = H_VISIBLE + H_FRONT;                     // 656
    localparam H_SYNC_END   = H_VISIBLE + H_FRONT + H_SYNC;            // 752
    localparam V_SYNC_START = V_VISIBLE + V_FRONT;                     // 490
    localparam V_SYNC_END   = V_VISIBLE + V_FRONT + V_SYNC;            // 492

    reg [9:0] h_cnt;
    reg [9:0] v_cnt;

    always @(posedge clk_50m or negedge rst_n) begin
        if (!rst_n) begin
            pix_en <= 1'b0;
            h_cnt  <= 10'd0;
            v_cnt  <= 10'd0;
        end else begin
            pix_en <= ~pix_en;
            if (pix_en) begin
                if (h_cnt == H_TOTAL - 1) begin
                    h_cnt <= 10'd0;
                    if (v_cnt == V_TOTAL - 1)
                        v_cnt <= 10'd0;
                    else
                        v_cnt <= v_cnt + 10'd1;
                end else begin
                    h_cnt <= h_cnt + 10'd1;
                end
            end
        end
    end

    assign x       = h_cnt;
    assign y       = v_cnt;
    assign hsync   = ~((h_cnt >= H_SYNC_START) && (h_cnt < H_SYNC_END));
    assign vsync   = ~((v_cnt >= V_SYNC_START) && (v_cnt < V_SYNC_END));
    assign visible = (h_cnt < H_VISIBLE) && (v_cnt < V_VISIBLE);

endmodule
