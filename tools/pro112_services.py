"""Offline inventory for one pinned Pro11,2 image. No hardware or AML execution."""
from collections import Counter
import hashlib
import json
from pathlib import Path
import re
import subprocess
import sys

import pro112_aer
import pro112_aer_clear as clear
import pro112_osc
import pro112_ownership
import pro112_wlan
from pro112_binding import require

ARCHIVE = "40003fc468ad54f0b41300ec794ad41bf2bb1ba1c3602e1f34783c643e8f084e"
MANIFEST = "f928fd7161f076001e0251cda7cbbe238c2839b4716085404a65a83cba835584"
REQUIRED = {1: "extended_config", 2: "aspm", 4: "clock_pm", 16: "msi"}


def digest(raw):
    return hashlib.sha256(raw).hexdigest()


def describe(raw):
    require(len(raw) >= 8 and int.from_bytes(raw[4:8], "little") == len(raw), "ACPI length")
    sig = raw[:4].decode("ascii")
    if sig == "FACS":  # no standard SDT header/checksum
        require(len(raw) == 64, "FACS length")
        return sig, len(raw), ""
    require(len(raw) >= 36 and sum(raw) % 256 == 0, "ACPI checksum")
    require(sig not in ("HEST", "BERT", "ERST", "EINJ"), "error table requires separate review")
    return sig, len(raw), raw[16:24].rstrip(b" \0").decode("ascii")


def tables(folder):
    raw = [f.read_bytes() for f in sorted(folder.glob("*.dat"))]
    rows = [describe(data) for data in raw]
    require(len(rows) == 18 and digest(b"".join(raw)) == ARCHIVE, "foreign ACPI set")
    fadt, = [data for data in raw if data.startswith(b"FACP")]
    flags = int.from_bytes(fadt[109:111], "little")
    return rows, dict(iapc_boot_arch=hex(flags), no_msi=bool(flags & 8), no_aspm=bool(flags & 16))


def journal(text, rows):
    # Compare metadata, never infer XSDT pointer contents from the journal.
    pro112_osc.ubuntu(text)
    require(not re.search(r"\b(HEST|GHES|APEI|BERT|ERST|EINJ)\b|firmware.first", text, re.I),
            "possible firmware handling needs review")
    static, dynamic = [], []
    pending = False
    for line in text.splitlines():
        if line == "ACPI: Dynamic OEM Table Load:":
            require(not pending, "unpaired dynamic load")
            pending = True
            continue
        m = re.fullmatch(r"ACPI: (\w{4}) 0x([0-9A-F]+) ([0-9A-F]{6})(?: \(v\w+\s+\S+\s+(\S+).*)?", line)
        if not m:
            require(not line.startswith("ACPI: ") or " 0x" not in line or "id:" in line,
                    "unparsed ACPI inventory")
            continue
        sig, addr, length, name = m.groups()
        row = (sig, int(length, 16), name or "")
        if pending:
            dynamic.append(row)
            pending = False
        else:
            static.append((addr, row))
    require(not pending and dynamic == [("SSDT", 0x4f0, "Cpu0Cst"), ("SSDT", 0x67c, "ApIst"),
                                        ("SSDT", 0x119, "ApCst")], "dynamic inventory")
    require(sum(row[0] == "RSDP" for _, row in static) == 1, "root descriptor")
    xsdt, = [row for _, row in static if row[0] == "XSDT"]
    root = [r for r in rows if r[0] not in ("FACS", "DSDT")]
    require(xsdt[1] == 36 + 8 * len(root), "XSDT slot count")
    # FACS is logged twice at the same address on these boots.
    children = [(a, r) for a, r in static if r[0] not in ("RSDP", "XSDT")]
    require(len(children) == len(rows) + 1 and len(set(a for a, _ in children)) == len(rows)
            and Counter(r for _, r in set(children)) == Counter(rows)
            and sum(r[0] == "FACS" for _, r in children) == 2, "journal/table mismatch")
    return dict(xsdt_slots=len(root), dynamic_ssdt=len(dynamic), hest_observed=False,
                firmware_first="unresolved", ubuntu_policy="assumed")


