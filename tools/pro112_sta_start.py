"""Check the private Pro STA startup transcript without writing a capture."""
import argparse
from pathlib import Path
import subprocess

from pro112_d11_dma import verified_dma_inputs
from pro112_sta_trace import archive


# SHA-256 over little-endian startup events at each stopping point.
# These bind the local model's replies and requests, not physical timing.
HELD = {
    0: {"d3a5e7a15ccf744ff859d14e3e67f8063e09f35451d65dcff5b67ede232e25f6"},
    1: {"e849c2268808082a88965e65d93c72c17f999e7869a1f6d441d64043416baf97"},
}

# First held producer with the OSL pool relocated. Keep every request
# including changed addresses in the transcript. No DMA at these bases.
RELOCATED = {
    0x41000000: "bd212f975af68e38822244caeb6f30b8f5cf7d1c0dfaebe83de5845ca003ecfa",
    0x81000000: "b2a4ed87ded2aa093ea8e40e0262703b649910a3be64efe0da7c79384142c2b0",
    0xC1000000: "498765b9753b823d09c224b48c4df0e0133917a5dfae6162b225c475865e8554",
    0xFFEF0000: "a5a9d133b5fa71ddb589a1f049f8a98748706ac137d7434c6a37943a0556c0a4",
}

# Five observed full transcripts at each return. Only the 16-bit write
# at request 21230 differs. Never mask that word or accept new digests.
INIT = {
    "12c003b6db1ecda3b8ad45e158edd4658f6fd8cc4a5c7084315ae7ee8ee98882",
    "741ed1b67d9477f0bc182e790ef3d310f4dd5e47fd5bbf872039ab6bc6b42451",
    "76459d3200420d5118d92ed906129bc4eff832cc210dff51158e31c86bfd049b",
    "95619edfcaf71220023ef4f2ea72b82103e3e72eff11b076b18bfd0631bd3b30",
    "e39e110c980378bdb5bfa441eb6464eb22d38d3c3fd9c63b33d34520e31201c2",
}
UP = {
    "25788999405998fbe01b5499f63f023cda4c2537e31e745d4cd3cf1646200829",
    "27e720e8335d4423ecde33d39228e70e11ff711abcf3379fec5c47de8fd222b5",
    "c042049d50c2ffb196cc85e918acbf6ecfc9cb0571549c6cad89f353c1dc5267",
    "d45ed0c1030e5984f5741ec5c10259a3eecf6a58fcbef8b690d14cb919038194",
    "f4205122dd6c64f053bbfbb95e31617cb6d01b4e50e8933d503c258f0a0d5321",
}
# Continuation controls in the order used by test_pro112_sta_start.inc.
RETURNS = (UP, HELD[1], None, INIT, INIT, UP, UP, UP, None) + (UP,) * 9


# Hash the shutdown and detach requests separately from startup. The
# synthetic reader position differs for eight and zero completions.
BATCH = "1cca420099c9a446c98aeb29e4f7aa2e8e44d5b4d1ffccb647e09cff2aee2da3"
EMPTY = "f0bc30882497a7b6b3edf2f0902075fecff05d7182f9ae2d0fabec7ddf864e6a"


# A stop at nine, 256 or one descriptor after a poll of eight, eight
# or zero, respectively. Only the final reader moves during shutdown.
LATE = ("0c403a2926133de4b7b5987cbbe940e10d40a64133b41757fb085d9f3dfe5c78",
        "17f423fe6b33597a5a23c62b9ce6a0090d578fe662e97c458d76f8f258bb2b11",
        "f45552df9e32d5b05e30f5bf9ba756f67c80ece8815cabe40bc882cc11655402")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for arg in ("program", "erom", "clock", "trace"):
        parser.add_argument(arg, type=Path)
    args = parser.parse_args()
    words = verified_dma_inputs(args.erom, args.clock)
    (count, rows), = archive(args.trace, words)
    program = args.program.resolve()

    def run(ready, fault=0, cut=0, expected=None, shutdown=None, placement=""):
        command = [program, placement+"live-watch-sta-vendor"]
        header = f"{ready} {fault} {cut}\n{count} 0\n".encode("ascii")
        trial = subprocess.run(command, input=header + rows, stdout=subprocess.PIPE, timeout=10)
        receipts = {f"{digest}\n".encode("ascii") for digest in expected} if expected else {b""}
        if shutdown:
            receipts = {receipt + f"{shutdown}\n".encode("ascii") for receipt in receipts}
        if trial.returncode or trial.stdout not in receipts:
            raise SystemExit(f"STA startup mismatch, placement={placement} ready={ready} fault={fault} cut={cut}")

    for ready in HELD:
        for fault in range(4):
            run(ready, fault, expected=HELD[ready])
        for cut in range(1, 81):
            run(ready, cut=cut)
    for fault, expected in enumerate(RETURNS, 4):
        run(1, fault, expected=expected)
    for fault, shutdown in enumerate((BATCH, EMPTY) + (None,) * 6, 22):
        run(1, fault, expected=UP, shutdown=shutdown)
    for cut in range(1, 152):
        run(1, 22, cut, expected=UP)
    for fault, digest in enumerate(RELOCATED.values(), 30):
        run(1, fault, expected={digest})
    for fault, shutdown in enumerate(LATE + (None,) * 7, 34):
        run(1, fault, expected=UP, shutdown=shutdown)
    # Reuse the original startup and teardown hashes. Packet placement
    # must not change the driver's register requests or reclamation order.
    for placement in ("lower-", "upper-", "moved-lower-", "moved-upper-"):
        for layout in (placement, "ring-"+placement):
            for fault, shutdown in zip((22, 23, 34, 35, 36), (BATCH, EMPTY, *LATE), strict=True):
                run(1, fault, expected=UP, shutdown=shutdown, placement=layout)
            for fault in range(44, 48):
                run(1, fault, expected=UP, placement=layout)
        for fault in range(48, 53):
            run(1, fault, expected=UP, placement="ring-"+placement)
    for fault, shutdown in zip((22, 34, 35, 36), (BATCH, *LATE), strict=True):
        run(1, fault, expected=UP, shutdown=shutdown, placement="beacon-")
    for cut in (1, 109, 151):
        run(1, 22, cut, expected=UP, placement="beacon-")
    print("PASS passive beacon lists, late exclusion and three interrupted shutdowns")
    print("PASS relocated descriptor page, 20 unchanged shutdowns, 16 refused misdirected writes "
          "and 20 refused stale reads")
    print("PASS original descriptor page, 20 unchanged shutdowns and 16 refused misdirected writes")
    print("PASS three late completion profiles and seven rejected buffer changes")
    print("PASS D11 DMA64 window and four OSL relocations, predicted IOVAs only")
    print("PASS vendor STA supervised RX and detach, 256 mappings reclaimed, "
          "160 startup and 151 teardown interruptions, host memory only")


if __name__ == "__main__":
    main()
