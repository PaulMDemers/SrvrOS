"""Check the private Pro STA startup transcript without writing a capture."""
import argparse
from pathlib import Path
import subprocess

from pro112_query import verified_inputs
from pro112_sta_trace import archive


# SHA-256 over little-endian startup events through the held producer.
# These bind the local model's replies and requests, not physical timing.
EXPECTED = {
    0: b"d3a5e7a15ccf744ff859d14e3e67f8063e09f35451d65dcff5b67ede232e25f6\n",
    1: b"e849c2268808082a88965e65d93c72c17f999e7869a1f6d441d64043416baf97\n",
}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for arg in ("program", "erom", "clock", "trace"):
        parser.add_argument(arg, type=Path)
    args = parser.parse_args()
    _, words = verified_inputs(args.erom, args.clock)
    (count, rows), = archive(args.trace, words)
    command = [args.program.resolve(), "live-watch-sta-vendor"]

    def run(ready, fault=0, cut=0):
        header = f"{ready} {fault} {cut}\n{count} 0\n".encode("ascii")
        trial = subprocess.run(command, input=header + rows, stdout=subprocess.PIPE, timeout=10)
        if trial.returncode or trial.stdout != (b"" if cut else EXPECTED[ready]):
            raise SystemExit(f"STA startup mismatch, ready={ready} fault={fault} cut={cut}")

    for ready in EXPECTED:
        for fault in range(4):
            run(ready, fault)
        for cut in range(1, 81):
            run(ready, cut=cut)
    print("PASS vendor STA through held producer, two clock models, 256 RX mappings, "
          "six controls and 160 PCI/queue interruptions, no publication")


if __name__ == "__main__":
    main()
