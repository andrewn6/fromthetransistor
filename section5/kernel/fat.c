#define SECTOR 512 

int fat_start; // first fat sector
int root_start;
int root_count;
int data_start;
int clus_size;
int fat_size;
int nfats;
int nclus;
char fat_name[11];

int file_clus[16];
int file_size[16];
int file_off[16];
int file_dir[16];

char disk_buf[512];
int disk_lba;
int disk_dirty;

void disk_sync() {
  if (sd_ok && disk_dirty) {
    sd_write(disk_lba, disk_buf);
    disk_dirty = 0;
  }
}

void disk_mark() {
  disk_dirty = 1;
}

char *disk_sector(int lba) {
  if (!sd_ok)
      return (char *)(DISK_BASE + lba * SECTOR);
  if (lba != disk_lba) {
    disk_sync();
    sd_read(lba, disk_buf);
    disk_lba = lba;
  }
  return disk_buf;
}

int rd16(char *p) {
    return p[0] | (p [1] << 8);
}

int rd32(char *p) {
    return rd16(p) | (rd16(p + 2) << 16);
}

void fat_mount() {
    char *b;
    sd_init();
    disk_lba = -1;
    disk_dirty = 0;
    b = disk_sector(0);
    if (rd16(b + 510) != 0xAA55 || rd16(b + 11) != SECTOR) {
        kputs("fat: no disk\n");
        root_count = 0;
        return;
    }
    clus_size = b[13] * SECTOR;
    fat_start = rd16(b + 14);
    root_count = rd16(b + 17);
    nfats = b[16];
    fat_size = rd16(b + 22);
    root_start = fat_start + nfats * fat_size;
    data_start = root_start + root_count * 32 / SECTOR;
    nclus = (rd16(b + 19) - data_start) * SECTOR / clus_size + 2;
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

int lower(int c) {
  if (c >= 'A' && c <= 'Z') 
      return c + 32;
  return c;
}

int fat_list(int idx, char *buf) {
  int i;
  int k;
  int n;
  char *e;
  for (i = 0; i < root_count; i++) {
    e = fat_dirent(i);
    if (e[0] == 0)
        return -1;
    if (e[0] != 0xE5 && (e[11] & 0x18) == 0) {
      if (idx == 0) {
        n = 0;
        for (k = 0; k < 8 && e[k] != ' '; k++) {
          buf[n] = lower(e[k]);
          n++;
        }
        if (e[8] != ' ') {
          buf[n] = '.';
          n++;
          for (k = 8; k < 11 && e[k] != ' '; k++) {
            buf[n] = lower(e[k]);
            n++;
          }
        }
        buf[n] = 0;
        return rd32(e + 28);
      }
      idx--;
    }
  }
  return -1;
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

void wr16(char *p, int v) {
    p[0] = v & 0xFF;
    p[1] = (v >> 8) & 0xFF;
}

void wr32(char *p, int v) {
    wr16(p, v);
    wr16(p + 2, v >> 16);
}

char *fat_dirent(int i) {
    return disk_sector(root_start + i * 32 / SECTOR) + i * 32 % SECTOR;
}

// open file for root directory entry i
int fat_file(int i) {
    int f;
    char *e;
    f = file_alloc(F_FAT);
    if (f < 0)
        return -1;
    e = fat_dirent(i);
    file_dir[f] = i;
    file_clus[f] = rd16(e + 26);
    file_size[f] = rd32(e + 28);
    file_off[f] = 0;
    return f;
}

int file_open(int create) {
    int i;
    int k;
    int empty;
    char *e;
    to83();
    empty = -1;
    for (i = 0; i < root_count; i++) {
        e = fat_dirent(i);
        if (e[0] == 0 || e[0] == 0xE5) {
            if (empty < 0) 
                empty = i;
            if (e[0] == 0)
                break;
        } else if ((e[11] & 0x18) == 0 && name_match(e)) {
            return fat_file(i);
        }
    }
    if (!create || empty < 0)
        return -1;
    e = fat_dirent(empty);
    for (k = 0; k < 11; k++)
        e[k] = fat_name[k];
    e[11] = 0x20;
    for (k = 12; k < 32; k++)
        e[k] = 0;
    disk_mark();
    disk_sync();
    return fat_file(empty);
}

int fat_prog() {
  int f;
  f = file_open(0);
  if (f >= 0 && fat_name[8] != ' ') {
    file_put(f);
    return -1;
  }
  return f;
}
// one fat byte into every copy of that 
void fat_put(int off, int v) {
    int i;
    char *p;
    for (i = 0; i < nfats; i++) {
        p = disk_sector(fat_start + i * fat_size + off / SECTOR);
        p[off % SECTOR] = v;
        disk_mark();
    }
}

void fat_set(int c, int v) {
    int off;
    off = c + c / 2;
    if (c & 1) {
        fat_put(off, (fat_byte(off) & 0x0F) | ((v << 4) & 0xF0));
        fat_put(off + 1, (v >> 4) & 0xFF); 
    } else {
        fat_put(off, v & 0xFF);
        fat_put(off + 1, (fat_byte(off + 1) & 0xF0) | ((v >> 8) & 0x0F));
    }
}

// first free claster, -1 when disk is full
int fat_alloc() {
    int c;
    for (c = 2; c < nclus; c++) {
        if (fat_next(c) == 0) {
            fat_set(c, 0xFFF);
            return c;
        }
    }
    return -1;
}

int fat_wclus(int f) {
    int c;
    if (file_clus[f] == 0) {
        c = fat_alloc();
        if (c < 0)
            return -1;
        file_clus[f] = c;
        wr16(fat_dirent(file_dir[f]) + 26, c);
        disk_mark();
    } else if (file_off[f] % clus_size == 0 && file_off[f] > 0) {
        c = fat_next(file_clus[f]);
        if (c >= 0xFF8) {
            c = fat_alloc();
            if (c < 0)
                return -1;
            fat_set(file_clus[f], c);
        }
        file_clus[f] = c;
    }
    return file_clus[f];
}

int fat_write(int f, char *buf, int len) {
    int n;
    int pos;
    int k;
    char *s;
    n = 0;
    while (n < len) {
        if (fat_wclus(f) < 0)
            break;
        pos = file_off[f] % clus_size;
        s = disk_sector(data_start + (file_clus[f] - 2) * clus_size / SECTOR + pos / SECTOR);
        k = pos % SECTOR;
        while (k < SECTOR && n < len) {
            s[k] = buf[n];
            k++;
            n++;
            file_off[f] = file_off[f] + 1;
        }
        disk_mark();
    }
    if (file_off[f] > file_size[f]) {
        file_size[f] = file_off[f];
        wr32(fat_dirent(file_dir[f]) + 28, file_size[f]);
        disk_mark();
    }
    disk_sync();
    return n;
}

int fat_read(int f, char *buf, int len) {
    int n;
    int pos;
    int k;
    char *s;
    n = 0;
    while (n < len && file_off[f] < file_size[f]) {
        pos = file_off[f] % clus_size;
        if (pos == 0 && file_off[f] > 0)
            file_clus[f] = fat_next(file_clus[f]);
        s = disk_sector(data_start + (file_clus[f] - 2) * clus_size / SECTOR + pos / SECTOR);
        k = pos % SECTOR;
        while (k < SECTOR && n < len && file_off[f] < file_size[f]) {
            buf[n] = s[k];
            k++;
            n++;
            file_off[f] = file_off[f] + 1;
        }
    }
    return n;
}

void fat_free(int c) {
  int next;
  while (c >= 2 && c < 0xFF8) {
    next = fat_next(c);
    fat_set(c, 0);
    c = next;
  }
}

int fat_unlink() {
  int i;
  int c;
  int next;
  char *e;
  to83();
  for (i = 0; i < root_count; i++) {
    e = fat_dirent(i);
    if (e[0] == 0)
      return -1;
    if (e[0] !=  0xE5 && (e[11] & 0x18) == 0 && name_match(e)) {
      for (c = 0; c < NFILE; c++) {
        if (file_ref[c] > 0 && file_type[c] == F_FAT && file_dir[c] == i)
            return -1;
      }
      c = rd16(e + 26);
      fat_free(c);
      e = fat_dirent(i);
      e[0] = 0xE5;
      disk_mark();
      disk_sync();
      return 0;
    }
  }
  return -1;
}
