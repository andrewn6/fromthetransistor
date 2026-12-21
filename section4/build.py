import sys, os

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
sys.path.insert(0, os.path.join(os.path.dirname(HERE), "section3"))

import struct
import re 
import compiler
import assembler
import linker

USER_BASE = 0x400000
LIB_BASE = 0x600000
LIB_MAGIC = 0x5542494C
DYN_MAGIC = 0x314E5944
LIBU_SRC = os.path.join(os.path.dirname(HERE), "section6", "libu.c")

DYN_MAIN = r"""
__dyn_main:
    bl main 
    mov r1, r0
    mov r0, #1 
    svc 0
.Ldynhang:
    b .Ldynhang
"""
KERNEL_START = r""" 
.text
.global _start
_start:
    ldr sp, =0x00800000    @ set up stack: qemu -kernel boots with sp=0
    bl __vectors
    bl main 
    mov r0, #0x18
    ldr r1, =0x20026
    svc 0x123456
.Lhang:
    b .Lhang
"""

USER_START = r"""
.text
.global _start 
_start:
    bl main 
    mov r1, r0 
    mov r0, #1
    svc 0
.Lhang:
    b .Lhang
"""
RUNTIME = r"""
@ trap vectors at 0x10008 (svc), 0x1000C (prefetch), 0x10010 (data),
@ 0x10018 (irq). each is ldr pc, [pc, #imm], jumping through a word
@ further on (irq's is 0x10040, past the c handler slots).
__vectors:
    ldr r0, =0x00010008
    ldr r1, =0xE59FF018
    str r1, [r0]
    str r1, [r0, #4]
    str r1, [r0, #8]
    ldr r1, =__svc
    str r1, [r0, #0x20]
    ldr r1, =__pabt
    str r1, [r0, #0x24]
    ldr r1, =__dabt
    str r1, [r0, #0x28]
    ldr r1, =0xE59FF020    @ ldr pc, [pc, #0x20]
    str r1, [r0, #0x10]
    ldr r1, =__irq
    str r1, [r0, #0x38]
    bx lr

@ int prog_table() - address of the program table build.py appends (--prog)
prog_table:
    ldr r0, =__progs
    bx lr
@ irq stub: call the c handler at IRQ_FN (0x1003C) with the saved
@ frame (r0-r12, lr), then resume the interrupted instruction.
__irq:
    push {r0-r12, lr}
    mov r0, sp
    ldr r2, =0x0001003C
    ldr r2, [r2]
    cmp r2, #0
    beq .Lnoirq
    mov lr, pc
    bx r2
    pop {r0-r12, lr}
    .word 0xE25EF004       @ subs pc, lr, #4
.Lnoirq:
    mov r0, #0x18          @ no handler: exit, like svc
    ldr r1, =0x20026
    svc 0x123456

@ int syscall(int n, int a, int b, int c) - svc 0 with args in r0-r3
syscall:
    svc 0
    bx lr

@ svc stub: call the c handler at SVC_FN (0x10038) with r0-r3 as
@ the caller passed them, hand its r0 back. no handler: return -1.
@ movs pc, lr returns and restores the flags.
__svc:
    add lr, lr, #4         @ match the irq frame: resume + 4
    push {r0-r12, lr}
    ldr r12, =0x00010044
    str sp, [r12]          @ SVC_FRAME = the saved frame
    ldr r12, =0x00010038
    ldr r12, [r12]
    cmp r12, #0
    beq .Lnosvc
    mov lr, pc
    bx r12
    b .Lsvcret
.Lnosvc:
    mvn r0, #0
.Lsvcret:
    str r0, [sp]           @ the result lands in the frame's r0
    pop {r0-r12, lr}
    .word 0xE25EF004       @ subs pc, lr, #4se

    
@ abort stubs: save what the faulting code can see, call the c
@ handler at ABORT_FN (0x10034) with r0 = 1 data / 0 prefetch,
@ restore, retry the access. subs pc also restores the flags.
__dabt:
    push {r0-r12, lr}
    mov r0, #1
    mov r1, sp             @ the saved frame, frame[13] is the return lr
    bl __abort_call
    pop {r0-r12, lr}
    .word 0xE25EF008       @ subs pc, lr, #8
__pabt:
    push {r0-r12, lr}
    mov r0, #0
    mov r1, sp
    bl __abort_call
    pop {r0-r12, lr}
    .word 0xE25EF004       @ subs pc, lr, #4
__abort_call:
    ldr r2, =0x00010034
    ldr r2, [r2]
    cmp r2, #0
    beq .Lnohandler
    bx r2                  @ tail call, handler returns to our caller
.Lnohandler:
    mov r0, #0x18          @ no handler: exit, like svc
    ldr r1, =0x20026
    svc 0x123456

    
@ int get_cpsr() / int get_spsr() / void set_spsr(int psr) / void set_cpsr(int psr)
get_cpsr:
    .word 0xE10F0000       @ mrs r0, cpsr
    bx lr
@ int get_user_lr() / void set_user_lr(int lr) - the interrupted code's
@ lr, which the cpu keeps aside during a trap. kernel only.
get_user_lr:
    push {lr}^             @ stores the user's lr, not ours
    pop {r0}
    bx lr
set_user_lr:
    push {r0}
    pop {lr}^              @ loads into the user's lr, ours is untouched
    bx lr
@ int get_user_sp() / void set_user_sp(int sp) - the user's banked sp. kernel only.
get_user_sp:
    push {sp}^             @ stores the user's sp, not ours
    pop {r0}
    bx lr
set_user_sp:
    push {r0}
    pop {sp}^              @ loads into the user's sp
    bx lr
get_spsr:
    .word 0xE14F0000       @ mrs r0, spsr
    bx lr
set_spsr:
    .word 0xE16FF000       @ msr spsr_fsxc, r0
    bx lr
set_cpsr:
    .word 0xE12FF000       @ msr cpsr_fsxc, r0 (flags + i bit)
    bx lr

@ void enter_mode(int pc, int sp, int psr) - exception-return to pc with
@ the mode and flags in psr, e.g. MODE_USR to drop into user mode. sp is
@ the user's sp: the kernel keeps its own, traps from user land back on it.
@ called from user, ^ is ignored and the pop just sets sp.
enter_mode:
    mov lr, r0
    push {r1}
    pop {sp}^              @ the user's sp = r1
    .word 0xE16FF002       @ msr spsr_fsxc, r2
    .word 0xE1B0F00E       @ movs pc, lr

@ void halt() - stop the sim from anywhere, like returning from main
halt:
    mov r0, #0x18
    ldr r1, =0x20026
    svc 0x123456

@ void jump_to(int addr) - tail-call an address, for the bootloader.
@ args live in r0, so this is just a bx with a veneer so C can call it
jump_to:
    bx r0

@ void putstr(char *s) - semihosting SYS_WRITE0
putstr:
    mov r1, r0
    mov r0, #4
    svc 0x123456
    bx lr

@ int putchar(int c) - semihosting SYS_WRITEC (r1 = pointer to the char)
putchar:
    sub sp, sp, #4
    strb r0, [sp]
    mov r1, sp
    mov r0, #3
    svc 0x123456
    add sp, sp, #4
    bx lr

@ unsigned divide: r0 = r0 / r1, remainder -> r2
__udivsi3:
    mov r2, #0
    mov r3, #0
    mov r4, #1
    cmp r1, #0
    beq .Ludzero
.Ludshift:
    cmp r1, r0
    bhi .Ludsub
    lsl r5, r1, #1      @ next doubled divisor
    cmp r5, r1
    blo .Ludsub         @ wrapped past 2^32: stop before shifting
    mov r1, r5
    lsl r4, r4, #1
    b .Ludshift
.Ludsub:
    cmp r0, r1
    blo .Ludnext
    sub r0, r0, r1
    add r3, r3, r4
.Ludnext:
    lsr r1, r1, #1
    lsr r4, r4, #1
    cmp r4, #0
    bne .Ludsub
    mov r2, r0
    mov r0, r3
    bx lr
.Ludzero:
    mov r0, #0
    mov r2, #0
    bx lr

@ signed: r0 = r0 / r1
__divsi3:
    push {r12, lr}
    cmp r0, #0
    rsblt r0, r0, #0
    movlt r12, #1
    movge r12, #0
    cmp r1, #0
    rsblt r1, r1, #0
    eorlt r12, r12, #1
    bl __udivsi3
    cmp r12, #0
    rsbne r0, r0, #0
    pop {r12, lr}
    bx lr

@ signed: r0 = r0 % r1 (sign follows dividend)
__modsi3:
    push {r12, lr}
    cmp r0, #0
    movlt r12, #1
    movge r12, #0
    rsblt r0, r0, #0
    cmp r1, #0
    rsblt r1, r1, #0
    bl __udivsi3
    cmp r12, #0
    rsbne r2, r2, #0
    mov r0, r2
    pop {r12, lr}
    bx lr
"""

