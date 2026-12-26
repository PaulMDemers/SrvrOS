"""Pro12,1 offline replay and finite AHCI counterexamples. No live adapter."""
import hashlib
import json
from itertools import combinations
from pathlib import Path
import struct
import sys

sys.path.insert(0, str(Path(__file__).resolve().parent))
from inspect_return import agents, report, require
from protection import storage_footprint

RELEASE = "f6651b9b0e8fac62"
SESSION = "session-000663822fa9313f-00"
SOURCE = "7d95f210c9c085e46254309617f12a8f393b518a"
KERNEL = "e1d6858f7a5e3a1966816c677fa7b9386dd970c18db0a6a3c2a11103525bc8ff"
LOADER = "333f7a69379b1f47e019be215885cdc078b9edd6e9255cbe2f706d6c5ec0ef06"
CONFIG = "5d71081d0e90d96a787300b43a756786053d3b758a030e4a8a6e26c48ec4b640"
OBSERVER = "67ecebc170271dfc1ba51bbd1043e3461747f34ca3d6130ff4d553b06ea6129f"
EXIT = "018b9613df969ee025c8daa2e69144d46c4aee0614c26b511fa541ef1dc12d4e"

# Collapse unrelated operations. Read order is specific to this binary.
# 'before1' represents the final pass's PxCMD read. 'after1' represents
# the last PxFBU read. No ordering guarantee is inferred from either.
OBSERVE = ("exit", "kernel", "ci0", "act0", "before1", "ci1", "act1", "after1", "use")
NORMAL = ("submit", "issue", "post", "complete")
QUEUED = ("submit", "tag", "issue", "accepted", "post", "complete")


def interleave(operations):
    """One command, all positions, preserving order within both streams."""
    size = len(operations) + len(OBSERVE)
    for positions in combinations(range(size), len(operations)):
        a, b = iter(operations), iter(OBSERVE)
        yield tuple(next(a) if i in positions else next(b) for i in range(size))


def observe(events, *, closed, ingress, ordered):
    """Replay one successful command. A None result contradicts a premise.

    Submit is the producer's handoff, issue is delivery to the controller.
    For NCQ, the tag precedes issue and outlives command acceptance.
    Post models the last data write before completion. Delivery may lag.
    Without a response ordering rule assume the worst case, where a
    posted write can remain pending until use. Do not estimate rates.
    Assume stable decode, no abort/reset, no hidden internal work after
    completion and no new submitters when closed. These are controls only.
    """
    submitted = issued = ci = active = pending = False
    for event in events:
        if event == "submit":
            submitted = True
        elif event == "tag":
            active = True
        elif event == "issue":
            issued = ci = True
        elif event == "accepted":
            ci = False
        elif event == "post":
            pending = True
        elif event == "complete":
            active = ci = False
        elif event == "kernel" and closed and not submitted:
            return None
        elif event == "before1" and ingress and submitted and not issued:
            return None
        elif event in ("ci0", "ci1") and ci:
            return None
        elif event in ("act0", "act1") and active:
            return None
        elif event == "after1" and ordered:
            pending = False
        elif event == "use":
            if not submitted:
                return None
            if ci or active:
                return "active"
            if not issued:
                return "undelivered"
            return "posted" if pending else "clear"
    raise ValueError("Missing use")


def explore(queued, *, closed, ingress, ordered):
    counts = dict(clear=0, active=0, posted=0, undelivered=0)
    examples = {}
    for events in interleave(QUEUED if queued else NORMAL):
        state = observe(events, closed=closed, ingress=ingress, ordered=ordered)
        if state is not None:
            counts[state] += 1
            if state != "clear":
                examples.setdefault(state, events)
    require(sum(counts.values()) > 0, "Empty model")
    return dict(queued=queued, closed=closed, ingress=ingress, ordered=ordered,
                histories=counts, counterexamples=examples)


