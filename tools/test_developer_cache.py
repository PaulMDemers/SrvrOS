"""Run the guest incremental driver with a small deterministic build fixture."""
import hashlib
from pathlib import Path
import shutil
import struct
import subprocess
import tempfile
import unittest


DRIVER = (Path(__file__).resolve().parents[1]/"build/tests/developer-cache").resolve()


class CacheTest(unittest.TestCase):
    def setUp(self):
        work = tempfile.TemporaryDirectory()
        self.addCleanup(work.cleanup)
        self.root = Path(work.name)
        self.obj = self.root/"obj"
        self.obj.mkdir()
        self.home = self.root/"work"
        self.home.mkdir()
        self.cache = self.home/"kernel.cache"
        self.driver = self.home/"incremental.c"
        self.driver.write_text("build flags v1")
        (self.root/"sources").write_text("a.c\nb.c\n")
        for path in ("a.c", "b.c", "a.h", "b.h", "shared.h"):
            (self.root/path).write_text(path)
        self.compiler = self.root/"cc"
        self.compiler.write_text("""#!/bin/sh
set -eu
while [ "$#" -gt 1 ]; do
    case "$1" in
        -MF) shift; dep=$1 ;;
        -o) shift; obj=$1 ;;
    esac
    shift
done
echo "$obj: $1 ${1%.c}.h shared.h" > "$dep"
cat "$1" "${1%.c}.h" shared.h > "$obj"
test ! -f fail-compile
""")
        self.compiler.chmod(0o700)
        linker = self.root/"kbuild"
        linker.write_text("""#!/bin/sh
set -eu
test "$1" = link
test ! -f fail-link
cat obj/k0.o obj/k1.o > srvros.elf
""")
        linker.chmod(0o700)

    def cold(self):
        shutil.rmtree(self.obj)
        self.obj.mkdir()

    def build(self, count, *args):
        p = subprocess.run([DRIVER, *args], cwd=self.root, text=True, capture_output=True)
        if count is None:
            self.assertNotEqual(p.returncode, 0)
        else:
            self.assertEqual(p.returncode, 0, p.stdout+p.stderr)
            self.assertIn(f"compiled={count} reused={2-count}", p.stdout)
            self.assertEqual(p.stdout.count("CC "), count)
        return p.stdout+p.stderr

    def test_reuse(self):
        self.assertIn("cache saved", self.build(2))
        image = self.root/"srvros.elf"
        expected = image.read_bytes()
        before = self.cache.stat()
        self.build(0)
        image.unlink()
        self.cold()
        self.assertIn("cache restored", self.build(0))
        self.assertEqual(image.read_bytes(), expected)
        self.assertEqual(self.cache.stat().st_ino, before.st_ino)
        self.assertEqual(self.cache.stat().st_mtime_ns, before.st_mtime_ns)
        self.build(2, "clean")

    def test_inputs(self):
        self.build(2)
        for path, count in [(self.root/"a.c", 1), (self.root/"b.h", 1),
                            (self.root/"shared.h", 2), (self.driver, 2), (self.compiler, 2)]:
            self.cold()
            with path.open("a") as f:
                f.write("# changed\n")
            self.build(count)
        self.cold()
        (self.root/"sources").write_text("b.c\na.c\n")
        self.build(2)
        self.assertTrue((self.root/"srvros.elf").read_bytes().startswith(b"b.c"))

    def test_bad_outputs(self):
        self.build(2)
        for ext in ("sum", "d", "o"):
            (self.obj/("k0."+ext)).write_bytes(b"wrong")
            self.build(1)
        (self.root/"b.h").unlink()
        self.build(None)

    def test_damaged_snapshot(self):
        self.build(2)
        good = self.cache.read_bytes()
        # Force the length parser to run even with a valid trailing checksum.
        bad = bytearray(good[:-32])
        struct.pack_into("<I", bad, 12, 0xffffffff)
        for data in (b"", good[:12], good[:-1], good+b"x", good[:500]+b"x"+good[501:],
                     bad+hashlib.sha256(bad).digest()):
            self.cold()
            self.cache.write_bytes(data)
            self.assertIn("cache ignored", self.build(2))
            self.assertEqual(self.cache.read_bytes(), good)
        self.cold()
        with self.cache.open("r+b") as f:
            f.truncate(32*1024*1024+1)
        self.assertIn("cache ignored", self.build(2))

    def test_failed_build(self):
        self.build(2)
        good = self.cache.read_bytes()
        (self.root/"a.h").write_text("edited")
        for phase in ("compile", "link"):
            fault = self.root/("fail-"+phase)
            fault.touch()
            self.build(None)
            fault.unlink()
            self.assertEqual(self.cache.read_bytes(), good)
        self.assertIn("cache saved", self.build(0))
        self.assertNotEqual(self.cache.read_bytes(), good)
        self.cold()
        self.build(0)

    def test_unpublishable(self):
        self.cache.mkdir()
        self.assertIn("cache save failed", self.build(2))
        self.assertEqual(list(self.home.glob("kernel.cache.*")), [])
        self.cache.rmdir()
        self.assertIn("cache saved", self.build(0))
        self.cold()
        self.build(0)


if __name__ == "__main__":
    unittest.main()
