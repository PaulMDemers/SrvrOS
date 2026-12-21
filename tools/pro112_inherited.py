"""Compare archived Pro11,2 reboot/poweroff pairs in RELEASES order."""
import hashlib
import json
from pathlib import Path
import re
import sys

import pro112_aerlog
import pro112_d11clock
import pro112_efilog
import pro112_efipci
import pro112_handoff
import pro112_roots
from pro112_aer_clear import WORDS, profile
from pro112_aer_header import CARD, PORT
from pro112_binding import require

RELEASES = ("7ccbe2b38c84a70f", "da7055c7c24af915", "35c975e6d326c851",
            "d4820ad610024399", "53e79b39ab4daa8f", "6e16d02b5a964d92")
RP = PORT, 0x48


def inventory(text):
    passes = []
    for i in (1, 2):
        rows = re.findall(rf"^pro112-wlan: pass={i} bus=([02]) offset=(0x[0-9a-f]+) "
                          r"value=(0x[0-9a-f]+)$", text, re.M)
        regs = {(PORT if b == "0" else CARD, int(off, 16)): int(v, 16) for b, off, v in rows}
        require(len(rows) == len(regs) == 35, "incomplete or duplicate inventory")
        passes.append(regs)
    require(passes[0] == passes[1], "inventory drift")
    return passes[0]


def sample(path, index, transition):
    def load(name):
        return json.loads((path / (name + ".json")).read_text())

    release = RELEASES[index]
    run, live = load("run"), load("live")
    host = load("host-return" if index else "auto-return")
    require(run["release"] == live["release"] == host["release"] == release, "wrong release")
    require(host["passed"] and host["boot"] == load("ubuntu-after")["boot_id"] and
            load("ubuntu-after")["recovered"], "missing recovery")
    journal = path / ((transition if not index else "transition") + ".log")
    require(run["transition"] == transition and
            f"Reached target {transition}.target" in journal.read_text(), "wrong shutdown path")
    require(live["exit_snapshot"] == "verified" and live["snapshots"] == load("replay")["snapshots"],
            "inconsistent replay")
    folder = path / "return-evidence/sessions" / live["session"]
    require(folder.resolve().parent == (path / "return-evidence/sessions").resolve(), "bad session")
    for name in ("boot.log", "exit.log", "window.log", "ecam.log"):
        require(hashlib.sha256((folder / name).read_bytes()).hexdigest() ==
                live["snapshots"][name]["sha256"], "snapshot digest mismatch")

    if index == 0:
        data = pro112_d11clock.verify(folder)
        pro112_d11clock.check_replay_profile(data["d11clock"])
    elif index == 1:
        data = pro112_handoff.verify(folder)
    else:
        data = pro112_efipci.verify(folder, release)
        efi = data["efi"]
        require(efi["changed_to_kernel"] == efi["changed_to_ecam"] == [] and
                efi["sample"]["header"] == "0x13c10001", "EFI drift")
    if index:
        require(data["handoff"]["differences"] == [[], []], "pre-scan drift")
    require(data["fence"]["held_until_exit_check"], "fence failed")
    text = (folder / "exit.log").read_text()
    if index >= 3:
        pro112_aerlog.verify(folder, release)
        line = "pro112-tlp: copy=0" + "".join(f" dw{i}={w:#018x}" for i, w in enumerate(WORDS))
        require(line in text.splitlines(), "changed raw header")
    if index >= 4:
        early = pro112_efilog.verify(folder, release)["pre_limine"]
        require(early["matches_fenced"] and early["d11_at_checkpoint"], "EFI header or selector")
    if index == 5:
        pro112_roots.verify(folder, release)
    regs = inventory(text)
    port, card = (data["boundaries"][dev]["before"] for dev in (PORT, CARD))
    require(port["device"] == hex(regs[RP]) and port["header"] == "0x0", "RP03 mismatch")
    expected = profile(regs[RP] >> 16)
    expected[CARD, 4] = 0x08100006  # Inventory predates the fence.
    require(all(v == expected[k] for k, v in regs.items() if k in expected), "profile mismatch")
    for key, offset in zip(("header", "ue", "mask", "severity", "ce", "ce_mask", "control"),
                           range(0x100, 0x11c, 4), strict=True):
        require(int(card[key], 16) == expected[CARD, offset], "AER baseline mismatch")
    return run, live["session"], regs, card, data["fence"], data.get("d11clock")


def completion(fence, wrapper):
    """Use only verified fence and wrapper receipts. No ordering extrapolation."""
    before, after, hold, exit_check = fence["checked_us"]
    require(fence["command_before"] == "0x0006" and fence["command_after"] == "0x0402"
            and fence["writes"] == 1 and fence["held_until_exit_check"]
            and 0 < before <= after < hold < exit_check and hold-after >= 20000
            and 1 <= fence["polls"] <= 1000, "incomplete Command observations")
    if wrapper is not None:
        require(wrapper["mmio_writes"] == 0 and wrapper["wrapper_loads"] == 10,
                "unexpected wrapper experiment")
    return dict(command_effect_seen=True, pending_polls=fence["polls"],
                hold_interval_us=hold-after,
                wrapper_loads=wrapper["wrapper_loads"] if wrapper is not None else None,
                wrapper_write_effect_seen=False, posted_drain_proven=False,
                same_bit_recurrence_excluded=False)


def compare(paths):
    require(len(paths) == 2 * len(RELEASES), "supply six ordered reboot/poweroff pairs")
    sessions, boots, rows = set(), set(), []
    reference = None
    for i, release in enumerate(RELEASES):
        manifest = None
        row = dict(release=release)
        for j, kind in enumerate(("reboot", "poweroff")):
            run, session, regs, card, fence, wrapper = sample(paths[2*i+j], i, kind)
            require(session not in sessions and run["prior_boot_id"] not in boots, "duplicate boot")
            sessions.add(session)
            boots.add(run["prior_boot_id"])
            if not j:
                manifest = run["qualification_manifest_sha256"]
            require(manifest and manifest == run["qualification_manifest_sha256"], "different images")
            row[kind] = hex(regs.pop(RP))
            row[kind + "_observations"] = completion(fence, wrapper)
            if reference is None:
                reference = regs, card
            require(reference == (regs, card), "other PCI differences")
        rows.append(row)
    return dict(pairs=rows, endpoint=reference[1], other_inventory_dwords=len(reference[0]),
                ced_after_reboot=sum(int(r["reboot"], 16) >> 16 & 1 for r in rows),
                ced_after_poweroff=sum(int(r["poweroff"], 16) >> 16 & 1 for r in rows),
                efi_pairs=4, fenced_header_pairs=3, efi_header_pairs=2, causation_proven=False)


if __name__ == "__main__":
    print(json.dumps(compare(list(map(Path, sys.argv[1:]))), indent=2))
