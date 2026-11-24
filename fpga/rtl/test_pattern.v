// test_pattern.v — VGA test deseni (Asama 1'in renk cubuklari)
//
// 8 dikey renk cubugu (her biri 80 piksel) ve 4 piksellik beyaz cerceve.
// Cubuk sirasi (soldan saga):
//   beyaz, sari, camgobegi, yesil, mor, kirmizi, mavi, siyah
//
// Tamamen kombinasyoneldir; ust modul sonucu metin goruntusuyle ayni sayida
// kaydediciden gecirir. Monitorde "sinyal var mi / renkler dogru mu" sorusunu
// metin modundan bagimsiz sinamak icin tutulur (K5 basiliyken gosterilir).

module test_pattern (
    input  wire       visible,
    input  wire [9:0] x,
    input  wire [9:0] y,
    output wire       r,
    output wire       g,
    output wire       b
);

    localparam BAR_WIDTH = 80;      // 640 / 8
    localparam BORDER    = 4;
    localparam H_VISIBLE = 640;
    localparam V_VISIBLE = 480;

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
    assign r = visible && (border || !bar[1]);
    assign g = visible && (border || !bar[2]);
    assign b = visible && (border || !bar[0]);

endmodule
