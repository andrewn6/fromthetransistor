# how c runs on the homemade arm7: toolchain -> kernel -> user space -> verilog

## 0. the layers

```
 USER MODE   section5/user/*.c   main(char *arg)
             ulib.h: list()/write()/open() -> syscall(n,a,b,c)
             build.py runtime:  syscall: svc 0 ; bx lr
                     |  svc 0 / timer irq / mmu abort
 KERNEL      asm stubs __svc / __irq / __dabt (push r0-r12,lr)
             handler slots: SVC_FN 0x10038, IRQ_FN 0x1003C, ABORT_FN 0x10034, SVC_FRAME 0x10044
             kernel.c (one file that #includes all the others)
             syscall.c -> proc.c / vm.c / file.c / fat.c -> sd.c, uart.h, mmu.h (mmio pokes)
                     |  loads/stores
 VERILOG     arm7_cpu.v --va--> mmu.v --pa--> soc.v address decode:
             uart.v 0x40001000, ethernet 0x40002000, mmu ctrl 0x40006000,
             timer.v 0x40007000 (irq), sd.v 0x40008000 (spi pins), else -> ram
                     |  verilator ports
 C++ TB      tb/cpu_tb.cpp: 2MB sram, uart rx/tx drivers, SdCard model over sd.img,
             stops when the cpu halts (svc 0x123456) or after 80M cycles
```

## 1. toolchain: .c to .bin (section4/build.py:294)

1. compile: `compiler.py` preprocesses, tokenizes, parses, and outputs arm asm text.
2. glue: the startup asm (`KERNEL_START` or `USER_START`) and `RUNTIME` asm are pasted in front of it. there is no separate crt file, it is all one text blob.
3. assemble: `section3/assembler.py`.
4. link: `section4/linker.py`. code starts 0x54 past the load address (after the elf header), so the entry is:
   - kernel: loads at 0x10000, entry **0x10054**
   - user: loads at 0x400000, entry **0x400054**
5. output: `.elf` (for qemu) and `.bin` (raw bytes). there is no bss: globals are zero bytes inside the image.

### startup code

- kernel: `sp = 0x800000`, `bl __vectors`, `bl main`, then `svc 0x123456` (halt).
- user: `bl main`, then `exit(r0)`. so `return 3` from main is exit status 3.

### runtime asm, in every binary

- `__vectors` writes jump instructions at the cpu's fixed trap addresses: 0x10008 svc, 0x10010 data abort, 0x10018 irq. 0x10000-0x10053 is free ram because the .bin has no elf header.
- `syscall` is just `svc 0; bx lr`. the 4 args are already in r0-r3.
- `__svc`:
  1. pushes r0-r12 and lr (a 14 word frame)
  2. stores sp at 0x10044, so c can reach the frame through `svc_frame()`
  3. calls whatever function address sits in 0x10038 (`on_syscall`)
  4. writes the return value into frame r0
  5. pops and runs `subs pc, lr, #4`
- kernel-only helpers:
  - `get/set_user_sp` and `get/set_user_lr` use `push/pop {..}^` to reach the user's registers
  - `get/set_spsr` read and write the saved mode
  - `enter_mode` drops into user mode

### how programs get inside the kernel

each `--prog ls=build/ls.bin` adds an entry to a `.progs` table glued into the kernel image:

- a count
- per program: a 16 byte name, an offset, a size
- then the program images

`prog_find` (proc.c) scans it, and `exec` copies the bytes out.

### compiler limits

- at most 4 function args (no args passed on the stack)
- function pointers can only be called from asm, which is why `on_syscall`'s address goes in a slot
- the preprocessor only does `#include` and simple `#define`
- `char` is unsigned
- no prototypes needed
- one file per binary, which is why kernel.c `#include`s every other .c
- a duplicate function definition silently wins (`map_range` is in both kernel.c and proc.c; both copies are identical)

## 2. boot (scripts/ftt kernel, tb/cpu_tb.cpp)

`ftt kernel`:

1. builds each user program with `--user`
2. makes `fs.img` with mkfat.py and copies it to `sd.img`
3. builds kernel.c with all the `--prog`s
4. runs `cpu_sim kernel.bin 0x10054 --uart hello 8000000 --sd sd.img`

the testbench:

- memory: a 2MB `sram[]` at 0x10000 and a 64KB `stk[]` at 0x7F0000. any other address is fatal.
- reset: the cpu resets to 0x10000, and the tb writes `b 0x10054` there.
- every cycle it:
  - answers ram reads (soc.v adds a 1 cycle wait) and commits writes
  - drives `RxDriver`, which types `hello\n` onto the uart rx pin
  - runs `TxDecoder`, which turns the tx pin back into characters on your terminal
  - steps `SdCard`, which speaks spi-mode sd against sd.img (CMD0/8/55/41/58 setup, CMD17 read, CMD24 write)
