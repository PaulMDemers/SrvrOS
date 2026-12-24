#!/usr/bin/env python3
"""Test Node's TLS client, HTTPS server and packaged npm in disposable Q35 guests."""
import argparse
import base64
import hashlib
from http.client import HTTPSConnection
import os
from pathlib import Path
import shutil
import socketserver
import ssl
import subprocess
import sys
import tempfile

from node_linux_apps import App, LOCAL, forward_port, guest, pack_npm, serving, stage_npm


def certificates(root):
    # The CA and origin private keys never enter the disk image.
    def openssl(*args):
        subprocess.run(["openssl", *args], cwd=root, check=True)

    def request(name, *options):
        openssl("req", "-new", "-newkey", "ec", "-pkeyopt", "ec_paramgen_curve:P-256",
                "-nodes", "-keyout", name + ".key", "-subj", "/CN=" + name, *options)

    request("ca", "-x509", "-days", "1", "-addext", "basicConstraints=critical,CA:TRUE",
            "-addext", "keyUsage=critical,keyCertSign,cRLSign", "-out", "ca.pem")
    for name, san in (("origin", "DNS:registry.test"), ("guest", "IP:" + LOCAL)):
        request(name, "-out", name + ".csr")
        (root / "ext").write_text("basicConstraints=critical,CA:FALSE\n"
                                  "keyUsage=critical,digitalSignature\n"
                                  "extendedKeyUsage=serverAuth\n"
                                  f"subjectAltName={san}\n")
        openssl("x509", "-req", "-in", name + ".csr", "-CA", "ca.pem", "-CAkey", "ca.key",
                "-days", "1", "-extfile", "ext", "-out", name + ".pem")


def digest(data, algorithm):
    return base64.b64encode(hashlib.new(algorithm, data).digest()).decode()


class Origin(socketserver.StreamRequestHandler):
    def handle(self):
        self.connection.settimeout(45)
        try:
            line = self.rfile.readline(256)
        except ssl.SSLError:
            # Two clients intentionally reject the certificate.
            return
        if line != b"GET /ini.tgz HTTP/1.1\r\n":
            return
        for _ in range(32):
            if self.rfile.readline(1024) == b"\r\n":
                data = self.server.package
                self.wfile.write(b"HTTP/1.1 200 OK\r\nConnection: close\r\n"
                                 b"Content-Length: %d\r\n\r\n" % len(data) + data)
                return


def exercise(args, root, disk, data):
    tls = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
    tls.load_cert_chain(root / "origin.pem", root / "origin.key")
    with guest(args, disk) as (serial, qmp):
        with socketserver.TCPServer((LOCAL, 0), Origin) as origin:
            origin.socket = tls.wrap_socket(origin.socket, server_side=True,
                                            do_handshake_on_connect=False)
            origin.package = data
            with serving(origin) as port:
                app = App(serial, f"/fat/apps/npm.app/fetch-package.js 10.0.2.2 {port}")
                app.finish(0, "OpenSSL 3.5.6", "WebCrypto digest and HMAC ok",
                           "rejected untrusted CA and wrong hostname", "download TLSv1.3",
                           "verified SHA-512", "loaded ini 6.0.0", timeout=300)

        app = App(serial, "package-server.js")
        port = forward_port(app, qmp, b"package ready")
        client = ssl.create_default_context(cafile=root / "ca.pem")
        client.maximum_version = ssl.TLSVersion.TLSv1_2
        conn = HTTPSConnection(LOCAL, port, context=client, timeout=60)
        try:
            conn.request("GET", "/ini.tgz", headers={"Connection": "close"})
            response = conn.getresponse()
            expected = "sha-256=:" + digest(data, "sha256") + ":"
            if (response.status != 200 or response.getheader("Content-Digest") != expected
                    or response.read() != data):
                raise RuntimeError("guest served incorrect package or digest")
        finally:
            conn.close()
        app.finish(0, "served TLSv1.2")
        app = App(serial, "/fat/apps/npm.app/bin/npm-cli.js --offline --no-progress --no-update-notifier "
                          "-C /fat/pkg pkg get version")
        app.finish(0, '"6.0.0"', timeout=300)

    with guest(args, disk, entropy=False) as (serial, _):
        app = App(serial, "package-server.js")
        app.finish(1)
        if b"OpenSSL could not seed the random generator" not in app.data:
            raise RuntimeError("expected startup to refuse missing entropy")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--iso", required=True)
    parser.add_argument("--node", type=Path, required=True)
    parser.add_argument("--npm", type=Path, required=True)
    parser.add_argument("--apps", type=Path, required=True)
    parser.add_argument("--qemu", default=os.environ.get("QEMU", "qemu-system-x86_64"))
    parser.add_argument("--kvm", action="store_true")
    args = parser.parse_args()
    with tempfile.TemporaryDirectory(dir=args.node.parent) as tmp:
        root = Path(tmp)
        certificates(root)
        data = pack_npm(args.npm / "node_modules/ini")
        (root / "ini.sri").write_text("sha512-" + digest(data, "sha512"))
        bundle = stage_npm(args.npm, root)
        shutil.copyfile(args.apps / "fetch-package.js", bundle / "fetch-package.js")
        disk = root / "tls.exfat"
        subprocess.run([sys.executable, Path(__file__).with_name("mk_exfat_image.py"), disk,
                        f"node={args.node}", f"--bundle={bundle}",
                        f"package-server.js={args.apps}/package-server.js",
                        *(f"{f}={root}/{f}" for f in ("ca.pem", "guest.pem", "guest.key", "ini.sri"))],
                       check=True)
        exercise(args, root, disk, data)
    print("node-tls: authenticated download, package server, offline npm and entropy checks passed")


if __name__ == "__main__":
    main()
