// font_rom.v — 256 karakter x 16 satir = 4096 baytlik font ROM'u
//
// Adres = {karakter[7:0], satir[3:0]}. Okunan baytin bit 7'si hucrenin en
// soldaki pikselidir. Okuma senkrondur: veri, adresten 1 saat cevrimi sonra
// cikar (Quartus bu kalibi M9K blok RAM'e cikarir; hazir IP kullanilmaz).
//
// Icerik tools/font2hex.py ile uretilen hex dosyasindan yuklenir.

module font_rom #(
    parameter INIT_FILE = "font8x16.hex"    // Quartus proje klasorune gore
) (
    input  wire        clk_50m,
    input  wire [11:0] addr,
    output reg  [7:0]  data
);

    reg [7:0] mem [0:4095];

    initial begin
        $readmemh(INIT_FILE, mem);
    end

    always @(posedge clk_50m) begin
        data <= mem[addr];
    end

endmodule
