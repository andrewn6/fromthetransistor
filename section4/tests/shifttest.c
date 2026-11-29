#include "../check.h"

int main() {
    unsigned int u;
    int s;
    int n;
    char buf[4];
    char *p;
    char *q;

    fails = 0;
    u = 0xF0000001;
    s = -16;

    n = 0;
    check("lsr by 0 keeps the value", (int)(u >> n), (int)0xF0000001);
    check("lsl by 0 keeps the value", (int)(u << n), (int)0xF0000001);
    check("asr by 0 keeps the value", s >> n, -16);
    n = 4;
    check("lsr by 4", (int)(u >> n), 0x0F000000);
    check("asr by 4 keeps the sign", s >> n, -1);
    n = 31;
    check("lsr by 31", (int)(u >> n), 1);
    n = 32;
    check("lsr by 32 is 0", (int)(u >> n), 0);
    check("lsl by 32 is 0", (int)(u << n), 0);
    check("asr by 32 is all sign bits", s >> n, -1);
    n = 40;
    check("lsr by 40 is 0", (int)(u >> n), 0);

    check("unsigned >=", u >= 5, 1);
    check("unsigned >= equal", u >= u, 1);
    check("unsigned >= false", 5 >= u, 0);
    p = buf;
    q = buf + 2;
    check("pointer >=", q >= p, 1);
    check("pointer >= false", p >= q, 0);

    if (fails == 0)
        uputs("SHIFT OK\n");
    else
        uputs("SHIFT FAIL\n");
    uflush();
    return 0;
}