def image(payload):
    raw = (payload / "manifest.json").read_bytes()
    require(digest(raw) == MANIFEST, "unexpected diagnostic")
    manifest = json.loads(raw)
    elf = payload / "srvros.elf"
    require(digest(elf.read_bytes()) == manifest["sha256"]["srvros.elf"], "kernel mismatch")
    names = {line.split()[-1] for line in subprocess.check_output(
        ["nm", "--defined-only", str(elf.resolve())], text=True).splitlines() if line.strip()}
    # Presence checks for reviewed paths only. Symbol names cannot establish
    # that a service is complete or that unnamed/inlined code is absent.
    require({"pci_read_extended_config32", "pro112_aer_capture", "pro112_fence_once",
             "pro112_fence_exit", "ioapic_route_pci_irq", "irq_handlers_dispatch",
             "uacpi_kernel_pci_write32"} <= names, "missing reviewed path")
    return manifest["git_head"]


def link(data, status):
    ctrl = int(data["link"], 16) & 0xffff
    return dict(aspm_bits=ctrl & 3, clkreq_enabled=bool(ctrl & 0x100),
                reporting_bits=int(data["device"], 16) & 15,
                msi_enabled=status["msi_enabled"], aer_at_100=int(data["header"], 16) & 65535 == 1)


def policy(results):
    # Reviewed service evidence for the pinned image only. Read access earns
    # partial credit in the gap analysis, never an advertised support mask.
    require(pro112_ownership.SUPPORT == sum(REQUIRED), "review changed support policy")
    observed = 1
    reasons = ["no documented SrvrOS PCI0 grant", "no demonstrated root error service"]
    if any(r["firmware"]["firmware_first"] == "unresolved" for r in results.values()):
        reasons.append("firmware-first handling unresolved")
    if any(not r["pci"]["00:1c.2"]["aer_at_100"] for r in results.values()):
        reasons.append("no observed RP03 AER at +0x100")
    if any(not r["pci"]["02:00.0"]["reporting_bits"] for r in results.values()):
        reasons.append("endpoint reporting bits clear")
    return dict(extended_config="diagnostic reads only", missing_service_evidence=[
        name for bit, name in REQUIRED.items() if bit & pro112_ownership.SUPPORT & ~observed],
        support_mask_to_advertise=None, blockers=reasons, root_aer_service_proven=False,
        firmware_first_excluded=False, apple_override=False,
        native_clear_qualified=False, attach=False, dma_grant=False)


def audit(archive, payload, runs):
    rows, flags = tables(archive / "acpi")
    source = image(payload)
    results = {}
    boots = set()
    for run in runs:
        meta = json.loads((run / "run.json").read_text())
        live = json.loads((run / "live.json").read_text())
        boot = meta["prior_boot_id"].replace("-", "")
        transition = meta["transition"]
        require(re.fullmatch("[0-9a-f]{32}", boot) and boot not in boots and transition not in results
                and meta["qualification_manifest_sha256"] == MANIFEST and live["exit_snapshot"] == "verified"
                and live["source"] == meta["source"] == source and live["model"] == "MacBookPro11,2"
                and live["release"] == meta["release"] == clear.RELEASE, "wrong boot or release")
        boots.add(boot)
        fw = journal((archive / (boot + ".log")).read_text(), rows)
        require(re.fullmatch("session-[0-9a-f]{16}-[0-9a-f]{2}", live["session"]), "session")
        folder = run / "return-evidence/sessions" / live["session"]
        for name in ("boot.log", "exit.log", "ecam.log", "window.log"):
            require(digest((folder / name).read_bytes()) == live["snapshots"][name]["sha256"], name)
        clear.replay(folder)
        logs = [(folder / name).read_text() for name in ("boot.log", "exit.log")]
        status = pro112_wlan.verify(*logs)
        data = pro112_aer.compare(*logs)
        results[transition] = dict(firmware=fw, pci={key: link(data[key]["before"], status[key])
                                                    for key in ("00:1c.2", "02:00.0")})
    require(set(results) == {"poweroff", "reboot"}, "need warm and cold runs")
    return dict(source=source, fadt=flags, observations=results, assessment=policy(results))


if __name__ == "__main__":
    if len(sys.argv) != 5:
        sys.exit("usage: pro112_services.py ARCHIVE PAYLOAD WARM_RUN COLD_RUN")
    print(json.dumps(audit(*map(Path, sys.argv[1:3]), list(map(Path, sys.argv[3:]))), indent=2))
