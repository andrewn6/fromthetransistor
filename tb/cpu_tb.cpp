// cpu_tb.cpp - verilator harness for soc (arm7_cpu + uart)
//
// loads a flat image (build.py's *.bin) at the linked base and runs
// until the cpu halts on svc.
//
// the cpu resets to pc = 0x10000 but the toolchain links text at
// 0x10054 (after the elf headers), so the harness plants a one-word
// trampoline branch at 0x10000 pointing at the entry.
//
// memory map (rest is unmapped, fatal on touch):
//   0x00010000 + 2MB   sram: image at 0x10054, results at 0x00100000
//   0x007f0000 + 64KB  stack page below the runtime's sp = 0x00800000
//   0x40001000         uart, decoded inside soc.v (never reaches here)
//
// build (from the repo root, or just scripts/ftt sim):
//   verilator --cc section3/soc.v section3/arm7_cpu.v section3/bootrom.v section2/uart.v section4/ethernet.v \
//     section5/mmu.v section5/timer.v section5/sd.v --exe tb/cpu_tb.cpp \
//     --top-module soc -GSD_HALF=2 -Mdir obj_dir_cpu -o cpu_sim
//   make -C obj_dir_cpu -f Vsoc.mk
// run:
//   ./obj_dir_cpu/cpu_sim section4/build/cputest.bin 0x10054
//   ./obj_dir_cpu/cpu_sim ../section4/build/uarttest.bin 0x10054 --uart ping
//     (--uart feeds the text plus '\n' into the rx pin, from start_cycle
//      if given, else 200000, and skips the
//      cputest checks. anything the cpu sends on tx is printed.)
#include <verilated.h>
#include "Vsoc.h"
#include <vector>
#include <cstdio>
#include <cstdint>
#include <cstring>
#include <cstdlib>
#include <vector>
#include <deque>
#include <string>

static const uint32_t SRAM_BASE = 0x00010000, SRAM_SIZE = 0x00200000;
static const uint32_t DISK_BASE = 0x000C0000, DISK_SIZE = 0x00040000;
static const uint32_t STK_BASE  = 0x007F0000, STK_SIZE  = 0x00010000;
static const uint32_t RESULTS   = 0x00100000;

static const int BAUD_DIV = 50000000 / 115200;

static uint8_t sram[SRAM_SIZE];
static uint8_t stk[STK_SIZE];

static uint8_t* mem_ptr(uint32_t a, uint32_t n, const char* what) {
  if (a >= SRAM_BASE && a + n <= SRAM_BASE + SRAM_SIZE) return sram + (a - SRAM_BASE);
  if (a >= STK_BASE && a + n <= STK_BASE + STK_SIZE) return stk + (a - STK_BASE);
  printf("FATAL: unmapped %s access at 0x%08x\n", what, a);
  exit(1);
}

// real ram is 32 bits wide: a word can't start in the middle of one
static void check_aligned(uint32_t a, const char* what) {
  if ((a & 3) == 0) return;
  printf("FATAL: unaligned word %s at 0x%08x\n", what, a);
  exit(1);
}

static uint32_t read32(uint32_t a) {
  check_aligned(a, "read");
  uint8_t* p = mem_ptr(a, 4, "read");
  return p[0] | (p[1] << 8) | (p[2] << 16) | ((uint32_t)p[3] << 24);
}

static void write32(uint32_t a, uint32_t v) {
  check_aligned(a, "write");
  uint8_t* p = mem_ptr(a, 4, "write");
  p[0] = v; p[1] = v >> 8; p[2] = v >> 16; p[3] = v >> 24;
}

// a pretend sd card on the spi pins, backed by an image file. follows the
// spi-mode protocol a real sdhc card does: cmd0/8/55/41/58/17/24, r1 and
// r3/r7 responses, 0xFE data tokens, a data response and busy after writes.
// crcs are ignored (spi mode only checks them on cmd0 and cmd8).
struct SdCard {
  std::vector<uint8_t> img;
  bool last_sclk = false;
  uint8_t in = 0;  int nin = 0;     // byte coming in on mosi
  uint8_t out = 0xFF; int nout = 0; // byte going out on miso
  std::deque<uint8_t> q;            // bytes queued to send
  uint8_t cmd[6]; int ncmd = 0;
  bool idle = true, app = false;
  int acmd41 = 0;
  int wr = 0;                       // 0 none, 1 want token, 2 data, 3 crc
  uint32_t wr_block = 0; int wr_n = 0;
  int miso = 1;
  int reads = 0, writes = 0;
  std::string fault;                // init, read, write or none: get stuck there, or no card at all
  uint32_t seed = 1;                // fixed, so a failing run fails the same way again

  // 0..n-1, a small lcg is plenty for picking delays
  int rnd(int n) {
    seed = seed * 1103515245 + 12345;
    return (seed >> 16) % n;
  }

  void reply(std::initializer_list<uint8_t> b) {
    int ncr = 1 + rnd(8);           // spi mode allows 1 to 8 bytes of ncr
    for (int i = 0; i < ncr; i++) q.push_back(0xFF);
    for (uint8_t x : b) q.push_back(x);
  }

  void command() {
    uint8_t c = cmd[0] & 0x3F;
    uint32_t arg = (cmd[1] << 24) | (cmd[2] << 16) | (cmd[3] << 8) | cmd[4];
    uint8_t r1 = idle ? 0x01 : 0x00;
    bool was_app = app;
    app = false;
    if (c == 0) { idle = true; reply({0x01}); }
    else if (c == 8) reply({r1, 0x00, 0x00, 0x01, (uint8_t)(arg & 0xFF)});
    else if (c == 55) { app = true; reply({r1}); }
    else if (c == 41 && was_app) {
      if (fault != "init" && ++acmd41 >= 100) idle = false;    // a slow card takes ~100 tries
      reply({(uint8_t)(idle ? 0x01 : 0x00)});
    }
    else if (c == 58) reply({r1, 0xC0, 0xFF, 0x80, 0x00});  // powered up, ccs = 1
    else if (c == 17 && !idle && (uint64_t)arg * 512 + 512 <= img.size()) {
      reply({0x00});
      if (fault == "read") return;            // the data token never comes
      for (int i = rnd(100); i >= 0; i--) q.push_back(0xFF);   // the card looks for the block
      q.push_back(0xFE);
      for (int i = 0; i < 512; i++) q.push_back(img[arg * 512 + i]);
      q.push_back(0xFF); q.push_back(0xFF);   // crc
      reads++;
    }
    else if (c == 24 && !idle && (uint64_t)arg * 512 + 512 <= img.size()) {
      reply({0x00});
      wr = 1; wr_block = arg; wr_n = 0;
    }
    else reply({(uint8_t)(r1 | 0x04)});      // illegal command
  }

  void got(uint8_t b) {
    if (wr == 1) { if (b == 0xFE) { wr = 2; wr_n = 0; } return; }
    if (wr == 2) {
      img[wr_block * 512 + wr_n] = b;
      if (++wr_n == 512) { wr = 3; wr_n = 0; }
      return;
    }
    if (wr == 3) {
      if (++wr_n == 2) {
        wr = 0;
        writes++;
        q.push_back(0x05);                  // data accepted
        int busy = fault == "write" ? 1000000 : 1 + rnd(500);
        for (int i = 0; i < busy; i++) q.push_back(0x00);   // busy
      }
      return;
    }
    if (ncmd == 0 && (b & 0xC0) != 0x40) return;
    cmd[ncmd++] = b;
    if (ncmd == 6) { ncmd = 0; command(); }
  }

