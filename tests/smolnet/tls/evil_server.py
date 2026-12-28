#!/usr/bin/env python3
"""A small, independent TLS 1.3 server that misbehaves on request.

usage: evil_server.py command...     (command runs stls_client)

Each case runs the client against one connection and compares the final
state and error code with what is expected (see smol_tls_errors.h).
"""
import hashlib, hmac, os, re, socket, subprocess, sys, threading
from cryptography.hazmat.primitives import hashes, serialization as S
from cryptography.hazmat.primitives.asymmetric import (
    ec, ed25519, padding, rsa, x25519)
from cryptography.hazmat.primitives.ciphers.aead import (
    AESGCM, ChaCha20Poly1305)

RETRY, READY, CLOSED, ERROR = 4, 1, 2, 3
HRR = bytes.fromhex("CF21AD74E59A6111BE1D8C021E65B891"
                    "C2A211167ABB8C5E079E09E2C8A8339C")
BODY = bytes(range(256)) * 200          # 51200 bytes

# name -> (state, error, body length or None)
CASES = {
    "ok": (CLOSED, 0, len(BODY)),
    "aes": (CLOSED, 0, len(BODY)),
    "ed25519": (CLOSED, 0, len(BODY)),
    "v1cert": (CLOSED, 0, len(BODY)),
    "p521": (CLOSED, 0, len(BODY)),
    "rsapss": (CLOSED, 0, len(BODY)),
    "tinyfrag": (CLOSED, 0, len(BODY)),
    "bigchain": (CLOSED, 0, len(BODY)),
    "padding": (CLOSED, 0, len(BODY)),
    "fullrec": (CLOSED, 0, len(BODY)),
    "keyupdate": (CLOSED, 0, len(BODY)),
    "certreq": (CLOSED, 0, len(BODY)),
    "tickets": (CLOSED, 0, len(BODY)),
    "hrr_p256": (CLOSED, 0, len(BODY)),
    "hrr_p384": (CLOSED, 0, len(BODY)),
    "hrr_cookie": (CLOSED, 0, len(BODY)),
    "hrr_cookie_only": (CLOSED, 0, len(BODY)),
    "empty_appdata": (CLOSED, 0, len(BODY)),
    "noclose": (ERROR, 1, len(BODY)),
    "midrecord_eof": (ERROR, 1, None),
    "eof_in_flight": (ERROR, 5, 0),
    "eof_first": (RETRY, 0, 0),
    "alert40": (RETRY, 0, 0),
    "alert70": (RETRY, 0, 0),
    "alert112": (ERROR, 256 + 112, 0),
    "server12": (RETRY, 0, 0),
    "server12_packed": (RETRY, 0, 0),
    "alert_after": (ERROR, 256 + 116, 0),
    "bad_tag_flight": (ERROR, 7, 0),
    "bad_tag_data": (ERROR, 7, None),
    "bad_signature": (ERROR, 10, 0),
    "bad_signature_ed": (ERROR, 10, 0),
    "bad_signature_rsa": (ERROR, 10, 0),
    "other_key": (ERROR, 10, 0),
    "client_context": (ERROR, 10, 0),
    "pkcs1_verify": (ERROR, 6, 0),
    "bad_finished": (ERROR, 11, 0),
    "short_finished": (ERROR, 6, 0),
    "skip_verify": (ERROR, 6, 0),
    "skip_cert": (ERROR, 6, 0),
    "skip_all": (ERROR, 6, 0),
    "empty_chain": (ERROR, 8, 0),
    "garbage_cert": (ERROR, 8, 0),
    "rsa512": (ERROR, 9, 0),
    "early_appdata": (ERROR, 6, 0),
    "zero_share": (ERROR, 13, 0),
    "p256_offcurve": (ERROR, 13, 0),
    "wrong_group": (ERROR, 6, 0),
    "wrong_suite": (ERROR, 6, 0),
    "wrong_sid": (ERROR, 6, 0),
    "hrr_twice": (ERROR, 6, 0),
    "hrr_same": (ERROR, 6, 0),
    "hrr_nothing": (ERROR, 6, 0),
    "hello_not_last": (ERROR, 6, 0),
    "ee_forbidden": (ERROR, 6, 0),
    "huge_record": (ERROR, 14, None),
    "huge_message": (ERROR, 14, 0),
    "post_certreq": (ERROR, 6, None),
    "second_finished": (ERROR, 6, None),
    "not_tls": (ERROR, 6, 0),
}


