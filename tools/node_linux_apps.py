#!/usr/bin/env python3
"""Run the Linux-built Node mirror and journal against local fixtures in QEMU."""
import argparse
from contextlib import contextmanager
import gzip
from http.client import HTTPConnection
import io
import json
import os
from pathlib import Path
import re
import shutil
import signal
import socket
import socketserver
import subprocess
import sys
import tarfile
import tempfile
import threading
import time

from desktop_foundation_smoke import QMP
from inspect_hardware_test import Reader
from node_runtime_smoke import read_for, read_until, run_status


CATALOG = json.dumps([{"id": i, "title": f"entry {i}"} for i in range(160)]).encode()
ENTRY = "catalog imported ✓".encode()
LOCAL = "127.0.0.1"


def pack_npm(directory):
    """Produce a deterministic npm tarball without executing package code."""
    data = io.BytesIO()
    with tarfile.open(fileobj=data, mode="w", format=tarfile.USTAR_FORMAT) as archive:
        for path in sorted(directory.rglob("*")):
            if path.is_file():
                info = tarfile.TarInfo("package/" + path.relative_to(directory).as_posix())
                info.size = path.stat().st_size
                with path.open("rb") as source:
                    archive.addfile(info, source)
    return gzip.compress(data.getvalue(), mtime=0)


def npm_programs(args):
    """Tools shared by the npm images, including both launcher names."""
    return [f"node={args.build}/node.stripped", f"sh={args.sh}", f"env={args.env}",
            f"npm={args.build}/npm", f"npx={args.build}/npm"]


def stage_npm(source, root, native_build=None):
    """Stage the bundled CLI, dependencies and licenses on the guest volume."""
    def skip_docs(path, names):
        return {"docs", "man", "test", "tap-snapshots"} if Path(path) == source else set()

    npm = Path(shutil.copytree(source, root / "npm.app", ignore=skip_docs))
    adapter = Path(__file__).resolve().parents[1] / "ports/srvros/node/linux/runtime/npm/stage.py"
    args = [native_build] if native_build else []
    subprocess.run([sys.executable, adapter, npm, *args], check=True)
    return npm


class DNS(socketserver.BaseRequestHandler):
    def handle(self):
        packet, sock = self.request
        for name in (b"catalog", b"missing"):
            question = b"\x07" + name + b"\x04test\x00\x00\x01\x00\x01"
            if packet[12:12 + len(question)].lower() != question:
                continue
            # Echo ID and question. Return one IPv4 A record or NXDOMAIN.
            header = "81800001000100000000" if name == b"catalog" else "81830001000000000000"
            reply = packet[:2] + bytes.fromhex(header) + packet[12:12 + len(question)]
            if name == b"catalog":
                reply += bytes.fromhex("c00c000100010000001e0004") + socket.inet_aton("10.0.2.2")
            sock.sendto(reply, self.client_address)


class Origin(socketserver.StreamRequestHandler):
    def handle(self):
        self.connection.settimeout(15)
        line = self.rfile.readline(256)
        if line == b"MANIFEST\n":
            self.wfile.write(b"[catalog]\npath=/catalog.json\nsize=%d\n" % len(CATALOG))
        elif line == b"GET /catalog.json HTTP/1.1\r\n":
            headers = []
            for _ in range(32):
                field = self.rfile.readline(1024)
                if field == b"\r\n":
                    break
                headers.append(field.lower())
            if b"host: catalog.test\r\n" in headers:
                self.wfile.write(b"HTTP/1.1 200 OK\r\nConnection: close\r\n"
                                 b"Content-Length: %d\r\n\r\n" % len(CATALOG) + CATALOG)


@contextmanager
def serving(server):
    with server:
        worker = threading.Thread(target=server.serve_forever)
        worker.start()
        try:
            yield server.server_address[1]
        finally:
            server.shutdown()
            worker.join()