  void step(bool cs_n, bool sclk, bool mosi) {
    if (fault == "none") { miso = 1; return; }   // no card: miso floats high (pull-up)
    if (cs_n) { last_sclk = sclk; nin = 0; return; }
    if (sclk && !last_sclk) {               // rising: sample mosi
      in = (in << 1) | mosi;
      if (++nin == 8) { nin = 0; got(in); }
    }
    if (!sclk && last_sclk) {               // falling: next bit out
      if (++nout == 8) {
        nout = 0;
        out = 0xFF;
        if (!q.empty()) { out = q.front(); q.pop_front(); }
      }
    }
    miso = (out >> (7 - nout)) & 1;
    last_sclk = sclk;
  }
};

struct TxDecoder {
  bool busy = false;
  int count = 0, bit = 0;
  uint8_t byte = 0;
  uint8_t last = 0;
  bool prompt = false;   // set when "$ " or "web> " goes by
  int got = -1;          // last byte off the wire, -1 once handled
  std::string text;      // everything printed so far

  void step(int line) {
    if (!busy) {
      if (!line) {
        busy = true;
        count = BAUD_DIV + BAUD_DIV / 2;
        bit = 0;
        byte = 0;
      }
      return;
    }
    if (--count) return;
    if (bit < 8) {
      byte |= line << bit;
      bit++;
      count = BAUD_DIV;
    } else {
      if (line) {
        got = byte;
        if (byte != 5 && byte != 6) {   // recv's control bytes, not text
          putchar(byte);
          text += (char)byte;
          fflush(stdout);
        }
        if (last == '$' && byte == ' ') prompt = true;
        if (byte == ' ' && text.size() >= 5 && text.compare(text.size() - 5, 5, "web> ") == 0)
          prompt = true;
        last = byte;
      }
      busy = false;
    }
  }
};

struct RxDriver {
  std::vector<int> bits;
  uint64_t start = 0;

  void load(const char* s, uint64_t at) {
    start = at;
    bits.clear();
    for (; *s; s++) {
      bits.push_back(0);
      for (int i = 0; i < 8; i++) bits.push_back((*s >> i) & 1);
      bits.push_back(1);
      // then idle like a person typing (~100k cycles a key): the uart
      // holds one byte, so back to back bytes get lost while another
      // process is running
      for (int i = 0; i < 100000 / BAUD_DIV; i++) bits.push_back(1);
    }
  }

  // binary data, back to back with no typing gaps
  void load_raw(const uint8_t* p, size_t n, uint64_t at) {
    start = at;
    bits.clear();
    for (size_t k = 0; k < n; k++) {
      bits.push_back(0);
      for (int i = 0; i < 8; i++) bits.push_back((p[k] >> i) & 1);
      bits.push_back(1);
    }
  }

  int level(uint64_t cyc) {
    if (cyc < start) return 1;
    uint64_t i = (cyc - start) / BAUD_DIV;
    return i < bits.size() ? bits[i] : 1;
  }
};

// the other end of recv.c: 0x05 asks for the header (size and byte sum),
// 0x06 for the next chunk. with no file it answers size 0, so recv
// doesn't hang
struct FileSender {
  std::vector<uint8_t> data;
  size_t pos = 0;
  bool active = false;

  void got(int b, RxDriver& rxd, uint64_t cyc) {
    if (b == 5) {
      uint32_t size = data.size(), sum = 0;
      for (uint8_t x : data) sum += x;
      uint8_t h[8];
      for (int i = 0; i < 4; i++) {
        h[i] = size >> (8 * i);
        h[4 + i] = sum >> (8 * i);
      }
      pos = 0;
      active = size > 0;
      rxd.load_raw(h, 8, cyc);
    } else if (b == 6 && active) {
      size_t n = data.size() - pos;
      if (n > 64) n = 64;
      rxd.load_raw(data.data() + pos, n, cyc);
      pos += n;
      if (pos == data.size()) active = false;
    }
  }
};

// the phy: latches each tx nibble and repeats it back one mii tick
// later, like a real phy repeating a frame onto the wire. can also be
// armed with an injected frame: nibbles go out on rx as if the wire
// delivered them, then control returns to loopback.
struct PhyLoopback {
  int tick = 0;
  uint8_t held_nib = 0;
  bool held_dv = false;
  std::vector<uint8_t> inject;   // armed injection nibbles
  size_t ipos = 0;
  bool injecting = false;
  bool loop = true;              // false (--net): the mac's tx goes to the peer, not back to rx
  uint8_t tx_nib = 0;            // the mac's tx, sampled on each mii rising edge
  bool tx_en = false;

  // arm: build the nibble stream for a whole frame - preamble, sfd,
  // bytes low-nibble-first, crc32 fcs little-endian (the mirror of
  // what the mac's tx side puts on the wire)
  void inject_frame(const uint8_t* bytes, size_t n) {
    inject.clear(); ipos = 0; injecting = true;
    for (int i = 0; i < 14; i++) inject.push_back(0x5);
    inject.push_back(0x5); inject.push_back(0xD);
    for (size_t i = 0; i < n; i++) {
      inject.push_back(bytes[i] & 0xF);
      inject.push_back(bytes[i] >> 4);
    }
    uint32_t c = 0xFFFFFFFFu;
    for (size_t i = 0; i < n; i++) {
      c ^= bytes[i];
      for (int k = 0; k < 8; k++)
        c = (c & 1) ? (c >> 1) ^ 0xEDB88320u : c >> 1;
    }
    c ^= 0xFFFFFFFFu;
    for (int i = 0; i < 4; i++) {
      uint8_t b = (c >> (8 * i)) & 0xFF;
      inject.push_back(b & 0xF);
      inject.push_back(b >> 4);
    }
  }

  void step(Vsoc* top) {
    // mii clocks run at cpu clk / 2: every other cpu cycle is an
    // mii rising edge
    int mii_clk = tick & 1;
    if (mii_clk) {
      tx_nib = top->mii_txd;
      tx_en = top->mii_tx_en;
      if (injecting) {
        if (ipos < inject.size()) {
          held_nib = inject[ipos++];
          held_dv = 1;
        } else {
          held_dv = 0;        // injection done: dv drops, rx finalizes
          injecting = false;
        }
      } else {
        // rising edge: the mac just drove a new nibble (or dropped
        // tx_en). sample it now, present it to rx until the next rise
        held_nib = top->mii_txd;
        held_dv  = loop && top->mii_tx_en;
      }
    }
    top->mii_tx_clk = mii_clk;
    top->mii_rx_clk = mii_clk;
    top->mii_rxd    = held_nib;
    top->mii_rx_dv  = held_dv;
    tick++;
  }
};

// 802.3 fcs, the same crc inject_frame appends
static uint32_t fcs32(const uint8_t* p, size_t n) {
  uint32_t c = 0xFFFFFFFFu;
  for (size_t i = 0; i < n; i++) {
    c ^= p[i];
    for (int k = 0; k < 8; k++)
      c = (c & 1) ? (c >> 1) ^ 0xEDB88320u : c >> 1;
  }
  return c ^ 0xFFFFFFFFu;
}

