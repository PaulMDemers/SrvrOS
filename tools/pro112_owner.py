"""Run the freestanding owner on saved clock, PCI and selector evidence."""
import argparse
import hashlib
from pathlib import Path
import struct
import subprocess

import pro112_chipword
import pro112_ccclock
import pro112_d11clock
import pro112_selector
import pro112_erom
import pro112_fullrom
import pro112_pciepi
import pro112_pmuctl
import pro112_pmustat
import pro112_shadowid
import pro112_inherited as history
from pro112_binding import require


def chipcommon(boot, final):
    expected = pro112_selector.CHIP.replace("loads=2", "loads=12")
    for text in (boot, final):
        rows = [line for line in text.splitlines() if line.startswith("pro112-cc:")]
        require(rows == [expected], "missing, changed or repeated ChipCommon identity")
    fields = dict(field.split("=") for field in rows[0].split()[1:])
    return struct.pack("<II", int(fields["id"], 16), int(fields["erom"], 16))


def return_words(info):
    # Fixed BAR0 +0x3000 samples. STA asks for status before capabilities.
    keys = ("status", "cap", "ext", "pmu")
    require(info["passes"] == 2 and not info["writes"] and not info["attach"] and
            not info["board_reads"] and info["windows"]["70"] == "0x18101000" and
            tuple(info.get(k) for k in keys) == ("0xa4d", "0x58680001", "0x3", "0x10a22b11"),
            "unexpected ChipCommon return evidence")
    return struct.pack("<4I", *(int(info[k], 16) for k in keys))


def srom_control(info):
    # The two-pass fixed slice contains a fifth dword at BAR0 +0x3190.
    # Require serial ROM support and the exact idle control value.
    require(info.get("cap") == "0x58680001" and info.get("srom") == "0x23" and
            info["passes"] == 2 and info["loads"] == 12 and not info["writes"] and
            not info["board_reads"] and not info["attach"], "unexpected serial ROM control evidence")
    return struct.pack("<I", int(info["srom"], 16))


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
    info = clock["ccinfo"]
    return struct.pack("<135I", *words, *aer), words_cc, return_words(info), srom_control(info)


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


def pi_image(folder):
    # A third session, independent of the EROM and clock records. The
    # high nibble alone cannot validate the returned halfword.
    evidence = pro112_pciepi.verify(folder)
    pi, fence = evidence["pciepi"], evidence["fence"]
    require(pi["page"] == "0x18003000" and pi["offset"] == "0x800" and
            pi["word"] == "0x3801" and pi["index"] == 3 and pi["matches_model"] and
            pi["loads"] == 2 and pi["selector_writes"] == 2 and pi["restored"] and
            not pi["mmio_writes"] and not pi["attach"] and
            fence["held_until_exit_check"] and not fence["attach"], "unexpected Gen2 shadow evidence")
    return struct.pack("<H", int(pi["word"], 16))


def chipcontrol_image(folder, pci):
    # The clock and fixed-page samples are separate boots. Pair them by
    # the saved RP03 Device Control/Status dword, never by directory name.
    evidence = pro112_chipword.verify(folder)
    port = int(evidence["boundaries"]["00:1c.2"]["before"]["device"], 16)
    sample, fence = evidence["chipword"], evidence["fence"]
    require(port == struct.unpack_from("<I", pci, 0x48)[0] and
            sample["bar0"] == "0x3028" and sample["width"] == 4 and
            sample["passes"] == 2 and sample["loads"] == 10 and
            not sample["mmio_writes"] and not sample["selector_writes"] and not sample["attach"] and
            fence["held_until_exit_check"] and not fence["attach"] and
            sample["value"] == "0x00000000" and evidence["comparison"]["ubuntu_runtime"]["match"],
            "unexpected ChipControl evidence or mismatched RP03 profile")
    return struct.pack("<I", int(sample["value"], 16))


