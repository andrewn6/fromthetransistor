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

int list(int i, char *name) {
  return syscall(SYS_LIST, i, (int)name, 0);
}

int unlink(char *name) {
  return syscall(SYS_UNLINK, (int)name, 0, 0);
}

int bind(int port) {
    return syscall(SYS_BIND, port, 0, 0);
}

int send(int fd, char *buf, int len) {
    return syscall(SYS_SEND, fd, (int)buf, len);
}

int recv(int fd, char *buf, int len) {
    return syscall(SYS_RECV, fd, (int)buf, len);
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

void printn(int n) {
    char b[12];
    int i;
    i = 11;
    b[i] = 0;
    if (n == 0) {
        i--;
        b[i] = '0';
    }
    while (n > 0) {
        i--;
        b[i] = '0' + n % 10;
        n = n / 10;
    }
    print(b + i);
}

int listen(int port) {
    return syscall(SYS_LISTEN, port, 0, 0);
}

int accept(int fd) {
    return syscall(SYS_ACCEPT, fd, 0, 0);
}

int dup(int fd) {
    return syscall(SYS_DUP, fd, 0, 0);
}

int ipaddr(int a, int b, int c, int d) {
    return (a << 24) | (b << 16) | (c << 8) | d;
}

int connect(int ip, int port) {
    int fd;
    fd = syscall(SYS_CONNECT, ip, port, 0);
    if (fd < 0)
        return -1;
    if (accept(fd) < 0) {
        close(fd);
        return -1;
    }
    return fd;
}