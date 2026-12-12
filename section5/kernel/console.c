void kputs(char *s) {
    while (*s) {
        uputc(*s);
        s++;
    }
}

void kput_uint(unsigned int v, unsigned int base) {
    char buf[32];
    char *digits;
    int i;
    digits = "0123456789abcdef";
    i = 0;
    if (v == 0) {
        uputc('0');
    }
    while (v) {
        buf[i] = digits[v % base];
        i++;
        v = v / base;
    }
    while (i > 0) {
        i = i - 1;
        uputc(buf[i]);
    }
}

void kput_int(int v) {
    if (v < 0) {
        uputc('-');
        v = -v;
    }
    kput_uint(v, 10);
}

void kprintf(char *fmt, ...) {
    int ap;
    char *p;
    va_start(ap, fmt);
    p = fmt;
    while (*p) {
        if (*p != '%') {
            uputc(*p);
            p++;
            continue;
        }
        p++;
        if (*p == 'd') {
            kput_int(va_arg(ap, int));
        } else if (*p == 'u') {
            kput_uint(va_arg(ap, unsigned int), 10);
        } else if (*p == 'x') {
            kput_uint(va_arg(ap, unsigned int), 16);
        } else if (*p == 'c') {
            uputc(va_arg(ap, int));
        } else if (*p == 's') {
            kputs(va_arg(ap, char *));
        } else if (*p == '%') {
            uputc('%');
        } else if (*p == 0) {
            break;
        }
        p++;
    }
    va_end(ap);
}

void panic(char *msg) {
    kputs("panic: ");
    kputs(msg);
    uputc('\n');
    uflush();
    halt();
}
