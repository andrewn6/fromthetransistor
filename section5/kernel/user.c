int write (int fd, char *buf, int len) {
    return syscall(SYS_WRITE, fd, (int)buf, len);
}

void exit(int code) {
    syscall(SYS_EXIT, code, 0, 0);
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

void user_main() {
    print("hello from user mode\n");
    if (write(7, "x", 1) != -1)
        print("FAIL bad fd accepted\n");
    exit(0);
}