"""Decode the Netgear single-boundary OUT capture from either saved log."""

import re

from rtl8188cu_credentials import NETGEAR_CUTS

H2C_PHASES = ("startup-drained", "rx-only", "security", "dma")
H2C_SPLIT_PHASES = (*H2C_PHASES[:-1], "dma-bit0", "dma-bit2", "dma-bit5", "dma")
H2C_PRESERVE_PHASES = ("startup-drained", "dma-held", "security", "dma")
H2C_MASK = 0x3FFFF
RX_RING_TDS = 63
TRB_BYTES = 16


def receive_stop_matches(stop, wrap, ring_base):
    """Check the stopped Netgear bulk-IN cursor against the published TDs."""
    if not stop or stop["verified"] != 1:
        return False
    if not wrap:
        # Legacy fixed-depth runs did not reuse the transfer ring.
        return stop["deq"] in (stop["oldest"] | 1, stop["next"] | 1)
    if (not ring_base or ring_base % TRB_BYTES or wrap["stopped"] != 1 or
            not 0 <= wrap["posted"] - wrap["completed"] == stop["pending"] < RX_RING_TDS):
        return False

    valid_cursors = set()
    for ordinal, laps, pointer in ((wrap["completed"], wrap["completed_laps"], stop["oldest"]),
                                   (wrap["posted"], wrap["producer_laps"], stop["next"])):
        expected_laps, index = divmod(ordinal, RX_RING_TDS)
        if laps != expected_laps or pointer != ring_base + index * TRB_BYTES:
            return False
        cycle = 1 ^ (laps & 1)
        valid_cursors.add(pointer | cycle)
        if ordinal and index == 0:
            # Stop can leave the controller at Link before it toggles DCS.
            valid_cursors.add((ring_base + RX_RING_TDS * TRB_BYTES) | (cycle ^ 1))
    return stop["deq"] in valid_cursors


def desktop_receive_retirement(snapshots):
    """Verify a Netgear stop using validated snapshots from one session."""
    setup_prefix = b"rtl8822bu-rx-queue: phase=pre-firmware "
    retained_prefix = b"rtl8822bu-rx-queue: phase=retained-pre-firmware "
    setup = re.compile(rb"request=32768 posted=4 pending=4 completed=0 first=(0x[0-9a-f]+) "
                       rb"deq=(0x[0-9a-f]+) failed=0")
    bases = set()
    sources = []
    retained_count = 0
    for name in ("boot.log", "session-a.log", "session-b.log", "exit.log"):
        for line in snapshots.get(name, b"").splitlines():
            if name == "exit.log" and line.startswith(retained_prefix):
                retained_count += 1
                fields = line[len(retained_prefix):]
            elif line.startswith(setup_prefix):
                fields = line[len(setup_prefix):]
            else:
                continue
            match = setup.fullmatch(fields)
            if not match or int(match[2], 16) != (int(match[1], 16) | 1):
                return {"verified": False, "reason": "invalid_queue_setup"}
            bases.add(int(match[1], 16))
            if name not in sources:
                sources.append(name)
    if retained_count > 1:
        return {"verified": False, "reason": "duplicate_retained_queue_setup"}
    if len(bases) != 1:
        return {"verified": False, "reason": "conflicting_queue_setup" if bases else "missing_queue_setup"}

    exit_lines = snapshots.get("exit.log", b"").splitlines()

    def receipt(tag, fields):
        prefix = b"rtl8822bu-" + tag + b": "
        lines = [line for line in exit_lines if line.startswith(prefix)]
        if len(lines) != 1:
            return None
        values = rb" ".join(key + rb"=(0x[0-9a-f]+|[0-9]+)" for key in fields)
        match = re.fullmatch(values, lines[0][len(prefix):])
        if match:
            return {key.decode(): int(val, 16 if val.startswith(b"0x") else 10)
                    for key, val in zip(fields, match.groups())}

    stop = receipt(b"rx-stop", (b"deq", b"oldest", b"next", b"pending", b"verified"))
    wrap = receipt(b"rx-wrap", (b"posted", b"completed", b"producer_laps", b"completed_laps", b"stopped"))
    if not stop or not wrap:
        return {"verified": False, "reason": "missing_or_duplicate_exit_receipt"}
    if (stop["pending"] > 4 or
            not receive_stop_matches(stop, wrap, next(iter(bases)))):
        return {"verified": False, "reason": "invalid_stop_cursor"}
    return {"verified": True, "queue_sources": sources, "posted": wrap["posted"],
            "completed": wrap["completed"], "pending": stop["pending"], "laps": wrap["completed_laps"]}


