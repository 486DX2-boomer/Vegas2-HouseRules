"""Minimal reader for R6V2's uncompressed UE3 packages (file version 241, licensee 71).

Layout worked out from the files themselves:
  header @0x14: NameCount, NameOffset, ExportCount, ExportOffset, ImportCount, ImportOffset
  name:   u8 length + ASCII (no terminator, no flags)
  import: ClassPackage, ClassName, Outer, ObjectName            (4 x i32)
  export: Class, Super, Outer, Name, ?, ?, Flags, Size, Offset, ComponentCount (10 x i32)
          followed by ComponentCount x 8 bytes
  names in exports/imports: low 19 bits = name index, high bits = instance number + 1
Object references: 0 = none, >0 = export[i-1], <0 = import[-i-1].

usage: python upk.py PACKAGE NAME_REGEX   -> lists matching objects with class and owner
"""
import re
import struct
import sys


class Package:
    def __init__(self, path):
        d = self.d = open(path, 'rb').read()
        nc, no, ec, eo, ic, io = struct.unpack_from('<6I', d, 0x14)
        self.names = []
        o = no
        for _ in range(nc):
            n = d[o]
            self.names.append(d[o + 1:o + 1 + n].decode('latin-1'))
            o += 1 + n
        self.imports = [struct.unpack_from('<4i', d, io + i * 16) for i in range(ic)]
        self.exports = []
        o = eo
        for _ in range(ec):
            e = struct.unpack_from('<10i', d, o)
            self.exports.append(e)
            o += 40 + e[9] * 8

    def name(self, v):
        n = self.names[v & 0x7FFFF]
        number = (v & 0xFFFFFFFF) >> 19
        return '%s_%d' % (n, number - 1) if number else n

    def obj_name(self, ref):
        if ref > 0:
            return self.name(self.exports[ref - 1][3])
        if ref < 0:
            return self.name(self.imports[-ref - 1][3])
        return ''

    def class_name(self, ref):
        if ref > 0:
            return self.obj_name(self.exports[ref - 1][0]) or 'Class'
        if ref < 0:
            return self.name(self.imports[-ref - 1][1])
        return ''

    def outer(self, ref):
        if ref > 0:
            return self.exports[ref - 1][2]
        if ref < 0:
            return self.imports[-ref - 1][2]
        return 0

    def path(self, ref):
        parts = []
        while ref:
            parts.append(self.obj_name(ref))
            ref = self.outer(ref)
        return '.'.join(reversed(parts))

    def find(self, pattern):
        rx = re.compile(pattern)
        for i, e in enumerate(self.exports):
            if rx.search(self.name(e[3])):
                yield i + 1


if __name__ == '__main__':
    p = Package(sys.argv[1])
    for ref in p.find(sys.argv[2]):
        e = p.exports[ref - 1]
        print('%-16s %-60s size=%d off=0x%x' % (p.class_name(ref), p.path(ref), e[7], e[8]))
