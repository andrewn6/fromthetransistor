// sdtest.c - the sd controller against the sim's card. needs --uart and --sd.
#include "../trap.h"
#include "../../section4/check.h"

#define SD_DATA 0x40008000
#define SD_STAT 0x40008004
#define SD_BLOCK 0x40008008
#define SD_CMD 0x4000800C
#define SD_READY 4
#define SD_AVAIL 2
#define SD_NEXT 1

char buf[512];

void sd_wait_ready() {
    int *stat = (int *)SD_STAT;
    while ((*stat & SD_READY) == 0) { }
}

void sd_read(int block) {
    int *stat = (int *)SD_STAT;
    int *data = (int *)SD_DATA;
    int *blk = (int *)SD_BLOCK;
    int *cmd = (int *)SD_CMD;
    int i;
    sd_wait_ready();
    *blk = block;
    *cmd = 1;
    for (i = 0; i < 512; i++) {
        while ((*stat & SD_AVAIL) == 0) { }
        buf[i] = *data;
    }
}

void sd_write(int block) {
    int *stat = (int *)SD_STAT;
    int *data = (int *)SD_DATA;
    int *blk = (int *)SD_BLOCK;
    int *cmd = (int *)SD_CMD;
    int i;
    sd_wait_ready();
    *blk = block;
    *cmd = 2;
    for (i = 0; i < 512; i++) {
        while ((*stat & SD_NEXT) == 0) { }
        *data = buf[i];
    }
    sd_wait_ready();
}

int main() {
    int i;
    int ok;
    int *state = (int *)SD_CMD;

    fails = 0;
    sd_wait_ready();
    check("init: card ready", *state, 8);

    // block 0 is mkfat's boot sector
    sd_read(0);
    check("read: boot signature", buf[510] == 0x55 && buf[511] == 0xAA, 1);
    check("read: 512 byte sectors", buf[11] | (buf[12] << 8), 512);

    // write a pattern to a free block, read it back
    for (i = 0; i < 512; i++)
        buf[i] = i * 7;
    sd_write(300);
    for (i = 0; i < 512; i++)
        buf[i] = 0;
    sd_read(300);
    ok = 1;
    for (i = 0; i < 512; i++) {
        if (buf[i] != ((i * 7) & 0xFF))
            ok = 0;
    }
    check("write then read back", ok, 1);

    // the data starts at sector 9: hello.txt
    sd_read(9);
    check("read: hello.txt data", buf[0] == 'h' && buf[4] == 'o', 1);

    if (fails == 0)
        uputs("SD OK\n");
    else
        uputs("SD FAIL\n");
    uflush();
    halt();
    return 0;
}
