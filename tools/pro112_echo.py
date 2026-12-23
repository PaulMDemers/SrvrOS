"""Compare RAM-only STA traces, including the subsystem read between selectors."""
from itertools import product
import subprocess

from pro112_binding import require


def check_boundary(events, words, empty, chip):
    # A selector request alone does not identify the active wrapper.
    require(len(words) == 76 and [words[i] for i in (3, 6, 11, 12)] ==
            [0x18000005, 0x181000c5, 0x18001005, 0x181010c5], "wrong ChipCommon or D11 pair")
    common = "18000000 18100000"
    d11 = "18001000 18101000"
    start = f"BAR 2 96 26 {common} R4 28 {chip:x}"
    require(events.count(start) == 1, "missing or repeated ChipControl read")
    prefix = [start, "CFG 2 96 27 80 18001000", "CFG 2 96 28 70 18101000"]
    fixed = {0: 1, 2: 0x112, 3: 0x106b, 64: 0x634, 65: 0x2420, 233: 0xd50b if empty else 0x430b}
    if not empty:
        fixed.update({72: 0x200, 74: 1})
    prefix.extend(f"BAR 2 {97+i} 28 {d11} R2 {0x3800+2*i:x} {fixed.get(i, 0):x}" for i in range(234))
    prefix.extend([
        "CFG 2 330 29 80 18000000", "CFG 2 330 30 70 18100000",
        f"BAR 2 331 30 {common} W4 28 {chip:x}",
        "CFG 2 331 31 80 18001000", "CFG 2 331 32 70 18101000",
        "PCI 2 331 25 2c 134106b",
        "CFG 2 331 33 80 18000000", "CFG 2 331 34 70 18100000",
        f"BAR 2 332 34 {common} W4 58 0", f"BAR 2 333 34 {common} W4 5c 0",
        "CFG 2 333 35 80 18001000", "CFG 2 333 36 70 18101000",
        "CFG 2 333 37 80 18000000", "CFG 2 333 38 70 18100000",
        f"BAR 2 334 38 {common} R4 600 0", f"BAR 2 335 38 {common} W4 600 200",
    ])
    for i, pair in enumerate((d11, common, d11, common, d11, d11, common)):
        base, wrapper = pair.split()
        prefix.extend([f"CFG 2 335 {39+2*i} 80 {base}", f"CFG 2 335 {40+2*i} 70 {wrapper}"])
    prefix.append(f"BAR 2 336 52 {common} R4 608 0")
    i = events.index(start)
    require(events[i:i+len(prefix)] == prefix and events.count(prefix[-1]) == 1,
            "different R11, echo or post-echo sequence")


def check_run(lines, words, empty, chip, suppressed):
    stores = (202 if empty else 213) - suppressed
    totals = (785, 127, 28) if empty else (820, 131, 34)
    counts = (*totals, 524 if empty else 548, stores, int(suppressed),
              22 if empty else 0, 9 if empty else 10, 42, 17)
    require(lines and lines[-1] == "END " + " ".join(map(str, counts)), "wrong echo outcome")
    events = lines[:-1]
    if not empty:
        require(events and events[-1] == "PASS hosted GET_REVINFO matches Ubuntu STA board "
                "106b:0134 rev 2420 and radio 42069000", "wrong STA identity")
        events = events[:-1]
    counters = dict(BAR=0, CFG=0, PCI=0)
    for line in events:
        row = line.split()
        require(row and row[0] in counters and len(row) == (9 if row[0] == "BAR" else 6),
                "bad event format")
        counters[row[0]] += 1
        require(row[2:4] == [str(counters["BAR"]), str(counters["CFG" if row[0] == "BAR" else row[0]])],
                "missing or out-of-order request")
    require(tuple(counters.values()) == totals, "incomplete echo trace")
    check_boundary(events, words, empty, chip)
    return events


def check_cuts(command, rom, events):
    # A probe write reaches the request logger before interception. A
    # probe read appears only when a reply returns to STA.
    probes = []
    for i, event in enumerate(events):
        row = event.split()
        if (row[0] == "BAR" and row[4] == "18001000" and 0x200 <= int(row[7], 16) < 0x380):
            require(row[5] == "18101000" and row[6] in ("W4", "R4"), "wrong DMA request")
            probes.append(i + (row[6] == "W4"))
    require(len(probes) == 59, "wrong DMA probe count")
    for cut, end in enumerate(probes, 1):
        lines = run(command + [str(cut)], rom)
        require(lines == events[:end] + [f"PASS quarantined probe {cut}"], f"changed prefix at probe {cut}")


