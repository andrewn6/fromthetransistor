#include "../kernel/syscall.h"
#include "ulib.h"

char buf[64];

int main(char *arg) {
  int fd;
  int n;
  fd = open(arg);
  if (fd < 0) {
    print("cat: no such file \n");
    return 1;
  }
  n = read(fd, buf, 64);
  while (n > 0) {
    write(STDOUT, buf, n);
    n = read(fd, buf, 64);
  }
  close(fd);
  return 0;
}
