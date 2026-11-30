#include "../section5/trap.h"
#include "check.h"

#define SYS_GETLR 1 
#define SYS_SETLR 2 
#define SYS_SWAPLR 3

int on_sys(int n, int a, int b, int c) {
    int v;
    if (n == SYS_GETLR)
        return get_user_lr();
    if (n == SYS_SETLR) {
        set_user_lr(a);
        return 0;
    }
    if (n == SYS_SWAPLR) {
        v = get_user_lr();
        set_user_lr(v);
        return 7;
    }
    return -1;
}
void finish() {
    if (fails == 0)
        uputs("LR OK\n");
    else 
        uputs("LR FAIL\n");
    uflush();
    halt();
}

void landing() {
    check("set: returned through the new lr", 1, 1);
    finish();
}

int main() {
    int lr;
    fails = 0;
    on_svc((int)&on_sys);

    lr = syscall(SYS_GETLR, 0, 0, 0);
    check("get: lr points into the code", lr >= 0x10000 && lr < 0x20000, 1);
    check("swap: read and write back, returns normally", syscall(SYS_SWAPLR, 0, 0, 0), 7);

    syscall(SYS_SETLR, (int)&landing, 0, 0);
    check("set: should not get here", 0, 1);
    finish();
    return 0;
}