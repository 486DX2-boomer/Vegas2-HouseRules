"""Tiny PE helper for static analysis of the game exe (32-bit)."""
import struct


class PE:
    def __init__(self, path):
        self.d = open(path, 'rb').read()
        d = self.d
        pe = struct.unpack_from('<I', d, 0x3c)[0]
        n = struct.unpack_from('<H', d, pe + 6)[0]
        osz = struct.unpack_from('<H', d, pe + 20)[0]
        self.base = struct.unpack_from('<I', d, pe + 24 + 28)[0]
        self.secs = []
        for i in range(n):
            o = pe + 24 + osz + i * 40
            name = d[o:o + 8].rstrip(b'\0').decode()
            vs, va, rs, ro = struct.unpack_from('<IIII', d, o + 8)
            self.secs.append((name, va, vs, ro, rs))

    def sec(self, name):
        return next(s for s in self.secs if s[0] == name)

    def off2va(self, off):
        for _, va, vs, ro, rs in self.secs:
            if ro <= off < ro + rs:
                return self.base + va + off - ro

    def va2off(self, v):
        rva = v - self.base
        for _, va, vs, ro, rs in self.secs:
            if va <= rva < va + rs:
                return rva - va + ro

    def find_all(self, needle, start=0, end=None):
        out, i = [], self.d.find(needle, start)
        while i != -1 and (end is None or i < end):
            out.append(i)
            i = self.d.find(needle, i + 1)
        return out

    def xrefs(self, va):
        """Offsets in .text containing the 32-bit absolute address va."""
        _, tva, tvs, tro, trs = self.sec('.text')
        return self.find_all(struct.pack('<I', va), tro, tro + trs)
