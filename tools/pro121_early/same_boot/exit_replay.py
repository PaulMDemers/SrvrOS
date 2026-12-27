"""Reconcile the EFI receipt, paused Q35 sample, kernel receipt and entire register trace."""
import hashlib
import json
from pathlib import Path
import re
import sys

sys.path.insert(0, str(Path(__file__).resolve().parent))
from exit_probe import addresses, decode
from same_boot.replay import command, expected_trace, read
from run import LOADER, OFF, PRO, fields, require, vm

IR = vm.INTERRUPT_REMAP
PARTIAL = OFF | IR
# Independent oracle: initial, after successful EFI exit, at kernel, keep control.
EXPECTED = {
    "loader": (PRO, PRO, OFF, False),
    "firmware": (PRO, OFF, OFF, False),
    "split": (PRO, PARTIAL, OFF, False),
    "inactive": (OFF, OFF, OFF, False),
    "keep": (PRO, PRO, PRO, True),
    "retry": (PRO, PRO, OFF, False),
    "transient": (PRO, PRO, OFF, False),
}


def trace_for(root, name):
    initial, middle, _, keep = EXPECTED[name]
    # Take only the fixture setup and EFI sample from the original replay.
    pre = expected_trace(root, initial, True, True)[:-7]
    pair = [read(i) for i in (28, 0, 12, 8, 12, 20, 16, 20, 36, 32, 36, 188, 184, 188, 28)] * 2
    if name in ("firmware", "split", "transient"):
        pre += command(PRO, IR)
    if name in ("firmware", "transient"):
        pre += command(PARTIAL, 0)
    if name == "transient":
        pre += command(OFF, PRO ^ OFF)
    seq = pre + pair
    if not keep:
        seq.append(read(28))
        if middle == PRO:
            seq += command(PRO, IR) + [read(28)]
        if middle != OFF:
            seq += command(PARTIAL, 0) + [read(28)]
    return seq + pair + [read(28), read(32, 8), read(0), read(8, 8), read(16, 8), read(28), read(184, 8)]


def check_debugger(log, base, callback, retry):
    stops = [int(n, 16) for n in re.findall(r"^Temporary breakpoint \d+, (0x[0-9a-f]+) in ", log, re.M)]
    points = [base + 0xec82]
    labels = ["exit-call efi=verified"]
    if retry:
        points += [base + 0xec88, base + 0xeced]
        labels.append("exit-retry rejected=invalid-parameter")
    labels += ["exit-notify", "exit-success rva=ecf8 status=0"]
    require(stops == points + [callback, base + 0xecf8] and
            [s for s in log.splitlines() if s.startswith("exit-")] == labels and
            log.rstrip().endswith("detached]"), "Missing or reordered exit stops")


def check_case(case, row, name):
    before, middle, final, keep = EXPECTED[name]
    token = row["boot"]
    require(re.fullmatch("[0-9a-f]{16}", token) and int(token, 16) and row["token"] == token, "Boot mismatch")
    base, callback, _ = addresses(case / "debug")
    check_debugger((case / "exit.log").read_text(), base, callback, name == "retry")
    mode = "keep" if keep else "default"
    lines = (case / "debug").read_text().splitlines()
    roots = [int(s.split("=")[1], 16) for s in lines if s.startswith("srvr-iommu-efi root=")]
    require(roots == [row["root"]] and lines.count("srvr-iommu-efi entered") == 1, "Mixed roots")
    require([s for s in lines if s.startswith("pro121-")] == [
        f"pro121-q35-efi stable=2 root=match irta=match gsts={before:08x}",
        f"pro121-kernel ready boot={token}",
        f"pro121-kernel policy={mode} boot={token} before={before:08x} after={final:08x} "
        f"xor={before ^ final:08x} passes=2+2 pointers=same grants=0", "pro121-kernel stopped"],
        "Mixed EFI or kernel evidence")
    require(decode(row["words"], row["identity"], roots[0]) == middle and row["policy"] == mode and
            row["exit"] == fields(middle) and row["efi"] == fields(before) and
            row["kernel"] == row["qtest_after"] == fields(final) and row["tables_match"] is True and
            row["refused"] is False and row["allowed_control"] is True and
            row["denied_before"] is (before != OFF) and row["denied_after"] is (final != OFF),
            "Wrong measurement or DMA control")
    trace = (case / "trace").read_text().splitlines()
    require(trace == trace_for(roots[0], name) and
            row["commands"] == [s.split()[-1] for s in trace if s.startswith("vtd_reg_write_gcmd ")],
            f"Wrong access sequence for {name}")


def verify(folder):
    summary = json.loads((folder / "result.json").read_text())
    require(summary["loader"] == LOADER and summary["native_grants"] == 0 and
            summary["physical_writer"] == "unknown" and summary["dma_completion"] is False,
            "Wrong scope")
    records = summary["q35"]
    require(set(records) == set(EXPECTED), "Wrong cases")
    kernels, tokens = {}, set()
    for name, row in records.items():
        case = folder / name
        payload = case / "payload"
        require(hashlib.sha256((payload / "loader/BOOTX64.EFI").read_bytes()).hexdigest() == LOADER,
                "Loader mismatch")
        kernel = hashlib.sha256((payload / "srvros.elf").read_bytes()).hexdigest()
        check_case(case, row, name)
        mode = row["policy"]
        require(kernels.setdefault(mode, kernel) == kernel and row["boot"] not in tokens, "Mixed boots")
        tokens.add(row["boot"])
        print(name, "verified EFI/exit/kernel and full trace")
    require(kernels["keep"] != kernels["default"], "No policy control")


if __name__ == "__main__":
    verify(Path(sys.argv[1]))
