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

void sd_wait() {
  int *stat = (int *)SD_STAT;
  while ((*stat & SD_READY) == 0) { }
}

void sd_read(int block, char *buf) {
  int *stat = (int *)SD_STAT;
  int *data = (int *)SD_DATA;
  int *blk = (int *)SD_BLOCK;
  int *cmd = (int *)SD_CMD;
  int i;
  sd_wait();
  *blk = block;
  *cmd = 1;
  for (i = 0; i < 512; i++) {
    while ((*stat & SD_AVAIL) == 0) { }
    buf[i] = *data;
  }
}

void sd_write(int block, char *buf) {
  int *stat = (int *)SD_STAT;
  int *data = (int *)SD_DATA;
  int *blk = (int *)SD_BLOCK;
  int *cmd = (int *)SD_CMD;
  int i;
  sd_wait();
  *blk = block;
  *cmd = 2;
  for (i = 0; i < 512; i++) {
    while ((*stat & SD_NEXT) == 0) { }
    *data = buf[i];
  }
  sd_wait();
}