- it stops when the cpu sets `halted` (any `svc 0x123456`) or after 80M cycles.

## 3. the kernel (section5/kernel/)

### kernel.c main

1. builds a boot page table at 0x10C000. the kernel image 0x10000-0x50000 is mapped user-readable (see user_main below).
2. stores `on_syscall`, `on_tick` and `on_fault` in the handler slots.
3. turns the mmu on.
4. `fat_mount()` reads the card's boot block (through sd_init).
5. creates the first process, running `user_main`.
6. starts the timer (every 50000 cycles).
7. drops to user mode.

### processes (proc.c)

there are 3 slots, and pid = slot + 1. each slot gets fixed physical memory:

| per slot   | address              |
|------------|----------------------|
| page table | `0x100000 + i*0x4000` |
| stack      | `0x80000 + i*0x8000`  |
| code       | `0x110000 + i*0x10000` |

`proc_map` gives every process the same virtual addresses:

- code at **0x400000**
- stack at **0x7F0000-0x7F8000**
- the mmap window at 0x500000

### the big trick: switching processes by rewriting the trap frame

- `proc_save` and `proc_load` copy the 14 word frame plus the user's sp, lr and saved mode. `proc_load` also switches the page table.
- when `__svc` pops the edited frame and returns, the cpu is running a *different* process.

### blocking calls rewind

if `read` has no byte yet, or `wait` has no dead child:

1. it does `frame[13] -= 4`, so the `svc` instruction runs again later
2. it switches to another process
3. when this process is scheduled again, the call simply retries

### the process calls

| call | what it does |
|------|--------------|
| fork | copies the stack, the code slot, mmap'd pages and fds into a free slot. the child gets r0 = 0, the parent the child's pid |
| exec(name, arg) | finds the program in `.progs` and copies it to this slot's code area (va 0x400054). resets the frame so the return goes to 0x400054, copies `arg` to the top of the stack (0x7F7FE0) and returns that address. the return lands in r0, so `main(char *arg)` gets it |
| exit | gives its children to the parent, frees pages and fds, marks itself dead, wakes a waiting parent, then switches |
| wait | reaps a dead child and returns its status, or rewinds and switches if there is none yet |

### timer and faults (trap.c)

- timer irq: `on_tick` acks the timer and calls `schedule`. it only switches if the interrupted code was in user mode, and switches round robin.
- a fault in the mmap window on a page that isn't there yet: `proc_fault` hands it a page from the pool at 0x50000.
- any other user fault kills the process. a fault in the kernel panics.

### files (file.c)

- a global file table, plus 8 fds per process. fds 0, 1 and 2 are the console.
- `open("console")` gives the console. any other name goes to fat.

### fat (fat.c)

- fat12, root folder only, 8.3 names.
- one-block cache:
  - `disk_sector(lba)` returns `disk_buf`
  - on a miss, it first writes back the old block if it's dirty, then calls `sd_read`
  - every pointer it returns goes stale on the next call with a different block. that is the "never hold two" rule.
- with no card, it falls back to the ramdisk at 0xC0000.

### sd driver (sd.c)

polled only, no interrupts. the registers:

| offset | register |
|--------|----------|
| +0 | DATA |
| +4 | STATUS: ready, avail, next |
| +8 | BLOCK |
| +C | write: CMD (1 = read, 2 = write). read: fsm state |

### console (uart.h, console.c)

- `uputc` waits for tx-ready, then writes DATA.
- `ugetc` waits for rx-valid, then reads DATA.
- `kprintf` and `panic` sit on top of these.

### user_main (user.c)

- pid 1 and the whole test suite.
- it is a function inside the kernel image but runs in **user mode**. that is why the kernel image is mapped user-readable.
- the catch: user code can poke kernel globals, so the protection isn't real yet.

## 4. user space (section5/user/)

- `ulib.h` has thin syscall wrappers plus `ustrlen`, `print` and `printn`.
- user code **cannot touch mmio**: mmu.v faults any user access to 0x4xxxxxxx. all i/o goes through read and write.
- ls.c's `name[13]` is a global, so it lives in the program image at 0x4xxxxx, where `user_ok` accepts it.

## 5. hardware as seen from c

### physical memory

| address | use |
|---------|-----|
| 0x10000 | `b 0x10054` reset jump (written by the tb) |
| 0x10008 / 10 / 18 | svc / data abort / irq vectors |
| 0x10034-0x10044 | handler slots + SVC_FRAME |
| 0x10054-0x50000 | kernel code, data and the embedded programs |
| 0x50000-0x80000 | mmap page pool |
| 0x80000 | 3 x 32KB user stacks |
| 0xC0000 | ramdisk (only used with no card) |
| 0x100000 | 3 x 16KB process page tables |
| 0x10C000 | boot page table |
| 0x110000 | 3 x 64KB code slots |
| 0x7F8000-0x800000 | kernel stack |

### mmio (kernel only, never translated)

