// consoletest.c - open the console, read a line, echo it, close
#include "../kernel/syscall.h"
#include "ulib.h"

int main() {
    char buf[32];
    int fd;
    int n;
    int bad;

    bad = 0;
    fd = open("console");
    if (fd != 3)
        bad = 1;

    // the harness sends "hello\n"
    n = read(fd, buf, 32);
    print("got: ");
    write(STDOUT, buf, n);
    if (n != 6 || buf[0] != 'h' || buf[5] != '\n')
        bad = 1;

    // closed fds fail, the slot comes back on the next open
    if (close(fd) != 0)
        bad = 1;
    if (read(fd, buf, 1) != -1 || write(fd, buf, 1) != -1 || close(fd) != -1)
        bad = 1;
    if (open("console") != 3)
        bad = 1;
    if (open("nope") != -1)
        bad = 1;
    if (read(STDIN, (char *)0x00100000, 1) != -1)
        bad = 1;

    if (bad == 0)
        print("CONSOLE OK\n");
    else
        print("CONSOLE FAIL\n");
    return bad;
}
