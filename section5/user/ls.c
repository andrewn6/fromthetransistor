#include "../kernel/syscall.h"
#include "ulib.h"

char name[13];

int main(char *arg) {
  int i;
  int size;
  i = 0;
  size = list(i, name);
  while (size >= 0) {
    print(name);
    print(" ");
    printn(size);
    print("\n");
    i++;
    size = list(i, name);
  }
  return i;
}
