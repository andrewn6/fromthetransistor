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

    // create a file and write 10 chunks of 64 bytes, chunk k all '0' + k.
    // 640 bytes, so the chain has to grow into a second cluster
    if (open("new.txt") != -1)
        bad = 1;
    fd = create("new.txt");
    for (n = 0; n < 10; n++) {
        for (i = 0; i < 64; i++)
            buf[i] = '0' + n;
        if (write(fd, buf, 64) != 64)
            bad = 1;
    }
    close(fd);

    // read it back through a fresh open
    fd = open("NEW.TXT");
    total = 0;
    n = read(fd, buf, 64);
    while (n == 64) {
        for (i = 0; i < 64; i++) {
            if (buf[i] != '0' + total / 64)
                bad = 1;
        }
        total = total + n;
        n = read(fd, buf, 64);
    }
    if (fd < 0 || n != 0 || total != 640)
        bad = 1;
    close(fd);

    // writing into an existing file overwrites from the start
    fd = open("hello.txt");
    if (write(fd, "j", 1) != 1)
        bad = 1;
    close(fd);
    fd = open("hello.txt");
    n = read(fd, buf, 64);
    if (n != 15 || buf[0] != 'j' || buf[1] != 'e')
        bad = 1;
    close(fd);

    if (bad == 0)
        print("FAT OK\n");
    else
        print("FAT FAIL\n");
    return bad;
}
