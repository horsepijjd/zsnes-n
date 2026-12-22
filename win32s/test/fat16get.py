"""Copies files out of a raw FAT16 disk image (MBR + one partition) without mounting it.
Usage: python fat16get.py image.img DIR PATTERN outdir   (DIR like ZW; PATTERN like *.LOG)"""
import sys, struct, fnmatch, os

img, d, pattern, out = sys.argv[1:5]
f = open(img, 'rb')
mbr = f.read(512)
start = struct.unpack('<I', mbr[0x1BE + 8:0x1BE + 12])[0] if mbr[510:512] == b'\x55\xaa' and mbr[0x1BE + 4] != 0 else 0
f.seek(start * 512)
bs = f.read(512)
bps, spc, rsv, nfat, rootent = struct.unpack('<HBHBH', bs[11:19])
fatsz = struct.unpack('<H', bs[22:24])[0]
base = start * 512
fat = None
f.seek(base + rsv * bps)
fat = f.read(fatsz * bps)
root = base + (rsv + nfat * fatsz) * bps
data = root + rootent * 32
csz = bps * spc

def chain(c):
    while 2 <= c < 0xFFF8:
        yield c
        c = struct.unpack('<H', fat[c * 2:c * 2 + 2])[0]

def read_cluster_chain(c):
    out = bytearray()
    for k in chain(c):
        f.seek(data + (k - 2) * csz)
        out += f.read(csz)
    return bytes(out)

def entries(raw):
    for i in range(0, len(raw), 32):
        e = raw[i:i + 32]
        if e[0] == 0: break
        if e[0] == 0xE5 or e[11] == 0x0F: continue
        name = e[:8].decode('latin-1').rstrip()
        ext = e[8:11].decode('latin-1').rstrip()
        full = name + ('.' + ext if ext else '')
        yield full, e[11], struct.unpack('<H', e[26:28])[0], struct.unpack('<I', e[28:32])[0]

f.seek(root)
rootraw = f.read(rootent * 32)
cur = rootraw
for part in [p for p in d.split('\\') if p]:
    found = None
    for n, a, c, s in entries(cur):
        if n.upper() == part.upper() and a & 0x10: found = c
    if found is None:
        print('directory not found', part); sys.exit(1)
    cur = read_cluster_chain(found)
os.makedirs(out, exist_ok=True)
for n, a, c, s in entries(cur):
    if a & 0x10 or not fnmatch.fnmatch(n.upper(), pattern.upper()): continue
    open(os.path.join(out, n), 'wb').write(read_cluster_chain(c)[:s])
    print('got', n, s)

