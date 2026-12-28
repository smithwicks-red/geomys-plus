#!/usr/bin/env python3
"""Damage a recorded TLS 1.2 server stream in one chosen place.

usage: tamper12.py WHAT IN OUT
"""
import sys

what, src, dst = sys.argv[1:]
d = open(src, "rb").read()
recs = []
while d:
    n = 5 + int.from_bytes(d[3:5], "big")
    recs.append(bytearray(d[:n]))
    d = d[n:]
ccs = next(i for i, r in enumerate(recs) if r[0] == 20)
assert recs[-1][0] == 21                # close_notify

if what == "signature":
    # ServerKeyExchange is message 12; its last bytes are the signature
    for r in recs[:ccs]:
        p = 5
        while p < len(r):
            n = 4 + int.from_bytes(r[p + 1:p + 4], "big")
            if r[p] == 12:
                r[p + n - 2] ^= 1
                break
            p += n
        else:
            continue
        break
    else:
        sys.exit("no ServerKeyExchange")
elif what == "finished":
    recs[ccs + 1][-1] ^= 1
elif what == "data":
    recs[ccs + 2][20] ^= 1
elif what == "no_close_notify":
    recs.pop()
elif what == "cut_record":
    recs = recs[:ccs + 2] + [recs[ccs + 2][:15]]
elif what == "eof_in_flight":
    recs = recs[:1]
open(dst, "wb").write(b"".join(recs))
