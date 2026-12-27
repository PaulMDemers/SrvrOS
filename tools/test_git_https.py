"""Exercise the staged Git client against local Git on x86-64 Linux."""
import os
from pathlib import Path
import pty
import select
import subprocess
import sys
import tempfile

from devkit.git_credentials import record
from devkit.git_fixture import fixture
from devkit.stage import PORTS


def test(root):
    git = root / "git"
    subprocess.run([sys.executable, PORTS/"git/stage.py", git, "--https"], check=True)
    subprocess.run([sys.executable, PORTS/"curl/stage.py", root/"curl"], check=True)
    # Use the staged public headers and Linux's libcurl for the fast host
    # test. The guest run separately compiles the target TLS and curl code.
    sources = [line+".c" for line in (git/"sources").read_text().splitlines()]
    subprocess.run(["cc", "-std=gnu99", "-fcommon", "-I.", "-Izlib", "-I../curl/include",
                    "-o", "git", *sources, "-Wl,-l:libcurl.so.4"], cwd=git, check=True)
    with fixture("127.0.0.1") as remote:
        env = dict(remote.env, GIT_SSL_CAINFO=str(remote.ca))
        cwd = root

        def client(*args, status=0):
            result = subprocess.run([git/"git", *args], cwd=cwd, env=env,
                                    capture_output=True, timeout=120)
            assert remote.password.encode() not in result.stdout + result.stderr
            if result.returncode != status:
                raise AssertionError((args, result.returncode, result.stderr))
            return result.stdout.decode().strip()

        client("clone", remote.wrong, "bad-host", status=128)
        client("clone", remote.url.replace("https:", "http:"), "plain-http", status=128)
        assert not remote.requests
        client("clone", remote.url.replace("https://", "https://user@"), "userinfo", status=128)
        remote.interrupt_packs = 1
        client("clone", remote.url, "anonymous")
        assert (root/"anonymous/hello.txt").read_text() == "seed from server\n"
        assert not list((root/"anonymous/.git/objects/pack").glob("tmp_pack_*"))
        remote.interrupt_packs = 3
        client("clone", remote.url, "interrupted", status=128)
        assert remote.interrupt_packs == 0
        assert not list((root/"interrupted/.git/objects/pack").iterdir())
        remote.private = True
        client("clone", remote.url, "missing", status=128)
        secret = root / "test-credential"
        env["SRVR_GIT_CREDENTIAL_FILE"] = str(secret)
        secret.write_bytes(record(remote.url, "guest", "wrong"))
        client("clone", remote.url, "denied", status=128)
        secret.write_bytes(record(remote.url + "-other", "guest", remote.password))
        client("clone", remote.url, "wrong-repository", status=128)
        for i, bad in enumerate([b"", b"truncated", b"a" * 2048,
                                 record(remote.url, "guest", remote.password) + b"extra\n",
                                 record(remote.url, "guest", remote.password).replace(b"guest", b"g\x00t")]):
            secret.write_bytes(bad)
            client("clone", remote.url, f"malformed-{i}", status=128)
        assert remote.denied == 2
        secret.write_bytes(record(remote.url, "guest", remote.password))
        client("clone", remote.url, "checkout")
        cwd = root / "checkout"
        assert client("rev-parse", "HEAD") == remote.first
        assert client("config", "--get", "remote.origin.url") == remote.url
        # Exercise Git's tty-only pager setup as well as redirected output.
        master, slave = pty.openpty()
        try:
            subprocess.run([git/"git", "show", "HEAD:hello.txt"], cwd=cwd, env=env,
                           stdout=slave, timeout=15, check=True)
            assert select.select([master], [], [], 5)[0]
            assert os.read(master, 1024).strip() == b"seed from server"
        finally:
            os.close(slave)
            os.close(master)
        update = remote.advance("server.txt", "server update")
        client("fetch", "origin")
        assert client("rev-parse", "origin/main") == update
        assert client("rev-parse", "HEAD") == remote.first
        client("pull", "--ff-only", "origin", "main")
        assert (cwd/"server.txt").read_text() == "server update\n"
        (cwd/"guest.txt").write_text("sent from client\n")
        client("add", "guest.txt")
        client("commit", "-m", "client")
        head = client("rev-parse", "HEAD")
        # Require a positive receive-pack response before updating tracking refs.
        remote.git("config", "http.receivepack", "false")
        client("push", status=128)
        assert remote.git("rev-parse", "HEAD") == update
        assert client("rev-parse", "origin/main") == update
        remote.git("config", "http.receivepack", "true")
        client("push", "origin", "main")
        remote.verify(head, update)

        def commit_file(text):
            (cwd/"next.txt").write_text(text + "\n")
            client("add", "next.txt")
            client("commit", "-m", text)
            return client("rev-parse", "HEAD")

        remote.push_trailer = b""
        head = commit_file("single flush")
        client("push")
        assert remote.git("rev-parse", "HEAD") == client("rev-parse", "origin/main") == head
        remote.push_trailer = b"00000000"
        changed = commit_file("unexpected trailer")
        client("push", status=128)
        assert remote.git("rev-parse", "HEAD") == changed
        assert client("rev-parse", "origin/main") == head
        head = changed
        ahead = remote.advance("ahead.txt", "remote ahead")
        client("fetch")
        client("push", status=128)
        assert remote.git("rev-parse", "HEAD") == ahead
        assert client("rev-parse", "HEAD") == head
        client("pull")
        assert client("rev-parse", "HEAD") == ahead
        subprocess.run(["git", "fsck", "--strict", "--full"], cwd=cwd, env=env, check=True)
        # A synthetic superproject pins an older commit. The destination
        # must match the gitlink, even when the advertised branch is ahead.
        remote.git("config", "uploadpack.allowReachableSHA1InWant", "true")
        remote.git("read-tree", ahead)
        modules = f'[submodule "demo"]\n  path = demo\n  url = {remote.url}\n'
        blob = remote.git("hash-object", "-w", "--stdin", data=modules.encode())
        for entry in [f"100644,{blob},.gitmodules", f"160000,{remote.first},demo"]:
            remote.git("update-index", "--add", "--cacheinfo", entry)
        parent = remote.git("commit-tree", remote.git("write-tree"), "-p", ahead, "-m", "gitlink")
        remote.git("update-ref", "refs/heads/main", parent, ahead)
        cwd = root
        client("clone", "--no-checkout", "--revision="+parent, remote.url, "pinned")
        cwd = root / "pinned"
        assert not (cwd / "hello.txt").exists()
        assert client("rev-parse", "HEAD") == parent
        client("reset", "--hard", "-q", "HEAD")
        client("submodule", "update", "--init", "hello.txt", status=128)
        client("submodule", "update", "--init", "demo")
        assert client("rev-parse", "HEAD") == parent
        cwd = cwd / "demo"
        assert client("rev-parse", "HEAD") == remote.first
        assert (cwd / "hello.txt").read_text() == "seed from server\n"
        assert not (cwd / "server.txt").exists()
        subprocess.run(["git", "fsck", "--strict", "--full"], cwd=cwd, env=env, check=True)
        assert list((cwd/".git/objects/pack").glob("pack-*.idx"))
        cwd = cwd.parent
        client("submodule", "update", "--init", "demo", status=128)
        other = root / "other-volume"
        client("submodule", "update", "--init", "--directory="+str(other), "demo")
        cwd = other
        assert client("rev-parse", "HEAD") == remote.first
        cwd = root
        remote.pack_trailer = b"unexpected"
        client("clone", remote.url, "trailing", status=128)
        assert not list((root/"trailing/.git/objects/pack").iterdir())
        remote.pack_trailer = b""
        # Cross the former 128 MiB pack and 32 MiB per-blob caps.
        # Check the persisted pack using a separate process and upstream Git.
        for name in ("one.bin", "two.bin"):
            blob = remote.git("hash-object", "-w", "--stdin", data=os.urandom(65 << 20))
            remote.git("update-index", "--add", "--cacheinfo", f"100644,{blob},{name}")
        large = remote.git("commit-tree", remote.git("write-tree"), "-p", parent, "-m", "large pack")
        remote.git("update-ref", "refs/heads/main", large, parent)
        cwd = root
        client("clone", remote.url, "large")
        cwd = root / "large"
        assert client("rev-parse", "HEAD") == large
        assert any(p.stat().st_size > 128 << 20 for p in (cwd/".git/objects/pack").glob("*.pack"))
        assert client("hash-object", "two.bin") == blob
        subprocess.run(["git", "fsck", "--strict", "--full"], cwd=cwd, env=env, check=True)
        for file in root.rglob("*"):
            if file == secret:
                continue
            if file.is_file():
                assert remote.password.encode() not in file.read_bytes()
        print("Git HTTPS authentication and host checks passed")


if __name__ == "__main__":
    with tempfile.TemporaryDirectory() as temp:
        test(Path(temp))
