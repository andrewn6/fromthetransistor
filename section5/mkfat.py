import sys, os, struct 

SECTORS = 512
FAT_SECTORS = 2 
ROOT_ENTRIES = 64
DATA_START = 1 + 2 * FAT_SECTORS + ROOT_ENTRIES * 32 // 512

def name83(path):
    base, ext = os.path.splitext(os.path.basename(path).upper())
    return base[:8].ljust(8).encode() + ext[1:4].ljust(3).encode()

def set_fat(fat, c, v):
    off = c + c // 2
    if c & 1:
        fat[off] = (fat[off] & 0x0F) | ((v << 4) & 0xF0)
        fat[off + 1] = (v >> 4) & 0xFF
    else:
        fat[off] = v & 0xFF
        fat[off + 1] = (fat[off + 1] & 0xF0) | ((v >> 8) & 0x0F)

def main():
    out, files = sys.argv[1], sys.argv[2:]
    img = bytearray(SECTORS * 512)
    fat = bytearray(FAT_SECTORS * 512)
    root = bytearray(ROOT_ENTRIES * 32)
    set_fat(fat, 0, 0xFF8)
    set_fat(fat, 1, 0xFFF)

    clus = 2
    for i, path in enumerate(files):
        with open(path, "rb") as f:
            data = f.read()
        n = (len(data) + 511) // 512 
        start = clus if n else 0 
        for k in range(n):
            sec = DATA_START + clus - 2
            if sec >= SECTORS:
                sys.exit("mkfat: disk full")
            set_fat(fat, clus, clus + 1 if k < n - 1 else 0xFFF)
            img[sec * 512:sec * 512 + 512] = data[k * 512:(k + 1) * 512].ljust(512, b"\0")
            clus += 1
        root[i * 32:i * 32 + 32] = struct.pack("<11sB10sHHHI", name83(path), 0x20, b"", 0, 0, start, len(data))

    img[0:32] = struct.pack("<3s8sHBHBHHBHHHI", b"\xEB\x3C\x90", b"FTTOS   ",
                            512, 1, 1, 2, ROOT_ENTRIES, SECTORS, 0xF8, FAT_SECTORS, 1, 1, 0)

    img[510:512] = b"\x55\xAA"
    for k in range(2):
        off = (1 + k * FAT_SECTORS) * 512
        img[off:off + len(fat)] = fat 
    off = (1 + 2 * FAT_SECTORS) * 512
    img[off:off + len(root)] = root 

    with open(out, "wb") as f:
        f.write(img)

    print(f"{out}: {len(files)} files, {clus - 2} clusters used" )
main()