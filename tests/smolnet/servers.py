#!/usr/bin/env python3
"""Local smolnet test servers for Geomys+ (standard library only).

Serves gopher, finger, spartan, nex and gemini (TLS) on 127.0.0.1.

    python3 tests/smolnet/servers.py              # high ports
    python3 tests/smolnet/servers.py --real-ports # 70, 79, 300, 1900, 1965
    python3 tests/smolnet/servers.py --selftest

From an emulator, listen with --bind and name the address the guest
uses with --host, so that the links inside the pages work there.
--bind 0.0.0.0 exposes these test servers to the whole network.

Page sources are in content/. In them {HOST}, {GOPHER}, {FINGER},
{SPARTAN}, {NEX}, {GEMINI}, {GEMINI_ALT}, {GOPHER_PORT} and
{GEMINI_PORT} are replaced when served.

The openssl command line tool makes the certificates at start.
"""
import argparse
import ipaddress
import os
import posixpath
import socket
import socketserver
import ssl
import subprocess
import sys
import tempfile
import threading
import time
from urllib.parse import unquote, urlsplit

CONTENT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "content")
HIGH = {"gopher": 7070, "finger": 7979, "spartan": 3300, "nex": 19000,
        "gemini": 19650, "gemini_alt": 19651}
REAL = {"gopher": 70, "finger": 79, "spartan": 300, "nex": 1900,
        "gemini": 1965, "gemini_alt": 1966}


class Site:
    """Settings shared by all handlers."""

    def __init__(self, host, delay):
        self.host = host
        self.delay = delay
        self.ports = {}

    def url(self, scheme, name):
        host = "[%s]" % self.host if ":" in self.host else self.host
        port = self.ports[name]
        if port != REAL[name]:
            host += ":%d" % port
        return "%s://%s" % (scheme, host)

    def fill(self, text):
        values = {
            "HOST": self.host,
            "GOPHER_PORT": str(self.ports["gopher"]),
            "GEMINI_PORT": str(self.ports["gemini"]),
            "GEMINI_ALT": self.url("gemini", "gemini_alt"),
        }
        for name in ("gopher", "finger", "spartan", "nex", "gemini"):
            values[name.upper()] = self.url(name, name)
        for key, value in values.items():
            text = text.replace("{%s}" % key, value)
        return text

    def page(self, *parts):
        """A content file with placeholders filled, or None."""
        root = os.path.realpath(CONTENT)
        path = os.path.realpath(os.path.join(root, *parts))
        if not path.startswith(root + os.sep) or not os.path.isfile(path):
            return None
        with open(path, encoding="utf-8") as f:
            return self.fill(f.read())


def picture():
    with open(os.path.join(CONTENT, "picture.gif"), "rb") as f:
        return f.read()


def crlf(text):
    return text.replace("\r\n", "\n").replace("\n", "\r\n").encode("utf-8")


class Handler(socketserver.BaseRequestHandler):
    site = None

    def setup(self):
        self.request.settimeout(20)
        self.buf = b""

    def read_line(self, limit=2048):
        """One request line without its CR/LF, or None."""
        while b"\n" not in self.buf:
            if len(self.buf) > limit:
                return None
            chunk = self.request.recv(1024)
            if not chunk:
                return None
            self.buf += chunk
        line, self.buf = self.buf.split(b"\n", 1)
        return line.rstrip(b"\r").decode("utf-8", "replace")

    def read_exact(self, n):
        while len(self.buf) < n:
            chunk = self.request.recv(1024)
            if not chunk:
                break
            self.buf += chunk
        data, self.buf = self.buf[:n], self.buf[n:]
        return data

    def send(self, data):
        self.request.sendall(data)


