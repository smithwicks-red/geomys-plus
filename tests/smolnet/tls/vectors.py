#!/usr/bin/env python3
"""Random signature, certificate and ECDH checks for unit.c.

usage: vectors.py COUNT command...    (command runs the unit program)

Expected values come from the 'cryptography' package (OpenSSL).
"""
import datetime, random, subprocess, sys
from cryptography import x509
from cryptography.hazmat.primitives import hashes, serialization as S
from cryptography.hazmat.primitives.asymmetric import (
    ec, ed25519, padding, rsa, x25519)

rnd = random.Random(20261228)
L = 2**252 + 27742317777372353535851937790883648493
P = 2**255 - 19
tests = []                      # (line, expected)
RAW = (S.Encoding.Raw, S.PublicFormat.Raw)


def h(b):
    return b.hex() or "-"


def flip(b):
    b = bytearray(b)
    b[rnd.randrange(len(b))] ^= 1 << rnd.randrange(8)
    return bytes(b)


def ed(pk, m, s, want):
    tests.append((f"ed {h(pk)} {h(m)} {h(s)}", str(want)))


def selfsign(key, alg):
    n = x509.Name([x509.NameAttribute(x509.NameOID.COMMON_NAME, "t")])
    t = datetime.datetime(2020, 1, 1)
    return (x509.CertificateBuilder().subject_name(n).issuer_name(n)
            .public_key(key.public_key()).serial_number(1)
            .not_valid_before(t).not_valid_after(t.replace(year=2040))
            .sign(key, alg).public_bytes(S.Encoding.DER))


def cert(scheme, der, m, s, want):
    tests.append((f"cert {scheme:04x} {h(der)} {h(m)} {h(s)}", str(want)))


