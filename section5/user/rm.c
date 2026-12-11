#include "../kernel/syscall.h"
#include "ulib.h"

int main(char *arg) {
  if (unlink(arg) < 0) {
    print("rm: no such file \n");
    return 1;
  }
  return 0;
}
