// top.v — TermOS GPU ust modulu (Asama 1: VGA test deseni)
//
// Ekrana 8 dikey renk cubugu (her biri 80 piksel) ve 4 piksellik beyaz bir
// cerceve cizer. Cubuk sirasi (soldan saga):
//   beyaz, sari, camgobegi, yesil, mor, kirmizi, mavi, siyah
//
// Ayrica:
//   - buzzer : kartin buzzer'i (BELL). Surekli BUZZER_OFF seviyesinde tutulur.
//              DIKKAT: bu kartta FPGA buzzer'i tamamen SUSTURAMIYOR. Donanim
//              testi: 0 = en yuksek ses, bosta = orta, 1 = en zayif (ince) ses.
//              1 secildi; kalan ses icin bkz. docs/PIN_CHECKLIST.md.
//   - led    : "tasarim calisiyor" gostergesi, 1 Hz yanip soner (LED aktif
//              dusuk; 0 = yanar). Monitor baglanmadan FPGA'nin yuklendigini
//              ve saatin calistigini gosterir.
//
// Boru hatti: vga_timing ciktilari (hsync, vsync, renk) tek bir kaydediciden
// gecer; hepsi ayni 1 cevrim gecikir, dolayisiyla birbirine gore kaymaz.

module top #(
    parameter COLOR_BITS     = 1,            // kanal basina bit (bu kartta 1)
    parameter HEARTBEAT_HALF = 25_000_000,   // LED yari periyodu, saat cevrimi (0,5 sn)
    parameter BUZZER_OFF     = 1'b1          // buzzer'in en zayif ottugu seviye (tam susmuyor; 0 daha yuksek, iki kez denendi)
) (
    input  wire                  clk_50m,
    input  wire                  rst_n,      // K4 DEV-CLR butonu, basili = 0 (asenkron)
    output reg                   vga_hs,
    output reg                   vga_vs,
    output reg  [COLOR_BITS-1:0] vga_r,
    output reg  [COLOR_BITS-1:0] vga_g,
    output reg  [COLOR_BITS-1:0] vga_b,
    output wire                  buzzer,
    output reg                   led
);

    localparam BAR_WIDTH    = 80;    // 640 / 8
    localparam BORDER       = 4;
    localparam H_VISIBLE    = 640;
    localparam V_VISIBLE    = 480;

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
    // Zamanlama
    // -----------------------------------------------------------------------
    wire       pix_en;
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
    // Test deseni
    // -----------------------------------------------------------------------
    // Cubuk numarasi = x / 80. Bolucu kullanmamak icin karsilastirma zinciri.
    reg [2:0] bar;
    always @(*) begin
        if      (x < 1 * BAR_WIDTH) bar = 3'd0;
        else if (x < 2 * BAR_WIDTH) bar = 3'd1;
        else if (x < 3 * BAR_WIDTH) bar = 3'd2;
        else if (x < 4 * BAR_WIDTH) bar = 3'd3;
        else if (x < 5 * BAR_WIDTH) bar = 3'd4;
        else if (x < 6 * BAR_WIDTH) bar = 3'd5;
        else if (x < 7 * BAR_WIDTH) bar = 3'd6;
        else                        bar = 3'd7;
    end

    wire border = (x < BORDER) || (x >= H_VISIBLE - BORDER) ||
                  (y < BORDER) || (y >= V_VISIBLE - BORDER);

    // Klasik renk cubugu sirasi: yesil en yavas, mavi en hizli degisir.
    wire r_on = visible && (border || !bar[1]);
    wire g_on = visible && (border || !bar[2]);
    wire b_on = visible && (border || !bar[0]);

    always @(posedge clk_50m or negedge rst_sync_n) begin
        if (!rst_sync_n) begin
            vga_hs <= 1'b1;
            vga_vs <= 1'b1;
            vga_r  <= {COLOR_BITS{1'b0}};
            vga_g  <= {COLOR_BITS{1'b0}};
            vga_b  <= {COLOR_BITS{1'b0}};
        end else begin
            vga_hs <= hsync;
            vga_vs <= vsync;
            vga_r  <= {COLOR_BITS{r_on}};
            vga_g  <= {COLOR_BITS{g_on}};
            vga_b  <= {COLOR_BITS{b_on}};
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

    // pix_en bu asamada ust modulde kullanilmiyor (Asama 2'de renderer kullanacak).
    wire unused_pix_en = pix_en;

endmodule
