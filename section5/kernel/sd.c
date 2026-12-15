#define SD_DATA 0x40008000
#define SD_STAT 0x40008004 
#define SD_BLOCK 0x40008008
#define SD_CMD 0x4000800C

#define SD_READY 4 
#define SD_AVAIL 2 
#define SD_NEXT 1

#define SD_IDLE 8
#define SD_ERROR 31

int sd_ok;

int sd_init() {
  int *state = (int *)SD_CMD;
  while (*state != SD_IDLE && *state != SD_ERROR) { }
  sd_ok = (*state == SD_IDLE);
  if (sd_ok)
      kputs("sd: card ready\n");
  else 
    kputs("sd: no card\n");
  return sd_ok;
}

// wait for a status bit. the controller gives up on a stuck card, so we can too
void sd_wait(int bit) {
  int *stat = (int *)SD_STAT;
  int *state = (int *)SD_CMD;
  while ((*stat & bit) == 0) {
    if (*state == SD_ERROR)
        panic("sd: card error");
  }
}

void sd_read(int block, char *buf) {
  int *data = (int *)SD_DATA;
  int *blk = (int *)SD_BLOCK;
  int *cmd = (int *)SD_CMD;
  int i;
  sd_wait(SD_READY);
  *blk = block;
  *cmd = 1;
  for (i = 0; i < 512; i++) {
    sd_wait(SD_AVAIL);
    buf[i] = *data;
  }
}

void sd_write(int block, char *buf) {
  int *data = (int *)SD_DATA;
  int *blk = (int *)SD_BLOCK;
  int *cmd = (int *)SD_CMD;
  int i;
  sd_wait(SD_READY);
  *blk = block;
  *cmd = 2;
  for (i = 0; i < 512; i++) {
    sd_wait(SD_NEXT);
    *data = buf[i];
  }
  sd_wait(SD_READY);
}
