"""Disassemble a VA range of the analysis exe: python dis.py EXE START [COUNT|END]"""
import sys
import capstone
import os; sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from pe import PE


def disasm(p, start, end=None, count=None):
    md = capstone.Cs(capstone.CS_ARCH_X86, capstone.CS_MODE_32)
    o = p.va2off(start)
    code = p.d[o:o + (end - start if end else 16 * (count or 64))]
    out = []
    for ins in md.disasm(code, start):
        if end and ins.address >= end:
            break
        out.append(ins)
        if count and len(out) >= count:
            break
    return out


if __name__ == '__main__':
    p = PE(sys.argv[1])
    a = int(sys.argv[2], 16)
    b = int(sys.argv[3], 16) if len(sys.argv) > 3 else None
    kw = {'end': b} if b and b > a else {'count': b or 64}
    for i in disasm(p, a, **kw):
        print('%08x  %-24s %s %s' % (i.address, i.bytes.hex(), i.mnemonic, i.op_str))
