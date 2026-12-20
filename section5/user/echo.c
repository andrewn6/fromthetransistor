#include "../kernel/syscall.h"

int main(char *arg) {
  print(arg);
  print("\n");
  return ustrlen(arg);
}


