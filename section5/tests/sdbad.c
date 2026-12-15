// sdbad.c - a stuck card has to end in the error state, not a hang.
// scripts/ftt sdbad runs it with the sim's card stuck in init, read and write.
#include "../../section4/uart.h"

#define SD_DATA 0x40008000
#define SD_STAT 0x40008004
#define SD_BLOCK 0x40008008
#define SD_CMD 0x4000800C
#define SD_READY 4
#define SD_AVAIL 2
#define SD_NEXT 1
#define SD_ERROR 31

// wait for a status bit, 0 if the controller gave up
int sd_wait(int bit) {
    int *stat = (int *)SD_STAT;
    int *state = (int *)SD_CMD;
    while ((*stat & bit) == 0) {
        if (*state == SD_ERROR)
            return 0;
    }
    return 1;
}

char *run() {
    int *data = (int *)SD_DATA;
    int *blk = (int *)SD_BLOCK;
    int *cmd = (int *)SD_CMD;
    int i;
    int b;

    if (!sd_wait(SD_READY))
        return "init gave up\n";

    *blk = 0;
    *cmd = 1;
    for (i = 0; i < 512; i++) {
        if (!sd_wait(SD_AVAIL))
            return "read gave up\n";
        b = *data;
    }
    sd_wait(SD_READY);

    *blk = 300;
    *cmd = 2;
    for (i = 0; i < 512; i++) {
        sd_wait(SD_NEXT);
        *data = i;
    }
    if (!sd_wait(SD_READY))
        return "write gave up\n";
    return "never got stuck\n";
}

int main() {
    uputs(run());
    uflush();
    halt();
    return 0;
}
