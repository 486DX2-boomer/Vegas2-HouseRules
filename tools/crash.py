"""Reads a crash dump written by a debug build of the mod (src/Features/CrashDumps.h).

    python tools/crash.py               the newest dump
    python tools/crash.py list          every dump, one line each
    python tools/crash.py DUMP          that one
    python tools/crash.py [DUMP] all    every thread's stack, not only the crashed one's

Prints the crash's text file, the registers and the stack's return addresses, as module+RVA. The mod's own
addresses get names if dinput8.pdb in the game folder is from the same build. The stack is scanned for addresses
that follow a call, so it can show leftovers of calls that already returned.
"""
import ctypes, glob, os, re, struct, sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import hr

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
EXE_IMAGE = os.path.join(ROOT, "re", "bin", "R6Vegas2_Game_steam.bin")  # the exe's code, decrypted
REGISTERS = ("edi", "esi", "ebx", "edx", "ecx", "eax", "ebp", "eip", "cs", "eflags", "esp")  # CONTEXT +0x9C


class Dump:
    def __init__(self, path):
        d = self.d = open(path, "rb").read()
        if d[:4] != b"MDMP":
            sys.exit("%s isn't a complete dump" % path)
        count, directory = struct.unpack_from("<II", d, 8)
        streams = {}
        for i in range(count):
            kind, size, at = struct.unpack_from("<III", d, directory + 12 * i)
            streams[kind] = at
        self.modules = []
        at = streams[4]
        for i in range(struct.unpack_from("<I", d, at)[0]):
            base, size, _, stamp, name = struct.unpack_from("<QIIII", d, at + 4 + 108 * i)
            n = struct.unpack_from("<I", d, name)[0]
            self.modules.append((base, size, stamp, d[name + 4:name + 4 + n].decode("utf-16le")))
        self.memory = []
        at = streams[5]
        for i in range(struct.unpack_from("<I", d, at)[0]):
            self.memory.append(struct.unpack_from("<QII", d, at + 4 + 16 * i))
        self.threads = {}
        at = streams[3]
        for i in range(struct.unpack_from("<I", d, at)[0]):
            tid, _, _, _, _, stack, stack_size, stack_at, _, context = struct.unpack_from("<IIIIQQIIII", d, at + 4 + 48 * i)
            if not stack_at:  # it's part of a larger range in the memory list
                for start, size, memory_at in self.memory:
                    if start <= stack < start + size:
                        stack_at = memory_at + stack - start
            self.threads[tid] = (stack, d[stack_at:stack_at + stack_size] if stack_at else b"", context)
        self.crashed, self.context = None, None
        if 6 in streams:
            at = streams[6]
            self.crashed = struct.unpack_from("<I", d, at)[0]
            self.context = struct.unpack_from("<II", d, at + 160)[1]
        else:
            m = re.search(r"thread (\d+)", text_of(path))
            self.crashed = int(m.group(1)) if m else None

    def registers(self, at):
        return dict(zip(REGISTERS, struct.unpack_from("<11I", self.d, at + 0x9C)))

    def module(self, address):
        for m in self.modules:
            if m[0] <= address < m[0] + m[1]:
                return m


