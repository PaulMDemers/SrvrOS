"""Run linked Air72 board entry points against synthetic Broadwell hardware.
The vendor training program is mapped read-only and is never executed.
"""
from functools import lru_cache
from hashlib import sha256
from pathlib import Path
from struct import pack, unpack_from
import subprocess
import sys

import unicorn as uc
from unicorn import x86_const as x

from check_air72_wiring import DQS

TREE = Path(sys.argv[1])
MRC = 0xfffa0000
STOP = 0x0200f000
TEST_REV = 0x01020304  # synthetic MRC_REVISION, never a hardware receipt
SAMPLE = b"".join(pack("<I", ((i+1)*0x9e3779b9 ^ ~TEST_REV) & 0xffffffff)
                  for i in range(4096))
PORTS = [0x1500 + pin*8 for pin in (8, 9, 10, 14)]
ENTRY = {"bootblock": "bootblock_mainboard_early_init",
         "romstage": "mainboard_romstage_entry", "postcar": "main"}
SERVICES = ("systemagent_early_init", "pch_early_init", "fill_power_state", "set_max_freq",
            "intel_early_me_status", "intel_me_hsio_version", "_cbfs_alloc",
            "cbmem_recovery", "romstage_handoff_init")


@lru_cache(None)
def elf(stage):
    path = TREE/f"build/cbfs/fallback/{stage}.debug"
    symbols = {}
    for line in subprocess.check_output(["nm", path], text=True).splitlines():
        fields = line.split()
        if len(fields) == 3:
            symbols[fields[2]] = int(fields[0], 16)
    data = path.read_bytes()
    assert data[:6] == b"\x7fELF\x01\x01"
    offset, = unpack_from("<I", data, 28)
    size, count = unpack_from("<HH", data, 42)
    segments = []
    for i in range(count):
        kind, off, va, _, length, _, _, _ = unpack_from("<8I", data, offset+i*size)
        if kind == 1 and length:
            segments.append((va, data[off:off+length]))
    return symbols, segments


def validate_pei(cpu, pei):
    # Independent PEI v22 wire layout, including both empty second slots.
    data = cpu.mem_read(pei, 0x90a)
    assert unpack_from("<5I", data) == (22, 5, 5, 0, 0)
    assert unpack_from("<6I", data, 0x3a) == (2, 2, 0, 1, 0, 1600), data[:96].hex()
    assert unpack_from("<3I", data, 0x8f6) == (0, 0, 1), data[0x8d0:].hex()
    for ch in range(2):
        offset = 0xce + ch*1024
        assert sha256(data[offset:offset+256]).hexdigest() == (
            "4ae8649fe25112a4f108e5ece54bfd425b1378a166f0f3d2a3af70a4d6433425")
        assert not any(data[offset+256:offset+1024])
    assert data[0x8ce:0x8e6] == bytes.fromhex("0ff000f00ff00f00ff00ff00")*2
    assert data[0x8e6:0x8f6] == DQS


def pei_reply(cpu, pei, fault):
    result = bytes([2])
    for ch in range(2):
        result += pack("<IHHBBBB5s19sHBB", 4096, 0x18 if fault == "type" else 0x1d,
                       1600, 1 if fault == "rank" else 2,
                       0 if fault == "alias" else ch, 0, 0, b"",
                       b"bad" if fault == "part" else b"MT52L512M32D2PF-10", 0x2c80, 0, 3)
    cpu.mem_write(pei+0x90a, result)