BUILD_DIR = os.path.join(HERE, "build")

def labels(asm):    
    return re.findall(r"^\s*([A-Za-z_]\w*):", asm, re.M)

def lib_body(path=LIBU_SRC):
    with open(path) as f:
        return RUNTIME + "\n" + compiler.compile_text(f.read(), path)

def name_table(label, names):
    out = [f"{label}:"]
    for n in names:
        if len(n) > 15:
            raise SystemExit(f"build: {n!r} is too long for the link table (15 chars)")
        out += [f'    .asciz "{n}"', f"    .zero {15 - len(n)}", f"    .word {n}"]
    return "\n".join(out) + "\n"

def lib_text(path):
    body = lib_body(path)
    names = labels(body)
    head = f""".text 
.global _start
_start:
    b _start 
    .word {LIB_MAGIC:#x}
    .word {len(names)}
    .word __exports
""" 
    return head + name_table("__exports", names) + body 

def dyn_text(asm_text, cfile):
    defined = set(labels(asm_text))
    used = set(re.findall(r"\bbl\s+([A-Za-z_]\w*)", asm_text))
    used |= set(re.findall(r"=\s*([A-Za-z_]\w*)", asm_text))
    imports = sorted(used - defined)
    exports = set(labels(lib_body()))
    missing = [n for n in imports if n not in exports]
    if missing:
        raise SystemExit(f"build: {cfile} uses {', '.join(missing)}, which libu doesn't have")
    head = f""".text
.global _start
_start:
    b __dyn_main
    .word {DYN_MAGIC:#x}
    .word {len(imports)}
    .word __imports
"""
    stubs = ""
    for n in imports:
        stubs += f"{n}:\n"
        stubs += "    .word 0xE51FF004      @ ldr pc, [pc, #-4]: jump through the next word\n"
        stubs += "    .word 0               @ exec puts libu's address here\n"
    return head + name_table("__imports", imports) + DYN_MAIN + stubs + asm_text

