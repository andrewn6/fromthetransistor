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
    kprintf("unknown syscall %d\n", n);
    return -1;
}