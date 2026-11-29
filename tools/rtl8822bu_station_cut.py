"""Decode the Netgear single-boundary OUT capture from either saved log."""

from rtl8188cu_credentials import NETGEAR_CUTS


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
    if probe:
        expected = ("station-cut-admission" if not probe["ready"] else
                    "station-cut-out" if not probe["usb"] else
                    "station-cut-drain" if not probe["drained"] else "station-cut-complete")
        if (result and result != expected) or (stop and not probe["pending"]):
            raise ValueError("Netgear sample contradicts the retirement receipt")
        if probe["ready"] and (probe["rx_pending"] != 4 or probe["ring_index"] != 42):
            raise ValueError("Netgear cutoff used a different queue depth or ring index")
        if probe["usb"] and (probe["cc"] != 1 or probe["residue"] or probe["pending"]):
            raise ValueError("Netgear sample has inconsistent USB completion")
        if probe["drained"] and (not probe["usb"] or probe["after_wp"] != probe["after_rp"]
                                   or probe["after_wp"] == probe["wp"]):
            raise ValueError("Netgear sample has inconsistent firmware drain")
    return {"checkpoint": checkpoint, "result": result, "probe": probe, "stop": stop}
