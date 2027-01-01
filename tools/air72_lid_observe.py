#!/usr/bin/python3
"""Compare Ubuntu ACPI lid state to the Air7,2 SMC key. Run under a lid inhibitor."""
from pathlib import Path
import hashlib
import json
import os
import sys
import time


def require(ok, message):
    if not ok:
        raise RuntimeError(message)


def observe(smc, lid, seconds=120):
    selector = smc / "key_at_index"
    count = int((smc / "key_count").read_text())
    require(0 < count <= 4096, "Unexpected key count")
    old = int(selector.read_text())
    require(0 <= old < count, "Bad initial selector")
    latest = old

    def select(n):
        nonlocal latest
        require(int(selector.read_text()) == latest, "SMC key browser already in use")
        selector.write_text(str(n) + "\n")
        latest = n
        return (smc / "key_at_index_name").read_bytes().rstrip(b"\n")

    try:
        for n in range(count):
            if select(n) == b"MSLD":
                break
        else:
            raise RuntimeError("No MSLD key on this Air")
        require((smc / "key_at_index_type").read_bytes().strip() == b"ui8" and
                int((smc / "key_at_index_data_length").read_text()) == 1, "Unexpected MSLD format")
        start = time.monotonic()
        state = None
        progress = 0
        last = None
        changes = []
        while time.monotonic() - start < seconds:
            require((smc / "key_at_index_name").read_bytes().strip() == b"MSLD", "Selector changed")
            raw = (smc / "key_at_index_data").read_bytes()
            require(raw in (b"\x00", b"\x01") and int(selector.read_text()) == n, "Invalid MSLD sample")
            acpi = lid.read_text().split()[-1]
            require(acpi in ("open", "closed"), "Unknown ACPI lid state")
            pair = (acpi, raw[0])
            now = time.monotonic()
            if last != pair:
                changes.append([round((now-start)*1000), acpi, raw[0]])
                last, since = pair, now
            if now - since >= 0.4 and state != pair and pair == (("closed", 1) if progress%2 else ("open", 0)):
                progress += 1
                state = pair
                if progress == 5:
                    break
                if progress % 2:
                    print(f"Cycle {progress//2+1} of 2. Close the lid for 4 seconds, then reopen it.", file=sys.stderr, flush=True)
            time.sleep(.1)
        return dict(complete=progress == 5, states=progress, changes=changes)
    finally:
        if int(selector.read_text()) == latest:
            selector.write_text(str(old) + "\n")
        require(int(selector.read_text()) == old, "SMC selector changed during test")


def main():
    require(os.geteuid() == 0, "The Linux SMC key selector requires sudo")
    model = Path("/sys/class/dmi/id/product_name").read_text().strip()
    require(model == "MacBookAir7,2" and Path("/sys/class/dmi/id/board_name").read_text().strip()
            == "Mac-937CB26E2E02BB01", "Expected the reference Air")
    smc, = Path("/sys/devices/platform").glob("applesmc.*")
    lid, = Path("/proc/acpi/button/lid").glob("*/state")
    tables = Path("/sys/firmware/acpi/tables")
    hashes = {t.name: hashlib.sha256(t.read_bytes()).hexdigest()
              for t in sorted(tables.iterdir()) if t.name in ("FACP","DSDT") or t.name.startswith("SSDT")}
    result = dict(model=model, kernel_sleep=Path("/sys/power/mem_sleep").read_text().strip(), tables=hashes)
    try:
        result.update(observe(smc, lid))
    except (OSError, RuntimeError, ValueError) as exc:
        result.update(complete=False, error=str(exc))
    print(json.dumps(result,indent=2))
    print("Matched both lid cycles." if result["complete"] else result.get("error","Lid check incomplete."), file=sys.stderr)
    return 0 if result["complete"] else 1


if __name__ == "__main__":
    raise SystemExit(main())
