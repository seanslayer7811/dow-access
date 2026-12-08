"""Read Dawn of War SGA v2 archives.

py tools\\sga.py <archive.sga> list [regex]
py tools\\sga.py <archive.sga> get <regex> <outdir>     extract matching files
"""
import os
import re
import struct
import sys
import zlib


def read(path):
    f = open(path, "rb")
    head = f.read(180)
    assert head[:8] == b"_ARCHIVE", "not an SGA archive"
    major, minor = struct.unpack_from("<HH", head, 8)
    assert major == 2, "only version 2 is supported (this is %d.%d)" % (major, minor)
    header_size, data_offset = struct.unpack_from("<II", head, 172)
    f.seek(180)
    h = f.read(header_size)
    vd_off, vd_n, fo_off, fo_n, fi_off, fi_n, st_off, st_n = struct.unpack_from("<IHIHIHIH", h, 0)

    def cstr(off):
        e = h.index(b"\0", st_off + off)
        return h[st_off + off:e].decode("latin1")

    folders = []
    for i in range(fo_n):
        name, sub_a, sub_b, file_a, file_b = struct.unpack_from("<IHHHH", h, fo_off + 12 * i)
        folders.append((cstr(name), file_a, file_b))
    files = []
    for i in range(fi_n):
        name, flags, off, csize, size = struct.unpack_from("<IIIII", h, fi_off + 20 * i)
        files.append([cstr(name), flags, off, csize, size, ""])
    for fname, a, b in folders:
        for j in range(a, b):
            files[j][5] = fname
    return f, data_offset, files


def data(f, data_offset, entry):
    name, flags, off, csize, size, folder = entry
    f.seek(data_offset + off)
    raw = f.read(csize)
    return zlib.decompress(raw) if csize != size else raw


def main():
    path, cmd = sys.argv[1], sys.argv[2]
    f, base, files = read(path)
    rx = re.compile(sys.argv[3], re.I) if len(sys.argv) > 3 else None
    for e in files:
        full = (e[5] + "\\" + e[0]) if e[5] else e[0]
        if rx and not rx.search(full):
            continue
        if cmd == "list":
            print("%10d %s" % (e[4], full))
        elif cmd == "get":
            out = os.path.join(sys.argv[4], full.replace("\\", os.sep))
            os.makedirs(os.path.dirname(out), exist_ok=True)
            open(out, "wb").write(data(f, base, e))
            print("wrote", out)


if __name__ == "__main__":
    main()
