#include "../kernel/syscall.h"
#include "ulib.h"

int calls;

int main() {
    calls = calls + 1;
    print("hello from a seperate program\n");
    return 41 + calls;
}