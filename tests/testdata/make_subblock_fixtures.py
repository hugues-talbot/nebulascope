#!/usr/bin/env python3
# Regenerate the compression-subblock test fixtures (sub_*.xisf).
#
# PixInsight 1.9.6 (XISF specification, Revision 2, October 2026) writes a
# compressed data block as independent subblocks of 4 MiB, listed by the
# `subblocks="c1,u1:c2,u2:..."` attribute, and stores a subblock that does not
# shrink UNCOMPRESSED, with equal compressed and uncompressed lengths. A
# reader that decompresses every subblock fails on those files.
#
# A real 1.9.6 file with subblocks is larger than 4 MiB, too big for a test
# fixture. These fixtures hold the pixels of pi_f32_plain.xisf (written by
# PixInsight) re-encoded the same way with a subblock size of 4096 bytes:
# byte shuffling over the whole block, then one subblock at a time. The low
# mantissa bytes of real pixel data do not compress, so stored subblocks
# appear naturally, as in the real files.
#
#   sub_zstd_sh.xisf  zstd+sh, needs the `zstd` command-line tool to rebuild
#   sub_zlib_sh.xisf  zlib+sh
#
# The script prints how many subblocks of each kind each fixture holds.
import os, re, struct, subprocess, zlib

HERE = os.path.dirname(os.path.abspath(__file__))
SUB = 4096
ITEM = 4

def read_reference():
    with open(os.path.join(HERE, 'pi_f32_plain.xisf'), 'rb') as f:
        assert f.read(8) == b'XISF0100'
        n = struct.unpack('<I', f.read(4))[0]
        f.read(4)
        xml = f.read(n).decode('utf-8')
        attrs = dict(re.findall(r'(\w+)="([^"]*)"', re.search(r'<Image\b([^>]*)>', xml).group(1)))
        assert attrs['sampleFormat'] == 'Float32' and 'compression' not in attrs
        _, pos, size = attrs['location'].split(':')
        f.seek(int(pos))
        return attrs['geometry'], f.read(int(size))

def shuffle(data, item):
    n = len(data) // item
    return b''.join(data[k::item][:n] for k in range(item)) + data[n * item:]

def zstd(chunk):
    return subprocess.run(['zstd', '-3', '-c', '--no-check'], input=chunk,
                          capture_output=True, check=True).stdout

def write_fixture(name, codec, compress, geometry, pixels):
    shuffled = shuffle(pixels, ITEM)
    blocks, pairs = [], []
    for off in range(0, len(shuffled), SUB):
        chunk = shuffled[off:off + SUB]
        packed = compress(chunk)
        if len(packed) >= len(chunk):       # Revision 2: store it uncompressed
            packed = chunk
        blocks.append(packed)
        pairs.append((len(packed), len(chunk)))
    body = b''.join(blocks)
    data_off = 4096
    xml = (f'<?xml version="1.0" encoding="UTF-8"?>'
           f'<xisf version="1.0" xmlns="http://www.pixinsight.com/xisf">'
           f'<Image geometry="{geometry}" sampleFormat="Float32" bounds="0:1" '
           f'colorSpace="RGB" location="attachment:{data_off}:{len(body)}" '
           f'compression="{codec}:{len(pixels)}:{ITEM}" '
           f'subblocks="{":".join(f"{c},{u}" for c, u in pairs)}"/>'
           f'</xisf>').encode()
    pad = data_off - 16 - len(xml)
    assert pad >= 0, "XML too large for the 4096-byte header block"
    with open(os.path.join(HERE, name), 'wb') as f:
        f.write(b'XISF0100')
        f.write(struct.pack('<I', data_off - 16))
        f.write(b'\x00' * 4)
        f.write(xml + b' ' * pad)
        f.write(body)
    stored = sum(1 for c, u in pairs if c == u)
    print(f'{name}: {len(pairs)} subblocks, {stored} stored uncompressed, '
          f'{len(pairs) - stored} compressed, {len(body)} of {len(pixels)} bytes')

if __name__ == '__main__':
    geometry, pixels = read_reference()
    write_fixture('sub_zstd_sh.xisf', 'zstd+sh', zstd, geometry, pixels)
    write_fixture('sub_zlib_sh.xisf', 'zlib+sh', lambda c: zlib.compress(c, 6), geometry, pixels)
