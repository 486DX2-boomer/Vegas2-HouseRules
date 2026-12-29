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

    def properties(self, ref):
        """The tagged properties saved with an object, as {name: value}. Only values that differ from
        the defaults are saved. Struct arrays (and static arrays, by index) come out as lists of
        dicts; other arrays as a list of ints."""
        e = self.exports[ref - 1]
        o = e[8]
        if e[6] & 0x02000000:  # RF_HasStack
            raise ValueError('has a state frame')
        return self._tags(o, o + e[7])[0]

    def _tags(self, o, end):
        """Properties from offset o up to the None that closes them, and the offset after it."""
        out = {}
        while True:
            n, = struct.unpack_from('<I', self.d, o)
            if n & 0x7FFFF >= len(self.names):
                raise ValueError('not a property at 0x%x' % o)
            name = self.name(n)
            o += 4
            if name == 'None':
                return out, o
            kind, size, index = struct.unpack_from('<Iii', self.d, o)
            o += 12
            kind = self.name(kind)
            if not kind.endswith('Property') or size < 0 or o + size > end:
                raise ValueError('not a property at 0x%x' % o)
            if kind == 'StructProperty':
                struct_name = self.name(struct.unpack_from('<I', self.d, o)[0])
                o += 4
            data = self.d[o:o + size]
            if kind == 'BoolProperty':
                value = bool(struct.unpack_from('<I', self.d, o)[0])
                o += 4
            elif kind == 'IntProperty':
                value, = struct.unpack('<i', data)
            elif kind == 'FloatProperty':
                value = float('%.6g' % struct.unpack('<f', data)[0])
            elif kind == 'ByteProperty':
                value = data[0]
            elif kind == 'NameProperty':
                value = self.name(struct.unpack('<I', data)[0])
            elif kind == 'StrProperty':
                value = data[4:].rstrip(b'\0').decode('latin-1')
            elif kind in ('ObjectProperty', 'ClassProperty', 'ComponentProperty'):
                value = self.path(struct.unpack('<i', data)[0])
            elif kind == 'StructProperty':
                try:
                    value = self._tags(o, o + size)[0]
                except (ValueError, struct.error):  # Vector and the like are saved without tags
                    value = (struct_name, data.hex())
            elif kind == 'ArrayProperty':
                value = self._array(o, size)
            else:
                value = data.hex()
            o += size
            if index or name in out:
                if not isinstance(out.get(name), dict) or '#' not in out[name]:
                    out[name] = {'#': 'by index', 0: out.get(name)}
                out[name][index] = value
            else:
                out[name] = value

    def _array(self, o, size):
        count, = struct.unpack_from('<i', self.d, o)
        at, end, out = o + 4, o + size, []
        try:
            for _ in range(count):
                item, at = self._tags(at, end)
                out.append(item)
            if at == end:
                return out
        except (ValueError, struct.error):
            pass
        return list(struct.unpack_from('<%di' % ((size - 4) // 4), self.d, o + 4))

    def enum(self, name):
        """The names of an enum's values, in order."""
        for ref in self.find('^%s$' % re.escape(name)):
            if self.class_name(ref) == 'Enum':
                e = self.exports[ref - 1]
                d = self.d[e[8]:e[8] + e[7]]
                # after the object and field headers: a count, then the names, up to the end
                for start in range(0, len(d) - 4, 4):
                    n, = struct.unpack_from('<I', d, start)
                    if n and start + 4 + n * 4 == len(d):
                        return [self.name(v) for v in struct.unpack_from('<%dI' % n, d, start + 4)]


if __name__ == '__main__':
    p = Package(sys.argv[1])
    for ref in p.find(sys.argv[2]):
        e = p.exports[ref - 1]
        print('%-16s %-60s size=%d off=0x%x' % (p.class_name(ref), p.path(ref), e[7], e[8]))
