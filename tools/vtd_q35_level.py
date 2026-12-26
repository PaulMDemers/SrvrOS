"""External observations for two EDU functions sharing Q35 GSI 22."""
import re

from vtd_q35_supervisor import require

RECOVERY = ("level-recover", "level-timeout", "level-retain")
CASES = ("level", "level-service", "level-held", "level-clean", "level-lost",
         "level-silent", "level-no-eoi") + RECOVERY
HALTED = ("level-silent", "level-no-eoi")

HIGH = "ioapic_set_irq vector: 22 level: 1"
LOW = "ioapic_set_irq vector: 22 level: 0"
DELIVERY = ["ioapic_set_remote_irr set remote irr for pin 22",
            "vtd_ir_remap_msi_req addr 0xfee00000 data 0x802b",
            "vtd_ir_remap_msi (addr 0xfee00000, data 0x802b) -> (addr 0xfee00000, data 0x802b)"]
EOI = ["ioapic_eoi_broadcast EOI broadcast for vector 43",
       "ioapic_clear_remote_irr clear remote irr for pin 22 vector 43"]


def configure(args, folder):
    args.extend(["-device", "edu,addr=a", "-device", "edu,addr=e"])
    with (folder/"events").open("a") as events:
        events.write("apic_register_read\nioapic_set_irq\nioapic_set_remote_irr\nioapic_clear_remote_irr\n"
                     "ioapic_eoi_broadcast\nioapic_eoi_delayed_reassert\n")


def check_halt(case, lapic, pic):
    # The timer can pend on CPU0 as well. Require exact ownership of
    # vector 43, remote IRR and the physical level in both samples.
    def has(dump, register, value):
        prefix = register.split()
        rows = [s.split()[len(prefix):] for s in dump.splitlines() if s.split()[:len(prefix)] == prefix]
        require(len(rows) == 1, "missing or ambiguous "+register)
        return value in rows[0]

    pending = case == "level-silent"
    require(not has(lapic, "ISR", "43") and not has(lapic, "IRR", "43") and
            has(lapic, "IRR", "43(level)") == pending and
            has(lapic, "ISR", "43(level)") != pending and lapic.count("43(level)") == 1,
            "wrong halted LAPIC delivery state")
    require(re.search(r"pin 22 0x000000000000e02b dest=0 vec=43 +active-lo level +fixed +physical", pic)
            and has(pic, "Remote IRR", "22") and has(pic, "IRR", "22") == pending,
            "wrong shared input at halt")


def command(slot, value):
    return f"pci_cfg_write edu 00:{slot:02x}.0 @0x4 <- {value:#x}"


def fence(ordinary):
    # INTx disable for each slot also recomputes the low input.
    return [item for cmd in ordinary[:5]+[command(10, 0x402), command(14, 0x402)]
            for item in (cmd, LOW)] + ordinary[5:]


def setup():
    route = [(0x3c, 0x10000), (0x3d, 0), (0x3c, 0x1a02b), (0x3c, 0xa02b)]
    return [f"ioapic_mem_write ioapic mem write addr 0x10 regsel: {reg:#x} size 0x4 val {value:#x}"
            for reg, value in route] + [command(10, 2), LOW, command(14, 2), LOW]


def pending(case):
    # Both sources assert. The second must coalesce into the first.
    events = [HIGH, *DELIVERY, HIGH, "pending"]
    if case in ("level-service", "level-no-eoi"):
        events.append("servicing")
    if case == "level-no-eoi":
        events += [HIGH, LOW]
    return events


def finish(case, markers):
    if case == "level-service":
        markers.append("denial observed in shared handler before acknowledgement")
    # Clearing the first device must leave the wire high. A deliberately
    # held second assertion must redeliver after the first broadcast.
    events = [] if case == "level-service" else ["servicing"]
    events.append(HIGH)
    if case == "level-held":
        markers.append("held peer redelivered after first EOI")
        events += EOI + DELIVERY + ["pending", "servicing"]
    markers.append("both peers acknowledged once, then serviced independently")
    return events + [LOW, *EOI, "idle"] + [HIGH, *DELIVERY, "servicing", LOW, *EOI, "idle"]*2


def relevant(lines):
    # Reads select the low and high registers repeatedly. Keep every
    # window write, all remote IRR/EOI activity, and every input 22 event.
    # Decode vector 43 in CPU0's actual ISR / IRR / TMR bank reads.
    # Ignore unrelated bits such as the timer. Repeated observations
    # of the same state collapse, preserving ordering against the tail.
    samples = []
    previous = "idle"
    for line in lines:
        if line.startswith("apic_register_read "):
            match = re.fullmatch(r"apic_register_read register 0x(11|21|19) = (0x[0-9a-f]+)", line)
            if match:
                require(match[1] == ("11", "21", "19")[len(samples)], "out-of-order LAPIC sample")
                samples.append(bool(int(match[2], 16) & (1 << (43-32))))
                if len(samples) == 3:
                    isr, irr, level = samples
                    require(not (isr and irr) and (level or not (isr or irr)), "unexpected delivery mode")
                    state = "servicing" if isr else "pending" if irr else "idle"
                    if state != previous:
                        yield state
                    previous = state
                    samples.clear()
            continue
        if line.startswith("ioapic_set_irq ") and not line.startswith("ioapic_set_irq vector: 22 "):
            continue
        if re.fullmatch(r"ioapic_mem_write ioapic mem write addr 0x0 regsel: 0x[\da-f]+ size 0x4 val 0x3[cd]", line):
            continue
        yield line
    require(not samples, "partial LAPIC sample")
