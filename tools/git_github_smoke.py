"""Opt-in private GitHub validation on a trusted SrvrOS VM and disposable repo.

Run only with a dedicated private test repository owned by the active gh
account. This adds two files and commits on main. The VM receives the
account's credential via a read-only temporary RAM disk. It must be trusted.
"""
import argparse
import base64
import json
import mmap
import os
from pathlib import Path
import re
import resource
import secrets
import shutil
import subprocess
import tempfile

from devkit.git_credentials import credential_device, record
from exfat_test_image import check_clean_image
from git_https_smoke import devices, shell
from selfhost_smoke import command, run_guest, UEFI_LOADER


def gh(*args, data=None):
    result = subprocess.run(["gh", *args], input=data, capture_output=True, timeout=60,
                            env={**os.environ, "GH_HOST": "github.com", "GH_PROMPT_DISABLED": "1"})
    if result.returncode:
        raise RuntimeError("GitHub CLI operation failed: " + args[0])
    return result.stdout


def github_test(args):
    resource.setrlimit(resource.RLIMIT_CORE, (0, 0))
    os.umask(0o077)
    name = args.repo
    if not re.fullmatch(r"[A-Za-z0-9-]+/srvros-https-test-[0-9a-f]{10}", name):
        raise ValueError("expected OWNER/srvros-https-test-<10 hex digits>")
    user = json.loads(gh("api", "user"))["login"]
    endpoint = "repos/" + name
    info = json.loads(gh("api", endpoint))
    if (info["full_name"] != name or not info["private"] or info["owner"]["login"] != user
            or info["default_branch"] != "main" or info["fork"]):
        raise ValueError("expected an owned, private, non-fork test repository on main")
    url = "https://github.com/" + name + ".git"
    attempt = secrets.token_hex(4)
    update_file = "server-" + attempt + ".txt"
    guest_file = "guest-" + attempt + ".txt"
    base = args.evidence.resolve()
    base.mkdir(parents=True, exist_ok=False)
    work = base/"work.exfat"
    shutil.copyfile(args.installed, work)
    print(check_clean_image(work), flush=True)

    def main_commit():
        return json.loads(gh("api", endpoint + "/commits/main"))

    initial = main_commit()["sha"]
    print("Private test repository", url, initial, flush=True)

    def guest(qmp, wait, serial, evidence, output):
        if UEFI_LOADER not in output or b"rng=ready" not in output:
            raise RuntimeError("missing UEFI boot or virtio entropy")
        command(serial, wait, "mount exfat virtio0 /devkit", b"type=exfat mode=rw", 180)
        command(serial, wait, "mount exfat virtio1 /auth", b"type=exfat mode=ro", 120)
        run = shell(wait, serial, output)
        run("source /devkit/sdk/env.sh")
        run("git --version", "git version 2.56.1.srvros")
        run("dhcp", "dhcp: 10.0.2.15")
        run("cd /devkit")
        report = run(f"git clone {url} denied-{attempt}", status=128)
        if not any(b"HTTP 401" in line or b"HTTP 403" in line for line in report):
            raise RuntimeError("expected anonymous GitHub denial: " + repr(report[-8:]))
        print("GitHub anonymous denial PASS", flush=True)
        run("export SRVR_GIT_CREDENTIAL_FILE=/auth/sdk/remote")
        run(f"git clone {url} github-{attempt}")
        run("cd github-" + attempt)
        run("git config --get remote.origin.url", url)
        run("git rev-parse HEAD", initial)
        print("Authenticated clone PASS", initial, flush=True)

        server_text = "Update from GitHub " + attempt
        update = json.loads(gh("api", "--method", "PUT", endpoint + "/contents/" + update_file,
                               "-f", "message=SrvrOS fetch fixture " + attempt,
                               "-f", "content=" + base64.b64encode((server_text+"\n").encode()).decode(),
                               "-f", "branch=main"))["commit"]
        if [p["sha"] for p in update["parents"]] != [initial]:
            raise RuntimeError("unexpected update ancestry")
        run("git fetch")
        run("git rev-parse HEAD", initial)
        run("git rev-parse origin/main", update["sha"])
        print("Authenticated fetch PASS", update["sha"], flush=True)
        run("git pull --ff-only")
        run("git rev-parse HEAD", update["sha"])
        run("cat " + update_file, server_text)
        print("Authenticated pull PASS", flush=True)
        run("git config user.name SrvrOS")
        run("git config user.email guest@example.invalid")
        guest_text = "Sent from SrvrOS " + attempt
        run(f"echo '{guest_text}' > {guest_file}")
        run("git add " + guest_file)
        run("git commit -m srvr-https-" + attempt)
        head, = [line.decode() for line in run("git rev-parse HEAD") if re.fullmatch(b"[0-9a-f]{40}", line)]
        run("git push")
        run("git rev-parse origin/main", head)
        tip = main_commit()
        blob = json.loads(gh("api", endpoint + "/contents/" + guest_file + "?ref=" + head))
        if (tip["sha"] != head or [p["sha"] for p in tip["parents"]] != [update["sha"]] or
                base64.b64decode(blob["content"]) != (guest_text+"\n").encode() or
                [f["filename"] for f in tip["files"]] != [guest_file]):
            raise RuntimeError("GitHub push verification failed")
        print("Authenticated push and GitHub verification PASS", head, flush=True)
        serial.sendall(b"exit\n")
        wait(b"srv> ", 30)
        command(serial, wait, "fsck /devkit", b"leaks=0 fat=0 errors=0 ok", 180)
        command(serial, wait, "sync", b"sync: complete", 120)

    query = f"protocol=https\nhost=github.com\npath={name}.git\n\n".encode()
    reply = gh("auth", "git-credential", "get", data=query)
    fields = dict(line.split(b"=", 1) for line in reply.splitlines() if b"=" in line)
    data = record(url, fields[b"username"].decode(), fields[b"password"].decode())
    try:
        with tempfile.TemporaryDirectory() as tmp, credential_device(data) as auth:
            run_guest("qemu-system-x86_64", None, base, Path(tmp), args.image.resolve(), guest,
                      "1536M", usb_boot=True, extra_devices=devices(work, args.kvm)+auth,
                      private_serial=True)
    finally:
        # Check the whole device, including unused clusters, for either form
        # of this test credential. Report only the result.
        encoded = base64.b64encode(fields[b"username"] + b":" + fields[b"password"])
        with work.open("rb") as stream, mmap.mmap(stream.fileno(), 0, access=mmap.ACCESS_READ) as disk:
            if disk.find(fields[b"password"]) != -1 or disk.find(encoded) != -1:
                raise RuntimeError("unexpected credential persistence")
        print("No token or Basic credential on the developer volume", flush=True)
    print(check_clean_image(work), flush=True)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for option in ("image", "installed", "evidence"):
        parser.add_argument(option, type=Path)
    parser.add_argument("--kvm", action="store_true")
    parser.add_argument("--write-private-test-repo", dest="repo", required=True)
    github_test(parser.parse_args())
