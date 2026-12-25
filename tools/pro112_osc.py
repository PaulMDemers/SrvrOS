"""Exercise only extracted AML from pinned archives in an isolated ACPICA fixture."""
import hashlib
import json
from pathlib import Path
import re
import struct
import subprocess
import sys
import tempfile

from pro112_binding import require

PINS = {
    "DSDT": "6df97efd56060763928f2142ffc0cab55e2deb1cf4b04164bc3ad85b31eff131",
    "SSDT5": "4a76f59c9afd97ccf3bc9ed511320e2289212acbfa811a2be55fe5b77824eb9b",
    "MCFG": "0e097004696cfc23012f877d7aeecf5652fe60b5f131a6775e24be8c83fe7abb",
}


def table(name, raw):
    require(hashlib.sha256(raw).hexdigest() == PINS[name], "foreign " + name)
    require(raw[:4] == name[:4].encode() and len(raw) == int.from_bytes(raw[4:8], "little")
            and sum(raw) % 256 == 0, "invalid table")
    return raw


def addresses(raw):
    base, segment, start, end, reserved = struct.unpack_from("<QHBBI", table("MCFG", raw), 44)
    require((base, segment, start, end, reserved) == (0xe0000000, 0, 0, 0x9b, 0), "MCFG")
    return {hex(off): hex(base + (2 << 20) + off) for off in (0x104, 0x110, 0x11c, 0x128)}


def ubuntu(text):
    rows = [line for line in text.splitlines() if "PNP0A08:00: _OSC:" in line]
    require(len(rows) == 1, "missing or ambiguous host bridge evidence")
    match = re.fullmatch(r"acpi PNP0A08:00: _OSC: OS assumes control of \[([A-Za-z0-9 ]+)\]", rows[0])
    require(match and {"AER", "PCIeCapability"} <= set(match[1].split()), "Ubuntu ownership unclear")
    return match[1].split()


def method(text, name):
    hits = re.findall(r"^( +)(Method \(" + name + r", .*?^\1\})", text, re.M | re.S)
    require(len(hits) == 1, "ambiguous method " + name)
    return hits[0][1]


def fixture(dsdt, ssdt, support=0):
    # Substitute RAM Names for GNVS and the P0P2 Link Disable field.
    # Do not load original firmware tables or execute their initializers.
    source = r'''
DefinitionBlock ("", "DSDT", 2, "SRVR", "OSC112", 1) {
 Name (OSYS, Zero)
 Name (OSCC, Zero)
 Name (NEXP, Zero)
 @OSDW
 Scope (\_SB) {
  Device (PCI0) {
   Name (_HID, EisaId ("PNP0A08"))
   Device (P0P2) { Name (_ADR, 0x00010000) Name (LDIS, Zero) }
   @GUID
   Name (CTRL, Zero)
   Name (SUPP, Zero)
   @NHPG
   @NPME
   @DTBP
   @_OSC
   Method (TEST, 5, Serialized) {
    OSYS = Arg0
    NEXP = Arg1
    \_SB.PCI0.P0P2.LDIS = Arg2
    OSCC = 0xFF
    Local0 = Buffer (12) {}
    CreateDWordField (Local0, 0, STS0)
    CreateDWordField (Local0, 4, SUP0)
    SUP0 = @SUPPORT
    CreateDWordField (Local0, 8, REQ0)
    STS0 = Arg3
    REQ0 = Arg4
    Local1 = _OSC (GUID, One, 3, Local0)
    CreateDWordField (Local1, 0, STS1)
    CreateDWordField (Local1, 8, RES1)
    CreateDWordField (Local1, 4, SUP1)
    If (SUP1 != @SUPPORT) { Return (Ones) }
    Return (STS1 | (RES1 << 8) | (OSCC << 40))
   }
  }
 }
}'''
    require(type(support) is int and support in (0, 0x17), "unsupported fixture mask")
    source = source.replace("@SUPPORT", hex(support))
    guid, = re.findall(r"Name \(GUID, ToUUID \(\"33db4d5b-1ff7-401c-9657-7441c03dd766\"\).*", dsdt)
    source = source.replace("@GUID", guid)
    for name in ("OSDW", "NHPG", "NPME", "DTBP", "_OSC"):
        source = source.replace("@" + name, method(ssdt if name == "DTBP" else dsdt, name))
    require("OperationRegion" not in source and "DTBP ()" in source, "unresolved or unsafe fixture")
    return source


def audit(folder, journal, support=0):
    result = dict(ecam=addresses((folder / "MCFG.dat").read_bytes()), ubuntu=ubuntu(journal),
                  srvros_grant_proven=False, native_clear_qualified=False)
    with tempfile.TemporaryDirectory() as tmp:
        path = Path(tmp)

        def run(*args):
            proc = subprocess.run(args, cwd=path, text=True, stdout=subprocess.PIPE,
                                  stderr=subprocess.STDOUT, timeout=20)
            require(proc.returncode == 0, proc.stdout)
            return proc.stdout

        for name in ("DSDT", "SSDT5"):
            file = name + ".dat"
            (path / file).write_bytes(table(name, (folder / file).read_bytes()))
        run("iasl", "-e", "SSDT5.dat", "-d", "DSDT.dat")
        run("iasl", "-d", "SSDT5.dat")
        source = fixture((path / "DSDT.dsl").read_text(), (path / "SSDT5.dsl").read_text(), support)
        (path / "model.asl").write_text(source)
        run("iasl", "model.asl")
        cases = []
        for osys, nexp in ((0x7dc, 0), (0x2710, 0), (0x2710, 1)):
            commands = []
            for ldis in (0, 1):
                for query in (1, 0):
                    for request in (0x18, 0x1c):
                        commands.append(f"execute _SB.PCI0.TEST {osys:#x} {nexp} {ldis} {query} {request:#x}")
            output = run("acpiexec", "-b", ";".join(commands), "model.aml")
            values = re.findall(r"\[Integer\] = ([0-9A-Fa-f]+)", output)
            require(len(values) == len(commands), output)
            for command, value in zip(commands, values):
                args = [int(x, 0) for x in command.split()[2:]]
                _, _, ldis, query, request = args
                darwin = osys == 0x2710
                status = query | (4 if darwin and not nexp else 0)
                control = request if darwin or ldis else request & ~4
                oscc = request if darwin and nexp else 0xff
                require(int(value, 16) == status | control << 8 | oscc << 40, command + ": " + value)
                cases.append(dict(support=support, osys=hex(osys), nexp=nexp, ldis=ldis, query=query,
                                  requested=hex(request), status=hex(status), returned=hex(control),
                                  oscc_changed=oscc != 0xff))
        result["synthetic"] = cases
    return result


if __name__ == "__main__":
    if len(sys.argv) != 3:
        sys.exit("usage: pro112_osc.py ACPI_ARCHIVE UBUNTU_JOURNAL_CAT")
    print(json.dumps(audit(Path(sys.argv[1]), Path(sys.argv[2]).read_text()), indent=2))
