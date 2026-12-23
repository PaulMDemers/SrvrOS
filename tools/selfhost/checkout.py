"""Generate source edits for the pinned public checkout and native SDK."""
import argparse
from collections import Counter
from difflib import SequenceMatcher
from pathlib import Path
import subprocess
import zlib

ROOT = Path(__file__).resolve().parents[2]
BASE = "5419d5b930cf0284bd6760ea25bcc18cb3eb22ad"
MODULES = ("userspace/apps", "userspace/widgets", "ports",
           "ports/upstream/cjson", "ports/upstream/linenoise", "ports/upstream/zlib")


def git(repo, *args):
    return subprocess.check_output(["git", "-C", ROOT/repo, *args])


def pins():
    commits = {"": BASE}
    for path in MODULES:
        parent = "ports" if path.startswith("ports/") else ""
        name = path.removeprefix(parent+"/")
        commits[path] = git(parent, "rev-parse", commits[parent]+":"+name).decode().strip()
    return commits


def locate(rel):
    group, _, name = rel.partition("/")
    if not name and rel in ("answer.s", "check.c", "check.sh", "rebuild.sh", "toolchain.sh"):
        return ["tools/selfhost/"+rel]
    if rel == "bootstrap/workcc.c":
        return ["tools/selfhost/workcc.c"]
    if group == "kernel" and name in ("Makefile", "abi.S", "elf64link.h", "kbuild.c",
                                      "kcompat.h", "no_s3.c"):
        return ["tools/native_kernel/"+name]
    if group == "system" and name in ("Makefile", "build.c", "esp.h", "expr.h",
                                      "limine.conf", "mkiso.c", "usb.h", "volume.h"):
        return ["tools/native_system/"+name]
    if group == "kernel" and name.startswith(("kernel/", "shared/", "ports/")):
        return [name]
    if group == "system" and name.startswith(("userspace/", "ports/", "assets/", "initramfs/")):
        return [name]
    if rel == "system/LICENSE-SrvrOS":
        return ["LICENSE"]
    if group == "include":
        return [prefix + name for prefix in ("userspace/lib/include/", "shared/include/",
                                             "userspace/widgets/include/")]
    if rel == "bootstrap/crt0.S":
        return ["userspace/lib/crt0.S"]
    if group == "bootstrap":
        sub, _, leaf = name.partition("/")
        for subdir, src in (("lib", "lib/src"), ("widgets", "widgets/src"),
                            ("render", "widgets/render"), ("desktop", "desktop_runtime")):
            if sub == subdir:
                return ["userspace/"+src+"/"+leaf]
    return []


def edits(before, after):
    if before == after:
        yield f"C 0 {len(before)}\n".encode()
        return
    if b"\0" in before or b"\0" in after:
        raise ValueError("unexpected binary adaptation")
    old, new = before.splitlines(True), after.splitlines(True)
    pos = [0]
    for line in old:
        pos.append(pos[-1]+len(line))
    for op, i, j, a, b in SequenceMatcher(None, old, new, autojunk=False).get_opcodes():
        if op == "equal":
            yield f"C {pos[i]} {pos[j]-pos[i]}\n".encode()
        elif op in ("insert", "replace"):
            data = b"".join(new[a:b])
            yield f"I {len(data)}\n".encode() + data


def record(out, source, rel, before, after):
    if any(c.isspace() for c in source+rel):
        raise ValueError(source)
    out.write(f"F {source} {rel} {len(before)} {len(after)} {zlib.crc32(after)}\n".encode())
    for edit in edits(before, after):
        out.write(edit)
    out.write(b"E\n")


def generate(sdk, target):
    commits = pins()
    counts = Counter()
    paths = {}
    for repo, commit in commits.items():
        for name in git(repo, "ls-tree", "-r", "--name-only", "-z", commit).split(b"\0"):
            if name:
                path = name.decode()
                paths[(repo+"/" if repo else "")+path] = (repo, commit+":"+path)
    selections = {}
    tls = []
    for p in sorted(sdk.rglob("*")):
        if not p.is_file():
            continue
        rel = p.relative_to(sdk).as_posix()
        candidates = locate(rel)
        name = next((n for n in candidates if n in paths), None)
        if name:
            repo, ref = paths[name]
            selections.setdefault(repo, []).append((ref, rel, name))
        elif rel.startswith("system/mbedtls/"):
            tls.append(rel)
        elif rel in {"include/"+n+".h" for n in ("stdarg", "stdbool", "stddef", "stdint")}:
            print("SDK-only", rel)
        elif candidates:
            raise ValueError("missing pinned build input: " + rel)
    with target.open("xb") as out:
        for repo, selected in selections.items():
            blobs = subprocess.check_output(["git", "-C", ROOT/repo, "cat-file", "--batch"],
                input="".join(ref+"\n" for ref, _, _ in selected).encode())
            pos = 0
            for ref, rel, name in selected:
                end = blobs.index(b"\n", pos)
                oid, kind, length = blobs[pos:end].split()
                assert kind == b"blob"
                before = blobs[end+1:end+1+int(length)]
                pos = end+2+int(length)
                after = (sdk/rel).read_bytes()
                origin = "/out/" if name.startswith("ports/") else "/devkit/os/"
                record(out, origin+name, rel, before, after)
                counts[repo or "SrvrOS"] += 1
        # The HTTPS client kit already has the unpacked SrvrPorts release.
        # Reuse only its verified sources, never its archives or objects.
        for rel in tls:
            data = (sdk/rel).read_bytes()
            record(out, "/devkit/sdk/"+rel.removeprefix("system/"), rel, data, data)
        out.write(f"Z {sum(counts.values())+len(tls)}\n".encode())
    if len(counts) != len(commits):
        raise RuntimeError(counts)
    print("Native checkout inputs", sum(counts.values()), dict(counts), target.stat().st_size)
    print("Mbed TLS source kit inputs", len(tls))


if __name__ == "__main__":
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("output", type=Path)
    generate(ROOT/"build/selfhost/sdk", p.parse_args().output)
