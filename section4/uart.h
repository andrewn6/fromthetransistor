// uart.h - polled uart helpers for programs on the cpu sim
#define UART_DATA 0x40001000
#define UART_STAT 0x40001004
#define TX_READY 1
#define RX_VALID 2

void uputc(int c) {
    int *stat = (int *)UART_STAT;
    int *data = (int *)UART_DATA;
    while ((*stat & TX_READY) == 0) { }
    *data = c;
}

int ugetc() {
    int *stat = (int *)UART_STAT;
    int *data = (int *)UART_DATA;
    while ((*stat & RX_VALID) == 0) { }
    return *data;
}

// wait until the last byte has fully left the wire
void uflush() {
    int *stat = (int *)UART_STAT;
    while ((*stat & TX_READY) == 0) { }
}

void uputs(char *s) {
    while (*s) {
        uputc(*s);
        s++;
    }
}
