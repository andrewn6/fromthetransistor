#include "../mmu.h"
#include "../trap.h"
#include "../../section4/uart.h"
#include "../../section4/eth.h"
#include "../../section6/net.c"
#include "console.c"
#include "syscall.h"
#include "file.c"
#include "syscall.c"
#include "trap.c"
#include "user.c"
#include "vm.c"
#include "proc.c"
#include "sd.c"
#include "fat.c"

#define PT 0x0010C000
#define USER_SP 0x007F8000
#define TICK 50000

void map_range(int *pt, int base, int pages, int flags) {
    int i;
    for (i = 0; i < pages; i++)
        mmu_map(pt, base + i * PAGE_SIZE, base + i * PAGE_SIZE, flags);
}

int main() {
    int *pt = (int *)PT;
    int *load = (int *)TIMER_LOAD;
    int i;

    kputs("kernel: boot\n");
    for (i = 0; i < PT_ENTRIES; i++)
        pt[i] = 0;

    map_range(pt, 0x00010000, KERNEL_PAGES, PTE_PRESENT | PTE_WRITE | PTE_USER);
    map_range(pt, 0x00100000, 16, PTE_PRESENT | PTE_WRITE);
    map_range(pt, 0x007F0000, 8, PTE_PRESENT | PTE_WRITE | PTE_USER);
    map_range(pt, 0x007F8000, 8, PTE_PRESENT | PTE_WRITE);
    map_range(pt, DISK_BASE, DISK_PAGES, PTE_PRESENT | PTE_WRITE);

    on_svc((int)&on_syscall);
    on_irq((int)&on_tick);
    mmu_on_abort((int)&on_fault);
    mmu_switch(pt);
    mmu_enable();
    kputs("kernel: paging on\n");
    fat_mount();
    net_init();
    kputs("kernel: net up, 10.0.0.2\n");
    
    proc_new((int)&user_main);

    *load = TICK;
    kputs("kernel: starting processes\n");
    proc_start();
    panic("proc_start returned");
    return 0;
}