def main():
    count = int(sys.argv[1])

    # RFC 8032 section 7.1, tests 1 to 3
    for sk, pk, m in (
        ("9d61b19deffd5a60ba844af492ec2cc44449c5697b326919703bac031cae7f60",
         "d75a980182b10ab7d54bfed3c964073a0ee172f3daa62325af021a68f707511a", ""),
        ("4ccd089b28ff96da9db6c346ec114e0f5b8a319f35aba624da8cf6ed4fb8a6fb",
         "3d4017c3e843895a92b70aa74d1b7ebc9c982ccf2ec4968cc0cd55f12af4660c", "72"),
        ("c5aa8df43f9f837bedb7442f31dcb7b166d38535076f094b85ce3a2e0b4458f7",
         "fc51cd8e6218a1a38da47ed00230f0580816ed13ba3303ac5deb911548908025",
         "af82")):
        k = ed25519.Ed25519PrivateKey.from_private_bytes(bytes.fromhex(sk))
        assert k.public_key().public_bytes(*RAW).hex() == pk
        ed(bytes.fromhex(pk), bytes.fromhex(m), k.sign(bytes.fromhex(m)), 1)

    for i in range(count):
        k = ed25519.Ed25519PrivateKey.from_private_bytes(rnd.randbytes(32))
        pk = k.public_key().public_bytes(*RAW)
        m = rnd.randbytes(rnd.randrange(200))
        s = k.sign(m)
        ed(pk, m, s, 1)
        ed(pk, m, flip(s), 0)
        ed(flip(pk), m, s, 0)
        ed(pk, m + b"x", s, 0)
        ed(pk, m, s[:-1], 0)
        # S + L: malleable variant
        big = int.from_bytes(s[32:], "little") + L
        if big < 2**256:
            ed(pk, m, s[:32] + big.to_bytes(32, "little"), 0)
    # small-order and non-canonical keys, with S = 0 and R = identity
    ident = (1).to_bytes(32, "little")
    for y in (0, 1, P - 1, P, P + 1,
              2707385501144840649318225287225658788936804267575313519463743609750303721204 ):
        for sign in (0, 1):
            pk = (y | sign << 255).to_bytes(32, "little")
            ed(pk, b"any", ident + bytes(32), 0)

    for i in range(count):
        m = rnd.randbytes(130)
        for cv, hf, sch in ((ec.SECP256R1(), hashes.SHA256(), 0x0403),
                            (ec.SECP384R1(), hashes.SHA384(), 0x0503),
                            (ec.SECP521R1(), hashes.SHA512(), 0x0603)):
            k = ec.generate_private_key(cv)
            c = selfsign(k, hf)
            s = k.sign(m, ec.ECDSA(hf))
            cert(sch, c, m, s, 0)
            cert(sch, c, m + b"x", s, 10)
            cert(sch, c, m, s[:-1] + bytes([s[-1] ^ 1]), 10)
            cert(0x0401, c, m, s, 12)
        k = ed25519.Ed25519PrivateKey.generate()
        c = selfsign(k, None)
        cert(0x0807, c, m, k.sign(m), 0)
        cert(0x0807, c, m, flip(k.sign(m)), 10)
        cert(0x0804, c, m, k.sign(m), 12)
    for i in range(max(1, count // 8)):
        m = rnd.randbytes(130)
        for bits in (1024, 2048, 2056, 3072, 4096):
            k = rsa.generate_private_key(rnd.choice((3, 65537)), bits)
            c = selfsign(k, hashes.SHA256())
            for hf, sch, n in ((hashes.SHA256(), 0x0804, 32),
                               (hashes.SHA384(), 0x0805, 48),
                               (hashes.SHA512(), 0x0806, 64)):
                if bits < 2 * 8 * n + 16:
                    continue
                s = k.sign(m, padding.PSS(padding.MGF1(hf), n), hf)
                cert(sch, c, m, s, 0)
                cert(sch, c, m, flip(s), 10)
                cert(sch, c, m, s[:-1], 10)
                cert(0x0403, c, m, s, 12)
                bad = k.sign(m, padding.PSS(padding.MGF1(hf), n - 1), hf)
                cert(sch, c, m, bad, 10)
                cert(sch, c, m, k.sign(m, padding.PKCS1v15(), hf), 10)

    # truncations and noise: anything but a crash or a success
    k = ec.generate_private_key(ec.SECP256R1())
    c = selfsign(k, hashes.SHA256())
    for i in range(0, len(c) - 160, 3):
        cert(0x0403, c[:i], b"m", b"s", "!0")
    for i in range(count * 20):
        cert(0x0403, flip(flip(c)), b"m", b"s", "!0")

    for i in range(count):
        for cv, cid, n in ((ec.SECP256R1(), 23, 32), (ec.SECP384R1(), 24, 48),
                           (ec.SECP521R1(), 25, 66)):
            a = ec.generate_private_key(cv)
            b = ec.generate_private_key(cv).public_key()
            pt = b.public_bytes(S.Encoding.X962, S.PublicFormat.UncompressedPoint)
            sk = a.private_numbers().private_value.to_bytes(n, "big")
            z = a.exchange(ec.ECDH(), b).hex()
            tests.append((f"ecdh {cid:02x} {sk.hex()} {pt.hex()}", "x" + z))
            tests.append((f"ecdh {cid:02x} {sk.hex()} {pt[:-1].hex()}"
                          f"{pt[-1] ^ 1:02x}", "bad"))
        a = x25519.X25519PrivateKey.generate()
        b = x25519.X25519PrivateKey.generate().public_key()
        sk = a.private_bytes(S.Encoding.Raw, S.PrivateFormat.Raw,
                             S.NoEncryption())
        tests.append((f"ecdh 1d {sk[::-1].hex()} {b.public_bytes(*RAW).hex()}",
                      a.exchange(b).hex()))

    r = subprocess.run(sys.argv[2:], input="\n".join(t[0] for t in tests) + "\n",
                       text=True, stdout=subprocess.PIPE)
    out = r.stdout.split("\n")
    fails = 0
    if r.returncode != 0 or out[0] != "selftest 0":
        print("unit program failed:", r.returncode, out[0])
        fails += 1
    for (line, want), got in zip(tests, out[1:]):
        if want == "!0":
            ok = got != "0"
        elif want.startswith("x"):
            ok = got[2:2 + len(want) - 1] == want[1:] and got[:2] == "04"
        else:
            ok = got == want
        if not ok:
            fails += 1
            print("FAIL want", want[:40], "got", got[:40], ":", line[:100])
    print(f"vectors: {len(tests)} checks, {fails} failures")
    sys.exit(1 if fails else 0)


main()
