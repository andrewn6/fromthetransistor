int sys_write(int fd, char *buf, int len) {
    int i;
    int f;
    f = fd_file(fd);
    if (f < 0) 
        return -1;
    if (file_type[f] == F_TCP)
        return sys_tcp_send(buf, len);
    if (!user_ok((int)buf, len))
        return -1;
    if (file_type[f] == F_FAT)
        return fat_write(f, buf, len);
    for (i = 0; i < len; i++)
        uputc(buf[i]);
    return len;
}

int sys_exit(int code) {
    kprintf("pid %d exit %d\n", cur + 1, code);
    return proc_exit(code);
}

// nothing arrived yet: rewind to the svc and let another process run, it
// retries when we're scheduled again. once a byte is in, read the rest of the
// line without yielding, since the uart only holds one byte
int sys_read(int fd, char *buf, int len) {
    int f;
    int n;
    int c;
    int *stat;
    int *frame;

    f = fd_file(fd);
    if (f < 0) 
        return -1;
    if (file_type[f] == F_TCP)
        return sys_tcp_recv(buf, len);
    if (!user_ok((int)buf, len))
        return -1;
    if (file_type[f] == F_FAT)
        return fat_read(f, buf, len);
    if (len == 0)
        return 0;

    stat = (int *)UART_STAT;
    if ((*stat & RX_VALID) == 0) {
        frame = (int *)svc_frame();
        frame[13] = frame[13] - 4;
        proc_save(frame);
        return proc_switch();
    }

    if (file_type[f] == F_RAW) {
      n = 0;
      while (n < len && (*stat & RX_VALID) != 0) {
        buf[n] = ugetc();
        n++;
      }
      return n;
    }

    n = 0;
    while (n < len) {
        c = ugetc();
        buf[n] = c;
        n++;
        if (c == '\n')
            break;
    }
    return n;
}

int sys_open(int name, int flags) {
    int f;
    int fd;
    if (!copy_name(name))
        return -1;
    if (name_eq("console"))
        f = file_alloc(F_CONSOLE);
    else if (name_eq("raw"))
      f = file_alloc(F_RAW);
    else
        f = file_open(flags & O_CREATE);
    if (f < 0)
        return -1;
    fd = fd_alloc(f);
    if (fd < 0)
        file_put(f);
    return fd;
}

int sys_close(int fd) {
    int f;
    f = fd_file(fd);
    if (f < 0)
        return -1;
    file_put(f);
    proc_fd[cur * NFD + fd] = 0;
    return 0;
}

int sys_list(int i, char *buf) {
  if (!user_ok((int)buf, 13))
    return -1;
  return fat_list(i, buf);
}

int sys_unlink(int name) {
  if (!copy_name(name))
      return -1;
  return fat_unlink();
}

int sys_block() {
    int *frame;
    frame = (int *)svc_frame();
    frame[13] = frame[13] - 4;
    proc_save(frame);
    return proc_switch();
}

int sys_listen(int port) {
    int f;
    int fd;
    if (tcp_listen(port) < 0)
        return -1;
    f = file_alloc(F_TCP);
    if (f < 0) {
        tcp_close();
        return -1;
    }
    fd = fd_alloc(f);
    if (fd < 0)
        file_put(f);
    return fd;
}

int sys_connect(int ip, int port) {
    int f;
    int fd;
    if (tcp_connect(ip, port) < 0)
        return -1;
    f = file_alloc(F_TCP);
    if (f < 0) {
        tcp_close();
        return -1;
    }
    fd = fd_alloc(f);
    if (fd < 0)
        file_put(f);
    return fd;
}

int sys_dup(int fd) {
    int f;
    int nfd;
    f = fd_file(fd);
    if (f < 0)
        return -1;
    nfd = fd_alloc(f);
    if (nfd >= 0)
        file_ref[f] = file_ref[f] + 1;
    return nfd;
}

