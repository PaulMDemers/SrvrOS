"""Replay the loader observations independently of the running guest."""
import hashlib
import json
from pathlib import Path
import re
import sys

sys.path.insert(0, str(Path(__file__).resolve().parent))
from trial import FAULTS, TAG, layout_for
from exit_probe import addresses, decode
from exit_replay import EXPECTED, trace_for
from run import OFF, checksum, fields, require, vm
from same_boot.replay import read

SKIP = ("unarmed", "occupied", "scratch")
ALL = (*EXPECTED, *FAULTS, "independent")


def expected_accesses(name, root):
    # Start with the independently tested paused-CPU trace. In the
    # unpaused control only the loader performs the middle two passes.
    trace = trace_for(root, name if name in EXPECTED else "loader")
    if name in FAULTS:
        del trace[-37:-7]  # no kernel reads on refusal
    if name not in SKIP and name != "independent":
        pair = [read(i) for i in (28, 0, 12, 8, 12, 20, 16, 20, 36, 32, 36, 188, 184, 188, 28)] * 2
        # Locate the two consecutive EFI and debugger samples, allowing
        # only the expected intervening test commands.
        end = (len(trace) - 7 - (0 if name in FAULTS else 30))
        if name != "keep":
            end -= {"inactive": 1, "firmware": 1, "split": 4}.get(name, 7)
        require(trace[end-30:end] == pair, "Missing external sample")
        trace[end:end] = pair
    return trace


def stops(case, layout, name):
    if name == "independent":
        require(not (case / "exit.log").exists(), "Unpaused control used debugger")
        return
    base, callback, _ = addresses(case / "debug")
    log = (case / "exit.log").read_text()
    points = [base + layout["call"]]
    messages = ["exit-call efi=verified"]
    if name == "retry":
        points.extend([points[0] + 6, points[0]])
        messages.append("exit-retry rejected=invalid-parameter")
    points.extend([callback, base + layout["success"], base + layout["probe"]])
    messages.extend(["exit-notify", f"exit-success rva={layout['success']:x} status=0"])
    if name not in SKIP:
        points.append(base + layout["sampler"])
        messages.append("alias verified supervisor RO PAT=3")
    points.append(base + layout["returned"])
    messages.append("probe returned root=restored")
    actual = re.findall(r"^Temporary breakpoint \d+, (0x[0-9a-f]+) in ", log, re.M)
    require([int(n, 16) for n in actual] == points and log.rstrip().endswith("detached]") and
            [s for s in log.splitlines() if s.startswith(("exit-", "alias ", "probe "))] == messages,
            "Wrong debugger stops or restoration")


def record_for(name, token, identity, root):
    if name in SKIP or name == "identity":
        return [int(name == "occupied")] + [0] * 11
    initial, middle, _, _ = EXPECTED.get(name, EXPECTED["loader"])
    unit = [*identity, root, vm.INTERRUPT_ROOT | 7]
    first = [0x3130545631323150, token, vm.VTD, 2, initial, *unit]
    result = [TAG, token ^ int(name == "stale"), checksum(first), 2 if name == "retry" else 1,
              2, middle, *unit]
    result.append(checksum(result))
    if name == "corrupt":
        result[5] = OFF
    return result


def verify_case(case, layout, row):
    name = case.name
    initial, middle, final, keep = EXPECTED.get(name, EXPECTED["loader"])
    mode, reject = ("keep" if keep else "default"), name in FAULTS
    token = row["boot"]
    require(re.fullmatch("[0-9a-f]{16}", token) and int(token, 16), "Bad boot token")
    debug = (case / "debug").read_text().splitlines()
    roots = [int(s.split("=")[1], 16) for s in debug if s.startswith("srvr-iommu-efi root=")]
    require(len(roots) == 1 and debug.count("srvr-iommu-efi entered") == 1, "Mixed boots")
    root = roots[0]
    lines = [f"pro121-q35-efi stable=2 root=match irta=match gsts={initial:08x}",
             f"pro121-kernel ready boot={token}"]
    if reject:
        lines.append("pro121-kernel refused receipt")
    else:
        lines.extend([f"pro121-loader gsts={middle:08x} attempts={2 if name == 'retry' else 1:02x}",
                      f"pro121-kernel policy={mode} boot={token} before={initial:08x} after={final:08x} "
                      f"xor={initial ^ final:08x} passes=2+2 pointers=same grants=0"])
    require([s for s in debug if s.startswith("pro121-")] == lines + ["pro121-kernel stopped"],
            "Guest result mismatch")
    stops(case, layout, name)
    if name == "independent":
        identity = row["receipt"][6:9]
        require("words" not in row and "exit" not in row, "Unexpected external result")
    else:
        identity = row["identity"]
        require(row["root"] == root and row["token"] == token and row["exit"] == fields(middle) and
                decode(row["words"], identity, root) == middle, "External result mismatch")
    require(row["receipt"] == record_for(name, int(token, 16), identity, root), "Bad record")
    require(row["policy"] == mode and row["refused"] is reject and row["efi"] == fields(initial)
            and row["qtest_after"] == fields(final) and row["kernel"] == (None if reject else fields(final))
            and row["tables_match"] is True and row["allowed_control"] is True
            and row["denied_before"] is (initial != OFF) and row["denied_after"] is (final != OFF),
            "Unexpected table or DMA behavior")
    trace = (case / "trace").read_text().splitlines()
    require(trace == expected_accesses(name, root) and
            row["commands"] == [s.split()[-1] for s in trace if s.startswith("vtd_reg_write_gcmd ")],
            "Unexpected register trace")
    return tuple(identity)


def verify(build, folders):
    layout = layout_for(build / "obj/bin/BOOTX64.EFI")
    seen, tokens, identities, kernels = set(), set(), set(), {}
    for folder in folders:
        require(json.loads((folder / "layout.json").read_text()) == layout, "Loader layout changed")
        for case in sorted(folder.iterdir()):
            if not case.is_dir():
                continue
            name = case.name
            require(name in ALL and name not in seen, "Duplicate or unexpected case")
            row = json.loads((case / "row.json").read_text())
            payload = case / "payload"
            require(hashlib.sha256((payload / "loader/BOOTX64.EFI").read_bytes()).hexdigest() ==
                    layout["digest"], "Loader changed")
            digest = hashlib.sha256((payload / "srvros.elf").read_bytes()).hexdigest()
            require(kernels.setdefault(row["policy"], digest) == digest, "Kernel changed")
            require(row["boot"] not in tokens, "Reused boot")
            identities.add(verify_case(case, layout, row))
            tokens.add(row["boot"])
            seen.add(name)
            print(name, "verified")
    require(seen == set(ALL) and len(identities) == 1 and kernels["keep"] != kernels["default"],
            "Missing control or identity drift")
    print("PASS 14 Q35 histories, complete traces, receipts and DMA controls. No native grants.")


if __name__ == "__main__":
    verify(Path(sys.argv[1]), [Path(p) for p in sys.argv[2:]])
