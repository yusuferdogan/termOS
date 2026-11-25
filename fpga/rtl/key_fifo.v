// key_fifo.v — 16 baytlik tus FIFO'su
//
// ps2_rx'ten gelen scancode'lari, STM32 SPI'dan okuyana kadar bekletir.
//
//   - Yazma: wr = 1 olan cevrimde wr_data sona eklenir. FIFO doluysa yeni
//     bayt ATILIR (eski tuslar korunur).
//   - Okuma: rd_data her zaman bastaki bayti gosterir (FIFO bossa 0x00).
//     rd = 1 olan cevrimde bas bir ilerler; FIFO bossa hicbir sey olmaz.
//   - Ayni cevrimde hem yazma hem okuma olabilir.
//   - irq: FIFO bos degilken 1 (kaydedicili cikis: pinde ara deger olusmaz).
//
// 16 x 8 bit kucuk oldugu icin M9K yerine mantik hucrelerinde tutulur
// (okuma kombinasyoneldir).

module key_fifo (
    input  wire       clk_50m,
    input  wire       rst_n,
    input  wire       wr,
    input  wire [7:0] wr_data,
    input  wire       rd,
    output wire [7:0] rd_data,
    output wire       not_empty,
    output reg        irq
);

    localparam DEPTH = 16;

    reg [7:0] mem [0:DEPTH-1];
    reg [3:0] wr_ptr;
    reg [3:0] rd_ptr;
    reg [4:0] count;            // 0..16

    wire full    = (count == DEPTH);
    wire do_wr   = wr && !full;
    wire do_rd   = rd && not_empty;
    wire [4:0] next_count = count + {4'd0, do_wr} - {4'd0, do_rd};

    assign not_empty = (count != 5'd0);
    assign rd_data   = not_empty ? mem[rd_ptr] : 8'h00;

    always @(posedge clk_50m) begin
        if (do_wr)
            mem[wr_ptr] <= wr_data;
    end

    always @(posedge clk_50m or negedge rst_n) begin
        if (!rst_n) begin
            wr_ptr <= 4'd0;
            rd_ptr <= 4'd0;
            count  <= 5'd0;
            irq    <= 1'b0;
        end else begin
            if (do_wr)
                wr_ptr <= wr_ptr + 4'd1;        // 16'da kendiliginden basa doner
            if (do_rd)
                rd_ptr <= rd_ptr + 4'd1;
            count <= next_count;
            irq   <= (next_count != 5'd0);
        end
    end

endmodule
