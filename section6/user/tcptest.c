// tcptest.c - tcp echo on port 7: take one connection, send back whatever
// arrives until the peer closes, then close our side. run with --net tcp
#include "../../section5/kernel/syscall.h"
#include "../../section5/user/ulib.h"

char buf[128];

int main(char *arg) {
  int fd;
  int n;
  int total;

  fd = listen(7);
  if (fd < 0) {
    print("tcptest: FAIL listen\n");
    return 1;
  }
  if (listen(8) >= 0) {
    print("tcptest: FAIL second listen\n");
    return 1;
  }
  if (accept(fd) < 0) {
    print("tcptest: FAIL accept\n");
    return 1;
  }
  total = 0;
  while (1) {
    n = recv(fd, buf, 127);
    if (n < 0) {
      print("tcptest: FAIL recv\n");
      return 1;
    }
    if (n == 0)
      break;
    buf[n] = 0;
    print("tcptest: got ");
    print(buf);
    print("\n");
    if (send(fd, buf, n) != n) {
      print("tcptest: FAIL send\n");
      return 1;
    }
    total = total + n;
  }
  close(fd);
  print("tcptest: peer closed after ");
  printn(total);
  print(" bytes\n");
  print("TCP OK\n");
  return 0;
}
