// fifotest.c - bytes that arrive while the cpu is busy wait in the rx fifo.
// the sim sends "x\n"
#include "../check.h"

int main() {
    int i;
    int *stat = (int *)UART_STAT;

    fails = 0;

    // both bytes are in by ~310k cycles, this takes over 1M
    for (i = 0; i < 20000; i++) { }

    check("first byte kept", ugetc(), 'x');
    check("second byte still waiting", *stat & RX_VALID, RX_VALID);
    if (*stat & RX_VALID)
        check("second byte kept", ugetc(), '\n');
    check("fifo empty after", *stat & RX_VALID, 0);

    if (fails == 0)
        uputs("FIFO OK\n");
    else
        uputs("FIFO FAIL\n");
    uflush();
    return 0;
}
