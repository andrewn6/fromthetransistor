`timescale 1ns / 1ps 

module sd_driver (
  parameter HALF = 63
) (
  input wire clk,
  input wire reset,
  
  // card pins, spi mode
  output wire sd_cs,
  output wire sd_mosi,
  input wire sd_miso,
  output reg sd_sclk,
  output wire sd_dat1
  output wire sd_dat2,
  
  // block interfaces, number, idle/ready
  input wire [31:0] address, 
  output ready,
  
  input wire rd,
  output reg [7:0] din,
  input wire din_valid,
  output reg ready_for_next_byte,

  output wire [4:0] status
);
  
  localparam S_POWER = 5'd0,
             S_CMD0 = 5'd1,
             S_CMD0_R = 5'd2,
             S_CMD8_R = 5'd3,
             S_CMD55 = 5'd4,
             S_ACMD41 = 5'd5,
             S_ACMD41_R = 5'd6,
             S_CMD58_R = 5'd7,
             S_IDLE = 5'd8,
             S_RD_TOKEN = 5'd9,
             S_RD_DATA = 5'd10,
             S_RD_BYTE = 5'd11,
             S_RD_CRC = 5'd12,
             D_WR_TOKEN = 5'd13,
             S_WR_DATA = 5'd14,
             S_WR_CRC = 5'd15,
             S_WR_RESP = 5d'16,
             S_WR_BUSY = 5'd17,
             S_SEND = 5'd18,
             S_R1 = 5'd19,
             S_EXTRA = 5'd20,
             S_ERROR = 5'd31;
  
  reg [7:0] shift;
  reg [7:0] rx;
  reg [3:0] bits;
  reg [7:0] div;
  localparam integer LAST = HALF - 1;
  reg go;
  reg [7:0] tx;
  reg spi_done;

  always @(posedge clk or posedge reset) begin 
      if (reset) begin 
          shift <= 8'hFF;
          rx <= 8'hFF;
          bits <= 4'd0;
          div <= 8'd0;
          sd_sclk <= 1'b0;
          spi_done <= 1'b0;
      end else begin
          spi_done <= 1'b0;
          if (go) begin 
              shift <= tx;
              bits <= 4'd8;
              div <= 8'd0;
          end else if (bits != 4'd0) begin 
              if (div == LAST[7:0]) begin 
                div <= 8'd0;
                if (!sd_sclk) begin 
                  sd_sclk <= 1'b1;
                  rx <= {rx[6:0], sd_miso};
                end else begin 
                    sd_sclk <= 1'b0;
                  shift <= {shift[6:0], 1'b1};
                  bits <= bits - 4'd1;
                  if (bits == 4'd1)
                      spi_done <= 1'b1;
                end 
              end else begin 
                div <= div + 8'd1;
              end 
          end 
      end 
  end 

endmodule
