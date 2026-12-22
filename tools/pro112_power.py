"""Offline Pro11,2 RP03 power audit. Input is a local, pinned Ubuntu table
capture. Only a synthetic RAM namespace runs in userspace ACPICA.
"""
import base64
import hashlib
import json
from pathlib import Path
import re
import subprocess
import sys
import tempfile

from pro112_binding import require
from pro112_osc import method, table
from pro112_services import describe

PIN = "556c1784a8d9f9d3e42da8b178dfe6b1d079dc4f52b1282fbb0196966730de24"
NAMES = {"DSDT", "ECDT", *(f"SSDT{i}" for i in range(1, 10)),
         *(f"dynamic/SSDT{i}" for i in range(10, 13))}


def unpack(records):
    require(set(records) == NAMES, "incomplete or extra tables")
    tables = {}
    for name in sorted(NAMES):
        data = base64.b64decode(records[name]["data"], validate=True)
        require(hashlib.sha256(data).hexdigest() == records[name]["sha256"], "table hash")
        require(describe(data)[0] == Path(name).name[:4], "table signature")
        tables[name] = data
    require(hashlib.sha256(b"".join(tables.values())).hexdigest() == PIN, "unreviewed capture")
    for name, data in tables.items():
        if "SSDT" in name:
            require(not re.search(rb'RP03|ARPT|APWC|PDEN|WWEN|TAPD|WOWE|_RST|_PRR|_PR3|_PSC', data),
                    "inspect additional AML references")
    raw = table("DSDT", tables["DSDT"])
    require(raw.count(b'PDEN') == raw.count(b'WWEN') == 1 and
            not re.search(rb'_RST|_PRR|_PR3|_PSC', raw), "changed firmware interface")
    return tables


def fixture(dsdt):
    require("Name (TAPD, 0x00)" in dsdt and "TAPD = Arg0" in method(dsdt, "PDEN")
            and "WOWE = Arg0" in method(dsdt, "WWEN"), "unexpected power gate")
    # Extract only the reviewed methods. No original initialization, fields,
    # EC or PCI regions. Use one virtual sample per bounded link wait.
    rp = dsdt.split("Method (APPD,", 1)
    require(len(rp) == 2, "missing power methods")
    scope = rp[1].split("Method (WAPS,", 1)[0]
    body = "\n".join(method(dsdt, name) for name in ("OSDW", "APPD", "APPU", "ALPR"))
    body += "\n" + "\n".join(method(scope, name) for name in ("_PS0", "_PS3"))
    body = body.replace(r"\_SB.PCI0.LPCB.EC.APWC", "APWC")
    body = body.replace(r"\_SB.PCI0.RP03.ARPT.PSTA", "ASTA").replace(r"\_SB.PCI0.RP03.ARPT.AVND", "AVND")
    body = body.replace("_PS0", "UP00").replace("_PS3", "DN00").replace("Timer", "TICK ()")
    body = re.sub(r"Sleep \(0x[0-9A-F]+\)", "Noop", body)
    body = re.sub(r"/\*.*?\*/", "", body)
    body = body.replace("APWC = 0x00", "APWC = 0x00 Increment (NOFF)")
    body = body.replace("APWC = 0x01", "APWC = 0x01 Increment (NONN)")
    require(body.count("Increment (NOFF)") == 2 and body.count("Increment (NONN)") == 1,
            "unexpected EC branches")
    require(not re.search(r'OperationRegion|Field\s*\(|Load|Sleep|Timer|\\', body), "nonlocal fixture")
    names = "OSYS TAPD WOWE APWC SECB LACT AVND TPEN BMIE BMIS SNBS BNIR BNIS LDIS PSTA ASTA MABT NOFF NONN CONF TIME"
    return 'DefinitionBlock ("", "DSDT", 2, "SRVR", "POWER112", 1) {\n' + '\n'.join(
        f"Name ({name}, Zero)" for name in names.split()) + """
        Method (TICK, 0, Serialized) { TIME += 6000000 Return (TIME) }
        Method (WAPS, 0, Serialized) { Increment (CONF) }
    """ + body + """
        Method (TEST, 1, Serialized) {
            OSYS = 0x07DC
            If (Arg0 & 1) { OSYS = 0x2710 }
            TAPD = (Arg0 >> 1) & 1
            WOWE = (Arg0 >> 2) & 1
            APWC = (Arg0 >> 3) & 1
            SECB = 2
            If (Arg0 & 16) { SECB = 0xFF }
            LACT = (Arg0 >> 5) & 1
            AVND = 0x14E4
            If (Arg0 & 64) { AVND = 0xFFFF }
            BMIE = Zero
            BNIR = Zero
            LDIS = Zero
            PSTA = Zero
            ASTA = Zero
            MABT = Zero
            NOFF = Zero
            NONN = Zero
            CONF = Zero
            TIME = Zero
            If (Arg0 & 128) { UP00 () } Else { DN00 () }
            Return (NOFF | (NONN << 8) | (CONF << 16) | (APWC << 24))
        }
    }"""


def expected(mask):
    darwin, enabled, wake, power, hidden, link, absent, up = (bool(mask & 1 << i) for i in range(8))
    off = on = config = 0
    if darwin and enabled:
        if not up:
            if not wake:
                off, power = 1, False
        elif wake or not hidden or power:
            config = 1
        elif link and not absent:
            on, config, power = 1, 1, True
        else:
            off, on, power = 4, 5, True
    return off, on, config, int(power)


def audit(records):
    tables = unpack(records)
    rows = []
    with tempfile.TemporaryDirectory() as tmp:
        path = Path(tmp)

        def run(*args):
            p = subprocess.run(args, cwd=path, text=True, stdout=subprocess.PIPE,
                               stderr=subprocess.STDOUT, timeout=25)
            require(p.returncode == 0 and "ACPI Error" not in p.stdout, p.stdout[-1500:])
            return p.stdout

        for name in ("DSDT", "SSDT5"):
            (path / (name + ".dat")).write_bytes(tables[name])
        run("iasl", "-e", "SSDT5.dat", "-d", "DSDT.dat")
        source = fixture((path / "DSDT.dsl").read_text())
        (path / "power.asl").write_text(source)
        run("iasl", "power.asl")
        for start in range(0, 256, 24):
            masks = range(start, min(start + 24, 256))
            out = run("acpiexec", "-b", ";".join(f"execute TEST {i:#x}" for i in masks), "power.aml")
            values = re.findall(r"\[Integer\] = ([0-9A-Fa-f]+)", out)
            require(len(values) == len(masks), out[-1000:])
            for mask, value in zip(masks, values):
                row = expected(mask)
                require(int(value, 16) == int.from_bytes(bytes(row), "little"), f"case {mask} {value} {row}")
                rows.append(row)
    return dict(tables=len(tables), dynamic=[describe(tables[k])[2] for k in sorted(tables)
                                             if k.startswith("dynamic/")],
                cases=len(rows), down_skips=sum(not r[0] for r in rows[:128]),
                up_skips=sum(not r[1] for r in rows[128:]),
                reconfigure_without_enable=sum(r[2] and not r[1] for r in rows[128:]),
                enable_exhausted=sum(r[1] == 5 for r in rows),
                off_despite_link_active=sum(bool(i & 32) and r[0] for i, r in enumerate(rows[:128])),
                witness="command counts only")


if __name__ == "__main__":
    print(json.dumps(audit(json.loads(Path(sys.argv[1]).read_text())), indent=2))
