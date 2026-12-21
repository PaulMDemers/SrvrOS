"""Require two matching IOCTL observations and the prior D11 wrapper profile."""
import argparse
import json
import re
from pathlib import Path

import pro112_d11state as state
import pro112_fence
from pro112_binding import require

HEADER = state.HEADER.replace("loads=8", "loads=10")
CLOCK = re.compile(r"pro112-d11clock: pass=([01]) offset=0x1408 ioctl=0x000000000000([0-9a-f]{4}) "
                   r"writes=0 attach=0")


def receipt(text, final):
    lines = [s for s in text.splitlines() if s.startswith(("pro112-d11state", "pro112-d11clock"))]
    require(len(lines) == 5 and lines[0] == HEADER, "incomplete D11 clock evidence")
    values = []
    for i, line in enumerate(lines[3:]):
        m = CLOCK.fullmatch(line)
        require(m and int(m[1]) == i, "IOCTL address, order or width")
        values.append(int(m[2], 16))
    v = values[0]
    require(v == values[1] and v not in (0xffff, 0xdead), "dead or changing IOCTL")
    clean = state.cc.selector.CLEAN
    block = "\n".join([*lines, clean.replace("loads=2", "loads=22")])
    require(block in text, "D11 clock count or cleanup")
    baseline = "\n".join([state.HEADER, *lines[1:3], clean.replace("loads=2", "loads=20")])
    sample = state.receipt(text.replace(block, baseline), final)
    require(sample["reset_asserted"] and sample["iost"] == "0x1008", "unexpected wrapper profile")
    sample.update(wrapper_loads=10, total_loads=22, ioctl=hex(v), clock_enable=bool(v & 1),
                  force_gated_clocks=bool(v & 2), other_bits=hex(v & ~3))
    return sample


def verify(folder):
    evidence = pro112_fence.verify(folder)
    port = evidence["boundaries"]["00:1c.2"]
    device = int(port["before"]["device"], 16)
    require(device in (0x10000e, 0x11000e) and port["before"] == port["after"] and
            evidence["baseline"]["00:1c.2"]["device_status"] == hex(device >> 16),
            "RP03 clock trial profile")
    sample = receipt((folder/"boot.log").read_text(), False)
    require(sample == receipt((folder/"exit.log").read_text(), True), "D11 clock exit mismatch")
    evidence["d11clock"] = sample
    return evidence


def check_replay_profile(sample):
    require((sample["ioctl"], sample["iost"], sample["reset_asserted"], sample["reset_status"])
            == ("0x0", "0x1008", True, 0), "D11 replay fixture differs from capture")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("session", type=Path)
    parser.add_argument("--replay-profile", action="store_true",
                        help="require the initial state used by the private host replay")
    args = parser.parse_args()
    evidence = verify(args.session)
    if args.replay_profile:
        check_replay_profile(evidence["d11clock"])
    print(json.dumps(evidence, indent=2))
