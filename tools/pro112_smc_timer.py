"""Read the MacBookPro11,2 timer pair via Linux applesmc. No SMC writes.

Run alone with python3 -I -B. The only writable file used is the driver's
shared software index. The driver does not provide atomic key snapshots.
"""
import json
from pathlib import Path
import re
import signal
import time


KEYS = {388: ("NATJ", "ui8 ", 1), 389: ("NATi", "ui16", 2)}
SIGNALS = (signal.SIGINT, signal.SIGTERM, signal.SIGHUP)


def require(ok, reason):
    if not ok:
        raise ValueError(reason)


def check_directory(record):
    # Caller validates the archived directory digest in pro112_wlan_smc.
    entries = record["keys"]
    for index, key in KEYS.items():
        require(entries[index] == list(key), "unexpected timer descriptor")
    require(not any(row[0] == "OSWD" for row in entries), "different watchdog interface")
    return dict(job=entries[388], timer=entries[389], oswd=False, recovery_verified=False)


def capture(directory):
    index = directory/"key_at_index"
    count = directory/"key_count"
    previous = int(index.read_text())
    require(0 <= previous < int(count.read_text()) == 601, "inventory changed")
    expected = previous

    def select(i):
        nonlocal expected
        require(int(index.read_text()) == expected, "competing selector")
        expected = i
        index.write_text(f"{i}\n")
        require(int(index.read_text()) == i, "selection failed")

    def verify(i):
        name, fmt, length = KEYS[i]
        require(int(index.read_text()) == i and
                (directory/"key_at_index_name").read_text() == name+"\n" and
                (directory/"key_at_index_type").read_text() == fmt+"\n" and
                int((directory/"key_at_index_data_length").read_text()) == length and
                int(index.read_text()) == i, "key identity changed")

    def read(i):
        select(i)
        verify(i)
        raw = (directory/"key_at_index_data").read_bytes()
        verify(i)
        require(len(raw) == KEYS[i][2], "short or extra key data")
        return raw.hex()

    samples = []
    try:
        for _ in range(3):
            if samples:
                time.sleep(1)
            start = time.monotonic_ns()
            before, timer, after = read(388), read(389), read(388)
            end = time.monotonic_ns()
            require(before == after, "job changed around timer read")
            samples.append(dict(start_ns=start, end_ns=end, NATJ=before, NATi=timer))
        require(int(count.read_text()) == 601, "inventory changed during capture")
    finally:
        mask = signal.pthread_sigmask(signal.SIG_BLOCK, SIGNALS)
        try:
            current = int(index.read_text())
            if current != previous:
                require(current == expected, "competing selector, refusing to overwrite it")
                select(previous)
            require(int(index.read_text()) == previous, "selector restoration failed")
        finally:
            signal.pthread_sigmask(signal.SIG_SETMASK, mask)
    return dict(samples=samples, selector_restored=True, recovery_verified=False)


MARKER = "pro112-timer:"
ROW = re.compile(MARKER + "".join(" "+field+r"=(0|[1-9][0-9]{0,19})"
                 for field in "begin end job_flags timer_flags job hi lo".split()) + " writes=0")


def native_receipt(boot, final, observation):
    """Compare the inventory with the enclosing verified drain and EFI observations."""
    def extract(log):
        lines = log.splitlines()
        indices = [i for i, line in enumerate(lines) if MARKER in line]
        require(len(indices) == 1, "missing or repeated SMC observation")
        i = indices[0]
        require(0 < i < len(lines)-1 and lines[i-1].startswith("pro112-draincheck: ok=1 ") and
                lines[i+1].startswith("pro112-fwmap: phase=2 "),
                "misplaced SMC observation")
        return lines[i]

    row = extract(boot)
    require(row == extract(final), "changed SMC observation")
    match = ROW.fullmatch(row)
    require(match, "refused or malformed SMC observation")
    begin, end, jf, tf, job, hi, lo = map(int, match.groups())
    require(128 <= jf <= 255 and 128 <= tf <= 255 and max(job, hi, lo) <= 255,
            "unreadable descriptor or invalid SMC byte")
    before, after = observation["firmware_map"]["samples"][1:3]
    require(before["cpu"] == after["cpu"] == 0 and
            before["us"] < observation["drain_check"]["end_us"] <= begin < end <= after["us"]
            and end-begin < 500000, "SMC outside CPU0 inventory window")
    return dict(begin_us=begin, end_us=end, job_flags=jf, timer_flags=tf,
                NATJ=f"{job:02x}", NATi=f"{hi:02x}{lo:02x}",
                matches_ubuntu_zero_sample=not (job or hi or lo),
                enclosing_smi_delta_mod32=(after["smi"]-before["smi"]) % (1 << 32),
                exclusive_owner_proven=False, arming_verified=False, recovery_verified=False)


def interrupted(*_):
    raise InterruptedError("interrupted while sampling")


def main():
    dmi = Path("/sys/class/dmi/id")
    require((dmi/"product_name").read_text().strip() == "MacBookPro11,2" and
            (dmi/"board_name").read_text().strip() == "Mac-3CBD00234E554E41", "different Mac")
    directory, = Path("/sys/devices/platform").glob("applesmc.*")
    for sig in SIGNALS:
        signal.signal(sig, interrupted)
    print(json.dumps(capture(directory)))


if __name__ == "__main__":
    main()
