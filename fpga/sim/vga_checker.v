// vga_checker.v — testbench yardimci modulu: "monitor modeli"
//
// DUT'un ic sinyallerine BAKMADAN, yalnizca VGA cikislarindan (hs, vs, r, g, b)
// bir monitorun yaptigini yapar: senkron darbelerine gore her pikselin ekran
// konumunu bulur ve o konumda olmasi gereken rengi bagimsiz bir referans
// modelden hesaplayip karsilastirir. Boylece goruntunun senkronlara gore
// kaymasi (boru hatti gecikmesinin yanlis dengelenmesi) da yakalanir.
//
// Konum hesabi (640x480@60, 1 piksel = 2 saat cevrimi):
//   - hs yukselen kenarindan 48 piksel (96 cevrim) sonra satirin ilk gorunur
//     pikseli gelir, 640 piksel surer.
//   - vs yukselen kenarindan sonraki 33. hs yukselen kenari, ilk gorunur
//     satirin (y = 0) basindaki senkron darbesinin sonudur.
//
// Referans goruntu:
//   pattern_mode = 0 : metin modu. text[] ve font[] dizilerinden hesaplanir.
//                      text[] dizisini testbench doldurur (hiyerarsik erisim);
//                      BELLEK adresiyle indekslenir. Beklenen scroll ofseti ve
//                      imlec, testbench'in yazdigi exp_* degiskenlerinden okunur
//                      (DUT'tan degil). Yanip sonen imlec icin kareler burada
//                      bagimsiz olarak sayilir.
//   pattern_mode = 1 : Asama 1 renk cubuklari + 4 piksel beyaz cerceve.
//
// DUMP_FRAME >= 0 ise o numarali kare PPM (P3) dosyasina yazilir.
// CHECK = 0 ise piksel karsilastirmasi yapilmaz (yalnizca kare dokmek icin).

