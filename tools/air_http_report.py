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


def verify_cycle(text, cycle, previous_token, last_end, *, counter_base=0):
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
    token = verify_shutdown(text, cycle, previous_token, counter_base)
    one(text, "air-http-disconnect", cycle=cycle, passed=1)
    return owner, token, last_end, elapsed


def verify_shutdown(text, cycle, previous_token, counter_base, *, final=True):
    one(text, "wifi-stream5-keys", auth=1, assoc=1, m1=1, m2=1, m3=1, m4=1,
        activated=1, erased=1, leave=1, unsafe=0, installs=1)
    one(text, "wifi-encrypted5", version=2, epoch=cycle, keys_erased=1, retired=1)
    connection = one(text, "wifi-desktop5-connection", version=1, generation=cycle,
                     epoch=cycle, disconnected=1, retired=1)
    token = connection.get("token", 0)
    require(token > previous_token, "Transmit token did not advance")
    submitted = token - counter_base
    stack = one(text, "wifi-stack5", restored=1, retired=1, empty=1, dropped=0, faults=0,
                provider_faults=0, pending=0, enqueued=submitted, submitted=submitted, completed=submitted)
    require(stack.get("borrowed", 0) > 0 and stack["borrowed"] == stack.get("released"),
            "Unbalanced USB buffers")
    if final:
        one(text, "wifi-desktop5-final", started=1, connected=1, requested_disconnect=1, retired=1, return_safe=1)
    else:
        require(not rows(text, "wifi-desktop5-final"), "Unexpected driver shutdown before reconnect")
    return token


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


def home_before_unplug(text, tail):
    """Accept one optional, fully retired manual cycle before removal."""
    def commands(segment):
        return [line for line in segment.splitlines() if line.startswith("wifi-ui-command:")]

    connect = "wifi-ui-command: role=settings action=connect result=0 generation="
    disconnect = "wifi-ui-command: role=settings action=disconnect result=0 generation="
    before = commands(text)
    previous = 0
    if before == [connect+"1", disconnect+"1", connect+"2"]:
        initial, _, text = text.partition(connect+"2"+"\n")
        one(initial, "air-edimax-data", version=1, epoch=1, dhcp=1, gateway_ping=1, dns=1)
        previous = verify_shutdown(initial, 1, 0, 0, final=False)
        lost = 2
    else:
        require(before == [connect+"1"], "Unexpected Settings sequence before unplug")
        lost = 1
    require(commands(tail) == [disconnect+str(lost+1)], "Expected only a final Settings Disconnect after unplug")
    return text, lost, previous


def verify_surprise(text, tail, *, home=False):
    original = text
    lost, previous = 1, 0
    if home:
        text, lost, previous = home_before_unplug(text, tail)
    one(text, "air-edimax-data", version=1, epoch=lost, dhcp=1, gateway_ping=1, dns=1)
    require(not rows(text, "air-http-disconnect") and not rows(text, "wifi-desktop5-connection"),
            "Interrupted connection disconnected normally")
    if not home:
        live = one(text, "air-loss-traffic")
        require(10 <= live.get("invited", 0) < live.get("sent", 0) and
                10 <= live.get("replies", 0) <= live["sent"], "No live traffic through the removal prompt")
    loss = one(text, "wifi-desktop-active-remove5-loss", version=1, worker_stopped=1)
    old = loss.get("slot", 0)
    require(old, "Missing original USB slot")
    one(text, "wifi-stream5-keys", auth=1, assoc=1, m1=1, m2=1, m3=1, m4=1, activated=1, erased=1, leave=0)
    detached = one(text, "air-loss-detach", port=1, slot=old, disabled=1, erased=1, detached=1)
    token = detached.get("token", 0)
    owner = detached.get("owner", 0)
    require(owner and token > previous, "Missing original owner or transmit receipts")
    if not home:
        one(text, "air-http-connect", cycle=1, generation=1, owner=owner)
        require(token >= live["replies"], "Missing transmit receipts before removal")
    one(text, "wifi-desktop5-final", started=1, connected=1, requested_disconnect=0, retired=1, return_safe=1)
    slot = one(text, "wifi-root-reattach", enumerated=1, port=1, old_slot=old).get("slot", 0)
    require(slot, "Missing replacement USB slot")
    events = ["UNPLUG EDIMAX NOW", "air-loss-traffic:", "wifi-desktop-active-remove5-loss:",
              "air-loss-detach:", "wifi-desktop5-final:", "wifi-root-reattach: enumerated="]
    observed = [event for line in text.splitlines() for event in events if line.startswith(event)]
    require(observed == (events[2:] if home else events), "Out-of-order live removal")
    one(tail, "wifi-desktop-replug5-owner", version=1, acquired=1)
    one(tail, "wifi-desktop-replug5-firmware", version=1, slot=slot, ready=1)
    auto = one(tail, "air-loss-resume", generation=lost+1, queued=1)
    replacement = auto.get("owner", 0)
    require(replacement and replacement != owner, "Missing automatic connection to the new owner")
    one(tail, "air-loss-final", replaced=1, connected=1, data=1, disconnected=1, retired=1, safe=1, complete=1)
    # Compare driver messages only. The scheduling of the client relative
    # to provider publication and retirement can vary on the real Air.
    sequence = ["wifi-desktop-replug5-owner", "wifi-desktop-replug5-firmware", "air-loss-resume",
                "air-edimax-data", "wifi-encrypted5", "wifi-stream5-keys", "wifi-stack5",
                "wifi-desktop5-connection", "wifi-desktop5-final", "air-loss-final"]
    observed = [tag for line in tail.splitlines() if (tag := line.partition(": ")[0]) in sequence]
    require(observed == sequence, "Out-of-order automatic recovery")
    if home:
        one(tail, "air-edimax-data", version=1, epoch=lost+1, dhcp=1, gateway_ping=1, dns=1)
        verify_shutdown(tail, lost+1, token, token)
        return verify_home_exit(original, tail, lost)
    client, _, _, _ = verify_cycle(tail, 2, token, 0, counter_base=token)
    require(client == replacement, "HTTP client used a different adapter")
    return (f"Passed active unplug after {live['replies']} gateway replies, same-port recovery, "
            "automatic WPA2 and DHCP, HTTP, workspace readback and final disconnect.")


