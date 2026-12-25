"""Negative checks on synthetic disassembly. No boot image needed."""
import struct
import unittest
from pathlib import Path
from tempfile import TemporaryDirectory
from unittest.mock import patch

from pro112_mmio import OFFSETS, SLOT, binary, inspect_loads


def fixture():
    ops = []
    guard = ["call 123 <d11_guard>", "test al,al", "je 456 <stop>"]
    for i, delta in enumerate(("", "-0x4", "-0x304", "-0x3fc", "")):
        ops.extend(guard)
        if not i:
            ops.append(f"movabs r14,{SLOT+0x1804:#x}")
        ops.extend(("lfence", f"mov eax,DWORD PTR [r14{delta}]"))
    loop = len(ops)+2
    ops.extend(["xor r12d,r12d", "mov rdi,rbx", *guard, "mov eax,DWORD PTR [r15]",
                "lfence", "mov ecx,DWORD PTR [r14+rax*1-0x1804]",
                "add r12,0x1", "add r15,0x4", "cmp r12,0x5", f"jne {loop:x} <loop>", guard[0]])
    return list(enumerate(ops)), struct.pack("<5I", *OFFSETS)


class MMIO(unittest.TestCase):
    def test_load_sites(self):
        code, table = fixture()
        self.assertEqual(tuple(inspect_loads(code, table)), OFFSETS)
        for before, after in (("lfence", "nop"), ("call", "jmp"), ("0x4]", "0x8]"),
                              ("DWORD", "WORD"), ("mov ecx,DWORD", "mov ecx,ecx #"),
                              ("r15,0x4", "r15,0x8"), ("0x5", "0x4"), ("jne", "je")):
            with self.subTest(before=before), self.assertRaises(ValueError):
                inspect_loads([(n, op.replace(before, after)) for n, op in code], table)

    def test_table_bit_changes(self):
        code, table = fixture()
        for bit in range(160):
            bad = bytearray(table)
            bad[bit//8] ^= 1 << (bit%8)
            with self.assertRaises(ValueError):
                inspect_loads(code, bad)

    def test_reject_before_disassembly(self):
        with TemporaryDirectory() as folder, patch("pro112_mmio.subprocess.check_output") as run:
            elf = Path(folder)/"bad.elf"
            elf.write_bytes(b"wrong image")
            with self.assertRaises(ValueError):
                binary(elf)
            run.assert_not_called()
