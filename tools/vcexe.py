"""Helpers to read and disassemble gta-vc.exe (1.0) by virtual address."""
import os, struct, sys
import pefile, capstone

HERE = os.path.dirname(os.path.abspath(__file__))
DEFAULT_EXE = os.path.normpath(os.path.join(HERE, '..', '..', 'gta-vc.exe'))


class Exe:
    def __init__(self, path=DEFAULT_EXE):
        self.path = path
        self.pe = pefile.PE(path, fast_load=True)
        self.base = self.pe.OPTIONAL_HEADER.ImageBase
        self.data = open(path, 'rb').read()
        self.md = capstone.Cs(capstone.CS_ARCH_X86, capstone.CS_MODE_32)
        self.md.detail = False

    def off(self, va):
        return self.pe.get_offset_from_rva(va - self.base)

    def read(self, va, n):
        o = self.off(va)
        return self.data[o:o + n]

    def u32(self, va):
        return struct.unpack('<I', self.read(va, 4))[0]

    def f32(self, va):
        return struct.unpack('<f', self.read(va, 4))[0]

    def dis(self, va, n=16, nbytes=None):
        code = self.read(va, nbytes or n * 8)
        out = []
        for i in self.md.disasm(code, va):
            out.append(i)
            if len(out) >= n:
                break
        return out

    def find(self, pattern, start=None, end=None):
        """pattern: hex string with ?? wildcards. Returns list of VAs (in .text)."""
        toks = pattern.split()
        import re
        rx = b''.join(b'.' if t == '??' else re.escape(bytes([int(t, 16)])) for t in toks)
        rx = re.compile(rx, re.S)
        res = []
        for sec in self.pe.sections:
            s0 = sec.PointerToRawData
            s1 = s0 + sec.SizeOfRawData
            for m in rx.finditer(self.data, s0, s1):
                res.append(self.base + sec.VirtualAddress + (m.start() - s0))
        return res

    def callers(self, target):
        """Find E8 rel32 calls to target."""
        res = []
        for sec in self.pe.sections:
            if not sec.Name.startswith(b'.text'):
                continue
            s0 = sec.PointerToRawData
            buf = self.data[s0:s0 + sec.SizeOfRawData]
            va0 = self.base + sec.VirtualAddress
            i = buf.find(b'\xE8')
            while i != -1:
                if i + 5 <= len(buf):
                    rel = struct.unpack_from('<i', buf, i + 1)[0]
                    if va0 + i + 5 + rel == target:
                        res.append(va0 + i)
                i = buf.find(b'\xE8', i + 1)
        return res


def show(exe, va, n=20):
    for i in exe.dis(va, n):
        print('%08X  %-24s %s %s' % (i.address, i.bytes.hex(' '), i.mnemonic, i.op_str))


if __name__ == '__main__':
    e = Exe(sys.argv[3] if len(sys.argv) > 3 else DEFAULT_EXE)
    show(e, int(sys.argv[1], 16), int(sys.argv[2]) if len(sys.argv) > 2 else 20)
