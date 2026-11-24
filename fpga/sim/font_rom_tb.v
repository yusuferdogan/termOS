// font_rom_tb.v — font_rom icin kendini kontrol eden testbench
//
// 4096 adresin tamamini okur ve hex dosyasinin testbench'teki kopyasiyla
// karsilastirir; verinin adresten tam 1 cevrim sonra ciktigini da sinar.
// Ayrica birkac bilinen karakterin (bosluk, dolu blok) icerigini kontrol eder.

`timescale 1ns / 1ps

module font_rom_tb;

    reg clk = 1'b0;
    always #10 clk = ~clk;

    reg  [11:0] addr = 12'd0;
    wire [7:0]  data;

    font_rom #(.INIT_FILE("quartus/font8x16.hex")) dut (
        .clk_50m (clk),
        .addr    (addr),
        .data    (data)
    );

    reg [7:0] ref_mem [0:4095];
    integer   i, errors, nonzero;

    initial begin
        errors = 0;
        nonzero = 0;
        $readmemh("quartus/font8x16.hex", ref_mem);

        // Her adres: adresi ver, 1 cevrim sonra veriyi kontrol et
        for (i = 0; i < 4096; i = i + 1) begin
            @(negedge clk);
            addr = i[11:0];
            @(negedge clk);     // arada bir yukselen kenar gecti
            if (data !== ref_mem[i]) begin
                errors = errors + 1;
                if (errors <= 10)
                    $display("  HATA: adres %0d veri %h, beklenen %h", i, data, ref_mem[i]);
            end
            if (ref_mem[i] !== 8'h00) nonzero = nonzero + 1;
        end

        // Bilinen karakterler
        for (i = 0; i < 16; i = i + 1) begin
            if (ref_mem[8'h20 * 16 + i] !== 8'h00) begin
                errors = errors + 1;
                $display("  HATA: bosluk (0x20) satir %0d bos degil", i);
            end
            if (ref_mem[8'hDB * 16 + i] !== 8'hFF) begin
                errors = errors + 1;
                $display("  HATA: dolu blok (0xDB) satir %0d = %h", i, ref_mem[8'hDB * 16 + i]);
            end
        end
        // Dosya gercekten yuklendi mi (bos/X degil mi)
        if (nonzero < 1000) begin
            errors = errors + 1;
            $display("  HATA: fontta yalnizca %0d dolu satir var (dosya yuklenmedi mi?)", nonzero);
        end

        $display("font_rom_tb: 4096 adres, %0d dolu satir, %0d hata", nonzero, errors);
        if (errors == 0) $display("PASS: font_rom_tb");
        else             $display("FAIL: font_rom_tb");
        $finish;
    end

endmodule
