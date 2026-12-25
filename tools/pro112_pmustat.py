"""Decode guarded Pro PMU status samples. No register access or admission decision."""
import json
from pathlib import Path
import re
import sys

import pro112_fence
import pro112_reset_audit
from pro112_binding import require
from pro112_chipword import check_port, fixed_pair

ROW = re.compile(r"pro112-pmustat: pass=([01]) bar0=3608 width=4 cap=58680001 ext=3 pmucap=10a22b11 "
                 r"ctl=01770381 value=0x00000000([0-9a-f]{8}) writes=0 attach=0")


def receipt(text, final):
    pair = fixed_pair(text, final, ROW, 18)
    status = int(pair["value"], 16)
    return dict(pair, bar0="0x3608", control="0x01770381", pmu_capabilities="0x10a22b11",
                external_lpo_available=bool(status & 0x100), watchdog_reset=bool(status & 0x80),
                interrupt_pending=bool(status & 0x40), other_bits=f"0x{status & ~0x1c0:08x}")


def verify(folder):
    result = pro112_fence.verify(folder)
    check_port(result)
    pro112_reset_audit.summarize([result])
    sample = receipt((folder / "boot.log").read_text(), False)
    require(sample == receipt((folder / "exit.log").read_text(), True), "PMU status exit mismatch")
    result["pmustat"] = sample
    return result


def replay_value(folder, clock_port, control):
    """Require the warm status session and the independently checked control reply."""
    evidence = verify(folder)
    port = int(evidence["boundaries"]["00:1c.2"]["before"]["device"], 16)
    sample = evidence["pmustat"]
    require(port == clock_port == 0x11000e, "mismatched warm RP03 profile")
    require(int(sample["control"], 16) == control == 0x01770381, "mismatched PMU control")
    value = int(sample["value"], 16)
    require(value == 0x2e, "unrecognized warm PMU status")
    return value


if __name__ == "__main__":
    print(json.dumps(verify(Path(sys.argv[1])), indent=2))
