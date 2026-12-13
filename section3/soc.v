// UART tiny address decoder 

// memory mapings:
// 0x40001000 uart DATA 
// 0x40001004 uart STATUS
// everything else 
`timescale 1ns / 1ps 

module soc #(
  parameter SD_HALF = 63 // sd clock half period, the sim passes a small one 
) ( input wire clk,
    input wire reset,
    input wire boot_rom,
    input wire [31:0] mem_rdata,
    output wire [31:0] mem_addr,
    output wire [31:0] mem_wdata,
    output wire mem_we,
    output wire mem_byte,
    // serial 
    input wire uart_rx,
    output wire uart_tx,
    output wire halted,

    input wire mii_tx_clk,
    input wire mii_rx_clk,
    input wire[3:0] mii_rxd,
    input wire mii_rx_dv,
    output wire [3:0] mii_txd,
    output wire mii_tx_en,
    output wire mdc,
    inout wire mdio,

    // sd card  its spi mode 
    output wire sd_cs,
    output wire sd_mosi,
    input wire sd_miso,
    output wire sd_sclk,
    output wire sd_dat1,
    output wire sd_dat2
);

    wire [31:0] va;
    wire [31:0] va_wdata;
    wire [31:0] va_rdata;
    wire va_we;
    wire va_byte;
    wire mem_req;
    wire stall;
    wire fault;
    wire cpu_user;
    wire timer_irq;
    wire mem_wait;

    wire [31:0] cpu_addr;
    wire [31:0] cpu_wdata;
    wire cpu_we;
    wire cpu_byte;
    reg [31:0] cpu_rdata;

    arm7_cpu cpu (
        .clk(clk),
        .reset(reset),
        .reset_pc(boot_rom ? 32'h00000000 : 32'h00010000),
        .sram_data_in(va_rdata),
        .sram_addr(va),
        .sram_data_out(va_wdata),
        .sram_we(va_we),
        .sram_byte(va_byte),
        .halted(halted),
        .stall(stall || mem_wait),
        .mem_req(mem_req),
        .abort(fault),
        .user_mode(cpu_user),
        .irq(timer_irq)
    );

    mmu mmu0(
        .clk(clk),
        .reset(reset),
        .va(va),
        .cpu_wdata(va_wdata),
        .cpu_we(va_we),
        .cpu_byte(va_byte),
        .mem_req(mem_req),
        .mem_wait(mem_wait),
        .user(cpu_user),
        .cpu_rdata(va_rdata),
        .stall(stall),
        .fault(fault),
        .pa(cpu_addr),
        .mem_wdata(cpu_wdata),
        .mem_we(cpu_we),
        .mem_byte(cpu_byte),
        .mem_rdata(cpu_rdata)
    );

    // 16-byte uart window at 0x40001000
    wire uart_sel = (cpu_addr[31:4] == 28'h4000100);
    wire [3:0] uart_reg = cpu_addr[3:0];

    wire [7:0] rx_byte;
    wire rx_pulse;
    wire tx_ready;

    // rx fifo: 64 bytes. the pointers have one extra bit, so full
    // (same slot, one lap apart) looks different from empty
    reg [7:0] rx_fifo [0:63];
    reg [6:0] rx_wr;
    reg [6:0] rx_rd;
    wire rx_valid = (rx_wr != rx_rd);
    wire rx_full = (rx_wr[5:0] == rx_rd[5:0]) && (rx_wr[6] != rx_rd[6]);

    uart u (
        .clk(clk),
        .reset(reset),
        .rx(uart_rx),
        .tx(uart_tx),
        .data_in(cpu_wdata[7:0]),
        .wr_en(uart_sel && cpu_we && uart_reg == 4'h0),
        .data_out(rx_byte),
        .rx_ready(rx_pulse),
        .tx_ready(tx_ready)
    );

    // mem_req: only a real load pops, not an address left on the bus
    wire data_read = uart_sel && mem_req && !cpu_we && uart_reg == 4'h0;

    always @(posedge clk)
      if (rx_pulse && !rx_full) rx_fifo[rx_wr[5:0]] <= rx_byte;

    always @(posedge clk or posedge reset) begin 
      if (reset) begin 
        rx_wr <= 7'd0;
        rx_rd <= 7'd0;
      end else begin
        if (rx_pulse && !rx_full) rx_wr <= rx_wr + 7'd1;
        if (data_read && rx_valid) rx_rd <= rx_rd + 7'd1;
      end 
    end

    localparam ETH_BASE = 32'h40002000;
    wire eth_sel = (cpu_addr >= ETH_BASE) && (cpu_addr < 32'h40005000);
    wire [31:0] eth_addr = cpu_addr - ETH_BASE;
    wire rxbuf_sel = eth_sel && (eth_addr >= 32'h2000);
    // slow reads (sram, eth rx buffer) stall the cpu one cycle for their data
    wire ext_sel = (cpu_addr[31:28] != 4'h4);
    wire slow_read = mem_req && !cpu_we && (ext_sel || rxbuf_sel);
    reg read_pending;
    always @(posedge clk or posedge reset)
        if (reset) read_pending <= 1'b0;
        else read_pending <= slow_read && !read_pending;
    assign mem_wait = slow_read && !read_pending;
    wire rom_sel = (cpu_addr[31:8] == 24'd0);
    wire [31:0] rom_rdata;
    bootrom rom0 (.clk(clk), .addr(cpu_addr[7:2]), .data(rom_rdata));
    wire [31:0] eth_rdata;

    ethernet eth (
        .clk(clk),
        .reset(reset),
        .addr(eth_addr),
        .data_in(cpu_wdata),
        .wr_en(eth_sel && cpu_we),
        .rd_en(eth_sel && !cpu_we),
        .data_out(eth_rdata),
        .mii_tx_clk(mii_tx_clk),
        .mii_rx_clk(mii_rx_clk),
        .mii_rxd(mii_rxd),
        .mii_rx_dv(mii_rx_dv),
        .mii_tx_en(mii_tx_en),
        .mii_txd(mii_txd),
        .mdc(mdc),
        .mdio(mdio)
    );

    wire timer_sel = (cpu_addr[31:4] == 28'h4000700);
    wire [31:0] timer_rdata;

    timer t (
        .clk(clk),
        .reset(reset),
        .addr(cpu_addr[3:0]),
        .wdata(cpu_wdata),
        .we(timer_sel && cpu_we),
        .rdata(timer_rdata),
        .irq(timer_irq)
    );
    
    wire sd_sel = (cpu_addr[31:4] == 28'h4000800);
    wire [3:0] sd_reg = cpu_addr[3:0];
    reg [31:0] sd_block;
    wire [7:0] sd_dout;
    wire sd_ready;
    wire sd_avail;
    wire sd_next;
    wire [4:0] sd_state;

    always @(posedge clk or posedge reset)
        if (reset) sd_block <= 32'd0;
        else if (sd_sel && cpu_we && sd_reg == 4'h8) sd_block <= cpu_wdata;

    sd #(.HALF(SD_HALF)) sdc (
        .clk(clk),
        .reset(reset),
        .sd_cs(sd_cs),
        .sd_mosi(sd_mosi),
        .sd_miso(sd_miso),
        .sd_sclk(sd_sclk),
        .sd_dat1(sd_dat1),
        .sd_dat2(sd_dat2),
        .address(sd_block),
        .ready(sd_ready),
        .rd(sd_sel && cpu_we && sd_reg == 4'hC && cpu_wdata[0]),
        .dout(sd_dout),
        .byte_available(sd_avail),
        .byte_ack(sd_sel && mem_req && !cpu_we && sd_reg == 4'h0),
        .wr(sd_sel && cpu_we && sd_reg == 4'hC && cpu_wdata[1]),
        .din(cpu_wdata[7:0]),
        .din_valid(sd_sel && cpu_we && sd_reg == 4'h0),
        .ready_for_next_byte(sd_next),
        .status(sd_state)
    );

    always @(*) begin
        if (uart_sel) begin 
            case (uart_reg)
            4'h0: cpu_rdata = {24'b0, rx_fifo[rx_rd[5:0]]};
            4'h4: cpu_rdata = {30'b0, rx_valid, tx_ready};
            default: cpu_rdata = 32'd0;
            endcase 
        end else if (eth_sel) begin 
            cpu_rdata = eth_rdata;
        end else if (timer_sel) begin 
            cpu_rdata = timer_rdata;
        end else if (sd_sel) begin 
          case (sd_reg)
          4'h0: cpu_rdata = {24'b0, sd_dout};
          4'h4: cpu_rdata = {29'b0, sd_ready, sd_avail, sd_next};
          4'h8: cpu_rdata = sd_block;
          default: cpu_rdata = {27'b0, sd_state};
          endcase
        end else if (rom_sel) begin 
          cpu_rdata = rom_rdata;
        end else begin
            cpu_rdata = mem_rdata;
        end
    end 


    assign mem_addr = cpu_addr;
    assign mem_wdata = cpu_wdata;
    assign mem_we = cpu_we && !uart_sel && !eth_sel && !timer_sel && !sd_sel;
    assign mem_byte = cpu_byte;
endmodule
