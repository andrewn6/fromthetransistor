# motherboard: LFE5U-45F-6BG381C running soc.v

schematic checklist for librepcb. everything here is derived from what the
verilog actually needs (section3/soc.v, section4/ethernet.v, section5/sd.v,
section2/uart.v, the kernel's memory map) plus the lattice docs.

sources (all downloaded and checked, not from memory):

- ECP5 datasheet FPGA-DS-02012-3.4
- ECP5 hardware checklist FPGA-TN-02038-2.1 (the most important one, follow it)
- ECP5 sysCONFIG guide FPGA-TN-02039-2.6
- official "ECP5U-45 Pinout" csv rev 3.0 (every ball number below comes from it)
- ULX3S v3.1.7 schematic/pcb (same fpga, good reference, but see the serdes warning)

items marked VERIFY are parts i picked from general knowledge: open their
datasheet and check pinout/package before you draw the symbol.

---

## 0. what the soc needs from the board

| soc.v port                       | what it means on the board                                                                                                                                          |
| -------------------------------- | ------------------------------------------------------------------------------------------------------------------------------------------------------------------- |
| `clk`                            | 50 MHz. uart.v hardcodes CLK_FREQ = 50_000_000 (115200 baud), sd.v HALF=63 gives 50M/126 = 397 kHz sd clock (under the 400 kHz init limit), mdc = 50M/1000 = 50 kHz |
| `reset`                          | active high in the hdl. button on the board is active low, invert in the top level                                                                                  |
| `mem_addr/wdata/rdata/we/byte`   | soc.v has NO ram. needs external 32-bit ram, see section 1                                                                                                          |
| `uart_rx/uart_tx`                | 3.3 V ttl serial, 115200 8n1, to a usb-uart                                                                                                                         |
| `mii_*`, `mdc`, `mdio`           | 4-bit MII (not RMII), PHY supplies tx_clk and rx_clk. LAN8720 will NOT work (rmii only)                                                                             |
| `sd_cs/mosi/miso/sclk/dat1/dat2` | microsd in spi mode. dat1/dat2 are driven high by sd.v                                                                                                              |
| `halted`                         | put it on an led                                                                                                                                                    |

address space the software touches (physical):

- 0x00010000 .. ~0x00110000: kernel, trap vectors, program images (CODE_PHYS 0x20000 + slot*0x10000), page pool 0x50000, ramdisk 0xC0000, page tables 0x100000/0x10C000
- 0x007F0000 .. 0x00800000: stacks (USER_SP 0x7F8000)
- 0x4000xxxx: peripherals, decoded inside soc.v, never reach the ram

so the ram must cover addresses up to 8 MB. it does not have to be 8 MB:
if the ram only decodes the low bits, 0x7F0000 aliases into an unused
region. with 4 MB, 0x7F0000 lands at 0x3F0000 (free). with 2 MB, at 0x1F0000 (free).

on-chip ram is NOT enough: LFE5U-45 has 108 EBR x 18 kbit = 1944 kbit = 243 KB
total, and the os needs > 1 MB. use EBR only for a boot rom.

---

## 1. block diagram / bom decisions

| block        | part                                                                                                         | why                                                                                                                                                                                                                      |
| ------------ | ------------------------------------------------------------------------------------------------------------ | ------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------ |
| fpga         | LFE5U-45F-6BG381C                                                                                            | given. 203 user io on bg381, 44k lut                                                                                                                                                                                     |
| clock        | 50 MHz 3.3 V cmos oscillator (e.g. SiT1602 / ECS-2520MV, VERIFY)                                             | soc is written for 50 MHz, no pll needed                                                                                                                                                                                 |
| ram          | 2x IS61WV102416 (1M x 16, 10 ns, 3.3 V async sram) = 4 MB, 32-bit wide. VERIFY package (tsop-i 48 / tsop-ii) | async sram fits the existing bus: soc.v already stalls reads one cycle (`mem_wait`). sdram would need a controller with refresh and a variable wait. fallback: IS61WV51216 (512k x 16, 2 MB), just leave A19 unconnected |
| config flash | W25Q128JV (128 Mbit, 3.3 V, soic-8) or IS25LP128F like ulx3s                                                 | master spi boot, also room for a kernel image later                                                                                                                                                                      |
| usb          | FT2232HL (VERIFY)                                                                                            | channel A = mpsse jtag (openFPGALoader `-c ft2232`), channel B = uart for the console. one usb cable does program + console                                                                                              |
| ethernet phy | DP83848C (lqfp-48, MII, 3.3 V, VERIFY) or KSZ8081MNX                                                         | needs real MII. 25 MHz crystal on the phy                                                                                                                                                                                |
| rj45         | magjack with integrated magnetics (e.g. HanRun HR911105A, VERIFY)                                            |                                                                                                                                                                                                                          |
| sd           | microsd push-push socket (Molex 503398 / Hirose DM3AT, VERIFY)                                               | spi mode                                                                                                                                                                                                                 |
| power        | usb-c 5 V -> 3x buck (TLV62569 like ulx3s) for 3.3 / 2.5 / 1.1 V, or ldo for 2.5 V                           |                                                                                                                                                                                                                          |
| ui           | 8 leds, 3 buttons (reset + 2 user), 3 pmod headers                                                           |                                                                                                                                                                                                                          |

io count: sram 59 + mii 17 + sd 7 + uart 2 + leds 8 + buttons 3 + clock 1 = 97 of 203.

---

## 2. power

### rails

| net       | voltage  | feeds                                                                         |
| --------- | -------- | ----------------------------------------------------------------------------- |
| `+5V`     | usb vbus | regulators only                                                               |
| `+3V3`    | 3.3 V    | VCCIO0,1,2,3,6,7,8, sram, phy, flash, ft2232 vccio, sd card, oscillator, leds |
| `+2V5`    | 2.5 V    | VCCAUX only                                                                   |
| `+1V1`    | 1.1 V    | VCC (core) only                                                               |
| `+1V8_FT` | 1.8 V    | ft2232 core, from its own VREGOUT                                             |
| `GND`     |          | everything                                                                    |

allowed ranges (DS table 3.2): VCC 1.045-1.155 V, VCCAUX 2.375-2.625 V,
VCCIO 1.14-3.465 V. regulators should be within 3% (TN-02038).

all banks at 3.3 V. that is allowed on every bank (lvcmos33). keeps it simple
and lets the flash, sram and phy share one rail.

### sequencing (this drives how you wire the regulator enables)

- TN-02038 §4: VCCIO before or together with VCC and VCCAUX
- DS §3.5 for master spi boot: VCCIO8 must be above the flash's VIH before
  VCC/VCCAUX reach POR
- every rail monotonic, 0.01 to 10 V/ms. VCCAUX under 30 mV/us

simple way to get it: the 3.3 V regulator is enabled by vbus, and `+3V3`
drives the EN pin of the 1.1 V and 2.5 V regulators. so 3.3 V is always first.
if you can't guarantee it, hold PROGRAMN or INITN low until 3.3 V is up.

### regulator sheet (per rail)

- usb-c receptacle: VBUS -> `+5V` (through a polyfuse ~1 A and optional schottky),
  CC1 and CC2 each 5.1k to GND (makes it a sink, required or c-to-c cables give 0 V),
  shield to GND through 1M || 4.7nF
- TLV62569 for 3.3 V: VIN `+5V`, EN `+5V` (or a power switch), L 2.2 uH,
  feedback divider for 0.6 V ref: R_top/R_bot = Vout/0.6 - 1
  (ulx3s: 15k/3.3k for 3.3 V, 15k/4.7k for 2.5 V, 15k/18k for 1.1 V)
- same for 2.5 V and 1.1 V with EN = `+3V3`
- input cap 10 uF, output 2x 22 uF per buck (check the regulator datasheet)
- put a 0 ohm or solder jumper in series with each rail output so you can
  bring up rails one at a time and measure current (ulx3s does this)
- power led on `+3V3`

### fpga decoupling (TN-02038 table 3.1)

| rail          | balls                                                                       | caps                                                   |
| ------------- | --------------------------------------------------------------------------- | ------------------------------------------------------ |
| VCC `+1V1`    | 20: H8 H9 H10 H11 H12 H13 J8 J13 K8 K13 L8 L13 M8 M13 N8 N9 N10 N11 N12 N13 | 3x 10 uF + one 100 nF per ball (20)                    |
| VCCAUX `+2V5` | 4: F6 F15 P6 P15                                                            | 120 ohm ferrite bead from +2V5, then 10 uF + 4x 100 nF |
| VCCIO0        | F9 F10                                                                      | 10 uF + 2x 100 nF                                      |
| VCCIO1        | F11 F12                                                                     | 10 uF + 2x 100 nF                                      |
| VCCIO2        | H14 H15 J15                                                                 | 10 uF (22 uF, it drives the sram data bus) + 3x 100 nF |
| VCCIO3        | L14 L15 M15                                                                 | 10 uF + 3x 100 nF                                      |
| VCCIO6        | L6 L7 M6                                                                    | 10 uF + 3x 100 nF                                      |
| VCCIO7        | H6 H7 J6                                                                    | 10 uF + 3x 100 nF                                      |
| VCCIO8        | P9 P10                                                                      | 10 uF + 2x 100 nF                                      |
| GND           | 113 balls                                                                   | all to the gnd plane                                   |

caps x5r/x7r, at least 6.3 V for 3.3 V. 100 nF in 0402, 10 uF in 0603/0805.
one 100 nF per power ball, placed on the back side under the bga.

---

## 3. fpga special balls (do these exactly)

### serdes leftovers on the LFE5U (no-serdes) part

the csv lists these as GND on the -45 U part. tie them to GND:

- T6 U6 T15 U15 (VCCA on the UM part)
- T7 T8 T9 T10 T11 T12 T13 T14 (VCCHTX/VCCHRX on UM)
- V10 V11 V17 V18 (VCCAUXA on UM)
- Y5 Y6 Y7 Y8 Y14 Y15 Y16 Y17 (HDRX on UM)
- Y11 Y12 Y19 W20 (REFCLK on UM)

RESERVED, leave unconnected (DS: "should not be connected to anything"):
W4 W5 W8 W9 W10 W11 W13 W14 W17 W18

NC (no connect on the -45): K16 K17

WARNING: do not copy ulx3s here. ulx3s ties T6-T15/U6/U15 to +1V1 and
V10/V11/V17/V18 to +2V5 so it can take an LFE5UM. for a U-only board,
follow the csv (GND). if you want to keep the option of an UM part later,
TN-02038 §14 says connect them to serdes supplies instead. pick one, GND is simpler.

also: the ulx3s symbol is the LFE5UM-85 symbol, so its ball _names_ differ
from the -45 (e.g. M4 is PL83A there, PL59A here). make your own symbol from the -45 csv.

### configuration (all bank 8, pull-ups go to `+3V3` = VCCIO8)

| ball        | function    | connect to                                                                                                 |
| ----------- | ----------- | ---------------------------------------------------------------------------------------------------------- |
| R4          | CFG_2       | GND directly (or <500 ohm)                                                                                 |
| T4          | CFG_1       | 4.7k pull-up to +3V3                                                                                       |
| U4          | CFG_0       | GND directly                                                                                               |
| W3          | PROGRAMN    | 4.7k pull-up, button to GND (optional "reconfigure" button) + 100 nF optional debounce                     |
| V3          | INITN       | 4.7k pull-up (open drain)                                                                                  |
| Y3          | DONE        | 4.7k pull-up (open drain), also an led (via a transistor or a high-value led resistor) is nice for bringup |
| U3          | MCLK/CCLK   | flash CLK through 33 ohm series (22-80 ohm, near the fpga), 1k pull-up                                     |
| W2          | D0/MOSI     | flash DI/IO0, 10k pull-up                                                                                  |
| V2          | D1/MISO     | flash DO/IO1, 10k pull-up                                                                                  |
| Y2          | D2          | flash WP#/IO2, 10k pull-up                                                                                 |
| W1          | D3          | flash HOLD#/IO3, 10k pull-up                                                                               |
| R2          | CSSPIN      | flash CS#, 4.7-10k pull-up near the flash                                                                  |
| T2          | SN/CSN      | 10k pull-up to +3V3 (ulx3s ties it straight to 3V3)                                                        |
| U2          | CS1N        | 10k pull-up to +3V3                                                                                        |
| T3          | WRITEN      | 10k pull-up to +3V3                                                                                        |
| R3          | DOUT/CSON   | leave open or test point                                                                                   |
| R1 T1 U1 V1 | D7 D6 D5 D4 | unused, usable as user io after config, or leave open                                                      |

CFGMDN[2:0] = 010 is master spi (TN-02039 table 4.6).

flash: 3.3 V part (must match VCCIO8), 100 nF at its VCC.

gotcha for later: after config, MCLK is only reachable from the fabric through
the USRMCLK primitive. if you ever want the bootrom to read a kernel from the
flash, that's how. no board change needed.

### jtag (bank 8 powered, always enabled, there is no JTAGEN pin)

| ball | net        |                                   |
| ---- | ---------- | --------------------------------- |
| T5   | `JTAG_TCK` | 4.7k pull-DOWN (no internal pull) |
| U5   | `JTAG_TMS` | 4.7k pull-up                      |
| R5   | `JTAG_TDI` | 4.7k pull-up                      |
| V4   | `JTAG_TDO` | 4.7k pull-up                      |

wire these to the ft2232 channel A and also to a 6-pin header
(`+3V3 GND TCK TDO TDI TMS`) so an external programmer still works.
optional 33 ohm series on TCK near the ft2232.

### clock

- 50 MHz oscillator output -> 33 ohm series -> ball **G2** (PCLKT6_1, bank 6). same ball ulx3s uses
- oscillator supply: 600 ohm bead from +3V3 + 1 uF + 100 nF (TN-02038 fig 10.1)
- OE pin of the oscillator to +3V3
- single-ended clocks must go to PCLKT balls only (TN-02038 / DS)

---

## 4. pin assignment (net labels on the fpga symbol)

all VCCIO = 3.3 V, io standard LVCMOS33.
sram address bits and data bits within a byte can be swapped freely during
layout (just keep both sram chips on the same address mapping, and keep each
byte lane together with its byte enable). update this table + the lpf when you swap.

### bank 6: clock, uart, leds, buttons

| ball                    | net                                                 | dir (fpga)                                                 |
| ----------------------- | --------------------------------------------------- | ---------------------------------------------------------- |
| G2                      | `CLK50`                                             | in (PCLKT6_1)                                              |
| H2                      | spare clock input (PCLKT6_0), leave to a test point |                                                            |
| J4                      | `UART_RX` (from ft2232 BDBUS0 TXD)                  | in                                                         |
| J3                      | `UART_TX` (to ft2232 BDBUS1 RXD)                    | out                                                        |
| K2 H1 J1 K1 K4 L4 K5 L5 | `LED0`..`LED7`                                      | out, each 1k to an led to GND (led on when high)           |
| M5                      | `BTN_RST_N`                                         | in, 10k pull-up, button to GND, 100 nF across for debounce |
| M4                      | `BTN0_N`                                            | in, same                                                   |
| N4                      | `BTN1_N`                                            | in, same                                                   |

use LED0 for `halted`.

### bank 7: ethernet MII

| ball | net          | dir (fpga)                  | phy pin      |
| ---- | ------------ | --------------------------- | ------------ |
| G3   | `ETH_TX_CLK` | in (PCLKT7_1)               | TX_CLK       |
| F2   | `ETH_RX_CLK` | in (PCLKT7_0)               | RX_CLK       |
| H4   | `ETH_TXD0`   | out                         | TXD_0        |
| H5   | `ETH_TXD1`   | out                         | TXD_1        |
| G5   | `ETH_TXD2`   | out                         | TXD_2        |
| H3   | `ETH_TXD3`   | out                         | TXD_3        |
| F3   | `ETH_TX_EN`  | out                         | TX_EN        |
| E2   | `ETH_RXD0`   | in                          | RXD_0        |
| F4   | `ETH_RXD1`   | in                          | RXD_1        |
| E5   | `ETH_RXD2`   | in                          | RXD_2        |
| E3   | `ETH_RXD3`   | in                          | RXD_3        |
| F5   | `ETH_RX_DV`  | in                          | RX_DV        |
| E4   | `ETH_RX_ER`  | in (unused by soc for now)  | RX_ER        |
| C3   | `ETH_CRS`    | in (unused)                 | CRS          |
| D5   | `ETH_COL`    | in (unused)                 | COL          |
| D3   | `ETH_MDC`    | out                         | MDC          |
| C4   | `ETH_MDIO`   | inout, 1.5k pull-up to +3V3 | MDIO         |
| A3   | `ETH_RST_N`  | out, 10k pull-up            | RESET_N      |
| B4   | `ETH_INT_N`  | in, 10k pull-up             | PWR_DOWN/INT |

the tx/rx clocks are on PCLKT balls because ethernet.v runs fsms on them.

### bank 2: sram data (exactly 32 balls)

| balls                           | nets                                                |
| ------------------------------- | --------------------------------------------------- |
| K20 K19 J20 J19 K18 H20 J18 G19 | `SRAM_D0`..`SRAM_D7` (chip U_RAM0, IO0-7, lane BE0) |
| G20 F19 F20 E20 E19 D19 D20 C20 | `SRAM_D8`..`SRAM_D15` (U_RAM0, IO8-15, lane BE1)    |
| J16 H17 J17 H18 H16 G18 G16 F17 | `SRAM_D16`..`SRAM_D23` (U_RAM1, IO0-7, lane BE2)    |
| F18 E17 E18 D18 F16 E16 D17 C18 | `SRAM_D24`..`SRAM_D31` (U_RAM1, IO8-15, lane BE3)   |

### bank 3: sram address and control

| balls                                   | nets                                                      |
| --------------------------------------- | --------------------------------------------------------- |
| T17 U16 U17 U18 T18 R18 U19 T19 U20 R20 | `SRAM_A0`..`SRAM_A9`                                      |
| T20 P20 P18 N20 P19 N19 T16 R17 P16 R16 | `SRAM_A10`..`SRAM_A19`                                    |
| N17                                     | `SRAM_CE_N` (both chips)                                  |
| P17                                     | `SRAM_OE_N` (both chips)                                  |
| M17                                     | `SRAM_WE_N` (both chips)                                  |
| N18                                     | `SRAM_BE0_N` -> U_RAM0 LB#                                |
| N16                                     | `SRAM_BE1_N` -> U_RAM0 UB#                                |
| M18                                     | `SRAM_BE2_N` -> U_RAM1 LB#                                |
| L17                                     | `SRAM_BE3_N` -> U_RAM1 UB#                                |
| L18 L16 M19 M20 L19 L20                 | spare (L19/L20 are PCLKT3, a 6-pin header or test points) |

mapping: `SRAM_A[19:0]` = mem_addr[21:2]. byte lane n = mem_addr[1:0] when mem_byte.
add 10k pull-ups on CE_N and WE_N so the sram is deselected while the fpga is unconfigured.

### bank 0: sd card + pmod A

| ball                    | net                                                | sd pin (microsd) |
| ----------------------- | -------------------------------------------------- | ---------------- |
| C10                     | `SD_CS_N` (sd_cs)                                  | 2 CD/DAT3        |
| B9                      | `SD_MOSI` (sd_mosi)                                | 3 CMD            |
| A9                      | `SD_MISO` (sd_miso)                                | 7 DAT0           |
| E10                     | `SD_SCLK` (sd_sclk), 33 ohm series near fpga       | 5 CLK            |
| D10                     | `SD_DAT1` (sd_dat1)                                | 8 DAT1           |
| C9                      | `SD_DAT2` (sd_dat2)                                | 1 DAT2           |
| E9                      | `SD_CD_N` (socket card-detect switch), 10k pull-up | socket CD        |
| A8 D9 A7 B8 D8 C8 E8 C7 | `PMODA_1..4`, `PMODA_7..10`                        |                  |

### bank 1: pmod B and C (spare io for later: vga, a second uart, a logic analyzer)

| balls                           | nets                        |
| ------------------------------- | --------------------------- |
| B19 A18 B18 C17 A17 B17 D16 B16 | `PMODB_1..4`, `PMODB_7..10` |
| C16 A16 E15 C15 D15 B15 A15 E14 | `PMODC_1..4`, `PMODC_7..10` |

pmod header (2x6, 2.54 mm): pins 1-4 / 7-10 io, 5/11 GND, 6/12 +3V3.

### unused user io

leave unconnected. they default to tri-state with a weak pull-down.

---

## 5. sram sheet (2x IS61WV102416, VERIFY pin numbers per package)

per chip:

- A0..A19 <- `SRAM_A0`..`SRAM_A19` (same on both)
- IO0..IO15 <- U_RAM0: `SRAM_D0..15`, U_RAM1: `SRAM_D16..31`
- CE# <- `SRAM_CE_N`, OE# <- `SRAM_OE_N`, WE# <- `SRAM_WE_N`
- LB#/UB# <- byte enables per the table above
- VDD (usually 2-3 pins) <- +3V3, 100 nF each + one 10 uF per chip
- VSS <- GND
- NC pins open

hdl note (not a board issue but it bites here): soc.v asserts `mem_we` for one
50 MHz cycle (20 ns). a 10 ns sram is fine for reads with the existing one-cycle
stall, but WE# must be a clean pulse inside that cycle with the address and
data already stable. generate WE# from a register clocked on the falling edge,
or add a second write cycle. byte writes need the 4 byte enables decoded from
mem_addr[1:0] + mem_byte (soc.v doesn't have them yet).

---

## 6. ethernet sheet (DP83848C, follow its datasheet reference schematic, VERIFY)

- MII connections per bank 7 table
- 25 MHz crystal on X1/X2 with load caps (or 25 MHz osc into X1, X2 open)
- PHY address straps: set address 1 (strap pins share with rxd/col/led pins,
  use 2.2k pull-up/down as the datasheet says). the os doesn't talk mdio yet,
  but note the address here when you pick it: `PHY_ADDR = 1`
- MII mode strap: MII (default), not RMII
- auto-negotiation enabled strap (default)
- TD+/TD-/RD+/RD- to the magjack, 49.9 ohm 1% termination to the center tap
  per pair + 100 nF on the center tap, exactly as the reference design
- RBIAS resistor (DP83848: 4.87k 1%) to GND
- link/speed leds from the phy led pins to the magjack leds
- decoupling every VDD pin, 10 uF bulk, ferrite on the analog supply
- RESET_N from `ETH_RST_N`
- magjack shield to chassis/GND through 1M || 4.7nF

the phy drives TX_CLK and RX_CLK (25 MHz at 100M, 2.5 MHz at 10M).
ethernet.v already handles the clock crossings.

---

## 7. usb / ft2232hl sheet (VERIFY against the ft2232h datasheet)

- usb-c D+/D- -> ft2232 DP/DM (90 ohm diff pair, short). optional usb esd diode array (USBLC6-2)
- 12 MHz crystal on OSCI/OSCO with ~27 pF caps (check crystal CL)
- VREGIN <- +3V3, VREGOUT -> `+1V8_FT` -> VCORE pins, 100 nF each + 3.3 uF
- VCCIO pins <- +3V3, VPHY and VPLL <- +3V3 through a ferrite, 100 nF each
- REF: 12k 1% to GND
- RESET#: 10k to +3V3
- TEST: GND
- EECS/EECLK/EEDATA: 93LC56 eeprom (optional, default vid/pid 0403:6010
  works without it; with it you can name the board)
- channel A (mpsse jtag):
  - ADBUS0 -> `JTAG_TCK`
  - ADBUS1 -> `JTAG_TDI`
  - ADBUS2 <- `JTAG_TDO`
  - ADBUS3 -> `JTAG_TMS`
- channel B (uart):
  - BDBUS0 (TXD) -> `UART_RX`
  - BDBUS1 (RXD) <- `UART_TX`
- PWREN#/SUSPEND#: leave open or an led

programming: `openFPGALoader -c ft2232 bitstream.bit` (sram) or `-f` (flash).
console: `/dev/tty.usbserial-xxxxB` at 115200.

---

## 8. sd card sheet

- socket VDD <- +3V3, 10 uF + 100 nF right at the socket
- 47k pull-ups to +3V3 on CMD, DAT0, DAT1, DAT2, DAT3 (cards need them in spi mode, unused lines must not float)
- 33 ohm series on SD_SCLK
- card detect switch -> `SD_CD_N` with 10k pull-up
- optional: a p-mosfet load switch on VDD controlled by the fpga, so you can power
  cycle a stuck card (sd.v's init assumes a card that just powered up)

---

## 9. librepcb steps (click by click, LibrePCB 2.1.1)

labels below are from the 2.1.1 quickstart docs (librepcb.org/docs/quickstart)
and from the strings in the installed app. anything marked (unconfirmed) i could
not find a label for: look for it in that spot, it may be worded differently.

the 2.x layout: one window. sidebar on the left (`Home`, `Libraries`,
`Open Documents`, plus the ERC / DRC / `Place Devices` docks when a project is
open), menu bar on top (`File Edit View Schematic Board Project Tools Help`),
editors open as tabs.

librepcb has no hierarchical sheets: net names are global across all schematic
sheets, so a net label `SRAM_A3` on sheet 3 and sheet 5 is the same net.

### 9.1 install the base libraries (once per workspace)

1. sidebar -> `Libraries`
2. in the remote list tick `LibrePCB Base` and `LibrePCB Connectors`
   (dependencies get ticked automatically)
3. click `Apply`
4. wait for the green check marks and for the progress bar at the bottom right
   to disappear (indexing). until then `Add Component` won't find the parts

you already have local libs `USBC`, `W25Q32JVSS-SOIC8`, `Memoty_Flash` in
`~/LibrePCB-Workspace/data/libraries/local`. reuse the usb-c receptacle from
`USBC`. the W25Q32 soic-8 package can be reused for the W25Q128JV only if the
package code matches (150 vs 208 mil body, VERIFY on the ordering code).

### 9.2 create the local library

1. sidebar -> `Libraries` -> `Create a New Library`
2. name `ftt-board`, author, version `0.1` -> `Create Library`
3. metadata page -> `Next`
4. import page (kicad/eagle) -> `Finish`
5. the library opens as a tab. this tab has the buttons `New Symbol`,
   `New Package`, `New Component`, `New Device` (2.1 swapped the first two, so
   read the label, don't click by position)

a librepcb part is 4 elements: symbol (schematic drawing) + package (footprint)
-> component (signals, which symbols/gates) -> device (component + package +
pad-to-signal map). you place devices in the schematic.

### 9.3 FPGA symbols (8 of them, one per gate)

key trick: a device can map MANY pads to ONE signal. so the PWR symbol needs one
`GND` pin, not 113, one `VCC` pin, not 20. the per-ball decoupling caps are
just 20 caps on the `+1V1` net in the schematic, placement happens on the board.

for each of `LFE5U_PWR`, `LFE5U_CFG`, `LFE5U_BANK0`, `LFE5U_BANK1`,
`LFE5U_BANK2`, `LFE5U_BANK3`, `LFE5U_BANK6`, `LFE5U_BANK7`:

1. library tab -> `New Symbol`
2. name (e.g. `LFE5U_BANK2`), category (`Integrated Circuits` -> `FPGA` or
   similar), `Next`
3. in the editor: `Import Pins From Datasheet` (the button in the empty-symbol
   banner, also labeled `Import Pins`). paste the pin names for that bank from
   the pinout csv, one per line. pin NAME = csv function name (`PL59A`,
   `VCCIO2`...), not the ball number. ball numbers only live in the package
   (unconfirmed: the exact paste format, check the dialog's hint)
4. or by hand: `Add Pin`, set name and length in the toolbar, `Tab` jumps to
   the name field, click to place, `R` / right-click rotates
5. `Draw Rectangle` on layer `Outlines`, tick `Grab Area`, around the pins
6. text tool: add `{{NAME}}` and `{{VALUE}}`
7. `Ctrl+S`

pins per gate:

- PWR: `VCC`, `VCCAUX`, `GND` (one each)
- CFG: `CFG_0 CFG_1 CFG_2 PROGRAMN INITN DONE MCLK D0 D1 D2 D3 D4 D5 D6 D7 CSSPIN SN CS1N WRITEN DOUT TCK TMS TDI TDO VCCIO8`
- BANKn: every io name of that bank from the csv + `VCCIOn` (one pin)

### 9.4 FPGA package (caBGA381)

doing 381 pads in the gui is the slow path. recommended: create the package in
the gui with 2 pads to get valid uuids and file layout, close librepcb, then
generate the other 379 `(pad ...)` and `(footprint_pad ...)` entries with a
script into
`~/LibrePCB-Workspace/data/libraries/local/ftt-board.lplib/pkg/<uuid>/package.lp`
(s-expression text, copy the format of the 2 pads you made). the file format
page says scripting the files is supported. reopen librepcb, it rescans.

gui steps:

1. library tab -> `New Package`
2. name `CABGA381_17x17_P0.8`, category, assembly type `SMT`, `Next`
3. pads page: type the pad names (ball numbers `A1`, `A2`...) into the pad
   input, `+` or `Return` after each -> `Finish`
4. in the footprint: `Add SMT Pad`, shape `Round`, size 0.4 mm (VERIFY from
   the lattice package drawing), place on a 0.8 mm grid. exact coordinates:
   right-click pad -> `Properties`. pad A1 is top-left, rows go down A..Y
   (skipping I O Q S X Z... check the drawing), columns 1..20 to the right
5. `Draw Rectangle` on `Top Documentation` 17 x 17 mm, a pin-1 marker on
   `Top Legend` near A1
6. `Generate Courtyard...` (in the package editor's menus, unconfirmed which)
7. `Ctrl+S`

### 9.5 FPGA component (the gates)

1. library tab -> `New Component`
2. name `LFE5U-45F`, category, prefix `U`, default value `LFE5U-45F-6BG381C`, `Next`
3. gates page: add the 8 symbols from 9.3, give each a gate suffix (`PWR`,
   `CFG`, `B0`...) so they show as `U1PWR`, `U1B2`... `Next`
4. signals page: signals are auto-created from the pin names. tick `Required`
   on the power signals (ERC then warns if they float). `Finish`
5. check the pin-signal map dropdowns, `Ctrl+S`

### 9.6 FPGA device

1. library tab -> `New Device`
2. pick component `LFE5U-45F` and package `CABGA381_17x17_P0.8`, `Next`
3. metadata: name `LFE5U-45F-6BG381C`, datasheet url, `Next`
4. pinout page: for every pad pick the signal from the dropdown. all 113 GND
   balls + the serdes-to-GND balls (section 3) -> `GND`, the 20 VCC balls ->
   `VCC`, VCCIOn balls -> `VCCIOn`, etc. RESERVED and NC balls (W4 W5 W8 W9
   W10 W11 W13 W14 W17 W18 K16 K17) -> leave unconnected. this map is the one
   file worth scripting (`dev/<uuid>/device.lp`, one `(pad <uuid> (signal <uuid>))`
   per pad), generated straight from the csv
5. parts page: MPN `LFE5U-45F-6BG381C`, manufacturer `Lattice` -> `Finish`
6. `Ctrl+S`, then fix whatever the editor's check messages report

### 9.7 the other parts

before making any: in the schematic `Add Component` dialog search for the part
or a generic one (resistor, capacitor, led, button, pin header, crystal are in
LibrePCB Base). make new ones only for: IS61WV102416, FT2232HL, DP83848C,
TLV62569, magjack, microsd socket, oscillator, 93LC56. same 9.3 -> 9.6 flow,
one gate each, pads by hand (64 pins is fine in the gui).

### 9.8 project + sheets

1. sidebar `Home` -> `New Project`
2. name `ftt-board`, location default (workspace `projects/`), `Next`
3. init page: first schematic name `power`, board name `board` -> `Finish`
4. it opens the schematic tab. `Add Drawing Frame` -> pick A3 -> `OK`
5. more sheets: `New Sheet...` (in the menu bar; the docs list it under
   `Project`), name them per the list below. rename: `Rename Sheet...`,
   delete: `Remove Sheet`

sheets:

1. `power`: usb-c, polyfuse, 3 regulators with jumpers, sequencing (3V3 -> EN of 1V1/2V5), power led
2. `fpga power`: PWR gate, every decoupling cap from section 2, ferrite on VCCAUX
3. `fpga config`: CFG gate, flash, pull-ups, PROGRAMN button, DONE led, jtag header
4. `fpga io`: the six bank gates with net labels from section 4, VCCIO caps next to each bank
5. `clock + ui`: oscillator, leds, buttons, pmod headers
6. `memory`: two sram chips
7. `ethernet`: phy, crystal, straps, magjack
8. `usb`: ft2232hl, eeprom, crystal
9. `sd`: socket, pull-ups

### 9.9 drawing on a sheet

- place a part: toolbar `Add Component` -> search -> pick the device/part ->
  `OK` -> click to place. `R` rotate, `M` mirror, `Esc` ends (dialog comes back
  for the next one). `Tab` focuses the value field in the toolbar
- place an fpga gate: add `LFE5U-45F-6BG381C` once; each click places the next
  gate. place the PWR gate on `fpga power`, then switch sheet and keep adding
  the remaining gates of the SAME `U1` (unconfirmed how 2.x offers "add the
  next gate of U1" on another sheet: if it starts a new U2, cut/paste the gate
  between sheets instead)
- supplies: toolbar `GND Supply` / `VCC Supply`. for `+3V3`, `+2V5`, `+1V1`,
  `+5V` place a `VCC Supply` and name its net (double-click the wire or the
  supply symbol -> net name). every symbol with the same net name is the same
  net on every sheet
- wire: `Draw Wire`, click a pin, click the other end. red circle on a pin =
  required and unconnected, green = optional
- net label: `Add Net Label`, click on a wire, click to place. double-click the
  label to name the net (`SRAM_A3`...). this is how the fpga io sheet connects
  to the memory sheet, no wire between sheets
- unused fpga io: just leave it open. there is no no-connect flag in librepcb
  (none found in the app), unconnected optional pins don't raise ERC errors

### 9.10 check the schematic

1. sidebar -> `Electrical Rule Check (ERC)` dock
2. click each message to jump to it. fix it, or click the eye icon to approve
   it if it's intentional (RESERVED / NC / unused io)
3. every net from section 4 shows up on 2 sheets (fpga + peripheral). a typo'd
   label (`SRAM_A03`) makes a 1-pin net, the ERC flags it

### 9.11 net classes

1. `Project` -> `Project Setup...` -> `Net Classes` tab
2. `Add Net Class:` type `power` -> add. same for `sram`, `usb`, `eth_mdi`
3. assign: double-click a wire/label of the net -> net properties -> net class
   (unconfirmed label). in 2.x a net class can set default trace width and via
   drill: power 0.5 mm, everything else default
4. librepcb has no diff-pair router: route usb and eth_mdi as two parallel
   traces by hand, width/gap from the fab's impedance calculator

### 9.12 board

1. sidebar `Open Documents` -> `board`
2. `Board` -> `Board Setup...` (F7):
   - first tab: `Inner Copper Layers:` 2 (= 4-layer board), thickness 1.6 mm
   - `Design Rules` tab: default trace width, annular ring
   - DRC tab: min drill 0.2 mm, min trace / clearance from the fab
     (jlcpcb 4-layer: 0.09 mm trace/space, 0.2 mm via drill / 0.45 mm pad,
     VERIFY on their capabilities page)
3. outline: an outline is added automatically, drag its corners on
   `Board Outlines`
4. place: `Place Devices` dock (Ctrl+Alt+P) -> pick part ->
   `Place Selected Device`, `R` rotate, `F` flip to the bottom (the 100 nF caps
   under the bga go on the bottom)
5. planes: `Draw Plane` on inner 1 = `GND` net, inner 2 = `+3V3` (split for
   `+1V1` under the fpga core balls)
6. traces: `Draw Trace`, right-click cycles routing modes, `PgUp` / `PgDn`
   changes layer and drops a via
7. `Run Design Rule Check` (F8), quick check is Shift+F8, results in the DRC dock

### 9.13 outputs

- bom: `Bill Of Materials...` (a review dialog in 2.x, menu unconfirmed)
- gerbers/drill/pick&place: `Project` -> `Output Jobs...`, or `Order PCB`
- before exporting: tick every item in section 11

---

## 10. constraints file (nextpnr-ecp5 .lpf), matches section 4

```
LOCATE COMP "clk" SITE "G2";
IOBUF PORT "clk" IO_TYPE=LVCMOS33;
FREQUENCY PORT "clk" 50 MHZ;

LOCATE COMP "uart_rx" SITE "J4";
LOCATE COMP "uart_tx" SITE "J3";
LOCATE COMP "btn_rst_n" SITE "M5";

LOCATE COMP "mii_tx_clk" SITE "G3";
LOCATE COMP "mii_rx_clk" SITE "F2";
FREQUENCY PORT "mii_tx_clk" 25 MHZ;
FREQUENCY PORT "mii_rx_clk" 25 MHZ;

LOCATE COMP "sd_cs" SITE "C10";
LOCATE COMP "sd_mosi" SITE "B9";
LOCATE COMP "sd_miso" SITE "A9";
LOCATE COMP "sd_sclk" SITE "E10";
LOCATE COMP "sd_dat1" SITE "D10";
LOCATE COMP "sd_dat2" SITE "C9";
# ... sram, mii data, leds the same way from the tables above
# and IOBUF ... IO_TYPE=LVCMOS33 for every port
```

flow: `yosys -p "synth_ecp5 -json soc.json"` -> `nextpnr-ecp5 --45k --package CABGA381 --speed 6 --lpf board.lpf` -> `ecppack` -> `openFPGALoader`.
run this with the real top level BEFORE ordering the board: it proves the
pinout is legal and that the cpu closes timing at 50 MHz on a -6 part.

---

## 11. before you order

- [ ] nextpnr run with the final lpf passes and meets 50 MHz
- [ ] every VERIFY part checked against its datasheet (pinout + footprint)
- [ ] serdes balls to GND, reserved balls open, K16/K17 open
- [ ] cfg pins = 010, all bank 8 pull-ups to 3.3 V, flash is a 3.3 V part
- [ ] 3.3 V comes up first (enables chained)
- [ ] TCK pull-down, TMS/TDI/TDO pull-ups
- [ ] one 100 nF per fpga power ball
- [ ] uart tx/rx not swapped (ft TXD -> fpga UART_RX)
- [ ] usb-c CC 5.1k pull-downs present
- [ ] sd pull-ups present
- [ ] test points on every rail, CLK50, DONE, INITN, UART_TX
- [ ] jumpers in series with each regulator output for first power-up
