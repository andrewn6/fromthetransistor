// sptest.c - banked sp: traps from user run on the kernel's stack and
// hand the user its own sp back. needs --uart.
// user code can't touch mmio, so it checks through a syscall.
#include "../../section5/trap.h"
#include "../check.h"

// kernel's stack starts at 0x00800000, above the user's
#define USER_SP 0x007F8000

// SYS_WHERE returns the address of a kernel local
#define SYS_WHERE 1
#define SYS_CHECK 2
#define SYS_DONE 3

int ticks;
int tick_sp;

// ---- kernel ----

int on_syscall(int n, int a, int b, int c) {
    int here;
    int *load = (int *)TIMER_LOAD;
    if (n == SYS_WHERE)
        return (int)&here;
    if (n == SYS_CHECK) {
        check((char *)a, b, c);
        return 0;
    }
    if (n == SYS_DONE) {
        *load = 0;
        if (fails == 0)
            uputs("SP OK\n");
        else
            uputs("SP FAIL\n");
        uflush();
        halt();
    }
    return -1;
}

void on_tick(int *frame) {
    int here;
    int *status = (int *)TIMER_STATUS;
    *status = 1;
    ticks = ticks + 1;
    tick_sp = (int)&here;
}

// ---- user ----

void ucheck(char *name, int got, int want) {
    syscall(SYS_CHECK, (int)name, got, want);
}

void user_part2() {
    int here;
    int at = (int)&here;
    ucheck("user: enter_mode from user sets sp", at < USER_SP - 1024 && at > USER_SP - 1024 - 256, 1);
    syscall(SYS_DONE, 0, 0, 0);
}

void user_main() {
    int here;
    int keep;
    int before;
    int k1;
    int k2;

    keep = 1234;
    before = (int)&here;
    ucheck("user: runs on the user stack", before < USER_SP && before > USER_SP - 256, 1);

    k1 = syscall(SYS_WHERE, 0, 0, 0);
    ucheck("svc: handler runs on the kernel stack", k1 > USER_SP, 1);
    ucheck("svc: user sp is back after the trap", (int)&here, before);
    ucheck("svc: user locals survive", keep, 1234);

    k2 = syscall(SYS_WHERE, 0, 0, 0);
    ucheck("svc: kernel stack doesn't leak per trap", k2, k1);

    // the kernel started the timer, irqs are on in user mode
    while (ticks < 3) { }
    ucheck("irq: handler runs on the kernel stack", tick_sp > USER_SP, 1);
    ucheck("irq: user sp is back after the tick", (int)&here, before);

    enter_mode((int)&user_part2, USER_SP - 1024, MODE_USR);
}

int main() {
    int here;
    int *load = (int *)TIMER_LOAD;

    fails = 0;
    ticks = 0;
    check("kernel: boots on the kernel stack", (int)&here > USER_SP, 1);
    on_svc((int)&on_syscall);
    on_irq((int)&on_tick);
    *load = 2000;
    enter_mode((int)&user_main, USER_SP, MODE_USR);
    return 0;
}