def u16(n):
    return n.to_bytes(2, "big")


def msg(t, b):
    return bytes([t]) + len(b).to_bytes(3, "big") + b


def ext(t, b):
    return u16(t) + u16(len(b)) + b


def mac(k, d):
    return hmac.new(k, d, hashlib.sha256).digest()


def label(sec, name, ctx=b"", n=32):
    name = b"tls13 " + name
    return mac(sec, u16(n) + bytes([len(name)]) + name
               + bytes([len(ctx)]) + ctx + b"\1")[:n]


def tlv(t, b):
    n = len(b)
    ln = bytes([n]) if n < 128 else b"\x82" + u16(n)
    return bytes([t]) + ln + b


def v1_cert(key):
    """No version field, empty names, no extensions, nonsense signature."""
    e = tlv(0x30, b"")
    spki = key.public_key().public_bytes(
        S.Encoding.DER, S.PublicFormat.SubjectPublicKeyInfo)
    return tlv(0x30, tlv(0x30, tlv(2, b"\1") + e * 4 + spki) + e
               + tlv(3, b"\0"))


class Keys:
    def __init__(self, sec, suite):
        self.sec, self.suite, self.seq = sec, suite, 0
        if suite == 0x1303:
            self.aead = ChaCha20Poly1305(label(sec, b"key"))
        else:
            self.aead = AESGCM(label(sec, b"key", n=16))
        self.iv = label(sec, b"iv", n=12)

    def nonce(self):
        n = (int.from_bytes(self.iv, "big") ^ self.seq).to_bytes(12, "big")
        self.seq += 1
        return n

    def seal(self, typ, data, pad=0):
        inner = data + bytes([typ]) + bytes(pad)
        hdr = b"\x17\3\3" + u16(len(inner) + 16)
        return hdr + self.aead.encrypt(self.nonce(), inner, hdr)

    def open(self, hdr, body):
        p = self.aead.decrypt(self.nonce(), body, hdr).rstrip(b"\0")
        return p[-1], p[:-1]

    def update(self):
        return Keys(label(self.sec, b"traffic upd"), self.suite)


