"""Decode two fixed ChipCommon clock samples. No live register access."""
import json
from pathlib import Path
import re
import sys

import pro112_fence
import pro112_reset_audit
import pro112_return_audit
from pro112_binding import require
from pro112_chipword import check_port, fixed_pair

ROW = re.compile(r"pro112-ccclock: pass=([01]) bar0=31e0 width=4 cap=58680001 ext=3 pmucap=10a22b11 "
                 r"ctl=01770381 status=0000002e value=0x00000000([0-9a-f]{8}) "
                 r"begin_us=([1-9][0-9]{0,19}) end_us=([1-9][0-9]{0,19}) writes=0 attach=0")


def receipt(text, final, checked_us):
    pair = fixed_pair(text, final, ROW, 20)
    pro112_fence.check_times(checked_us)
    intervals = [[int(m[3]), int(m[4])] for m in ROW.finditer(text)]
    require(len(intervals) == 2, "unexpected clock interval count")
    (a, b), (c, d) = intervals
    require(checked_us[2] < a < b <= c < d < checked_us[3], "clock passes outside fence or out of order")
    word = int(pair["value"], 16)
    # Availability, requests and active backplane clock are different fields.
    return dict(pair, bar0="0x31e0", control="0x01770381", status="0x0000002e",
                pmu_capabilities="0x10a22b11", pass_intervals_us=intervals,
                force_ht=bool(word & 2), ht_request=bool(word & 0x10),
                have_alp=bool(word & 0x10000), have_ht=bool(word & 0x20000),
                backplane_alp=bool(word & 0x40000), backplane_ht=bool(word & 0x80000),
                external_resource_request=(word >> 8) & 7, external_resource_status=(word >> 24) & 7,
                other_bits=f"0x{word & ~0x070f0712:08x}")


def verify(folder):
    result = pro112_fence.verify(folder)
    check_port(result)
    pro112_reset_audit.summarize([result])
    pro112_return_audit.timing(result)
    times = result["fence"]["checked_us"]
    sample = receipt((folder / "boot.log").read_text(), False, times)
    require(sample == receipt((folder / "exit.log").read_text(), True, times), "clock exit mismatch")
    begin, end = sample["pass_intervals_us"]
    sample.update(last_remapper_read_to_start_us=begin[0] - result["sample"]["passes"][-1]["slot_end"],
                  hold_to_start_us=begin[0] - times[2], end_to_exit_us=times[3] - end[1])
    result["ccclock"] = sample
    return result


def replay_value(folder, clock_port, control, status):
    """Pin all three replies to the independently verified warm sessions."""
    evidence = verify(folder)
    port = int(evidence["boundaries"]["00:1c.2"]["before"]["device"], 16)
    sample = evidence["ccclock"]
    require(port == clock_port == 0x11000e, "mismatched warm RP03 profile")
    require(int(sample["control"], 16) == control == 0x01770381 and
            int(sample["status"], 16) == status == 0x2e, "mismatched PMU pair")
    value = int(sample["value"], 16)
    require(value == 0x01030000, "unrecognized warm ChipCommon clock")
    return value


if __name__ == "__main__":
    print(json.dumps(verify(Path(sys.argv[1])), indent=2))
