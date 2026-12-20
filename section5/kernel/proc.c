#define NPROC 3 
#define P_FREE 0
#define P_RUN 1 
#define P_DEAD 2 
#define FRAME_WORDS 14

#define PT_BASE 0x00100000
#define STACK_PHYS 0x00080000
#define USER_SP 0x007F8000
#define STACK_PAGES 8

#define P_WAIT 3 
#define USER_STACK 0x007F0000
#define STACK_SIZE 0x8000
#define USER_BASE 0x00400000
#define USER_ENTRY 0x00400054
#define CODE_PHYS 0x00110000
#define CODE_SIZE 0x10000
#define CODE_PAGES 16

#define LIB_BASE 0x00600000
#define LIB_PHYS 0x00140000
#define LIB_PAGES 4 
#define LIB_MAGIC 0x5542494C
#define LIB_MAGIC 0x314E5944

int lib_loaded;

int proc_size[3];
char exec_name[16];
#define ARG_SIZE 32 
#define USER_ARG 0x007F7FE0
char exec_arg[32];
int proc_state[3];
int proc_frame[42];
int proc_sp[3];
int proc_lr[3];
int proc_psr[3];
int cur;

int proc_parent[3];
int proc_code[3];

int proc_code_phys(int i) {
    return CODE_PHYS + i * CODE_SIZE;
}
int proc_stack(int i) {
    return STACK_PHYS + i * STACK_SIZE;
}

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
    map_range(pt, 0x00010000, KERNEL_PAGES, PTE_PRESENT | PTE_WRITE | PTE_USER);
    map_range(pt, 0x00100000, 16, PTE_PRESENT | PTE_WRITE);
    map_range(pt, 0x007F8000, 8, PTE_PRESENT | PTE_WRITE);
    map_range(pt, POOL_PHYS, POOL_PAGES, PTE_PRESENT | PTE_WRITE);
    map_range(pt, DISK_BASE, DISK_PAGES, PTE_PRESENT | PTE_WRITE);
    map_range(pt, STACK_PHYS, NPROC * STACK_PAGES, PTE_PRESENT | PTE_WRITE);


    // stack loop
    for (j = 0; j < STACK_PAGES; j++)
        mmu_map(pt, 0x007F0000 + j * PAGE_SIZE,
                STACK_PHYS + i * 0x8000 + j * PAGE_SIZE,
                PTE_PRESENT | PTE_WRITE | PTE_USER);

    // all program images at their physical addresses, kernel only
    map_range(pt, CODE_PHYS, NPROC * CODE_PAGES, PTE_PRESENT | PTE_WRITE);
    // this process's own program at USER_BASE
    for (j = 0; j < CODE_PAGES; j++)
            mmu_map(pt, USER_BASE + j * PAGE_SIZE,
                    proc_code_phys(i) + j * PAGE_SIZE,
                    PTE_PRESENT | PTE_WRITE | PTE_USER);
    
    map_range(pt, LIB_PHYS, LIB_PAGES, PTE_PRESENT | PTE_WRITE);
    for (j = 0; j < LIB_PAGES; j++)
        mmu_map(pt, LIB_BASE + j * PAGE_SIZE, LIB_PHYS + j * PAGE_SIZE,
                PTE_PRESENT | PTE_USER);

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
            proc_parent[i] = -1;
            proc_size[i] = 0;
            fd_init(i);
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

void proc_save(int *frame) {
    int k;
    for (k = 0; k < FRAME_WORDS; k++)
        proc_frame[cur * FRAME_WORDS + k] = frame[k];
    proc_sp[cur] = get_user_sp();
    proc_lr[cur] = get_user_lr();
    proc_psr[cur] = get_spsr();
}

void proc_load(int next, int *frame) {
    int k;
    cur = next;
    for (k = 0; k < FRAME_WORDS; k++)
        frame[k] = proc_frame[cur * FRAME_WORDS + k];
    set_user_sp(proc_sp[cur]);
    set_user_lr(proc_lr[cur]);
    set_spsr(proc_psr[cur]);
    mmu_switch((int *)proc_pt(cur));
}

void schedule(int *frame) {
    int next;
    if ((get_spsr() & PSR_MODE) != MODE_USR)
        return;                 // only ever switch away from user code
    next = proc_next();
    if (next == cur || next < 0)
        return;
    proc_save(frame);
    proc_load(next, frame);
}

int user_ok(int addr, int len) {
    if (len < 0)
        return 0;
    if (addr >= 0x00010000 && addr < KERNEL_END)
        return len <= KERNEL_END - addr;
    if (addr >= USER_STACK && addr < USER_SP)
        return len <= USER_SP - addr;
    if (addr >= USER_BASE && addr < USER_BASE + CODE_SIZE)
        return len <= USER_BASE + CODE_SIZE - addr;
    return 0;
}