// the other machine on the wire for --net. "ping": an arp request for
// 10.0.0.2, then an echo request once the arp reply is in. "udp": the
// same, then "hello udp" to port 7 until the echo comes back. "tcp": all
// of that, then a tcp echo on port 7: handshake, "hello tcp", the first
// echo ignored so the kernel has to resend it, then a close from each side
struct NetPeer {
  int stage = 0;                 // 0 send arp, 1 wait reply, 2 send ping, 3 wait reply, 4 done
                                 // (udp: 4 send datagram, 5 wait echo, 6 done)
                                 // (tcp: 7 the tcp exchange, 8 done)
                                 // (tel: 9 wait for the kernel's arp request, 10 echo server
                                 //  on port 7 for conntest, 11 web server on port 80, then
                                 //  telnet client to port 23, 12 done)
  int fails = 0;
  uint8_t me[6] = {2, 0, 0, 0, 0, 1};
  uint8_t them[6] = {0};         // learned from the arp reply
  uint8_t my_ip[4] = {10, 0, 0, 1};
  uint8_t their_ip[4] = {10, 0, 0, 2};
  const char* payload = "hello from the peer";
  bool udp = false;              // --net udp: after the ping, a datagram to port 7 and its echo
  const char* udp_msg = "hello udp";
  int udp_sent_at = 0;           // resent every 2m ticks until the echo is back (port not bound yet)
  bool tcp = false;              // --net tcp
  const char* tcp_msg = "hello tcp";
  uint32_t t_iss = 5000;         // our first seq
  uint32_t t_snd = 0;            // the next seq we send
  uint32_t t_rcv = 0;            // the next seq we want from the kernel
  bool t_synack = false, t_data_acked = false, t_fin_sent = false, t_fin_acked = false;
  int t_echoes = 0;              // the first echo is ignored, so the kernel has to resend it
  int t_syn_at = 0;              // the syn is resent every 2m ticks until the kernel listens
  bool tel = false;              // --net tel: tcp, then connect and telnetd
  int c_kport = 0;               // conntest: the kernel's port, picked by connect
  uint32_t c_snd = 7000, c_rcv = 0;
  bool c_fin_sent = false;
  std::string c_got;             // what conntest sent us
  uint32_t r_snd = 9000, r_rcv = 0;  // telnet client: our port 6001, the kernel's 23
  bool r_synack = false, r_fin_sent = false;
  int r_syn_at = 0;
  int r_step = 0;                // 0 wait for the prompt, 1 sent "echo hi", 2 sent "exit"
  std::string r_got;             // everything the remote shell printed
  int h_kport = 0;               // web: the kernel's port, we serve http on 80
  uint32_t h_snd = 8000, h_rcv = 0;
  std::string h_req, h_reply;
  size_t h_off = 0;              // bytes of h_reply sent so far
  bool h_fin_sent = false, h_closed = false;
  size_t h_pages = 0;            // pages served, h_done after the last of http_paths
  bool h_done = false;
  // tcp frames waiting to go. the kernel polls one frame a tick (50k cycles),
  // so they're spaced well apart or the mac would drop the second
  std::deque<std::vector<uint8_t>> out;
  int last_tx = 0;

  // decoder for the mac's tx, like BootHost::observe
  bool in_frame = false, hunting = true, lo = true;
  uint8_t lo_nib = 0;
  std::vector<uint8_t> f;

  static int get16(const uint8_t* p) { return (p[0] << 8) | p[1]; }
  static void put16(uint8_t* p, int v) { p[0] = v >> 8; p[1] = v; }
  static uint32_t get32(const uint8_t* p) { return (uint32_t)get16(p) << 16 | get16(p + 2); }
  static void put32(uint8_t* p, uint32_t v) { put16(p, v >> 16); put16(p + 2, v & 0xFFFF); }
  static int csum(const uint8_t* p, int n) {
    uint32_t sum = 0;
    for (int i = 0; i + 1 < n; i += 2) sum += get16(p + i);
    if (n & 1) sum += p[n - 1] << 8;
    while (sum >> 16) sum = (sum & 0xFFFF) + (sum >> 16);
    return ~sum & 0xFFFF;
  }

  void check(const char* what, bool ok) {
    printf("peer: %s %s\n", what, ok ? "ok" : "FAIL");
    if (!ok) fails++;
  }

  void send_arp(PhyLoopback& phy) {
    uint8_t b[42];
    memset(b, 0xFF, 6);                          // broadcast
    memcpy(b + 6, me, 6);
    put16(b + 12, 0x0806);
    put16(b + 14, 1); put16(b + 16, 0x0800); b[18] = 6; b[19] = 4;
    put16(b + 20, 1);                            // request
    memcpy(b + 22, me, 6); memcpy(b + 28, my_ip, 4);
    memset(b + 32, 0, 6);  memcpy(b + 38, their_ip, 4);
    phy.inject_frame(b, 42);
  }

  void send_ping(PhyLoopback& phy) {
    int n = strlen(payload);
    uint8_t b[14 + 28 + 64];
    uint8_t* ip = b + 14;
    uint8_t* icmp = ip + 20;
    memcpy(b, them, 6); memcpy(b + 6, me, 6); put16(b + 12, 0x0800);
    ip[0] = 0x45; ip[1] = 0; put16(ip + 2, 28 + n);
    put16(ip + 4, 1); put16(ip + 6, 0); ip[8] = 64; ip[9] = 1;
    put16(ip + 10, 0); memcpy(ip + 12, my_ip, 4); memcpy(ip + 16, their_ip, 4);
    put16(ip + 10, csum(ip, 20));
    icmp[0] = 8; icmp[1] = 0; put16(icmp + 2, 0);
    put16(icmp + 4, 0x1234); put16(icmp + 6, 1);   // id, seq
    memcpy(icmp + 8, payload, n);
    put16(icmp + 2, csum(icmp, 8 + n));
    phy.inject_frame(b, 14 + 28 + n);
  }

  // pseudo header (src, dst, 0, proto, length) then the udp or tcp bytes
  static int pcsum(const uint8_t* ip, const uint8_t* s, int n, int proto) {
    uint8_t t[12 + 1500];
    memcpy(t, ip + 12, 8); t[8] = 0; t[9] = proto; put16(t + 10, n);
    memcpy(t + 12, s, n);
    return csum(t, 12 + n);
  }
  static int udp_csum(const uint8_t* ip, const uint8_t* u, int n) { return pcsum(ip, u, n, 17); }

  enum { FIN = 1, SYN = 2, RST = 4, PSH = 8, ACK = 16 };

  // a segment from our port 6000 to the kernel's port 7, queued in out
  void tcp_seg(int flags, uint32_t seq, const char* data, int n) {
    tcp_seg2(6000, 7, flags, seq, (flags & ACK) ? t_rcv : 0, data, n);
  }
  void tcp_seg2(int sport, int dport, int flags, uint32_t seq, uint32_t ackno,
                const char* data, int n) {
    std::vector<uint8_t> v(14 + 40 + n);
    uint8_t* b = v.data();
    uint8_t* ip = b + 14;
    uint8_t* t = ip + 20;
    memcpy(b, them, 6); memcpy(b + 6, me, 6); put16(b + 12, 0x0800);
    ip[0] = 0x45; ip[1] = 0; put16(ip + 2, 40 + n);
    put16(ip + 4, 3); put16(ip + 6, 0); ip[8] = 64; ip[9] = 6;
    put16(ip + 10, 0); memcpy(ip + 12, my_ip, 4); memcpy(ip + 16, their_ip, 4);
    put16(ip + 10, csum(ip, 20));
    put16(t, sport); put16(t + 2, dport);
    put32(t + 4, seq); put32(t + 8, ackno);
    t[12] = 5 << 4; t[13] = flags; put16(t + 14, 4096);
    put16(t + 16, 0); put16(t + 18, 0);
    if (n) memcpy(t + 20, data, n);
    put16(t + 16, pcsum(ip, t, 20 + n, 6));
    out.push_back(v);
  }

