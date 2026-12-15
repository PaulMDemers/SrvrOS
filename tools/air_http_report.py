"""Verify one archived Air Edimax HTTP, workspace and same-port replug session."""
import argparse
from pathlib import Path
import re


def require(ok, reason):
    if not ok:
        raise ValueError(reason)


def rows(text, name):
    result = []
    for line in text.splitlines():
        if not line.startswith(name + ": "):
            continue
        values = {}
        for field in line.split()[1:]:
            key, _, value = field.partition("=")
            require(key not in values and re.fullmatch(r"[0-9]{1,20}", value),
                    f"Malformed {name} field {key}")
            values[key] = int(value)
        result.append(values)
    return result


def check(name, record, **expected):
    for key, value in expected.items():
        require(record.get(key) == value, f"{name} {key}={record.get(key)}, expected {value}")


def one(text, name, **expected):
    found = rows(text, name)
    require(len(found) == 1, f"Expected one {name} record, got {len(found)}")
    check(name, found[0], **expected)
    return found[0]


def verify_cycle(text, cycle, previous_token, last_end):
    owner = one(text, "air-http-connect", cycle=cycle, generation=cycle).get("owner", 0)
    require(owner, f"Missing adapter owner on connection {cycle}")
    one(text, "air-edimax-data", version=1, epoch=cycle, dhcp=1, gateway_ping=1, dns=1)
    requests = rows(text, "air-http")
    first = 1 if cycle == 1 else 8
    for index, request in enumerate(requests, first):
        check(f"Request {index}", request, cycle=cycle, index=index, status=200,
              written=1, reopened=1, tcp_idle=1)
        start, end = request.get("start_us", -1), request.get("end_us", -1)
        require(last_end <= start < end, f"Invalid request {index} timing")
        last_end = end
    require(len(requests) == (7 if cycle == 1 else 1), f"Connection {cycle} has {len(requests)} requests")
    elapsed = last_end - requests[0]["start_us"]
    if cycle == 1:
        require(elapsed >= 30_000_000, "HTTP workload shorter than 30 seconds")
    one(text, "wifi-stream5-keys", auth=1, assoc=1, m1=1, m2=1, m3=1, m4=1,
        activated=1, erased=1, leave=1, unsafe=0, installs=1)
    one(text, "wifi-encrypted5", version=2, epoch=cycle, keys_erased=1, retired=1)
    connection = one(text, "wifi-desktop5-connection", version=1, generation=cycle,
                     epoch=cycle, disconnected=1, retired=1)
    token = connection.get("token", 0)
    require(token > previous_token, "Transmit token did not advance")
    stack = one(text, "wifi-stack5", restored=1, retired=1, empty=1, dropped=0, faults=0,
                provider_faults=0, pending=0, enqueued=token, submitted=token, completed=token)
    require(stack.get("borrowed", 0) > 0 and stack["borrowed"] == stack.get("released"),
            "Unbalanced USB buffers")
    one(text, "wifi-desktop5-final", started=1, connected=1, requested_disconnect=1, retired=1, return_safe=1)
    one(text, "air-http-disconnect", cycle=cycle, passed=1)
    return owner, token, last_end, elapsed


def verify_replug(text, tail):
    # Use the driver's retirement record. The client can observe CLOSED
    # and print its disconnect receipt on either side of the prompt.
    events = [line for line in text.splitlines() if line == "UNPLUG EDIMAX NOW" or
              line.startswith(("wifi-desktop5-final: ", "wifi-root-reattach: ", "wifi-root-reattach-final: "))]
    require(len(events) == 7 and events[0].startswith("wifi-desktop5-final: ") and
            events[1].startswith("wifi-root-reattach: waiting ") and events[2] == "UNPLUG EDIMAX NOW" and
            events[-1].startswith("wifi-root-reattach-final: "), "Missing or out-of-order USB handoff")
    removed, disabled, attached = rows("\n".join(events[3:6]), "wifi-root-reattach")
    check("Removal", removed, removed=1, port=1)
    old = removed.get("slot", 0)
    new = attached.get("slot", 0)
    require(old and new, "Missing USB slot")
    check("Disable Slot", disabled, disabled=1, port=1, slot=old)
    # A controller may reuse a disabled slot number. The owner must still change.
    check("Enumeration", attached, enumerated=1, port=1, old_slot=old)
    one(text, "wifi-root-reattach-final", version=1, complete=1, phase=3, old_retired=1,
        new_identity=1, firmware_ep=1, network_reconnected=0)
    one(tail, "wifi-desktop-replug5-owner", version=1, acquired=1)
    one(tail, "wifi-desktop-replug5-firmware", version=1, slot=new, ready=1)


def analyze_session(directory, release):
    first, second = directory / "session-a.log", directory / "exit.log"
    require(second.is_file(), "Missing exit.log. Capture ended before final save.")
    tail = second.read_text(errors="replace")
    if not first.is_file():
        for record in rows(tail, "air-http"):
            check(f"Request {record.get('index')}", record, status=200, written=1, reopened=1, tcp_idle=1)
        if "air-edimax: adapter=unavailable" in tail:
            raise ValueError("Edimax unavailable during USB enumeration")
        raise ValueError(f"No replug checkpoint after {len(rows(tail, 'air-http'))} HTTP attempts. Inspect exit.log.")
    prefix = first.read_bytes()
    text = prefix.decode(errors="replace")
    boundary = re.findall(r"^workspace-log: Wi-Fi replug continuation session-a\.log bytes=(\d+)$", tail, re.M)
    require(boundary == [str(len(prefix))], "Missing or mismatched log continuation")
    options = [line.split() for line in text.splitlines() if line.startswith("desktop-home: options=")]
    require(re.fullmatch("[0-9a-f]{16}", release) and len(options) == 1 and
            "srvros.desktop-release=" + release in options[0] and "srvros.usb-network=edimax5-replug" in options[0],
            "Wrong release or profile")
    owner, token, end, duration = verify_cycle(text, 1, 0, 0)
    verify_replug(text, tail)
    replacement, _, _, _ = verify_cycle(tail, 2, token, end)
    require(replacement != owner, "Stale adapter owner after insertion")
    one(tail, "wifi-desktop-replug5-final", version=1, complete=1, replaced=1, connections=2,
        disconnects=2, data_after=1, provider_retired=1, return_safe=1)
    one(tail, "air-http-final", entered=1, prepared=1, radio=1, child=1, safe=1)
    for index in range(1, 9):
        sample = directory / f"edimax-{index}.bin"
        expected = bytes((i * 31 + (i >> 8) + index * 17) & 255 for i in range(4096))
        require(sample.is_file() and sample.read_bytes() == expected, f"Missing or changed {sample.name}")
    return (f"Passed 7 HTTP exchanges in {duration/1e6:.2f}s, same-port replug, fresh WPA2 and DHCP, "
            "1 further HTTP exchange, both disconnects and 8 verified files.")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("session", type=Path)
    parser.add_argument("release")
    args = parser.parse_args()
    try:
        print(analyze_session(args.session, args.release))
    except (OSError, ValueError) as exc:
        raise SystemExit(f"Incomplete. {exc}") from None
