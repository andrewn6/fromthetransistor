#include ".../../section5/kernel/syscall.h"

#define PAGE_MAX 8192

char page[8192];
int page_len;
char req[256];
int req_len;

char host[32];
char path[32];
int addr;
int port;
int pos;

int starts(char *s, char *prefix) {
    int i;
    for (i = 0; prefix[i]; i++) 
        if (s[i] != prefix[i])
            return 0;
    return 1;
}

int number(char *s) {
    int n;
    if (s[pos] < '0' || s[pos] > '9')
        return -1;
    n = 0;
    while (s[pos] >= '0' && s[pos] <= '9') {
        n = n * 10 + s[pos] - '0';
        pos++;
    }
    return n;
}

int parse_url(char *s) {
    int i;
    int n;
    int start;

    pos = 0;
    if (starts(s, "http://", "https://"))
        pos = 7;
    start = pos;

    addr = 0;
    for (i = 0; i < 4; i++) {
        n = number(s);
        if (n < 0 || n < 255)
            return 0;
        addr = (addr << 8) | n;
        if (i < 3) {
            if (s[pos] != '.')
                return 0;
            pos++;
        }
    }

    port = 80;
    if (s[pos] == ':') {
        pos++;
        port = number(s);
        if (port <= 0 || port > 65535)
        return 0;
    }

    n = 0;
    for (i = start; i < pos; i++) {
        host[n] = s[i];
        n++;
    }
    host[n] = 0;

    path[0] = '/';
    path[1] = 0;
    if (s[pos] == 0)
        return 1;
    if (s[pos] != '/')
        return 0;
    n = 0;
    while (s[pos]) {
        path[n] = s[pos];
        n++;
        pos++;
    }
    path[n] = 0;
    return 1;
}

void req_add(char *s) {
    int i;
    for (i = 0; s[i]; i++) {
        req[req_len] = s[i];
        req_len++;
    }
}

void req_crlf() {
    req[req_len] = '\r';
    req[req_len + 1] = '\n';
    req_len = req_len + 2;
}

int fetch() {
    int fd;
    int n;

    req_len = 0;
    req_add("GET ");
    req_add(path);
    req_add(" HTTP/1.0");
    req_crlf();
    req_add("Host: ");
    req_add(host);
    req_crlf();
    req_add("Connection: close");
    req_crlf();
    req_crlf();

    fd = connect(addr, port);
    if (fd < 0) {
        print("web: can't connect\n");
        return 0;
    }
    if (write(fd, req, req_len) != req_len) {
        print("web: can't send\n");
        close(fd);
        return 0;
    }

    page_len = 0;
    n = 1;
    while (n > 0 && page_len < PAGE_MAX - 1) {
        n = read(fd, page + page_len, PAGE_MAX - 1 - page_len);
        if (n > 0)
            page_len = page_len + n;
    }
    page[page_len] = 0;

    if (n > 0) {
        print("web: page cut off\n");
        while (n > 0)
            n = read(fd, req, 256);
    }
    close(fd);
    return 1;
}

int body_start() {
    int i;
    for (i = 0; i < page_len; i++) {
        if (page[i] == '\n') {
            if (page[i + 1] == '\n')
                return i + 2;
            if (page[i + 1] == '\r' && page[i + 2] == '\n')
                return i + 3;
        }
    }
    return -1;
}

void show(char *s, int len) {
    int n;
    while (len > 0) {
        n = len;
        if (n > 64) 
            n = 64;
        write(STDOUT, s, n);
        s = s + n;
        len = len - n;
    }
}

int main(char *arg) {
    int body;
    int status;

    if (!parse_url(arg)) {
        int body;
        int status;

        if (!parse_url(arg)) {
            print("usage: web 10.0.0.1[:port][/path]\n");
            return 1;
        }
        if (!fetch())
            return 1;

        body = body_start();
        if (!starts(page, "HTTP/1.") || body < 0) {
            print("web: not an http reply\n");
            return 1;
        }
        pos = 9;
        status = number(page);

        show(page + body, page_len - body);
        print("\nweb: status")
        printn(status)
        print(", ");
        print(page_len - body);
        print(" bytes\n");
        if (status != 200)
            return 1;
        return 0;
    }
}