  // every frame the kernel sends while the tcp exchange runs
  void got_tcp(const uint8_t* b, size_t n, uint32_t fcs) {
    const uint8_t* ip = b + 14;
    const uint8_t* t = ip + 20;
    int mlen = strlen(tcp_msg);
    if (!(fcs == fcs32(b, n) && n >= 54 && get16(b + 12) == 0x0800
          && !memcmp(b, me, 6) && !memcmp(b + 6, them, 6)
          && ip[9] == 6 && csum(ip, 20) == 0
          && !memcmp(ip + 12, their_ip, 4) && !memcmp(ip + 16, my_ip, 4))) {
      check("tcp frame from the kernel", false);
      return;
    }
    // frames are padded to 60 bytes, so the length comes from the ip header
    int seglen = get16(ip + 2) - 20;
    int thl = (t[12] >> 4) * 4;
    int len = seglen - thl;
    int flags = t[13];
    uint32_t seq = get32(t + 4), ack = get32(t + 8);
    if (!(get16(t) == 7 && get16(t + 2) == 6000 && thl == 20 && len >= 0
          && pcsum(ip, t, seglen, 6) == 0 && (flags & ACK) && !(flags & RST))) {
      check("tcp header from the kernel", false);
      return;
    }

    if (flags & SYN) {
      if (!t_synack) {
        check("tcp syn-ack", ack == t_iss + 1 && len == 0 && get16(t + 14) > 0);
        t_synack = true;
        t_rcv = seq + 1;
        t_snd = t_iss + 1;
        tcp_seg(ACK, t_snd, 0, 0);
        tcp_seg(ACK | PSH, t_snd, tcp_msg, mlen);
        t_snd += mlen;
      }
      return;                    // a resent syn-ack: our ack is already queued
    }
    if (!t_synack || (int32_t)(ack - t_snd) > 0) {
      check("tcp ack in range", false);
      return;
    }
    if (!t_data_acked && ack == t_iss + 1 + mlen) {
      check("tcp data acked", true);
      t_data_acked = true;
    }
    if (t_fin_sent && !t_fin_acked && ack == t_snd) {
      check("tcp fin acked", true);
      t_fin_acked = true;
    }

    if (len > 0) {
      bool same = seq == t_rcv && len == mlen && !memcmp(t + 20, tcp_msg, mlen);
      t_echoes++;
      if (t_echoes == 1) {
        check("tcp echo", same);
        printf("peer: ignoring the first echo, the kernel has to resend it\n");
      } else if (t_echoes == 2) {
        check("tcp echo resent", same);
        t_rcv += len;
        tcp_seg(ACK | FIN, t_snd, 0, 0);   // ack the echo and close our side
        t_snd += 1;
        t_fin_sent = true;
      }
      return;                    // later copies crossed our ack
    }
    if (flags & FIN) {
      check("tcp fin from the kernel", t_fin_acked && seq == t_rcv);
      t_rcv += 1;
      tcp_seg(ACK, t_snd, 0, 0);
      stage = 8;
    }
  }

  // who-has from the kernel (connect): answer with our mac
  void got_arp_request(const uint8_t* b, size_t n, uint32_t fcs) {
    check("arp request from connect", fcs == fcs32(b, n) && n >= 60
          && !memcmp(b, "\xff\xff\xff\xff\xff\xff", 6) && !memcmp(b + 6, them, 6)
          && get16(b + 20) == 1 && !memcmp(b + 22, them, 6)
          && !memcmp(b + 28, their_ip, 4) && !memcmp(b + 38, my_ip, 4));
    std::vector<uint8_t> v(42);
    uint8_t* r = v.data();
    memcpy(r, them, 6); memcpy(r + 6, me, 6); put16(r + 12, 0x0806);
    put16(r + 14, 1); put16(r + 16, 0x0800); r[18] = 6; r[19] = 4;
    put16(r + 20, 2);                            // reply
    memcpy(r + 22, me, 6); memcpy(r + 28, my_ip, 4);
    memcpy(r + 32, them, 6); memcpy(r + 38, their_ip, 4);
    out.push_back(v);
    if (stage == 9) stage = 10;
  }

  // a tcp frame from the kernel to our port lport: checks it, hands back the
  // header fields and the data, or null if it's broken
  const uint8_t* tcp_in(const uint8_t* b, size_t n, uint32_t fcs, int lport, int& kport,
                        int& flags, uint32_t& seq, uint32_t& ack, int& len) {
    const uint8_t* ip = b + 14;
    const uint8_t* t = ip + 20;
    if (!(fcs == fcs32(b, n) && n >= 54 && get16(b + 12) == 0x0800
          && !memcmp(b, me, 6) && !memcmp(b + 6, them, 6)
          && ip[9] == 6 && csum(ip, 20) == 0
          && !memcmp(ip + 12, their_ip, 4) && !memcmp(ip + 16, my_ip, 4))) {
      check("tcp frame from the kernel", false);
      return nullptr;
    }
    int seglen = get16(ip + 2) - 20;
    int thl = (t[12] >> 4) * 4;
    len = seglen - thl;
    flags = t[13];
    seq = get32(t + 4);
    ack = get32(t + 8);
    kport = get16(t);
    if (!(get16(t + 2) == lport && thl == 20 && len >= 0
          && pcsum(ip, t, seglen, 6) == 0 && !(flags & RST))) {
      check("tcp header from the kernel", false);
      return nullptr;
    }
    return t + 20;
  }

  // conntest connects to us: echo server on port 7, the kernel closes first
  void got_conn(const uint8_t* b, size_t n, uint32_t fcs) {
    int kport, flags, len;
    uint32_t seq, ack;
    const uint8_t* d = tcp_in(b, n, fcs, 7, kport, flags, seq, ack, len);
    if (!d) return;
    if ((flags & SYN) && !(flags & ACK)) {
      if (!c_kport) {
        check("connect syn", kport >= 49152 && len == 0);
        c_kport = kport;
        c_rcv = seq + 1;
      }
      tcp_seg2(7, c_kport, SYN | ACK, c_snd, c_rcv, 0, 0);   // resent syns get it again
      return;
    }
    if (kport != c_kport || !(flags & ACK)) {
      check("connect segment", false);
      return;
    }
    if (c_snd == 7000 && ack == 7001) c_snd = 7001;          // our syn-ack was taken
    if (len > 0) {
      if (seq == c_rcv) {
        c_got.append((const char*)d, len);
        c_rcv += len;
        check("connect data", c_got == "hello peer");
        tcp_seg2(7, c_kport, ACK | PSH, c_snd, c_rcv, (const char*)d, len);   // the echo acks it
        c_snd += len;
      } else {
        tcp_seg2(7, c_kport, ACK, c_snd, c_rcv, 0, 0);
      }
      return;
    }
    if ((flags & FIN) && !c_fin_sent) {
      check("connect fin from the kernel", seq == c_rcv && ack == c_snd);
      c_rcv += 1;
      tcp_seg2(7, c_kport, ACK | FIN, c_snd, c_rcv, 0, 0);
      c_snd += 1;
      c_fin_sent = true;
      return;
    }
    if (c_fin_sent && ack == c_snd) {
      check("connect closed", true);
      stage = 11;
      r_syn_at = -2000001;
    }
  }

