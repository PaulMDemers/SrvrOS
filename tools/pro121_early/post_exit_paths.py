"""Replay the private Pro trial and inspect a matching, unexecuted link map."""
import argparse
import hashlib
import json
from pathlib import Path
import re
import struct
import sys

sys.path.insert(0, str(Path(__file__).resolve().parent))
from loader_boundary import KERNEL, SESSION, require, verify

DMAR = "b05f7b3e0523b5af8738fb26a9886d1f456f17a362cb6ca0d17d4c371307af6d"
DRIVER = "c07ec4636f250dca0b20914485f029b07fa12fb042af2fdc5b3be59afa92d2c0"


def checked(path, expected):
    data = path.read_bytes()
    require(hashlib.sha256(data).hexdigest() == expected, f"Different input: {path.name}")
    return data


def controller(run, dmar, driver):
    # Only decode these exact captured files. No general-purpose ACPI or PE parser.
    table = checked(dmar, DMAR)
    require(table[:4] == b"DMAR" and sum(table) % 256 == 0 and
            struct.unpack_from("<I", table, 4)[0] == len(table) == 136, "Bad DMAR")
    require(struct.unpack_from("<HHBBHQ", table, 48) == (0, 24, 0, 0, 0, 0xfed90000)
            and table[64:72] == bytes([1, 8, 0, 0, 0, 0, 2, 0])
            and struct.unpack_from("<HHBBHQ", table, 72) == (0, 32, 1, 0, 0, 0xfed91000),
            "Expected graphics DRHD and segment-zero include-all unit")
    data = checked(driver, DRIVER)
    pe, = struct.unpack_from("<I", data, 60)
    require(data[:2] == b"MZ" and data[pe:pe+6] == b"PE\0\0\x64\x86"
            and struct.unpack_from("<H", data, pe+24)[0] == 0x20b
            and struct.unpack_from("<H", data, pe+24+68)[0] == 11, "Expected EFI boot driver")
    survey = json.loads((run / "result.json").read_text())["routes"]
    identity = survey["storage_driver"]
    require(identity["file"] == "95af7e4d-c45d-47ff-aeb2-d9bc13466b3f"
            and identity["version"] == 0xfffffff0 and identity["grants"] == 0, "Driver drift")
    require(all(survey["inventory"][phase]["04:00.0"]["vendor_device"] == "144d:a801"
                for phase in ("efi", "kernel")), "SSD drift")
    log = (run / "evidence" / SESSION / "boot.log").read_text()
    require(re.findall(r"^pro121-efi-boot: .* cpu=(\d+) smi=(\d+)$", log, re.M) == [("0", "12")],
            "Unexpected CPU or SMI sample")
    require(re.findall(r"^bcm43602-dma: sample=(\d+) gsts=(\w+) translation=0 root_present=1$",
                       log, re.M) == [(str(i), "0x0000000041000000") for i in (0, 1)],
            "Unexpected shared unit samples")
    return dict(shared="0xfed91000", post_exit_gsts="0x41000000", boot_cpu=0, smi_sample=12,
                driver_subsystem="EFI boot service driver", live_image_hash_verified=False)


def check_link(link):
    # Input is an independent reproduction with --gc-sections. Map and
    # discard report are build evidence, not authentication of live code.
    checked(link / "trial.elf", KERNEL)
    key = "build/kernel/src/drivers/ahci.c.o:"
    discarded = (link / "sections").read_text().splitlines()
    removed = {s.split(key)[1] for s in discarded if s.startswith("removing unused section " + key)}
    kept = [s.split(key)[1] for s in (link / "wake.map").read_text().splitlines() if key in s]
    require(kept and all(s.startswith("(.debug_") for s in kept), "Unexpected AHCI section retained")
    code = {s for s in removed if s.startswith("(.text")}
    require(len(code) == 60 and all(f"(.text.{name})" in code for name in
            ("ahci_init", "issue_command", "issue_command_locked", "ahci_read", "ahci_write")),
            "Unexpected standalone AHCI code")
    return dict(removed_ahci_sections=len(code), retained_ahci_code=False)


if __name__ == "__main__":
    cli = argparse.ArgumentParser(description=__doc__)
    for arg in ("run", "dmar", "driver", "link"):
        cli.add_argument(arg, type=Path)
    args = cli.parse_args()
    print(json.dumps(dict(record=verify(args.run), platform=controller(args.run, args.dmar, args.driver),
                          linked=check_link(args.link), external_issuers_excluded=False,
                          translation_continuity_proven=False, grants=0), indent=2))
