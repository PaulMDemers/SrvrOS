"""Check one collected Air Home exit snapshot against the staged release."""
import argparse
from pathlib import Path
import re


class OneCycle(ValueError):
    """First connection passed, but there is no second connection to verify."""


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

    warm = False  # The first Air release recorded only the cold upload counters.
    if rows("air-edimax-start"):
        startup = one("air-edimax-start")
        if startup.get("mode") not in ("cold", "resident"):
            raise ValueError("Edimax startup refused")
        warm = startup["mode"] == "resident"
        require(startup, step=8 if warm else 1)
        if int(startup.get("mcu", "-1"), 0) != int(warm):
            raise ValueError("unexpected MCU state")
    require(one("wifi-firmware-progress"), prepared=int(not warm), reset=int(not warm), upload=int(not warm))
    require(one("wifi-firmware"), result=0, chunks=0 if warm else 6, mac_disabled=1, quarantined=0)

    clock = one("wifi-clock")
    before = int(clock.get("pbf_before", "-1"), 0)
    if clock.get("complete") != "1":
        raise ValueError(f"Packet-buffer clock check stopped with status {clock.get('status')} "
                         f"at {before:#x}, before network selection")
    retained = warm and before == 0x80c00
    written = int(not retained)
    require(clock, status=0, reads=6, write_attempted=written, submitted=written, written=written)
    if (before != (0x80c00 if retained else 0x80000) or int(clock.get("pbf_after", "-1"), 0) != 0x80c00 or
            any(int(clock.get(f"mac_{when}", "-1"), 0) or int(clock.get(f"status_{when}", "-1"), 0) & 3
                for when in ("before", "after"))):
        raise ValueError("unverified packet-buffer clocks or active MAC")

    if rows("air-edimax-rejected"):
        rejected = one("air-edimax-rejected")
        require(rejected, dma_retired=1)
        require(one("air-edimax-abort"), parent=1, return_safe=1)
        stages = (("auth", "authentication"), ("assoc", "association"), ("m1", "WPA2 message 1"),
                  ("m2", "WPA2 message 2"), ("m3", "WPA2 message 3"))
        if any(rejected.get(key) not in ("0", "1") for key, _ in stages):
            raise ValueError("incomplete handshake evidence")
        stage = next((name for key, name in stages if rejected[key] == "0"), "key installation")
        raise ValueError(f"Connect {rejected.get('generation', '?')} stopped at {stage}. "
                         "USB transfers retired. Inspect wifi-handshake5-response for details.")
    checks = rows("air-edimax-data")
    closed = rows("wifi-desktop5-connection")
    count = len(checks)
    if count not in (1, 2) or len(closed) != count:
        raise ValueError(f"found {len(checks)} network checks and {len(closed)} retirements")
    commands = rows("wifi-ui-command")
    if [(r.get("role"), r.get("action"), r.get("result"), r.get("generation")) for r in commands] != [
            ("settings", action, "0", str(i)) for i in range(1, count+1) for action in ("connect", "disconnect")]:
        raise ValueError("unexpected or missing Wi-Fi commands")
    epoch = token = 0
    for i, (check, close) in enumerate(zip(checks, closed), 1):
        if int(check.get("epoch", 0)) <= epoch or int(close.get("token", 0)) <= token:
            raise ValueError("connection identity reused")
        epoch, token = int(check["epoch"]), int(close["token"])
        require(check, version=1, dhcp=1, gateway_ping=1, dns=1)
        require(close, version=1, generation=i, epoch=epoch, disconnected=1, retired=1)
    require(one("wifi-desktop-reconnect5-final"), version=1, complete=int(count==2), connections=count,
            disconnects=count, provider_retired=1, return_safe=1)
    summaries = [r for r in rows("air-edimax") if "prepared" in r]
    if len(summaries) != 1:
        raise ValueError("missing or duplicate Air network summary")
    require(summaries[0], prepared=1, launched=1, two_cycles=int(count==2), return_safe=1)
    display = one("intel-desktop")
    require(display, v=1, step=9, sessions=1, fault=0, active=0, bound=0, released=1)
    require(one("intel-desktop-pace"), fallback=0)
    frames = int(display.get("frames", 0))
    if frames < 1 or int(display.get("retired", 0)) != frames + 1:
        raise ValueError("missing native presentation or handback")
    if count == 1:
        raise OneCycle(f"One DHCP, gateway and DNS cycle passed with clean disconnect "
                       f"and display handback after {frames} frames. No second Connect request.")
    return frames


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("log", type=Path)
    parser.add_argument("--release", required=True)
    args = parser.parse_args()
    try:
        frames = analyze(args.log.read_text(errors="replace"), args.release)
    except OneCycle as partial:
        parser.exit(2, f"Air Edimax partial. {partial}\n")
    except (ValueError, OSError) as error:
        parser.exit(1, f"Air Edimax incomplete ({error})\n")
    print(f"Air Edimax {args.release} passed two DHCP, gateway and DNS cycles, "
          f"provider retirement and native display handback after {frames} frames")
