// mmaptest.c - demand paging, fork copies, mprotect and munmap
#include "../kernel/syscall.h"
#include "ulib.h"

int main() {
    int a;
    int *p;
    int pid;
    int status;
    int bad;

    bad = 0;
    a = mmap(8192, PROT_READ | PROT_WRITE);
    if (a == -1)
        return 1;
    p = (int *)a;

    // two pages, each faults in on its first touch
    p[0] = 5;
    p[1024] = 6;
    if (p[0] != 5 || p[1024] != 6)
        bad = 1;
    // fresh pages come zeroed
    if (p[1] != 0)
        bad = 1;

    // the child gets its own copy: its write doesn't reach us
    pid = fork();
    if (pid == 0) {
        p[0] = 9;
        exit(p[0]);
    }
    if (wait(&status) != pid || status != 9 || p[0] != 5)
        bad = 1;

    // read-only: reading works, a write kills the writer
    mprotect(a, 4096, PROT_READ);
    if (p[0] != 5)
        bad = 1;
    pid = fork();
    if (pid == 0) {
        p[0] = 7;
        exit(0);
    }
    if (wait(&status) != pid || status != -1)
        bad = 1;

    // unmapped: touching it kills too
    munmap(a, 8192);
    pid = fork();
    if (pid == 0) {
        status = p[0];
        exit(0);
    }
    if (wait(&status) != pid || status != -1)
        bad = 1;

    if (bad == 0)
        print("MMAP OK\n");
    else
        print("MMAP FAIL\n");
    return bad;
}
