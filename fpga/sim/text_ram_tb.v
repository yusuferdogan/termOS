// text_ram_tb.v — text_ram icin kendini kontrol eden testbench
//
//   1. Acilis icerigi: 2400 hucrenin tamami hex dosyasiyla ayni mi
//   2. Yazma/okuma: rastgele hucrelere yaz, geri oku (okuma 1 cevrim gecikmeli)
//   3. we = 0 iken yazilmiyor
//   4. Yazilmayan hucreler bozulmuyor (tum bellek golge kopya ile karsilastirilir)

`timescale 1ns / 1ps

module text_ram_tb;

    reg clk = 1'b0;
    always #10 clk = ~clk;

    reg         we    = 1'b0;
    reg  [11:0] waddr = 12'd0;
    reg  [15:0] wdata = 16'd0;
    reg  [11:0] raddr = 12'd0;
    wire [15:0] rdata;

    text_ram #(.INIT_FILE("quartus/bootscreen.hex")) dut (
        .clk_50m (clk),
        .we      (we),
        .waddr   (waddr),
        .wdata   (wdata),
        .raddr   (raddr),
        .rdata   (rdata)
    );

    reg [15:0] shadow [0:2399];
    integer    i, a, errors, nonblank;
    integer    seed;

    task read_check;
        input integer addr;
        begin
            @(negedge clk);
            raddr = addr[11:0];
            @(negedge clk);
            if (rdata !== shadow[addr]) begin
                errors = errors + 1;
                if (errors <= 10)
                    $display("  HATA: hucre %0d = %h, beklenen %h", addr, rdata, shadow[addr]);
            end
        end
    endtask

    task write_cell;
        input integer addr;
        input [15:0]  value;
        input         enable;
        begin
            @(negedge clk);
            we    = enable;
            waddr = addr[11:0];
            wdata = value;
            @(negedge clk);
            we = 1'b0;
            if (enable) shadow[addr] = value;
        end
    endtask

    initial begin
        errors = 0;
        nonblank = 0;
        seed = 32'h7E57_0001;
        $readmemh("quartus/bootscreen.hex", shadow);

        // 1. acilis icerigi
        for (i = 0; i < 2400; i = i + 1) begin
            read_check(i);
            if (shadow[i][7:0] !== 8'h20) nonblank = nonblank + 1;
        end
        if (nonblank < 100) begin
            errors = errors + 1;
            $display("  HATA: acilis ekraninda yalnizca %0d dolu hucre var", nonblank);
        end

        // 2. rastgele yaz / oku
        for (i = 0; i < 500; i = i + 1) begin
            a = {$random(seed)} % 2400;
            write_cell(a, $random(seed), 1'b1);
            read_check(a);
        end
        // kose hucreleri
        write_cell(0,    16'hA55A, 1'b1);  read_check(0);
        write_cell(2399, 16'h5AA5, 1'b1);  read_check(2399);

        // 3. we = 0 iken yazma olmamali
        for (i = 0; i < 50; i = i + 1) begin
            a = {$random(seed)} % 2400;
            write_cell(a, ~shadow[a], 1'b0);
            read_check(a);
        end

        // 4. tum bellek golge kopya ile ayni mi
        for (i = 0; i < 2400; i = i + 1)
            read_check(i);

        $display("text_ram_tb: %0d dolu acilis hucresi, %0d hata", nonblank, errors);
        if (errors == 0) $display("PASS: text_ram_tb");
        else             $display("FAIL: text_ram_tb");
        $finish;
    end

endmodule
