// conntest.c - the other direction: connect to the peer's echo server on
// 10.0.0.1 port 7, send a line, read it back, close. run with --net tel
#include "../../section5/kernel/syscall.h"

char buf[64];

int streqn(char *a, char *b, int n) {
  int i;
  for (i = 0; i < n; i++)
    if (a[i] != b[i])
      return 0;
  return 1;
}

int main(char *arg) {
  int fd;
  int n;
  int got;
  char *msg;

  msg = "hello peer";
  fd = connect(ipaddr(10, 0, 0, 1), 7);
  if (fd < 0) {
    print("conntest: FAIL connect\n");
    return 1;
  }
  if (write(fd, msg, 10) != 10) {
    print("conntest: FAIL write\n");
    return 1;
  }
  got = 0;
  while (got < 10) {
    n = read(fd, buf + got, 63 - got);
    if (n <= 0) {
      print("conntest: FAIL read\n");
      return 1;
    }
    got = got + n;
  }
  buf[got] = 0;
  print("conntest: echo ");
  print(buf);
  print("\n");
  close(fd);
  if (got != 10 || !streqn(buf, msg, 10)) {
    print("conntest: FAIL echo\n");
    return 1;
  }
  print("CONNECT OK\n");
  return 0;
}