@contextmanager
def guest(args, disk, *, entropy=True, memory="768M", crash=False, virtio_disk=False, workspace=None,
          network=True, link=None, second_link=None):
    monitor = disk.with_suffix(".qmp")
    serial, console = socket.socketpair()
    with serial, console:
        cmd = [args.qemu, "-M", "q35", "-m", memory, "-cdrom", args.iso,
               "-boot", "d", "-display", getattr(args, "display", "none"), "-monitor", "none", "-no-reboot",
               "-chardev", f"socket,id=console,fd={console.fileno()}",
               "-serial", "chardev:console",
               "-qmp", f"unix:{monitor},server=on,wait=off",
               "-drive", f"if=none,id=apps,file={disk},format=raw"]
        if link is not None:
            cmd += ["-netdev", f"socket,id=lan,fd={link.fileno()}", "-device", "e1000,netdev=lan,mac=52:54:00:12:34:56"]
            if second_link is not None:
                cmd += ["-netdev", f"socket,id=lan2,fd={second_link.fileno()}",
                        "-device", "virtio-net-pci,disable-legacy=on,netdev=lan2,mac=52:54:00:12:34:57"]
        elif network:
            cmd += ["-netdev", "user,id=lan", "-device", "e1000,netdev=lan"]
        else:
            cmd += ["-nic", "none"]
        if virtio_disk:
            cmd += ["-device", "virtio-blk-pci,drive=apps,disable-legacy=on"]
        else:
            cmd += ["-device", "ich9-ahci,id=ahci", "-device", "ide-hd,drive=apps,bus=ahci.0"]
        if workspace is not None:
            cmd += ["-drive", f"if=none,id=work,file={workspace},format=raw",
                    "-device", "virtio-blk-pci,drive=work,disable-legacy=on"]
        cmd += getattr(args, "credential_devices", [])
        if args.kvm:
            cmd += ["-accel", "kvm", "-cpu", "host,-rdrand"]
        else:
            cmd += ["-cpu", "qemu64,-rdrand"]
        if entropy:
            cmd += ["-object", "rng-random,id=rng0,filename=/dev/urandom",
                    "-device", "virtio-rng-pci,rng=rng0,disable-legacy=on"]
        fds = [console.fileno()] if link is None else [console.fileno(), link.fileno()]
        if second_link is not None:
            fds.append(second_link.fileno())
        with subprocess.Popen(cmd, pass_fds=fds) as vm:
            console.close()
            try:
                serial.settimeout(0.2)
                boot = read_until(serial, b"srv> ", 45)
                if b"srv> " not in boot:
                    raise RuntimeError(f"no monitor prompt: {boot[-300:]!r}")
                qmp = QMP(monitor)
                with qmp.sock, qmp.stream:
                    yield serial, qmp
                    if crash:
                        # Deliberately bypass both guest shutdown and QEMU's
                        # graceful exit. Only use on a disposable disk.
                        vm.kill()
                        if vm.wait(10) != -signal.SIGKILL:
                            raise RuntimeError("QEMU did not exit via SIGKILL")
                        print("QEMU killed with guest transactions open", flush=True)
            finally:
                vm.terminate()
                try:
                    vm.wait(5)
                except subprocess.TimeoutExpired:
                    vm.kill()


class App:
    def __init__(self, serial, command, *, program="node"):
        self.serial = serial
        if program == "node" and not command.startswith("/"):
            command = "/fat/bin/" + command
        executable = program if program.startswith("/") else "/fat/bin/" + program
        print(f"Running {executable} {command}".rstrip(), flush=True)
        line = f"run {executable} {command}".rstrip().encode()
        if len(line) >= 128:  # kernel/src/monitor.c LINE_MAX includes the NUL
            raise ValueError(f"monitor command exceeds 127 bytes ({len(line)})")
        serial.sendall(line + b"\n")
        launch = b""
        deadline = time.monotonic() + 120
        while time.monotonic() < deadline:
            launch += read_for(serial, 0.5)
            if b"run: entering" in launch or b"\nsrv> " in launch:
                break
        index = launch.find(b"run: entering")
        if index < 0:
            raise RuntimeError(f"launch failed: {launch[-400:]!r}")
        self.data = launch[index:]
        self.printed = 0

    def wait(self, marker=None, timeout=180):
        deadline = time.monotonic() + timeout
        while time.monotonic() < deadline:
            end = self.data.rfind(b"\n") + 1
            if end > self.printed:
                print(self.data[self.printed:end].decode(errors="replace").replace("\r", ""),
                      end="", flush=True)
                self.printed = end
            if marker and marker in self.data[:end]:
                return
            if run_status(self.data) is not None:
                if marker:
                    break
                return
            self.data += read_for(self.serial, 0.4)
        raise RuntimeError(f"expected {marker or 'exit'}: {self.data[-1500:]!r}")

    def finish(self, status, *markers, timeout=180):
        self.wait(timeout=timeout)
        text = self.data.decode(errors="replace").replace("\r", "")
        if run_status(self.data) != status:
            raise RuntimeError(f"expected status {status}")
        for marker in markers:
            if marker not in text.splitlines():
                raise RuntimeError(f"missing {marker!r}")


