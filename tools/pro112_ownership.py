"""One synthetic PCI0 negotiation and one bounded W1C sequence per RAM fixture.

No device backend, OS grant import, firmware calls or reusable credentials.
"""
from dataclasses import dataclass
import json
from pathlib import Path
import struct
import sys

import pro112_aer_clear as clear
import pro112_osc as osc
from pro112_aer_header import CARD
from pro112_binding import require

# Conservative fixture policy following Linux ACPI_PCIE_REQ_SUPPORT.
# Ext config, ASPM, clock power management, MSI. No SrvrOS claim of support.
SUPPORT = 0x01 | 0x02 | 0x04 | 0x10
CONTROL = 0x08 | 0x10  # AER and PCIe capability only
BRIDGE = (r"\_SB.PCI0", "33db4d5b-1ff7-401c-9657-7441c03dd766", 1, 3)
MCFG = (0xe0000000, 0, 0, 0x9b)
ADDRESS = (0, 2, 0, 0)


@dataclass(frozen=True)
class Context:
    epoch: object
    support: int = 0
    firmware_first: bool = True
    exclusive: bool = False
    fenced: bool = False
    saved: bool = False
    windows: tuple = ()
    adopted: bool = False


@dataclass(frozen=True)
class Reply:
    epoch: object
    buffer: bytes
    bridge: tuple = BRIDGE
    oscc_changed: bool = False
    completed: bool = False


@dataclass(frozen=True)
class Store:
    bdf: tuple
    offset: int
    width: int
    mask: int


STORES = tuple(Store(ADDRESS, offset, width, mask) for _, offset, width, mask in clear.PLAN)


def validate_store(op, index):
    require(index in (0, 1), "invalid step")
    require(type(op) is Store and type(op.bdf) is tuple and
            all(type(v) is int for v in (*op.bdf, op.offset, op.width, op.mask))
            and op == STORES[index], "not the next endpoint status DWORD")


class Boot:
    """Each instance represents a fresh boot. Every refusal consumes the trial."""
    def __init__(self, rp):
        self.epoch = object()
        self.phase = "query"
        self.expected = clear.profile(rp)
        self.port = {k: v for k, v in self.expected.items() if k[0] != CARD}
        self.page = bytearray(4096)
        for (device, offset), value in self.expected.items():
            if device == CARD:
                struct.pack_into("<I", self.page, offset, value)
        self.attempts = []

    def guard(self, ctx):
        require(type(ctx) is Context and ctx.epoch is self.epoch, "foreign boot")
        require(type(ctx.support) is int and ctx.support == SUPPORT and
                ctx.firmware_first is False and ctx.exclusive is True, "ownership prerequisites")
        require(ctx.fenced is True and ctx.saved is True and ctx.adopted is True
                and type(ctx.windows) is tuple and len(ctx.windows) == 1
                and type(ctx.windows[0]) is tuple and all(type(v) is int for v in ctx.windows[0])
                and ctx.windows == (MCFG,), "missing fence, evidence or unique ECAM")
        snapshot = self.port.copy()
        for device, offset in self.expected:
            if device == CARD:
                snapshot[device, offset] = struct.unpack_from("<I", self.page, offset)[0]
        require(clear.matches(snapshot, self.expected), "PCI profile or readback changed")

    def negotiate(self, ctx, reply):
        phase, self.phase = self.phase, "stopped"
        require(phase in ("query", "request"), "out of order")
        self.guard(ctx)
        require(type(reply) is Reply and reply.epoch is self.epoch and reply.bridge == BRIDGE
                and reply.completed is True and reply.oscc_changed is False, "foreign or side-effecting response")
        # Exact wire image rejects errors, partial grants, extra controls,
        # swapped phases, short/oversized replies and changed support.
        expected = struct.pack("<III", int(phase == "query"), SUPPORT, CONTROL)
        require(type(reply.buffer) is bytes and reply.buffer == expected, "invalid PCI0 response")
        self.phase = "request" if phase == "query" else "ce"

    def store(self, ctx, op, completion="ack"):
        phase, self.phase = self.phase, "stopped"
        require(phase in ("ce", "ue"), "no current grant or out of order")
        self.guard(ctx)
        index = int(phase == "ue")
        validate_store(op, index)
        require(completion in ("ack", "dropped", "unknown_before", "unknown_after"), "bad fixture")
        base, _, start, _ = ctx.windows[0]
        _, bus, device, function = op.bdf
        address = base + ((bus-start) << 20) + (device << 15) + (function << 12) + op.offset
        require(address == (0xe0200110, 0xe0200104)[index], "alias")
        self.attempts.append((hex(address), op.width, hex(op.mask)))
        # The mask is the entire transaction. Only the emulated endpoint
        # performs the W1C transformation on its private backing bytes.
        if completion in ("ack", "unknown_after"):
            old, = struct.unpack_from("<I", self.page, op.offset)
            struct.pack_into("<I", self.page, op.offset, old & ~op.mask)
        require(completion in ("ack", "dropped"), "uncertain completion")
        self.expected[CARD, op.offset] = 0
        self.guard(ctx)
        self.phase = "ue" if index == 0 else "hold"

    def observe(self, ctx, checkpoint):
        phase, self.phase = self.phase, "stopped"
        require(phase in ("hold", "exit") and checkpoint == phase, "unexpected observation")
        self.guard(ctx)
        self.phase = "exit" if phase == "hold" else "done"


