"""Verify native header capture and decode only after matching both snapshots."""
import json
from pathlib import Path
import re
import sys

import pro112_aer_header as header
import pro112_fence
from pro112_binding import require


def captured(boot, final):
    pro112_fence.states(boot, final)

    def rows(text):
        lines = [s for s in text.splitlines() if s.startswith(("pro112-fence", "pro112-tlp"))]
        log = [s for s in lines if s.startswith("pro112-tlp")]
        require(len(log) == 3 and lines[4:7] == log and lines[3].startswith("pro112-fence: "),
                "missing, refused or misplaced AER log")
        return log

    log = rows(boot)
    require(log == rows(final), "header evidence changed at exit")
    require(log[2] == "pro112-tlp: stable=1 guards=3 reads=8 writes=0 attach=0", "incomplete guards")
    samples = []
    for index, line in enumerate(log[:2]):
        pattern = f"pro112-tlp: copy={index}" + "".join(f" dw{i}=(0x[0-9a-f]{{16}})" for i in range(4))
        match = re.fullmatch(pattern, line)
        require(match, "malformed or reordered header")
        samples.append([int(value, 16) for value in match.groups()])
    require(samples[0] == samples[1], "unstable header")
    return header.decode(samples[0])


def verify(folder, release):
    profile = header.qualify(folder, release)
    decoded = captured(*[(folder / name).read_text() for name in ("boot.log", "exit.log")])
    return dict(release=release, rp03_status=profile["rp03_status"], first_error_bit=profile["first_error_bit"],
                guards=3, matching_copies=2, fence_held=True, attach=False,
                decoded=decoded, freshness_proven=False)


if __name__ == "__main__":
    print(json.dumps(verify(Path(sys.argv[1]), sys.argv[2]), indent=2))
