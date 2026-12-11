int write(int fd, char *buf, int len) {
    return syscall(SYS_WRITE, fd, (int)buf, len);
}

int read(int fd, char *buf, int len) {
    return syscall(SYS_READ, fd, (int)buf, len);
}

int open(char *name) {
    return syscall(SYS_OPEN, (int)name, 0, 0);
}

int close(int fd) {
    return syscall(SYS_CLOSE, fd, 0, 0);
}

int create(char *name) {
    return syscall(SYS_OPEN, (int)name, O_CREATE, 0);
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

int execv(char *name, char *arg) {
  return syscall(SYS_EXECVE, (int)name, (int)arg, 0);
}

int mmap(int len, int prot) {
    return syscall(SYS_MMAP, len, prot, 0);
}

int munmap(int addr, int len) {
    return syscall(SYS_MUNMAP, addr, len, 0);
}

int mprotect(int addr, int len, int prot) {
    return syscall(SYS_MPROTECT, addr, len, prot);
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

