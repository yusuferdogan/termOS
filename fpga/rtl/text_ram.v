// text_ram.v — metin bellegi: 80 x 30 = 2400 hucre, hucre basina 16 bit
//
// Hucre = {attr[7:0], karakter[7:0]}; adres = satir * 80 + sutun.
// Karakter ve renk ayni kelimede durur; boylece komut cozucu bir hucreyi tek
// yazmayla gunceller ve ikisi arasinda tutarsizlik olusmaz.
//
// Basit cift portlu RAM (tek saat):
//   - yazma portu : komut cozucu (Asama 3'te baglanacak)
//   - okuma portu : text_renderer; senkron, veri adresten 1 cevrim sonra cikar
// Ayni hucreye ayni cevrimde yazilip okunursa okunan deger tanimsizdir
// (eski ya da yeni); ekranda en fazla bir kare suren tek piksellik bir etkidir.
//
// Quartus bu kalibi M9K blok RAM'e cikarir; hazir IP kullanilmaz.
// Acilis icerigi tools/make_bootscreen.py ile uretilen hex dosyasindan gelir.

module text_ram #(
    parameter INIT_FILE = "bootscreen.hex"  // Quartus proje klasorune gore
) (
    input  wire        clk_50m,
    // yazma portu
    input  wire        we,
    input  wire [11:0] waddr,       // 0..2399
    input  wire [15:0] wdata,       // {attr, karakter}
    // okuma portu
    input  wire [11:0] raddr,       // 0..2399
    output reg  [15:0] rdata
);

    localparam CELLS = 2400;

    // no_rw_check: ayni adrese es zamanli yazma/okuma icin Quartus'un ek
    // bypass mantigi uretmesini engeller (yukaridaki nota bak).
    (* ramstyle = "no_rw_check" *) reg [15:0] mem [0:CELLS-1];

    initial begin
        $readmemh(INIT_FILE, mem);
    end

    always @(posedge clk_50m) begin
        if (we)
            mem[waddr] <= wdata;
        rdata <= mem[raddr];
    end

endmodule
