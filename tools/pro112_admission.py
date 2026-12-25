"""Cross-check the hosted C profile against independent archived experiments.

Supply the public test executable, EROM and full-ROM session directories,
then six ordered reboot/poweroff run pairs as for pro112_inherited.py.
No raw serial ROM is stored. This composite is never a live admission.
"""
from pathlib import Path
import struct
import subprocess
import sys

import pro112_erom
import pro112_fullrom
import pro112_inherited as history
from pro112_binding import require


def check(binary, erom_session, r11_session, paths):
    layout = pro112_erom.verify(erom_session)["erom"]
    board = pro112_fullrom.verify(r11_session)["fullrom"]
    history.compare(paths)
    cores = layout["cores"]
    index = [c["core"] for c in layout["components"]].index("0x83c")
    windows = board["ccinfo"]["windows"]
    for n, path in enumerate(paths):
        kind = ("reboot", "poweroff")[n % 2]
        run, _, regs, card, fence, _ = history.sample(path, n // 2, kind)
        require(run["model"] == "MacBookPro11,2", "wrong model")
        # The topology, platform guard and BAR extents are fixture assumptions.
        # Fixed ID/pointer and selectors come from the separate R11 trial.
        port = [regs[history.PORT, off] for off in (0, 8, 0x18, 0x20, 4, 0x40, 0x48, 0x50)]
        aer = [int(card[k], 16) for k in ("header", "ue", "mask", "severity", "ce", "ce_mask", "control")]
        inventory = [1, 0, 0xe2, 0x200, 1, 1, *port, 32768, 2097152, 0x15034360, 0x1810a000,
                     cores["0x812"]["revision"], cores["0x83c"]["revision"], index, *aer]
        cfg = dict((off, v) for (dev, off), v in regs.items() if dev == history.CARD and off < 256)
        require(cfg[4] == 0x08100006 and fence["held_until_exit_check"], "unexpected fence")
        cfg[4] = (cfg[4] & 0xffff0000) | int(fence["command_after"], 16)
        cfg.update({int(k, 16): int(v, 16) for k, v in windows.items()})
        require(len(cfg) == 23, "incomplete endpoint")
        data = struct.pack("=28I64I", *inventory, *(cfg.get(i, 0xffffffff) for i in range(0, 256, 4)))
        subprocess.run([binary.resolve(), "--inventory"], input=data, check=True)
    print(f"PASS {len(paths)} archived PCI profiles with separate EROM and R11 receipts. No attach.")


if __name__ == "__main__":
    check(*map(Path, sys.argv[1:4]), list(map(Path, sys.argv[4:])))
