"""Execute the Air object's flat pre-RAM code with no stack or DRAM.
The PCI reset values are synthetic. Stop before the unresolved board jump.
"""
from functools import partial
from pathlib import Path
import subprocess
import sys
import tempfile


def section(path):
    names = {}
    for line in subprocess.check_output(["nm", path], text=True).splitlines():
        parts = line.split()
        if len(parts) == 3:
            names[parts[2]] = int(parts[0], 16)
    with tempfile.TemporaryDirectory() as tmp:
        flat = Path(tmp)/"start"
        subprocess.run(["objcopy", "-O", "binary", "-j", ".start", path, flat], check=True)
        return names, flat.read_bytes()


base = 0xffff0000
host, gpu, lpc = 0x16048086, 0x16268086, 0x9cc38086


def emulate(labels, image, expected, changes=None, signature=0x306d4, hypervisor=False, bsp=True, counts=(0, 0),
        drift=None):
    import unicorn as uc
    from unicorn import x86_const as x

    cfg = {(0, 0): host, (16, 0): gpu, (16, 8): 0x03000009, (16, 16): 4,
           (16, 24): 12, (16, 32): 1, (0xf8, 0): lpc, (0xe0, 0): 0x9c908086,
           (0xe0, 12): 0x810000}
    cfg.update(changes or {})
    cpu = uc.Uc(uc.UC_ARCH_X86, uc.UC_MODE_32)
    cpu.mem_map(base, 4096, uc.UC_PROT_EXEC | uc.UC_PROT_READ)
    cpu.mem_write(base, image)
    reads = []
    selector = None
    smi = iter(counts)

    def select(_, port, width, value, __):
        nonlocal selector
        assert selector is None and (port, width) == (0xcf8, 4)
        assert value & 0xffff0003 == 0x80000000
        selector = ((value >> 8) & 255, value & 255)

    def read(_, port, width, __):
        nonlocal selector
        assert selector is not None and (port, width) == (0xcfc, 4)
        key, selector = selector, None
        if key == drift and key in reads:
            return 0xffffffff
        reads.append(key)
        return cfg.get(key, 0xffffffff if not key[1] else 0)

    def cpuid(cpu, _):
        regs = [x.UC_X86_REG_EAX, x.UC_X86_REG_EBX, x.UC_X86_REG_ECX, x.UC_X86_REG_EDX]
        leaf = cpu.reg_read(regs[0])
        values = [(1, 0x756e6547, 0x6c65746e, 0x49656e69),
                  (signature, 0, int(hypervisor) << 31, 32)][leaf]
        for reg, value in zip(regs, values):
            cpu.reg_write(reg, value)
        return 1

    def msr(cpu, addr, size, _):
        reg = cpu.reg_read(x.UC_X86_REG_ECX)
        assert reg in (0x1b, 0x34)
        cpu.reg_write(x.UC_X86_REG_EAX, (int(bsp) << 8) if reg == 0x1b else next(smi))
        cpu.reg_write(x.UC_X86_REG_EDX, 0)
        cpu.reg_write(x.UC_X86_REG_EIP, addr+size)

    for insn, callback in ((x.UC_X86_INS_IN, read), (x.UC_X86_INS_OUT, select),
                           (x.UC_X86_INS_CPUID, cpuid)):
        cpu.hook_add(uc.UC_HOOK_INSN, callback, None, 1, 0, insn)
    for i in range(len(image)-1):
        if image[i:i+2] == b"\x0f\x32":
            cpu.hook_add(uc.UC_HOOK_CODE, msr, None, base+i, base+i)
    end = base + labels["air72_boundary"]
    cpu.emu_start(base+labels["flat_entry"], end, count=20000)
    if expected == "boundary":
        assert cpu.reg_read(x.UC_X86_REG_EIP) == end
        assert all((i, 0) in reads for i in range(256))
        assert [cpu.reg_read(r) for r in (x.UC_X86_REG_EBP, x.UC_X86_REG_EDI,
                                         x.UC_X86_REG_EBX)] == [host, gpu, 4]
        assert next(smi, None) is None
    else:
        assert cpu.reg_read(x.UC_X86_REG_EIP) == base+labels["refuse"]+1
        assert cpu.reg_read(x.UC_X86_REG_AL) == ord(expected), (expected, reads[-3:])


def main():
    run = partial(emulate, *section(sys.argv[1]))
    run("boundary")
    run("H", signature=0x306d3)
    run("H", hypervisor=True)
    run("H", bsp=False)
    run("H", counts=(1, 1))
    run("H", counts=(0, 1))
    for fn in (0, 16, 0xf8):
        reason = "D" if fn == 16 else "H"
        run(reason, {(fn, 0): 0xffffffff})
        run(reason, drift=(fn, 0))
    for off in (8, 16, 20, 24, 28, 32, 36, 48):
        run("D", {(16, off): 0x10000000})
    for off in (16, 24, 32):
        run("D", {(16, off): 0})
    # Post-firmware values from the local Air. Clearing just command decode
    # still leaves its BAR assignments, so this is not cold entry.
    for command in (0x407, 0):
        run("D", {(16, 4): command, (16, 16): 0xc0000004, (16, 24): 0xb000000c,
                  (16, 32): 0x3001})
    for command in (1, 2, 4, 7):
        run("D", {(16, 4): command})
        run("P", {(0xf8, 4): command})
    for bus in (1, 256, 65536):
        run("P", {(0xe0, 24): bus})
    for fn in range(256):
        if fn not in (0, 16, 0xf8):
            run("P", {(fn, 0): 0x12348086, (fn, 4): 4})
    print("PASS Air pre-RAM object, synthetic bus sweep, BSP/SMI, BAR, route and master refusals")


if __name__ == "__main__":
    main()
