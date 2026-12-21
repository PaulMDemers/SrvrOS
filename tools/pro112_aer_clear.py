"""Offline Pro11,2 W1C experiment. Only ordinary Python dictionaries change.

The archive proves the observation, never ownership or permission to clear.
A simulated checkpoint is a snapshot, not an atomic PCI operation or a delay.
"""
import json
from pathlib import Path
import sys

import pro112_efilog
from pro112_aer_header import CARD, CARD_FIELDS, PORT, PORT_FIELDS, LOG
from pro112_binding import require

RELEASE = "53e79b39ab4daa8f"
WORDS = (0x40000001, 3, 0xa060043c, 0)
# Clear the masked advisory indication first so the packet evidence survives
# a refusal at the first readback. Never copy back an entire status value.
ADVISORY = (CARD, 0x110, 32, 0x2000)
ABORT = (CARD, 0x104, 32, 0x8000)
PLAN = (ADVISORY, ABORT)
CHECKS = ("admission", "before_ce", "after_ce", "before_ue", "after_ue", "hold", "exit")


def profile(rp):
    require(rp in (0x10, 0x11), "unknown RP03 status")
    port = {**PORT_FIELDS, 4: 0x100007, 0x48: rp << 16 | 0xe}
    card = {**CARD_FIELDS, 0x10: 0xa0600004, 0x14: 0, 0x68: 0x44ac09,
            **dict(zip(LOG, WORDS))}
    return {(dev, off): value for dev, regs in ((PORT, port), (CARD, card))
            for off, value in regs.items()}


def w1c(bank, operation):
    require(operation in PLAN, "outside endpoint W1C allowlist")
    device, offset, _, mask = operation
    bank[device, offset] &= ~mask


def matches(bank, expected):
    # After UE clears, neither the log nor the low five pointer bits
    # establish freshness. Require all other control bits to stay fixed.
    for key, value in expected.items():
        actual = bank.get(key)
        if type(actual) is not int or not 0 <= actual < 0xffffffff:
            return False
        if expected[CARD, 0x104] == 0:
            if key[0] == CARD and key[1] in LOG:
                continue
            if key == (CARD, 0x118):
                if (actual ^ value) & ~31:
                    return False
                continue
        if actual != value:
            return False
    return True


def simulate(rp, *, owner=False, fenced=False, saved=False, changes=None, lost=None):
    """Inject snapshot replacements, racing status bits or lost acknowledgments.

    changes[checkpoint] replaces register values (None means a failed read).
    changes['race_ce'/'race_ue'] ORs bits after the guard but before W1C.
    lost=(step, applied) models both outcomes of an uncertain transaction.
    """
    expected = profile(rp)
    bank = expected.copy()
    attempts = []
    changes = changes or {}
    require(set(changes) <= set(CHECKS) | {"race_ce", "race_ue"}, "unknown checkpoint")
    require(lost is None or lost in (("ce", True), ("ce", False), ("ue", True), ("ue", False)),
            "unknown completion")

    def finish(outcome):
        return dict(outcome=outcome, simulated_attempts=attempts, physical_writes=0,
                    attachment=False, dma_grant=False, native_clear_qualified=False,
                    fresh_event_proven=False, retry=False,
                    ue=bank.get((CARD, 0x104)), ce=bank.get((CARD, 0x110)))

    if not (owner is True and fenced is True and saved is True):
        return finish("refused")

    def check(name):
        edits = changes.get(name, {})
        require(edits.keys() <= bank.keys(), "unknown field")
        bank.update(edits)
        return matches(bank, expected)

    if not check("admission"):
        return finish("stop_admission")
    for step, operation in zip(("ce", "ue"), PLAN):
        if not check("before_" + step):
            return finish("stop_before_" + step)
        for key, bits in changes.get("race_" + step, {}).items():
            require(key in ((CARD, 0x104), (CARD, 0x110)) and type(bits) is int
                    and 0 <= bits < 1 << 32, "invalid racing flag")
            bank[key] |= bits
        attempts.append(operation)
        if lost == (step, False):
            return finish("uncertain_" + step)
        w1c(bank, operation)
        if lost == (step, True):
            return finish("uncertain_" + step)
        expected[CARD, operation[1]] = 0
        if not check("after_" + step):
            return finish("stop_after_" + step)
    for checkpoint in ("hold", "exit"):
        if not check(checkpoint):
            return finish("stop_" + checkpoint)
    return finish("clear_at_samples")


def replay(folder):
    evidence = pro112_efilog.verify(folder, RELEASE)
    early = evidence["pre_limine"]
    require(evidence["fence_held"] and not evidence["attach"] and early["matches_fenced"]
            and early["d11_at_checkpoint"], "missing paired evidence")
    text = (folder / "boot.log").read_text().splitlines()
    row = "pro112-tlp: copy=0" + "".join(f" dw{i}={v:#018x}" for i, v in enumerate(WORDS))
    require(row in text, "foreign header")
    rp = int(evidence["rp03_status"], 16)
    for offset in (0x10, 0x14, 0x68):
        value = profile(rp)[CARD, offset]
        for n in (1, 2):
            require(f"pro112-wlan: pass={n} bus=2 offset={offset:#018x} value={value:#018x}" in text,
                    "foreign PCI window")
    args = dict(fenced=True, saved=True)
    return dict(release=RELEASE, rp=hex(rp), archived=simulate(rp, **args),
                assuming_exclusive_ownership=simulate(rp, owner=True, **args),
                ownership_proven=False, engine_idle_proven=False)


if __name__ == "__main__":
    if len(sys.argv) != 2:
        sys.exit("usage: pro112_aer_clear.py ARCHIVED_SESSION")
    print(json.dumps(replay(Path(sys.argv[1])), indent=2))