class Gopher(Handler):
    def handle(self):
        line = self.read_line()
        if line is None:
            return
        selector, _, query = line.partition("\t")
        if selector in ("", "/"):
            self.menu(self.site.page("gopher", "gophermap"))
        elif selector == "/about.txt":
            text = self.site.page("gopher", "about.txt")
            # RFC 1436: double leading dots, end with a lone dot
            lines = ["." + s if s.startswith(".") else s
                     for s in text.splitlines()]
            self.send(crlf("\n".join(lines) + "\n.\n"))
        elif selector == "/picture.gif":
            self.send(picture())
        elif selector == "/search":
            self.menu("You searched for: %s\n1Home\t/\n" % query)
        else:
            self.menu("3Not found: %s\t\n" % selector)

    def menu(self, text):
        out = []
        for line in text.splitlines():
            f = line.split("\t")
            if len(f) == 1:
                if not line.startswith("3"):
                    f = ["i" + line, ""]
            while len(f) < 4:
                f.append(["", "", self.site.host,
                          str(self.site.ports["gopher"])][len(f)])
            out.append("\t".join(f))
        self.send(crlf("\n".join(out) + "\n.\n"))


class Finger(Handler):
    def handle(self):
        line = self.read_line()
        if line is None:
            return
        user = line.strip()
        if user.upper().startswith("/W"):
            user = user[2:].strip()
        if not user:
            text = self.site.page("finger", "index.txt")
        elif user.isalnum():
            text = self.site.page("finger", user + ".txt")
        else:
            text = None
        self.send(crlf(text or "finger: %s: no such user.\n" % user))


class Spartan(Handler):
    def handle(self):
        line = self.read_line()
        if line is None:
            return
        parts = line.split(" ")
        if len(parts) != 3 or not parts[2].isdigit() or \
                not parts[1].startswith("/") or int(parts[2]) > 65536:
            self.send(b"4 bad request\r\n")
            return
        path = unquote(parts[1])
        data = self.read_exact(int(parts[2]))
        if path == "/":
            self.gemtext(self.site.page("spartan", "index.gmi"))
        elif path == "/long":
            self.gemtext(self.site.page("spartan", "long.gmi"))
        elif path == "/text":
            text = self.site.page("spartan", "text.txt")
            self.send(b"2 text/plain\r\n" + text.encode("utf-8"))
        elif path == "/redirect":
            self.send(b"3 /long\r\n")
        elif path == "/echo":
            self.gemtext("# Echo\n%d bytes received:\n```\n%s\n```\n=> / Home\n"
                         % (len(data), data.decode("utf-8", "replace")))
        elif path == "/broken":
            self.send(b"5 the server dropped its spear\r\n")
        else:
            self.send(b"4 not found\r\n")

    def gemtext(self, text):
        self.send(b"2 text/gemini\r\n" + text.encode("utf-8"))


class Nex(Handler):
    def handle(self):
        line = self.read_line()
        if line is None:
            return
        path = unquote(line.strip())
        clean = posixpath.normpath("/" + path).lstrip("/")
        if clean in ("", ".") or path.endswith("/"):
            text = self.site.page("nex", clean, "index")
        else:
            text = self.site.page("nex", clean)
        self.send((text or "not found\n").encode("utf-8"))


