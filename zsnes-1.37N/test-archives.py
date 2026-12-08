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
deps = root.parent / 'third_party'
zlib_src = deps / 'zlib'
if not (zlib_src / 'zlib.h').is_file():
    raise SystemExit('Initialize zlib 1.4 with git submodule update --init third_party/zlib.')
zlib_sources = (deps / 'zlib-sources.mk').read_text().split('=', 1)[1].split()
data = b'\x89' * 32768
rng = random.Random(137)
data += bytes(bytearray(rng.getrandbits(8) for _ in range(32768)))
patch = b'PATCH' + b'\0\0\1\0\1XEOF'
with tempfile.TemporaryDirectory() as tmp:
    tmp = Path(tmp)
    exe = tmp / 'reader.exe'
    sources = [str(root/'tests'/'reader.c'), str(src/'romarchive.c'), str(src/'zpng.c')]
    sources += [str(zlib_src / name) for name in zlib_sources]
    compiler = (
        ['cl', '/nologo', '/O2', '/MT', '/D__WIN32__', '/I' + str(zlib_src), '/Fe' + str(exe)]
        if os.name == 'nt' else
        [os.environ.get('CC', 'cc'), '-O2', '-DHAVE_UNISTD_H', '-DHAVE_STDARG_H',
         '-I' + str(zlib_src), '-o', str(exe)]
    )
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
    for broken in [
        packed[:-8] + b'\0' + packed[-8:],
        packed[:-4] + struct.pack('<I', len(data) - 1),
        packed[:-4] + struct.pack('<I', len(data) + 1),
        packed[:-8] + struct.pack('<II', 0, len(data)),
    ]:
        (tmp/'data.gz').write_bytes(broken)
        check('gzip', 'data.gz', None)

    for mode, height, first, last in [
        ('rgb', 239, b'\xf8\0\0', b'\0\0\xf8'),
        ('indexed', 224, b'\x13\x78\xfa', b'\x13\x78\xfa'),
    ]:
        subprocess.check_call([str(exe), mode], cwd=tmp)
        png, = tmp.glob('cart.demo*.png')
        image = png.read_bytes()
        png.unlink()
        assert image[:8] == b'\x89PNG\r\n\x1a\n'
        pos = 8
        chunks = {}
        while pos < len(image):
            length, name = struct.unpack_from('>I4s', image, pos)
            payload = image[pos + 8:pos + 8 + length]
            crc, = struct.unpack_from('>I', image, pos + 8 + length)
            assert zlib.crc32(name + payload) == crc
            chunks[name] = payload
            pos += length + 12
        assert list(chunks) == [b'IHDR', b'IDAT', b'IEND']
        assert chunks[b'IHDR'] == struct.pack('>IIBBBBB', 256, height, 8, 2, 0, 0, 0)
        assert chunks[b'IEND'] == b''
        stride = 1 + 256 * 3
        rows = zlib.decompress(chunks[b'IDAT'])
        assert len(rows) == stride * height and rows[::stride] == bytes(height)
        assert rows[1:4] == first and rows[-3:] == last
print('Passed zlib 1.4 ZIP and gzip regressions and RGB and indexed PNG screenshot checks.')
