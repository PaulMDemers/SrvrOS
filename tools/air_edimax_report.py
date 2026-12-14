"""Check one collected Air Home exit snapshot against the staged release."""
import argparse
from pathlib import Path
import re


class PartialRun(ValueError):
    """A verified subset of the attended checklist."""


class ReconnectedAtExit(PartialRun):
    """Both connections passed, but the second retired when Home closed."""


class OneCycle(PartialRun):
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

    if warm:
        for name in ("route", "policy", "protect", "contention", "txsw", "beacon", "vht", "buffer", "fce", "ampdu"):
            tag = "wifi-mac-" + name
            group = one(tag)
            if group.get("complete") != "1":
                values = [hex(int(r["before"], 0)) for r in rows(tag + "-value") if "before" in r]
                raise ValueError(f"Resident {tag} stopped with status {group.get('status')}, "
                                 f"submitted={group.get('submitted')}, before={','.join(values)}")
            require(group, status=0, attempted=1, submitted=1, batches_attempted=1, batches_completed=1,
                    ack_mask=1, reads=8 if name in ("route", "beacon", "fce", "ampdu") else 12)
        route = rows("wifi-mac-route-value")
        if [r.get("index") for r in route] != ["0", "1"]:
            raise ValueError("missing resident MAC route readback")
        target = (0x03ff0223, 0x41201)
        before = tuple(int(r.get("before", "-1"), 0) for r in route)
        after = tuple(int(r.get("after", "-1"), 0) for r in route)
        if before not in ((0x03ff0233, 0x41040), target) or after != target:
            raise ValueError("unverified resident MAC route")
        for tag, count in (("wifi-mac-fixed", 4), ("wifi-mac-board", 4), ("wifi-ant-init", 5)):
            require(one(tag), status=0, complete=1, verified=count, writes=count, submitted=8*count, reads=7*count)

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
    if rows("air-edimax-dhcp-abort"):
        abort = one("air-edimax-dhcp-abort")
        require(abort, dma_retired=1)
        require(one("wifi-desktop-reconnect5-final"), complete=0, provider_retired=1, return_safe=1)
        reason = {"3": "timed out", "4": "hit the polling limit", "9": "received a NAK"}.get(abort.get("reason"))
        if not reason or abort.get("generation") not in ("1", "2") or abort.get("retries") not in ("0", "1"):
            raise ValueError("incomplete DHCP failure evidence")
        raise ValueError(f"Connect {abort['generation']} stopped after WPA2. DHCP {reason} "
                         f"with {abort['retries']} request retries. USB transfers and provider retired.")
    checks = rows("air-edimax-data")
    closed = rows("wifi-desktop5-connection")
    count = len(checks)
    if count not in (1, 2) or len(closed) != count:
        raise ValueError(f"found {len(checks)} network checks and {len(closed)} retirements")
    commands = [(r.get("role"), r.get("action"), r.get("result"), r.get("generation"))
                for r in rows("wifi-ui-command")]
    expected = [("settings", action, "0", str(i)) for i in range(1, count+1)
                for action in ("connect", "disconnect")]
    at_exit = count == 2 and commands == expected[:-1]
    if at_exit:
        # A missing command alone is ambiguous. Require the desktop exit to
        # fall between the second data check and its terminal cleanup.
        order = [line.split(":", 1)[0] for line in lines if line.startswith(
            ("air-edimax-data: ", "deskd: exited ", "wifi-desktop5-connection: "))]
        if order != ["air-edimax-data", "wifi-desktop5-connection", "air-edimax-data",
                     "deskd", "wifi-desktop5-connection"]:
            raise ValueError("no evidence of Home exit during the second connection")
        require(one("wifi-desktop5-final"), started=1, connected=1, requested_disconnect=0, return_safe=1)
    elif commands != expected:
        raise ValueError("unexpected or missing Wi-Fi commands")
    keys, stacks, encrypted = rows("wifi-stream5-keys"), rows("wifi-stack5"), rows("wifi-encrypted5")
    if not all(len(records) == count for records in (keys, stacks, encrypted)):
        raise ValueError("incomplete WPA2 or transfer retirement evidence")
    epoch = token = 0
    for i, (check, close) in enumerate(zip(checks, closed), 1):
        if int(check.get("epoch", 0)) <= epoch or int(close.get("token", 0)) <= token:
            raise ValueError("connection identity reused")
        epoch, token = int(check["epoch"]), int(close["token"])
        require(check, version=1, dhcp=1, gateway_ping=1, dns=1)
        require(close, version=1, generation=i, epoch=epoch, disconnected=int(not (at_exit and i == 2)), retired=1)
        require(keys[i-1], auth=1, assoc=1, m1=1, m2=1, m3=1, m4=1, activated=1, erased=1,
                leave=1, unsafe=0, installs=1)
        require(encrypted[i-1], version=2, epoch=epoch, keys_erased=1, retired=1)
        require(stacks[i-1], restored=1, retired=1, empty=1, faults=0, provider_faults=0,
                pending=0, dropped=0, enqueued=token, submitted=token, completed=token)
    full = int(count == 2 and not at_exit)
    require(one("wifi-desktop-reconnect5-final"), version=1, complete=full, connections=count,
            disconnects=count-int(at_exit), provider_retired=1, return_safe=1)
    summaries = [r for r in rows("air-edimax") if "prepared" in r]
    if len(summaries) != 1:
        raise ValueError("missing or duplicate Air network summary")
    require(summaries[0], prepared=1, launched=1, two_cycles=full, return_safe=1)
    display = one("intel-desktop")
    require(display, v=1, step=9, sessions=1, fault=0, active=0, bound=0, released=1)
    require(one("intel-desktop-pace"), fallback=0)
    frames = int(display.get("frames", 0))
    if frames < 1 or int(display.get("retired", 0)) != frames + 1:
        raise ValueError("missing native presentation or handback")
    if at_exit:
        raise ReconnectedAtExit(f"Two WPA2, DHCP, gateway and DNS connections passed. "
                                f"No second Disconnect command was recorded. Home exit retired the "
                                f"connection and restored the display after {frames} frames.")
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
    except PartialRun as partial:
        parser.exit(2, f"Air Edimax partial. {partial}\n")
    except (ValueError, OSError) as error:
        parser.exit(1, f"Air Edimax incomplete ({error})\n")
    print(f"Air Edimax {args.release} passed two DHCP, gateway and DNS cycles, "
          f"provider retirement and native display handback after {frames} frames")
