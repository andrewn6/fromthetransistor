int write (int fd, char *buf, int len) {
    return syscall(SYS_WRITE, fd, (int)buf, len);
}

void exit(int code) {
    syscall(SYS_EXIT, code, 0, 0);
    while(1) { }
}

void spin(int n) {
    int i;
    for (i = 0; i < n; i++) { }
}

void user_b() {
    int i;
    for (i = 0; i < 12; i++) {
        write(STDOUT, "b", 1);
        spin(3000);
    }
    exit(0);
}

void user_a() {
    int i;
    for (i = 0; i < 12; i++) {
        write(STDOUT, "a", 1);
        spin(3000);
    }
    exit(0);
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