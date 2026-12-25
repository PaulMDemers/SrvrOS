"""Decode archived startup inputs only. They grant no hardware rights."""
import sys
from pathlib import Path

tools = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(tools))
import bcm43602_engines
import bcm43602_requesters
from bcm43602_inventory import isolation_observation, require


def replay(lines):
    first = next(i for i, line in enumerate(lines) if line.startswith("bcm43602-engine:"))
    start = next(i for i, line in enumerate(lines) if line.startswith("bcm43602-peer:"))
    status = isolation_observation(lines[:first], "archived")
    require(status["gsts"] == "0x41000000" and not status["translation"]
            and not status["live_allowed"], "Unexpected shared remapper state")
    peers = bcm43602_requesters.decode(lines[start:-2] + lines[-1:], status["other_masters"])
    rows = peers["functions"]
    audit = bcm43602_engines.decode(lines[first:start], lines[-2], rows)
    engines = audit["inherited"]
    require(engines["xhci"]["activity"] == engines["hda"]["activity"] == "no_run_bits",
            "Unexpected inherited USB or audio activity")
    fields = bcm43602_engines.FIELDS["ahci"].split()
    states = [tuple(sample[k] for k in fields) for sample in engines["ahci"]["samples"]]
    require(states == [(1, 1, 1, 1, 1, 1, 0)] * 2, "Unexpected inherited AHCI state")
    require([name for name, r in rows.items() if r["early"] != r["late"]] == ["00:1b.0"],
            "Unexpected early to late PCI changes")
    print(status["gsts"], *states[0])
    for name in bcm43602_requesters.baseline():
        r = rows[name]
        print(name, *(hex(r[k]) for k in ("id", "class_rev", "header", "buses", "early", "late")))


if __name__ == "__main__":
    replay((tools / "fixtures/bcm43602-pro121-engines.txt").read_text().splitlines())
