"""Check the minimal runtime against changes to SDK object grouping."""
from pathlib import Path
import tempfile
import unittest

from native_system.command_runtime import command_runtime


class CommandRuntimeTest(unittest.TestCase):
    def setUp(self):
        directory = tempfile.TemporaryDirectory()
        self.addCleanup(directory.cleanup)
        self.sdk = Path(directory.name)
        (self.sdk / "lib").mkdir()
        for src in ("posix_alloc.c", "posix_file.c", "posix_time.c"):
            (self.sdk / "lib" / src).touch()
        self.makefile = self.sdk / "Makefile"
        self.makefile.write_text(
            "\t$(CC_PREFIX)cc -I. -r -o libc1.o lib/app_bundle.c lib/mem.c\n"
            "\t$(CC_PREFIX)cc -I. -r -o libc3.o lib/mouse.c lib/newlib_syscalls.c "
            "lib/package_history.c lib/posix_alloc.c\n"
            "\t$(CC_PREFIX)cc -I. -r -o libc4.o lib/posix_file.c lib/posix_time.c\n"
            "\t$(CC_PREFIX)cc -I. -r -o libc10.o lib/signal_runtime.c lib/sys.c lib/ui.c\n"
            "\t$(CC_PREFIX)cc -r -o libc.o libc1.o libc3.o libc4.o libc10.o\n")

    def test_reuse_only_whole_runtime_groups(self):
        self.assertEqual(command_runtime(self.sdk).split(), [
            "-I../bootstrap", "-r", "-o", "obj/base.o", "../bootstrap/crt.o",
            "../bootstrap/lib/mem.c", "../bootstrap/lib/mouse.c",
            "../bootstrap/lib/newlib_syscalls.c", "../bootstrap/lib/posix_alloc.c",
            "../bootstrap/libc4.o", "../bootstrap/lib/signal_runtime.c",
            "../bootstrap/lib/sys.c"])

    def test_incomplete_manifest_stops_staging(self):
        (self.sdk / "lib/posix_new.c").touch()
        with self.assertRaisesRegex(ValueError, "posix_new.c"):
            command_runtime(self.sdk)


if __name__ == "__main__":
    unittest.main()
