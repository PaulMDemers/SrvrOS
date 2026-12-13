#!/usr/bin/env python3
"""Read and retire the MacBookPro8,1 inactive RTC alarm trace in Ubuntu."""

import argparse
from datetime import datetime, timedelta
import fcntl
import json
from pathlib import Path
import re
import struct


RTC_AIE_OFF = 0x7002
RTC_RD_TIME = 0x80247009
RTC_WKALM_SET = 0x4028700f
RTC_WKALM_RD = 0x80287010
ACCESS_STAGES = (
    "workspace-retired", "sleep-request", "returned-in-place", "firmware-vector",
    "protected-mode", "long-mode", "kernel-stack", "reference-clock",
    "wall-clock-entered", "wall-clock-returned", "ehci-pci-entered",
    "ehci-pci-restored", "ehci-pci-refused", "sci-restore-entered",
    "sci-route-restored", "sci-restored", "sci-restore-refused",
    "apple-wak-entered", "wak-lpc-check", "wak-graphics-pci-check",
    "wak-graphics-nvs-check", "wak-global-lock-wait", "wak-global-lock-acquired",
    "wak-aml-entered", "wak-aml-returned", "wak-global-lock-released",
    "wak-hardware-refused", "wak-global-lock-refused",
    "wak-rcba-map", "wak-rcba-read", "wak-rcba-write", "wak-rcba-readback",
    "wak-gnvs-access", "wak-post-write", "wak-ec-state-write", "wak-ec-state-readback",
    "wak-ec-read", "wak-graphics-lid-access", "apple-wak-returned", "usb-workspace",
)
STAGES = (
    *ACCESS_STAGES[:32], "wak-gnvs-map", *ACCESS_STAGES[33:38],
    "wak-gnvs-aslb-read", "wak-gnvs-osys-read", "wak-gnvs-p80d-read",
    "wak-gnvs-p80d-write", "wak-gnvs-lids-read", "wak-gnvs-lids-write",
    "wak-gnvs-pwrs-read", "wak-gnvs-pwrs-write", "wak-gnvs-tcnt-read-refused",
    *ACCESS_STAGES[-2:],
)
PNOT_STAGES = (
    *ACCESS_STAGES[:18], "wak-hardware-check", "wak-hardware-refused", "wak-global-lock-wait",
    "wak-aml-entered", "wak-aml-returned", "wak-global-lock-released",
    "wak-rcba-read", "wak-rcba-write", "wak-rcba-readback",
    "wak-post-write", "wak-ec-state-write", "wak-ec-state-readback", "wak-ec-read",
    "wak-graphics-lid-access", *STAGES[38:47],
    "wak-pnot-notify-80-enter", "wak-pnot-notify-80-return", "wak-pnot-sleep-enter",
    "wak-pnot-sleep-complete", "wak-pnot-sleep-failed",
    "wak-pnot-notify-81-enter", "wak-pnot-notify-81-return", *ACCESS_STAGES[-2:],
)
PNOT_TCNT_STAGES = (*PNOT_STAGES[:40], "wak-gnvs-tcnt-read", *PNOT_STAGES[41:])
LEGACY_STAGES = ACCESS_STAGES[:8] + ("apple-wake-method", "usb-workspace")
POST_STAGES = ACCESS_STAGES[:18] + ACCESS_STAGES[-2:]
WAK_STAGES = ACCESS_STAGES[:28] + ACCESS_STAGES[-2:]
RTC_CONTROL = Path("/proc/driver/rtc")
WAKEALARM = Path("/sys/class/rtc/rtc0/wakealarm")


def inactive_alarm():
    control = dict(line.split(":", 1) for line in RTC_CONTROL.read_text().splitlines() if ":" in line)
    control = {key.strip(): value.strip() for key, value in control.items()}
    return (control.get("BCD"), control.get("24hr"), control.get("alarm_IRQ")) == (
        "yes", "yes", "no") and not WAKEALARM.read_text().strip()


def read_alarm(device):
    data = bytearray(40)
    fcntl.ioctl(device, RTC_WKALM_RD, data, True)
    enabled, pending, second, minute, hour, *_ = struct.unpack("=BB2x9i", data)
    if not (0 <= second < 60 and 0 <= minute < 60 and 0 <= hour < 24):
        raise ValueError("RTC alarm fields are outside the supported format")
    return {"enabled": bool(enabled), "pending": bool(pending), "time": [second, minute, hour]}


