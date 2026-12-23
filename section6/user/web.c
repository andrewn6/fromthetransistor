#include "../../section5/kernel/syscall.h"

#define PAGE_MAX 8192
#define COLS 78
#define PATH_MAX 128
#define LINK_MAX 64 
#define HIST_MAX 8
#define URL_MAX 160

char page[8192];
int page_len;
char req[256];
int req_len;

char host[32];
char path[128];
int addr;
int port;
int pos;

char out[64];
int out_len;
char word[80];
int word_len;
int col;
int gap;
int started;
char tag[12];
int closing;

int href_at;
int link_at[64];
int link_count;
int in_link;

char href[128];
char hist[1280];
int hist_count;
char line[64];

void out_flush() {
    write(STDOUT, out, out_len);
    out_len = 0;
}

void out_char(int c) {
    out[out_len] = c;
    out_len++;
    if (out_len == 64)
        out_flush();
}

void word_end() {
    int i;
    if (word_len == 0)
        return;
    if (gap > 0) {
        while (gap > 0) {
            if (started)
                out_char('\n');
            gap--;
        }
        col = 0;
    } else if (col > 0) {
        if (col + 1 + word_len > COLS) {
            out_char('\n');
            col = 0;
        } else {
            out_char(' ');
            col++;
        }
    }
    for (i = 0; i < word_len; i++)
        out_char(word[i]);
    col = col + word_len;
    word_len = 0;
    started = 1;
}

void word_char(int c) {
    if (word_len == COLS)
        word_end();
    word[word_len] = c;
    word_len++;
}

void block(int n) {
    word_end();
    if (gap < n) 
        gap = n;
}

int lower(int c) { 
    if (c >= 'A' && c <= 'Z')
        return c + 32;
    return c;
}

int tag_is(char *name) {
    int i;
    i = 0;
    while (name[i] && name[i] == tag[i])
        i++;
    return name[i] == tag[i];
}

void find_href(int i, int end) {
    int quote;
    quote = 0;
    while (i < end) {
        if (quote) {
            if (page[i] == quote)
                quote = 0;
        } else if (page[i] == '"' || page[i] == '\'') {
            quote = page[i];
        } else if (page[i] <= ' ' && lower(page[i + 1]) == 'h' && lower(page[i + 2]) == 'r'
                   && lower(page[i + 3]) == 'e' && lower(page[i + 4]) == 'f'
                   && (page[i + 5] == '=' || page[i + 5] == ' ')) {
            i = i + 5;
            while (i < end && (page[i] == '=' || page[i] <= ' '))
                i++;
            if (page[i] == '"' || page[i] == '\'')
                i++;
            href_at = i;
            return;
        }
        i++;
    }
}

int read_tag(int i) {
    int n;
    int quote;
    int start;

    tag[0] = 0;
    closing = 0;
    href_at = 0;
    if (starts(page + i, "<!--")) {
        while (i < page_len && !starts(page + i, "-->"))
            i++;
        return i + 3;
    }
    i++;
    if (page[i] == '/') {
        closing = 1;
        i++;
    }
    n = 0;
    while (page[i] > ' ' && page[i] != '>' && page[i] != '/') {
        if (n < 11) {
            tag[n] = lower(page[i]);
            n++;
        }
        i++;
    }
    tag[n] = 0;
    start = i;

    quote = 0;
    while (i < page_len && (quote || page[i] != '>')) {
        if (quote) {
            if (page[i] == quote)
                quote = 0;
        } else if (page[i] == '"' || page[i] == '\'') {
            quote = page[i];
        }
        i++;
    }
    if (!closing && tag_is("a"))
        find_href(start, i);
    return i + 1;
}

int skip_raw(int i) {
    char name[12];
    int k;
    for (k = 0; k < 12; k++)
        name[k] = tag[k];
    while (i < page_len) {
        if (page[i] == '<' && page[i + 1] == '/') {
            k = 0;
            while (name[k] && name[k] == lower(page[i + 2 + k]))
                k++;
            if (name[k] == 0)
                return i;
        }
        i++;
    }
    return i;
}


void link_end() {
    if (!in_link)
        return;
    word_char('[');
    if (link_count > 9)
        word_char('0' + link_count / 10);
    word_char('0' + link_count % 10);
    word_char(']');
    in_link = 0;
}

void do_tag() {
    if (tag_is("br")) {
        word_end();
        if (gap < 2)
            gap++;
    } else if (tag_is("p") || tag_is("title") || tag_is("ul") || tag_is("ol")
                || (tag[0] == 'h' && tag[1] >= '1' && tag[1] <= '6')) {
    block(2);
    } else if (tag_is("li")) {
        block(1);
        if (!closing) {
            word_char('*');
            word_end();
        }
    } else if (tag_is("div") || tag_is("tr") || tag_is("table") || tag_is("body")
                || tag_is("hr") || tag_is("pre")) {
       block(1);
    } else if (tag_is("td") || tag_is("th")) {
        word_end();
    } else if (tag_is("a")) {
        link_end();
        if (href_at && link_count < LINK_MAX) {
            link_at[link_count] = href_at;
            link_count++;
            in_link = 1;
        }
    }
}

