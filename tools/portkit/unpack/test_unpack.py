"""Replay the guest build recipe using host cc, then check extraction on disk."""

import argparse
import bz2
import gzip
import io
import lzma
from pathlib import Path
import random
import shlex
import shutil
import subprocess
import sys
import tarfile
import tempfile


HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[2]


def compile_tool(work, deps):
    # Keep compiler inputs and flags identical to the SrvrOS build.
    script = (HERE / "build.sh").read_text().replace("export PATH=/fat/bin:/", "")
    script = script.replace("/build", shlex.quote(str(work)))
    script = script.replace("$work/os", shlex.quote(str(ROOT)))
    script = script.replace("$work/", shlex.quote(str(deps)) + "/")
    script = script.replace("/out/ports", shlex.quote(str(ROOT / "ports")))
    subprocess.run(["sh", "-e", "-c", script], check=True, cwd=work)


def tar(*members, fmt=tarfile.PAX_FORMAT):
    buf = io.BytesIO()
    with tarfile.open(fileobj=buf, mode="w", format=fmt) as stream:
        for path, data, *kind in members:
            info = tarfile.TarInfo(path)
            if kind:
                info.type = kind[0]
                if info.islnk() or info.issym():
                    info.linkname = "../outside"
            info.mode = 0o755
            info.size = len(data)
            stream.addfile(info, io.BytesIO(data))
    return buf.getvalue()


def checks(work):
    packed = work / "archive"
    target = work / "tree"
    binary = work / "unpack"

    def run(data, *flags, error=None, existing=False, program=binary):
        if isinstance(data, bytes):
            packed.write_bytes(data)
            data = packed
        if target.exists() and not existing:
            shutil.rmtree(target)
        result = subprocess.run([program, *flags, data, target], capture_output=True,
                                text=True, timeout=30)
        assert result.returncode == (1 if error else 0), (result, error)
        if error:
            assert error in result.stderr, result

    strip = "--strip-components=1"
    name = "src/" + "component" * 8 + "/" + "nested" * 8
    data = random.Random(9).randbytes(225013)
    for fmt in (tarfile.GNU_FORMAT, tarfile.USTAR_FORMAT, tarfile.PAX_FORMAT):
        raw = tar(("pkg", b"", tarfile.DIRTYPE), ("pkg/" + name, data), ("pkg/empty", b""),
                  fmt=fmt)
        run(raw)
        assert (target / "pkg" / name).read_bytes() == data
        run(raw, strip)
        assert (target / name).read_bytes() == data
        assert (target / name).stat().st_mode & 0o100
        assert (target / "empty").read_bytes() == b""
    run(raw, error="new directory", existing=True)
    assert (target / name).read_bytes() == data
    run(tar(("pkg/src2/skip", data), ("pkg/" + name, data), ("pkg/other", b"x")),
        strip, "--subtree=src")
    assert (target / name).read_bytes() == data
    assert sorted(target.iterdir()) == [target / "src"]
    run(raw, strip, "--subtree=absent", error="no files extracted")
    run(tar(("pkg/src/a", b"x"), ("pkg/../outside", b"b")), strip,
        "--subtree=src", error="unsafe tar path")
    names = work / "selection"
    select = "--files-from=" + str(names)
    names.write_text(name + "\n")
    run(raw, strip, select)
    assert (target / name).read_bytes() == data and not (target / "empty").exists()
    run(tar(("pkg/" + name, data), ("pkg/../bad", b"")), strip, select, error="unsafe tar path")
    names.write_text(name + "\nempty")
    run(raw, strip, select)
    assert (target / "empty").read_bytes() == b""
    for text, error in (("missing\n", "missing requested file"), ("", "invalid file list"),
                        ("empty\nempty\n", "duplicate in file list"), ("empty\0", "invalid file list")):
        names.write_text(text)
        run(raw, strip, select, error=error)
    for compress in (bz2.compress, gzip.compress, lzma.compress):
        stream = compress(raw)
        run(stream, strip)
        assert (target / name).read_bytes() == data
        run(stream[:-4], error="stream")
        run(stream + b"extra", error="trailing compressed data")
        bad = bytearray(stream)
        bad[-4] ^= 1
        run(bytes(bad), error="stream")

    # Ordinary host malloc can hide a regression to large guest heap allocations.
    limited = binary
    if sys.platform.startswith("linux"):
        limited = work / "small-heap"
        (work / "limit.c").write_text("""
#include <stddef.h>
void *__real_malloc(size_t);
void *__wrap_malloc(size_t n) { return n > 1024 * 1024 ? NULL : __real_malloc(n); }
""")
        subprocess.run(["cc", "-o", limited, "-Wl,--wrap=malloc", "limit.c", "unpack.o",
                        "unpack-bz.o", "unpack-xz.o", "unpack-z.o"], cwd=work, check=True)
    for mib in (64, 96):
        filters = [{"id": lzma.FILTER_LZMA2, "preset": 0, "dict_size": mib << 20}]
        run(lzma.compress(raw, filters=filters), strip, program=limited,
            error="exceeds 64 MiB" if mib > 64 else None)
        if mib == 64:
            assert (target / name).read_bytes() == data
    run(bz2.compress(raw, compresslevel=9), strip, program=limited)
    assert (target / name).read_bytes() == data

    simple = tar(("pkg/src.c", b"x"))
    run(simple[:1024], error="truncated tar")
    run(simple[:1536], error="truncated tar")
    run(simple[:2048] + b"x" * 512, error="after tar end")
    run(b"x" + simple[1:], error="checksum")
    run(tar(("pax", b"999 path=x\n", tarfile.XHDTYPE)), error="bad pax length")
    run(tar(("pax", b"10 size=0\n", tarfile.XHDTYPE)), error="unsupported pax key")
    run(tar(("long", b"unclosed", tarfile.GNUTYPE_LONGNAME)), error="bad GNU long name")
    run(tar(("x/file", b"a"), ("y/file", b"b")), strip, error="cannot create file")
    assert (target / "file").read_bytes() == b"a"
    for kind in (tarfile.SYMTYPE, tarfile.LNKTYPE, tarfile.FIFOTYPE, tarfile.CHRTYPE):
        run(tar(("pkg/item", b"", kind)), strip, error="unsupported tar member")
    for path in ("pkg/../outside", "../outside", "/outside", "pkg//outside",
                 "pkg/./outside", "pkg/..\\outside", "pkg/x:y", "pkg/\noutside",
                 "pkg/../" + "x" * 120):
        run(tar((path, b"x")), strip, error="unsafe tar path")
        assert not (work / "outside").exists()

    # Compare every extracted file against Python's reader on the actual pins.
    for port in ("samurai/samurai-1.3.tar.gz", "tinycc/tcc-0.9.27.tar.bz2",
                 "pkgconf/pkgconf-2.5.1.tar.xz"):
        path = ROOT / "ports/upstream" / port
        run(path, strip)
        with tarfile.open(path) as stream:
            for member in stream:
                if member.isfile():
                    actual = target / member.name.split("/", 1)[1]
                    assert actual.read_bytes() == stream.extractfile(member).read(), actual
    print("unpack host tests passed")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--deps", type=Path, default=ROOT / "build/native-prep",
                        help="directory containing xz/ and bzip2/ from fetch.sh")
    parser.add_argument("--output", type=Path, help="keep the tested host executable here")
    args = parser.parse_args()
    base = ROOT / "build/foundation/unpack"
    base.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=base) as folder:
        work = Path(folder)
        compile_tool(work, args.deps.resolve())
        checks(work)
        if args.output:
            shutil.copy2(work / "unpack", args.output)
