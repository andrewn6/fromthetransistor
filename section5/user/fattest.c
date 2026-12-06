// fattest.c - open files on the fat disk and read them back
#include "../kernel/syscall.h"
#include "ulib.h"

int main() {
    char buf[64];
    int fd;
    int n;
    int i;
    int total;
    int want;
    int bad;

    bad = 0;

    // hello.txt is "hello from fat\n"
    fd = open("hello.txt");
    n = read(fd, buf, 64);
    print("hello.txt: ");
    write(STDOUT, buf, n);
    if (fd != 3 || n != 15 || buf[0] != 'h' || buf[14] != '\n')
        bad = 1;
    if (read(fd, buf, 64) != 0)
        bad = 1;            // eof
    if (write(fd, buf, 1) != -1)
        bad = 1;            // read-only for now
    close(fd);

    // big.txt is 1300 bytes over 3 clusters, byte i is 'a' + i % 26
    fd = open("BIG.TXT");
    total = 0;
    want = 'a';
    n = read(fd, buf, 64);
    while (n > 0) {
        for (i = 0; i < n; i++) {
            if (buf[i] != want)
                bad = 1;
            want++;
            if (want > 'z')
                want = 'a';
        }
        total = total + n;
        n = read(fd, buf, 64);
    }
    if (fd < 0 || total != 1300)
        bad = 1;
    close(fd);

    if (open("missing.txt") != -1)
        bad = 1;

    if (bad == 0)
        print("FAT OK\n");
    else
        print("FAT FAIL\n");
    return bad;
}