class Gemini(Handler):
    context = None            # set per server

    def setup(self):
        # handshake here, in the connection's own thread
        self.request.settimeout(20)
        self.request = self.context.wrap_socket(self.request,
                                                server_side=True)
        self.buf = b""
        self.clean = True

    def handle(self):
        line = self.read_line(1026)
        if line is None:
            return
        url = urlsplit(line)
        if url.scheme != "gemini" or not url.netloc or \
                len(line.encode("utf-8")) > 1024:
            self.header(59, "bad request")
            return
        self.route(unquote(url.path) or "/", url.query)

    def finish(self):
        if self.clean:
            try:
                self.request.unwrap().close()     # sends close_notify
                return
            except (OSError, ValueError):
                pass
        self.request.close()

    def header(self, status, meta):
        self.send(("%d %s\r\n" % (status, meta)).encode("utf-8"))

    def ok(self, body, mime="text/gemini; charset=utf-8"):
        if isinstance(body, str):
            body = body.encode("utf-8")
        self.header(20, mime)
        self.send(body)

    def route(self, path, query):
        site = self.site
        if path == "/" and query:
            self.ok("# Query\nYou sent: %s\n=> / Home\n" % unquote(query))
        elif path in ("/", "/index.gmi"):
            self.ok(site.page("gemini", "index.gmi"))
        elif path == "/long" and query:
            self.ok("# Query\nYou sent: %s\n" % unquote(query))
        elif path == "/long":
            self.ok(site.page("gemini", "long.gmi"))
        elif path in ("/docs", "/docs/"):
            if path == "/docs":
                self.header(31, "/docs/")
            else:
                self.ok(site.page("gemini", "docs", "index.gmi"))
        elif path == "/docs/page":
            self.ok(site.page("gemini", "docs", "page.gmi"))
        elif path == "/text":
            self.ok(site.page("gemini", "text.txt"),
                    "text/plain; charset=utf-8")
        elif path == "/image":
            self.ok(picture(), "image/gif")
        elif path in ("/input", "/secret"):
            if query:
                self.ok("# Thank you\nYou typed: %s\n=> / Home\n"
                        % unquote(query))
            elif path == "/input":
                self.header(10, "What is your gopher's name?")
            else:
                self.header(11, "Secret word")
        elif path == "/redirect":
            self.header(30, "docs/page")
        elif path == "/moved":
            self.header(31, site.url("gemini", "gemini") + "/long")
        elif path == "/redirect-loop":
            self.header(30, "/redirect-loop")
        elif path == "/redirect-cross":
            self.header(30, site.url("gopher", "gopher") + "/")
        elif path == "/temp":
            self.header(40, "try again later")
        elif path == "/cert":
            self.header(60, "a client certificate is required")
        elif path == "/slow":
            self.header(20, "text/gemini")
            for i in range(10):
                self.send(b"# Slow\n" if i == 0 else b"line %d\n" % i)
                time.sleep(site.delay * 50)
        elif path == "/bytes":
            data = (b"20 text/gemini\r\n# One byte at a time\n"
                    b"Each byte is its own TLS record.\n=> / Home\n")
            for i in range(len(data)):
                self.send(data[i:i + 1])
                time.sleep(site.delay)
        elif path == "/abrupt":
            self.clean = False
            self.header(20, "text/gemini")
            self.send(b"# Cut off\nThis page ends in the mid")
        elif path == "/cut":
            self.clean = False
        else:
            self.header(51, "not found")


class Server(socketserver.ThreadingTCPServer):
    allow_reuse_address = True
    daemon_threads = True

    def handle_error(self, request, client_address):
        e = sys.exc_info()[1]
        print("  %s: %s" % (self.name, e), file=sys.stderr, flush=True)

    def finish_request(self, request, client_address):
        if not self.quiet:
            print("%s: connection from %s" % (self.name, client_address[0]),
                  flush=True)
        super().finish_request(request, client_address)


def make_cert(directory, name, kind, host):
    crt = os.path.join(directory, name + ".crt")
    key = os.path.join(directory, name + ".key")
    newkey = {"rsa": ["rsa:2048"],
              "ecdsa": ["ec", "-pkeyopt", "ec_paramgen_curve:prime256v1"],
              "ed25519": ["ed25519"]}[kind]
    try:
        ipaddress.ip_address(host)
        san = "IP:" + host
    except ValueError:
        san = "DNS:" + host
    subprocess.run(["openssl", "req", "-x509", "-newkey"] + newkey +
                   ["-nodes", "-days", "30", "-subj", "/CN=" + host,
                    "-addext", "subjectAltName=" + san,
                    "-keyout", key, "-out", crt],
                   check=True, capture_output=True)
    return crt, key


