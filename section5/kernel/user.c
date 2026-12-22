int write (int fd, char *buf, int len) {
    return syscall(SYS_WRITE, fd, (int)buf, len);
}

int fork() {
    return syscall(SYS_FORK, 0, 0, 0);
}

int exec(char *name) {
    return syscall(SYS_EXECVE, (int)name, 0, 0);
}

int execv(char *name, char *arg) {
    return syscall(SYS_EXECVE, (int)name, (int)arg, 0);
}

int wait(int *status) {
    return syscall(SYS_WAIT, (int) status, 0, 0);
}

void print_digit(int n) {
    char *digits;
    digits = "0123456789";
    write(STDOUT, digits + n, 1);
}

void child_main(int n) {
    int i;
    for (i = 0; i < 5; i++) {
        print_digit(n);
        spin(3000);
    }
    exit(n + 4);
}
void exit(int code) {
    syscall(SYS_EXIT, code, 0, 0);
    print("FAIL exit returned\n");   
    while (1) { }
}

void spin(int n) {
    int i;
    for (i = 0; i < n; i++) { }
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


int spawn(char *name, char *arg) {
  int pid;
  int status;
  pid = fork();
  if (pid == 0) {
    execv(name, arg);
    exit(99);
  }
  if (wait(&status) != pid)
      return -1;
  return status;
}

void user_main() {
    int i;
    int pid;
    int status;
    int bad;

    bad = 0;
    pid = fork();
    if (pid == 0) {
        exec("consoletest");
        exit(99);
    }
    if (wait(&status) != pid || status != 0)
        bad = 1;

    for (i = 1; i <= 2; i++) {
        pid = fork();
        if (pid == 0)
            child_main(i);
    }

    if (fork() != -1)
        bad = 1;

    for (i = 0; i < 2; i++) {
        status = 0;
        pid = wait(&status);
        print("reaped pid ");
        print_digit(pid);
        print(" code ");
        print_digit(status);
        print("\n");
        if (status != pid + 3)
            bad = 1;
    }
    if (wait(&status) != -1)
        bad = 1;

    pid = fork();
    if (pid == 0)
        exit(7);
    if (wait(&status) != pid || status != 7)
        bad = 1;

    pid = fork();
    if (pid == 0) {
        exec("hello");
        exit(99);
    }
    if (wait(&status) != pid || status != 42)
        bad = 1;

    pid = fork();
    if (pid == 0) {
        exec("mmaptest");
        exit(99);
    }
    if (wait(&status) != pid || status != 0)
        bad = 1;

    pid = fork();
    if (pid == 0) {
        exec("fattest");
        exit(99);
    }
    if (wait(&status) != pid || status != 0)
        bad = 1;
    pid = fork();
    if (pid == 0) {
        execv("echo", "hello sh");
        exit(99);
    }
    if (wait(&status) != pid || status != 8)
        bad = 1;
    pid = fork();
    if (pid == 0) {
        execv("cat", "hello.txt");
        exit(99);
    }
    if (wait(&status) != pid || status != 0)
        bad = 1;
    pid = fork();
    if (pid == 0) {
        execv("cat", "nope.txt");
        exit(99);
    }
    if (wait(&status) != pid || status != 1)
        bad = 1;
    // hello.txt, big.txt and fattest's new.txt
    pid = fork();
    if (pid == 0) {
        execv("ls", "");
        exit(99);
    }
    if (wait(&status) != pid || status != 15)
        bad = 1;
    // rm: gone from ls, and a second rm fails
    if (spawn("rm", "new.txt") != 0)
        bad = 1;
    if (spawn("rm", "new.txt") != 1)
        bad = 1;
    if (spawn("ls", "") != 14)
        bad = 1;
    if (spawn("sh", "") != 0)
        bad = 1;
    if (exec("nope") != -1)
        bad = 1;
    if (write(STDOUT, (char *)0x00100000, 1) != -1)
        bad = 1;

    if (bad == 0)
        print("FORK OK\n");
    else 
        print("FORK FAIL\n");
    execv("sh", "");
    print("init: no sh \n");
    exit(1);
}