def bcd(value):
    return (value // 10) << 4 | value % 10


def restore_inactive_alarm(device, baseline):
    if baseline["enabled"] or baseline["pending"] or not inactive_alarm():
        raise ValueError("RTC alarm is no longer inactive")
    second, minute, hour = baseline["time"]
    current_time = bytearray(36)
    fcntl.ioctl(device, RTC_RD_TIME, current_time, True)
    sec, min_, hr, day, month, year, *_ = struct.unpack("=9i", current_time)
    now = datetime(year + 1900, month + 1, day, hr, min_, sec)
    target = now.replace(hour=hour, minute=minute, second=second)
    if target <= now:
        target += timedelta(days=1)
    if (target - now).total_seconds() < 60:
        raise ValueError("RTC alarm restoration is too close to its scheduled time")
    # The Linux RTC core only programs the hardware for an enabled alarm.
    # Use a non-imminent time and immediately disable the event, including
    # after any error in the programming transaction.
    alarm = struct.pack("=BB2x9i", 1, 0, second, minute, hour, target.day,
                        target.month - 1, target.year - 1900, 0, 0, 0)
    try:
        fcntl.ioctl(device, RTC_WKALM_SET, alarm)
    finally:
        fcntl.ioctl(device, RTC_AIE_OFF)
    return read_alarm(device) == baseline and inactive_alarm()


def next_base(base):
    return 0x10 if base == 0x50 else base + 0x10


def restore_candidate(startup, release, before, after):
    """Return a stage only for a matching, still inactive owned alarm."""
    if not re.fullmatch(r"[0-9a-f]{16}", release) or (
        f"ehci-lidstate: release={release} phase=startup " not in startup or
        "pre_sleep_checkpoint=1 lid_closed=1 pts=1 lid_gpe_armed=1" not in startup
    ):
        return None
    plan = re.search(
        r"^s3-rtc: original_second=(0x[0-9a-f]+) original_minute=(0x[0-9a-f]+) "
        r"original_hour=(0x[0-9a-f]+) tag_base=(0x[0-9a-f]+)"
        r"(?: post_tag_base=(0x[0-9a-f]+)(?: wak_tag_base=(0x[0-9a-f]+)"
        r"(?: access_tag_base=(0x[0-9a-f]+)(?: gnvs_tag_base=(0x[0-9a-f]+)"
        r"(?: layout=(pnot(?:-tcnt)?))?)?)?)?)?$", startup, re.M)
    if not plan or before["enabled"] or before["pending"] or after["enabled"] or after["pending"]:
        return None
    second, minute, hour, base = (int(field, 16) for field in plan.groups()[:4])
    original_base = second & 0xf0
    expected = (1 + ord(release[-1]) % 5) << 4
    if original_base == expected:
        expected = next_base(expected)
    if base != expected or [second, minute, hour] != list(map(bcd, before["time"])):
        return None
    if after["time"][1:] != before["time"][1:]:
        return None
    observed = bcd(after["time"][0])
    group, stage = observed & 0xf0, observed & 0x0f
    if plan[5] is None:
        return LEGACY_STAGES[stage] if group == base else None
    post_base = int(plan[5], 16)
    expected_post = next_base(base)
    if expected_post == original_base:
        expected_post = next_base(expected_post)
    if post_base != expected_post:
        return None
    bases = (base, post_base)
    names = POST_STAGES
    if plan[6] is not None:
        wak_base = int(plan[6], 16)
        expected_wak = next_base(post_base)
        if expected_wak == original_base:
            expected_wak = next_base(expected_wak)
        if wak_base != expected_wak:
            return None
        bases += (wak_base,)
        names = WAK_STAGES
    if plan[7] is not None:
        access_base = int(plan[7], 16)
        expected_access = next_base(wak_base)
        if expected_access == original_base:
            expected_access = next_base(expected_access)
        if access_base != expected_access:
            return None
        bases += (access_base,)
        names = ACCESS_STAGES
    if plan[8] is not None:
        gnvs_base = int(plan[8], 16)
        expected_gnvs = next_base(access_base) if original_base == 0 else 0
        if gnvs_base != expected_gnvs:
            return None
        bases += (gnvs_base,)
        if plan[9] == "pnot-tcnt":
            names = PNOT_TCNT_STAGES
        else:
            names = PNOT_STAGES if plan[9] else STAGES
    if group not in bases:
        return None
    index = 10 * bases.index(group) + stage
    return names[index] if index < len(names) else None


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("action", choices=("snapshot", "collect"))
    parser.add_argument("--before", type=Path)
    parser.add_argument("--startup", type=Path)
    parser.add_argument("--release")
    args = parser.parse_args()
    if args.action == "collect" and not (args.before and args.startup and args.release):
        parser.error("collect requires the baseline, startup report and release")
    dmi = Path("/sys/class/dmi/id")
    if ((dmi / "product_name").read_text().strip(), (dmi / "board_name").read_text().strip()) != (
        "MacBookPro8,1", "Mac-94245B3640C91C81"
    ) or not Path("/sys/class/rtc/rtc0/name").read_text().startswith("rtc_cmos "):
        raise SystemExit("RTC trace refused on this hardware")

    with open("/dev/rtc0", "rb" if args.action == "snapshot" else "r+b", buffering=0) as device:
        after = read_alarm(device)
        if args.action == "snapshot":
            if not inactive_alarm() or after["enabled"] or after["pending"]:
                raise SystemExit("RTC alarm is active or has an unsupported mode")
            result = after
        else:
            before = json.loads(args.before.read_text())
            startup = args.startup.read_text() if args.startup.is_file() else ""
            stage = restore_candidate(startup, args.release, before, after)
            result = {"before": before, "after": after, "stage": None, "alarm_restored": False}
            if stage is not None and inactive_alarm():
                result["stage"] = stage
                result["alarm_restored"] = restore_inactive_alarm(device, before)
            elif before == after and inactive_alarm():
                result["alarm_restored"] = True
            print(json.dumps(result, indent=2))
            if stage is not None and not result["alarm_restored"]:
                raise SystemExit("RTC trace detected but alarm restoration did not verify")
            return
    print(json.dumps(result, indent=2))


if __name__ == "__main__":
    main()
