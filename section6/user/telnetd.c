#include "../../section5/kernel/syscall.h"

int main(char *arg) {
    int fd;

    fd = listen(23);
    if (fd < 0) {
        print("telnetd: can't listen on 23\n");
        return 1;
    }
    print("telnetd: listening on 23\n");
    if (accept(fd) < 0) {
        print("telnetd: accept failed\n");
        return 1;
    }
    // close then duplicate, takes lowest free fd
    close(STDIN);
    dup(fd);
    close(STDOUT);
    dup(fd);
    closeS(STDERR);
    dup(fd);
    close(fd);
    execv("sh", "");
    return 1;
}