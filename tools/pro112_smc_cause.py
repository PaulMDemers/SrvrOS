"""Correlate the post-boot SMC cause with a verified read-only native timer trial."""
import argparse
import json
from pathlib import Path
import re

from pro112_binding import require
from pro112_smc_timer import CAUSE_KEYS, check_directory
from pro112_wlan_smc import inventory, timer_observations


def analyze(record, returned_boot):
    require(isinstance(record, dict) and set(record) == {
        "samples", "selector_restored", "selector", "recovery_verified", "revision", "bios", "boot_id"
    }, "unexpected cause record")
    require(record["boot_id"] == returned_boot and isinstance(returned_boot, str)
            and re.fullmatch(r"[0-9a-f]{8}(?:-[0-9a-f]{4}){3}-[0-9a-f]{12}", returned_boot),
            "wrong Ubuntu return boot")
    require(record["bios"] == "MBP112.88Z.0142.B00.1708080655"
            and type(record["selector"]) is int and 0 <= record["selector"] < 601,
            "different firmware or selector")

    def raw(value, length):
        require(isinstance(value, str) and len(value) == 2*length and re.fullmatch("[0-9a-f]+", value),
                "invalid raw SMC field")
        return value

    revision = raw(record["revision"], 6)
    rows = record["samples"]
    require(isinstance(rows, list) and len(rows) == 3, "need three cause observations")
    timer = {key: record[key] for key in ("selector_restored", "recovery_verified")}
    timer["samples"] = []
    power, states, causes = [], [], []
    fields = {"start_ns", "end_ns", "NATJ", "NATi"}
    for row in rows:
        require(isinstance(row, dict) and set(row) == fields | {"MSPP", "MSPS", "MSSD"},
                "invalid cause fields")
        for key, length, dest in (("MSPP", 1, power), ("MSPS", 2, states)):
            pair = row[key]
            require(isinstance(pair, list) and len(pair) == 2, "missing power bracket")
            dest.extend(raw(x, length) for x in pair)
        causes.append(raw(row["MSSD"], 1))
        timer["samples"].append({k: row[k] for k in fields})
    timing = timer_observations(timer)
    steady = all(len(set(values)) == 1 for values in (power, states, causes))
    # Catalog labels only. The observed read could be stale or firmware-modified.
    label = {"c2": "restart", "c3": "shutdown"}.get(causes[0]) if steady else None
    return dict(bios=record["bios"], revision=revision, MSPP=power, MSPS=states, MSSD=causes,
                cause_signed=[int.from_bytes(bytes.fromhex(v), "big", signed=True) for v in causes],
                stable_context=steady, catalog_timer_label=label, timer=timing,
                cause_freshness_proven=False, arming_verified=False, expiry_verified=False,
                independent_card_reset_proven=False, dma_granted=False)


def correlate(record, directory, root, payloads):
    from pro112_eficlients import verify_return
    inventory(directory)
    check_directory(directory)
    for index, descriptor in CAUSE_KEYS.items():
        require(directory["keys"][index] == list(descriptor), "cause key mismatch")
    require(not any(row[0] == "MSSW" for row in directory["keys"]), "different shutdown interface")
    result = verify_return(root, payloads)
    obs = result["observation"]
    require(result["ubuntu_service"] == "matched" and "smc_timer" in obs, "need returned timer run")
    service = json.loads((root/"host-return.json").read_text())
    report = analyze(record, service["boot"])
    report.update(session=obs["sample"]["session"], native=obs["smc_timer"])
    return report


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ("reading", "directory", "run", "payloads"):
        parser.add_argument(name, type=Path)
    args = parser.parse_args()
    print(json.dumps(correlate(json.loads(args.reading.read_text()), json.loads(args.directory.read_text()),
                               args.run, args.payloads), indent=2))
