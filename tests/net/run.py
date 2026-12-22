#!/usr/bin/env python3
"""Runs a command while local HTTP and TLS servers are up.

    run.py DATA_DIR -- command...

Creates throwaway certificates (one valid, others wrong in one way each) with the
openssl command, and tells the program the ports through DATA_DIR/tmp/net-test.cfg.
With JELLYPS3_APP=1 it also prepares the application: server address and authority.
"""
import http.server
import os
import pathlib
import socket
import socketserver
import ssl
import struct
import subprocess
import sys
import tempfile
import threading
import time
import zlib

data = pathlib.Path(sys.argv[1])
command = sys.argv[sys.argv.index("--") + 1:]
work = pathlib.Path(tempfile.mkdtemp(prefix="jellyps3-net-"))


def openssl(*args):
    r = subprocess.run(["openssl", *map(str, args)], cwd=work, capture_output=True, text=True)
    if r.returncode:
        sys.exit(f"openssl {args[0]}: {r.stderr}")


def make_ca(name):
    openssl("req", "-x509", "-newkey", "rsa:2048", "-nodes", "-keyout", f"{name}.key", "-out", f"{name}.pem",
            "-days", "3650", "-subj", f"/CN=JellyPS3 test {name}")


def make_cert(name, ca, san, key="ec", dates=None):
    alg = ["-newkey", "rsa:" + key] if key != "ec" else ["-newkey", "ec", "-pkeyopt", "ec_paramgen_curve:P-256"]
    openssl("req", "-new", *alg, "-nodes", "-keyout", f"{name}.key", "-out", f"{name}.csr", "-subj", f"/CN={name}")
    (work / f"{name}.ext").write_text(f"subjectAltName={san}\nbasicConstraints=CA:FALSE\n")
    dates = dates or ["-days", "365"]
    openssl("x509", "-req", "-in", f"{name}.csr", "-CA", f"{ca}.pem", "-CAkey", f"{ca}.key",
            "-out", f"{name}.pem", "-extfile", f"{name}.ext", *dates)


class Handler(http.server.BaseHTTPRequestHandler):
    protocol_version = "HTTP/1.1"
    ports = {}

    def log_message(self, *a):
        pass

    def answer(self, body, status=200, headers=()):
        self.send_response(status)
        for k, v in headers:
            self.send_header(k, v)
        self.send_header("Content-Length", str(len(body)))
        self.end_headers()
        self.wfile.write(body)

    def do_POST(self):
        body = self.rfile.read(int(self.headers.get("Content-Length", 0)))
        if self.path == "/redirect-post":
            return self.answer(b"", 307, [("Location", f"https://good.test:{self.ports['other']}/echo")])
        self.answer(self.command.encode() + b" " + self.headers.get("Content-Type", "").encode() + b" " + body)

    def do_GET(self):
        p, port = self.path, self.ports
        if p == "/hello":
            self.answer(b"hello", headers=[("Content-Type", "text/plain")])
        elif p == "/System/Info/Public":  # what a Jellyfin server says to anyone
            self.answer(b'{"ServerName":"Test","Version":"12.4.0","ProductName":"Jellyfin Server"}',
                        headers=[("Content-Type", "application/json")])
        elif p == "/echo":
            self.answer(str(self.headers).encode())
        elif p == "/missing":
            self.answer(b"no", 404)
        elif p == "/redirect-same":
            self.answer(b"", 302, [("Location", "/echo")])
        elif p == "/redirect-host":
            self.answer(b"", 302, [("Location", f"https://alias.test:{port['good']}/echo")])
        elif p == "/redirect-port":
            self.answer(b"", 302, [("Location", f"https://good.test:{port['other']}/echo")])
        elif p == "/redirect-http":
            self.answer(b"", 302, [("Location", f"http://good.test:{port['http']}/echo")])
        elif p == "/redirect-https":
            self.answer(b"", 302, [("Location", f"https://good.test:{port['good']}/hello")])
        elif p == "/redirect-file":
            self.answer(b"", 302, [("Location", "file:///etc/passwd")])
        elif p == "/loop":
            self.answer(b"", 302, [("Location", "/loop")])
        elif p == "/big":
            self.answer(bytes(i * 7 % 251 for i in range(1000000)))
        elif p == "/chunked":
            self.send_response(200)
            self.send_header("Transfer-Encoding", "chunked")
            self.end_headers()
            for part in (b"one,", b"two,", b"three"):
                self.wfile.write(b"%x\r\n%s\r\n" % (len(part), part))
            self.wfile.write(b"0\r\n\r\n")
        elif p == "/cut":
            self.send_response(200)
            self.send_header("Content-Length", "1000")
            self.end_headers()
            self.wfile.write(b"partial")
            self.wfile.flush()
            self.close_connection = True
        elif p == "/stall":
            self.send_response(200)
            self.send_header("Content-Length", "1000")
            self.end_headers()
            self.wfile.write(b"partial")
            self.wfile.flush()
            time.sleep(5)
            self.close_connection = True
        elif p == "/slow":
            time.sleep(4)
            self.answer(b"late")
        else:
            self.answer(b"?", 404)


