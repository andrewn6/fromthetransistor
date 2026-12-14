`timescale 1ns / 1ps 

module ram8 #(parameter WORDS = 1024) (
  input wire clk,
  input wire [$clog2(WORDS)-1:0] addr,
  input wire [7:0] wdata,
  input wire we,
  output reg [7:0] rdata
);
  reg [7:0] mem [0:WORDS-1];

  always @(posedge clk)
    if (we) mem[addr] <= wdata;
    else rdata <= mem[addr];
endmodule

module ram #(parameter WORDS = 1024) (
  input wire clk,
  input wire [$clog2(WORDS)-1:0] addr,
  input wire [31:0] wdata,
  input wire [3:0] we,
  output wire [31:0] rdata
);
  genvar i;
  generate 
    for (i = 0; i < 4; i = i + 1) begin : lane
        ram8 #(.WORDS(WORDS)) r (
          .clk(clk),
          .addr(addr),
          .wdata(wdata[8*i +: 8]),
          .we(we[i]),
          .rdata(rdata[8*i +: 8])
        );
    end 
  endgenerate 
endmodule
