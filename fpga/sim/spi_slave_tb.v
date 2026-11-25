// spi_slave_tb.v — spi_slave icin kendini kontrol eden testbench
//
// Bir SPI master modeli (mod 0, MSB once) uc farkli hizda bayt gonderir:
// 1 MHz, 2 MHz ve ~6 MHz. SCK, 50 MHz saate gore asenkrondur (yarim periyot
// 20 ns'nin kati degil, cerceve baslangiclari rastgele kaydirilir).
// Kontroller:
//   - alinan baytlar gonderilenlerle ayni, sayi da ayni (eksik/fazla rx_valid yok)
//   - MISO: cercevenin ilk baytinda o andaki tx_byte, sonraki baytlarda ust
//     modulun bir onceki bayta verdigi cevap (burada ~onceki_bayt)
//   - NSS bayt ortasinda yukselirse yarim bayt atilir, sonraki cerceve duzgun
//   - frame_end her cerceve sonunda bir kez
//   - NSS pasifken MISO yuksek empedans

`timescale 1ns / 1ps

module spi_slave_tb;

    reg clk = 1'b0;
    reg rst_n = 1'b0;
    always #10 clk = ~clk;

    reg  sck = 1'b0, mosi = 1'b0, nss = 1'b1;
    wire miso;

    wire [7:0] rx_byte;
    wire       rx_valid;
    reg  [7:0] tx_byte;
    wire       active, frame_end;

    spi_slave dut (
        .clk_50m (clk), .rst_n (rst_n),
        .spi_sck (sck), .spi_mosi (mosi), .spi_nss (nss), .spi_miso (miso),
        .rx_byte (rx_byte), .rx_valid (rx_valid), .tx_byte (tx_byte),
        .active (active), .frame_end (frame_end)
    );

    // "Ust modul": rx_valid'den 1 cevrim sonra cevabi hazirlar (cmd_decoder gibi)
    always @(posedge clk or negedge rst_n) begin
        if (!rst_n)        tx_byte <= 8'h5A;
        else if (rx_valid) tx_byte <= ~rx_byte;
    end

    integer errors = 0;
    integer checks = 0;
    integer rx_count = 0;
    integer frame_ends = 0;
    reg [7:0] last_rx;

    always @(posedge clk) begin
        if (rx_valid) begin
            rx_count = rx_count + 1;
            last_rx  = rx_byte;
        end
        if (frame_end) frame_ends = frame_ends + 1;
    end

    integer half;       // SCK yarim periyodu, ns
    reg [7:0] q;        // master'in MISO'dan okudugu bayt
    integer seed;

    task check;
        input          cond;
        input [8*40:1] what;
        input integer  got;
        input integer  want;
        begin
            checks = checks + 1;
            if (!cond) begin
                errors = errors + 1;
                if (errors <= 20)
                    $display("  HATA t=%0t (yarim periyot %0d ns): %0s = %0h, beklenen %0h",
                             $time, half, what, got, want);
            end
        end
    endtask

    task spi_begin;
        begin
            #({$random(seed)} % 20);        // saate gore rastgele faz
            nss = 1'b0;
            #(half);
        end
    endtask

    task spi_bits;          // n bit gonder (MSB'den baslayarak)
        input [7:0]  d;
        input integer n;
        integer i;
        begin
            for (i = 7; i > 7 - n; i = i - 1) begin
                mosi = d[i];
                #(half);
                q[i] = miso;                // master yukselen kenarda ornekler
                sck  = 1'b1;
                #(half);
                sck  = 1'b0;
            end
        end
    endtask

    task spi_end;
        begin
            #(half);
            nss = 1'b1;
            #(half + 100);
        end
    endtask

    integer f, k, len, total_sent, ends_before;
    reg [7:0] d, expect_miso;

    task run_speed;
        input integer half_ns;
        begin
            half = half_ns;
            total_sent = rx_count;
            for (f = 0; f < 40; f = f + 1) begin
                len = 1 + ({$random(seed)} % 6);
                ends_before = frame_ends;
                expect_miso = tx_byte;                  // cerceve basinda yuklenecek deger
                spi_begin;
                for (k = 0; k < len; k = k + 1) begin
                    d = $random(seed);
                    spi_bits(d, 8);
                    check(q === expect_miso, "MISO bayti", q, expect_miso);
                    #1;
                    expect_miso = ~d;                   // ust modulun cevabi sonraki baytta
                    total_sent = total_sent + 1;
                end
                spi_end;
                check(last_rx === d, "son alinan bayt", last_rx, d);
                check(rx_count == total_sent, "alinan bayt sayisi", rx_count, total_sent);
                check(frame_ends == ends_before + 1, "frame_end sayisi", frame_ends, ends_before + 1);
                check(miso === 1'bz, "NSS pasifken MISO", miso, 1'bz);
            end

            // Yarim bayt: 5 bit gonder, NSS'i kaldir -> rx_valid olmamali
            total_sent = rx_count;
            spi_begin;
            spi_bits(8'hFF, 5);
            spi_end;
            check(rx_count == total_sent, "yarim bayttan sonra bayt sayisi", rx_count, total_sent);

            // Sonraki cerceve bit hizasini korumali
            spi_begin;
            spi_bits(8'hC3, 8);
            spi_bits(8'h3C, 8);
            spi_end;
            check(rx_count == total_sent + 2, "iptalden sonra bayt sayisi", rx_count, total_sent + 2);
            check(last_rx === 8'h3C, "iptalden sonra son bayt", last_rx, 8'h3C);
            check(q === 8'h3C, "iptalden sonra MISO (~0xC3)", q, 8'h3C);
        end
    endtask

    initial begin
        seed = 32'h5B1_0001;
        q = 8'h00;
        repeat (5) @(posedge clk);
        rst_n = 1'b1;
        repeat (5) @(posedge clk);
        check(miso === 1'bz, "baslangicta MISO", miso, 1'bz);

        run_speed(500);     // 1 MHz
        run_speed(250);     // 2 MHz
        run_speed(83);      // ~6 MHz (6,02 MHz)

        $display("spi_slave_tb: %0d bayt alindi, %0d kontrol, %0d hata", rx_count, checks, errors);
        if (errors == 0) $display("PASS: spi_slave_tb");
        else             $display("FAIL: spi_slave_tb");
        $finish;
    end

endmodule
