#include "../uart.h"

int main() {
    int c;
    uputs("hello from the uart\n");
    uputs("echo: ");
    c = ugetc();
    while (c != '\n') {
        uputc(c);
        c = ugetc();
    }
    uputc('\n');
    uflush();
    return 0;
}