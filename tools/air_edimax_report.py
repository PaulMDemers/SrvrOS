"""Check one collected Air Home exit snapshot against the staged release."""
import argparse
from pathlib import Path
import re


def analyze(text, release):
    if not re.fullmatch("[0-9a-f]{16}", release):
        raise ValueError("invalid release")
    # A reopened desktop may retain the entire earlier run in its snapshot.
    _, start, session = text.rpartition("desktop-home: starting deskd;")
    if not start or "desktop-home: returned complete=yes" not in session:
        raise ValueError("incomplete Home session")
    lines = session.splitlines()
    options = [line.split() for line in lines if line.startswith("desktop-home: options=")]
    if (len(options) != 1 or "srvros.desktop-release=" + release not in options[0] or
            "srvros.usb-network=edimax5" not in options[0]):
        raise ValueError("wrong release or network profile")

    def rows(tag):
        return [dict(re.findall(r"(\w+)=(\w+)", line)) for line in lines if line.startswith(tag + ": ")]

    def require(row, **expected):
        for field, value in expected.items():
            if row.get(field) != str(value):
                raise ValueError(f"expected {field}={value}, got {row.get(field, 'missing')}")

    def one(tag):
        records = rows(tag)
        if len(records) != 1:
            raise ValueError(f"expected one {tag} record, got {len(records)}")
        return records[0]

    checks = rows("air-edimax-data")
    closed = rows("wifi-desktop5-connection")
    if len(checks) != 2 or len(closed) != 2:
        raise ValueError(f"found {len(checks)} network checks and {len(closed)} retirements")
    epoch = token = 0
    for i, (check, close) in enumerate(zip(checks, closed), 1):
        if int(check.get("epoch", 0)) <= epoch or int(close.get("token", 0)) <= token:
            raise ValueError("connection identity reused")
        epoch, token = int(check["epoch"]), int(close["token"])
        require(check, version=1, dhcp=1, gateway_ping=1, dns=1)
        require(close, version=1, generation=i, epoch=epoch, disconnected=1, retired=1)
    require(one("wifi-desktop-reconnect5-final"), version=1, complete=1, connections=2,
            disconnects=2, provider_retired=1, return_safe=1)
    summaries = [r for r in rows("air-edimax") if "prepared" in r]
    if len(summaries) != 1:
        raise ValueError("missing or duplicate Air network summary")
    require(summaries[0], prepared=1, launched=1, two_cycles=1, return_safe=1)
    display = one("intel-desktop")
    require(display, v=1, step=9, sessions=1, fault=0, active=0, bound=0, released=1)
    require(one("intel-desktop-pace"), fallback=0)
    frames = int(display.get("frames", 0))
    if frames < 1 or int(display.get("retired", 0)) != frames + 1:
        raise ValueError("missing native presentation or handback")
    return frames


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("log", type=Path)
    parser.add_argument("--release", required=True)
    args = parser.parse_args()
    try:
        frames = analyze(args.log.read_text(errors="replace"), args.release)
    except (ValueError, OSError) as error:
        parser.exit(1, f"Air Edimax incomplete ({error})\n")
    print(f"Air Edimax {args.release} passed two DHCP, gateway and DNS cycles, "
          f"provider retirement and native display handback after {frames} frames")