def request(port, method, path, status, expected, body=None, *, timeout=30):
    client = HTTPConnection(LOCAL, port, timeout=timeout)
    try:
        client.request(method, path, body, {"Connection": "close"})
        response = client.getresponse()
        data = response.read()
        print(method, path, response.status, len(data), "bytes", flush=True)
        if response.status != status or data != expected:
            raise RuntimeError(f"bad response: {response.status} {data[:100]!r}")
    finally:
        client.close()


def forward_port(app, qmp, marker, *, expected_port=None):
    app.wait(marker)
    match = re.search(re.escape(marker) + rb" (\d+)\r?\n", app.data)
    allowed = range(49152, 61000) if expected_port is None else (expected_port,)
    if not match or int(match[1]) not in allowed:
        raise RuntimeError(f"unexpected guest TCP port: {app.data[-300:]!r}")
    return expose_port(qmp, int(match[1]))


def expose_port(qmp, guest_port, port=None):
    if port is None:
        with socket.socket() as reserve:
            reserve.bind((LOCAL, 0))
            port = reserve.getsockname()[1]
    forward = f"hostfwd_add lan tcp:{LOCAL}:{port}-10.0.2.15:{guest_port}"
    error = qmp.call("human-monitor-command", {"command-line": forward})
    if error:
        raise RuntimeError(f"host forwarding failed: {error}")
    return port


def exercise(serial, qmp, dns, origin):
    args = f"{origin} 10.0.2.2:{dns}"
    app = App(serial, f"mirror.js catalog.test {args}")
    app.finish(0, "resolver 10.0.2.3", "localhost 127.0.0.1",
               "link eth0 10.0.2.15/24 52:54:00:12:34:56", "resolved catalog.test 10.0.2.2",
               f"manifest /catalog.json {len(CATALOG)}", "stored catalog.json",
               "stored backup.json", "mirrored 160")
    app = App(serial, "journal.js 4 0")
    port = forward_port(app, qmp, b"journal ready")
    request(port, "GET", "/catalog", 200, CATALOG)
    request(port, "POST", "/entries", 201, b"saved\n", ENTRY)
    app.wait(b"journal change journal.txt", 30)
    request(port, "GET", "/entries", 200, ENTRY + b"\n")
    request(port, "GET", "/missing", 404, b"not found\n")
    app.finish(0, "served 4", timeout=45)
    app = App(serial, f"mirror.js missing.test {args}")
    app.finish(1)
    if b"queryA ENOTFOUND missing.test" not in app.data:
        raise RuntimeError("expected NXDOMAIN")


def check_disk(disk):
    with disk.open("rb") as stream:
        stream.seek(100)
        reader = Reader(stream, f"{int.from_bytes(stream.read(4), 'little'):08x}")
        root = {name: entry for name, _, entry in reader.directory(reader.root)}
        directory = reader.stream_info(root["mirror"])
        actual = {name: b"".join(chunk for _, chunk in reader.chunks(*reader.stream_info(entry)))
                  for name, _, entry in reader.directory(*directory)}
    if actual != {"catalog.json": CATALOG, "backup.json": CATALOG, "journal.txt": ENTRY + b"\n"}:
        raise RuntimeError(f"unexpected files or contents on disk: {list(actual)}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--iso", required=True)
    parser.add_argument("--disk", type=Path, required=True)
    parser.add_argument("--qemu", default=os.environ.get("QEMU", "qemu-system-x86_64"))
    parser.add_argument("--kvm", action="store_true")
    args = parser.parse_args()
    with tempfile.TemporaryDirectory(dir=args.disk.parent) as temp:
        disk = Path(temp) / "apps.exfat"
        shutil.copyfile(args.disk, disk)
        with serving(socketserver.UDPServer((LOCAL, 0), DNS)) as dns, \
             serving(socketserver.TCPServer((LOCAL, 0), Origin)) as origin, \
             guest(args, disk) as (serial, qmp):
            exercise(serial, qmp, dns, origin)
        check_disk(disk)
    print("node-apps: guest exits and persisted files verified")


if __name__ == "__main__":
    main()
