"""Verify two pre-attachment ChipControl reads and compare independent inputs."""
import json
from pathlib import Path
import re
import sys

import pro112_fence
import pro112_selector as selector
from pro112_binding import require

ROW = re.compile(r"pro112-chipword: pass=([01]) bar0=3028 width=4 value=0x00000000([0-9a-f]{8}) writes=0 attach=0")


def fixed_pair(text, final, pattern, loads):
    rows = [s for s in text.splitlines() if s.startswith(("pro112-chipword", "pro112-pmuctl", "pro112-pmustat", "pro112-ccclock", "pro112-ccinfo"))]
    require(len(rows) == 2, "expected two fixed-page reads")
    words = []
    for i, line in enumerate(rows):
        match = pattern.fullmatch(line)
        require(match and int(match[1]) == i, "fixed-page identity, order, offset or width")
        words.append(int(match[2], 16))
    value = words[0]
    require(value == words[1] and value not in (0xffffffff, 0xdeadbeef), "unstable or invalid word")
    block = "\n".join([selector.CHIP.replace("loads=2", f"loads={loads}"), *rows,
                       selector.CLEAN.replace("loads=2", f"loads={loads}")])
    require(block in text, "missing fixed-page identity, order or cleanup")
    windows = selector.receipt(text.replace(block, selector.CHIP + "\n" + selector.CLEAN), final)
    require(tuple(windows.values()) == ("0x18001000", "0x18101000", "0x0", "0x0", "0x0"),
            "unexpected selector baseline")
    return dict(windows=windows, loads=loads, passes=2, width=4,
                value=f"0x{value:08x}", mmio_writes=0, selector_writes=0, attach=False)


def receipt(text, final):
    return dict(fixed_pair(text, final, ROW, 10), bar0="0x3028")


def compare(sample):
    raw = Path(__file__).with_name("fixtures").joinpath("pro112-ubuntu-chipcontrol.txt").read_text()
    match = re.fullmatch(r"pro112chip v1 pci=0000:02:00\.0 device=14e4:43a0 sub=106b:0134 "
                         r"chip=15034360 erom=1810a000 bar0=3028 width=4 a=([0-9a-f]{8}) "
                         r"b=\1 win=18001000 wrap=18101000 writes=0\n", raw)
    require(match and match[1] == "00000000", "Ubuntu runtime receipt changed")
    native = int(sample["value"], 16)
    return {k: dict(value=f"0x{v:08x}", match=native == v, xor=f"0x{native ^ v:08x}")
            for k, v in (("ubuntu_runtime", int(match[1], 16)), ("synthetic", 0x12340000))}


def check_port(result):
    port = result["boundaries"]["00:1c.2"]
    device = int(port["before"]["device"], 16)
    require(device in (0x10000e, 0x11000e) and port["before"] == port["after"] and
            result["baseline"]["00:1c.2"]["device_status"] == hex(device >> 16),
            "unexpected or changing RP03 fixed-page profile")


def verify(folder):
    result = pro112_fence.verify(folder)
    check_port(result)
    sample = receipt((folder / "boot.log").read_text(), False)
    require(sample == receipt((folder / "exit.log").read_text(), True), "ChipControl exit mismatch")
    result.update(chipword=sample, comparison=compare(sample))
    return result


if __name__ == "__main__":
    print(json.dumps(verify(Path(sys.argv[1])), indent=2))
