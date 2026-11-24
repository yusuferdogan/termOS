// text_renderer_tb.v — text_renderer icin kendini kontrol eden testbench
//
// vga_timing + text_ram + font_rom + text_renderer birlikte calistirilir;
// cikis, vga_checker'daki monitor modeliyle piksel piksel karsilastirilir.
//
//   Kare 0: Bellek yazma portundan doldurulur: 256 karakterin tamami ve
//           yazi/arka plan renklerinin cesitli birlesimleri.
//   Kare 1: Dusey boslukta birkac hucre degistirilir (koseler dahil); yeni
//           icerigin bir sonraki karede gorundugu kontrol edilir.
// Her karede 640x480 pikselin tamami ve bosluklarin siyah oldugu sinanir.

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

    text_renderer #(.COLOR_BITS(1)) dut (
        .clk_50m (clk), .rst_n (rst_n),
        .hsync_in (hsync), .vsync_in (vsync), .visible_in (visible), .x (x), .y (y),
        .ram_addr (ram_addr), .ram_data (ram_data),
        .font_addr (font_addr), .font_data (font_data),
        .hsync (out_hs), .vsync (out_vs), .visible (out_vis),
        .r (out_r), .g (out_g), .b (out_b)
    );

    vga_checker #(.FONT_FILE("quartus/font8x16.hex")) chk (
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
        @(posedge clk);

        // out_vis, senkronlarla ayni gecikmede mi: gorunur alan disinda renk yok
        // (vga_checker bosluklarda siyah bekliyor; ayrica bir kontrol gerekmez)

        errors = chk.errors;
        $display("text_renderer_tb: %0d kare, %0d kontrol, %0d hata", chk.frames, chk.checks, errors);
        if (errors == 0 && chk.frames == 2) $display("PASS: text_renderer_tb");
        else                                $display("FAIL: text_renderer_tb");
        $finish;
    end

    initial begin
        #(5 * 840000 * 20);
        $display("FAIL: text_renderer_tb (zaman asimi, %0d kare)", chk.frames);
        $finish;
    end

endmodule