def synthetic_context(boot):
    return Context(boot.epoch, support=SUPPORT, firmware_first=False, exclusive=True,
                   fenced=True, saved=True, windows=(MCFG,), adopted=True)


def experiment(folder, cases):
    archive = clear.replay(folder)
    rp = int(archive["rp"], 16)
    require(archive["archived"]["outcome"] == "refused", "unexpected archive authorization")
    # Historical samples establish a fence and saved evidence only. They
    # cannot supply a live boot response or operating-system capabilities.
    baseline = Boot(rp)
    try:
        baseline.negotiate(Context(baseline.epoch, fenced=True, saved=True), None)
    except ValueError as exc:
        refusal = str(exc)
    else:
        raise AssertionError("archive granted ownership")
    require(not baseline.attempts and baseline.phase == "stopped", "archive effects")
    runs = []
    for osys, nexp in (("0x7dc", 0), ("0x2710", 0), ("0x2710", 1)):
        for ldis in (0, 1):
            boot = Boot(rp)
            ctx = synthetic_context(boot)
            selected = [c for c in cases if (c["osys"], c["nexp"], c["ldis"], c["requested"])
                        == (osys, nexp, ldis, hex(CONTROL))]
            require([c["query"] for c in selected] == [1, 0], "incomplete fixture")
            reason = None
            try:
                for c in selected:
                    data = struct.pack("<III", int(c["status"], 16), c["support"], int(c["returned"], 16))
                    boot.negotiate(ctx, Reply(boot.epoch, data, oscc_changed=c["oscc_changed"],
                                              completed=True))
                for op in STORES:
                    boot.store(ctx, op)
                for stage in ("hold", "exit"):
                    boot.observe(ctx, stage)
            except ValueError as exc:
                reason = str(exc)
            runs.append(dict(osys=osys, nexp=nexp, ldis=ldis, phase=boot.phase,
                             reason=reason, ram_attempts=boot.attempts))
    return dict(release=archive["release"], rp=archive["rp"], archive_decision="refused",
                archive_reason=refusal, hypothetical=runs, physical_writes=0, dma_grant=False, attach=False,
                native_clear_qualified=False)


if __name__ == "__main__":
    if len(sys.argv) < 4:
        sys.exit("usage: pro112_ownership.py ACPI_ARCHIVE UBUNTU_JOURNAL_CAT SESSION ...")
    fixture = osc.audit(Path(sys.argv[1]), Path(sys.argv[2]).read_text(), SUPPORT)
    print(json.dumps([experiment(Path(p), fixture["synthetic"]) for p in sys.argv[3:]], indent=2))