def progs_blob(progs, pad):
    head = struct.pack("<I", len(progs))
    images = b""
    table_len = 4 + 24 * len(progs)
    for name, path in progs:
        with open(path, "rb") as f:
            img = f.read()
        img += b"\0" * (-len(img) % 4)
        head += name.encode()[:15].ljust(16, b"\0")
        head += struct.pack("<II", table_len + len(images), len(img))
        images += img 
    return b"\0" * pad + head + images

def build(cfile, elffile, user=False, progs=(), lib=False, dyn=False):
    with open(cfile) as f:
        src = f.read()
    asm_text = compiler.compile_text(src, cfile)
    if lib:
        full = lib_text(cfile)
        base = LIB_BASE
    elif dyn:
        full = dyn_text(asm_text, cfile)
        base = USER_BASE
    else:
        start = USER_START if user else KERNEL_START 
        full = start + RUNTIME + "\n" + asm_text
        base = USER_BASE if user else linker.ELFLinker.DEFAULT_LOAD_ADDR
    
    a = assembler.Asm()
    a.pass1(full)
    a.pass2()
    text, data, symbols, relocs = a.object()
    if lib and data:
        raise SystemExit("build: libu can't have globals or string literals, its pages are shared read-only")

    ld = linker.ELFLinker(load_addr=base)
    ld.add_section(".text", text)
    ld.add_section(".data", data, flags=linker.SHF_ALLOC | linker.SHF_WRITE)
    pad = -(len(text) + len(data)) % 4
    ld.add_section(".progs", progs_blob(progs, pad), flags=linker.SHF_ALLOC | linker.SHF_WRITE)
    ld.add_symbol("__progs", pad, ".progs", type_=linker.STT_OBJECT)
    for name, (sec, off) in symbols.items():
        ld.add_symbol(name, off, sec,
                      type_=linker.STT_OBJECT if sec == ".data" else linker.STT_FUNC)
    for (sec, off, rtype, sym, addend) in relocs:
        ld.add_relocation(off, sym, sec, type_=rtype, addend=addend)
    ld.link(entry="_start")

    # all outputs land in section4/build/ so the tree stays clean
    os.makedirs(BUILD_DIR, exist_ok=True)
    elfpath = os.path.join(BUILD_DIR, elffile)
    ld.write_elf(elfpath)
    print(f"built {elfpath} ({os.path.getsize(elfpath)} bytes)")
    print(f"run: qemu-system-arm -M versatilepb -nographic -semihosting -kernel {elfpath}")

    # flat image for the verilator arm7_cpu (section3): .text + .data
    # concatenated, to be loaded at the linked base. the cpu testbench
    # takes the file and the base as its two arguments.
    flat = b"".join(bytes(s.content) for s in ld.sections)
    binfile = os.path.join(BUILD_DIR, os.path.splitext(elffile)[0] + ".bin")
    with open(binfile, "wb") as f:
        f.write(flat)
    print(f"flat {binfile} ({len(flat)} bytes), load base {ld.sections[0].addr:#x}")
    print(f"cpu: ../obj_dir_cpu/cpu_sim {binfile} {ld.sections[0].addr:#x}")

if __name__ == "__main__":
    args = sys.argv[1:]
    user = False
    lib = False
    dyn = False
    progs = []
    files = []
    while args:
        a = args.pop(0)
        if a == "--user":
            user = True
        elif a == "--lib":
            lib = True
        elif a == "--dyn":
            dyn = True
        elif a == "--prog":
            name, path = args.pop(0).split("=", 1)
            progs.append((name, path))
        else:
            files.append(a)
    if len(files) != 2:
        print("usage: uv run build.py [--user | --lib | --dyn] input.c output.elf [--prog name=file.bin ...]", file=sys.stderr)
        sys.exit(1)
    build(files[0], files[1], user, progs, lib, dyn)
