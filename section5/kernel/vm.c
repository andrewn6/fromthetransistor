#define MMAP_BASE 0x00500000
#define MMAP_PAGES 16 
#define POOL_PHYS 0x00050000
#define POOL_PAGES 48
#define MP_USED 0x100

int proc_mpage[48];
char pool_used[48];

int page_alloc() {
    int i;
    int k;
    int a;
    int *p;
    for (i = 0; i < POOL_PAGES; i++) {
        if (pool_used[i] == 0) {
            pool_used[i] = 1;
            a = POOL_PHYS + i * PAGE_SIZE;
            p = (int *)a;
            for (k = 0; k < 1024; k++)
                p[k] = 0;
            return a;
        }
    }
    return 0;
}

void page_free(int phys) {
    pool_used[(phys - POOL_PHYS) / PAGE_SIZE] = 0;
}

int pte_of(int i, int va) {
    int *pt;
    pt = (int *)proc_pt(i);
    return pt[(va >> 12) & 0xFFF];
}

void pte_set(int i, int va, int val) {
    int *pt;
    pt = (int *)proc_pt(i);
    pt[(va >> 12) & 0xFFF] = val;
}

int prot_flags(int prot) {
    if (prot & PROT_WRITE) 
        return PTE_PRESENT | PTE_USER | PTE_WRITE;
    return PTE_PRESENT | PTE_USER;
}

void proc_free_pages(int i) {
    int k;
    int va;
    int pte;
    for (k = 0; k < MMAP_PAGES; k++) {
        va = MMAP_BASE + k * PAGE_SIZE;
        pte = pte_of(i, va);
        if (pte & PTE_PRESENT) {
            page_free(pte & 0xFFFFF000);
            pte_set(i, va, 0);
        }
        proc_mpage[i * MMAP_PAGES + k] = 0;
    }
}

int mp_range(int addr, int len) {
    if ((addr & 4095) != 0 || len <= 0)
        return -1;
    if (addr < MMAP_BASE || addr + len > MMAP_BASE + MMAP_PAGES * PAGE_SIZE)
        return -1;
    return (addr - MMAP_BASE) / PAGE_SIZE;
}

int proc_mmap(int len, int prot) {
    int n;
    int k;
    int run;
    int start;
    if (len <= 0)
        return -1;
    n = (len + PAGE_SIZE - 1) / PAGE_SIZE;
    run = 0;
    for (k = 0; k < MMAP_PAGES; k++) {
        if (proc_mpage[cur * MMAP_PAGES + k] == 0)
            run++;
        else
            run = 0;
        if (run == n) {
            start = k - n + 1;
            for (k = start; k < start + n; k++)
                proc_mpage[cur * MMAP_PAGES + k] = MP_USED | prot;
            return MMAP_BASE + start * PAGE_SIZE;
        }
    }
    return -1;
}

int proc_munmap(int addr, int len) {
    int first;
    int k;
    int va;
    int pte;
    first = mp_range(addr, len);
    if (first < 0)
        return -1;
    for (k = first; k < first + (len + PAGE_SIZE - 1) / PAGE_SIZE; k++) {
        va = MMAP_BASE + k * PAGE_SIZE;
        pte = pte_of(cur, va);
        if (pte & PTE_PRESENT) {
            page_free(pte & 0xFFFFF000);
            pte_set(cur, va, 0);
        }
        proc_mpage[cur * MMAP_PAGES + k] = 0;
    }
    mmu_flush();
    return 0;
}

int proc_mprotect(int addr, int len, int prot) {
    int first;
    int k;
    int va;
    int pte;
    first = mp_range(addr, len);
    if (first < 0)
        return -1;
    for (k = first; k < first + (len + PAGE_SIZE - 1) / PAGE_SIZE; k++) {
        if (proc_mpage[cur * MMAP_PAGES + k] == 0)
            return -1;
        proc_mpage[cur * MMAP_PAGES + k] = MP_USED | prot;
        va = MMAP_BASE + k * PAGE_SIZE;
        pte = pte_of(cur, va);
        if (pte & PTE_PRESENT)
            pte_set(cur, va, (pte & 0xFFFFF000) | prot_flags(prot));
    }
    mmu_flush();
    return 0;
}

int proc_fault(int far) {
    int k;
    int e;
    int phys;
    if (far < MMAP_BASE || far >= MMAP_BASE + MMAP_PAGES * PAGE_SIZE)
        return 0;
    k = (far - MMAP_BASE) / PAGE_SIZE;
    e = proc_mpage[cur * MMAP_PAGES + k];
    if (e == 0)
        return 0;
    phys = page_alloc();
    if (phys == 0)
        return 0;
    pte_set(cur, MMAP_BASE + k * PAGE_SIZE, phys | prot_flags(e));
    mmu_flush();
    return 1;
}