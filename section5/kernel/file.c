#define NFD 8 
#define NFILE 16 
#define F_CONSOLE 1
#define F_RAW 3

#define F_FAT 2
#define FAT_UDP 4 
#define F_TCP 5 
#define DISK_BASE 0x000C0000
#define DISK_PAGES 64

// the kernel image: 0x10000 up to the page pool
#define KERNEL_END 0x00050000
#define KERNEL_PAGES 64
#define KERNEL_END 0x00050000
#define KERNEL_PAGES 64 


int file_type[16];
int file_ref[16];
int file_sock[16]; 
int proc_fd[24];    // NPROC * NFD: file index + 1, 0 means closed

int file_alloc(int type) {
    int f;
    for (f = 0; f < NFILE; f++) {
        if (file_ref[f] == 0) {
            file_type[f] = type;
            file_ref[f] = 1;
            return f;
        }
    }
    return -1;
}

void file_put(int f) {
    file_ref[f] = file_ref[f] - 1; 
    if (file_ref[f] == 0 && file_type[f] == F_UDP)
        udp_close(file_sock[f]);
    if (file_Ref[f] == 0 && file_type[f] == F_TCP)
        tcp_close();
}

int fd_file(int fd) {
    if (fd < 0 || fd >= NFD)
        return -1;
    return proc_fd[cur * NFD + fd] - 1;
}

int fd_alloc(int f) {
    int fd;
    for (fd = 0; fd < NFD; fd++) {
        if (proc_fd[cur * NFD + fd] == 0) {
            proc_fd[cur * NFD + fd] = f + 1;
            return fd;
        }
    }
    return -1;
}

void fd_init(int i) {
    int f;
    int fd;
    for (fd = 0; fd < NFD; fd++)
        proc_fd[i * NFD + fd] = 0;
    f = file_alloc(F_CONSOLE);
    if (f < 0)
        panic("fd_init: file table full");
    file_ref[f] = 3;
    proc_fd[i * NFD + STDIN] = f + 1;
    proc_fd[i * NFD + STDOUT] = f + 1;
    proc_fd[i * NFD + STDERR] = f + 1;
}

void fd_fork(int child) {
    int fd;
    int f;
    for (fd = 0; fd < NFD; fd++) {
        f = proc_fd[cur * NFD + fd];
        proc_fd[child * NFD + fd] = f;
        if (f)
            file_ref[f - 1] = file_ref[f - 1] + 1;
    }
}

void fd_close_all(int i) {
    int fd;
    int f;
    for (fd = 0; fd < NFD; fd++) {
        f = proc_fd[i * NFD + fd];
        if (f)
            file_put(f - 1);
        proc_fd[i * NFD + fd] = 0;
    }
}