int proc_switch() {
    int *frame;
    frame = (int *)svc_frame();
    proc_load(proc_next_or_halt(), frame);
    return frame[0];
}

void proc_end(int code) {
    int i;
    int parent;

    for (i = 0; i < NPROC; i++) {
        if (proc_state[i] != P_FREE && proc_parent[i] == cur) {
            proc_parent[i] = -1;
            if (proc_state[i] == P_DEAD)
                proc_state[i] = P_FREE;
        }
    }
    proc_free_pages(cur);
    fd_close_all(cur);
    
    parent = proc_parent[cur];
    proc_code[cur] = code;
    if (parent < 0) {
        proc_state[cur] = P_FREE;
    } else {
        proc_state[cur] = P_DEAD;
        if (proc_state[parent] == P_WAIT)
            proc_state[parent] = P_RUN;
    }
}

int proc_exit(int code) {
    proc_end(code);
    return proc_switch();
}

void proc_kill(int *frame, int is_data) {
    proc_end(-1);
    proc_load(proc_next_or_halt(), frame);
    if (is_data)
        frame[13] = frame[13] + 4;
}

int proc_fork() {
    int child;
    int sp;
    int k;
    int *frame;
    int *src;
    int *dst;
    int va;
    int pte;
    int phys;
    int j;
    int a;

    sp = get_user_sp();
    if (sp < USER_STACK || sp > USER_SP || (sp & 3) != 0)
        return -1;

    child = 0;
    while (child < NPROC && proc_state[child] != P_FREE)
        child++;
    if (child == NPROC)
        return -1;

    proc_map(child);

    src = (int *)proc_stack(cur);
    dst = (int *)proc_stack(child);
    for (k = (sp - USER_STACK) / 4; k < STACK_SIZE / 4; k++)
        dst[k] = src[k];

    proc_size[child] = proc_size[cur];
    src = (int *)proc_code_phys(cur);
    dst = (int *)proc_code_phys(child);
    for (k = 0; k < (0x54 + proc_size[cur]) / 4; k++)
        dst[k] = src[k];

    for (k = 0; k < MMAP_PAGES; k++) {
        proc_mpage[child * MMAP_PAGES + k] = proc_mpage[cur * MMAP_PAGES + k];
        va = MMAP_BASE + k * PAGE_SIZE;
        pte = pte_of(cur, va);
        if (pte & PTE_PRESENT) {
            phys = page_alloc();
            if (phys == 0) {
                proc_free_pages(child);
                return -1;
            }
            a = pte & 0xFFFFF000;
            src = (int *)a;
            dst = (int *)phys;
            for (j = 0; j < 1024; j++)
                dst[j] = src[j];
            pte_set(child, va, phys | (pte & 0xFFF));
        }
    }
    frame = (int *)svc_frame();
    for (k = 0; k < FRAME_WORDS; k++)
        proc_frame[child * FRAME_WORDS + k] = frame[k];

    proc_frame[child * FRAME_WORDS] = 0;
    proc_sp[child] = sp;
    proc_lr[child] = get_user_lr();
    proc_psr[child] = get_spsr();
    proc_parent[child] = cur;
    fd_fork(child);
    proc_state[child] = P_RUN;
    return child + 1;
}

int proc_next_or_halt() {
    int next;
    next = proc_next();
    if (next < 0) {
        kputs("all processes exited\n");
        uflush();
        halt();
    }
    return next;
}

int proc_wait(int status) {
    int i;
    int found;
    int *p;
    int *frame;

    if (!user_ok(status, 4) || (status & 3) != 0)
        return -1;

    found = 0;
    for (i = 0; i < NPROC; i++) {
        if (proc_state[i] != P_FREE && proc_parent[i] == cur) {
            found = 1;
            if (proc_state[i] == P_DEAD) {
                p = (int *)status;
                *p = proc_code[i];
                proc_state[i] = P_FREE;
                return i + 1;
            }
        }
    }

    if (found == 0)
        return -1;

    frame = (int *)svc_frame();
    frame[13] = frame[13] - 4;
    proc_save(frame);
    proc_state[cur] = P_WAIT;
    return proc_switch();
}

int copy_name(int addr) {
    int k;
    char *s;
    for (k = 0; k < 16; k++) {
        if (!user_ok(addr + k, 1))
            return 0;
        s = (char *)(addr + k);
        exec_name[k] = *s;
        if (exec_name[k] == 0)
            return 1;
    }
    return 0;
}