def run(command, rom):
    trial = subprocess.run(command, input=rom, capture_output=True, timeout=30)
    require(trial.returncode == 0, f"echo replay failed {command[5:]}: {trial.stderr[-300:]!r}")
    return trial.stdout.decode("ascii").splitlines()


def compare(command, rom, words, cuts):
    traces = {}
    for empty, chip in product((False, True), (0, 0x12340000)):
        station = "empty" if empty else "synthetic"
        for suppressed in (False, True):
            args = command + [station, "pattern" if chip else "zero", "suppress" if suppressed else "store"]
            events = check_run(run(args, rom), words, empty, chip, suppressed)
            if not suppressed:
                traces[empty, chip] = events
            else:
                require(events == traces[empty, chip], "suppression changed the driver trace")
            if cuts:
                check_cuts(args, rom, events)
        print(f"PASS {station} +28={chip:08x} matched {len(events)} BAR and PCI events, one fewer RAM store")
    for empty in (False, True):
        changes = [a.split()[2] for a, b in zip(traces[empty, 0], traces[empty, 0x12340000]) if a != b]
        require(changes == ["96", "331"], "unexpected effect of ChipControl input")
    for chip in (0, 0x12340000):
        changes = [a.split()[2] for a, b in zip(traces[False, chip], traces[True, chip]) if a != b]
        require(changes == ["169", "171", "330"], "station traces diverged before the empty address exit")
    print("PASS selectors 31-38, PCI read 25, GPIO and synthetic PMU control, station prefix through BAR 785")
    if cuts:
        print("PASS all 472 DMA probe interruptions matched the uninterrupted prefixes")


def compare_pmu(command, rom, words, measured=None):
    """Only the eight PMU values may differ from the verified zero trace."""
    seeds = [0, 0xffffffff, 0xaaaaaaaa, 0x55555555]
    for bit in range(32):
        seeds.extend((1 << bit, 0xffffffff ^ (1 << bit)))
    inputs = list(enumerate(seeds)) if measured is None else [("warm", measured)]
    label = "68 synthetic inputs" if measured is None else f"warm input {measured:#010x}"
    for station, policy in product(("synthetic", "empty"), ("store", "suppress")):
        args = command[2:] + [station, "zero", policy]
        baseline = run([command[0], "--echo", *args], rom)
        check_run(baseline, words, station == "empty", 0, policy == "suppress")
        positions = []
        for number, cfg, op, off, value in (
                (334, 38, "R4", "600", "0"), (335, 38, "W4", "600", "200"),
                (350, 58, "R4", "3600", "0"), (351, 58, "W4", "3600", "400"),
                (352, 58, "R4", "3600", "0"), (359, 62, "R4", "3600", "0"),
                (360, 62, "W4", "3600", "400"), (361, 62, "R4", "3600", "0")):
            row = f"BAR 2 {number} {cfg} 18000000 18100000 {op} {off} {value}"
            require(baseline.count(row) == 1, f"unexpected PMU control request {number}")
            positions.append(baseline.index(row))
        for mode in ("split", "frozen", "shared", "clear-update"):
            for index, seed in inputs:
                first = seed | 0x200
                fixed = {"split": 0, "frozen": seed, "shared": first, "clear-update": first}[mode]
                reply = {"split": 0, "frozen": seed, "shared": first | 0x400,
                         "clear-update": first & ~0x400}[mode]
                values = (seed, first, fixed, fixed | 0x400, reply, reply, reply | 0x400, reply)
                expected = baseline.copy()
                for i, value in zip(positions, values):
                    expected[i] = baseline[i].rsplit(" ", 1)[0] + f" {value:x}"
                actual = run([command[0], "--pmu-views", *args, mode, str(index)], rom)
                require(actual == expected, f"PMU trace drift at {station} {policy} {mode} {seed:#x}")
        print(f"PASS {station} {policy} 4 PMU models x {label}, full traces matched")