class Server(socketserver.ThreadingMixIn, http.server.HTTPServer):
    daemon_threads = True
    context = None

    def handle_error(self, request, client_address):
        pass  # refused handshakes are what many tests are about

    def finish_request(self, request, client_address):
        if self.context:
            request.settimeout(10)
            request = self.context.wrap_socket(request, server_side=True)
        super().finish_request(request, client_address)
        if self.context:
            try:
                request.unwrap()
            except OSError:
                pass


def serve(cert=None, version=None):
    s = Server(("127.0.0.1", 0), Handler)
    if cert:
        s.context = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
        s.context.set_ciphers("DEFAULT:@SECLEVEL=0")
        s.context.load_cert_chain(work / f"{cert}.pem", work / f"{cert}.key")
        # Follow the client's order, like Cloudflare does for phones.
        s.context.options &= ~ssl.OP_CIPHER_SERVER_PREFERENCE
        if version:
            s.context.minimum_version = s.context.maximum_version = version
    threading.Thread(target=s.serve_forever, daemon=True).start()
    return s.server_address[1]


def serve_old_tls():
    """Answers any ClientHello with a TLS 1.0 ServerHello, which modern libraries cannot send."""
    hello = b"\x03\x01" + b"\x11" * 32 + b"\x00" + b"\xc0\x13" + b"\x00"
    message = b"\x02" + struct.pack(">I", len(hello))[1:] + hello
    record = b"\x16\x03\x01" + struct.pack(">H", len(message)) + message
    s = socket.create_server(("127.0.0.1", 0))

    def loop():
        while True:
            c, _ = s.accept()
            c.recv(4096)
            c.sendall(record)
            time.sleep(0.2)
            c.close()
    threading.Thread(target=loop, daemon=True).start()
    return s.getsockname()[1]


make_ca("ca")
make_ca("stranger")
names = "DNS:good.test,DNS:alias.test,IP:127.0.0.1"
make_cert("good", "ca", names)
make_cert("rsa", "ca", names, key="2048")
make_cert("wronghost", "ca", "DNS:elsewhere.test")
make_cert("expired", "ca", names, dates=["-not_before", "20200101000000Z", "-not_after", "20210101000000Z"])
make_cert("future", "ca", names, dates=["-not_before", "20900101000000Z", "-not_after", "20910101000000Z"])
make_cert("untrusted", "stranger", names)
make_cert("weak", "ca", names, key="1024")

ports = {
    "good": serve("good"), "other": serve("good"), "http": serve(),
    "tls12": serve("rsa", ssl.TLSVersion.TLSv1_2), "tls13": serve("rsa", ssl.TLSVersion.TLSv1_3),
    "tls10": serve_old_tls(),
    **{n: serve(n) for n in ("wronghost", "expired", "future", "untrusted", "weak")},
}
closed = socket.create_server(("127.0.0.1", 0))
ports["closed"] = closed.getsockname()[1]
closed.close()
Handler.ports = ports

(data / "tmp").mkdir(parents=True, exist_ok=True)
(data / "tmp/net-ca.pem").write_bytes((work / "ca.pem").read_bytes())
(data / "tmp/net-stranger.pem").write_bytes((work / "stranger.pem").read_bytes())
answerer = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
answerer.bind(("127.0.0.1", 0))
ports["discovery"] = answerer.getsockname()[1]


def discovery():  # the first question is lost; then nonsense comes before the answers
    asked = 0
    while True:
        question, who = answerer.recvfrom(200)
        asked += 1
        if question != b"Who is JellyfinServer?" or asked % 2:
            continue
        for a in (b"\x00\xff{", b'{"Address":"http://192.168.1.2:8096","Id":"a","Name":"Salon"}',
                  b'{"Address":"http://192.168.1.2:8096","Id":"a","Name":"Salon"}', b'{"Address":"https://jelly.example.org","Id":"b","Name":"B"}'):
            answerer.sendto(a, who)


threading.Thread(target=discovery, daemon=True).start()
(data / "tmp/net-test.cfg").write_text("".join(f"{k} {v}\n" for k, v in ports.items()))
if os.environ.get("JELLYPS3_APP"):
    (data / "config").mkdir(exist_ok=True)
    (data / "config/ca.pem").write_bytes((work / "ca.pem").read_bytes())
    settings = f"language=en\nserver=https://127.0.0.1:{ports['tls13']}\n".encode()
    (data / "config/settings.cfg").write_bytes(settings + b"#crc=%08x\n" % zlib.crc32(settings))
status = subprocess.run(command).returncode
for f in work.iterdir():
    f.unlink()
work.rmdir()
sys.exit(status)