def model():
    # Include both endpoints for the unknown delivery and data-ordering rules.
    return [explore(q, closed=c, ingress=i, ordered=o)
            for q in (False, True) for c in (False, True)
            for i in (False, True) for o in (False, True)]


def verify(run):
    def read(name):
        return json.loads((run / (name + ".json")).read_text())

    checkpoint, launch, receipt = map(read, ("checkpoint", "launch", "return"))
    for m in (checkpoint, launch, receipt):
        require((m["release"], m["git"], m["workspace"]) ==
                (RELEASE, SOURCE, "8adf57e0"), "Different Pro trial")
    require(launch["model"] == checkpoint["model"] == "MacBookPro12,1" and
            launch["boot_id"] == checkpoint["boot_id"] and receipt["session"] == SESSION and
            receipt["providers_complete"] and not receipt["pending"] and receipt["grants"] == 0,
            "Incomplete return")
    for name, expected in (("srvros.elf", KERNEL), ("loader/BOOTX64.EFI", LOADER),
                           ("loader/limine.conf", CONFIG), ("loader/PROBOOT.EFI", OBSERVER)):
        key = RELEASE + "/" + name
        raw = (run / key).read_bytes()
        require(hashlib.sha256(raw).hexdigest() == expected == launch["sha256"][key]
                == checkpoint["sha256"][key], "Different staged binary")
        if name == "srvros.elf":
            keep = struct.pack("<QQQQ", 0xc7b1dd30df4c8b88, 0x0a82e883a194f07b,
                               0x8ebaabe51f490179, 0x2aa86a59ffb4ab0f)
            require(keep not in raw, "Reassess loader IOMMU policy")
    workspace = read("workspace-after")
    logs = {}
    previous = b""
    for name in report.FILES:
        raw = (run / "evidence" / SESSION / name).read_bytes()
        require(hashlib.sha256(raw).hexdigest() == receipt["saved"][name] ==
                workspace[f"srvros-work/Logs/{SESSION}/{name}"] and
                raw.startswith(previous) and len(raw) > len(previous), "Changed receipt")
        previous = logs[name] = raw
    require(hashlib.sha256(logs["exit.log"]).hexdigest() == EXIT and
            report.verify(SESSION, logs, RELEASE) == "consistent", "Unverified exit")
    survey = read("result")
    require(not survey["synthetic"] and not survey["ownership_granted"] and
            all(agents.decode(blob.decode()) == survey for blob in logs.values()), "Survey drift")
    routes = survey["routes"]
    require(routes["storage_driver"]["candidate"] and routes["storage_driver"]["controller"] == "04:00.0"
            and routes["media"]["passes"] == 2 and routes["split_io"]["entries"] == 0,
            "Reassess storage clients")
    lines = logs["boot.log"].decode().splitlines()
    ssd = storage_footprint(lines, late=False)
    # The receipt is printed late. Use code order for EFI exit, and check
    # just the relative positions of the existing storage markers here.
    markers = ("bcm43602-engine: rid=1024 command=", "bcm43602-ahci: sample=0 ",
               "bcm43602-ahci: sample=1 ", "bcm43602-engine: rid=1024 sampled=1 unmapped=1",
               "bcm43602-ssd: stable=1 wide=1", "bcm43602-pin: installed=1")
    seen = [prefix for line in lines for prefix in markers if line.startswith(prefix)]
    require(tuple(seen) == markers, "Unexpected engine sample order")
    return dict(release=RELEASE, session=SESSION, post_exit_samples=2,
                pinned_pages=ssd["pinned_pages"], running=ssd["running"],
                keep_iommu_requested=False, kernel_translation=ssd["shared_translation"],
                loader_translation_change="unknown", completion_proven=False, grants=0)


if __name__ == "__main__":
    if len(sys.argv) != 2:
        sys.exit("usage: loader_boundary.py ARCHIVED_PRO_TRIAL")
    print(json.dumps(dict(physical=verify(Path(sys.argv[1])), simulations=model()), indent=2))