| address | device |
|---------|--------|
| 0x40001000 | uart: +0 data, +4 {rx_valid, tx_ready} |
| 0x40002000 | ethernet |
| 0x40006000 | mmu control: +0 enable, +4 page table base (a write flushes the tlb), +8 fault address, +C fault reason |
| 0x40007000 | timer: +0 load, +4 count, +8 status/ack. raises irq |
| 0x40008000 | sd, registers as above |

### what every process sees

| va | what |
|----|------|
| 0x10000-0x50000 | the kernel image, user read/write (the shortcut above) |
| 0x400000 | your code slot |
| 0x500000 | the mmap window |
| 0x7F0000-0x7F8000 | your stack |
| everything else | kernel only, or a fault |

### mmu (mmu.v)

- one table: 4096 entries x 4KB pages, covering 16MB.
- entry format: `[31:12]` physical page, bit0 present, bit1 write, bit2 user.
- 32 entry tlb. on a miss it stalls the cpu 1 cycle while it reads the entry from ram.
- the user bit is only checked in user mode.
- a bad access becomes an abort.

### cpu traps (arm7_cpu.v)

only two modes (user and svc), and only sp has a second copy.

on `svc`:

- if the number is 0x123456, it halts.
- otherwise it:
  1. saves the return address, the flags, the mode and the user's lr
  2. switches to svc mode with irqs off
  3. swaps in the kernel sp
  4. jumps to 0x10008

`subs pc, lr, #4` reverses all of that.

the kernel is **never interrupted**: irqs come back on only when returning to user mode. so the long sd and uart polling loops can't be preempted.

### preemption

1. timer.v hits 0 and raises irq.
2. at its next user-mode instruction, the cpu traps to 0x10018 and runs `__irq`.
3. `on_tick` acks the timer.
4. `schedule` saves this process, loads another and switches the page table.
5. the return resumes the other process. that is the `2332323232` in the log.

## 6. worked trace: ls calls list(0, name)

1. **user c.** ls.c calls `list(0, name)`, which calls `syscall(13, 0, name, 0)`; the args go into r0-r3. every instruction fetch goes mmu.v (0x400xxx -> slot 1's code at 0x12xxxx) -> soc.v -> the tb's sram.
2. **svc 0.** the cpu enters svc mode with irqs off, swaps in the kernel sp and jumps to 0x10008.
3. **vector -> `__svc`.** it pushes the frame, stores sp at 0x10044 and calls `on_syscall(13, 0, name, 0)`.
4. **on_syscall -> sys_list.** `user_ok(name, 13)` passes (the address is in 0x400000-0x410000), then `fat_list(0, name)`.
5. **fat_list -> fat_dirent(0) -> disk_sector(root_start).** if the block is cached there is no i/o; otherwise `sd_read`.
6. **sd_read.** kernel stores to 0x40008xxx skip translation, and soc.v selects sd. it:
   - polls STATUS until ready
   - writes BLOCK (soc.v latches `sd_block`)
   - writes CMD = 1 (soc.v pulses `rd`)
7. **sd.v fsm:**
   1. IDLE -> `command(17, block)`
   2. SEND shifts 6 bytes out over spi (sclk divided by HALF)
   3. R1 waits for the card's reply
   4. RD_TOKEN waits for 0xFE
   5. per byte: RD_DATA clocks 8 bits, then RD_BYTE sets `dout` and `byte_available`
8. **card model (cpu_tb.cpp).** it samples mosi on rising sclk. on CMD17 it queues `FF 00 FF FE` + 512 bytes from sd.img + 2 crc bytes, shifted out on miso.
9. **bytes into c.** 512 times: poll STATUS & AVAIL, then read DATA. that read also raises `byte_ack` (soc.v:195), which moves the fsm to the next byte. after the crc bytes, the fsm is back at IDLE.
10. **back up.** fat_list finds the first file and writes `hello.txt` into `name`. that is a kernel store to 0x4xxxxx, translated through ls's page table. it returns 15 in r0.
11. **return.** `__svc` puts 15 in frame r0, pops and runs `subs pc, lr, #4`. the cpu goes back to user mode with irqs on and ls's sp, at the `bx lr` after `svc`, so `list()` returns 15.
12. **print.** `print(name)` -> `write(1, ...)` -> svc -> `sys_write` -> `uputc`:
    - `uputc` waits for tx-ready, then writes 0x40001000
    - uart.v sends the byte at 115200 baud
    - TxDecoder decodes the pin and `putchar`s it to your terminal
13. **exit.** `list(3)` returns -1, so main returns 3 -> `exit(3)`, and the kernel prints `pid 2 exit 3`. pid 1's rewound `wait` runs again, collects status 3, and continues.
14. **halt.** when every process has exited, the kernel prints `all processes exited` and runs `svc 0x123456`. the cpu sets `halted`, and the tb prints `halted on svc after N cycles`.
