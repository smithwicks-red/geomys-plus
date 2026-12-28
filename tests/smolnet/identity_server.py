#!/usr/bin/env python3
"""Gemini server that knows visitors by their certificate, for tests.

    python3 tests/smolnet/identity_server.py [--bind A] [--port N] [--tls12]

Like real capsules it asks every visitor for a certificate, takes any,
and goes by its fingerprint. A second one listens on the next port, to
see that nothing follows a link there. Needs pyOpenSSL; Python's own ssl
module can't accept a certificate it has not been told about.
"""
import argparse
import os
import socket
import subprocess
import tempfile
import threading
from urllib.parse import unquote, urlsplit

from OpenSSL import SSL, crypto


def who(cert):
    if cert is None:
        return None
    return "%s (%s)" % (cert.get_subject().CN,
                        cert.digest("sha256").decode().replace(":", "")[:16])


def answer(path, me, other):
    first = "/" + path.strip("/").split("/")[0]
    if path == "/":
        return ("20 text/gemini", "# Lobby\nYou are %s.\n"
                "=> /app/ The club\n=> /app/deep/room A room in the club\n"
                "=> /~gus/diary Gus's diary\n=> /denied Private\n"
                "=> /bad Picky\n=> /go Redirect to the club\n"
                "=> /away Redirect to the other server\n"
                % (me or "a stranger"))
    if first in ("/app", "/~gus"):
        if me is None:
            return "60 Members only", ""
        return "20 text/gemini", "# %s\nWelcome back, %s.\n=> / Lobby\n" % (
            path, me)
    if path == "/denied":
        return ("60 Who is there?" if me is None else
                "61 Not on the list"), ""
    if path == "/bad":
        return ("60 Who is there?" if me is None else
                "62 That one has expired"), ""
    if path == "/go":
        return "30 /app/", ""
    if path == "/away":
        return "30 %s" % other, ""
    return "51 not found", ""


def serve_one(raw, ctx, other):
    raw.settimeout(20)
    conn = SSL.Connection(ctx, raw)
    conn.set_accept_state()
    raw.setblocking(True)
    try:
        conn.do_handshake()
        line = b""
        while b"\n" not in line and len(line) < 1100:
            line += conn.recv(1100)
        me = who(conn.get_peer_certificate())
        path = unquote(urlsplit(line.decode().strip()).path) or "/"
        head, body = answer(path, me, other)
        print("%d %s: %s -> %s" % (raw.getsockname()[1], path, me, head),
              flush=True)
        conn.sendall((head + "\r\n" + body).encode())
        conn.shutdown()
    except (SSL.Error, OSError) as e:
        print("error: %r" % e, flush=True)
    raw.close()


def listen(bind, port, crt, key, tls12, other):
    ctx = SSL.Context(SSL.TLS_SERVER_METHOD)
    ctx.set_min_proto_version(SSL.TLS1_2_VERSION)
    if tls12:
        ctx.set_max_proto_version(SSL.TLS1_2_VERSION)
    ctx.use_certificate_file(crt)
    ctx.use_privatekey_file(key)
    ctx.set_session_id(b"geomys")
    ctx.set_verify(SSL.VERIFY_PEER, lambda *a: True)
    s = socket.create_server((bind, port))
    while True:
        raw, _ = s.accept()
        threading.Thread(target=serve_one, args=(raw, ctx, other),
                         daemon=True).start()


def main():
    p = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    p.add_argument("--bind", default="127.0.0.1")
    p.add_argument("--port", type=int, default=19660)
    p.add_argument("--tls12", action="store_true")
    a = p.parse_args()
    d = tempfile.mkdtemp(prefix="identity-")
    crt, key = os.path.join(d, "s.crt"), os.path.join(d, "s.key")
    subprocess.run(["openssl", "req", "-x509", "-newkey", "ec", "-pkeyopt",
                    "ec_paramgen_curve:prime256v1", "-nodes", "-days", "30",
                    "-subj", "/CN=test", "-keyout", key, "-out", crt],
                   check=True, capture_output=True)
    for n in (1, 0):
        t = threading.Thread(target=listen, daemon=True, args=(
            a.bind, a.port + n, crt, key, a.tls12,
            "gemini://%s:%d/app/" % (a.bind, a.port + 1 - n)))
        t.start()
    t.join()


if __name__ == "__main__":
    main()