def run(stage, fault="", straps=5, dram=None, capture_call=False):
    syms, segments = elf(stage)
    cpu = uc.Uc(uc.UC_ARCH_X86, uc.UC_MODE_32)
    for address, length in ((0x2000000, 65536), (0xff7c0000, 65536), (0xffffc000, 16384),
                            (0xf0000000, 1 << 20), (0xfed10000, 65536)):
        cpu.mem_map(address, length, uc.UC_PROT_READ)
    cpu.mem_protect(0xff7c0000, 65536, uc.UC_PROT_READ | uc.UC_PROT_WRITE)
    cpu.mem_protect(0xffffc000, 16384, uc.UC_PROT_READ | uc.UC_PROT_EXEC)
    cpu.mem_protect(0x2000000, 65536, uc.UC_PROT_ALL if stage == "postcar"
                    else uc.UC_PROT_READ | uc.UC_PROT_EXEC)
    for address, data in segments:
        cpu.mem_write(address, data)

    def put(addr, value):
        cpu.mem_write(addr, pack("<I", value))

    def get(addr):
        return int.from_bytes(cpu.mem_read(addr, 4), "little")

    put(0xf00f80a0, (16 << 16) if fault == "reset" else 0)
    put(0xf00f80a4, 0 if fault == "warm" else 2)
    put(0xf00f8048, 0x1401)
    put(0xf00f804c, 0 if fault == "disabled" else 0x10)
    put(0xf0000048, 0 if fault == "mchbar" else 0xfed10001)
    put(0xfed15034, {"no_mrc": 0, "floating_mrc": 0xffffffff,
                     "mrc_changed": TEST_REV+1}.get(fault, TEST_REV))
    put(0xf00000a0, 1)
    put(0xf00000a4, 1 if fault == "tom" else 2)
    put(0xfed15004, 0x30010 if fault == "slot" else 0x20010)
    put(0xfed15008, 0 if fault == "channel" else 0x20010)
    put(0xfed15e04, 7 if fault == "ratio" else 6)
    cfg = {(0, 0): 0x16048086, (16, 0): 0x16268086, (16, 8): 0x03000009,
           (16, 16): 4, (16, 24): 12, (16, 32): 1, (0xf8, 0): 0x9cc38086,
           (0xfb, 0): 0x9ca28086, (0xfb, 4): 1, (0xe0, 0): 0x9c908086,
           (0xe0, 12): 0x810000, (0xe0, 4): 4 if fault == "dma" else 0}
    for fn in range(256):
        put(0xf0000000 + fn * 4096, cfg.get((fn, 0), 0xffffffff))
    put(0xf000005c, 0xb0000001 if fault != "dpr" else 1)
    put(0xf00000b0, 0xb1000001)
    put(0xf00000b4, 0xb0800001 if fault != "overlap" else 0xb1100001)
    put(0xf00000b8, 0xb0000001)
    put(0xf00000bc, 0xc0000001)
    pins = {port+n: 0 for port in PORTS for n in (0, 4)}
    selector = None
    samples = 0
    events = []

    def output(_, port, width, value, __):
        nonlocal selector
        assert width == 4
        if port == 0x1004 and fault == "wake":
            assert value == 0
        elif port == 0xcf8:
            assert value & 0xffff0003 == 0x80000000
            selector = (value >> 8 & 255, value & 255)
        else:
            assert port in PORTS and value == 5
            pins[port] = value

    def read(_, port, width, __):
        nonlocal samples
        if port in (0x1000, 0x1002, 0x1064, 0x1066):
            assert width == 2
            return 0x8000 if port == 0x1000 and fault == "wake" else 0
        assert width == 4
        if port == 0x1004 or port in range(0x1080, 0x10a0, 4):
            return 0
        if port == 0xcfc:
            return cfg.get(selector, 0xffffffff if selector[1] == 0 else 0)
        if port in PORTS:
            samples += 1
            if samples == 3 and fault == "floating":
                return 0xffffffff
            level = (straps >> PORTS.index(port)) & 1
            if samples == 3 and fault == "unstable":
                level ^= 1
            return pins[port] | (level << 30)
        return pins[port]

    def cpuid(cpu, _):
        leaf = cpu.reg_read(x.UC_X86_REG_EAX)
        values = [(1, 0x756e6547, 0x6c65746e, 0x49656e69), (0x306d4, 0, 0, 32)][leaf]
        for reg, value in zip((x.UC_X86_REG_EAX, x.UC_X86_REG_EBX,
                               x.UC_X86_REG_ECX, x.UC_X86_REG_EDX), values):
            cpu.reg_write(reg, value)
        return 1

    def msr(cpu, addr, size, _):
        index = cpu.reg_read(x.UC_X86_REG_ECX)
        assert index in (0x1b, 0x34, 0x8b)
        revision = 0x2f
        if fault == "ucode" or (fault == "revision" and "training" in events):
            revision = 0x2e
        cpu.reg_write(x.UC_X86_REG_EAX, 0x100 if index == 0x1b else int(fault == "smi"))
        cpu.reg_write(x.UC_X86_REG_EDX, revision if index == 0x8b else 0)
        cpu.reg_write(x.UC_X86_REG_EIP, addr + size)

    def returning(value):
        sp = cpu.reg_read(x.UC_X86_REG_ESP)
        cpu.reg_write(x.UC_X86_REG_EAX, value)
        cpu.reg_write(x.UC_X86_REG_ESP, sp+4)
        cpu.reg_write(x.UC_X86_REG_EIP, get(sp))

    def service(cpu, addr, size, name):
        events.append(name)
        sp = cpu.reg_read(x.UC_X86_REG_ESP)
        if name in ("die", "refuse", "abort"):
            cpu.emu_stop()
        elif name == "fill_power_state":
            return  # Read the simulated PM and LPC registers through coreboot.
        elif name in ("cbmem_recovery", "romstage_handoff_init") and name != fault:
            return  # Run the linked CBMEM allocator and the handoff code.
        elif name == "_cbfs_alloc":
            assert cpu.mem_read(get(sp+4), 8) == b"mrc.bin\0"
            put(get(sp+16), len(blob))
            returning(MRC)
        else:
            returning(int(fault == name))

    for insn, callback in ((x.UC_X86_INS_IN, read), (x.UC_X86_INS_OUT, output),
                           (x.UC_X86_INS_CPUID, cpuid)):
        cpu.hook_add(uc.UC_HOOK_INSN, callback, None, 1, 0, insn)
    start = syms["air72_census"]
    code = cpu.mem_read(start, syms["refuse"]-start)
    for i in range(len(code)-1):
        if code[i:i+2] == b"\x0f\x32":
            cpu.hook_add(uc.UC_HOOK_CODE, msr, None, start+i, start+i)
    hooks = ["die", "refuse", "abort"]
    if stage == "romstage":
        hooks.extend(SERVICES)
        cpu.mem_write(syms["_fmap_cache"], (TREE/"build/fmap.fmap").read_bytes())
        cpu.mem_write(syms["_cbfs_mcache"], b"$END")
        blob = (TREE/"mrc.bin").read_bytes()
        # IA32 entry takes [esp+4], switches to the reserved MRC stack
        # and checks PEI version 22. Inspect the pinned instructions only.
        assert blob[:7] == bytes.fromhex("6089e38b4324bc")
        assert blob[0x32:0x35] == bytes.fromhex("83f816")
        assert unpack_from("<I", blob, 7)[0] == syms["_car_region_end"] + 0x30000
        assert "CONFIG_DCACHE_RAM_MRC_VAR_SIZE=0x30000" in (TREE/".config").read_text()
        if fault == "hash":
            blob = blob[:-1] + bytes([blob[-1] ^ 1])
        cpu.mem_map(MRC, 0x37000, uc.UC_PROT_READ)
        cpu.mem_write(MRC, blob)
    revision_reader = ("read_microcode_rev" if "read_microcode_rev" in syms
                       else "get_current_microcode_rev")
    for symbol in ("boot_cpu", revision_reader):
        if symbol not in syms:
            continue
        addr = syms[symbol]
        addr += cpu.mem_read(addr, 48).index(b"\x0f\x32")
        cpu.hook_add(uc.UC_HOOK_CODE, msr, None, addr, addr)
    for name in hooks:
        if name in syms:
            cpu.hook_add(uc.UC_HOOK_CODE, service, name, syms[name], syms[name])
    stack = 0x200efe0 if stage == "postcar" else syms["_ecar_stack"] - 32
    if stage == "postcar":
        cpu.mem_map(0xaff00000, 0x100000, uc.UC_PROT_READ | uc.UC_PROT_WRITE)
        if fault != "missing":
            cpu.mem_write(0xaff00000, dram)
            if fault == "sample":
                addr = 0xaff00000 + dram.index(SAMPLE) + len(SAMPLE)-4
                put(addr, get(addr) ^ 1)
        if fault == "substitution":
            put(0xf00e0000, 0x9c928086)
        put(syms["_cbmem_top_ptr"], 0xb0000000 if fault != "top" else 0)
    put(stack, STOP)
    cpu.reg_write(x.UC_X86_REG_ESP, stack)
    try:
        cpu.emu_start(syms[ENTRY[stage]], STOP, timeout=8000000)
    except uc.UcError as err:
        if err.errno != uc.UC_ERR_FETCH_PROT or cpu.reg_read(x.UC_X86_REG_EIP) != MRC:
            print(stage, fault, hex(cpu.reg_read(x.UC_X86_REG_EIP)), events)
            raise
        events.append("training")
        sp = cpu.reg_read(x.UC_X86_REG_ESP)
        pei = get(sp+4)
        validate_pei(cpu, pei)
        if capture_call:
            return bytes(cpu.mem_read(0xff7c0000, 65536)), sp, pei, blob
        pei_reply(cpu, pei, fault)
        if fault == "substitution":
            put(0xf00e0000, 0x9c928086)
        if fault == "decode":
            cfg[16, 4] = 7
        if fault == "drift":
            straps = 4
        cpu.mem_map(0xaff00000, 0x100000, uc.UC_PROT_READ | uc.UC_PROT_WRITE)
        if fault == "stuck":
            def stuck_bit(cpu, kind, addr, size, value, _):
                if size == 4 and get(addr) == (0x9e3779b9 ^ TEST_REV):
                    put(addr, get(addr) ^ 1)
            cpu.hook_add(uc.UC_HOOK_MEM_READ, stuck_bit, None, 0xaff00000, 0xafffffff)
        returning(int(fault == "status"))
        cpu.emu_start(cpu.reg_read(x.UC_X86_REG_EIP), STOP, timeout=1000000)
    info = (stage, fault, straps, events, hex(cpu.reg_read(x.UC_X86_REG_EIP)))
    if stage == "postcar":
        assert get(syms["checkpoint"]) == (0 if fault else 0x41495237), info
        assert events[-1] == ("refuse" if fault in ("dma", "smi") else "abort"), info
    elif fault or straps != 5:
        assert events and events[-1] in ("die", "refuse"), info
        if stage == "romstage":
            assert ("training" in events) == (fault not in ("wake", "warm", "reset", "hash")), info
            assert ("cbmem_recovery" in events) == (fault in (*SERVICES, "stuck")), info
    else:
        assert cpu.reg_read(x.UC_X86_REG_EIP) == STOP, info
        if stage == "romstage":
            assert get(syms["cbmem_initialized"]) == 1, info
            assert any(cpu.mem_read(0xaffff000, 4096)), info
            assert events == [*SERVICES[:-2], "training", *SERVICES[-2:]], info
            snapshot = bytes(cpu.mem_read(0xaff00000, 0x100000))
            assert snapshot.count(SAMPLE) == 1
            return snapshot


if __name__ == "__main__":
    if not __debug__:
        raise SystemExit("assertions required")
    for straps in range(16):
        run("bootblock", straps=straps)
    for fault in ("floating", "unstable", "disabled", "dma", "smi", "ucode"):
        run("bootblock", fault)
    print("Air72 bootblock: 16 straps, unstable and absent GPIO, DMA, SMI and microcode checked")
    for fault in ("", "hash", "warm", "wake", "reset", "decode", "drift", "status",
                  "revision", "alias", "part", "rank", "type", "tom", "dpr", "overlap",
                  "substitution", "ratio", "slot", "channel", "mchbar", "no_mrc", "floating_mrc",
                  "stuck", *SERVICES[-2:]):
        result = run("romstage", fault)
        if not fault:
            memory = result
    print("Air72 romstage: PEI v22, MRC digest, simulated training and 25 fault cases checked")
    for fault in ("", "dma", "smi", "unstable", "missing", "top", "substitution",
                  "sample", "mrc_changed", "mchbar"):
        run("postcar", fault, dram=memory)
    print("Air72 postcar: observer pinned only on clean simulated input")
