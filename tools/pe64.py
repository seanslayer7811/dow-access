r"""Static analysis helpers for the 64-bit Dawn of War DE DLLs.

py pe64.py <dll> exp <regex> [n]   disassemble exports matching regex (n instructions each)
py pe64.py <dll> dis <rva hex> [n]  disassemble at an RVA
py pe64.py <dll> imp <regex>        imports matching regex with their IAT RVAs
"""
import re
import struct
import sys

import capstone

GAME = r"C:\Program Files (x86)\Steam\steamapps\common\Dawn of War Definitive Edition"


class PE:
    def __init__(self, path):
        if "\\" not in path:
            path = GAME + "\\" + path
        self.data = d = open(path, "rb").read()
        pe = struct.unpack_from("<I", d, 0x3C)[0]
        nsec = struct.unpack_from("<H", d, pe + 6)[0]
        optsz = struct.unpack_from("<H", d, pe + 20)[0]
        opt = pe + 24
        self.base = struct.unpack_from("<Q", d, opt + 24)[0]
        self.ddir = opt + 112
        self.secs = []
        off = opt + optsz
        for _ in range(nsec):
            name = d[off:off + 8].rstrip(b"\0").decode()
            vsz, va, rsz, raw = struct.unpack_from("<IIII", d, off + 8)
            self.secs.append((name, va, vsz, raw, rsz))
            off += 40
        self.md = capstone.Cs(capstone.CS_ARCH_X86, capstone.CS_MODE_64)
        self._exp = None
        self._imp = None

    def off(self, rva):
        for name, va, vsz, raw, rsz in self.secs:
            if va <= rva < va + max(vsz, rsz):
                return raw + rva - va if rva - va < rsz else None
        return None

    def cstr(self, rva):
        o = self.off(rva)
        return self.data[o:self.data.index(b"\0", o)].decode("latin1")

    def exports(self):
        if self._exp is None:
            d = self.data
            erva = struct.unpack_from("<I", d, self.ddir)[0]
            o = self.off(erva)
            nfun, nnames, afun, anames, aords = struct.unpack_from("<IIIII", d, o + 20)
            self._exp = {}
            for i in range(nnames):
                nm = self.cstr(struct.unpack_from("<I", d, self.off(anames) + 4 * i)[0])
                ordi = struct.unpack_from("<H", d, self.off(aords) + 2 * i)[0]
                self._exp[nm] = struct.unpack_from("<I", d, self.off(afun) + 4 * ordi)[0]
        return self._exp

    def imports(self):
        if self._imp is None:
            d = self.data
            o = self.off(struct.unpack_from("<I", d, self.ddir + 8)[0])
            self._imp = {}
            while True:
                oft, _, _, name, ft = struct.unpack_from("<IIIII", d, o)
                if not name:
                    break
                dll = self.cstr(name)
                t = self.off(oft or ft)
                slot = ft
                while True:
                    v = struct.unpack_from("<Q", d, t)[0]
                    if not v:
                        break
                    nm = ("#%d" % (v & 0xFFFF)) if v >> 63 else self.cstr((v & 0x7FFFFFFF) + 2)
                    self._imp[slot] = dll + "!" + nm
                    t += 8
                    slot += 8
                o += 20
        return self._imp

    def name_for(self, rva):
        for k, v in self.exports().items():
            if v == rva:
                return k
        return None

    def follow(self, rva):
        """Skip incremental-link jmp thunks (E9 rel32)."""
        for _ in range(4):
            o = self.off(rva)
            if o is None or self.data[o] != 0xE9:
                break
            rva = rva + 5 + struct.unpack_from("<i", self.data, o + 1)[0]
        return rva

    def dis(self, rva, n=40, stop=True):
        rva = self.follow(rva)
        o = self.off(rva)
        code = self.data[o:o + n * 15]
        out = []
        rev = {self.follow(v): k for k, v in self.exports().items()}
        rev.update({v: k for k, v in self.exports().items()})
        imp = self.imports()
        for ins in self.md.disasm(code, rva):
            extra = ""
            m = re.search(r"\[rip ([+-]) 0x([0-9a-f]+)\]", ins.op_str)
            if m:
                tgt = ins.address + ins.size + (int(m.group(2), 16) * (1 if m.group(1) == "+" else -1))
                extra = "  ; [%x]%s" % (tgt, (" " + imp[tgt]) if tgt in imp else (" " + rev[tgt] if tgt in rev else ""))
                try:
                    s = self.cstr(tgt)
                    if len(s) >= 3 and all(32 <= ord(c) < 127 for c in s):
                        extra += ' "%s"' % s[:60]
                except Exception:
                    pass
            elif ins.mnemonic in ("call", "jmp") and ins.op_str.startswith("0x"):
                t = int(ins.op_str, 16)
                if t in rev:
                    extra = "  ; " + rev[t]
            out.append("%08x  %-7s %s%s" % (ins.address, ins.mnemonic, ins.op_str, extra))
            if len(out) >= n or (stop and ins.mnemonic in ("int3", "ret")):
                break
        return out