class Code:
    """Code bytes and, for the mod, function names."""

    def __init__(self, dump):
        self.dump, self.images, self.symbols = dump, {}, None

    def image(self, module):
        """The module's file as it's laid out in memory, or None."""
        base, size, stamp, path = module
        if path not in self.images:
            exe = os.path.basename(path).lower() == hr.EXE.lower()
            file = EXE_IMAGE if exe else re.sub(r"(?i)\\system32\\", lambda m: r"\SysWOW64" + "\\", path)
            image = None
            if os.path.exists(file):
                f = open(file, "rb").read()
                pe = struct.unpack_from("<I", f, 0x3C)[0]
                if struct.unpack_from("<I", f, pe + 8)[0] == stamp:
                    image = bytearray(size)
                    sections, optional = struct.unpack_from("<H", f, pe + 6)[0], struct.unpack_from("<H", f, pe + 20)[0]
                    for i in range(sections):
                        _, vsize, rva, raw, at = struct.unpack_from("<8s4I", f, pe + 24 + optional + 40 * i)
                        part = f[at:at + min(raw, vsize)]
                        image[rva:rva + len(part)] = part
            self.images[path] = image
        return self.images[path]

    def follows_call(self, address):
        module = self.dump.module(address)
        image = module and self.image(module)
        if not image:
            return False
        r = address - module[0]
        if r < 8:
            return False
        if image[r - 5] == 0xE8:
            return True
        return any(image[r - n] == 0xFF and (image[r - n + 1] >> 3) & 7 == 2 for n in (2, 3, 4, 6, 7))

    def name(self, address):
        module = self.dump.module(address)
        if not module:
            return "%08X" % address
        out = "%s+%X" % (os.path.basename(module[3]), address - module[0])
        if module[3].lower().endswith("binaries\\dinput8.dll") and self.image(module):
            out += self.symbol(module, address)
        return out

    def symbol(self, module, address):
        if self.symbols is None:
            self.symbols = ctypes.WinDLL("dbghelp")
            self.symbols.SymInitialize.argtypes = [ctypes.c_void_p, ctypes.c_char_p, ctypes.c_int]
            self.symbols.SymLoadModuleEx.argtypes = [ctypes.c_void_p, ctypes.c_void_p, ctypes.c_char_p, ctypes.c_char_p,
                                                     ctypes.c_uint64, ctypes.c_uint32, ctypes.c_void_p, ctypes.c_uint32]
            self.symbols.SymFromAddr.argtypes = [ctypes.c_void_p, ctypes.c_uint64, ctypes.c_void_p, ctypes.c_void_p]
            self.symbols.SymInitialize(1, os.path.dirname(module[3]).encode("mbcs"), 0)
            self.symbols.SymLoadModuleEx(1, None, module[3].encode("mbcs"), None, module[0], module[1], None, 0)
        info = ctypes.create_string_buffer(88 + 512)
        struct.pack_into("<II", info, 0, 88, 0)
        struct.pack_into("<I", info, 80, 500)
        offset = ctypes.c_uint64()
        if not self.symbols.SymFromAddr(1, address, ctypes.byref(offset), info):
            return ""
        return " %s+%X" % (info.raw[84:].split(b"\0")[0].decode("latin1"), offset.value)


def text_of(path):
    path = os.path.splitext(path)[0] + ".txt"
    return open(path, encoding="utf-8", errors="replace").read() if os.path.exists(path) else ""


def show_thread(dump, code, tid, context, limit):
    r = dump.registers(context)
    print("thread %d%s: at %s" % (tid, " (crashed)" if tid == dump.crashed else "", code.name(r["eip"])))
    base, stack, _ = dump.threads.get(tid, (0, b"", 0))
    start = max(0, r["esp"] - base) & ~3
    shown = 0
    for at in range(start, len(stack) - 3, 4):
        value = struct.unpack_from("<I", stack, at)[0]
        if value >= 0x10000 and code.follows_call(value):
            print("  %08X  %s" % (base + at, code.name(value)))
            shown += 1
            if shown == limit:
                print("  ...")
                break


def main():
    args = sys.argv[1:]
    every = "all" in args
    args = [a for a in args if a != "all"]
    dumps = sorted(glob.glob(os.path.join(hr.game_dir(), "Binaries", "CrashDumps", "crash_*.dmp")))
    if args == ["list"]:
        for path in dumps:
            print("%5.1f MB  %s" % (os.path.getsize(path) / 1e6, (text_of(path).splitlines() or [os.path.basename(path)])[0]))
        return
    if not args and not dumps:
        sys.exit("no crash dumps")
    path = args[0] if args else dumps[-1]
    print(path)
    print(text_of(path))
    dump = Dump(path)
    code = Code(dump)
    if dump.crashed in dump.threads:
        show_thread(dump, code, dump.crashed, dump.context or dump.threads[dump.crashed][2], 60)
    if every:
        for tid, (_, _, context) in dump.threads.items():
            if tid != dump.crashed:
                show_thread(dump, code, tid, context, 25)


if __name__ == "__main__":
    main()
