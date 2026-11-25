// text_renderer_tb.v — text_renderer icin kendini kontrol eden testbench
//
// vga_timing + text_ram + font_rom + text_renderer birlikte calistirilir;
// cikis, vga_checker'daki monitor modeliyle piksel piksel karsilastirilir.
//
//   Kare 0: Bellek yazma portundan doldurulur: 256 karakterin tamami ve
//           yazi/arka plan renklerinin cesitli birlesimleri.
//   Kare 1: Dusey boslukta birkac hucre degistirilir (koseler dahil); yeni
//           icerigin bir sonraki karede gorundugu kontrol edilir.
//   Kare 2: scroll_offset = 7, sabit imlec sag alt kosede (79, 29).
//   Kare 3: scroll_offset = 29, sabit imlec sol ust kosede (0, 0).
//   Kare 4-7: scroll_offset = 13, yanip sonen imlec (40, 15); BLINK_FRAMES = 2
//           oldugu icin imlec iki karede bir gorunup kaybolur.
// Her karede 640x480 pikselin tamami ve bosluklarin siyah oldugu sinanir.
// Imlecin gercekten cizildigi ayrica dogrudan sinanir (referans modelden bagimsiz).

`timescale 1ns / 1ps

module text_renderer_tb;

    reg clk = 1'b0;
    reg rst_n = 1'b0;
    always #10 clk = ~clk;

    wire       pix_en, hsync, vsync, visible;
    wire [9:0] x, y;

    vga_timing u_timing (
        .clk_50m (clk), .rst_n (rst_n), .pix_en (pix_en),
        .hsync (hsync), .vsync (vsync), .visible (visible), .x (x), .y (y)
    );

    reg         we    = 1'b0;
    reg  [11:0] waddr = 12'd0;
    reg  [15:0] wdata = 16'd0;
    wire [11:0] ram_addr;
    wire [15:0] ram_data;
    wire [11:0] font_addr;
    wire [7:0]  font_data;

    text_ram #(.INIT_FILE("quartus/bootscreen.hex")) u_ram (
        .clk_50m (clk), .we (we), .waddr (waddr), .wdata (wdata),
        .raddr (ram_addr), .rdata (ram_data)
    );

    font_rom #(.INIT_FILE("quartus/font8x16.hex")) u_font (
        .clk_50m (clk), .addr (font_addr), .data (font_data)
    );

    wire out_hs, out_vs, out_vis, out_r, out_g, out_b;

    reg [4:0] scroll_offset = 5'd0;
    reg [6:0] cursor_x      = 7'd0;
    reg [4:0] cursor_y      = 5'd0;
    reg [1:0] cursor_mode   = 2'd0;

    text_renderer #(.COLOR_BITS(1), .BLINK_FRAMES(2)) dut (
        .clk_50m (clk), .rst_n (rst_n),
        .hsync_in (hsync), .vsync_in (vsync), .visible_in (visible), .x (x), .y (y),
        .scroll_offset (scroll_offset),
        .cursor_x (cursor_x), .cursor_y (cursor_y), .cursor_mode (cursor_mode),
        .ram_addr (ram_addr), .ram_data (ram_data),
        .font_addr (font_addr), .font_data (font_data),
        .hsync (out_hs), .vsync (out_vs), .visible (out_vis),
        .r (out_r), .g (out_g), .b (out_b)
    );

    vga_checker #(.FONT_FILE("quartus/font8x16.hex"), .BLINK_FRAMES(2)) chk (
        .clk (clk), .enable (rst_n), .hs (out_hs), .vs (out_vs),
        .r (out_r), .g (out_g), .b (out_b), .pattern_mode (1'b0)
    );

    integer i, errors;

    // Bir hucreyi hem DUT bellegine hem referans dizisine yazar
    task write_cell;
        input integer addr;
        input [15:0]  value;
        begin
            @(negedge clk);
            we    = 1'b1;
            waddr = addr[11:0];
            wdata = value;
            @(negedge clk);
            we = 1'b0;
            chk.text[addr] = value;
        end
    endtask

    reg [2:0] fg, bg;

    // DUT girislerini ve beklenen degerleri birlikte degistirir (dusey boslukta cagrilir)
    task set_view;
        input integer off, cx, cy, mode;
        begin
            @(negedge clk);
            scroll_offset = off;  cursor_x = cx;  cursor_y = cy;  cursor_mode = mode;
            chk.exp_scroll = off; chk.exp_cur_x = cx; chk.exp_cur_y = cy; chk.exp_cur_mode = mode;
        end
    endtask

    // Imlec hucresinin ortasindaki bir pikselde cikis renginin, hucrenin arka
    // plan rengi OLMADIGINI sayar (bosluk karakterinde imlec varsa hucre yazi
    // rengiyle dolar). Referans modelden bagimsiz, dogrudan bir kontrol.
    integer cursor_lit_frames;
    initial cursor_lit_frames = 0;

    initial begin
        errors = 0;

        // Reset altindayken bellegi doldur (bellek reset'ten bagimsiz calisir)
        for (i = 0; i < 2400; i = i + 1) begin
            fg = (i / 3) % 8;
            bg = (i / 7) % 8;
            write_cell(i, {1'b0, bg, 1'b0, fg, i[7:0]});
        end
        @(negedge clk);
        rst_n = 1'b1;

        // Kare 0
        wait (chk.frames == 1);

        // Dusey bosluktayiz (vs yeni yukseldi, 33 satir bosluk var): hucreleri degistir
        write_cell(0,    {8'h17, 8'hDB});       // sol ust: dolu blok, beyaz / mavi
        write_cell(79,   {8'h71, 8'h41});       // sag ust: 'A', mavi / beyaz
        write_cell(2320, {8'h24, 8'h5A});       // sol alt: 'Z', kirmizi / yesil
        write_cell(2399, {8'h42, 8'hB1});       // sag alt: tarama, yesil / kirmizi
        write_cell(1240, {8'h60, 8'h23});       // orta: '#', siyah / sari

        // Kare 1
        wait (chk.frames == 2);

        // Kare 2: scroll 7, sabit imlec sag altta
        set_view(7, 79, 29, 1);
        wait (chk.frames == 3);

        // Kare 3: scroll 29, sabit imlec sol ustte
        set_view(29, 0, 0, 1);
        wait (chk.frames == 4);

        // Kare 4-7: yanip sonen imlec. Hucreyi bosluk yap: imlec gorunurken hucre
        // tamamen yazi rengi (beyaz), gorunmezken tamamen arka plan (siyah) olur.
        set_view(13, 40, 15, 2);
        write_cell(((15 + 13) % 30) * 80 + 40, {8'h07, 8'h20});
        for (i = 0; i < 4; i = i + 1) begin
            // imlec hucresinin ortasi: x = 40*8+4, y = 15*16+8
            wait (visible && x == 10'd324 && y == 10'd248);
            repeat (6) @(posedge clk);          // boru hatti gecikmesi + pay
            if ({out_r, out_g, out_b} === 3'b111) cursor_lit_frames = cursor_lit_frames + 1;
            wait (chk.frames == 5 + i);
        end
        @(posedge clk);
        if (cursor_lit_frames != 2) begin
            chk.errors = chk.errors + 1;
            $display("  HATA: yanip sonen imlec 4 karenin %0d'inde gorundu, beklenen 2", cursor_lit_frames);
        end

        // out_vis, senkronlarla ayni gecikmede mi: gorunur alan disinda renk yok
        // (vga_checker bosluklarda siyah bekliyor; ayrica bir kontrol gerekmez)

        errors = chk.errors;
        $display("text_renderer_tb: %0d kare, %0d kontrol, %0d hata", chk.frames, chk.checks, errors);
        if (errors == 0 && chk.frames == 8) $display("PASS: text_renderer_tb");
        else                                $display("FAIL: text_renderer_tb");
        $finish;
    end

    initial begin
        #(12 * 840000 * 20);
        $display("FAIL: text_renderer_tb (zaman asimi, %0d kare)", chk.frames);
        $finish;
    end

endmodule