class Conn:
    def __init__(self, sock, case):
        self.s, self.case = sock, case
        self.th = b""

    def recv(self, n):
        b = b""
        while len(b) < n:
            c = self.s.recv(n - len(b))
            if not c:
                raise EOFError
            b += c
        return b

    def record(self):
        h = self.recv(5)
        return h, self.recv(int.from_bytes(h[3:], "big"))

    def hello(self):
        while True:
            h, b = self.record()
            if h[0] != 20:
                break
        assert h[0] == 22 and b[0] == 1
        self.th += b
        self.random = b[6:38]
        self.sid = b[39:71]
        p = 71
        p += 2 + int.from_bytes(b[p:p + 2], "big")
        p += 1 + b[p]
        p += 2
        self.exts = {}
        while p < len(b):
            t, n = (int.from_bytes(b[p + i:p + i + 2], "big") for i in (0, 2))
            self.exts[t] = b[p + 4:p + 4 + n]
            p += 4 + n
        ks = self.exts[0x33]
        self.group = int.from_bytes(ks[2:4], "big")
        self.share = ks[6:]

    def server_hello(self, exts, random=None, suite=None, sid=None):
        e = b"".join(ext(*x) for x in exts)
        return msg(2, b"\3\3" + (random or os.urandom(32)) + b"\x20"
                   + (sid or self.sid) + u16(suite or self.suite)
                   + b"\0" + u16(len(e)) + e)

    def plain(self, t, b):
        self.s.sendall(bytes([t, 3, 3]) + u16(len(b)) + b)

    def retry_request(self, exts):
        m = self.server_hello([(0x2B, b"\3\4")] + exts, random=HRR)
        self.th = msg(254, hashlib.sha256(self.th).digest()) + m
        self.plain(22, m)
        self.plain(20, b"\1")

    def h(self):
        return hashlib.sha256(self.th).digest()

    def run(self):
        c = self.case
        self.suite = 0x1301 if c == "aes" else 0x1303
        if c == "not_tls":
            self.recv(5)
            self.s.sendall(b"HTTP/1.0 400 Bad Request\r\n\r\n")
            return
        self.hello()
        if c == "eof_first":
            return
        if c.startswith("alert") and c != "alert_after":
            self.plain(21, bytes([2, int(c[5:])]))
            return
        if c.startswith("server12"):
            m = msg(2, b"\3\3" + os.urandom(32) + b"\0" + b"\xc0\x2f\0")
            if c == "server12_packed":
                m += msg(11, bytes(100))
            self.plain(22, m)
            return

        # --- HelloRetryRequest ---
        if c == "hrr_p256" or c == "p256_offcurve" or c == "hrr_twice":
            self.retry_request([(0x33, u16(0x17))])
        elif c == "hrr_p384":
            self.retry_request([(0x33, u16(0x18))])
        elif c == "hrr_cookie":
            ck = os.urandom(500)
            self.retry_request([(0x33, u16(0x17)),
                                (0x2C, u16(len(ck)) + ck)])
        elif c == "hrr_cookie_only":
            ck = os.urandom(33)
            self.retry_request([(0x2C, u16(len(ck)) + ck)])
        elif c == "hrr_same":
            self.retry_request([(0x33, u16(0x1D))])
        elif c == "hrr_nothing":
            self.retry_request([])
        if c.startswith("hrr") or c == "p256_offcurve":
            r, sid = self.random, self.sid
            self.hello()
            assert r == self.random and sid == self.sid
            if "cookie" in c:
                assert self.exts[0x2C] == u16(len(ck)) + ck
            if c == "hrr_twice":
                self.retry_request([(0x33, u16(0x18))])
                self.recv(1)
                return

        # --- key exchange ---
        if self.group == 0x1D:
            k = x25519.X25519PrivateKey.generate()
            z = k.exchange(x25519.X25519PublicKey.from_public_bytes(self.share))
            pub = k.public_key().public_bytes(S.Encoding.Raw,
                                              S.PublicFormat.Raw)
        else:
            cv = ec.SECP256R1() if self.group == 0x17 else ec.SECP384R1()
            k = ec.generate_private_key(cv)
            z = k.exchange(ec.ECDH(), ec.EllipticCurvePublicKey
                           .from_encoded_point(cv, self.share))
            pub = k.public_key().public_bytes(
                S.Encoding.X962, S.PublicFormat.UncompressedPoint)
        if c == "zero_share":
            pub = bytes(32)
        if c == "p256_offcurve":
            pub = pub[:-1] + bytes([pub[-1] ^ 1])
        grp = 0x17 if c == "wrong_group" else self.group
        sh = self.server_hello(
            [(0x2B, b"\3\4"), (0x33, u16(grp) + u16(len(pub)) + pub)],
            suite=0x1302 if c == "wrong_suite" else None,
            sid=bytes(32) if c == "wrong_sid" else None)
        self.th += sh
        early = mac(bytes(32), bytes(32))
        eh = hashlib.sha256(b"").digest()
        hs = mac(label(early, b"derived", eh), z)
        csec = label(hs, b"c hs traffic", self.h())
        ssec = label(hs, b"s hs traffic", self.h())
        wr, rd = Keys(ssec, self.suite), Keys(csec, self.suite)
        if c == "hello_not_last":
            self.plain(22, sh + msg(8, b"\0\0"))
            return
        self.plain(22, sh)
        self.plain(20, b"\1")
        if c == "early_appdata":
            self.s.sendall(wr.seal(23, b"20 text/gemini\r\n"))
            self.recv(1)
            return
        if c == "huge_message":
            self.s.sendall(wr.seal(22, msg(8, b"\0\0") + b"\x0b\2\0\0"))
            self.recv(1)
            return

        # --- certificate and proof ---
        hf, scheme = hashes.SHA256(), 0x0403
        if "ed" in c and ("ed25519" in c or c.endswith("_ed")):
            key, scheme = ed25519.Ed25519PrivateKey.generate(), 0x0807
        elif c == "p521":
            key, scheme = ec.generate_private_key(ec.SECP521R1()), 0x0603
            hf = hashes.SHA512()
        elif c in ("bad_signature_rsa", "pkcs1_verify", "rsapss"):
            key, scheme = rsa.generate_private_key(65537, 2048), 0x0804
        else:
            key = ec.generate_private_key(ec.SECP256R1())
        der = v1_cert(key)
        if c == "rsapss":
            # rewrite rsaEncryption as id-RSASSA-PSS
            der = der.replace(bytes.fromhex("2a864886f70d010101"),
                              bytes.fromhex("2a864886f70d01010a"))
            scheme = 0x0809
        if c == "rsa512":
            n = (1 << 511 | 12345).to_bytes(64, "big")
            e = tlv(0x30, b"")
            rk = tlv(0x30, tlv(2, b"\0" + n) + tlv(2, b"\1\0\1"))
            spki = tlv(0x30, tlv(0x30, tlv(6, bytes.fromhex(
                "2a864886f70d010101")) + tlv(5, b"")) + tlv(3, b"\0" + rk))
            der = tlv(0x30, tlv(0x30, tlv(2, b"\1") + e * 4 + spki))
        if c == "garbage_cert":
            der = os.urandom(300)
        chain = [der]
        if c == "bigchain":
            chain += [os.urandom(12000), os.urandom(12000)]
        if c == "empty_chain":
            chain = []
        lst = b"".join(len(d).to_bytes(3, "big") + d + b"\0\0" for d in chain)
        fl = [msg(8, b"\0\0")]
        if c == "ok":
            fl = [msg(8, u16(4 + 8) + ext(0, b"")
                      + ext(0x0A, u16(2) + u16(0x1D)))]
        if c == "ee_forbidden":
            fl = [msg(8, u16(6) + ext(0x2B, b"\3\4"))]
        creq = c in ("certreq",)
        if creq:
            sa = ext(13, u16(2) + u16(0x0403))
            fl.append(msg(13, b"\0" + u16(len(sa)) + sa))
        if c not in ("skip_cert", "skip_all"):
            fl.append(msg(11, b"\0" + len(lst).to_bytes(3, "big") + lst))
        self.th += b"".join(fl)
        who = b"client" if c == "client_context" else b"server"
        tbs = (b" " * 64 + b"TLS 1.3, " + who + b" CertificateVerify\0"
               + self.h())
        if c == "other_key":
            key = ec.generate_private_key(ec.SECP256R1())
        if isinstance(key, ec.EllipticCurvePrivateKey):
            sig = key.sign(tbs, ec.ECDSA(hf))
        elif isinstance(key, ed25519.Ed25519PrivateKey):
            sig = key.sign(tbs)
        elif c == "pkcs1_verify":
            scheme = 0x0401
            sig = key.sign(tbs, padding.PKCS1v15(), hf)
        else:
            sig = key.sign(tbs, padding.PSS(padding.MGF1(hf), 32), hf)
        if c.startswith("bad_signature"):
            sig = sig[:-3] + bytes([sig[-3] ^ 4]) + sig[-2:]
        if c not in ("skip_verify", "skip_all"):
            m = msg(15, u16(scheme) + u16(len(sig)) + sig)
            fl.append(m)
            self.th += m
        fin = mac(label(ssec, b"finished"), self.h())
        if c == "bad_finished":
            fin = fin[:-1] + bytes([fin[-1] ^ 1])
        if c == "short_finished":
            fin = fin[:-1]
        fl.append(msg(20, fin))
        self.th += fl[-1]
        flight = b"".join(fl)
        if c == "tinyfrag":
            recs, i = [], 0
            while i < len(flight):
                n = 1 + (i * 7) % 5
                recs.append(wr.seal(22, flight[i:i + n]))
                i += n
        elif c == "bigchain":
            recs = [wr.seal(22, flight[i:i + 16384])
                    for i in range(0, len(flight), 16384)]
        else:
            recs = [wr.seal(22, flight)]
        if c == "bad_tag_flight":
            r = bytearray(recs[-1])
            r[len(r) // 2] ^= 0x10
            recs[-1] = bytes(r)
        if c == "eof_in_flight":
            self.s.sendall(recs[0][:-20])
            return
        self.s.sendall(b"".join(recs))
        ms = mac(label(hs, b"derived", eh), bytes(32))
        cap = label(ms, b"c ap traffic", self.h())
        sap = label(ms, b"s ap traffic", self.h())

        # --- client's second flight ---
        got = b""
        while len(got) < 36 + (8 if creq else 0):
            h, b = self.record()
            if h[0] == 20:
                continue
            t, p = rd.open(h, b)
            if t != 22:                 # an alert: the client gave up
                return
            got += p
        if creq:
            assert got[:8] == msg(11, b"\0\0\0\0"), got.hex()
            self.th += got[:8]
            got = got[8:]
        want = mac(label(csec, b"finished"), self.h())
        assert got == msg(20, want), "client Finished is wrong"
        wr, rd = Keys(sap, self.suite), Keys(cap, self.suite)
        if c == "alert_after":
            self.s.sendall(wr.seal(21, b"\2\x74"))
            return
        if c == "tickets":
            t = msg(4, bytes(8) + b"\2ab" + u16(200) + bytes(200) + b"\0\0")
            self.s.sendall(wr.seal(22, t + t[:50]) + wr.seal(22, t[50:]))
        if c == "post_certreq":
            self.s.sendall(wr.seal(22, msg(13, b"\1x\0\0")))
        if c == "second_finished":
            self.s.sendall(wr.seal(22, msg(20, bytes(32))))

        # --- request ---
        h, b = self.record()
        t, req = rd.open(h, b)
        if t != 23:
            return
        assert req.startswith(b"gemini://"), req
        size = 16384 if c == "fullrec" else 5000
        for i in range(0, len(BODY), size):
            part = BODY[i:i + size]
            if c == "keyupdate":
                ask = i // size % 2
                self.s.sendall(wr.seal(22, msg(24, bytes([ask]))))
                wr = wr.update()
            if c == "empty_appdata":
                self.s.sendall(wr.seal(23, b"") + wr.seal(23, b"", 50))
            r = wr.seal(23, part, 200 if c == "padding" else 0)
            if c == "bad_tag_data" and i:
                r = r[:-1] + bytes([r[-1] ^ 1])
            if c == "huge_record" and i:
                r = b"\x17\3\3\x41\x01" + bytes(16641)
            if c == "midrecord_eof" and i:
                self.s.sendall(r[:100])
                return
            self.s.sendall(r)
        if c == "noclose":
            return
        self.s.sendall(wr.seal(21, b"\1\0"))
        # The client answers KeyUpdate requests and says goodbye.
        updates = 0
        while True:
            h, b = self.record()
            t, p = rd.open(h, b)
            if t == 22:
                assert p == msg(24, b"\0")
                rd = rd.update()
                updates += 1
            elif t == 21:
                assert p == b"\1\0"
                break
        assert c != "keyupdate" or updates > 0


def main():
    fails = 0
    only = os.environ.get("CASE")
    for case, (st, err, body) in CASES.items():
        if only and case != only:
            continue
        ls = socket.create_server(("127.0.0.1", 0))
        port = ls.getsockname()[1]
        trouble = []

        def serve():
            s, _ = ls.accept()
            s.settimeout(60)
            try:
                Conn(s, case).run()
            except (EOFError, ConnectionError):
                if st == CLOSED:
                    trouble.append("client hung up")
            except Exception as e:
                trouble.append(repr(e))
            try:
                # Half-close, then drain: a reset would lose data.
                s.shutdown(socket.SHUT_WR)
                while s.recv(4096):
                    pass
            except OSError:
                pass
            s.close()

        th = threading.Thread(target=serve)
        th.start()
        r = subprocess.run(sys.argv[1:] + ["-n", "127.0.0.1", str(port)],
                           stdout=subprocess.PIPE, text=True, timeout=120)
        th.join()
        ls.close()
        m = re.search(r"state=(\d) err=(\d+) .* body=(\d+) sha=(\w+)", r.stdout)
        if st == ERROR and err != 1:
            trouble.clear()     # the client left before the server was done
        ok = (m and int(m[1]) == st and int(m[2]) == err and not trouble
              and "LEAK" not in r.stdout
              and (body is None or int(m[3]) == body)
              and (body != len(BODY)
                   or m[4] == hashlib.sha256(BODY).hexdigest()))
        if not ok:
            fails += 1
        print(f"{'ok  ' if ok else 'FAIL'} {case}"
              + ("" if ok else f": want {st}/{err}, got {r.stdout.strip()}"
                 f" rc={r.returncode} server: {trouble}"))
    print(f"evil server: {len(CASES) if not only else 1} cases, {fails} failures")
    sys.exit(1 if fails else 0)


main()
