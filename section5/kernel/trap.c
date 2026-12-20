int ticks;

void on_fault(int is_data, int *frame) {
    int *far = (int *)MMU_FAR;
    int *fsr = (int *)MMU_FSR;
    int pc;

    // a user fault: map in a reserved mmap page and retry, or kill the process
    if ((get_spsr() & PSR_MODE) == MODE_USR) {
        if (is_data && *fsr == FSR_NOT_PRESENT && proc_fault(*far))
            return;
        kprintf("pid %d fault: addr %x fsr %d\n", cur + 1, *far, *fsr);
        proc_kill(frame, is_data);
        return;
    }

    if (is_data) {
        pc = frame[13] - 8;
        kputs("data abort");
    } else {
        pc = frame[13] - 4;
        kputs("prefetch abort");
    }
    if ((get_spsr() & PSR_MODE) == MODE_USR)
        kputs(" in user");
    else 
        kputs(" in kernel");
    kprintf(": pc %x addr %x fsr %d\n", pc, *far, *fsr);
    panic("unhandled fault");
}

void on_tick(int *frame) {
    int *status = (int *)TIMER_STATUS;
    *status = 1;
    ticks = ticks + 1;
    net_poll();
    tcp_timer();
    schedule(frame);
}

