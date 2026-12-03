int sys_write(int fd, char *buf, int len) {
    int i;
    if (fd != STDOUT && fd != STDERR)
        return -1;
    if (!user_ok((int)buf, len))
        return -1;
    for (i = 0; i < len; i++)
        uputc(buf[i]);
    return len;
}

int sys_exit(int code) {
    kprintf("pid %d exit %d\n", cur + 1, code);
    return proc_exit(code);
}

int on_syscall(int n, int a, int b, int c) {
    if (n == SYS_WRITE)
        return sys_write(a, (char *)b, c);
    if (n == SYS_EXIT)
        return sys_exit(a);
    if (n == SYS_FORK)
        return proc_fork();
    if (n == SYS_EXECVE)
        return proc_exec(a);
    if (n == SYS_WAIT)
        return proc_wait(a);
    if (n == SYS_MMAP)
        return proc_mmap(a, b);
    if (n == SYS_MUNMAP)
        return proc_munmap(a, b);
    if (n == SYS_MPROTECT)
        return proc_mprotect(a, b, c);
    kprintf("unknown syscall %d\n", n);
    return -1;
}