def start(args, ports, certdir, quiet):
    """Start every server; port 0 picks a free one."""
    site = Site(args.host, args.delay)
    servers, certs = [], {}
    handlers = {"gopher": Gopher, "finger": Finger, "spartan": Spartan,
                "nex": Nex, "gemini": Gemini, "gemini_alt": Gemini}
    for name, base in handlers.items():
        attrs = {"site": site}
        if base is Gemini:
            crt, key = make_cert(certdir, name, args.key, args.host)
            ctx = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
            ctx.minimum_version = ssl.TLSVersion.TLSv1_2
            if args.tls12:
                ctx.maximum_version = ssl.TLSVersion.TLSv1_2
            ctx.load_cert_chain(crt, key)
            attrs["context"] = ctx
            certs[name] = crt
        server = Server((args.bind, ports[name]),
                        type(name, (base,), attrs))
        server.name, server.quiet = name, quiet
        site.ports[name] = server.server_address[1]
        servers.append(server)
    for server in servers:
        threading.Thread(target=server.serve_forever, daemon=True).start()
    return site, servers, certs


# ---- selftest -------------------------------------------------------------

def selftest(args, certdir):
    args.delay = min(args.delay, 0.002)
    args.bind = args.host = "127.0.0.1"
    site, servers, certs = start(args, dict.fromkeys(HIGH, 0), certdir, True)
    results = []

    def check(name, ok, detail=""):
        results.append(ok)
        print("%s %s %s" % ("ok  " if ok else "FAIL", name,
                            "" if ok else detail))

    def fetch(server, request, tls=None):
        sock = socket.create_connection((args.host, site.ports[server]), 20)
        version = None
        if tls:
            ctx = ssl.create_default_context(cafile=certs[tls])
            sock = ctx.wrap_socket(sock, server_hostname=args.host,
                                   suppress_ragged_eofs=False)
            version = sock.version()
        data, clean = b"", True
        with sock:
            sock.sendall(request)
            while True:
                try:
                    chunk = sock.recv(4096)
                except (ssl.SSLEOFError, ConnectionResetError):
                    clean = False
                    break
                if not chunk:
                    break
                data += chunk
        return data, clean, version

    def expect(label, server, request, want, tls=None, clean=True):
        try:
            data, was_clean, version = fetch(server, request, tls)
        except OSError as e:
            check(label, False, repr(e))
            return
        ok = want in data and was_clean == clean
        if tls and args.tls12:
            ok = ok and version == "TLSv1.2"
        check(label, ok, "clean=%s %r" % (was_clean, data[:120]))

    def gem(path, want, clean=True, server="gemini"):
        url = "%s%s\r\n" % (site.url("gemini", server), path)
        expect("%s %s" % (server, path), server, url.encode(), want,
               tls=server, clean=clean)

    expect("gopher menu", "gopher", b"\r\n", b"test gopher hole")
    expect("gopher text", "gopher", b"/about.txt\r\n", b"..A line")
    expect("gopher search", "gopher", b"/search\tmoles\r\n", b"moles")
    expect("gopher image", "gopher", b"/picture.gif\r\n", b"GIF8")
    expect("gopher error", "gopher", b"/no\r\n", b"3Not found")
    expect("finger list", "finger", b"\r\n", b"Login")
    for user in (b"gopher", b"gemini", b"pointer"):
        expect("finger " + user.decode(), "finger", user + b"\r\n",
               b"Login: " + user)
    expect("finger /W", "finger", b"/W gopher\r\n", b"G. Burrows")
    expect("finger unknown", "finger", b"nobody\r\n", b"no such user")
    for path, want in (("/", b"2 text/gemini\r\n# Geomys+"),
                       ("/long", b"# Marching"), ("/text", b"2 text/plain"),
                       ("/redirect", b"3 /long"), ("/broken", b"5 "),
                       ("/nope", b"4 ")):
        expect("spartan " + path, "spartan",
               ("%s %s 0\r\n" % (args.host, path)).encode(), want)
    expect("spartan upload", "spartan",
           ("%s /echo 5\r\nhello" % args.host).encode(), b"hello")
    for path, want in (("", b"test nex station"), ("/", b"test nex"),
                       ("station/", b"The station"),
                       ("station/platform.txt", b"Mind the gap"),
                       ("timetable.txt", b"NIGHT EXPRESS"),
                       ("../../servers.py", b"not found"),
                       ("nothing", b"not found")):
        expect("nex '%s'" % path, "nex", (path + "\n").encode(), want)
    for path, want in (
            ("/", b"20 text/gemini"), ("/long", b"Station 40"),
            ("/long?q", b"You sent: q"), ("/?a%20b", b"You sent: a b"),
            ("/docs", b"31 /docs/"), ("/docs/", b"# Docs"),
            ("/docs/page", b"# A page"), ("/text", b"20 text/plain"),
            ("/image", b"20 image/gif\r\nGIF8"), ("/input", b"10 "),
            ("/input?Gus", b"You typed: Gus"), ("/secret", b"11 "),
            ("/secret?x", b"You typed: x"), ("/redirect", b"30 docs/page"),
            ("/moved", b"31 gemini://"),
            ("/redirect-loop", b"30 /redirect-loop"),
            ("/redirect-cross", b"30 gopher://"), ("/temp", b"40 "),
            ("/missing", b"51 "), ("/cert", b"60 "), ("/slow", b"line 9"),
            ("/bytes", b"own TLS record")):
        gem(path, want)
    gem("/abrupt", b"ends in the mid", clean=False)
    gem("/cut", b"", clean=False)
    gem("/", b"20 ", server="gemini_alt")
    expect("gemini bad request", "gemini", b"http://x/\r\n", b"59 ",
           tls="gemini")
    der = []
    for name in ("gemini", "gemini_alt"):
        with open(certs[name]) as f:
            der.append(ssl.PEM_cert_to_DER_cert(f.read()))
    check("second port has a different certificate", der[0] != der[1])

    for server in servers:
        server.shutdown()
        server.server_close()
    print("%d/%d passed (%s%s)" % (sum(results), len(results), args.key,
                                   ", TLS 1.2 only" if args.tls12 else ""))
    return 0 if all(results) else 1