def shadow_board_image(identity_folder, fullrom_folder):
    # The identity run logged the IDs and revision and required the R11
    # signature on both passes. The full run validated and wiped the image.
    identity = pro112_shadowid.verify(identity_folder)
    validation = pro112_fullrom.verify(fullrom_folder)
    sample, board = identity["shadowid"], validation["fullrom"]
    for evidence, report in ((identity, sample), (validation, board)):
        require(evidence["fence"]["held_until_exit_check"] and not evidence["fence"]["attach"] and
                report["passes"] == 2 and not report["attach"] and not report["mmio_writes"] and
                report["shadow_subsystem"] == "106b:0112" and report["revision"] == "0x2420",
                "unexpected R11 identity or capture state")
    require(sample["format"] == 11 and sample["signature"] == "0x0634" and
            sample["pci_subsystem"] == "106b:0134" and not sample["matches_pci"] and
            sample["ids_populated"] and sample["shadow_loads"] == 10 and sample["controller_guards"] == 4,
            "unexpected shadow identity evidence")
    require(board["words_per_pass"] == 234 and board["crc_verified"] and
            board["identical"] and board["wiped"], "incomplete R11 validation")
    vendor, product = sample["shadow_subsystem"].split(":")
    return struct.pack("<HHHH", int(product, 16), int(vendor, 16),
                       int(sample["signature"], 16), int(sample["revision"], 16))


def shadow_identity_image(identity_folder, fullrom_folder):
    return shadow_board_image(identity_folder, fullrom_folder)[:4]


def shadow_product_image(identity_folder, fullrom_folder):
    return shadow_identity_image(identity_folder, fullrom_folder)[:2]


SHADOW_BATCH = "--synthetic-words25-63"
R11_BEFORE_MAC = "--r11-before-mac"
R11_STATIONS = ("--r11-synthetic-mac", "--r11-empty-mac")
R11_FOOTERS = ("--r11-synthetic-footer", "--r11-empty-footer")
CHIP_WRITES = ("--chipwrite-synthetic", "--chipwrite-empty")
FULL_BATCHES = R11_STATIONS + R11_FOOTERS + CHIP_WRITES
AFTER_ECHO = ("--after-echo-synthetic", "--after-echo-empty")


def after_echo_image(measured, identity):
    # Read 25 comes from the saved endpoint, never from the R11 product.
    require(len(measured) == 135*4 + 8 + 76*4 + 4*4 + 2 + 4 + 4 and
            struct.unpack_from("<I", measured, 256 + 0x2c)[0] == 0x0134106b,
            "unexpected Pro PCI subsystem")
    require(identity == bytes.fromhex("12016b1034062024"), "unexpected R11 board fields")
    return measured + identity