def decode_h2c_trace(log, checkpoint="dma"):
    phases = {"dma": H2C_PHASES, "dma-bits": H2C_SPLIT_PHASES,
              "dma-preserve": H2C_PRESERVE_PHASES, "preserve-assoc": H2C_PRESERVE_PHASES,
              "preserve-ip": H2C_PRESERVE_PHASES}[checkpoint]
    samples = {}
    prefix = "rtl8822bu-h2c-trace: "
    for line in log.splitlines():
        if not line.startswith(prefix):
            continue
        fields = dict(field.split("=", 1) for field in line[len(prefix):].split())
        phase = fields.pop("phase")
        if phase not in phases or phase in samples:
            raise ValueError("Unexpected or duplicate Netgear H2C trace phase")
        sample = {key: int(value, 0) for key, value in fields.items()}
        sample["wp"] = sample["wp_raw"] & H2C_MASK if sample["wp_read"] else None
        sample["rp"] = sample["rp_raw"] & H2C_MASK if sample["rp_read"] else None
        samples[phase] = sample
    if list(samples) != [phase for phase in phases if phase in samples]:
        raise ValueError("Netgear H2C trace phases are out of order")

    previous = None
    first_change = None
    for phase in phases:
        sample = samples.get(phase)
        if not sample or not sample["valid"] or sample["wp"] is None or sample["rp"] is None:
            break
        pointers = (sample["wp"], sample["rp"])
        if previous is not None and pointers != previous:
            first_change = phase
            break
        previous = pointers
    complete = tuple(samples) == phases
    all_valid = complete and all(sample["valid"] and sample["wp"] is not None and
                                 sample["rp"] is not None for sample in samples.values())
    return {"samples": samples, "first_change": first_change,
            "all_boundaries_saved": complete, "pointers_preserved": all_valid and first_change is None}


def decode(log, checkpoint):
    selected = NETGEAR_CUTS.index(checkpoint) + 1
    tags = ("station-cut", "station-cut-stop", "station-cut-result")
    rows = {}
    for line in log.splitlines():
        tag, _, payload = line.partition(": ")
        tag = tag.removeprefix("rtl8822bu-") if tag.startswith("rtl8822bu-") else ""
        if tag not in tags:
            continue
        if tag in rows:
            raise ValueError(f"Duplicate Netgear receipt: {tag}")
        rows[tag] = dict(field.split("=", 1) for field in payload.split())
    summary = rows.get("station-cut-result")
    if summary and int(summary["cut"]) != selected:
        raise ValueError("Netgear receipt has the wrong cutoff")
    sample = rows.get("station-cut")
    if sample and sample.pop("phase") != checkpoint:
        raise ValueError("Netgear sample has the wrong cutoff")
    probe = {key: int(value, 0) for key, value in sample.items()} if sample else None
    stopped = rows.get("station-cut-stop")
    stop = {key: int(value, 0) for key, value in stopped.items()} if stopped else None
    result = summary["result"] if summary else None
    control_result = None
    if probe:
        control_result = ("station-cut-admission" if not probe["ready"] else
                          "station-cut-out" if not probe["usb"] else
                          "station-cut-drain" if not probe["drained"] else "station-cut-complete")
        continues = checkpoint in ("preserve-assoc", "preserve-ip") and control_result == "station-cut-complete"
        if (result and not continues and result != control_result) or (stop and not probe["pending"]):
            raise ValueError("Netgear sample contradicts the retirement receipt")
        if probe["ready"] and (probe["rx_pending"] != 4 or probe["ring_index"] != 42):
            raise ValueError("Netgear cutoff used a different queue depth or ring index")
        if probe["usb"] and (probe["cc"] != 1 or probe["residue"] or probe["pending"]):
            raise ValueError("Netgear sample has inconsistent USB completion")
        if probe["drained"] and (not probe["usb"] or probe["after_wp"] != probe["after_rp"]
                                   or probe["after_wp"] == probe["wp"]):
            raise ValueError("Netgear sample has inconsistent firmware drain")
    receipt = {"checkpoint": checkpoint, "result": result, "probe": probe, "stop": stop}
    if checkpoint in ("preserve-assoc", "preserve-ip"):
        receipt["control_result"] = control_result
    return receipt
