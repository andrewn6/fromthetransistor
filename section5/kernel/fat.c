#define SECTOR 512 

int fat_start; // first fat sector
int root_start;
int root_count;
int data_start;
int clus_size;
char fat_name[11];

int file_clus[16];
int file_size[16];
int file_off[16];

char *disk_sector(int lba) {
    return (char *)(DISK_BASE + lba * SECTOR);
}

int rd16(char *p) {
    return p[0] | (p [1] << 8);
}

int rd32(char *p) {
    return rd16(p) | (rd16(p + 2) << 16);
}

void fat_mount() {
    char *b;
    b = disk_sector(0);
    if (rd16(b + 510) != 0xAA55 || rd16(b + 11) != SECTOR) {
        kputs("fat: no disk\n");
        root_count = 0;
        return;
    }
    clus_size = b[13] * SECTOR;
    fat_start = rd16(b + 14);
    root_count = rd16(b + 17);
    root_start = fat_start + b[16] * rd16(b + 22);
    data_start = root_start + root_count * 32 / SECTOR;
    kprintf("fat: %d root entries, data at sector %d\n", root_count, data_start);
}

int fat_byte(int off) {
    char *p;
    p = disk_sector(fat_start + off / SECTOR);
    return p[off % SECTOR];
}

int fat_next(int c) {
    int off;
    int v;
    off = c + c / 2;
    v = fat_byte(off) | (fat_byte(off + 1) << 8);
    if (c & 1)
        return v >> 4;
    return v & 0xFFF;
}

int upper(int c) {
    if (c >= 'a' && c <= 'z')
        return c - 32;
    return c;
}

void to83() {
    int i;
    int k;
    for (i = 0; i < 11; i++)
        fat_name[i] = ' ';
    i = 0;
    k = 0;
    while (exec_name[k] && exec_name[k] != '.') {
        if (i < 8) {
            fat_name[i] = upper(exec_name[k]);
            i++;
        }
        k++;
    }
    if (exec_name[k] == '.')
        k++;
    i = 8;
    while (exec_name[k] && i < 11) {
        fat_name[i] = upper(exec_name[k]);
        i++;
        k++;
    }
}

int name_match(char *e) {
    int k;
    for (k = 0; k < 11; k++) {
        if (e[k] != fat_name[k])
            return 0;
    }
    return 1;
}

int fat_open() {
    int i;
    int f;
    char *e;
    to83();
    for (i = 0; i < root_count; i++) {
        e = disk_sector(root_start + i * 32 / SECTOR) + i * 32 % SECTOR;
        if (e[0] == 0)
            return -1;
        if (e[0] != 0xE5 && (e[11] & 0x18) == 0 && name_match(e)) {
            f = file_alloc(F_FAT);
            if (f < 0)
                return -1;
            file_clus[f] = rd16(e + 26);
            file_size[f] = rd32(e + 28);
            file_off[f] = 0;
            return f;
        }
    }
    return -1;
}

int fat_read(int f, char *buf, int len) {
    int n;
    int pos;
    char *s;
    n = 0;
    while (n < len && file_off[f] < file_size[f]) {
        pos = file_off[f] % clus_size;
        if (pos == 0 && file_off[f] > 0)
            file_clus[f] = fat_next(file_clus[f]);
        s = disk_sector(data_start + (file_clus[f] - 2) * clus_size / SECTOR + pos / SECTOR);
        buf[n] = s[pos % SECTOR];
        n++;
        file_off[f] = file_off[f] + 1;
    }
    return n;
}