  // bigger than one segment and than the kernel's 1024 byte rx buffer, with
  // a bit of everything web has to turn into text
  static std::string http_page() {
    std::string body = R"html(<html><head><title>the sim peer</title>
<style>p { color: red }</style>
<script>if (a < b) document.write("<p>FAIL, script printed</p>");</script></head>
<body><!-- FAIL, a comment with <b>tags</b> in it -->
<H1>hello    web</H1>
<p class="intro">This paragraph is longer than one line of the terminal, so the <b>bro</b>wser has
to wrap it between words, and never in the middle of one.</p>
<ul><li>one<li>two &lt;2&gt;</ul>
a &quot;quoted&quot; word,<br>then a line&nbsp;break &#38; more
)html";
    for (int i = 1; i <= 8; i++)
      body += "<p>line " + std::to_string(i) + " of a page that doesn't fit in one segment &amp; keeps going</p>\n";
    return body + "<a title=\"a > b\" href=\"/two.html\">next page</a>\n</body></html>\n";
  }

  // a relative link, an anchor that isn't a link, and one web can't follow
  static std::string http_two() {
    return R"html(<html><head><title>page two</title></head>
<body><p>You followed a link. <A HREF='index.html#top'>Back to the start</A> or an
<a name="here">anchor</a>, or <a class="x" href="https://10.0.0.1/">a secure page</a>.</p>
</body></html>
)html";
  }

  // the pages ftt kernel asks for: 1, 1 (relative), then b
  static const std::vector<std::string>& http_paths() {
    static const std::vector<std::string> p = {"/index.html", "/two.html", "/index.html", "/two.html"};
    return p;
  }

  // what web should print for http_page, wrapped at 78 columns
  static std::string http_text() {
    std::string t = R"text(the sim peer

hello web

This paragraph is longer than one line of the terminal, so the browser has to
wrap it between words, and never in the middle of one.

* one
* two <2>

a "quoted" word,
then a line break & more

)text";
    for (int i = 1; i <= 8; i++)
      t += "line " + std::to_string(i) + " of a page that doesn't fit in one segment & keeps going\n\n";
    return t + "next page[1]\n";
  }
  static std::string http_two_text() {
    return "page two\n\nYou followed a link. Back to the start[1] or an anchor, or a secure page[2].\n";
  }

  // everything web prints, in order: 1, 9 (no such link), 2 (https), 1, b
  static bool web_session(const std::string& text) {
    const std::string want[] = {http_text(), http_two_text(), "web: type a link number",
                                "web: can't follow that link", http_text(), http_two_text()};
    size_t at = 0;
    for (const std::string& w : want) {
      at = text.find(w, at);
      if (at == std::string::npos) {
        printf("peer: web never printed (or not in this order):\n%s\n", w.c_str());
        return false;
      }
      at += w.size();
    }
    return true;
  }

  // web connects to us: take the request, send the page one segment at a
  // time, never more than the kernel's window, then close first
  void got_http(const uint8_t* b, size_t n, uint32_t fcs) {
    int kport, flags, len;
    uint32_t seq, ack;
    const uint8_t* d = tcp_in(b, n, fcs, 80, kport, flags, seq, ack, len);
    if (!d) return;
    if ((flags & SYN) && !(flags & ACK)) {
      if (kport != h_kport) {      // a new connection for every page
        check("web syn", len == 0 && (h_closed || !h_kport));
        h_kport = kport;
        h_rcv = seq + 1;
        h_snd = 8000;
        h_req.clear();
        h_reply.clear();
        h_off = 0;
        h_fin_sent = h_closed = false;
      }
      tcp_seg2(80, h_kport, SYN | ACK, h_snd, h_rcv, 0, 0);
      return;
    }
    if (kport != h_kport || !(flags & ACK)) {
      check("web segment", false);
      return;
    }
    if (h_snd == 8000 && ack == 8001) h_snd = 8001;

    if (len > 0) {
      bool fresh = seq == h_rcv;
      if (fresh) {
        h_req.append((const char*)d, len);
        h_rcv += len;
      }
      bool whole = h_req.size() >= 4 && h_req.compare(h_req.size() - 4, 4, "\r\n\r\n") == 0;
      if (!fresh || !whole) {
        tcp_seg2(80, h_kport, ACK, h_snd, h_rcv, 0, 0);
        return;
      }
      std::string path = h_pages < http_paths().size() ? http_paths()[h_pages] : "/";
      printf("peer: web wants %s", h_req.substr(0, h_req.find('\n') + 1).c_str());
      check("web request", h_req.find("GET " + path + " HTTP/1.0\r\n") == 0
            && h_req.find("\r\nHost: 10.0.0.1\r\n") != std::string::npos);
      std::string body = path == "/two.html" ? http_two() : http_page();
      h_reply = "HTTP/1.0 200 OK\r\nContent-Type: text/html\r\nContent-Length: "
              + std::to_string(body.size()) + "\r\n\r\n" + body;
    }

    if (!h_reply.empty() && !h_fin_sent && ack == h_snd) {
      size_t k = h_reply.size() - h_off;
      size_t win = get16(b + 48);
      if (k == 0) {
        check("web page acked", true);
        tcp_seg2(80, h_kport, ACK | FIN, h_snd, h_rcv, 0, 0);
        h_snd += 1;
        h_fin_sent = true;
        return;
      }
      if (k > 512) k = 512;
      if (k > win) k = win;
      if (k == 0) return;        // window shut, the kernel acks again once web reads
      tcp_seg2(80, h_kport, ACK | PSH, h_snd, h_rcv, h_reply.data() + h_off, k);
      h_snd += k;
      h_off += k;
      return;
    }
    if ((flags & FIN) && h_fin_sent) {
      if (!h_closed) {
        check("web fin from the kernel", seq == h_rcv && ack == h_snd);
        h_rcv += 1;
        h_closed = true;
        if (++h_pages == http_paths().size()) h_done = true;
      }
      tcp_seg2(80, h_kport, ACK, h_snd, h_rcv, 0, 0);
    }
  }

  // the telnet client: wait for the prompt, run a command, then exit
  void got_remote(const uint8_t* b, size_t n, uint32_t fcs) {
    int kport, flags, len;
    uint32_t seq, ack;
    const uint8_t* d = tcp_in(b, n, fcs, 6001, kport, flags, seq, ack, len);
    if (!d) return;
    if (kport != 23 || !(flags & ACK)) {
      check("telnet segment", false);
      return;
    }
    if (flags & SYN) {
      if (!r_synack) {
        check("telnet syn-ack", ack == 9001 && len == 0);
        r_synack = true;
        r_rcv = seq + 1;
        r_snd = 9001;
      }
      tcp_seg2(6001, 23, ACK, r_snd, r_rcv, 0, 0);
      return;
    }
    if (len > 0) {
      if (seq != r_rcv) {                        // a resend we already have
        tcp_seg2(6001, 23, ACK, r_snd, r_rcv, 0, 0);
        return;
      }
      r_got.append((const char*)d, len);
      r_rcv += len;
      const char* cmd = nullptr;
      if (r_step == 0 && r_got == "$ ") { cmd = "echo hi\r\n"; r_step = 1; }
      else if (r_step == 1 && r_got == "$ hi\n$ ") { cmd = "exit\r\n"; r_step = 2; }
      if (cmd) {
        printf("peer: telnet sends %s\n", r_step == 1 ? "\"echo hi\"" : "\"exit\"");
        tcp_seg2(6001, 23, ACK | PSH, r_snd, r_rcv, cmd, strlen(cmd));
        r_snd += strlen(cmd);
      } else {
        tcp_seg2(6001, 23, ACK, r_snd, r_rcv, 0, 0);
      }
      return;
    }
    if ((flags & FIN) && !r_fin_sent) {
      check("telnet session", r_step == 2 && r_got == "$ hi\n$ ");
      check("telnet fin from the kernel", seq == r_rcv && ack == r_snd);
      r_rcv += 1;
      tcp_seg2(6001, 23, ACK | FIN, r_snd, r_rcv, 0, 0);
      r_snd += 1;
      r_fin_sent = true;
      return;
    }
    if (r_fin_sent && ack == r_snd) {
      check("telnet closed", true);
      stage = 12;
    }
  }

  void send_udp(PhyLoopback& phy) {
    int n = strlen(udp_msg);
    uint8_t b[14 + 28 + 64];
    uint8_t* ip = b + 14;
    uint8_t* u = ip + 20;
    memcpy(b, them, 6); memcpy(b + 6, me, 6); put16(b + 12, 0x0800);
    ip[0] = 0x45; ip[1] = 0; put16(ip + 2, 28 + n);
    put16(ip + 4, 2); put16(ip + 6, 0); ip[8] = 64; ip[9] = 17;
    put16(ip + 10, 0); memcpy(ip + 12, my_ip, 4); memcpy(ip + 16, their_ip, 4);
    put16(ip + 10, csum(ip, 20));
    put16(u, 5000); put16(u + 2, 7); put16(u + 4, 8 + n); put16(u + 6, 0);
    memcpy(u + 8, udp_msg, n);
    int c = udp_csum(ip, u, 8 + n);
    put16(u + 6, c ? c : 0xFFFF);
    phy.inject_frame(b, 14 + 28 + n);
    udp_sent_at = phy.tick;
  }

  void got_frame() {
    if (f.size() < 4) return;
    size_t n = f.size() - 4;
    const uint8_t* b = f.data();
    uint32_t fcs = b[n] | b[n + 1] << 8 | b[n + 2] << 16 | (uint32_t)b[n + 3] << 24;
    if (stage == 1) {
      check("arp reply fcs", fcs == fcs32(b, n));
      check("arp reply", n >= 60 && get16(b + 12) == 0x0806 && get16(b + 20) == 2
            && !memcmp(b, me, 6) && !memcmp(b + 28, their_ip, 4)
            && !memcmp(b + 32, me, 6) && !memcmp(b + 38, my_ip, 4));
      memcpy(them, b + 22, 6);
      stage = 2;
    } else if (stage == 3) {
      int len = strlen(payload);
      const uint8_t* ip = b + 14;
      const uint8_t* icmp = ip + 20;
      check("ping reply fcs", fcs == fcs32(b, n));
      check("ping reply", n >= (size_t)(42 + len) && get16(b + 12) == 0x0800
            && !memcmp(b, me, 6) && !memcmp(b + 6, them, 6)
            && !memcmp(ip + 12, their_ip, 4) && !memcmp(ip + 16, my_ip, 4)
            && csum(ip, 20) == 0 && icmp[0] == 0
            && get16(icmp + 4) == 0x1234 && get16(icmp + 6) == 1
            && csum(icmp, 8 + len) == 0 && !memcmp(icmp + 8, payload, len));
      stage = 4;
    } else if (stage == 5) {
      int len = strlen(udp_msg);
      const uint8_t* ip = b + 14;
      const uint8_t* u = ip + 20;
      check("udp echo fcs", fcs == fcs32(b, n));
      check("udp echo", n >= (size_t)(42 + len) && get16(b + 12) == 0x0800
            && !memcmp(b, me, 6) && !memcmp(b + 6, them, 6)
            && ip[9] == 17 && csum(ip, 20) == 0
            && !memcmp(ip + 12, their_ip, 4) && !memcmp(ip + 16, my_ip, 4)
            && get16(u) == 7 && get16(u + 2) == 5000 && get16(u + 4) == 8 + len
            && get16(u + 6) != 0 && udp_csum(ip, u, 8 + len) == 0
            && !memcmp(u + 8, udp_msg, len));
      stage = 6;
    } else if (stage == 7) {
      got_tcp(b, n, fcs);
    } else if (stage >= 9 && n >= 42 && get16(b + 12) == 0x0806 && get16(b + 20) == 1) {
      got_arp_request(b, n, fcs);
    } else if (stage == 10) {
      got_conn(b, n, fcs);
    } else if (stage == 11 && n >= 54 && get16(b + 36) == 80) {
      got_http(b, n, fcs);
    } else if (stage == 11) {
      got_remote(b, n, fcs);
    } else {
      printf("peer: unexpected frame, %zu bytes FAIL\n", n);
      fails++;
    }
  }

  // every cpu cycle after phy.step
  void step(PhyLoopback& phy, bool mii_rise) {
    if (stage == 0 && phy.tick > 2000) { send_arp(phy); stage = 1; }
    if (stage == 2 && !phy.injecting) { send_ping(phy); stage = 3; }
    if (udp && stage == 4 && !phy.injecting) { send_udp(phy); stage = 5; }
    if (stage == 5 && phy.tick - udp_sent_at > 2000000 && !phy.injecting) send_udp(phy);
    if (tcp && stage == 6) { stage = 7; t_syn_at = phy.tick - 2000001; }
    if (stage == 7 && !t_synack && out.empty() && phy.tick - t_syn_at > 2000000) {
      tcp_seg(SYN, t_iss, 0, 0);
      t_syn_at = phy.tick;
    }
    if (tel && stage == 8 && out.empty()) stage = 9;
    // the syn to port 23 waits for web, then is resent until telnetd listens
    if (stage == 11 && h_done && !r_synack && out.empty() && phy.tick - r_syn_at > 2000000) {
      tcp_seg2(6001, 23, SYN, 9000, 0, 0, 0);
      r_syn_at = phy.tick;
    }
    // the final ack goes out after stage 8 too
    if (!out.empty() && !phy.injecting && phy.tick - last_tx > 120000) {
      phy.inject_frame(out.front().data(), out.front().size());
      out.pop_front();
      last_tx = phy.tick;
    }
    if (!mii_rise) return;
    if (!phy.tx_en) {
      if (in_frame) { got_frame(); in_frame = false; }
      return;
    }
    if (!in_frame) { in_frame = true; hunting = true; lo = true; f.clear(); }
    if (hunting) { if (phy.tx_nib == 0xD) hunting = false; return; }   // preamble, sfd
    if (lo) { lo_nib = phy.tx_nib; lo = false; }
    else { f.push_back(lo_nib | (phy.tx_nib << 4)); lo = true; }
  }
};

