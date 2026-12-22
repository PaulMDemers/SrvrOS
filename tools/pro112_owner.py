"""Run the freestanding owner on saved clock, PCI and selector evidence."""
from pathlib import Path
import struct
import subprocess
import sys

import pro112_d11clock
import pro112_selector
import pro112_inherited as history
from pro112_binding import require


def chipcommon(boot, final):
    expected = pro112_selector.CHIP.replace("loads=2", "loads=12")
    for text in (boot, final):
        rows = [line for line in text.splitlines() if line.startswith("pro112-cc:")]
        require(rows == [expected], "missing, changed or repeated ChipCommon identity")
    fields = dict(field.split("=") for field in rows[0].split()[1:])
    return struct.pack("<II", int(fields["id"], 16), int(fields["erom"], 16))


def profile(folder):
    evidence = pro112_d11clock.verify(folder)
    clock = evidence["d11clock"]
    pro112_d11clock.check_replay_profile(clock)
    final = (folder / "exit.log").read_text()
    words_cc = chipcommon((folder / "boot.log").read_text(), final)
    fields = history.inventory(final)
    port, card = history.PORT, history.CARD
    rp = {off: value for (dev, off), value in fields.items() if dev == port}
    ep = {off: value for (dev, off), value in fields.items() if dev == card and off < 256}
    before = evidence["boundaries"][card]["before"]
    aer = [int(before[k], 16) for k in ("header", "ue", "mask", "severity", "ce", "ce_mask", "control")]
    fence = evidence["fence"]
    require(fence["held_until_exit_check"] and ep[4] == 0x08100006 and
            not fence["attach"] and not fence["engine_idle_proven"], "unexpected fence")
    ep[4] = (ep[4] & 0xffff0000) | int(fence["command_after"], 16)
    ep.update({int(k, 16): int(v, 16) for k, v in clock["ccinfo"]["windows"].items()})
    # These offsets were captured separately. Never fill a missing clock
    # trial field with a default from the C admission predicate.
    pair = (Path(__file__).parent / "fixtures/pro112-ubuntu-pci-pair.txt").read_text()
    require(pair == "43a014e4\n0134106b\n00000000\n00000400\n00000400\n00000000\n43a014e4\n" * 2,
            "unexpected Ubuntu PCI capture")
    require(len(ep) == 23 and 0x88 not in ep and 0xd4 not in ep, "unexpected endpoint fields")
    ep[0x88], ep[0xd4] = (int(s, 16) for s in pair.splitlines()[2:4])
    words = [bank.get(off, 0xffffffff) for bank in (rp, ep) for off in range(0, 256, 4)]
    return struct.pack("<135I", *words, *aer), words_cc


if __name__ == "__main__":
    executable, folder = map(Path, sys.argv[1:])
    pci, cc = profile(folder)
    for mode, data in (("--archive", pci), ("--chipcommon-archive", pci + cc)):
        subprocess.run([executable.resolve(), mode], input=data, timeout=30, check=True)
