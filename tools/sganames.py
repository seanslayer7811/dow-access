"""py sganames.py <archive.sga> [regex] : print SGA header version and file-like names found in the table of contents."""
import re
import sys

path = sys.argv[1]
rx = re.compile(sys.argv[2] if len(sys.argv) > 2 else r".")
with open(path, "rb") as f:
    head = f.read(16)
    f.seek(0)
    blob = f.read(32 * 1024 * 1024)  # the TOC sits at the front (v2) or we just scan the first 32 MB
print("magic", head[:8], "version", int.from_bytes(head[8:10], "little"), int.from_bytes(head[10:12], "little"))
names = set()
for m in re.finditer(rb"[\w\-. \\/]{3,120}\.(screen|lua|swf|gfx|ucs|rgd|scar|nil|xml|styles?|fnt|txt)\0", blob, re.I):
    s = m.group()[:-1].decode("latin1")
    if rx.search(s):
        names.add(s)
for n in sorted(names):
    print(n)
print("#", len(names))