// the boot host: plays the laptop that downloads the kernel. one
// fragment in flight; decodes the bootloader's ack frames by
// nibble-assembling the mac's tx as it loops back through the phy,
// retransmits on timeout. corrupts the first attempt at the second
// fragment to prove the mac drops bad fcs and retry works.
struct BootHost {
  const uint8_t* image = nullptr;
  size_t total = 0;
  size_t have = 0;              // bytes acked by the bootloader
  size_t sent_upto = 0;         // bytes handed to the phy
  int split;                    // fragment size
  bool corrupt_pending = false; // corrupt next inject once
  int idle_ticks = 0;
  bool saw_retry = false;       // corruption test verdict

  // nibble decoder state for the loopback stream (bootloader's tx)
  bool decoding = false;
  bool hunting = true;          // true while skipping preamble/sfd
  uint8_t byte_lo = 0;
  bool nib_lo = false;
  std::vector<uint8_t> rxbytes;

  void arm(const uint8_t* img, size_t n, int frag_split) {
    image = img; total = n; have = 0; sent_upto = 0;
    split = frag_split; corrupt_pending = true; idle_ticks = 0;
  }

  bool done() const { return image && have >= total; }

  // build and inject the next fragment if none is outstanding
  void step(PhyLoopback& phy) {
    if (!image || done()) return;
    if (sent_upto > have) {           // fragment in flight: wait for ack
      if (++idle_ticks > 3000) {      // timeout: it was lost, rewind
        sent_upto = have;             // retransmit from the ack point
        idle_ticks = 0;
      }
      return;
    }
    // send fragment [have, have+split)
    size_t take = total - have < (size_t)split ? total - have : split;
    uint8_t frag[14 + 8 + 1400];
    frag[0]=0xAA; frag[1]=0xBB; frag[2]=0xCC; frag[3]=0xDD;
    frag[4]=0xEE; frag[5]=0xFF;                          // dst
    frag[6]=0x11; frag[7]=0x22; frag[8]=0x33; frag[9]=0x44;
    frag[10]=0x55; frag[11]=0x66;                        // src
    frag[12]=0xB0; frag[13]=0x07;                        // etype BE
    for (int i = 0; i < 4; i++) frag[14+i] = (have >> (8*i)) & 0xFF;
    for (int i = 0; i < 4; i++) frag[18+i] = (total >> (8*i)) & 0xFF;
    for (size_t i = 0; i < take; i++) frag[22+i] = image[have+i];

    phy.inject_frame(frag, 22 + take);

    // flip payload byte 22 on the wire, after the fcs was computed over
    // the good bytes, so the mac sees a bad fcs and must drop the frame.
    // nibbles: 16 of preamble + sfd, then low/high per byte.
    if (corrupt_pending && have == (size_t)split) {
      phy.inject[16 + 2 * 22] ^= 0xF;
      phy.inject[16 + 2 * 22 + 1] ^= 0xF;
      corrupt_pending = false;
    }
    sent_upto = have + take;    // optimistic; ack or timeout corrects
    idle_ticks = 0;
  }

