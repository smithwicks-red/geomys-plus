#!/usr/bin/env python3
"""mkhome.py [--check] - resources/home.gmi -> resources/home.r

The built-in home page (geomys://home) is gemtext kept in a 'TEXT'
resource. --check only tells whether home.r is up to date.
"""
import os
import sys

RES = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..",
                   "resources")
data = open(os.path.join(RES, "home.gmi"), "rb").read()
assert b"\r" not in data and len(data) < 30000
data.decode("ascii")        # keeps it readable in any font
out = ("/* Made from home.gmi by scripts/mkhome.py; do not edit. */\n\n"
       "data 'TEXT' (200, \"Home page\", purgeable) {\n")
for i in range(0, len(data), 32):
    h = data[i:i + 32].hex().upper()
    out += '\t$"%s"\n' % " ".join(h[j:j + 4] for j in range(0, len(h), 4))
out += "};\n"
path = os.path.join(RES, "home.r")
if "--check" in sys.argv:
    same = os.path.exists(path) and open(path).read() == out
    print("home.r is up to date" if same else "home.r: run scripts/mkhome.py")
    sys.exit(not same)
open(path, "w").write(out)
print("home.r: %d bytes" % len(data))
