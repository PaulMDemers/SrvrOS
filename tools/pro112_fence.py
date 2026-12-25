"""Replay the isolated BCM4360 command trial. No device or driver access."""
import json
import re
import sys
from pathlib import Path

import pro112_peer
from pro112_binding import require


def check_times(times):
    require(isinstance(times, (tuple, list)) and len(times) == 4 and
            all(type(t) is int for t in times) and
            0 < times[0] <= times[1] < times[2] < times[3] < 1 << 64 and
            times[2] - times[1] >= 20000, "short hold or invalid time order")


def states(boot, final):
    def rows(text):
        return [s for s in text.splitlines() if s.startswith("pro112-fence")]

    evidence = rows(final)
    require(len(evidence) == 6 and rows(boot) == evidence[:4], "missing or changed fence evidence")
    times = []
    for phase, line in enumerate(evidence[:3] + [evidence[4]]):
        cmd = 0x08100402 if phase else 0x08100006
        match = re.fullmatch(f"pro112-fence-state: phase={phase} command={cmd:#018x} "
                             f"device={0x123c10:#018x} ue={0x8000:#018x} ce={0x2000:#018x} us=([0-9]+)", line)
        require(match, "command, PCIe or error state changed")
        times.append(int(match[1]))
    check_times(times)
    match = re.fullmatch(r"pro112-fence: writes=1 polls=([1-9][0-9]{0,3}) held=1 attach=0", evidence[3])
    require(match and int(match[1]) <= 1000, "unverified drain")
    require(evidence[5] == "pro112-fence-end: writes=1 held=1 restore=reset attach=0", "exit check")
    return dict(command_before="0x0006", command_after="0x0402", writes=1, polls=int(match[1]),
                checked_us=times, held_until_exit_check=True, engine_idle_proven=False, attach=False)


def verify(folder):
    result = pro112_peer.verify(folder, sample=True)
    boot, final = [(folder/n).read_text() for n in ("boot.log", "exit.log")]
    require(result["dma_isolation"] == "translation_disabled_at_samples" and
            not any(v["changed"] for v in result["boundaries"].values()), "unexpected preflight")
    require("pro112-fence-state: phase=0 " in boot,
            "no initial fence snapshot, no verified command fence")
    require(boot.index(pro112_peer.SAMPLED) < boot.index("pro112-fence-state: phase=0") and
            final.index("pro112-fence-end:") < final.index("pro112-wlan: saving baseline"), "phase order")
    result["fence"] = states(boot, final)
    return result


if __name__ == "__main__":
    print(json.dumps(verify(Path(sys.argv[1])), indent=2))
