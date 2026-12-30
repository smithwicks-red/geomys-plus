#!/usr/bin/env python3
"""mkhqx.py IN.bin OUT.hqx - turn a MacBinary file into BinHex 4.0.

Used by build.sh when macutils' binhex isn't installed. The result is
decoded again and compared with the input before it is written.
"""
import binascii
import struct
import sys

CHARS = (b"!\"#$%&'()*+,-012345689@ABCDEFGHIJKLMNPQRSTUVXYZ["
         b"`abcdefhijklmpqr")
BANNER = b"(This file must be converted with BinHex 4.0)"


def crc(b):
    return struct.pack(">H", binascii.crc_hqx(b, 0))


def rle(b):
    out = bytearray()
    i = 0
    while i < len(b):
        n = 1
        while n < 255 and i + n < len(b) and b[i + n] == b[i]:
            n += 1
        one = b"\x90\x00" if b[i] == 0x90 else b[i:i + 1]
        if n > 3:
            out += one + bytes((0x90, n))
        else:
            out += one * n
        i += n
    return bytes(out)


def unrle(b):
    out = bytearray()
    i = 0
    while i < len(b):
        if b[i] == 0x90:
            n = b[i + 1]
            out += b"\x90" if n == 0 else out[-1:] * (n - 1)
            i += 2
        else:
            out.append(b[i])
            i += 1
    return bytes(out)


def encode(name, ftype, creator, flags, data, rsrc):
    head = (bytes([len(name)]) + name + b"\0" + ftype + creator +
            struct.pack(">HII", flags, len(data), len(rsrc)))
    body = rle(head + crc(head) + data + crc(data) + rsrc + crc(rsrc))
    pad = body + b"\0" * (-len(body) % 3)
    text = bytearray(b":")
    for i in range(0, len(pad), 3):
        v = int.from_bytes(pad[i:i + 3], "big")
        text += bytes(CHARS[(v >> s) & 63] for s in (18, 12, 6, 0))
    drop = -len(body) % 3
    if drop:
        del text[-drop:]
    text += b":"
    lines = [bytes(text[i:i + 64]) for i in range(0, len(text), 64)]
    return BANNER + b"\r\r" + b"\r".join(lines) + b"\r"


def decode(hqx):
    # Text may stand in front of the banner: the license notices do
    start = hqx.index(b":", hqx.index(BANNER) + len(BANNER)) + 1
    raw = hqx[start:hqx.rindex(b":")].replace(b"\r", b"")
    vals = [CHARS.index(c) for c in raw]
    out = bytearray()
    for i in range(0, len(vals), 4):
        q = vals[i:i + 4]
        v = 0
        for x in q + [0] * (4 - len(q)):
            v = v << 6 | x
        out += v.to_bytes(3, "big")[:len(q) - 1]
    b = unrle(bytes(out))
    n = b[0]
    end = n + 20
    flags, dlen, rlen = struct.unpack(">HII", b[n + 10:end])
    parts = [b[:end]]
    at = end + 2
    for size in (dlen, rlen):
        parts.append(b[at:at + size])
        at += size + 2
    at = 0
    for p in parts:
        assert crc(p) == b[at + len(p):at + len(p) + 2], "bad CRC"
        at += len(p) + 2
    return (b[1:1 + n], b[n + 2:n + 6], b[n + 6:n + 10], flags,
            parts[1], parts[2])


def main(src, dst):
    m = open(src, "rb").read()
    dlen, rlen = struct.unpack(">II", m[83:91])
    data = m[128:128 + dlen]
    at = 128 + (dlen + 127) // 128 * 128
    rsrc = m[at:at + rlen]
    assert len(data) == dlen and len(rsrc) == rlen, "short MacBinary"
    # not "has been inited" or "on desk": the Finder should pick up icons
    flags = (m[73] << 8 | m[101]) & ~0x0101
    parts = (m[2:2 + m[1]], m[65:69], m[69:73], flags, data, rsrc)
    hqx = encode(*parts)
    assert decode(hqx) == parts, "round trip failed"
    open(dst, "wb").write(hqx)
    print("%s: %s %s/%s, %d bytes" % (dst, parts[0].decode("mac_roman"),
          parts[1].decode("mac_roman"), parts[2].decode("mac_roman"),
          len(hqx)))


if __name__ == "__main__":
    main(*sys.argv[1:3])
