// key_fifo_tb.v — key_fifo icin kendini kontrol eden testbench
//
// Testbench'te bagimsiz bir kuyruk modeli tutulur; her saat cevriminde
// FIFO'nun ciktilari (bastaki bayt, bos-degil, irq) modelle karsilastirilir.
//
// Senaryolar:
//   1. reset sonrasi bos: rd_data = 0, not_empty = 0, irq = 0
//   2. bosken okuma: hicbir sey olmaz
//   3. 16 bayt yaz -> dolu; 17. ve 18. bayt ATILIR; sira korunur
//   4. ayni cevrimde yazma + okuma (dolu, yarim dolu, tek elemanli)
//   5. isaretcilerin basa donmesi (16'dan fazla toplam yazma)
//   6. 20.000 cevrim rastgele yazma/okuma
//
// Calistirma: fpga/ klasorunde `make sim`

`timescale 1ns / 1ps

module key_fifo_tb;

    reg clk = 1'b0;
    reg rst_n = 1'b0;
    always #10 clk = ~clk;

    reg        wr = 1'b0;
    reg  [7:0] wr_data = 8'h00;
    reg        rd = 1'b0;
    wire [7:0] rd_data;
    wire       not_empty;
    wire       irq;

    key_fifo dut (
        .clk_50m (clk), .rst_n (rst_n),
        .wr (wr), .wr_data (wr_data), .rd (rd),
        .rd_data (rd_data), .not_empty (not_empty), .irq (irq)
    );

    integer errors = 0;
    integer checks = 0;
    integer seed = 3;

    // --- model
    reg [7:0] m [0:15];
    integer   m_head = 0;
    integer   m_count = 0;
    integer   dropped = 0;

    // Model, FIFO ile ayni kenarda guncellenir; ciktilar bir sonraki dusen kenarda karsilastirilir
    always @(posedge clk) begin
        if (rst_n) begin : model
            reg do_wr, do_rd;
            do_wr = wr && (m_count < 16);
            do_rd = rd && (m_count > 0);
            if (wr && !do_wr) dropped = dropped + 1;
            if (do_wr) m[(m_head + m_count) % 16] = wr_data;
            if (do_rd) m_head = (m_head + 1) % 16;
            m_count = m_count + (do_wr ? 1 : 0) - (do_rd ? 1 : 0);
        end
    end

    always @(negedge clk) begin
        if (rst_n) begin
            checks = checks + 1;
            if (not_empty !== (m_count > 0)) begin
                errors = errors + 1;
                if (errors <= 20) $display("  HATA t=%0t: not_empty = %b, model sayisi %0d", $time, not_empty, m_count);
            end
            if (irq !== (m_count > 0)) begin
                errors = errors + 1;
                if (errors <= 20) $display("  HATA t=%0t: irq = %b, model sayisi %0d", $time, irq, m_count);
            end
            if (rd_data !== (m_count > 0 ? m[m_head] : 8'h00)) begin
                errors = errors + 1;
                if (errors <= 20) $display("  HATA t=%0t: rd_data = %h, beklenen %h", $time, rd_data,
                                           (m_count > 0 ? m[m_head] : 8'h00));
            end
        end
    end

    // Bir cevrimlik islem (dusen kenarda girisleri kur)
    task op;
        input        w;
        input [7:0]  d;
        input        r;
        begin
            @(negedge clk);
            wr = w; wr_data = d; rd = r;
            @(negedge clk);
            wr = 1'b0; rd = 1'b0;
        end
    endtask

    integer i;

    initial begin
        #95 rst_n = 1'b1;

        // 1-2. bos ve bosken okuma
        op(1'b0, 8'h00, 1'b1);
        op(1'b0, 8'h00, 1'b1);

        // 3. doldur, tasir
        for (i = 0; i < 16; i = i + 1) op(1'b1, 8'h10 + i, 1'b0);
        op(1'b1, 8'hEE, 1'b0);
        op(1'b1, 8'hEF, 1'b0);
        checks = checks + 1;
        if (dropped !== 2) begin errors = errors + 1; $display("  HATA: atilan bayt %0d, beklenen 2", dropped); end

        // 4a. doluyken ayni anda yaz + oku: yazma atilir (o cevrimde hala dolu), okuma olur
        op(1'b1, 8'hA0, 1'b1);
        // 4b. yarim doluyken ayni anda yaz + oku
        for (i = 0; i < 7; i = i + 1) op(1'b0, 8'h00, 1'b1);
        op(1'b1, 8'hA1, 1'b1);
        // bosalt
        for (i = 0; i < 20; i = i + 1) op(1'b0, 8'h00, 1'b1);
        // 4c. bosken ayni anda yaz + oku: yazilir, okunmaz
        op(1'b1, 8'hA2, 1'b1);
        // tek elemanliyken ayni anda yaz + oku
        op(1'b1, 8'hA3, 1'b1);
        op(1'b0, 8'h00, 1'b1);

        // 5-6. rastgele
        for (i = 0; i < 20000; i = i + 1) begin
            @(negedge clk);
            // yazma agirlikli ve okuma agirlikli donemler: dolu ve bos sinirlar da gorulsun
            if ((i / 2000) % 2 == 0) begin
                wr = ({$random(seed)} % 4) != 0;
                rd = ({$random(seed)} % 4) == 0;
            end else begin
                wr = ({$random(seed)} % 4) == 0;
                rd = ({$random(seed)} % 4) != 0;
            end
            wr_data = $random(seed);
        end
        @(negedge clk);
        wr = 1'b0; rd = 1'b0;
        @(negedge clk);

        $display("key_fifo_tb: %0d kontrol, %0d bayt atildi (dolu), %0d hata", checks, dropped, errors);
        if (dropped < 100) begin
            errors = errors + 1;
            $display("  HATA: rastgele testte dolu durumu yeterince gorulmedi");
        end
        if (errors == 0) $display("PASS: key_fifo_tb");
        else             $display("FAIL: key_fifo_tb");
        $finish;
    end

endmodule
