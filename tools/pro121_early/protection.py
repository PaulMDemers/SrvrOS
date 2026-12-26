"""Offline, no register adapter. Page intervals are half-open throughout."""
import hashlib
import json
import re
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parent))
from inspect_return import inspect, require

MIB = 256  # 4 KiB pages
HIGH = 1 << 20
LIMIT = 1 << 27  # 39-bit host address
PAGES = (1400, 1400, 1360) * 2
# The early owner fixture deliberately inserts holes between allocations.
RUNS = tuple((HIGH + i * 2048, HIGH + i * 2048 + n) for i, n in enumerate(PAGES))


def envelope(runs):
    require(len(runs) == 6, "Incomplete pair")
    for i, (start, end) in enumerate(runs):
        require(HIGH <= start < end <= LIMIT and end - start == PAGES[i], "Bad high run")
        require(all(end <= a or start >= b for a, b in runs[:i]), "Overlapping runs")
    lo = min(a for a, _ in runs) // MIB * MIB
    hi = (max(b for _, b in runs) + MIB - 1) // MIB * MIB
    return lo, hi


def compare(shared, graphics, runs, *, fetch="filtered", inherited=True):
    """Necessary conditions for one high region, never a grant.

    Assume the strongest case for the peer filter (all incoming direct
    peer DMA checked, shared translation off, protected range effective).
    'exempt' is a counterfactual control, not evidence of a display bypass.
    """
    require(fetch in ("filtered", "unknown", "exempt"), "Invalid fetch model")
    envelope(runs)
    for r in (shared, graphics):
        if r is not None:
            a, b = r
            require(HIGH <= a < b <= LIMIT and not (a % MIB or b % MIB), "Invalid region")
    if not inherited:
        return "would change protected memory configuration"
    if shared != graphics:
        return "different unit policies"
    if not shared:
        return "no peer filter"
    lo, hi = shared
    if any(a < lo or b > hi for a, b in runs):
        return "incomplete direct DMA coverage"
    if fetch == "filtered":
        return "required scanout also denied"
    if fetch == "unknown":
        return "display access unresolved"
    return "geometry only"


def sweep():
    # Every possible aligned endpoint in the two 24 MiB host arenas.
    # Extending farther only enlarges collateral coverage.
    lo, hi = envelope(RUNS)
    arenas = (HIGH, HIGH + 48 * MIB)
    touched = full = 0
    for i in range(48):
        for j in range(i+1, 49):
            region = HIGH + i * MIB, HIGH + j * MIB
            touched += 1
            for mode in ("filtered", "unknown", "exempt"):
                result = compare(region, region, RUNS, fetch=mode)
                if region[0] <= lo and region[1] >= hi:
                    require(result == dict(filtered="required scanout also denied",
                                           unknown="display access unresolved",
                                           exempt="geometry only")[mode], "Unexpected outcome")
                else:
                    require(result == "incomplete direct DMA coverage", "Missed a run")
            full += region[0] <= lo and region[1] >= hi
    return dict(input="synthetic early owner only", inside_arenas=touched,
                cover_all_six=full, min_mib=(hi-lo)//MIB, extra_pages=hi-lo-sum(PAGES),
                complete_arenas_mib=(arenas[1]-arenas[0])//MIB,
                extra_arena_pages=arenas[1]-arenas[0]-sum(PAGES),
                selective_fetch_proven=False, grants=0)


def ssd(lines):
    """Check active engines and addressing capability, never read DMA buffers."""
    prefixes = ("bcm43602-engine: rid=1024 command=", "bcm43602-ssd: stable=",
                "bcm43602-pin: installed=", "bcm43602-dma: observed=", "bcm43602-dma: rid=",
                "bcm43602-dma: sample=", "bcm43602-ahci:")
    require(sum(line.startswith(prefixes) for line in lines) == 9, "Incomplete or conflicting samples")
    for row in ("bcm43602-engine: rid=1024 command=6 power=0 pending=0",
                "bcm43602-ssd: stable=1 wide=1", "bcm43602-pin: installed=1",
                "bcm43602-dma: observed=1 fenced=1 domain_verified=0 live_allowed=0",
                "bcm43602-dma: rid=0300 bridge=00:1c.2 unit=fed91000 other_masters=23"):
        require(lines.count(row) == 1, row)
    for i in range(2):
        for row in (f"bcm43602-dma: sample={i} gsts=0x0000000041000000 translation=0 root_present=1",
                    f"bcm43602-ahci: sample={i} enabled=1 ports=1 start=1 fis=1 "
                    "list_running=1 receive_running=1 issued_or_active=0"):
            require(lines.count(row) == 1, row)
    return dict(wide=True, running=True, shared_translation=False, pmr="unobserved")


