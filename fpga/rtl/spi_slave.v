// spi_slave.v — SPI slave, mod 0 (CPOL = 0, CPHA = 0), MSB once
//
// Ayri bir saat alani YOKTUR: SCK, MOSI ve NSS 50 MHz ile 2 FF senkronize
// edilir, kenarlar 50 MHz alaninda bulunur. Bu yuzden SCK en fazla ~6 MHz
// olabilir (yarim periyot >= 4 saat cevrimi).
//
// Alma  : MOSI, SCK'nin yukselen kenarinda orneklenir. 8. bitten sonra
//         rx_byte gecerli olur ve rx_valid 1 cevrim boyunca 1 olur.
// Gonderme: Mod 0'da master da MISO'yu yukselen kenarda ornekler. MISO,
//         yukselen kenar orneklendikten SONRA (gercek kenardan ~2-3 saat
//         cevrimi, yani 40-60 ns sonra) bir sonraki bite gecer; boylece
//         master'in bir sonraki yukselen kenarina kadar neredeyse tam bir SCK
//         periyodu kurulum suresi kalir.
//         Baytin ilk biti: NSS dustugunde ve her baytin bitiminde tx_byte
//         yuklenir. Bayt bitimindeki yukleme, rx_valid'den 2 cevrim sonradir;
//         yani ust modul rx_valid'i gorup tx_byte'i 1 cevrim icinde
//         guncellerse, cevap BIR SONRAKI baytta gider.
//
// NSS yukselirse yarim kalan bayt atilir (rx_valid uretilmez).
// MISO, NSS pasifken yuksek empedanstadir.

module spi_slave (
    input  wire       clk_50m,
    input  wire       rst_n,
    // SPI pinleri (asenkron)
    input  wire       spi_sck,
    input  wire       spi_mosi,
    input  wire       spi_nss,
    output wire       spi_miso,
    // 50 MHz alani
    output reg  [7:0] rx_byte,
    output reg        rx_valid,     // 1 cevrimlik darbe
    input  wire [7:0] tx_byte,      // bir sonraki baytta gonderilecek deger
    output wire       tx_load,      // 1 cevrim: tx_byte bu cevrimde kaydirma yazmacina aliniyor
    output wire       active,       // NSS dusuk (senkronize)
    output wire       frame_end     // NSS yukseldi: 1 cevrimlik darbe
);

    // --- senkronizasyon: [1] = 2 FF sonrasi deger, [2] = bir onceki deger
    reg [2:0] sck_s;
    reg [2:0] nss_s;
    reg [1:0] mosi_s;

    always @(posedge clk_50m or negedge rst_n) begin
        if (!rst_n) begin
            sck_s  <= 3'b000;
            nss_s  <= 3'b111;
            mosi_s <= 2'b00;
        end else begin
            sck_s  <= {sck_s[1:0], spi_sck};
            nss_s  <= {nss_s[1:0], spi_nss};
            mosi_s <= {mosi_s[0], spi_mosi};
        end
    end

    wire sck_rise  = (sck_s[2:1] == 2'b01);
    wire nss_fall  = (nss_s[2:1] == 2'b10);
    wire mosi      = mosi_s[1];

    assign active    = ~nss_s[1];
    assign frame_end = (nss_s[2:1] == 2'b01);

    // --- kaydirma
    reg [2:0] bit_cnt;
    reg [6:0] rx_shift;
    reg [7:0] tx_shift;
    reg       load_d;       // rx_valid'in 1 cevrim gecikmisi: tx_byte'i yukle

    always @(posedge clk_50m or negedge rst_n) begin
        if (!rst_n) begin
            bit_cnt  <= 3'd0;
            rx_shift <= 7'd0;
            tx_shift <= 8'd0;
            rx_byte  <= 8'd0;
            rx_valid <= 1'b0;
            load_d   <= 1'b0;
        end else begin
            rx_valid <= 1'b0;
            load_d   <= rx_valid;

            if (!active) begin
                // Cerceve disinda: yarim bayti at
                bit_cnt <= 3'd0;
            end else if (nss_fall) begin
                // Cerceve basi: ilk baytin ilk bitini hazirla
                bit_cnt  <= 3'd0;
                tx_shift <= tx_byte;
            end else if (sck_rise) begin
                rx_shift <= {rx_shift[5:0], mosi};
                bit_cnt  <= bit_cnt + 3'd1;
                if (bit_cnt == 3'd7) begin
                    rx_byte  <= {rx_shift, mosi};
                    rx_valid <= 1'b1;
                end else begin
                    tx_shift <= {tx_shift[6:0], 1'b0};
                end
            end else if (load_d) begin
                // Bayt bitti; ust modul tx_byte'i guncelledi
                tx_shift <= tx_byte;
            end
        end
    end

    // tx_byte'in yuklendigi cevrim (yukaridaki if zincirindeki iki yukleme dali).
    // Ust modul, o baytta master'a NE gonderildigini bununla bilir (tus FIFO'su icin).
    assign tx_load = active && (nss_fall || (load_d && !sck_rise));

    assign spi_miso = active ? tx_shift[7] : 1'bz;

endmodule
