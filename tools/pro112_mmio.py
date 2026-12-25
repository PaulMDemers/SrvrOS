"""Audit the archived 7ccbe2b38c84a70f image without executing it.

Arguments: ELF qualification.json reboot-directory poweroff-directory.
Requires GNU objdump (Intel syntax). Deliberately specific to this binary.
"""
import hashlib
import json
from pathlib import Path
import re
import struct
import subprocess
import sys

from pro112_binding import require
from pro112_inherited import CARD, RELEASES, sample

DIGEST = "a389c349955fe0d742d868f83c7b380bfd4c2b8d8ab05602a777986651cb69fd"
SOURCE = "313e3ea72f14437374c5cbe4bfcd9c33447e461b"
SLOT = 0xffffc001c0000000
OFFSETS = (0x1804, 0x1800, 0x1500, 0x1408, 0x1804)


def inspect_loads(code, table):
    """Check the unrolled pass and the table-driven pass separately."""
    fences = [i for i, (_, op) in enumerate(code) if op == "lfence"]
    guards = [i for i, (_, op) in enumerate(code) if op.endswith("<d11_guard>")]
    require(len(fences) == 6 and len(guards) == 7, "unexpected fence or guard sites")
    ops = [op for _, op in code]
    for i, f in enumerate(fences):
        g = guards[i]
        require(g < f < guards[i+1] and ops[g].startswith("call ") and
                ops[g+1] == "test al,al" and ops[g+2].startswith("je "), "unguarded load")
    require(ops[fences[0]-1] == f"movabs r14,{SLOT+OFFSETS[0]:#x}", "BAR base")
    direct = []
    for f in fences[:-1]:
        read = re.fullmatch(r"mov eax,DWORD PTR \[r14(?:-(0x[0-9a-f]+))?\]", ops[f+1])
        require(read, "unexpected first-pass load")
        direct.append(OFFSETS[0] - int(read[1] or "0", 16))
    require(tuple(direct) == OFFSETS, "unexpected first pass")
    f = fences[-1]
    require(ops[f-1] == "mov eax,DWORD PTR [r15]" and
            ops[f+1] == "mov ecx,DWORD PTR [r14+rax*1-0x1804]", "indexed load")
    loop = guards[-2]
    require(ops[loop-2] == "xor r12d,r12d" and
            ops[guards[-1]-4:guards[-1]-1] == ["add r12,0x1", "add r15,0x4", "cmp r12,0x5"]
            and ops[guards[-1]-1].startswith(f"jne {code[loop][0]:x} "), "loop control")
    require(table == struct.pack("<5I", *OFFSETS), "offset array")
    return direct


def binary(elf):
    require(hashlib.sha256(elf.read_bytes()).hexdigest() == DIGEST, "unrecognized ELF")

    def dump(*args):
        return subprocess.check_output(["objdump", *args, "--", str(elf)], text=True)

    def instructions(name):
        text = dump("-d", "-M", "intel", "--no-show-raw-insn", "--disassemble="+name)
        return [(int(addr, 16), " ".join(op.split())) for addr, op in
                re.findall(r"^([a-f0-9]+):\s+([^\n#]+)", text, re.M)]

    code = instructions("sample_d11")
    bases = [int(op.split(",")[1], 16) for _, op in code if op.startswith("mov r15,0x")]
    require(len(bases) == 1, "missing offset table")
    raw = dump("-s", "-j", ".rodata", "--start-address="+hex(bases[0]),
               "--stop-address="+hex(bases[0]+20))
    table = b"".join(bytes.fromhex(line[18:53]) for line in raw.splitlines()
                     if re.match(r"^ [a-f0-9]{16} ", line))
    offsets = inspect_loads(code, table)
    for name, markers in {
        "d11_guard": ("<controls>", "<vmm_diagnostic_sole_kernel_root>", "<exact>"),
        "controls": ("<air61_sample_cache1>", "<x86_cache_range>", "<pro112_fence_held>"),
        "pro112_fence_held": ("<check>",),
        "check": ("mov esi,0x70", "cmp r13d,0x18101000"),
    }.items():
        ops = [op for _, op in instructions(name)]
        require(all(any(op.endswith(key) for op in ops) for key in markers), name)
        if name == "controls":
            require(ops.count("mov ecx,0x3") == 2 and
                    sum(op.endswith("<x86_cache_range>") for op in ops) == 2, "cache checks")
    return offsets


def audit(elf, qualification, warm, cold):
    q = json.loads(qualification.read_text())
    m = q["manifest"]
    require(q["status"] == "passed" and q["release"] == m["release"] == RELEASES[0]
            and m["git_head"] == SOURCE and m["git_dirty"] is False
            and m["sha256"]["srvros.elf"] == DIGEST, "qualification mismatch")
    for mode in ("present", "missing"):
        case = q["cases"][mode]
        require(case["status"] == "PASS" and case["release"] == q["release"]
                and case["manifest_sha256"] == q["manifest_sha256"], "case mismatch")
    offsets = binary(elf)
    sessions, boots = set(), set()
    for path, kind in ((warm, "reboot"), (cold, "poweroff")):
        run, session, regs, _, fence, wrapper = sample(path, 0, kind)
        require(run["qualification_manifest_sha256"] == q["manifest_sha256"] and
                run["qualification_source"] == SOURCE and session not in sessions, "run mismatch")
        require(run["prior_boot_id"] not in boots, "duplicate boot")
        boots.add(run["prior_boot_id"])
        sessions.add(session)
        require(regs[CARD, 16] == 0xa0600004 and regs[CARD, 20] == 0 and
                wrapper["ccinfo"]["windows"]["70"] == "0x18101000", "BAR or selector")
        require(fence["held_until_exit_check"] and wrapper["passes"] == 2 and
                wrapper["wrapper_loads"] == 2*len(offsets) and not wrapper["mmio_writes"],
                "unexpected wrapper trial")
    return dict(release=q["release"], elf_sha256=DIGEST, verified_sessions=len(sessions),
                pass_offsets=list(map(hex, offsets)), reset_control_pa=hex(0xa0600000+offsets[1]),
                wrapper_address=hex(0x18101000+offsets[1]-0x1000),
                reset_reads_per_boot=2, post_release_samples=0, endpoint_freshness_proven=False)


if __name__ == "__main__":
    print(json.dumps(audit(*map(Path, sys.argv[1:])), indent=2))
