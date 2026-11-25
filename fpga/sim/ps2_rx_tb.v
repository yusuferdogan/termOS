// ps2_rx_tb.v — ps2_rx icin kendini kontrol eden testbench
//
// Bir PS/2 klavye modeli (ps2_send) cerceveleri gercek zamanlamayla uretir:
// veri saat yukseldikten 2 us sonra degisir, saatin dusen kenarinda gecerlidir.
//
// Senaryolar:
//   1. 'A' tusu: 0x1C
//   2. birakma kodu: 0xF0, 0x1C
//   3. hatali parite            -> cerceve atilir
//   4. hatali bitis biti (0)    -> atilir
//   5. hatali baslangic biti (1)-> atilir
//   6. 256 kodun tamami, rastgele saat hizinda (10-16,7 kHz)
//   7. saat kenarlarinda parazit (filtreden kisa ziplamalar) -> yine tek kenar
//   8. bostayken saat hattinda kisa parazit -> hicbir sey alinmaz
//   9. yarim cerceve + zaman asimi -> sonraki cerceve dogru alinir
//  10. yarim cerceve, zaman asimi BEKLENMEDEN yeni cerceve -> (kontrol deneyi)
//      alici kayik kalir; zaman asiminin gercekten gerekli oldugunu gosterir
//
// Calistirma: fpga/ klasorunde `make sim`

