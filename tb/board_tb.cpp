// board_tb.cpp - boots board.v the way a laptop would: the image goes in
// over the uart, then a line of text for the program. there's no memory
// here, the ram is inside the board
//
// run (or just scripts/ftt board):
//   obj_dir_board/sim section4/build/uarttest.bin ping "echo: ping"
#include <verilated.h>
#include "Vboard.h"
#include <cstdio>
#include <cstdint>
#include <string>
#include <vector>

static const int BAUD_DIV = 50000000 / 115200;

int main(int argc, char** argv) {
  if (argc != 4) {
    printf("usage: sim image.bin text expected\n");
    return 1;
  }
  FILE* f = fopen(argv[1], "rb");
  if (!f) { printf("FAIL: cannot open %s\n", argv[1]); return 1; }
  std::vector<uint8_t> image;
  int c;
  while ((c = fgetc(f)) != EOF) image.push_back(c);
  fclose(f);

  // what goes down the wire: 3-byte length, the image, then the text
  std::vector<uint8_t> send;
  for (int i = 0; i < 3; i++) send.push_back((image.size() >> (8 * i)) & 0xFF);
  send.insert(send.end(), image.begin(), image.end());
  for (char* s = argv[2]; *s; s++) send.push_back(*s);
  send.push_back('\n');

  std::vector<int> bits;
  for (uint8_t b : send) {
    bits.push_back(0);
    for (int i = 0; i < 8; i++) bits.push_back((b >> i) & 1);
    bits.push_back(1);
  }

  Vboard* top = new Vboard;
  top->clk50 = 0;
  top->key0_n = 1;
  top->uart_rx = 1;
  top->sd_miso = 1;
  top->eval();

  std::string out;
  bool busy = false;
  int count = 0, bit = 0;
  uint8_t byte = 0;
  uint64_t cycles = 0;
  const uint64_t start = 2000;   // after the power-on reset

  // led0 is the soc's halted
  while (!(top->led & 1) && cycles < 50000000) {
    uint64_t i = cycles < start ? bits.size() : (cycles - start) / BAUD_DIV;
    top->uart_rx = i < bits.size() ? bits[i] : 1;
    top->clk50 = 1;
    top->eval();
    top->clk50 = 0;
    top->eval();
    cycles++;

    // uart decoder: sample the middle of each bit
    if (!busy) {
      if (!top->uart_tx) {
        busy = true;
        count = BAUD_DIV + BAUD_DIV / 2;
        bit = 0;
        byte = 0;
      }
    } else if (--count == 0) {
      if (bit < 8) {
        byte |= top->uart_tx << bit;
        bit++;
        count = BAUD_DIV;
      } else {
        out += (char)byte;
        putchar(byte);
        fflush(stdout);
        busy = false;
      }
    }
  }

  bool halted = top->led & 1;
  bool ok = halted && out.find(argv[3]) != std::string::npos;
  printf("%s after %llu cycles\n", halted ? "halted" : "timeout", (unsigned long long)cycles);
  printf("%s\n", ok ? "BOARD OK" : "BOARD FAIL");
  top->final();
  delete top;
  return ok ? 0 : 1;
}
