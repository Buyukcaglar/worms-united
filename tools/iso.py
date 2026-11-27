"""Read an ISO 9660 image kept as raw 2352-byte sectors (MODE1/2352, as in a BIN/CUE pair) or as 2048-byte sectors.

    python tools/iso.py IMAGE            list the files
    python tools/iso.py IMAGE OUT_DIR    extract them
"""
import os
import struct
import sys


class Iso:
    def __init__(self, path):
        self.f = open(path, 'rb')
        head = self.f.read(16)
        self.raw = head[:12] == b'\x00' + b'\xff' * 10 + b'\x00'
        self.ssize, self.skip = (2352, 16) if self.raw else (2048, 0)
        pvd = self.sector(16)
        if pvd[1:6] != b'CD001':
            raise ValueError('not an ISO 9660 image')
        self.root = self.record(pvd[156:190])

    def sector(self, n):
        self.f.seek(n * self.ssize + self.skip)
        return self.f.read(2048)

    def read(self, lba, size):
        out = bytearray()
        while len(out) < size:
            out += self.sector(lba)
            lba += 1
        return bytes(out[:size])

    @staticmethod
    def record(r):
        lba, size = struct.unpack_from('<I', r, 2)[0], struct.unpack_from('<I', r, 10)[0]
        name = r[33:33 + r[32]].decode('ascii', 'replace')
        return {'lba': lba, 'size': size, 'dir': bool(r[25] & 2), 'name': name.split(';')[0].rstrip('.')}

    def listdir(self, d):
        data = self.read(d['lba'], d['size'])
        i = 0
        while i < len(data):
            n = data[i]
            if n == 0:
                i = (i // 2048 + 1) * 2048
                continue
            r = self.record(data[i:i + n])
            if data[i + 32] != 1 or data[i + 33] not in (0, 1):
                yield r
            i += n

    def walk(self, d=None, prefix=''):
        for r in self.listdir(d or self.root):
            p = prefix + r['name']
            if r['dir']:
                yield from self.walk(r, p + '/')
            else:
                yield p, r


if __name__ == '__main__':
    iso = Iso(sys.argv[1])
    for p, r in iso.walk():
        if len(sys.argv) > 2:
            out = os.path.join(sys.argv[2], p)
            os.makedirs(os.path.dirname(out), exist_ok=True)
            with open(out, 'wb') as f:
                f.write(iso.read(r['lba'], r['size']))
        else:
            print(f"{r['size']:10d} {r['lba']:7d} {p}")