`timescale 1ns / 1ps

module ps2_rx_tb;

    localparam FILTER  = 256;           // 5,12 us
    localparam TIMEOUT = 100_000;       // 2 ms

    reg clk = 1'b0;
    reg rst_n = 1'b0;
    always #10 clk = ~clk;

    reg ps2_clk = 1'b1;
    reg ps2_data = 1'b1;

    wire [7:0] code;
    wire       valid;

    ps2_rx #(.FILTER_CYCLES(FILTER), .TIMEOUT_CYCLES(TIMEOUT)) dut (
        .clk_50m (clk), .rst_n (rst_n),
        .ps2_clk (ps2_clk), .ps2_data (ps2_data),
        .code (code), .valid (valid)
    );

    integer errors = 0;
    integer checks = 0;
    integer seed = 7;

    // alinan kodlar
    reg [7:0] got [0:1023];
    integer   got_n = 0;
    always @(posedge clk) begin
        if (valid) begin
            got[got_n] = code;
            got_n = got_n + 1;
        end
    end

    task fail;
        input [8*48:1] what;
        input integer  g;
        input integer  w;
        begin
            errors = errors + 1;
            if (errors <= 25) $display("  HATA t=%0t: %0s = %0h, beklenen %0h", $time, what, g, w);
        end
    endtask

    integer half_us = 40;               // saat yari periyodu (us)
    reg     glitchy = 1'b0;             // kenarlarda parazit uret

    // Saatin bir kenari; glitchy ise once birkac kisa ziplama (her biri 200 ns)
    task clk_edge;
        input level;
        integer g;
        begin
            if (glitchy) begin
                for (g = 0; g < 3; g = g + 1) begin
                    ps2_clk = level;  #200;
                    ps2_clk = ~level; #200;
                end
            end
            ps2_clk = level;
        end
    endtask

    // Bir bit gonder
    task ps2_bit;
        input b;
        begin
            // Gercek klavyeler veriyi saat yukseldikten kisa sure sonra degistirir.
            // Burada 2 us: alici veriyi YUKSELEN kenarda ornekleseydi (filtre
            // gecikmesi ~5 us) bir sonraki biti okurdu.
            ps2_data = b;
            #(half_us * 1000 - 2000);
            clk_edge(1'b0);
            #(half_us * 1000);
            clk_edge(1'b1);
            #2000;
        end
    endtask

    // Bir cerceve gonder. bad_parity / stop_bit / start_bit ile bozulabilir.
    task ps2_send;
        input [7:0] d;
        input       bad_parity;
        input       start_bit;
        input       stop_bit;
        integer k;
        begin
            ps2_bit(start_bit);
            for (k = 0; k < 8; k = k + 1) ps2_bit(d[k]);
            ps2_bit(~(^d) ^ bad_parity);        // tek parite
            ps2_bit(stop_bit);
            ps2_data = 1'b1;
            #(half_us * 1000);
        end
    endtask

    task good;
        input [7:0] d;
        begin ps2_send(d, 1'b0, 1'b0, 1'b1); end
    endtask

    // Simdiye kadar tam olarak n kod alinmis olmali; sonuncusu want
    task expect_count;
        input [8*48:1] what;
        input integer  n;
        begin
            #2000;
            checks = checks + 1;
            if (got_n !== n) fail(what, got_n, n);
        end
    endtask

    integer i, n0;

    initial begin
        #100 rst_n = 1'b1;
        #1000;

        // 1. 'A'
        good(8'h1C);
        expect_count("1: kod sayisi", 1);
        checks = checks + 1; if (got[0] !== 8'h1C) fail("1: kod", got[0], 8'h1C);

        // 2. birakma: F0 1C
        good(8'hF0); good(8'h1C);
        expect_count("2: kod sayisi", 3);
        checks = checks + 1; if (got[1] !== 8'hF0) fail("2: ilk kod", got[1], 8'hF0);
        checks = checks + 1; if (got[2] !== 8'h1C) fail("2: ikinci kod", got[2], 8'h1C);

        // 3. hatali parite
        ps2_send(8'h1C, 1'b1, 1'b0, 1'b1);
        expect_count("3: hatali parite alindi", 3);
        // 4. hatali bitis biti
        ps2_send(8'h1C, 1'b0, 1'b0, 1'b0);
        expect_count("4: hatali bitis alindi", 3);
        // 5. hatali baslangic biti
        ps2_send(8'h1C, 1'b0, 1'b1, 1'b1);
        expect_count("5: hatali baslangic alindi", 3);
        // hatali cercevelerden sonra alici hizada mi
        good(8'h5A);
        expect_count("5: hatalardan sonra kod sayisi", 4);
        checks = checks + 1; if (got[3] !== 8'h5A) fail("5: hatalardan sonra kod", got[3], 8'h5A);

        // 6. butun kodlar, rastgele hizda (yari periyot 30..50 us)
        n0 = got_n;
        for (i = 0; i < 256; i = i + 1) begin
            half_us = 30 + ({$random(seed)} % 21);
            good(i[7:0]);
        end
        expect_count("6: 256 kod sayisi", n0 + 256);
        for (i = 0; i < 256; i = i + 1) begin
            checks = checks + 1;
            if (got[n0 + i] !== i[7:0]) fail("6: kod", got[n0 + i], i);
        end
        half_us = 40;

        // 7. kenarlarda parazit
        n0 = got_n;
        glitchy = 1'b1;
        good(8'hA5); good(8'h3C); good(8'hFF); good(8'h00);
        glitchy = 1'b0;
        expect_count("7: parazitli 4 kod sayisi", n0 + 4);
        checks = checks + 1; if (got[n0]     !== 8'hA5) fail("7: kod 0", got[n0], 8'hA5);
        checks = checks + 1; if (got[n0 + 1] !== 8'h3C) fail("7: kod 1", got[n0 + 1], 8'h3C);
        checks = checks + 1; if (got[n0 + 2] !== 8'hFF) fail("7: kod 2", got[n0 + 2], 8'hFF);
        checks = checks + 1; if (got[n0 + 3] !== 8'h00) fail("7: kod 3", got[n0 + 3], 8'h00);

        // 8. bostayken kisa parazitler (filtreden kisa: 1 us)
        n0 = got_n;
        for (i = 0; i < 20; i = i + 1) begin
            ps2_clk = 1'b0; #1000; ps2_clk = 1'b1; #3000;
        end
        good(8'h76);
        expect_count("8: bosta parazitten sonra kod sayisi", n0 + 1);
        checks = checks + 1; if (got[n0] !== 8'h76) fail("8: kod", got[n0], 8'h76);

        // 9. yarim cerceve (5 bit), zaman asimi kadar bekle, sonra dogru cerceve
        n0 = got_n;
        ps2_bit(1'b0); ps2_bit(1'b1); ps2_bit(1'b0); ps2_bit(1'b1); ps2_bit(1'b1);
        ps2_data = 1'b1;
        #(TIMEOUT * 20 + 100_000);
        good(8'h29);
        expect_count("9: zaman asimindan sonra kod sayisi", n0 + 1);
        checks = checks + 1; if (got[n0] !== 8'h29) fail("9: kod", got[n0], 8'h29);

        // 10. kontrol deneyi: yarim cerceve, BEKLEMEDEN dogru cerceve -> dogru
        //     kod ALINMAMALI (alici kayik). Zaman asimi olmasaydi 9 da boyle olurdu.
        n0 = got_n;
        ps2_bit(1'b0); ps2_bit(1'b1); ps2_bit(1'b0); ps2_bit(1'b1); ps2_bit(1'b1);
        good(8'h29);
        #2000;
        checks = checks + 1;
        if (got_n > n0 && got[n0] === 8'h29) fail("10: kayik cerceve dogru alindi (test gecersiz)", 1, 0);
        //     toparlanma: zaman asimi + dogru cerceve
        ps2_data = 1'b1;
        #(TIMEOUT * 20 + 100_000);
        n0 = got_n;
        good(8'h66);
        expect_count("10: toparlanma kod sayisi", n0 + 1);
        checks = checks + 1; if (got[n0] !== 8'h66) fail("10: toparlanma kodu", got[n0], 8'h66);

        $display("ps2_rx_tb: %0d kod alindi, %0d kontrol, %0d hata", got_n, checks, errors);
        if (errors == 0) $display("PASS: ps2_rx_tb");
        else             $display("FAIL: ps2_rx_tb");
        $finish;
    end

    initial begin
        #2_000_000_000;
        $display("FAIL: ps2_rx_tb (zaman asimi)");
        $finish;
    end

endmodule