`timescale 1ns / 1ps

module vga_checker #(
    parameter FONT_FILE  = "quartus/font8x16.hex",
    parameter BLINK_FRAMES = 16,
    parameter CHECK      = 1,
    parameter DUMP_FRAME = -1,
    parameter DUMP_FILE  = "sim/build/frame.ppm"
) (
    input wire clk,
    input wire enable,          // 0 iken hicbir sey kontrol edilmez
    input wire hs,
    input wire vs,
    input wire r,
    input wire g,
    input wire b,
    input wire pattern_mode
);

    localparam BACK_PORCH_CLKS = 96;        // 48 piksel
    localparam VISIBLE_CLKS    = 1280;      // 640 piksel
    localparam LINE_CLKS       = 1600;      // 800 piksel
    localparam V_BACK_LINES    = 33;
    localparam V_VISIBLE_LINES = 480;
    localparam FRAME_LINES     = 525;

    reg [7:0]  font [0:4095];
    reg [15:0] text [0:2399];               // {attr, karakter}; testbench doldurur

    initial $readmemh(FONT_FILE, font);

    // Beklenen durum (testbench yazar; dusey boslukta degistirilmelidir)
    integer exp_scroll;                     // 0..29
    integer exp_cur_x, exp_cur_y;           // ekran koordinati
    integer exp_cur_mode;                   // 0 gizli, 1 sabit, 2 yanip sonen

    // Yanip sonme modeli: her BLINK_FRAMES'inci vs dusen kenarinda durum degisir
    reg     blink_on;
    integer blink_cnt;

    // Sonuclar (testbench okur)
    integer errors;
    integer frames;                         // tam olarak kontrol edilen kare sayisi
    integer checks;

    // Referans: metin modu
    function [2:0] ref_text;
        input integer px;
        input integer py;
        reg [15:0] cellw;
        reg [7:0]  row_bits;
        reg        inv;
        begin
            cellw    = text[((py / 16 + exp_scroll) % 30) * 80 + (px / 8)];
            row_bits = font[{cellw[7:0], 4'd0} + (py % 16)];
            inv      = ((exp_cur_mode == 1) || (exp_cur_mode == 2 && blink_on)) &&
                       (px / 8 == exp_cur_x) && (py / 16 == exp_cur_y);
            ref_text = (row_bits[7 - (px % 8)] ^ inv) ? cellw[10:8] : cellw[14:12];
        end
    endfunction

    // Referans: renk cubuklari
    function [2:0] ref_pattern;
        input integer px;
        input integer py;
        begin
            if (px < 4 || px >= 636 || py < 4 || py >= 476)
                ref_pattern = 3'b111;
            else
                case (px / 80)
                    0: ref_pattern = 3'b111;        // beyaz
                    1: ref_pattern = 3'b110;        // sari
                    2: ref_pattern = 3'b011;        // camgobegi
                    3: ref_pattern = 3'b010;        // yesil
                    4: ref_pattern = 3'b101;        // mor
                    5: ref_pattern = 3'b100;        // kirmizi
                    6: ref_pattern = 3'b001;        // mavi
                    default: ref_pattern = 3'b000;  // siyah
                endcase
        end
    endfunction

    reg     hs_d, vs_d;
    reg     synced;         // ilk vs yukselen kenari goruldu
    reg     have_hs;        // synced olduktan sonra en az bir hs yukselen kenari goruldu
    integer n;              // vs yukselen kenarindan beri hs yukselen kenari sayisi
    integer c;              // son hs yukselen kenarindan beri cevrim
    integer vis_in_frame;
    integer fd;
    reg     dumping;
    integer px, py;
    reg [2:0] expected;
    reg     in_window;

    initial begin
        errors = 0; frames = 0; checks = 0;
        hs_d = 1'b1; vs_d = 1'b1; synced = 1'b0; have_hs = 1'b0;
        n = 0; c = 0; vis_in_frame = 0; fd = 0; dumping = 1'b0;
        exp_scroll = 0; exp_cur_x = 0; exp_cur_y = 0; exp_cur_mode = 0;
        blink_on = 1'b1; blink_cnt = 0;
    end

    task fail;
        input [8*48:1] what;
        input integer  got;
        input integer  want;
        begin
            errors = errors + 1;
            if (errors <= 20)
                $display("  HATA t=%0t kare=%0d: %0s = %0d, beklenen %0d (satir n=%0d, c=%0d)",
                         $time, frames, what, got, want, n, c);
        end
    endtask

    always @(posedge clk) begin
        if (enable) begin
            // --- hs yukselen kenari: yeni satir
            if (!hs_d && hs) begin
                if (synced) begin
                    if (have_hs) begin
                        checks = checks + 1;
                        if (c + 1 != LINE_CLKS) fail("satir uzunlugu (clk)", c + 1, LINE_CLKS);
                    end
                    have_hs = 1'b1;
                    n = n + 1;
                end
                c = 0;
            end else begin
                c = c + 1;
            end

            // --- vs dusen kenari: yanip sonme sayaci
            if (vs_d && !vs) begin
                if (blink_cnt == BLINK_FRAMES - 1) begin
                    blink_cnt = 0;
                    blink_on  = ~blink_on;
                end else begin
                    blink_cnt = blink_cnt + 1;
                end
            end

            // --- vs yukselen kenari: yeni kare
            if (!vs_d && vs) begin
                if (synced) begin
                    checks = checks + 2;
                    if (n != FRAME_LINES) fail("karedeki satir", n, FRAME_LINES);
                    if (vis_in_frame != VISIBLE_CLKS * V_VISIBLE_LINES)
                        fail("karedeki gorunur cevrim", vis_in_frame, VISIBLE_CLKS * V_VISIBLE_LINES);
                    if (dumping) begin
                        $fclose(fd);
                        dumping = 1'b0;
                    end
                    frames = frames + 1;
                end
                synced = 1'b1;
                n = 0;
                vis_in_frame = 0;
                if (frames == DUMP_FRAME) begin
                    fd = $fopen(DUMP_FILE, "w");
                    $fwrite(fd, "P3\n640 480\n1\n");
                    dumping = 1'b1;
                end
            end

            // --- piksel kontrolu
            if (synced) begin
                in_window = have_hs &&
                            (n >= V_BACK_LINES) && (n < V_BACK_LINES + V_VISIBLE_LINES) &&
                            (c >= BACK_PORCH_CLKS) && (c < BACK_PORCH_CLKS + VISIBLE_CLKS);
                if (in_window) begin
                    px = (c - BACK_PORCH_CLKS) / 2;
                    py = n - V_BACK_LINES;
                    expected = pattern_mode ? ref_pattern(px, py) : ref_text(px, py);
                    vis_in_frame = vis_in_frame + 1;
                    if (dumping && ((c - BACK_PORCH_CLKS) % 2 == 0))
                        $fwrite(fd, "%0d %0d %0d\n", r, g, b);
                end else begin
                    px = -1;
                    py = -1;
                    expected = 3'b000;      // bosluklarda siyah
                end
                if (CHECK) checks = checks + 1;
                if (CHECK && {r, g, b} !== expected) begin
                    errors = errors + 1;
                    if (errors <= 20)
                        $display("  HATA t=%0t kare=%0d: piksel (%0d,%0d) rgb=%b, beklenen %b",
                                 $time, frames, px, py, {r, g, b}, expected);
                end
            end

            hs_d = hs;
            vs_d = vs;
        end
    end

endmodule