def verify_home_exit(text, tail, lost):
    require("desktop-home: starting deskd;" in text and "desktop-home: returned complete=yes;" in tail,
            "Missing Home launch or successful exit")
    one(tail, "air-edimax", prepared=1, launched=1, two_cycles=1, return_safe=1)
    display = one(tail, "intel-desktop", v=1, step=9, sessions=1, fault=0, active=0, bound=0, released=1)
    require(display.get("frames", 0) > 0 and display.get("retired") == display["frames"] + 1 and
            re.findall(r"^intel-desktop-pace: .*? fallback=(\d+)\b", tail, re.M) == ["0"],
            "Home display did not present and retire normally")
    return f"Passed Home hot-plug on connection {lost}, automatic WPA2 and DHCP, gateway and DNS, Settings disconnect and display handback."


def analyze_session(directory, release, *, surprise=False, home=False):
    require(not (surprise and home), "Select one boot profile")
    first, second = directory / "session-a.log", directory / "exit.log"
    require(second.is_file(), "Missing exit.log. Capture ended before final save.")
    tail = second.read_text(errors="replace")
    if not first.is_file():
        for record in rows(tail, "air-http"):
            check(f"Request {record.get('index')}", record, status=200, written=1, reopened=1, tcp_idle=1)
        if "air-edimax: adapter=unavailable" in tail:
            raise ValueError("Edimax unavailable during USB enumeration")
        idle = rows(tail, "air-edimax-idle")
        if len(idle) == 1 and idle[0].get("complete") == 0:
            rf = re.findall(r"^wifi-rf-table-value: index=([456]) .* observed=(\d+)$", tail, re.M)
            detail = ""
            if [index for index, _ in rf] == ["4", "5", "6"]:
                detail = ", RF0:5..7=" + " ".join(f"{int(value):02x}" for _, value in rf)
            raise ValueError(f"Warm radio setup stopped before Connect after {idle[0].get('writes')} idle writes{detail}")
        if home:
            count = len(rows(tail, "air-edimax-data"))
            if rows(tail, "wifi-desktop-active-remove5-close"):
                raise ValueError(f"USB loss on connection {count}. Adapter retired without starting reattachment.")
            if rows(tail, "air-loss-detach"):
                raise ValueError(f"USB loss on connection {count}. No saved checkpoint for the replacement.")
            raise ValueError(f"No replug checkpoint after {count} Home connections. Inspect exit.log.")
        raise ValueError(f"No replug checkpoint after {len(rows(tail, 'air-http'))} HTTP attempts. Inspect exit.log.")
    prefix = first.read_bytes()
    text = prefix.decode(errors="replace")
    boundary = re.findall(r"^workspace-log: Wi-Fi replug continuation session-a\.log bytes=(\d+)$", tail, re.M)
    require(boundary == [str(len(prefix))], "Missing or mismatched log continuation")
    options = [line.split() for line in text.splitlines() if line.startswith("desktop-home: options=")]
    profile = "edimax5" if home else "edimax5-surprise" if surprise else "edimax5-replug"
    require(re.fullmatch("[0-9a-f]{16}", release) and len(options) == 1 and
            "srvros.desktop-release=" + release in options[0] and "srvros.usb-network=" + profile in options[0],
            "Wrong release or profile")
    if home:
        return verify_surprise(text, tail, home=True)
    if surprise:
        result = verify_surprise(text, tail)
    else:
        owner, token, end, duration = verify_cycle(text, 1, 0, 0)
        verify_replug(text, tail)
        replacement, _, _, _ = verify_cycle(tail, 2, token, end)
        require(replacement != owner, "Stale adapter owner after insertion")
        one(tail, "wifi-desktop-replug5-final", version=1, complete=1, replaced=1, connections=2,
            disconnects=2, data_after=1, provider_retired=1, return_safe=1)
        result = (f"Passed 7 HTTP exchanges in {duration/1e6:.2f}s, same-port replug, fresh WPA2 and DHCP, "
                  "1 further HTTP exchange, both disconnects and 8 verified files.")
    one(tail, "air-http-final", entered=1, prepared=1, radio=1, child=1, safe=1)
    for index in range(8 if surprise else 1, 9):
        sample = directory / f"edimax-{index}.bin"
        expected = bytes((i * 31 + (i >> 8) + index * 17) & 255 for i in range(4096))
        require(sample.is_file() and sample.read_bytes() == expected, f"Missing or changed {sample.name}")
    return result


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("session", type=Path)
    parser.add_argument("release")
    mode = parser.add_mutually_exclusive_group()
    mode.add_argument("--surprise", action="store_true")
    mode.add_argument("--home", action="store_true")
    args = parser.parse_args()
    try:
        print(analyze_session(args.session, args.release, surprise=args.surprise, home=args.home))
    except (OSError, ValueError) as exc:
        raise SystemExit(f"Incomplete. {exc}") from None
