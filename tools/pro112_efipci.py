"""Distinguish EFI observations from later kernel and ECAM samples."""
import json
import re
import sys
from pathlib import Path

import pro112_handoff
from pro112_binding import require

FIELDS = (*pro112_handoff.FIELDS, "header", "ue", "ce")


def parse(text, release, native=True, *, clients=False):
    lines = text.splitlines()
    rows = [line for line in lines if line.startswith("pro112-efipci")]
    require(len(rows) == 1 and re.fullmatch("[0-9a-f]{16}", release), "missing or repeated EFI evidence")
    pattern = (f"pro112-efipci: release=0x{release} valid={int(native)}" +
               "".join(f" {k}=(0x[0-9a-f]{{16}})" for k in FIELDS) + " extended=([01])")
    match = re.fullmatch(pattern, rows[0])
    require(match, "wrong release, malformed or unavailable EFI record")
    values = dict(zip(FIELDS, (int(v, 16) for v in match.groups()[:-1])))
    require(all(v < 0xffffffff for v in values.values()), "invalid EFI dword")
    if not native:
        require(not any(values.values()) and match[10] == "0", "unexpected VM sample")
        return
    if clients:
        require(0 <= text.find("pro112-eficlients: release=") < text.index(rows[0]) <
                text.find("pro112-fwmap: phase=0 "), "EFI client import order")
    else:
        require(text.index("pro112-handoff: phase=0") < text.index(rows[0]) <
                text.index("pro112-handoff: phase=1"), "EFI import order")
    require(values["link"] == 0x70110043, "wrong link")
    if match[10] == "0":
        require(not values["ue"] and not values["ce"], "partial AER")
        del values["ue"], values["ce"]
    else:
        require(values["header"] == 0x13c10001, "wrong AER capability")
    return {k: hex(v) for k, v in values.items()}


def vm(text, release):
    parse(text, release, native=False)


def verify(folder, release):
    sample, final = [parse((folder / name).read_text(), release) for name in ("boot.log", "exit.log")]
    require(sample == final, "EFI snapshot changed")
    result = pro112_handoff.verify(folder)
    early = result["handoff"]["samples"][0]
    card = result["boundaries"]["02:00.0"]["before"]
    result["efi"] = dict(sample=sample, changed_to_kernel=[k for k in early if sample[k] != early[k]],
                         changed_to_ecam=[k for k in ("ue", "ce") if sample[k] != card[k]]
                         if "ue" in sample else None)
    return result


if __name__ == "__main__":
    print(json.dumps(verify(Path(sys.argv[1]), sys.argv[2]), indent=2))
