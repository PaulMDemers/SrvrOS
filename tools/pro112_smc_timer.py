"""Read the MacBookPro11,2 timer pair via Linux applesmc. No SMC writes.

Run alone with python3 -I -B. The only writable file used is the driver's
shared software index. The driver does not provide atomic key snapshots.
"""
import json
from pathlib import Path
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