def main():
    p = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    p.add_argument("--bind", default="127.0.0.1", help="listen address")
    p.add_argument("--host", help="name used in links and certificates "
                   "(default: the listen address)")
    p.add_argument("--real-ports", action="store_true",
                   help="70, 79, 300, 1900, 1965, 1966")
    for name, port in HIGH.items():
        p.add_argument("--%s-port" % name.replace("_", "-"), type=int,
                       help="default %d" % port)
    p.add_argument("--key", choices=["rsa", "ecdsa", "ed25519"],
                   default="rsa", help="certificate key type")
    p.add_argument("--tls12", "--tls12-only", action="store_true",
                   help="refuse TLS 1.3")
    p.add_argument("--delay", type=float, default=0.02,
                   help="seconds per byte on /bytes (/slow: 50x per line)")
    p.add_argument("--selftest", action="store_true",
                   help="start on free ports, fetch every route, exit")
    args = p.parse_args()
    if not args.host:
        args.host = "127.0.0.1" if args.bind == "0.0.0.0" else args.bind

    with tempfile.TemporaryDirectory(prefix="smolnet-") as certdir:
        if args.selftest:
            return selftest(args, certdir)
        defaults = REAL if args.real_ports else HIGH
        ports = {n: getattr(args, n + "_port") or defaults[n] for n in HIGH}
        try:
            site, servers, _ = start(args, ports, certdir, False)
        except PermissionError:
            sys.exit("Ports below 1024 need root (or CAP_NET_BIND_SERVICE).")
        for name in HIGH:
            print("%-11s %s:%d" % (name, args.bind, site.ports[name]))
        print("certificates: %s, %s. Ctrl-C stops." %
              (args.key, "TLS 1.2" if args.tls12 else "TLS 1.2 and 1.3"),
              flush=True)
        try:
            while True:
                time.sleep(3600)
        except KeyboardInterrupt:
            return 0


if __name__ == "__main__":
    sys.exit(main())
