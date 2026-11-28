// check.h - pass/fail lines over the uart for the cpu tests
#include "uart.h"

int fails;

void check(char *name, int got, int want) {
    if (got == want) {
        uputs("ok   ");
    } else {
        uputs("FAIL ");
        fails = fails + 1;
    }
    uputs(name);
    uputc('\n');
}