def storage_footprint(lines, *, late, first=0x74d03000):
    """Replay a known snapshot only. No live memory or capability reads."""
    result = ssd(lines)
    rows = [line for line in lines if line.startswith(("bcm43602-ssd:", "bcm43602-pin:"))]
    require(len(rows) == (7 if late else 4), "Unexpected storage audit length")
    require(rows[0] == "bcm43602-ssd: stable=1 wide=1" and rows[3] == "bcm43602-pin: installed=1",
            "Missing initial page pin")
    region = None
    for i, (base, size) in enumerate(((first, 1024), (first+4096, 256))):
        match = re.fullmatch(r"bcm43602-ssd: buffer=(\d) base=(0x[0-9a-f]{16}) bytes=(\d+) "
                             r"type=5 begin=(0x[0-9a-f]{16}) end=(0x[0-9a-f]{16}) tag=1", rows[i+1])
        require(match is not None, "Malformed SSD extent")
        slot, address, length, begin, end = [int(n, 0) for n in match.groups()]
        require((slot, address, length) == (i, base, size) and begin % 4096 == end % 4096 == 0
                and not base % 4096 and 0 < begin <= base < base+4096 <= end <= 1 << 39, "Unexpected SSD allocation")
        require(region in (None, (begin, end)), "Inconsistent memory map")
        region = (begin, end)
    if late:
        require(rows[4:] == ["bcm43602-ssd: buffer=0 late_tag=1 match=0",
                             "bcm43602-ssd: buffer=1 late_tag=1 match=0",
                             "bcm43602-pin: held=1"], "Changed late SSD pin or DMA overlap")
    return dict(**result, memory_map=[hex(x) for x in region], pinned_pages=[hex(first), hex(first+4096)],
                late_pin_checked=late, reported_bytes=1280, reserved_bytes=8192,
                missing=["continuous submission and base ownership", "prior work drain",
                         "interrupt message routing", "exclusive page use and stable decode"],
                authority=False)


def cache_replay(run):
    def read(name):
        return json.loads((run / (name + ".json")).read_text())

    launch, result, after = map(read, ("launch", "return", "workspace-after"))
    release = "a5fd425aab55b9ec"
    session = "session-00066353abdd0a3f-00"
    require(launch["model"] == "MacBookPro12,1" and launch["workspace"] == "8adf57e0"
            and launch["release"] == result["release"] == release
            and result["session"] == "srvros-work/Logs/" + session and not result["pending"]
            and result["cache"]["wb_pages"] == 8320 and result["cache"]["grants"] == 0,
            "Unexpected private-pair trial")
    prior = b""
    for name in ("boot.log", "session-a.log", "exit.log"):
        raw = (run / session / name).read_bytes()
        require(raw.startswith(prior) and len(raw) > len(prior)
                and hashlib.sha256(raw).hexdigest() == after[result["session"] + "/" + name],
                "Mismatched pair archive")
        prior = raw
        lines = raw.decode().splitlines()
        observed = storage_footprint(lines, late=True)
        require(sum(x.startswith("cmdline:") and "srvros.desktop-release="+release in x.split()
                    for x in lines) == 1, "Wrong boot")
        for row in ("pro121-pair: ram_model=1 first=65536 second=69760 pages=4160 mapped=8320 "
                    "checked=8320 restored=8320 retired=1 gpu_writes=0 hardware_owner=0 flips=0",
                    "pro121-cache: result=1 ring=1 sealed=1 wake=0 writes=0 grants=0",
                    "bcm43602-pin: held=1"):
            require(lines.count(row) == 1, row)
        for i in range(2):
            require(lines.count(f"pro121-private: checkpoint={i} passes=2 maps=4136 retained=0 hits=0")
                    == 1, "Missing full table check")
            ids = [x for x in lines if x.startswith(f"intel-display-identity: v=1 sample={i} ")]
            require(len(ids) == 1 and "id=0x00000000162b8086" in ids[0].split()
                    and ids[0].endswith(" bar2=0x00000000b000000c bar3=0x0000000000000000"),
                    "Changed graphics endpoint")
    return dict(release=release, ssd=observed, ggtt_walks=4, gmadr="0xb0000000",
                msac="unmeasured", physical_runs="not logged", grants=0)


def replay(cache, platform):
    v8 = inspect(platform)
    lines = (platform / "evidence" / v8["session"] / "exit.log").read_text().splitlines()
    storage = storage_footprint(lines, late=False)
    for name in ("boot.log", "session-a.log"):
        require(storage_footprint((platform / "evidence" / v8["session"] / name).read_text().splitlines(),
                                  late=False) == storage, "Different storage state")
    return dict(pair=cache_replay(cache), platform=dict(release=v8["release"], ssd=storage),
                simulation=sweep(), native_grants=0)


if __name__ == "__main__":
    print(json.dumps(replay(Path(sys.argv[1]), Path(sys.argv[2])), indent=2))
