"""A loopback-only, temporary Smart HTTP remote for the SrvrOS guest tests."""
from contextlib import contextmanager, ExitStack
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
import base64
import hmac
import os
import secrets
from pathlib import Path
import ssl
import subprocess
import tempfile
import threading
from urllib.parse import urlsplit

HOST = "10.0.2.2"  # QEMU user networking's alias for the host loopback
PATH = "/project.git"
LIMIT = 16 * 1024 * 1024


class Remote:
    def __init__(self, root):
        self.root = root
        self.env = {"HOME": str(root), "PATH": os.environ["PATH"], "LC_ALL": "C",
                    "GIT_CONFIG_NOSYSTEM": "1", "GIT_CONFIG_GLOBAL": os.devnull,
                    "GIT_AUTHOR_NAME": "Fixture", "GIT_COMMITTER_NAME": "Fixture",
                    "GIT_AUTHOR_EMAIL": "fixture@example.invalid",
                    "GIT_COMMITTER_EMAIL": "fixture@example.invalid"}
        self.repo = root / "project.git"
        self.requests = []
        self.password = secrets.token_hex(24)
        self.private = False
        self.denied = 0
        self.push_trailer = b"0000"
        self.pack_trailer = b""
        self.interrupt_packs = 0
        self.git("init", "--quiet", "--bare", "--object-format=sha1", "-b", "main", self.repo)
        self.git("config", "http.receivepack", "true")
        self.first = self.advance("hello.txt", "seed from server")

    def git(self, *args, data=None):
        return subprocess.run(["git", *args], cwd=self.repo if self.repo.exists() else self.root,
                              env=self.env, input=data, stdout=subprocess.PIPE, check=True,
                              timeout=30).stdout.decode().strip()

    def advance(self, name, value):
        parent = self.git("rev-parse", "HEAD") if hasattr(self, "first") else ""
        self.git("read-tree", parent if parent else "--empty")
        blob = self.git("hash-object", "-w", "--stdin", data=(value+"\n").encode())
        self.git("update-index", "--add", "--cacheinfo", f"100644,{blob},{name}")
        args = ["-p", parent] if parent else []
        commit = self.git("commit-tree", self.git("write-tree"), *args, "-m", value)
        self.git("update-ref", "refs/heads/main", commit, parent)
        return commit

    def verify(self, commit, parent):
        if (self.git("rev-parse", "HEAD") != commit or self.git("rev-parse", "HEAD^") != parent or
                self.git("show", "HEAD:guest.txt") != "sent from client" or
                self.git("show", "HEAD:server.txt") != "server update"):
            raise RuntimeError("wrong remote commit, parent or contents")
        self.git("fsck", "--strict", "--full")
        for service in ("git-upload-pack", "git-receive-pack"):
            if ("POST", PATH+"/"+service) not in self.requests:
                raise RuntimeError("missing Smart HTTP " + service)


