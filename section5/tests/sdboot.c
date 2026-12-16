// sdboot.c - board smoke test: read block 0 off a real card, print its last two bytes.
// a formatted card ends block 0 with 55 AA. only reads, so it's safe on a real card
#include "../../section4/uart.h"

#define SD_DATA 0x40008000
#define SD_STAT 0x40008004
#define SD_BLOCK 0x40008008
#define SD_CMD 0x4000800C
#define SD_READY 4
#define SD_AVAIL 2
#define SD_ERROR 31

char buf[512];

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

void puthex(int b) {
    char *digits = "0123456789ABCDEF";
    uputc(digits[(b >> 4) & 15]);
    uputc(digits[b & 15]);
}

int main() {
    int *data = (int *)SD_DATA;
    int *blk = (int *)SD_BLOCK;
    int *cmd = (int *)SD_CMD;
    int i;

    if (!sd_wait(SD_READY)) {
        uputs("no card\n");
    } else {
        *blk = 0;
        *cmd = 1;
        for (i = 0; i < 512; i++) {
            if (!sd_wait(SD_AVAIL))
                break;
            buf[i] = *data;
        }
        if (i < 512) {
            uputs("read gave up\n");
        } else {
            puthex(buf[510]);
            uputc(' ');
            puthex(buf[511]);
            uputc('\n');
        }
    }
    uflush();
    halt();
    return 0;
}
