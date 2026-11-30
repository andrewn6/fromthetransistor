#define NPROC 3 
#define P_FREE 0
#define P_RUN 1 
#define P_DEAD 2 
#define FRAME_WORDS 14

#define PT_BASE 0x00100000
#define STACK_PHYS 0x00080000
#define USER_SP 0x007F8000
#define STACK_PAGES 8

int proc_state[3];
int proc_frame[42];
int proc_sp[3];
int proc_lr[3];
int proc_psr[3];
int cur;

int proc_pt(int i) {
    return PT_BASE + i * 0x4000;
}

void map_range(int *pt, int base, int pages, int flags) {
    int i;
    for (i = 0; i < pages; i++)
        mmu_map(pt, base + i * PAGE_SIZE, base + i * PAGE_SIZE, flags);
}

void proc_map(int i) {
    int *pt;
    int j;
    pt = (int *)proc_pt(i);
    for (j = 0; j < PT_ENTRIES; j++)
        pt[j] = 0;
    map_range(pt, 0x00010000, 16, PTE_PRESENT | PTE_WRITE | PTE_USER);
    map_range(pt, 0x00100000, 16, PTE_PRESENT | PTE_WRITE);
    map_range(pt, 0x007F8000, 8, PTE_PRESENT | PTE_WRITE);
    for (j = 0; j < STACK_PAGES; j++)
        mmu_map(pt, 0x007F0000 + j * PAGE_SIZE,
                STACK_PHYS + i * 0x8000 + j * PAGE_SIZE,
                PTE_PRESENT | PTE_WRITE | PTE_USER);
}

int proc_new(int entry) {
    int i;
    int k;
    for (i = 0; i < NPROC; i++) {
        if (proc_state[i] == P_FREE) {
            proc_map(i);
            for (k = 0; k < FRAME_WORDS; k++)
                proc_frame[i * FRAME_WORDS + k] = 0;
            proc_frame[i * FRAME_WORDS + 13] = entry + 4;
            proc_sp[i] = USER_SP;
            proc_lr[i] = 0;
            proc_psr[i] = MODE_USR;
            proc_state[i] = P_RUN;
            return i;
        }
    }
    panic("proc_new: table full");
    return -1;
}

int proc_next() {
    int i;
    int n;
    for (i = 1; i <= NPROC; i++) {
        n = (cur + i) % NPROC;
        if (proc_state[n] == P_RUN)
            return n;
    }
    return -1;
}

void proc_start() {
    cur = 0;
    mmu_switch((int *)proc_pt(0));
    enter_mode(proc_frame[13] - 4, proc_sp[0], proc_psr[0]);
}

void schedule(int *frame) {
    int next;
    int k;
    if ((get_spsr() & PSR_MODE) != MODE_USR)
        return;
    next = proc_next();
    if (next == cur || next < 0)
        return;
    
    for (k = 0; k < FRAME_WORDS; k++)
        proc_frame[cur * FRAME_WORDS + k] = frame[k];
    proc_sp[cur] = get_user_sp();
    proc_lr[cur] = get_user_lr();
    proc_psr[cur] = get_spsr();

    cur = next;
    for (k = 0; k < FRAME_WORDS; k++)
        frame[k] = proc_frame[cur * FRAME_WORDS + k];
    set_user_sp(proc_sp[cur]);
    set_user_lr(proc_lr[cur]);
    set_spsr(proc_psr[cur]);
    mmu_switch((int *)proc_pt(cur));
}

void proc_exit() {
    proc_state[cur] = P_DEAD;
    if (proc_next() < 0) {
        kputs("all processes exited\n");
        uflush();
        halt();
    }
}