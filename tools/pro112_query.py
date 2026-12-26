"""Exercise the host-only query against separately fenced historical boots."""
import argparse
from pathlib import Path
import struct
import subprocess

import pro112_ccclock
import pro112_d11clock
import pro112_echo
import pro112_erom
import pro112_pmuctl
import pro112_pmustat
from pro112_binding import require


def verified_inputs(erom_session, clock_session):
    clock = pro112_d11clock.verify(clock_session)
    pro112_d11clock.check_replay_profile(clock["d11clock"])
    erom, words = pro112_erom.verified_capture(erom_session)
    for receipt in (clock, erom):
        fence = receipt["fence"]
        require(fence["held_until_exit_check"] and not fence["engine_idle_proven"]
                and not fence["attach"] and fence["command_after"] == "0x0402"
                and receipt["dma_isolation"] == "translation_disabled_at_samples",
                "unexpected archive profile")
    return clock, words


def replay(args):
    clock, words = verified_inputs(args.erom, args.clock)
    print("Archived Pro fences held. VT-d translation off at samples. Engine idle unproven.", flush=True)
    fixtures = Path(__file__).parent / "fixtures"
    command = [args.program.resolve(), "--query-only",
               *(fixtures / f"pro112-ubuntu-{name}.txt" for name in ("pci-pair", "radio", "sta"))]
    rom = struct.pack("<76I", *words)
    if args.compare_chipcontrol or args.compare_echo or args.echo_cuts or args.pmu_views or args.pmuctl:
        # Pin both replies and their fixed-page identity guards.
        require((fixtures / "pro112-ubuntu-chipcontrol.txt").read_bytes() == (
            b"pro112chip v1 pci=0000:02:00.0 device=14e4:43a0 sub=106b:0134 "
            b"chip=15034360 erom=1810a000 bar0=3028 width=4 a=00000000 b=00000000 "
            b"win=18001000 wrap=18101000 writes=0\n"), "unexpected Ubuntu ChipControl receipt")
    if args.pmu_views or args.pmuctl:
        port = int(clock["boundaries"]["00:1c.2"]["before"]["device"], 16)
        value = pro112_pmuctl.replay_value(args.pmuctl, port) if args.pmuctl else None
        status = pro112_pmustat.replay_value(args.pmustat, port, value) if args.pmustat else None
        word = pro112_ccclock.replay_value(args.ccclock, port, value, status) if args.ccclock else None
        pro112_echo.compare_pmu(command, rom, words, value)
        if status is not None:
            pro112_echo.compare_pmu(command, rom, words, value, status, word)
    elif args.compare_echo or args.echo_cuts:
        command[1] = "--echo"
        pro112_echo.compare(command, rom, words, args.echo_cuts)
    elif args.cuts:
        for cut in range(1, 60):
            trial = subprocess.run([*command, str(cut)], input=rom, stdout=subprocess.PIPE,
                                   timeout=30, check=True)
            require(trial.stdout.endswith(f"PASS quarantined probe {cut}\n".encode()),
                    "no interruption receipt")
        print("PASS 59 private STA interruptions, no query, detach, DMA grant or retry")
    else:
        subprocess.run(command, input=rom, timeout=30, check=True)
        if args.compare_chipcontrol:
            subprocess.run([*command, "--chipcontrol-zero"], input=rom, timeout=30, check=True)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("program", type=Path)
    parser.add_argument("erom", type=Path)
    parser.add_argument("clock", type=Path)
    mode = parser.add_mutually_exclusive_group()
    mode.add_argument("--compare-chipcontrol", action="store_true",
                      help="repeat in a fresh process with the Ubuntu runtime ChipControl word")
    mode.add_argument("--cuts", action="store_true", help="inject a bad width at each probe")
    mode.add_argument("--compare-echo", action="store_true", help="compare stored and suppressed RAM echoes")
    mode.add_argument("--echo-cuts", action="store_true", help="also interrupt each isolated DMA probe")
    mode.add_argument("--pmu-views", action="store_true", help="vary synthetic banked and fixed PMU control replies")
    mode.add_argument("--pmuctl", type=Path, help="compare PMU models with the warm fixed-page sample")
    parser.add_argument("--pmustat", type=Path, help="also replay the matching warm PMU status")
    parser.add_argument("--ccclock", type=Path, help="also replay the matching warm ChipCommon clock")
    args = parser.parse_args()
    if args.ccclock and not args.pmustat:
        parser.error("--ccclock requires --pmustat")
    if args.pmustat and not args.pmuctl:
        parser.error("--pmustat requires --pmuctl")
    replay(args)