  // called every cpu cycle after phy.step: assemble the phy's held
  // rx nibbles (the loopback of the bootloader's tx) into bytes.
  // sample only on mii rising edges so each nibble is taken once.
  // preamble/sfd are skipped exactly like the mac's rx fsm: hunt 5
  // nibbles until the D nibble, then byte assembly starts
  void observe(uint8_t nib, bool dv, bool mii_rise) {
    if (!image || done()) return;
    if (!mii_rise) return;
    if (!dv) {
      if (decoding) {           // frame just ended: parse it
        parse_ack();
        decoding = false;
      }
      return;
    }
    if (!decoding) {
      decoding = true;
      hunting = true;           // skip preamble until the sfd D nibble
      nib_lo = false;
      rxbytes.clear();
    }
    if (hunting) {
      if (nib == 0xD) hunting = false;   // sfd done, data starts next
      return;
    }
    if (!nib_lo) {
      byte_lo = nib;
      nib_lo = true;
    } else {
      rxbytes.push_back((nib << 4) | byte_lo);
      nib_lo = false;
    }
  }

  // the assembled frame: dst(6) src(6) etype(2) payload(4). if it is
  // the bootloader's ack, adopt its want as our have
  void parse_ack() {
    if (rxbytes.size() < 18) return;
    if (rxbytes[0] != 0xFF || rxbytes[1] != 0xFF) return;  // broadcast dst
    if (rxbytes[12] != 0xB0 || rxbytes[13] != 0x08) return; // ack etype
    size_t want = rxbytes[14] | (rxbytes[15] << 8)
                | ((size_t)rxbytes[16] << 16) | ((size_t)rxbytes[17] << 24);
    if (want > have) { have = want; idle_ticks = 0; }
    else if (want == have && sent_upto > have) {
      // ack for a byte count we already have while a fragment is in
      // flight: that fragment was rejected (bad fcs) or duplicate
      sent_upto = have;
    }
  }
};