def rip_refs(p, targets):
    """Code offsets whose rel32 (as in lea/mov/call [rip+x]) points at one of the target RVAs.
    Returns {target: [rva of the rel32 field]}; the instruction starts 2-3 bytes before."""
    import numpy as np
    out = {t: [] for t in targets}
    tset = np.array(sorted(targets), dtype=np.int64)
    for name, va, vsz, raw, rsz in p.secs:
        if name != ".text":
            continue
        buf = np.frombuffer(p.data[raw:raw + rsz], dtype=np.uint8)
        chunk = 1 << 22
        for s in range(0, len(buf) - 4, chunk):
            e = min(s + chunk, len(buf) - 4)
            b = buf[s:e + 4].astype(np.int64)
            rel = b[:-4] | (b[1:-3] << 8) | (b[2:-2] << 16) | (b[3:-1] << 24)
            rel = np.where(rel >= 1 << 31, rel - (1 << 32), rel)
            tgt = va + s + np.arange(len(rel), dtype=np.int64) + 4 + rel
            hit = np.nonzero(np.isin(tgt, tset))[0]
            for h in hit:
                out[int(tgt[h])].append(va + s + int(h))
    return out


def main():
    p = PE(sys.argv[1])
    cmd = sys.argv[2]
    if cmd == "exp":
        rx = re.compile(sys.argv[3])
        n = int(sys.argv[4]) if len(sys.argv) > 4 else 40
        for nm, rva in sorted(p.exports().items(), key=lambda kv: kv[1]):
            if rx.search(nm):
                print("=== %s @ %x" % (nm, rva))
                print("\n".join(p.dis(rva, n)))
    elif cmd == "dis":
        n = int(sys.argv[4]) if len(sys.argv) > 4 else 40
        print("\n".join(p.dis(int(sys.argv[3], 16), n, stop=False)))
    elif cmd == "str":
        # strings (ASCII and UTF-16) matching regex, with the code that references them
        rx = re.compile(sys.argv[3])
        found = {}
        for m in re.finditer(rb"[\x20-\x7e]{4,}\0", p.data):
            s = m.group()[:-1].decode()
            if rx.search(s):
                for name, va, vsz, raw, rsz in p.secs:
                    if raw <= m.start() < raw + rsz:
                        found[va + m.start() - raw] = s
        for m in re.finditer(rb"(?:[\x20-\x7e]\0){4,}\0\0", p.data):
            s = m.group()[:-2].decode("utf-16-le")
            if rx.search(s):
                for name, va, vsz, raw, rsz in p.secs:
                    if raw <= m.start() < raw + rsz:
                        found[va + m.start() - raw] = "L" + s
        refs = rip_refs(p, list(found)) if found else {}
        for t, s in sorted(found.items()):
            print("%x %r refs=%s" % (t, s[:80], ["%x" % (r - 3) for r in refs.get(t, [])[:10]]))
    elif cmd == "imp":
        rx = re.compile(sys.argv[3])
        for slot, nm in p.imports().items():
            if rx.search(nm):
                print("%x %s" % (slot, nm))


if __name__ == "__main__":
    main()

