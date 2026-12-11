#include "../kernel/syscall.h"
#include "ulib.h"

int main(char *arg) {
  print(arg);
  print("\n");
  return ustrlen(arg);
}