int name_eq(char *name) {
    int k;
    for (k = 0; k < 16; k++) {
        if (name[k] != exec_name[k])
            return 0;
        if (name[k] == 0)
            return 1;
    }
    return 1;
}

int copy_arg(int addr) {
  int k;
  char *s;
  exec_arg[0] = 0;
  if (addr == 0)
    return 1;
  for (k = 0; k < ARG_SIZE; k++) {
      if (!user_ok(addr + k, 1))
          return 0;
      s = (char *)(addr + k);
      exec_arg[k] = *s;
      if (exec_arg[k] == 0)
          return 1;
  }
  return 0;
}

// image offset from the table, size in bytes
int prog_find() {
    int *t;
    int i;
    int entry;
    t = (int *)prog_table();
    for (i = 0; i < t[0]; i++) {
        entry = prog_table() + 4 + i * 24;
        if (name_eq((char *)entry))
            return entry;
    }
    return 0;
}

int name16_eq(char *a, char *b) {
    int k;
    for (k = 0; k < 16; k++) {
        if (a[k] != b[k])
            return 0;
        if (a[k] == 0)
            return 1;
    }
    return 1;
}
int lib_load() {
    int f;
    int k;
    int *h;
    char *name;
    if (lib_loaded)
        return 1;
    name = "libu";
    for (k = 0; k < 5; k++)
        exec_name[k] = name[k];
    f = fat_prog();
    if (f < 0)
        return 0;
    if (file_size[f] > LIB_PAGES * PAGE_SIZE - 0x54) {
        file_put(f);
        return 0;
    }
    fat_read(f, (char *)(LIB_PHYS + 0x54), file_size[f]);
    file_put(f);
    h = (int *)(LIB_PHYS + 0x54);
    if (h[1] != LIB_MAGIC)
        return 0;
    lib_loaded = 1;
    return 1;
}

// find addy that libu exporsts name at
int lib_find(char *name) {
    int *h;
    int *w;
    char *e;
    int i;
    h = (int *)(LIB_PHYS + 0x54);
    for (i = 0; i < h[2]; i++) {
        e = (char *)(h[3] - LIB_BASE + LIB_PHYS + i *20);
        if (name16_eq(e, name)) {
            w = (int *)(e + 16);
            return w[0];
        }
    }
    return 0;
}

int proc_link(int i) {
    int code;
    int *h;
    int *w;
    int *stub;
    char *e;
    int addr;
    int k;
    code = proc_code_phys(i);
    h = (int *)(code + 0x54);
    if (h[1] != DYN_MAGIC)
        return 0;
    if (!lib_load()) {
        kputs("exec: no libu\n");
        return -1;
    }
    if (h[2] < 0|| h[2] > 64)
        return -1;
    for (k = 0; k < h[2]; k++) {
        e = (char *)(h[3] - USER_BASE + code + k * 20);
        addr = lib_find(e);
        if (addr == 0) {
            kprintf("exec: libu has no %s\n", e);
            return -1;
        }
        w = (int *)(e + 16);
        stub = (int *)(w[0] - USER_BASE + code);
        stub[1] = addr;
    }
    return 0;
}

int proc_exec(int name, int arg) {
    int entry;
    int f;
    int *e;
    int size;
    int k;
    int a;
    int *src;
    int *dst;
    int *frame;
    char *d;
    
    if (!copy_name(name))
      return -1;
    if (!copy_arg(arg))
      return -1;
    f =  -1;
    entry = prog_find();
    if (entry) {
      e = (int *)entry;
      size = e[5];
    } else {
      f = fat_prog();
      if (f < 0)
          return -1;
      size = file_size[f];
    }
    if (size == 0 || 0x54 + size > CODE_SIZE) {
      if (f >= 0) 
          file_put(f);
      return -1;
    }

    if (entry) {
      a = prog_table() + e[4];
      src = (int *)a;
      a = proc_code_phys(cur) + 0x54;
      dst = (int *)a;
      for (k = 0; k < size / 4; k++)
        dst[k] = src[k];
    } else {
      a = proc_code_phys(cur) + 0x54;
      fat_read(f, (char *)a, size);
      file_put(f);
    }
    proc_size[cur] = (size + 3) / 4 * 4;

    if (proc_link(cur) < 0)
        return sys_exit(127);
    
    frame = (int *)svc_frame();
    for (k = 0; k < FRAME_WORDS; k++)
        frame[k] = 0;
    frame[13] = USER_ENTRY + 4;

    // the arg sits at the top of the new stack
    d = (char *)USER_ARG;
    for (k = 0; k < ARG_SIZE; k++)
        d[k] = exec_arg[k];
    set_user_sp(USER_ARG);
    set_user_lr(0);
    set_spsr(MODE_USR);
    return USER_ARG; 
}
