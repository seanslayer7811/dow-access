"""py exports.py <dll> [regex]  -> list exported names (and imports with --imports)."""
import re
import struct
import sys


def load(path):
    d = open(path, "rb").read()
    pe = struct.unpack_from("<I", d, 0x3C)[0]
    nsec = struct.unpack_from("<H", d, pe + 6)[0]
    optsz = struct.unpack_from("<H", d, pe + 20)[0]
    opt = pe + 24
    magic = struct.unpack_from("<H", d, opt)[0]
    ddir = opt + (112 if magic == 0x20B else 96)
    secs = []
    off = opt + optsz
    for _ in range(nsec):
        vsz, va, rsz, raw = struct.unpack_from("<IIII", d, off + 8)
        secs.append((va, vsz, raw, rsz))
        off += 40

    def r2o(rva):
        for va, vsz, raw, rsz in secs:
            if va <= rva < va + max(vsz, rsz):
                return raw + rva - va
        return None

    def cstr(rva):
        o = r2o(rva)
        return d[o:d.index(b"\0", o)].decode("latin1")

    return d, ddir, r2o, cstr, magic


def exports(path):
    d, ddir, r2o, cstr, _ = load(path)
    erva = struct.unpack_from("<I", d, ddir)[0]
    if not erva:
        return []
    o = r2o(erva)
    n_names, afuncs, anames, aords = struct.unpack_from("<IIII", d, o + 24)
    out = []
    for i in range(n_names):
        nrva = struct.unpack_from("<I", d, r2o(anames) + 4 * i)[0]
        out.append(cstr(nrva))
    return out


def imports(path):
    d, ddir, r2o, cstr, magic = load(path)
    irva = struct.unpack_from("<I", d, ddir + 8)[0]
    o = r2o(irva)
    res = {}
    while True:
        oft, _, _, name, ft = struct.unpack_from("<IIIII", d, o)
        if not name:
            break
        dll = cstr(name)
        names = []
        t = r2o(oft or ft)
        step = 8 if magic == 0x20B else 4
        while True:
            v = struct.unpack_from("<Q" if step == 8 else "<I", d, t)[0]
            if not v:
                break
            if v >> (63 if step == 8 else 31):
                names.append("#%d" % (v & 0xFFFF))
            else:
                names.append(cstr((v & 0x7FFFFFFF) + 2))
            t += step
        res[dll] = names
        o += 20
    return res


if __name__ == "__main__":
    path = sys.argv[1]
    if "--imports" in sys.argv:
        rx = re.compile(sys.argv[3]) if len(sys.argv) > 3 else None
        for dll, names in imports(path).items():
            sel = [n for n in names if not rx or rx.search(n)]
            print("%s (%d)" % (dll, len(names)))
            for n in sel:
                print("   ", n)
    else:
        rx = re.compile(sys.argv[2]) if len(sys.argv) > 2 else None
        ex = exports(path)
        print("# %d exports" % len(ex))
        for n in ex:
            if not rx or rx.search(n):
                print(n)