def run_case(binary, mode, data, *, cuts):
    # Each full batch exercises over 9,000 isolated faults.
    # Only the fault harness needs more time than a single replay.
    seconds = 30
    if binary == cuts and mode.startswith("--synthetic-word"):
        seconds = 180 if mode == SHADOW_BATCH else 60
    elif binary == cuts and mode == R11_BEFORE_MAC:
        seconds = 210
    elif binary == cuts and mode in FULL_BATCHES:
        seconds = 300
    subprocess.run([binary.resolve(), mode], input=data, timeout=seconds, check=True)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("executable", type=Path)
    parser.add_argument("folder", type=Path)
    parser.add_argument("--erom", type=Path, help="separate verified EROM session")
    parser.add_argument("--pciepi", type=Path, help="separate verified PCIe Gen2 shadow session")
    parser.add_argument("--chipword", type=Path, help="matching pre-attachment ChipControl session")
    parser.add_argument("--shadow-product", type=Path, nargs=2, metavar=("SHADOWID", "FULLROM"),
                        help="replay both R11 fixtures through the ChipControl write refusal")
    parser.add_argument("--cuts", type=Path, help="private read-interruption test executable")
    parser.add_argument("--after-echo", action="store_true", help="dedicated protected BAR continuation test")
    parser.add_argument("--pmuctl", type=Path, help="also replay the measured warm PMU control reply")
    parser.add_argument("--pmustat", type=Path, help="also test the matching PMU status and both clock paths")
    parser.add_argument("--ccclock", type=Path, help="also replay the matching warm ChipCommon clock")
    args = parser.parse_args()
    if args.ccclock and not args.pmustat:
        parser.error("--ccclock requires --pmustat")
    if args.pmustat and not args.pmuctl:
        parser.error("--pmustat requires --pmuctl")
    if args.pmuctl and not args.after_echo:
        parser.error("--pmuctl requires --after-echo")
    if args.after_echo and (args.cuts or not args.shadow_product):
        parser.error("--after-echo requires --shadow-product and a separate executable without --cuts")
    if (args.cuts or args.pciepi) and not args.erom:
        parser.error("--cuts and --pciepi require --erom")
    if args.chipword and not args.pciepi:
        parser.error("--chipword requires --pciepi")
    if args.shadow_product and not args.chipword:
        parser.error("--shadow-product requires --chipword")
    pci, cc, replies, control = profile(args.folder)
    cases = [(args.executable, "--archive", pci), (args.executable, "--chipcommon-archive", pci + cc)]
    if args.erom:
        data = pci + cc + erom_image(args.erom)
        cases.append((args.executable, "--erom-archive", data))
        cases.append((args.executable, "--return-archive", data + replies))
        if args.cuts:
            cases.append((args.cuts, "--erom-archive", data))
            cases.append((args.cuts, "--return-archive", data + replies))
        if args.pciepi:
            shadow = data + replies + pi_image(args.pciepi)
            cases.append((args.executable, "--pciepi-archive", shadow))
            cases.append((args.executable, "--srom-archive", shadow + control))
            # No ChipControl reply is supplied for this stop.
            cases.append((args.executable, "--chipcontrol-stop", shadow + control))
            if args.cuts:
                cases.append((args.cuts, "--pciepi-archive", shadow))
                cases.append((args.cuts, "--srom-archive", shadow + control))
                cases.append((args.cuts, "--chipcontrol-stop", shadow + control))
            if args.chipword:
                measured = shadow + control + chipcontrol_image(args.chipword, pci)
                identity = shadow_board_image(*args.shadow_product) if args.shadow_product else None
                if args.after_echo:
                    image = after_echo_image(measured, identity)
                    batches = [(AFTER_ECHO, image)]
                    if args.pmuctl:
                        port = struct.unpack_from("<I", pci, 0x48)[0]
                        value = pro112_pmuctl.replay_value(args.pmuctl, port)
                        warm = image + struct.pack("<I", value)
                        batches.append((("--pmu-synthetic", "--pmu-empty"), warm))
                        if args.pmustat:
                            status = pro112_pmustat.replay_value(args.pmustat, port, value)
                            pair = warm + struct.pack("<I", status)
                            batches.append((("--status-synthetic", "--status-empty"), pair))
                            if args.ccclock:
                                word = pro112_ccclock.replay_value(args.ccclock, port, value, status)
                                batches.append((("--clock-synthetic", "--clock-empty"), pair + struct.pack("<I", word)))
                    for modes, data in batches:
                        for mode in modes:
                            run_case(args.executable, mode, data, cuts=None)
                    raise SystemExit(0)
                for binary in (args.executable, args.cuts):
                    if binary:
                        for mode in ("--chipcontrol-archive", "--d11-pair", "--synthetic-shadow",
                                     "--synthetic-shadow-pair"):
                            cases.append((binary, mode, measured))
                        if identity is not None:
                            cases.append((binary, "--shadow-product", measured + identity[:2]))
                            with_ids = measured + identity[:4]
                            cases.append((binary, "--shadow-vendor", with_ids))
                            for word in range(4, 25):
                                cases.append((binary, f"--synthetic-word{word}", with_ids))
                            cases.append((binary, SHADOW_BATCH, with_ids))
                            cases.append((binary, R11_BEFORE_MAC, measured + identity))
                            # Both fixed station variants take exactly the same evidence.
                            for mode in FULL_BATCHES:
                                cases.append((binary, mode, measured + identity))
    for binary, mode, data in cases:
        run_case(binary, mode, data, cuts=args.cuts)
