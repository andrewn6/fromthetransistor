int write(int fd, char *buf, int len) {
    return syscall(SYS_WRITE, fd, (int)buf, len);
}

void exit(int code) {
    syscall(SYS_EXIT, code, 0, 0);
    while (1) { }
}

int fork() {
    return syscall(SYS_FORK, 0, 0, 0);
}

int wait(int *status) {
    return syscall(SYS_WAIT, (int)status, 0, 0);
}

int exec(char *name) {
    return syscall(SYS_EXECVE, (int)name, 0, 0);
}

int ustrlen(char *s) {
    int n;
    n = 0;
    while (s[n])
        n++;
    return n;
}

void print(char *s) {
    write(STDOUT, s, ustrlen(s));
}