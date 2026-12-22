"""Run the freestanding owner on saved clock, PCI and selector evidence."""
import argparse
import hashlib
from pathlib import Path
import struct
import subprocess

import pro112_d11clock
import pro112_selector
import pro112_erom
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


def erom_image(folder):
    # The ROM was captured on a different boot. Check both recorded
    # passes, component layout, fence and selector restoration.
    evidence, words = pro112_erom.verified_capture(folder)
    windows = evidence["winswitch"]
    require(len(words) == 76 and evidence["erom"]["passes"] == 2 and
            windows["saved"] == windows["restored"] == "0x18001000" and
            evidence["fence"]["held_until_exit_check"] and not evidence["fence"]["attach"],
            "unexpected EROM evidence")
    image = struct.pack("<76I", *words)
    require(hashlib.sha256(image).hexdigest() ==
            "cd32ab0d551609fce9e9afe0f92cee7e9067c9643e2d4e54adc7d99ec82434c2",
            "EROM contents changed")
    return image


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("executable", type=Path)
    parser.add_argument("folder", type=Path)
    parser.add_argument("--erom", type=Path, help="separate verified EROM session")
    parser.add_argument("--cuts", type=Path, help="private read-interruption test executable")
    args = parser.parse_args()
    if args.cuts and not args.erom:
        parser.error("--cuts requires --erom")
    pci, cc = profile(args.folder)
    cases = [(args.executable, "--archive", pci), (args.executable, "--chipcommon-archive", pci + cc)]
    if args.erom:
        data = pci + cc + erom_image(args.erom)
        cases.append((args.executable, "--erom-archive", data))
        if args.cuts:
            cases.append((args.cuts, "--erom-archive", data))
    for binary, mode, data in cases:
        subprocess.run([binary.resolve(), mode], input=data, timeout=30, check=True)
