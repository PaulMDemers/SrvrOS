"""Offline checks for the package reboot transcript requirements."""
import unittest

from devkit_smoke import CHECKS
from portkit_packages_smoke import check_build_generators, check_debugger


class PackageReopenTests(unittest.TestCase):
    def setUp(self):
        self.commands = []
        self.gdb = CHECKS['gdb']
        self.location = b"probe.c:2"

    def run_command(self, command, expected=None, **options):
        # Include the exit-status command appended by git_https_smoke.shell.
        self.assertLessEqual(len(command + "; echo HTTPS_STATUS=$?"), 127)
        self.commands.append((command, expected))
        if command.startswith("addr2line "):
            return [b"srvr_square", self.location]
        if command.startswith("gdb "):
            return self.gdb
        return []

    def test_generators_run_both_binaries(self):
        check_build_generators(self.run_command)
        self.assertIn(("./hello", "NINJA_HELLO_OK"), self.commands)
        self.assertIn(("./hello", "CMAKE_SMOKE_OK"), self.commands)

    def test_debugger_compilers(self):
        for packages, compiler in (({}, "cc"), ({"gcc": 1}, "gcc"),
                                   ({"gcc": 1, "binutils": 1}, "gcc -fuse-ld=bfd")):
            self.commands.clear()
            check_debugger(self.run_command, packages)
            commands = [cmd for cmd, _ in self.commands]
            self.assertTrue(any(cmd.startswith(compiler + " ") and "-c -o probe.o" in cmd
                                for cmd in commands))
            self.assertEqual(any(cmd.startswith("addr2line ") for cmd in commands),
                             "binutils" in packages)

    def test_arithmetic_alone_is_insufficient(self):
        self.gdb = [b"GDB_SCRIPT_OK 42"]
        with self.assertRaisesRegex(RuntimeError, "disassembly"):
            check_debugger(self.run_command, {})

    def test_unresolved_source_line_is_rejected(self):
        for self.location in (b"??:0", b"probe.c:0", b"other.c:1"):
            with self.assertRaisesRegex(RuntimeError, "source line"):
                check_debugger(self.run_command, {"gcc": 1, "binutils": 1})


if __name__ == "__main__":
    unittest.main()