class Handler(BaseHTTPRequestHandler):
    protocol_version = "HTTP/1.1"

    def handle(self):
        try:
            super().handle()
        except (ConnectionResetError, BrokenPipeError, ssl.SSLEOFError):
            # A client that rejects the host name may abort before sending HTTP.
            return

    def serve(self):
        remote = self.server.remote
        if self.path == "/probe" and self.command == "GET":
            data = b"HTTPS_PROBE_OK\n"
            remote.requests.append((self.command, self.path))
            self.send_response(200)
            self.send_header("Content-Length", str(len(data)))
            self.send_header("Connection", "close")
            self.end_headers()
            self.wfile.write(data)
            self.close_connection = True
            return
        auth = self.headers.get("Authorization", "")
        expected = "Basic " + base64.b64encode(("guest:"+remote.password).encode()).decode()
        if remote.private and not hmac.compare_digest(auth, expected):
            remote.denied += 1
            self.send_response(401)
            self.send_header("WWW-Authenticate", 'Basic realm="test"')
            self.send_header("Content-Length", "0")
            self.send_header("Connection", "close")
            self.end_headers()
            self.close_connection = True
            return
        if not remote.private and auth:
            self.send_error(403)
            return
        path = urlsplit(self.path)
        if self.command == "GET":
            valid = (path.path == PATH + "/info/refs" and
                     path.query in ("service=git-upload-pack", "service=git-receive-pack"))
        else:
            valid = not path.query and path.path in (PATH+"/git-upload-pack", PATH+"/git-receive-pack")
        if not valid or self.headers.get("Transfer-Encoding"):
            self.send_error(400)
            return
        length = self.headers.get("Content-Length", "0")
        if not length.isdigit() or len(length) > 9 or int(length) > LIMIT:
            self.send_error(413)
            return
        body = self.rfile.read(int(length))
        if len(body) != int(length):
            self.send_error(400)
            return
        env = dict(remote.env, GIT_PROJECT_ROOT=str(remote.root), GIT_HTTP_EXPORT_ALL="1",
                   PATH_INFO=path.path, QUERY_STRING=path.query, REQUEST_METHOD=self.command,
                   CONTENT_TYPE=self.headers.get("Content-Type", ""), CONTENT_LENGTH=length,
                   REMOTE_ADDR=self.client_address[0], SERVER_PROTOCOL="HTTP/1.1")
        result = subprocess.run(["git", "http-backend"], cwd=remote.root, env=env,
                                input=body, stdout=subprocess.PIPE, timeout=30, check=True)
        headers, content = result.stdout.split(b"\r\n\r\n", 1)
        fields = dict(row.split(": ", 1) for row in headers.decode("latin-1").splitlines())
        if (self.command == "POST" and path.path == PATH + "/git-receive-pack" and
                fields.get("Content-Type") == "application/x-git-receive-pack-result"):
            # GitHub sends another flush after the report-status flush.
            content += remote.push_trailer
        download = fields.get("Content-Type") == "application/x-git-upload-pack-result"
        if download:
            content += remote.pack_trailer
        self.send_response(int(fields.pop("Status", "200").split()[0]))
        for key, value in fields.items():
            if key.lower() not in ("connection", "content-length"):
                self.send_header(key, value)
        self.send_header("Content-Length", str(len(content)))
        self.send_header("Connection", "close")
        self.end_headers()
        if download and remote.interrupt_packs:
            remote.interrupt_packs -= 1
            content = content[:len(content)//2]
        self.wfile.write(content)
        self.close_connection = True
        remote.requests.append((self.command, self.path))

    do_GET = do_POST = serve


class Server(ThreadingHTTPServer):
    def get_request(self):
        conn, addr = super().get_request()
        conn.settimeout(30)
        try:
            return self.context.wrap_socket(conn, server_side=True), addr
        except Exception:
            conn.close()
            raise


@contextmanager
def fixture(host=HOST):
    with tempfile.TemporaryDirectory(prefix="srvr-remote-") as temp, ExitStack() as stack:
        root = Path(temp)
        remote = Remote(root)
        def openssl(*args):
            subprocess.run(["openssl", *args], cwd=root, check=True, timeout=30,
                           stdout=subprocess.DEVNULL, stderr=subprocess.PIPE)

        key = ("-newkey", "ec", "-pkeyopt", "ec_paramgen_curve:P-256", "-noenc")
        openssl("req", "-x509", *key, "-days", "2", "-subj", "/CN=Srvr disposable CA",
                "-addext", "basicConstraints=critical,CA:TRUE",
                "-addext", "keyUsage=critical,keyCertSign,cRLSign",
                "-keyout", "ca.key", "-out", "ca.pem")
        remote.ca = root / "ca.pem"

        def endpoint(ip):
            openssl("req", "-new", *key, "-subj", "/CN="+ip,
                    "-keyout", "server.key", "-out", "server.csr")
            (root/"extensions").write_text("basicConstraints=critical,CA:FALSE\n"
                "keyUsage=critical,digitalSignature\nextendedKeyUsage=serverAuth\n"
                "subjectAltName=IP:"+ip+"\n")
            openssl("x509", "-req", "-in", "server.csr", "-CA", "ca.pem",
                    "-CAkey", "ca.key", "-CAcreateserial", "-days", "1",
                    "-extfile", "extensions", "-out", "server.pem")
            context = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
            context.minimum_version = ssl.TLSVersion.TLSv1_2
            context.load_cert_chain(root/"server.pem", root/"server.key")
            server = stack.enter_context(Server(("127.0.0.1", 0), Handler))
            server.remote = remote
            server.context = context
            thread = threading.Thread(target=server.serve_forever, daemon=True)
            thread.start()
            stack.callback(thread.join)
            stack.callback(server.shutdown)
            return f"https://{host}:{server.server_port}{PATH}"

        remote.url = endpoint(host)
        remote.wrong = endpoint("192.0.2.1")
        yield remote
