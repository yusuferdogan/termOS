// gfx_fifo.v — grafik komut FIFO'su: 256 bayt, "onayli" yazma
//
// SPI'dan gelen grafik komutlari (GFX_CLEAR, LINE, TRI, SWAP) burada bekler;
// rasterizer bir ucgeni yuzlerce mikrosaniyede cizerken SPI yeni komut
// gonderebilir.
//
// Onayli yazma: bir komutun baytlari yazilirken okuyucu onlari GORMEZ.
//   - wr        : bayt gecici olarak eklenir
//   - wr_commit : komut tamamlandi; o ana kadar yazilan baytlar (ayni
//                 cevrimdeki wr dahil) okuyucuya acilir
//   - wr_abort  : komut yarida kaldi (NSS yukseldi) ya da FIFO doldu; son
//                 onaydan beri yazilan baytlar geri alinir
// Boylece rasterizer FIFO'da hicbir zaman yarim komut gormez.
//
// Okuma: rd = 1 ve empty = 0 olan cevrimin SONUNDA rd_data bastaki bayti
// gosterir (senkron okuma: veri bir sonraki cevrimde gecerlidir).
//
// wr_full = 1 iken gelen wr yok sayilir; komut cozucu o komutu wr_abort ile
// tumden atar. half_full: 128 bayttan fazlasi dolu (GFX_STATUS bit 0).
//
// Bellek senkron okundugu icin Quartus M9K'ya cikarir.

module gfx_fifo (
    input  wire       clk_50m,
    input  wire       rst_n,
    // yazma (cmd_decoder)
    input  wire       wr,
    input  wire [7:0] wr_data,
    input  wire       wr_commit,
    input  wire       wr_abort,
    output wire       wr_full,
    output wire       half_full,
    // okuma (gfx_raster)
    input  wire       rd,
    output reg  [7:0] rd_data,
    output wire       empty
);

    localparam DEPTH = 256;

    reg [7:0] mem [0:DEPTH-1];
    reg [8:0] wr_ptr;           // gecici yazma ucu (9 bit: dolu / bos ayrimi icin)
    reg [8:0] commit_ptr;       // okuyucunun gorebildigi son nokta
    reg [8:0] rd_ptr;

    wire [8:0] used = wr_ptr - rd_ptr;          // gecici baytlar dahil

    assign wr_full   = (used == DEPTH);
    assign half_full = (used > DEPTH / 2);
    assign empty     = (rd_ptr == commit_ptr);

    wire do_wr = wr && !wr_full;
    wire do_rd = rd && !empty;

    always @(posedge clk_50m) begin
        if (do_wr)
            mem[wr_ptr[7:0]] <= wr_data;
        if (do_rd)
            rd_data <= mem[rd_ptr[7:0]];
    end

    always @(posedge clk_50m or negedge rst_n) begin
        if (!rst_n) begin
            wr_ptr     <= 9'd0;
            commit_ptr <= 9'd0;
            rd_ptr     <= 9'd0;
        end else begin
            if (wr_abort)
                wr_ptr <= commit_ptr;                   // iptal, ayni cevrimdeki yazmadan onceliklidir
            else if (do_wr)
                wr_ptr <= wr_ptr + 9'd1;
            if (wr_commit && !wr_abort)
                commit_ptr <= wr_ptr + {8'd0, do_wr};
            if (do_rd)
                rd_ptr <= rd_ptr + 9'd1;
        end
    end

endmodule
