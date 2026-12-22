"""Exercise the host-only query against two separately fenced historical boots."""
import argparse
from pathlib import Path
import struct
import subprocess

import pro112_d11clock
import pro112_erom
from pro112_binding import require


def replay(args):
    clock = pro112_d11clock.verify(args.clock)
    pro112_d11clock.check_replay_profile(clock["d11clock"])
    erom, words = pro112_erom.verified_capture(args.erom)
    for receipt in (clock, erom):
        fence = receipt["fence"]
        require(fence["held_until_exit_check"] and not fence["engine_idle_proven"]
                and not fence["attach"] and fence["command_after"] == "0x0402"
                and receipt["dma_isolation"] == "translation_disabled_at_samples",
                "unexpected archive profile")
    print("Archived Pro fences held. VT-d translation off at samples. Engine idle unproven.", flush=True)
    fixtures = Path(__file__).parent / "fixtures"
    command = [args.program.resolve(), "--query-only",
               *(fixtures / f"pro112-ubuntu-{name}.txt" for name in ("pci-pair", "radio", "sta"))]
    rom = struct.pack("<76I", *words)
    if args.cuts:
        for cut in range(1, 60):
            trial = subprocess.run([*command, str(cut)], input=rom, stdout=subprocess.PIPE,
                                   timeout=30, check=True)
            require(trial.stdout.endswith(f"PASS quarantined probe {cut}\n".encode()),
                    "no interruption receipt")
        print("PASS 59 private STA interruptions, no query, detach, DMA grant or retry")
    else:
        subprocess.run(command, input=rom, timeout=30, check=True)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("program", type=Path)
    parser.add_argument("erom", type=Path)
    parser.add_argument("clock", type=Path)
    parser.add_argument("--cuts", action="store_true", help="inject a bad width at each probe")
    replay(parser.parse_args())
