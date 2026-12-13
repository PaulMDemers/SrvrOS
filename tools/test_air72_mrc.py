"""Run pinned Intel PEI code up to the first ME status read, in Unicorn only."""
from collections import Counter
from struct import pack, unpack_from

import unicorn as uc
from unicorn import x86_const as x

import build_air72
from test_air72_stages import MRC, elf, run

CAR = 0xff7c0000
ME_HFS2 = 0xf00b0048  # 00:16.0 + PCI_ME_HFS2, no cold ME state is available
SMBUS = 0xf00fb000
SMBUS_WRITES = [(0x20, 4, 0x400), (4, 1, 1), (0x40, 1, 0x11),
                (0x40, 1, 0x19), (0x40, 1, 0x19)]
# Only this initial subset of chipset configuration is modeled. No DRAM,
# graphics, ME, SPI flash controller or host device is exposed to the guest.
REGISTERS = {
    (0xf0000002, 2): 0x1604, (0xf00f8002, 2): 0x9cc3,
    (0xf00f80f0, 4): 0xfed1c001, (SMBUS+0x20, 4): 0x401,
    (SMBUS+4, 1): 1, (SMBUS+0x40, 1): 1,
}


def probe(call, version):
    stack, sp, pei, blob = call
    build_air72.check(blob, build_air72.MRC)
    cpu = uc.Uc(uc.UC_ARCH_X86, uc.UC_MODE_32)
    cpu.mem_map(CAR, 0x40000, uc.UC_PROT_READ | uc.UC_PROT_WRITE)
    cpu.mem_write(CAR, stack)
    cpu.mem_write(pei, pack("<I", version))
    cpu.mem_map(MRC, 0x37000, uc.UC_PROT_READ | uc.UC_PROT_EXEC)
    cpu.mem_write(MRC, blob)
    cpu.reg_write(x.UC_X86_REG_ESP, sp)
    end, = unpack_from("<I", stack, sp-CAR)
    tx, = unpack_from("<I", stack, pei-CAR+0xca)
    assert tx == elf("romstage")[0]["send_to_console"]
    console = bytearray()
    cpu.mem_map(tx & ~4095, 4096, uc.UC_PROT_READ | uc.UC_PROT_EXEC)
    cpu.mem_write(tx, b"\xc3")  # stand-in for the console callback, cdecl return

    def console_byte(cpu, addr, size, _):
        ptr = cpu.reg_read(x.UC_X86_REG_ESP)
        assert CAR+0x10000 <= ptr <= CAR+0x40000-8
        console.append(cpu.mem_read(ptr+4, 1)[0])

    cpu.hook_add(uc.UC_HOOK_CODE, console_byte, None, tx, tx)
    for page in {addr & ~4095 for addr, size in REGISTERS}:
        perm = uc.UC_PROT_READ | (uc.UC_PROT_WRITE if page == SMBUS else 0)
        cpu.mem_map(page, 4096, perm)
    for (addr, size), value in REGISTERS.items():
        cpu.mem_write(addr, value.to_bytes(size, "little"))

    reads, writes, ports, missing = [], [], [], []

    def pci_read(cpu, kind, addr, size, value, _):
        assert (addr, size) in REGISTERS
        reads.append((addr, size))
        if addr == SMBUS+0x20:  # I/O BAR type bit is read-only
            cpu.mem_write(addr, pack("<I", 0x401))

    def pci_write(cpu, kind, addr, size, value, _):
        writes.append((addr-SMBUS, size, value))
        assert writes == SMBUS_WRITES[:len(writes)]

    def output(cpu, port, width, value, _):
        ports.append((port, width, value))

    def read(cpu, port, width, _):
        assert (port, width) in ((0x75, 1), (0xcfc, 4))
        ports.append((port, width, None))
        return 0  # empty CMOS scratch bytes and no system reset or thermal trip

    def invalid(cpu, kind, addr, size, value, _):
        missing.append((kind, addr, size))
        return False

    cpu.hook_add(uc.UC_HOOK_MEM_READ, pci_read, None, 0xf0000000, 0xf00fffff)
    cpu.hook_add(uc.UC_HOOK_MEM_WRITE, pci_write, None, 0xf0000000, 0xf00fffff)
    cpu.hook_add(uc.UC_HOOK_INSN, read, None, 1, 0, x.UC_X86_INS_IN)
    cpu.hook_add(uc.UC_HOOK_INSN, output, None, 1, 0, x.UC_X86_INS_OUT)
    cpu.hook_add(uc.UC_HOOK_MEM_INVALID, invalid)
    try:
        cpu.emu_start(MRC, end, timeout=2000000, count=500000)
    except uc.UcError as err:
        if err.errno != uc.UC_ERR_READ_UNMAPPED or version != 22:
            raise
        assert missing == [(uc.UC_MEM_READ_UNMAPPED, ME_HFS2, 4)], missing
        assert cpu.reg_read(x.UC_X86_REG_EIP) == 0xfffb3d54
        assert ports == [(0x80, 1, 1), (0x400, 1, 255), (0x80, 2, 0xdd00),
                         (0x74, 1, 72), (0x75, 1, None), (0x74, 1, 73), (0x75, 1, None),
                         (0xcf8, 4, 0x8000f8a0), (0xcfc, 4, None)], ports
        assert writes == SMBUS_WRITES
        assert Counter(reads) == Counter({(0xf00f8002, 2): 66, (0xf0000002, 2): 1,
                                         (0xf00f80f0, 4): 1, (SMBUS+0x20, 4): 2,
                                         (SMBUS+4, 1): 1, (SMBUS+0x40, 1): 3})
        assert console.endswith(b"Initializing Memory\n")
        print("PEI 22 reached memory initialization, POST 0xdd00, stopped at ME HFS2 before training")
    else:
        assert version != 22 and cpu.reg_read(x.UC_X86_REG_EIP) == end
        assert cpu.reg_read(x.UC_X86_REG_ESP) == sp+4
        assert cpu.reg_read(x.UC_X86_REG_EAX) == 0xffffffff
        assert ports == [(0x80, 1, 1), (0x80, 1, 2)]
        assert not (missing or reads or writes or console)
        print(f"PEI {version} rejected by MRC before chipset access")


if __name__ == "__main__":
    if not __debug__:
        raise SystemExit("assertions required")
    call = run("romstage", capture_call=True)
    for version in (21, 23, 22):
        probe(call, version)