int entity(int i) {
    int n;
    if (starts(page + i, "&amp;")) {
        word_char('&');
        return i + 5;
    }
    if (starts(page + i, "&lt;")) {
    word_char('<');
    return i + 4;
  }
  if (starts(page + i, "&gt;")) {
    word_char('>');
    return i + 4;
  }
  if (starts(page + i, "&quot;")) {
    word_char('"');
    return i + 6;
  }
  if (starts(page + i, "&nbsp;")) {
    word_end();
    return i + 6;
  }
  if (page[i + 1] == '#') {
    pos = i + 2;
    n = number(page);
    if (n > 0) {
        if (n <= ' ' || n > 126)
            n = '?';
        word_char(n);
        if (page[pos] == ';')
            pos++;
        return pos;
    }
  }
  word_char('&');
  return i + 1;
}

void render(int i) {
    int c;
    out_len = 0;
    word_len = 0;
    col = 0;
    gap = 0;
    started = 0;
    link_count = 0;
    in_link = 0;
    while (i < page_len) {
        c = page[i];
        if (c == '<') {
            c = lower(page[i + 1]);
            if ((c >= 'a' && c <= 'z') || c == '/' || c == '!') {
                i = read_tag(i);
                do_tag();
                if (!closing && (tag_is("script") || tag_is("style")))
                    i = skip_raw(i);
            } else {
                word_char('<');
                i++;
            }
        } else if (c == '&') {
            i = entity(i);
        } else if (c <= ' ') {
            word_end();
            i++;
        } else {
            word_char(c);
            i++;
        }
    }
    word_end();
    out_char('\n');
    out_flush();
}

int is_html(int body) {
    int i;
    for (i = 0; i < body; i++)
        if (starts(page + i, "text/html"))
            return 1;
    return 0;
}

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
    if (starts(s, "http://"))
        pos = 7;
    start = pos;

    addr = 0;
    for (i = 0; i < 4; i++) {
        n = number(s);
        if (n < 0 || n > 255)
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
    for (i = start; i < pos && n < 31; i++) {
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
    while (s[pos] && n < PATH_MAX - 1) {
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

void copy_href(int n) {
    int i;
    int k;
    i = link_at[n];
    k = 0;
     while (k < PATH_MAX - 1 && page[i] > ' ' && page[i] != '"' && page[i] != '\''
           && page[i] != '>' && page[i] != '#') {

        href[k] = page[i];
        k++;
        if (starts(page + i, "&amp;"))
            i = i + 5;
        else 
            i++;
    }
    href[k] = 0;
}
int resolve() {
    int i;
    int n;

    if (href[0] == 0)
        return 0;
    if (starts(href, "http://"))
        return parse_url(href);
    if (starts(href, "//"))
        return parse_url(href + 2);

    for (i = 0; href[i] && href[i] != '/'; i++)
        if (href[i] == ':')
            return 0;

    n = 0;
    if (href[0] != '/') {
        for (i = 0; path[i]; i++)
            if (path[i] == '/')
                n = i + 1;
    }
    for (i = 0; href[i] && n < PATH_MAX - 1; i++) {
        path[n] = href[i];
        n++;
    }
    path[n] = 0;
    return 1;
}

void hist_push() {
    int i;
    int n;

    if (hist_count == HIST_MAX) {
        for (i = 0; i < (HIST_MAX - 1) * URL_MAX; i++)
            hist[i] = hist[i + URL_MAX];
        hist_count--;
    }
    n = hist_count * URL_MAX;
    for (i = 0; host[i]; i++) {
        hist[n] = host[i];
        n++;
    }
    for (i = 0; path[i]; i++) {
        hist[n] = path[i];
        n++;
    }
    hist[n] = 0;
    hist_count++;
}

int hist_pop() {
    if (hist_count == 0)
        return 0;
    hist_count--;
    return parse_url(hist + hist_count * URL_MAX);
}

int go() {
    int body;
    int status;

    link_count = 0;
    if (!fetch())
        return 0;
    body = body_start();
    if (!starts(page, "HTTP/1.") || body < 0) {
        print("web: not an http reply\n");
        return 0;
    }
    pos = 9;
    status = number(page);

    if (is_html(body))
        render(body);
    else 
        show(page + body, page_len - body);
    print("\nweb: status ");
    printn(status);
    print(", ");
    printn(page_len - body);
    print(" bytes\n");
    return 1;
}

void follow(int n) {
    copy_href(n);
    hist_push();
    if (resolve()) {
        go();
    } else {
        hist_pop();
        print("web: can't follow that link\n");
    }
}

int main(char *arg) {
    int n;

    if (!parse_url(arg)) {
        print("usage: web 10.0.0.1[:port][/path]\n");
        return 1;
    }
    if (!go())
        return 1;

    while (1) {
        print("web> ");
        n = read(STDIN, line, 63);
        if (n <= 0 || line[0] == 'q')
            return 0;
        line[n] = 0;
        pos = 0;
        n = number(line);
        if (line[0] == 'b') {
            if (hist_pop())
                go();
            else
                print("web: nothing to go back to\n");
        } else if (n > 0 && n <= link_count) {
            follow(n - 1);
        } else {
            print("web: type a link number, b to go back, q to quit\n");
        }
    }
    return 0;
}