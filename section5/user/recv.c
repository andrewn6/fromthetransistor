#include "../kernel/syscall.h"
#include "ulib.h"

#define CHUNK 64 

char buf[512];
char hdr[8];
int raw;

int ask(char *ctl, char *dst, int len) {
  int n;
  int got;
  write(raw, ctl, 1);
  got = 0;
  while (got < len) {
    n = read(raw, dst + got, len - got);
    if (n < 0)
      return -1;
    got = got + n;
  }
  return got;
}

int le32(char *p) {
  return p[0] | (p[1] << 8) | (p[2] << 16) | (p[3] << 24);
}

int fail(int fd, char *name, char *msg) {
  close(fd);
  unlink(name);
  print(msg);
  return 1;
}

int main(char *arg) {
  char ctl[2];
  int fd;
  int size;
  int want;
  int sum;
  int total;
  int n;
  int k;
  int i;

  if (arg[0] == 0) {
    print("usage: recv name\n");
    return 1;
  }

  raw = open("raw");
  if (raw < 0)
      return 1;

  ctl[0] = 5;
  if (ask(ctl, hdr, 8) < 0)
    return 1;
  size = le32(hdr);
  want = le32(hdr + 4);
  if (size <= 0) {
    print("recv: nothing to receive\n");
    return 1;
  }

  unlink(arg);
  fd = create(arg);
  if (fd < 0) {
    print("recv: can't create file\n");
    return 1;
  }

  ctl[0] = 6;
  sum = 0;
  total = 0;
  while(total < size) {
    n = 0;
    while (n < 512 && total + n < size) {
      k = size - total - n;
      if (k > CHUNK)
        k = CHUNK;
      if (ask(ctl, buf + n, k) < 0)
        return fail(fd, arg, "recv: FAIL read\n");
      n = n + k;
    }
    for (i = 0; i < n; i++)
      sum = sum + buf[i];
    if (write(fd, buf, n) != n)
      return fail(fd, arg, "recv: FAIL disk full\n");
    total = total + n;
  }
  if (sum != want)
    return fail(fd, arg, "recv: FAIL bad sum\n");

  close(fd);
  print("recv: ");
  printn(total);
  print(" bytes\n");
  return 0;
}