int sys_accept(int fd) {
    int f;
    f = fd_file(fd);
    if (f < 0 || file_type[f] != F_TCP)
        return -1;
    if (tcp_state == TCP_LISTEN || tcp_state == TCP_SYN_RCVD
        || tcp_state == TCP_ARP || tcp_state == TCP_SYN_SENT)
        return sys_block();
    if (tcp_state == TCP_ESTAB || tcp_state == TCP_CLOSE_WAIT)
        return 0;
    return -1;
}

int sys_tcp_send(char *buf, int len) {
    if (!user_ok((int)buf, len))
        return -1;
    if (tcp_tx_busy && (tcp_state == TCP_ESTAB || tcp_state == TCP_CLOSE_WAIT))
        return sys_block();
    return tcp_send(buf, len);
}

int sys_tcp_recv(char *buf, int len) {
    if (!user_ok((int)buf, len))
        return -1;
    if (tcp_rx_len == 0 && !tcp_eof())
        return sys_block();
    return tcp_recv(buf, len);
}

int sys_bind(int port) {
    int s;
    int f;
    int fd;
    s = udp_open(port);
    if (s < 0)
        return -1;
    f = file_alloc(F_UDP);
    if (f < 0) {
        udp_close(s);
        return -1;
    }
    file_sock[f] = s;
    fd = fd_alloc(f);
    if (fd < 0)
        file_put(f);
    return fd;
}

int sys_send(int fd, char *buf, int len) {
    int f;
    f = fd_file(fd);
    if (f >= 0 && file_type[f] == F_TCP)
        return sys_tcp_send(buf, len);
    if (f < 0 || file_type[f] != F_UDP)
        return -1;
    if (!user_ok((int)buf, len))
        return -1;
    return udp_send(file_sock[f], buf, len);
}

int sys_recv(int fd, char *buf, int len) {
    int f;
    int *frame;
    f = fd_file(fd);
    if (f >= 0 && file_type[f] == F_TCP)
        return sys_tcp_recv(buf, len);
    if (f < 0 || file_type[f] != F_UDP)
        return -1;

    if (!user_ok((int)buf, len))
        return -1;
    if (!udp_ready[file_sock[f]]) {
        frame = (int *)svc_frame();
        frame[13] = frame[13] - 4;
        proc_save(frame);
        return proc_switch();
    }
    return udp_recv(file_sock[f], buf, len);
}
int on_syscall(int n, int a, int b, int c) {
    if (n == SYS_WRITE)
        return sys_write(a, (char *)b, c);
    if (n == SYS_EXIT)
        return sys_exit(a);
    if (n == SYS_READ)
        return sys_read(a, (char *)b, c);
    if (n == SYS_OPEN)
        return sys_open(a, b);
    if (n == SYS_CLOSE)
        return sys_close(a);
    if (n == SYS_FORK)
        return proc_fork();
    if (n == SYS_EXECVE)
        return proc_exec(a, b);
    if (n == SYS_WAIT)
        return proc_wait(a);
    if (n == SYS_MMAP)
        return proc_mmap(a, b);
    if (n == SYS_MUNMAP)
        return proc_munmap(a, b);
    if (n == SYS_MPROTECT)
        return proc_mprotect(a, b, c);
    if (n == SYS_LIST) 
        return sys_list(a, (char *)b);
    if (n == SYS_UNLINK)
      return sys_unlink(a);
    if (n == SYS_BIND)
        return sys_bind(a);
    if (n == SYS_SEND)
        return sys_send(a, (char *)b, c);
    if (n == SYS_RECV)
        return sys_recv(a, (char *)b, c);
    if (n == SYS_LISTEN)
        return sys_listen(a);
    if (n == SYS_ACCEPT)
        return sys_accept(a);
    if (n == SYS_CONNECT)
        return sys_connect(a, b);
    if (n == SYS_DUP)
        return sys_dup(a);
    kprintf("unknown syscall %d\n", n);
    return -1;
}
