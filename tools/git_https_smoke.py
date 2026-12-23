"""Exercise native libcurl, TLS and Git against a loopback git-http-backend."""
import argparse
from contextlib import ExitStack
from pathlib import Path
import re
import shutil
import tempfile

from devkit.git_credentials import credential_device, record
from devkit.git_fixture import fixture, PATH
from devkit.https import sources
from devkit_smoke import check_run
from exfat_test_image import check_clean_image
from selfhost_smoke import command, run_guest, ovmf_args, UEFI_LOADER


def rng_devices():
    return ["-object", "rng-random,id=rng0,filename=/dev/urandom",
            "-device", "virtio-rng-pci,rng=rng0,disable-legacy=on"]


def devices(disk, kvm):
    flags = [*(["-accel", "kvm"] if kvm else []), *ovmf_args()]
    if disk is not None:
        flags.extend(["-drive", f"if=none,id=kit,file={disk},format=raw",
                      "-device", "virtio-blk-pci,drive=kit,disable-legacy=on"])
    return [*flags,
            "-netdev", "user,id=net0", "-device", "virtio-net-pci,netdev=net0,disable-legacy=on",
            *rng_devices()]


def shell(wait, serial, output):
    serial.sendall(b"run /fat/bin/sh\n")
    wait(b"srvsh ready", 30)
    wait(b" $ ", 30)

    def run(line, expected=None, status=0, timeout=240):
        start = len(output)
        serial.sendall((line + "; echo HTTPS_STATUS=$?\n").encode())
        wait(b"\nHTTPS_STATUS=", timeout)
        wait(b" $ ", 30)
        report = bytes(output[start:]).replace(b"\r", b"").splitlines()
        if (f"HTTPS_STATUS={status}".encode() not in report or
                (expected is not None and expected.encode() not in report)):
            raise RuntimeError(f"{line} failed: {report[-10:]!r}")
        return report
    return run


def exercise(run, remote, libs_only):
    run("source /devkit/sdk/env.sh")
    run("dhcp", "dhcp: 10.0.2.15")
    run("cd /devkit")
    ca = "/fat/tmp/test-ca.pem"
    for index, line in enumerate(remote.ca.read_text().splitlines()):
        run(f"echo '{line}' {'>>' if index else '>'} {ca}")
    probe = remote.url.removesuffix(PATH) + "/probe"
    wrong = remote.wrong.removesuffix(PATH) + "/probe"
    run(f"httpsget {probe} /devkit/sdk/certs.pem", status=60)
    run(f"httpsget {wrong} {ca}", status=60)
    if remote.requests:
        raise RuntimeError("received HTTP despite invalid certificate")
    run(f"httpsget {probe} {ca}", "HTTPS_PROBE_OK")
    print("TLS chain, identity and verified HTTPS GET passed", flush=True)
    if libs_only:
        return

    def rev(name):
        lines = run("git rev-parse " + name)
        ids = [line.decode() for line in lines if re.fullmatch(b"[0-9a-f]{40}", line)]
        if len(ids) != 1:
            raise RuntimeError(f"missing object ID: {lines[-6:]}")
        return ids[0]

    requests = len(remote.requests)
    run(f"git clone {remote.url} unknown-issuer", status=128)
    run(f"export GIT_SSL_CAINFO={ca}")
    run(f"git clone {remote.wrong} wrong-host", status=128)
    if len(remote.requests) != requests:
        raise RuntimeError("Git sent HTTP despite invalid certificate")
    print("Git TLS negative checks passed", flush=True)
    run("git --version", "git version 2.56.1.srvros")
    remote.private = True
    run(f"git clone {remote.url} unauthenticated", status=128)
    if remote.denied != 1:
        raise RuntimeError("expected an anonymous 401")
    run("export SRVR_GIT_CREDENTIAL_FILE=/auth/sdk/remote")
    run(f"git clone {remote.url}-other mismatched", status=128)
    if remote.denied != 1 or len(remote.requests) != requests:
        raise RuntimeError("contacted a server outside the credential scope")
    run(f"git clone {remote.url}")
    run("cd project")
    run("cat hello.txt", "seed from server")
    if rev("HEAD") != remote.first:
        raise RuntimeError("wrong clone revision")
    print("clone PASS", flush=True)
    update = remote.advance("server.txt", "server update")
    run("git fetch")
    if rev("refs/remotes/origin/main") != update or rev("HEAD") != remote.first:
        raise RuntimeError("fetch did not update only the tracking ref")
    print("fetch PASS", flush=True)
    run("git pull")
    run("cat server.txt", "server update")
    if rev("HEAD") != update:
        raise RuntimeError("wrong pull revision")
    print("pull PASS", flush=True)
    run("git config user.name SrvrOS")
    run("git config user.email guest@example.invalid")
    run("echo 'sent from client' > guest.txt")
    run("git add guest.txt")
    run("git commit -m guest")
    head = rev("HEAD")
    run("git push")
    remote.verify(head, update)
    if rev("refs/remotes/origin/main") != head:
        raise RuntimeError("tracking ref stale after push")
    print("push and remote fsck PASS", head, flush=True)
    # Exercise explicit arguments and make sure a stale client cannot
    # roll the server back, even when it has the newer objects locally.
    run("git pull --ff-only origin main")
    newer = remote.advance("later.txt", "remote ahead")
    run("git fetch origin")
    run("git push origin main", status=128)
    if remote.git("rev-parse", "HEAD") != newer or rev("HEAD") != head:
        raise RuntimeError("non-fast-forward push modified history")
    print("Rejected non-fast-forward push", flush=True)
    return head


