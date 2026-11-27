"""Run with Python 3 and either MSVC or a Unix C compiler."""
import gzip
import os
import random
import struct
import subprocess
import tempfile
import zipfile
import zlib
from pathlib import Path

root = Path(__file__).resolve().parent
src = root.parent / 'zsnes-1.36' / 'src' / 'zip'
data = b'\x89' * 32768
rng = random.Random(137)
data += bytes(bytearray(rng.getrandbits(8) for _ in range(32768)))
patch = b'PATCH' + b'\0\0\1\0\1XEOF'
with tempfile.TemporaryDirectory() as tmp:
    tmp = Path(tmp)
    exe = tmp / 'reader.exe'
    sources = [str(root/'tests'/'reader.c'), str(src/'romarchive.c'), str(src/'rominflate.c')]
    compiler = ['cl', '/nologo', '/O2', '/MT', '/Fe' + str(exe)] if os.name == 'nt' else [
        os.environ.get('CC', 'cc'), '-std=gnu89', '-O2', '-o', str(exe)]
    subprocess.check_call(compiler+sources, cwd=str(tmp))

    def check(kind, name, expected):
        output = tmp / 'output'
        result = subprocess.run([str(exe), kind, str(tmp/name), str(output)])
        if expected is None:
            assert result.returncode == 1, (kind, name, result.returncode)
        else:
            assert result.returncode == 0 and output.read_bytes() == expected, (kind, name)

    for method in [zipfile.ZIP_STORED, zipfile.ZIP_DEFLATED]:
        with zipfile.ZipFile(str(tmp/'parts.zip'), 'w', method) as archive:
            archive.comment = b'netplay'
            archive.writestr('notes.txt', b'test')
            archive.writestr('game/cart.2', bytes(512) + data[32768:])
            archive.writestr('game/cart.ips', patch)
            archive.writestr('game/cart.1', data[:32768])
        check('zip', 'parts.zip', data)
        check('ips', 'parts.zip', patch)
    for parts in [('CART.A', 'cart.B'), ('cart.IC7', 'cart.IC3')]:
        with zipfile.ZipFile(str(tmp/'parts.zip'), 'w', zipfile.ZIP_DEFLATED) as archive:
            archive.writestr(parts[1], data[32768:])
            archive.writestr(parts[0], data[:32768])
        check('zip', 'parts.zip', data)
    with zipfile.ZipFile(str(tmp/'largest.zip'), 'w') as archive:
        archive.writestr('small.sfc', data[:32768])
        archive.writestr('full.sfc', data)
    check('zip', 'largest.zip', data)
    with zipfile.ZipFile(str(tmp/'unnamed.zip'), 'w') as archive:
        archive.writestr('cartridge', data)
    check('zip', 'unnamed.zip', data)
    # Cover stored, fixed-Huffman, and dynamic-Huffman DEFLATE blocks.
    for level, strategy in [(0, zlib.Z_DEFAULT_STRATEGY), (6, zlib.Z_FIXED), (9, zlib.Z_DEFAULT_STRATEGY)]:
        enc = zlib.compressobj(level, zlib.DEFLATED, -15, 8, strategy)
        payload = enc.compress(data) + enc.flush()
        packed = b'\x1f\x8b\x08\x00' + bytes(6) + payload + struct.pack('<II', zlib.crc32(data), len(data))
        (tmp/'data.gz').write_bytes(packed)
        check('gzip', 'data.gz', data)
    (tmp/'data.gz').write_bytes(gzip.compress(data)[:-6])
    check('gzip', 'data.gz', None)
print('Passed ZIP member selection, numeric/alphabetic/IC splits, embedded IPS, all three DEFLATE block types and truncated gzip rejection.')
