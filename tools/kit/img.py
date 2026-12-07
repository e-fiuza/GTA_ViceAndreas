"""IMG archive readers: v1 (.img + .dir, as VC uses) and v2 (VER2 header)."""
import struct, os

class Img:
    def __init__(self, path):
        self.path = path
        self.entries = {}
        with open(path, 'rb') as f:
            head = f.read(8)
            if head[:4] == b'VER2':
                n = struct.unpack('<I', head[4:])[0]
                for _ in range(n):
                    off, sz, _, name = struct.unpack('<IHH24s', f.read(32))
                    self._add(name, off, sz)
            else:
                d = os.path.splitext(path)[0] + '.dir'
                data = open(d, 'rb').read()
                for i in range(0, len(data), 32):
                    off, sz, name = struct.unpack_from('<II24s', data, i)
                    self._add(name, off, sz)

    def _add(self, name, off, sz):
        self.entries[name.split(b'\0')[0].decode('latin1').lower()] = (off * 2048, sz * 2048)

    def has(self, name):
        return name.lower() in self.entries

    def read(self, name):
        off, sz = self.entries[name.lower()]
        with open(self.path, 'rb') as f:
            f.seek(off)
            return f.read(sz)
