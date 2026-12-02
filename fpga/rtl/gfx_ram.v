// gfx_ram.v — bir grafik tamponu: 160 x 120 piksel, piksel basina 4 bit
//
// Adres = y * 160 + x (0..19199). Deger = renk indeksi; bu kartta (kanal
// basina 1 bit) alt 3 bit dogrudan renktir: bit 2 kirmizi, bit 1 yesil,
// bit 0 mavi. Bit 3 saklanir ama gosterilmez.
//
// Basit cift portlu RAM (tek saat): yazma portu rasterizer, okuma portu
// goruntuleme. Okuma senkrondur (veri adresten 1 cevrim sonra). Tasarimda bu
// modulden iki tane vardir (on ve arka tampon); bir tampona ayni anda hem
// yazilip hem okunmaz, cunku rasterizer yalnizca GORUNMEYEN tampona yazar.
//
// Quartus bu kalibi M9K blok RAM'e cikarir; hazir IP kullanilmaz.
// Acilis icerigi sifirdir (siyah).

module gfx_ram (
    input  wire        clk_50m,
    input  wire        we,
    input  wire [14:0] waddr,       // 0..19199
    input  wire [3:0]  wdata,
    input  wire [14:0] raddr,       // 0..19199
    output reg  [3:0]  rdata
);

    localparam PIXELS = 160 * 120;

    (* ramstyle = "no_rw_check" *) reg [3:0] mem [0:PIXELS-1];

    // M9K acilista sifirdir. Simulasyonda bellek 'x' baslamasin diye ayni
    // icerik burada verilir; Quartus bu blogu gormez (5000'den uzun donguyu
    // sentezlemeyi reddediyor).
    // synthesis translate_off
    integer i;
    initial begin
        for (i = 0; i < PIXELS; i = i + 1)
            mem[i] = 4'd0;
    end
    // synthesis translate_on

    always @(posedge clk_50m) begin
        if (we)
            mem[waddr] <= wdata;
        rdata <= mem[raddr];
    end

endmodule
