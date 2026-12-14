`timescale 1ns / 1ps

module board (
  input wire clk50,
  input wire key0_n, // reset button 
  input wire uart_rx,
  output wire uart_tx,
  output wire sd_cs,
  output wire sd_mosi,
  input wire sd_miso,
  output wire sd_sclk,
  output wire [7:0] led 
);

  reg [1:0] key_sync = 2'b11;
  reg [1:0] rx_sync = 2'b11;
  always @(posedge clk50) begin 
    key_sync <= {key_sync[0], key0_n};
    rx_sync <= {rx_sync[0], uart_rx};
  end 

  reg [7:0] count = 8'd0;
  reg reset = 1'b1;
  always @(posedge clk50) begin 
    if (!key_sync[1]) count <= 8'd0;
    else if (count != 8'hFF) count <= count + 8'd1;
    reset <= (count != 8'hFF);
  end 

  wire [31:0] mem_addr;
  wire [31:0] mem_wdata;
  wire [31:0] mem_rdata;
  wire mem_we;
  wire mem_byte;
  wire halted;
  
  soc soc0 (
    .clk(clk50),
    .reset(reset),
    .boot_rom(1'b1),
    .mem_rdata(mem_rdata),
    .mem_addr(mem_addr),
    .mem_wdata(mem_wdata),
    .mem_we(mem_we),
    .mem_byte(mem_byte),
    .uart_rx(rx_sync[1]),
    .uart_tx(uart_tx),
    .halted(halted),
    .mii_tx_clk(1'b0),
    .mii_rx_clk(1'b0),
    .mii_rxd(4'd0),
    .mii_rx_dv(1'b0),
    .mii_txd(),
    .mii_tx_en(),
    .mdc(),
    .mdio(),
    .sd_cs(sd_cs),
    .sd_mosi(sd_mosi),
    .sd_miso(sd_miso),
    .sd_sclk(sd_sclk),
    .sd_dat1(),
    .sd_dat2()
  );

  wire prog_sel = (mem_addr >= 32'h00010000) && (mem_addr < 32'h00030000);
  wire stack_sel = (mem_addr[31:14] == 18'h001FF);

  // byte store drives all four lines and enables one 
  wire [31:0] wdata = mem_byte ? {4{mem_wdata[7:0]}} : mem_wdata;
  wire [3:0] lanes = mem_byte ? (4'b0001 << mem_addr[1:0]) : 4'b1111;
  wire [31:0] prog_rdata;
  wire [31:0] stack_rdata;

  ram #(.WORDS(32768)) prog (
      .clk(clk50),
      .addr(mem_addr[16:2]),
      .wdata(wdata),
      .we((mem_we && prog_sel) ? lanes : 4'd0),
      .rdata(prog_rdata)
  );

  ram #(.WORDS(4096)) stack (
    .clk(clk50),
    .addr(mem_addr[13:2]),
    .wdata(wdata),
    .we((mem_we && stack_sel) ? lanes : 4'd0),
    .rdata(stack_rdata)
  );

  reg prog_q;
  reg stack_q;
  reg byte_q;
  reg [1:0] lane_q;
  always @(posedge clk50) begin 
    prog_q <= prog_sel;
    stack_q <= stack_sel;
    byte_q <= mem_byte;
    lane_q <= mem_addr[1:0];
  end 

  wire [31:0] word = prog_q ? prog_rdata : stack_q ? stack_rdata : 32'd0;
  assign mem_rdata = byte_q ? {24'd0, word[8*lane_q +: 8]} : word;

  assign led = {6'd0, !reset, halted};
endmodule
