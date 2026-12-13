int sys_write(int fd, char *buf, int len) {
    int i;
    int f;
    f = fd_file(fd);
    if (f < 0) 
        return -1;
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
    kprintf("unknown syscall %d\n", n);
    return -1;
}
