"""Exercise the real package manager and source recipes in an isolated host prefix."""
import argparse
import hashlib
from pathlib import Path
import shutil
import subprocess
import tempfile

from unpack.test_unpack import compile_tool

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]


def test(work, deps):
    ports, prefix = work / "ports", work / "local"
    compile_tool(work, deps)
    recipes = ports / "srvros"
    for name in ("samurai", "pkgconf", "zlib", "minigzip", "m4", "flex", "dash"):
        dest = recipes / name
        shutil.copytree(ROOT / "ports/srvros" / name, dest, ignore=shutil.ignore_patterns("__pycache__"))
        for script in [*dest.glob("*.sh"), *dest.glob("*.ninja")]:
            script.write_text(script.read_text().replace("/fat/bin/", "/usr/bin/"))
        if name != "minigzip":
            source = ROOT / "ports/upstream" / name
            if name == "zlib":
                shutil.copytree(source, ports / "upstream" / name, ignore=shutil.ignore_patterns(".git"))
            else:
                (ports / "upstream" / name).mkdir(parents=True)
                for archive in source.glob("*.tar.*"):
                    shutil.copy2(archive, ports / "upstream" / name)
    # M4 uses pre-C23 declarations with unspecified parameters.
    m4 = recipes / "m4/build.sh"
    m4.write_text(m4.read_text().replace("$cc ", "$cc -std=gnu11 "))
    # The host supplies the math functions in a separate library.
    flex = recipes / "flex/build.sh"
    flex.write_text(flex.read_text().rstrip() + " -lm\n")
    # Keep glibc's own strlcpy/strlcat declarations out of the BSD stubs.
    pkg = recipes / "pkgconf/build.sh"
    pkg.write_text(pkg.read_text().replace("$cc ", "$cc -std=c99 -D_POSIX_C_SOURCE=200809L "))
    patch = recipes / "samurai/srvros.patch"
    patch.write_text(patch.read_text().replace("/fat/bin/sh", "/bin/sh"))
    # Test fetch with a private catalog entry and an offline curl substitute.
    # Keep the verified source bytes private to the test.
    driver = work / "srvrports"
    cache = work / "distfiles"
    curl = work / "curl"
    curl.write_text("""#!/bin/sh
set -eu
test "$1" = -q
test "$2" = -fsSL
test "$3" = --proto
test "$4" = =https
test "$5" = --proto-redir
test "$6" = =https
test "$7" = --connect-timeout
test "$8" = 30
shift 4
test "$5" = --max-time
test "$6" = 1800
test "$7" = --max-filesize
test "$8" = 2094196
test "$9" = -o
shift 9
test "$2" = https://ftp.gnu.org/gnu/gmp/gmp-6.3.0.tar.xz
if test -f interrupted; then
    echo incomplete >> restarts
    exit 18
fi
if test -f interrupt; then
    echo partial > "$1"
    mv interrupt retried
    exit 56
fi
if test -f retried; then test ! -s "$1"; fi
if test -f reject; then
    echo refused >> attempts
    exit 60
fi
cp payload "$1"
""")
    curl.chmod(0o755)
    payload = work / "payload"
    good = b"test release bytes"
    catalog = (ROOT/"ports/srvros/portkit/catalog.h").read_text()
    # A synthetic recipe exercises the nested data and rollback
    # beyond the original eight-product limit without unpacking any additional external releases.
    tree = ports / "upstream/nested/vendor/library"
    tree.mkdir(parents=True)
    (tree/"payload").write_bytes(good)
    (recipes/"nested").mkdir()
    (recipes/"nested/live.sh").write_text("cmp vendor/library/payload vendor/library/payload\n")
    source = "vendor/library/payload"
    outputs = ", ".join(f'{{"{source}", "share/nested/data/{i}"}}' for i in range(80))
    declaration = "static const struct package catalog[] = {"
    assert catalog.count(declaration) == 1
    catalog = catalog.replace(declaration, f"""
static const struct source nested_files[] = {{
    {{"{source}", "{hashlib.sha256(good).hexdigest()}"}}, {{NULL, NULL}}
}};
{declaration}
    {{"nested", "1", NULL, "nested", NULL, NULL, nested_files, PRODUCTS({outputs}), NULL, NULL}},
    {{"diamond", "1", "nested zlib minigzip", "nested", NULL, NULL, nested_files,
      PRODUCTS({{"vendor/library/payload", "share/diamond"}}), NULL, NULL}},
    {{"cycle", "1", "cycle", "nested", NULL, NULL, nested_files,
      PRODUCTS({{"vendor/library/payload", "share/cycle"}}), NULL, NULL}},
""")
    real = "a3c2b80201b89e68616f4ad30bc66aee4927c3ce50e33929ca819d5c43538898"
    assert catalog.count(real) == 1
    (work/"catalog.h").write_text(catalog.replace(real, hashlib.sha256(good).hexdigest()))
    paths = {"PORTS": ports, "PREFIX": prefix, "WORK": work,
             "SHELL": "/bin/sh", "TOOLPATH": "/usr/bin:/bin", "CACHE": cache, "CURL": curl}
    subprocess.run(["cc", "-std=c11", "-Wall", "-Wextra", "-Werror", "-Ikernel/include",
                    f"-I{work}", "-Iports/srvros/portkit", *[f'-D{key}="{path}"' for key, path in paths.items()],
                    HERE / "srvrports.c", "kernel/src/sha256.c", "-o", driver], check=True, cwd=ROOT)

    def run(*args, error=""):
        proc = subprocess.run([driver, *args], cwd=work, stdout=subprocess.PIPE,
                              stderr=subprocess.STDOUT, text=True, timeout=240)
        if (proc.returncode != 0) != bool(error) or error not in proc.stdout:
            raise RuntimeError(f"{args}: {proc.returncode}\n{proc.stdout[-1600:]}")
        return proc.stdout

    # Keep the installer, live source suites and checkout pins in sync.
    import sys
    sys.path.insert(0, str(HERE.parent))
    from portkit_packages_smoke import EXTERNAL, REQUIRES, SUITES, VERSIONS, bootstrap_path, closure, plan
    groups = plan(SUITES, external=True)
    names = [n for batch in groups.values() for group in batch for n in group]
    assert groups["bootstrap"] == [["binutils"], ["gcc"]]
    assert {"awk", "byacc", "python3"} <= closure(["gcc"]).keys()
    built = b"built gcc in /build/ports-012345/gcc\r\n"
    assert bootstrap_path(built) == "/build/ports-012345/gcc/build"
    for report in (b"", built + built, built.replace(b"012345", b"../bad")):
        try:
            bootstrap_path(report)
        except RuntimeError:
            continue
        raise AssertionError("accepted malformed build report")
    assert groups["cpp"] == [["gcc", "ninja", "cmake"]]
    assert all([n] in groups["base"] for n in EXTERNAL)
    assert plan(["parsers", "python", "parsers"]) == {
        "parsers": [["awk"], ["jq"], ["bison"]], "python": [["meson"]]}
    assert closure(names) == VERSIONS
    installed = {}
    for line in run("list").splitlines():
        name, version, *requires = line.split()
        if name in ("cycle", "nested", "diamond"):
            continue
        assert name not in installed and (ROOT/"ports/srvros"/name/"live.sh").is_file(), name
        assert requires == (["requires", *REQUIRES[name].split()] if name in REQUIRES else []), name
        installed[name] = version
    assert installed == VERSIONS
    run("build", "../m4", error="unknown package")
    run("verify", "minigzip")
    run("verify", "cycle", error="dependency cycle")
    result = run("verify", "zlib", "diamond", "nested")
    assert result.count("verified zlib ") == 1 and "verified nested " in result
    helper = ports / "upstream/tinycc/tcc-0.9.27.tar.bz2"
    helper.parent.mkdir()
    shutil.copyfile(ROOT / "ports/upstream/tinycc" / helper.name, helper)
    run("verify", "dash")
    helper.write_bytes(b"wrong")
    run("verify", "dash", error="source digest mismatch")
    run("build", "dash", error="source digest mismatch")
    payload.write_bytes(b"wrong")
    run("fetch", "gmp", error="download digest mismatch")
    assert not list(cache.iterdir()) and not list(work.glob("fetch-*"))
    payload.write_bytes(good)
    (work / "reject").touch()
    run("fetch", "gmp", error="command failed")
    assert (work / "attempts").read_text() == "refused\n"
    assert not list(cache.iterdir()) and not list(work.glob("fetch-*"))
    (work / "reject").unlink()
    (work / "interrupted").touch()
    run("fetch", "gmp", error="command failed")
    assert (work / "restarts").read_text().splitlines() == ["incomplete"] * 3
    assert not list(cache.iterdir()) and not list(work.glob("fetch-*"))
    (work / "interrupted").unlink()
    (work / "interrupt").touch()
    assert "retrying download in 1 s" in run("fetch", "gmp")
    assert (work / "retried").exists()
    archive = cache / "gmp-6.3.0.tar.xz"
    assert archive.read_bytes() == good
    payload.unlink()
    run("fetch", "gmp")
    archive.write_bytes(b"changed")
    run("fetch", "gmp", error="source digest mismatch")
    assert archive.read_bytes() == b"changed"
    for path, name in (("zlib/zutil.c", "minigzip"), ("samurai/samurai-1.3.tar.gz", "samurai")):
        source = ports / "upstream" / path
        original = source.read_bytes()
        source.write_bytes(original + b"X")
        run("build", name, error="source digest mismatch")
        source.write_bytes(original)
    run("install", "nested", "missing", error="unknown package")
    assert not prefix.exists()
    run("build", "minigzip")
    assert not prefix.exists()
    # A conflicting second path rolls back only newly created files.
    (prefix / "bin").mkdir(parents=True)
    conflict = prefix / "bin/pkg-config"
    conflict.write_bytes(b"retain")
    run("install", "pkgconf", error="cannot create new file")
    assert conflict.read_bytes() == b"retain" and not (prefix / "bin/pkgconf").exists()
    assert not (prefix / "receipts/pkgconf").exists()
    conflict.unlink()
    nested = prefix / "share/nested/data"
    nested.parent.mkdir(parents=True)
    nested.write_text("keep")
    run("install", "nested", error="cannot create directory")
    assert nested.read_text() == "keep"
    nested.unlink()
    nested.symlink_to(tree, target_is_directory=True)
    run("install", "nested", error="cannot create directory")
    assert not (tree / "0").exists()
    nested.unlink()
    nested.mkdir()
    (nested/"79").write_text("keep")
    run("install", "nested", error="cannot create new file")
    assert [p.name for p in nested.iterdir()] == ["79"]
    assert not (prefix/"receipts/nested").exists()
    (nested/"79").unlink()
    nested.rmdir()
    run("install", "nested")
    run("check", "nested")
    assert len(list(nested.iterdir())) == 80
    assert all((nested/str(i)).read_bytes() == good for i in range(80))
    # A previously installed root must also be materialized exactly once
    # when another root needs it as a sibling within this invocation.
    run("install", "zlib")
    result = run("install", "zlib", "minigzip", "zlib")
    assert result.count("built zlib in ") == 1 and result.count("installed minigzip ") == 1
    for name in ("minigzip", "pkgconf", "samurai", "flex"):
        run("install", name)
        run("check", name)
        builds = set(work.glob("ports-*"))
        assert "built " not in run("install", name)
        assert builds == set(work.glob("ports-*"))
    for receipt in (prefix / "receipts").iterdir():
        for line in receipt.read_text().splitlines()[1:]:
            digest, path = line.split("  ")
            assert hashlib.sha256((prefix / path).read_bytes()).hexdigest() == digest
    command = prefix / "bin/minigzip"
    command.chmod(0o644)
    run("check", "minigzip", error="invalid installed file")
    command.chmod(0o755)
    original = command.rename(prefix / "backup")
    command.symlink_to(original)
    run("check", "minigzip", error="invalid installed file")
    command.unlink()
    original.rename(command)
    run("check", "minigzip")
    receipt = prefix / "receipts/nested"
    assert receipt.stat().st_size > 4096
    receipt.write_bytes(receipt.read_bytes() + b"x")
    run("check", "nested", error="invalid install receipt")
    (prefix / "include/zlib.h").write_bytes(b"edited")
    run("check", "minigzip", error="invalid install receipt")
    run("install", "minigzip", error="invalid install receipt")
    assert (prefix / "include/zlib.h").read_bytes() == b"edited"
    print("SRVRPORTS_HOST_OK")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--deps", type=Path, default=ROOT / "build/native-prep")
    args = parser.parse_args()
    base = ROOT / "build/foundation/portkit"
    base.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=base) as td:
        test(Path(td), args.deps.resolve())
