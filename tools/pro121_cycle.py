"""Host checks for the dedicated Pro12,1 one-shot diagnostic."""
import os
import re
import subprocess
from pathlib import Path
from uuid import UUID

ENV = ["grub-editenv", "/boot/grub/grubenv"]
TARGET = "srvros-current"


def verify_exit(text, *, motion=False):
    """Check the saved desktop receipt independently of hardware qualification."""
    offset = 0
    for pattern in (
        (r"pro121-cycle: interactive Help x=\d+ y=\d+ width=\d+" if motion else
         r"pro121-cycle: Help rendered, waiting 15 seconds"),
        r"pro121-cycle: requesting normal exit ready=1 dwell_us=(\d+)",
        r"deskd: exited frames=[1-9]\d* ",
        r"pro121-cycle: desktop_returned=1 status=0 safe=1",
        r"pro121-power: quiesced=1",
        r"pro121-cycle: saving diagnostics desktop_ok=1 cleanup_ok=1",
    ):
        matches = list(re.finditer(pattern, text))
        if len(matches) != 1 or matches[0].start() < offset:
            raise ValueError(f"Missing, duplicate or misplaced cycle evidence: {pattern}")
        if matches[0].groups() and not (47_000_000 if motion else 15_000_000) <= int(matches[0][1]) < (90_000_000 if motion else 60_000_000):
            raise ValueError("Invalid Help dwell time")
        offset = matches[0].end()


def pending():
    env = subprocess.check_output(ENV + ["list"], text=True)
    return [s.partition("=")[2] for s in env.splitlines()
            if s.startswith("next_entry=") and s != "next_entry="]


def boot_session():
    """Capture at launch preflight, independently of when the image was staged."""
    value = Path("/proc/sys/kernel/random/boot_id").read_text().strip()
    if str(UUID(value)) != value:
        raise ValueError("Invalid Ubuntu boot ID")
    return value


def arm_and_reboot(config, menu, *, expected_boot=None):
    _arm(config, menu, "reboot", expected_boot=expected_boot)


def arm_and_poweroff(config, menu):
    """Leave one diagnostic pending for the next manual power-on."""
    _arm(config, menu, "poweroff")


def _arm(config, menu, action, *, expected_boot=None):
    """Call only after verifying Ubuntu default, release, recovery and USB."""
    if action not in ("reboot", "poweroff"):
        raise ValueError("Unexpected boot action")
    entry = rf"^\s*menuentry\s+[^\n]*?\s+--id\s+{re.escape(TARGET)}\s+\{{"
    if (config.count(menu) != 1 or config.count("--id srvros-current ") != 1 or
            len(re.findall(entry, config, re.M)) != 1 or not re.search(entry, menu, re.M) or
            not re.search(r'set default="\$\{next_entry\}"\s+set next_entry=\s+'
                          r'(?:(?!set default).)*?save_env next_entry\s', config, re.S)):
        raise RuntimeError("Missing unique menu or GRUB one-shot consumption")
    if pending():
        raise RuntimeError("Another boot is pending")
    if expected_boot is not None and boot_session() != expected_boot:
        raise RuntimeError("Ubuntu changed during preflight. No boot selected.")
    try:
        subprocess.run(["grub-reboot", TARGET], check=True)
        if pending() != [TARGET]:
            raise RuntimeError("One-shot readback failed")
        os.sync()
        print(f"Verified GRUB next_entry={TARGET}. Requesting {action}.", flush=True)
        subprocess.run(["systemctl", action], check=True)
    except BaseException:
        if pending() == [TARGET]:
            subprocess.run(ENV + ["unset", "next_entry"], check=True)
            os.sync()
        if pending():
            raise RuntimeError("Check GRUB next_entry before restarting")
        raise
