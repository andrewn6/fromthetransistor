`timescale 1ns / 1ps 

module sd #(
  parameter HALF = 63
) (
  input wire clk,
  input wire reset,
  
  // card pins, spi mode
  output reg sd_cs,
  output wire sd_mosi,
  input wire sd_miso,
  output reg sd_sclk,
  output wire sd_dat1,
  output wire sd_dat2,
  
  // block interfaces, number, idle/ready
  input wire [31:0] address, 
  output wire ready,

  input wire rd,
  output reg [7:0] dout,
  output reg byte_available,
  input wire byte_ack,

  input wire wr,
  input wire [7:0] din,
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
             S_WR_TOKEN = 5'd13,
             S_WR_DATA = 5'd14,
             S_WR_CRC = 5'd15,
             S_WR_RESP = 5'd16,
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
  
  assign sd_mosi = shift[7];
  assign sd_dat1 = 1'b1;
  assign sd_dat2 = 1'b1;

  reg [4:0] state;
  reg [4:0] after;
  reg [47:0] cmd;
  reg [2:0] extra;
  reg [9:0] n;
  reg [7:0] tries;
  reg [7:0] r1;
  reg [31:0] resp;
  reg ccs;
  reg waiting;
  reg [15:0] spent; // bytes clocked since we were last idle

  assign ready = (state == S_IDLE) && !waiting;
  assign status = state;

  wire [31:0] card_addr = ccs ? address : {address[22:0], 9'd0};

  task send(input [7:0] b);
    begin 
      tx <= b;
      go <= 1'b1;
      waiting <= 1'b1;
    end 
  endtask 
  
  task command(input [5:0] c, input [31:0] arg, input [7:0] crc, input [2:0] ex, input [4:0] nxt);
      begin 
        cmd <= {2'b01, c, arg, crc};
        extra <= ex;
        after <= nxt;
        n <= 10'd0;
        state <= S_SEND;
      end 
  endtask

  always @(posedge clk or posedge reset) begin 
      if (reset) begin 
        state <= S_POWER;
        after <= S_POWER;
        cmd <= 48'd0;
        extra <= 3'd0;
        n <= 10'd0;
        tries <= 8'd0;
        r1 <= 8'hFF;
        resp <= 32'd0;
        ccs <= 1'b0;
        waiting <= 1'b0;
        spent <= 16'd0;
        go <= 1'b0;
        tx <= 8'hFF;
        sd_cs <= 1'b1;
        dout <= 8'd0;
        byte_available <= 1'b0;
        ready_for_next_byte <= 1'b0;
      end else begin 
        go <= 1'b0;
        if (waiting) begin 
            if (spi_done) begin
              waiting <= 1'b0;
              spent <= spent + 16'd1;
            end
        end else if (spent == 16'hFFFF) begin
          state <= S_ERROR; // ~1.3s at the real sd clock, the card is stuck
        end else begin 
          case (state)
          S_POWER: begin 
            if (n == 10'd10) begin 
              sd_cs <= 1'b0;
              state <= S_CMD0;
            end else begin
              n <= n + 10'd1;
              send(8'hFF);
            end 
          end   
          
          // this makes it go idle 
          S_CMD0: command(6'd0, 32'd0, 8'h95, 3'd0, S_CMD0_R);
          S_CMD0_R: begin 
            if (r1 == 8'h01)
              command(6'd8, 32'h000001AA, 8'h87, 3'd4, S_CMD8_R);
            else 
              state <= S_CMD0;
          end 
          
          // voltage check, driver echoes 0xAA pattern for card
          S_CMD8_R: begin 
            if (r1 == 8'h01 && resp[7:0] == 8'hAA)
                state <= S_CMD55;
            else 
              state <= S_ERROR;
          end 
          
          S_CMD55: command(6'd55, 32'd0, 8'hFF, 3'd0, S_ACMD41);
          S_ACMD41: command(6'd41, 32'h40000000, 8'hFF, 3'd0,S_ACMD41_R);
          S_ACMD41_R: begin 
            if (r1 == 8'h00)
              command(6'd58, 32'd0, 8'hFF, 3'd4, S_CMD58_R);
            else 
              state <= S_CMD55;
          end 
      

          S_CMD58_R: begin 
            ccs <= resp[30];
            state <= S_IDLE;
          end 
          
          S_IDLE: begin
            spent <= 16'd0;
            if (rd)
              command(6'd17, card_addr, 8'hFF, 3'd0, S_RD_TOKEN);
            else if (wr)
              command(6'd24, card_addr, 8'hFF, 3'd0, S_WR_TOKEN);
          end 

          S_RD_TOKEN: begin 
            if (n == 10'd0 && r1 != 8'h00) begin 
              state <= S_ERROR;
            end else if (n != 10'd0 && rx == 8'hFE) begin
              n <= 10'd0;
              state <= S_RD_DATA;
            end else begin 
              n <= 10'd1;
              send(8'hFF);
            end 
          end 
          S_RD_DATA: begin 
            send(8'hFF);
            state <= S_RD_BYTE;
          end 
          S_RD_BYTE: begin 
            if (!byte_available) begin 
                dout <= rx;
                byte_available <= 1'b1;
            end else if (byte_ack) begin 
              byte_available <= 1'b0;
              n <= n + 10'd1;
              if (n == 10'd511) begin 
                n <= 10'd0;
                state <= S_RD_CRC;
              end else begin
                state <= S_RD_DATA;
              end 
            end 
          end 
          S_RD_CRC: begin 
            if (n == 10'd2) begin 
                state <= S_IDLE;
            end else begin 
              n <= n + 10'd1;
              send(8'hFF);
            end 
          end
          
          S_WR_TOKEN: begin 
            if (r1 != 8'h00) begin 
              state <= S_ERROR;
            end else if (n == 10'd0) begin 
              n <= 10'd1;
              send(8'hFF);
            end else begin 
              n <= 10'd0;
              send(8'hFE);
              state <= S_WR_DATA;
            end 
          end 
          S_WR_DATA: begin
            if (!ready_for_next_byte) begin 
              ready_for_next_byte <= 1'b1;
            end else if (din_valid) begin 
              ready_for_next_byte <= 1'b0;
              send(din);
              n <= n + 10'd1;
              if (n == 10'd511) begin 
                n <= 10'd0;
                state <= S_WR_CRC;
              end 
            end 
          end  
          S_WR_CRC: begin 
            if (n == 10'd2) begin 
                n <= 10'd0;
                send(8'hFF);
                state <= S_WR_RESP;
            end else begin 
              n <= n + 10'd1;
              send(8'hFF);
            end 
          end 

          S_WR_RESP: begin 
            if (rx == 8'hFF) begin 
              send(8'hFF);
            end else if (rx[4:0] == 5'b00101) begin 
              send(8'hFF);
              state <= S_WR_BUSY;
            end else begin 
              state <= S_ERROR;
            end 
          end 
          S_WR_BUSY: begin 
            if (rx == 8'h00)
                send(8'hFF);
            else 
                state <= S_IDLE;
          end 
          S_SEND: begin 
            if (n == 10'd6) begin
                tries <= 8'd0;
                send(8'hFF);
                state <= S_R1;
            end else begin 
              send(cmd[47:40]);
              cmd <= {cmd[39:0], 8'hFF};
              n <= n + 10'd1;
            end 
          end 
          
          S_R1: begin 
              if (!rx[7]) begin 
                r1 <= rx;
                n <= 10'd0;
                if (extra != 3'd0) begin 
                  send(8'hFF);
                  state <= S_EXTRA;
                end else begin 
                  state <= after;
                end 
              end else if (tries == 8'd255) begin
                state <= S_ERROR;
              end else begin 
                tries <= tries + 8'd1;
                send(8'hFF);
              end 
          end 

          S_EXTRA: begin
              resp <= {resp[23:0], rx};
              n <= n + 10'd1;
              if (n == {7'd0, extra} - 10'd1)
                  state <= after;
              else 
                send(8'hFF);
          end 

          default: ;
          endcase
        end
      end
    end
endmodule
