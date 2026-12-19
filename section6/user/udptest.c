// udptest.c - udp echo on port 7: wait for one datagram, send it back.
// run with --net udp, the peer sends "hello udp" and checks the echo
#include "../../section5/kernel/syscall.h"
#include "../../section5/user/ulib.h"

char buf[64];

int main(char *arg) {
  int fd;
  int n;

  fd = bind(7);
  if (fd < 0) {
    print("udptest: FAIL bind\n");
    return 1;
  }
  if (bind(7) >= 0) {
    print("udptest: FAIL port 7 bound twice\n");
    return 1;
  }
  n = recv(fd, buf, 63);
  if (n < 0) {
    print("udptest: FAIL recv\n");
    return 1;
  }
  buf[n] = 0;
  print("udptest: got ");
  print(buf);
  print("\n");
  if (send(fd, buf, n) != n) {
    print("udptest: FAIL send\n");
    return 1;
  }
  close(fd);
  print("UDP OK\n");
  return 0;
}