def smoke(args):
    base = args.evidence.resolve()
    base.mkdir(parents=True, exist_ok=False)
    disk = base / "work.exfat"
    if args.sources or args.installed:
        shutil.copyfile(args.sources or args.installed, disk)
    else:
        sources(disk, args.ca, args.libs_only)
    print(check_clean_image(disk), flush=True)
    pushed = None

    def test(qmp, wait, serial, evidence, output):
        nonlocal pushed
        if UEFI_LOADER not in output or b"rng=ready" not in output:
            raise RuntimeError("no source-built UEFI loader or virtio RNG")
        command(serial, wait, "mount exfat virtio0 /devkit", b"type=exfat mode=rw", 180)
        if evidence.name == "session" and not args.installed:
            markers = [b"DEVKIT_CC_OK", b"MBEDTLS_LIBS_OK", b"MBEDTLS_CLIENT_HELLO_OK", b"CURL_READY"]
            if not args.libs_only:
                markers.append(b"GIT_HTTPS_READY")
            if not check_run(serial, wait, output, "build.sh", markers):
                raise RuntimeError("guest build failed")
            print("Native build passed", flush=True)
        if evidence.name == "session" and not args.libs_only:
            command(serial, wait, "mount exfat virtio1 /auth", b"type=exfat mode=ro", 120)
        run = shell(wait, serial, output)
        if evidence.name == "session":
            pushed = exercise(run, remote, args.libs_only)
        else:
            run("source /devkit/sdk/env.sh")
            run("cd /devkit/project")
            run("git rev-parse HEAD", pushed)
            run("git show HEAD:guest.txt", "sent from client")
            run("git diff --exit-code HEAD")
        serial.sendall(b"exit\n")
        wait(b"srv> ", 30)
        command(serial, wait, "fsck /devkit", b"leaks=0 fat=0 errors=0 ok", 180)
        command(serial, wait, "sync", b"sync: complete", 120)

    for name in (["session"] if args.libs_only else ["session", "reboot"]):
        logs = base / name
        logs.mkdir()
        with tempfile.TemporaryDirectory() as tmp, ExitStack() as stack:
            extra = devices(disk, args.kvm)
            if name == "session":
                remote = stack.enter_context(fixture())
                if not args.libs_only:
                    data = record(remote.url, "guest", remote.password)
                    extra.extend(stack.enter_context(credential_device(data)))
            run_guest(args.qemu, None, logs, Path(tmp), args.image.resolve(), test,
                      "1536M", usb_boot=True, extra_devices=extra)
        print(check_clean_image(disk), flush=True)


if __name__ == "__main__":
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("image", type=Path)
    p.add_argument("evidence", type=Path)
    inputs = p.add_mutually_exclusive_group()
    inputs.add_argument("--sources", type=Path)
    inputs.add_argument("--installed", type=Path)
    p.add_argument("--libs-only", action="store_true")
    p.add_argument("--ca", type=Path, default=Path("/etc/ssl/certs/ca-certificates.crt"))
    p.add_argument("--qemu", default="qemu-system-x86_64")
    p.add_argument("--kvm", action="store_true")
    smoke(p.parse_args())