int main(int argc, char** argv) {
  Verilated::commandArgs(argc, argv);

  // --disk img (last two args): the ramdisk the kernel's fat.c reads,
  // until there's an sd card
  // --sd img: the same image behind the pretend sd card instead
  // --sh "ls;exit": commands to type, one per shell prompt. "-" as the
  // last one hands the prompt over to stdin
  // --send file: what recv downloads
  const char* disk = 0;
  const char* sdimg = 0;
  const char* sendfile = 0;
  std::string script;
  std::string fault;
  std::string net;
  while (argc >= 5 && (strcmp(argv[argc - 2], "--disk") == 0 || strcmp(argv[argc - 2], "--sd") == 0 ||
                       strcmp(argv[argc - 2], "--sh") == 0 || strcmp(argv[argc - 2], "--send") == 0 ||
                       strcmp(argv[argc - 2], "--sd-fault") == 0 || strcmp(argv[argc - 2], "--net") == 0)) {
    if (strcmp(argv[argc - 2], "--disk") == 0) disk = argv[argc - 1];
    else if (strcmp(argv[argc - 2], "--sh") == 0) script = argv[argc - 1];
    else if (strcmp(argv[argc - 2], "--send") == 0) sendfile = argv[argc - 1];
    else if (strcmp(argv[argc - 2], "--sd-fault") == 0) fault = argv[argc - 1];
    else if (strcmp(argv[argc - 2], "--net") == 0) net = argv[argc - 1];
    else sdimg = argv[argc - 1];
    argc -= 2;
  }

  // --rom (last arg): boot from the rom and send the image over the uart
  bool rom = argc == 4 && strcmp(argv[3], "--rom") == 0;
  if (rom) argc--;

  bool uart_mode = (argc == 5 || argc == 6) && strcmp(argv[3], "--uart") == 0;
  bool eth_mode = argc == 5 && strcmp(argv[3], "--eth") == 0;
  if (argc != 3 && !uart_mode && !eth_mode) {
    printf("usage: cpu_sim image.bin entry [--uart text [start_cycle] | --eth inject | --rom] [--disk img] [--sd img] [--sd-fault init|read|write|none] [--net ping|udp|tcp|tel] [--sh cmds] [--send file]\n");
    return 1;
  }

  // load the flat image at the linked base
  FILE* f = fopen(argv[1], "rb");
  if (!f) { printf("FATAL: cannot open %s\n", argv[1]); return 1; }
  uint32_t entry;
  sscanf(argv[2], "%x", &entry);
  size_t n = fread(mem_ptr(entry, 4, "image"), 1, SRAM_BASE + SRAM_SIZE - entry, f);
  fclose(f);
  printf("loaded %zu bytes at 0x%08x, entry 0x%08x\n", n, entry, entry);

  if (disk) {
    FILE* d = fopen(disk, "rb");
    if (!d) { printf("FATAL: cannot open %s\n", disk); return 1; }
    size_t dn = fread(mem_ptr(DISK_BASE, 4, "disk"), 1, DISK_SIZE, d);
    fclose(d);
    printf("disk %zu bytes at 0x%08x\n", dn, DISK_BASE);
  }

  SdCard card;
  card.fault = fault;
  if (sdimg) {
    FILE* d = fopen(sdimg, "rb");
    if (!d) { printf("FATAL: cannot open %s\n", sdimg); return 1; }
    uint8_t buf[4096];
    size_t k;
    while ((k = fread(buf, 1, sizeof(buf), d)) > 0) card.img.insert(card.img.end(), buf, buf + k);
    fclose(d);
    printf("sd card %zu bytes\n", card.img.size());
  }

  FileSender sender;
  if (sendfile) {
    FILE* d = fopen(sendfile, "rb");
    if (!d) { printf("FATAL: cannot open %s\n", sendfile); return 1; }
    int c;
    while ((c = fgetc(d)) != EOF) sender.data.push_back(c);
    fclose(d);
    printf("send file %zu bytes\n", sender.data.size());
  }

  // trampoline at the reset vector: b entry
  uint32_t off = (entry - (0x10000 + 8)) >> 2;
  write32(0x10000, 0xEA000000 | (off & 0xFFFFFF));

  // rx input: start late enough that the program is already polling
  RxDriver rxd;
  if (uart_mode) {
    static char line[256];
    snprintf(line, sizeof(line), "%s\n", argv[4]);
    rxd.load(line, argc == 6 ? strtoull(argv[5], 0, 10) : 200000);
  }
  if (rom) {
    // take the image back out of sram, the bootrom has to put it there
    uint8_t* p = mem_ptr(entry, 4, "image");
    std::vector<uint8_t> boot;
    for (int i = 0; i < 3; i++) boot.push_back((n >> (8 * i)) & 0xFF);
    boot.insert(boot.end(), p, p + n);
    memset(sram, 0, sizeof(sram));
    rxd.load_raw(boot.data(), boot.size(), 1000);
    printf("bootrom: sending %zu bytes over the uart\n", n);
  }
  TxDecoder txd;
  PhyLoopback phy;
  BootHost host;
  NetPeer peer;
  phy.loop = net.empty();
  peer.udp = net == "udp" || net == "tcp" || net == "tel";
  peer.tcp = net == "tcp" || net == "tel";
  peer.tel = net == "tel";

  if (eth_mode) {
    // the image to download: writes 42 to results[0], copies the mmu
    // CTRL register to results[1] (proves paging is on at the jump),
    // then halts:
    //   mov r0, #42           e3a0002a
    //   mov r1, #1            e3a01001
    //   lsl r1, r1, #20       e1a01a01   -> r1 = 0x00100000
    //   str r0, [r1]          e5810000   -> results[0] = 42
    //   mov r2, #0x40         e3a02040
    //   lsl r2, r2, #12       e1a02602
    //   orr r2, r2, #6        e3822006
    //   lsl r2, r2, #12       e1a02602   -> r2 = 0x40006000
    //   ldr r3, [r2]          e5923000
    //   str r3, [r1, #4]      e5813004   -> results[1] = CTRL
    //   svc 0x123456          ef123456   -> halt the sim
    // sent in 10-byte fragments (mid-instruction splits) so
    // reassembly and the corrupt+retry path are both exercised
    static const uint8_t image[] = {
      0x2a, 0x00, 0xa0, 0xe3,   // mov r0, #42
      0x01, 0x10, 0xa0, 0xe3,   // mov r1, #1
      0x01, 0x1a, 0xa0, 0xe1,   // lsl r1, r1, #20
      0x00, 0x00, 0x81, 0xe5,   // str r0, [r1]
      0x40, 0x20, 0xa0, 0xe3,   // mov r2, #0x40
      0x02, 0x26, 0xa0, 0xe1,   // lsl r2, r2, #12
      0x06, 0x20, 0x82, 0xe3,   // orr r2, r2, #6
      0x02, 0x26, 0xa0, 0xe1,   // lsl r2, r2, #12
      0x00, 0x30, 0x92, 0xe5,   // ldr r3, [r2]
      0x04, 0x30, 0x81, 0xe5,   // str r3, [r1, #4]
      0x56, 0x34, 0x12, 0xef,   // svc 0x123456
    };
    host.arm(image, sizeof(image), 10);
  }

  Vsoc* top = new Vsoc;
  top->clk = 0;
  top->reset = 1;
  top->boot_rom = rom;
  top->uart_rx = 1;
  top->mii_tx_clk = 0; top->mii_rx_clk = 0;
  top->mii_rxd = 0;    top->mii_rx_dv = 0;
  top->eval();
  // one edge under reset so the cpu and uart latch their reset state
  top->clk = 1;
  top->eval();
  top->clk = 0;
  top->eval();
  top->reset = 0;

  // the sram behaves like block ram: a read returns the data for the
  // address presented on the previous cycle (the soc waits for it)
  uint32_t rd_addr = 0x10000;   // the reset vector, so cycle 0 reads real memory
  bool rd_byte = false;

  uint64_t cycles = 0;
  while (!top->halted && (script == "-" || cycles < 300000000)) {
    top->uart_rx = rxd.level(cycles);
    top->sd_miso = card.miso;
    phy.step(top);
    // host protocol: send/timeout fragments, watch the loopback for
    // the bootloader's acks. mii rising edge is when the phy's held
    // nibble can change: phy.tick was just incremented, so the edge
    // we sample matches what the mac saw
    if (eth_mode) {
      host.step(phy);
      host.observe(phy.held_nib, phy.held_dv, ((phy.tick - 1) & 1) == 1);
    }
    if (!net.empty())
      peer.step(phy, ((phy.tick - 1) & 1) == 1);
    // present memory for the access the cpu wants this cycle. byte
    // reads put the addressed byte in lane 0 (the cpu only uses [7:0]).
    // mmio windows (uart, ethernet) are muxed inside soc.v, so skip
    // them here.
    bool is_mmio = (rd_addr >= 0x40001000 && rd_addr < 0x40001010)
                  || (rd_addr >= 0x40002000 && rd_addr < 0x40005000)
                  || (rd_addr >= 0x40006000 && rd_addr < 0x40006010)
                  || (rd_addr >= 0x40007000 && rd_addr < 0x40007010)
                  || (rd_addr >= 0x40008000 && rd_addr < 0x40008010);

    if (is_mmio || (rom && rd_addr < 0x100)) {   // the rom answers inside soc.v
      top->mem_rdata = 0;
    } else if (rd_byte) {
      top->mem_rdata = *mem_ptr(rd_addr, 1, "read");
    } else {
      top->mem_rdata = read32(rd_addr);
    }
    // capture the write request before the edge consumes it
    uint32_t wa = top->mem_addr;
    uint32_t wd = top->mem_wdata;
    bool we = top->mem_we;
    bool wb = top->mem_byte;

    top->clk = 1;
    top->eval();
    top->clk = 0;
    top->eval();

    if (we) {
      if (wb) *mem_ptr(wa, 1, "write") = wd & 0xFF;
      else write32(wa, wd);
    }
    rd_addr = wa;
    rd_byte = wb;
    txd.step(top->uart_tx);
    if (txd.got >= 0) {
      sender.got(txd.got, rxd, cycles);
      txd.got = -1;
    }
    if (txd.prompt) {
      txd.prompt = false;
      if (script == "-") {
        // the sim pauses here until you hit enter. ctrl-d exits
        char buf[64];
        const char* cmd = fgets(buf, sizeof(buf), stdin) ? buf : "exit\n";
        rxd.load(cmd, cycles + 200000);
      } else if (!script.empty()) {
        size_t end = script.find(';');
        std::string cmd = script.substr(0, end) + "\n";
        script = end == std::string::npos ? "" : script.substr(end + 1);
        rxd.load(cmd.c_str(), cycles + 200000);
      }
    }
    card.step(top->sd_cs, top->sd_sclk, top->sd_mosi);
    cycles++;
  }

  if (!top->halted) {
    printf("FAIL: timeout after %llu cycles (cpu never hit svc)\n",
           (unsigned long long)cycles);
    return 1;
  }
  printf("halted on svc after %llu cycles\n", (unsigned long long)cycles);
  if (!net.empty()) {
    int want = peer.tel ? 12 : peer.tcp ? 8 : peer.udp ? 6 : 4;
    if (peer.stage != want) {
      printf("peer: FAIL, stopped at stage %d\n", peer.stage);
      peer.fails++;
    }
    if (peer.tel)
      peer.check("web text", NetPeer::web_session(txd.text));
    printf("peer: %s\n", peer.fails ? "FAIL" : "NET OK");
  }

  if (eth_mode) {
    // the injected program wrote 42 to results[0] before halting.
    // saw_retry never fired if the ack path worked: the corrupted
    // fragment is caught by parse_ack's rewind, not the timeout
    uint32_t got = read32(RESULTS);
    uint32_t ctrl = read32(RESULTS + 4);
    bool ok = got == 42 && ctrl == 1;
    printf("bootloader: injected program ran, results[0] = %u (%s)\n",
           got, got == 42 ? "ok" : "FAIL");
    printf("bootloader: paging on at the jump, mmu ctrl = %u (%s)\n",
           ctrl, ctrl == 1 ? "ok" : "FAIL");
    printf("bootloader: ack-driven retry %s, host timed out %s\n",
           host.sent_upto == host.total ? "clean" : "incomplete",
           host.saw_retry ? "yes (unexpected)" : "no (good)");
    top->final();
    delete top;
    return (ok && !host.saw_retry) ? 0 : 1;
  }

  int fails = 0;
  if (!uart_mode) {
    // expected values from section4/tests/cputest.c
    static const uint32_t expected[] = {
      55, 5050, 3, 2, 3000, 34, 104105, 25, 218,
      // bitwise + shifts
      255, 240, 1024, 64, 4294967292, 8, 40, 65280, 4026531840,
    };
    for (size_t i = 0; i < sizeof(expected) / 4; i++) {
      uint32_t got = read32(RESULTS + 4 * i);
      bool ok = got == expected[i];
      if (!ok) fails++;
      printf("check %zu: got %10u want %10u  %s\n",
             i, got, expected[i], ok ? "ok" : "FAIL");
    }
    if (fails) {
      printf("FAIL: %d checks\n", fails);
    } else {
      printf("ALL %zu CHECKS PASS\n", sizeof(expected) / 4);
    }
  }

  top->final();
  delete top;
  return fails ? 1 : 0;
}
