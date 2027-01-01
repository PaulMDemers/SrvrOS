#!/usr/bin/env python3
"""Stage a RAM-backed hardware boot, then install it alongside Ubuntu's EFI loader."""
import argparse
import air_efi_trace
import hashlib
import io
import json
import os
from pathlib import Path
import re
import secrets
import shutil
import subprocess
import struct
import tarfile
import tempfile

from intel_edp_alias_flip import CURRENT_VERSION as ALIAS_FLIP_VERSION
from intel_edp_peer_dma import VERSION as PEER_DMA_BOOT_VERSION
from workflow.artifacts import copy_sparse_image
from pro112_home import pro112_desktop_host, wifi_enabled as pro112_wifi_enabled

ROOT = Path(__file__).resolve().parents[1]
STAGE = ROOT / "build/hardware-boot"
ESP = Path("/boot/efi")
BASE = ESP / "EFI/srvros"
SNIPPET = Path("/etc/grub.d/42_srvros")
GRUB_CFG = Path("/boot/grub/grub.cfg")
MARKER = "# Managed by SrvrOS tools/hardware_boot.py"
FILES = ("loader/BOOTX64.EFI", "srvros.elf", "initramfs.tar", "limine.conf", "loader/limine.conf")
AIR_HANDOFF = "loader/AIRBOOT.EFI"
AIR_RING_CHECK = "ram-usb-v1-intel-gt-bootstrap-ring-check-"
AIR_ENTRY_CHECK = "ram-usb-v1-intel-gt-bootstrap-entry-check-"
AIR_WAKE_CHECK = "ram-usb-v1-intel-gt-bootstrap-wake-check-"
AIR_VCS1 = AIR_WAKE_CHECK + "vcs1-"
AIR_VCS1_WPULSE = AIR_VCS1 + "wpulse-"
AIR_VCS1_HRESET = AIR_VCS1 + "hreset-"
AIR_VCS1_HWAKE = AIR_VCS1 + "hwake-"
AIR_VCS1_WIDGET = AIR_VCS1 + "widget-"
AIR_VCS1_VENDOR = AIR_VCS1 + "vendor-"
AIR_VCS1_TRANSFER = AIR_VCS1 + "transfer-"
AIR_VCS1_D3IDLE = AIR_VCS1 + "d3idle-"
AIR_VCS1_D3HOT = AIR_VCS1 + "d3hot-"
AIR_VCS1_PREACK = AIR_VCS1 + "preack-"
AIR_VCS1_CRST = AIR_VCS1 + "crst-"
AIR_VCS1_RESTART = AIR_VCS1 + "restart-"
AIR_VCS1_ROUTES = AIR_VCS1 + "routes-"
AIR_VCS1_CODEC = AIR_VCS1 + "codec-"
AIR_VCS1_BCS = AIR_VCS1 + "bcs-"
AIR_VCS1_PCH = AIR_VCS1 + "pch-"
AIR_VCS1_C7S = AIR_VCS1 + "c7s-"
AIR_VCS1_DEPTH = AIR_VCS1 + "depth-"
AIR_VCS1_RTC = AIR_VCS1 + "rtc-"
AIR_RC6_IDLE = AIR_WAKE_CHECK + "rc6-idle-"
AIR_VCS1_C3 = AIR_VCS1 + "c3-"
AIR_OBSERVER = "ram-usb-v1-intel-gt-bootstrap-handoff-"
AIR_PROGRESS = "ram-usb-v1-intel-gt-bootstrap-progress-"
AIR_PRESENT = "ram-usb-v1-intel-gt-bootstrap-present-"
AIR_HOME = "ram-usb-air72-"
AIR_BCM4360 = AIR_HOME + "bcm4360-attach-"
AIR_BCM4360_HOME = AIR_HOME + "bcm4360-home-"
AIR_BCM4360_PROOF = AIR_HOME + "bcm4360-wpa-proof-"
AIR_BCM4360_ASSOC = AIR_HOME + "bcm4360-associate-"
AIR_BCM4360_PROBE = AIR_HOME + "bcm4360-probe-once-"
AIR_BCM4360_HOLD = AIR_HOME + "bcm4360-tx-hold-"
AIR_BCM4360_RECEIVE = AIR_HOME + "bcm4360-receive-"
AIR_BCM4360_PREPARE = AIR_HOME + "bcm4360-prepare-"
AIR_BCM4360_DISCHARGE = AIR_HOME + "bcm4360-discharge-"
AIR_BCM4360_RC6 = AIR_HOME + "bcm4360-rc6-"
AIR_BCM4360_IDLE = AIR_HOME + "bcm4360-idle-"
AIR_BCM4360_PARK = AIR_HOME + "bcm4360-park-"
AIR_BCM4360_POWER = AIR_HOME + "bcm4360-power-"
AIR_BCM4360_DESKTOP = AIR_HOME + "bcm4360-desktop-"
AIR_BCM4360_CHECK = AIR_HOME + "bcm4360-check-"
AIR_BCM4360_MODES = {
    "discharge": (AIR_BCM4360_DISCHARGE, "Measure battery and package power with saved Wi-Fi on the reference Air7,2"),
    "rc6": (AIR_BCM4360_RC6, "Measure GPU RC6 alongside boot core idle in connected Home on the reference Air7,2"),
    "idle": (AIR_BCM4360_IDLE, "Compare boot core HLT and C3 in connected Home on the reference Air7,2"),
    "park": (AIR_BCM4360_PARK, "Compare secondary core C1 and C3 in connected Home on the reference Air7,2"),
    "power": (AIR_BCM4360_POWER, "Compare connected Home idle intervals using a saved network"),
    "desktop": (AIR_BCM4360_DESKTOP, "Start Air Home with internal Wi-Fi (Air6,1 uses a local password prompt)"),
    "check": (AIR_BCM4360_CHECK, "Check Air Home discovery, selection, traffic and reconnect"),
    "attach": (AIR_BCM4360, "Attach and detach without DMA or credentials"),
    "prepare": (AIR_BCM4360_PREPARE, "Initialize the radio and check rings with bus mastering disabled"),
    "receive": (AIR_BCM4360_RECEIVE, "Check a single receive DMA batch"),
    "tx-hold": (AIR_BCM4360_HOLD, "Begin a Home join with the transmit producer held"),
    "probe-once": (AIR_BCM4360_PROBE, "Check a single directed Home probe and response"),
    "associate": (AIR_BCM4360_ASSOC, "Associate with the configured peer and disconnect"),
    "wpa-proof": (AIR_BCM4360_PROOF, "Check WPA2 (Air6,1 and Air7,1 local prompt only, Air7,2 includes DHCP, traffic and reconnect)"),
    "home": (AIR_BCM4360_HOME, "Open interactive Air Home with the private BCM4360 provider"),
}
AIR71_HOME = "ram-usb-air71-"
AIR71_SAVED = AIR71_HOME + "bcm4360-saved-"
AIR71_SAVEDCHECK = AIR71_HOME + "bcm4360-savedcheck-"
AIR71_DAILY = AIR71_HOME + "bcm4360-daily-"
AIR71_CONNECTED = AIR71_HOME + "bcm4360-connected-"
AIR71_RECONNECT = AIR71_HOME + "bcm4360-reconnect-"
AIR71_WIFI = AIR71_HOME + "bcm4360-wifi-"
AIR71_GATEWAY = AIR71_HOME + "bcm4360-gateway-"
AIR71_ENDURANCE = AIR71_HOME + "bcm4360-endurance-"
AIR71_WORKER = AIR71_HOME + "bcm4360-worker-"
AIR71_HTTP = AIR71_HOME + "bcm4360-http-"
AIR71_DHCP = AIR71_HOME + "bcm4360-dhcp-"
AIR71_WPA = AIR71_HOME + "bcm4360-wpa-proof-"
AIR71_ASSOC = AIR71_HOME + "bcm4360-associate-"
AIR71_PROBE = AIR71_HOME + "bcm4360-probe-once-"
AIR71_HOLD = AIR71_HOME + "bcm4360-tx-hold-"
AIR71_DISCOVER = AIR71_HOME + "bcm4360-discover-"
AIR71_SUSTAIN = AIR71_HOME + "bcm4360-sustain-"
AIR71_RECEIVE = AIR71_HOME + "bcm4360-receive-"
AIR71_PREPARE = AIR71_HOME + "bcm4360-prepare-"
AIR71_ATTACH = AIR71_HOME + "bcm4360-attach-"
AIR61_BCM4360 = "ram-usb-air61-bcm4360-attach-"
AIR61_BCM4360_PREPARE = "ram-usb-air61-bcm4360-prepare-"
AIR61_BCM4360_RECEIVE = "ram-usb-air61-bcm4360-receive-"
AIR61_BCM4360_HOLD = "ram-usb-air61-bcm4360-tx-hold-"
AIR61_BCM4360_PROBE = "ram-usb-air61-bcm4360-probe-once-"
AIR61_BCM4360_ASSOC = "ram-usb-air61-bcm4360-associate-"
AIR61_BCM4360_WPA = "ram-usb-air61-bcm4360-wpa-proof-"
AIR61_BCM4360_CHECK = "ram-usb-air61-bcm4360-check-"
AIR61_BCM4360_HOME = "ram-usb-air61-bcm4360-home-"
AIR61_RADIO = {"attach": AIR61_BCM4360, "prepare": AIR61_BCM4360_PREPARE,
               "receive": AIR61_BCM4360_RECEIVE, "tx-hold": AIR61_BCM4360_HOLD,
               "probe-once": AIR61_BCM4360_PROBE, "associate": AIR61_BCM4360_ASSOC,
               "wpa-proof": AIR61_BCM4360_WPA, "check": AIR61_BCM4360_CHECK,
               "home": AIR61_BCM4360_HOME}
AIR_HOME_PREFIXES = (AIR_HOME, AIR71_HOME, *AIR61_RADIO.values())
AIR_EDIMAX = AIR_HOME + "edimax-"
AIR_EDIMAX_AUTO = AIR_EDIMAX + "auto-"
AIR_EDIMAX_REPLUG = AIR_EDIMAX + "replug-"
AIR_EDIMAX_SURPRISE = AIR_EDIMAX + "surprise-"
HOME_RE = re.compile(r"ram-usb-v(?:22|53|54|55)-desktop-[0-9a-f]{8}")
AIR_DESKTOP = AIR_PROGRESS + "desktop-"
AIR_DESKTOP_INPUT = AIR_DESKTOP + "input-"
AIR_DESKTOP_PACED = AIR_DESKTOP_INPUT + "paced-"
AIR_SCANOUT = "ram-usb-v1-intel-gt-bootstrap-scanout-"
AIR_PEER = "loader/AIRPEER.EFI"
CONFIG_VERSION = "ram-usb-v4-console"
DIAGNOSTIC_VERSION = "ram-usb-v4-diagnostic"
EHCI_TRIAL_VERSION = "ram-usb-v1-macbookpro8-1-ehci-split"
EHCI_KEYBOARD_VERSION = "ram-usb-v1-macbookpro8-1-ehci-keyboard"
EHCI_MONITOR_VERSION = "ram-usb-v1-macbookpro8-1-ehci-monitor"
EHCI_TRACKPAD_VERSION = "ram-usb-v1-macbookpro8-1-ehci-trackpad"
EHCI_TRACKPAD_LOG_RE = re.compile(re.escape(EHCI_TRACKPAD_VERSION) + r"-log-([0-9a-f]{8})")
EHCI_DISPLAY_VERSION = "ram-usb-v1-macbookpro8-1-ehci-display-log-"
EHCI_DISPLAY_DESKTOP_VERSION = "ram-usb-v2-macbookpro8-1-ehci-display-log-"
EHCI_DISPLAY_RE = re.compile(
    rf"(?:{re.escape(EHCI_DISPLAY_VERSION)}(?![0-9a-f]{{8}}-regular)|{re.escape(EHCI_DISPLAY_DESKTOP_VERSION)}(?=[0-9a-f]{{8}}-(?:desktop|regular)))"
    r"([0-9a-f]{8})(-own|-flip|-wake|-ring|-present|-motion|-desktop|-regular)?(?:-run-[0-9a-f]{16})?")
EHCI_LID_VERSION = "ram-usb-v1-macbookpro8-1-ehci-lid-log-"
EHCI_LID_RE = re.compile(re.escape(EHCI_LID_VERSION) + r"([0-9a-f]{8})(-s3|-sleep|-desktop|-regular(?:-wired|-wifi(?:-settings)?)?)?(?:-run-[0-9a-f]{16})?")
PRO81_WIFI_DESKTOP_VERSION = "ram-usb-v1-macbookpro8-1-wifi-desktop"
EHCI_SDXC_VERSION = "ram-usb-v1-macbookpro8-1-ehci-sdxc-log-"
EHCI_SDXC_RE = re.compile(re.escape(EHCI_SDXC_VERSION) + r"([0-9a-f]{8})(-read|-mount|-write|-auto|-desktop(?:-trace|-files)?)?(?:-run-[0-9a-f]{16})?")
EHCI_SDXC_DESKTOP_CHECKLIST = (
    "SD card in Files\n\n"
    "Leave the USB flash drive and charger connected. Only handle the SD card.\n"
    "1. Open Files from the dock. The SD card should already be detected.\n"
    "2. Click Mount SD. Check that Files shows both test files.\n"
    "3. Click Eject SD and wait for Safe to remove. Pull the SD card.\n"
    "4. Wait for No SD card, then insert it and click Mount SD again.\n"
    "5. Eject, remove, wait for No SD card, reinsert, and mount once more.\n"
    "6. Check both files again, click Eject SD, and leave the SD card seated.\n"
    "7. Press Control+Option+Escape to save the reports and return to Ubuntu.\n\n"
    "If a step fails, use Control+Option+Escape to save the partial results.\n"
).encode()
EHCI_SDXC_TRACE_CHECKLIST = (
    "SD card in Files\n\n"
    "Keep the USB flash drive and charger attached. Start with the SD card seated.\n"
    "1. Open Files from the dock and click Mount SD. The new card is empty.\n"
    "2. Check that Files opens /sdxc, then click Eject SD and wait for Safe to remove.\n"
    "3. Pull the SD card. Wait for No SD card, then reinsert it and mount again.\n"
    "4. Eject, remove, wait for No SD card, and reinsert and mount once more.\n"
    "5. Click Eject SD and keep the card seated for the Ubuntu readback.\n"
    "6. Press Control+Option+Escape to save both reports and return to Ubuntu.\n\n"
    "If Mount SD shows an error, remove and reinsert the card after the error,\n"
    "try Mount SD once more, then leave the card seated and exit with the shortcut.\n"
).encode()
EHCI_SDXC_FILES_CHECKLIST = (
    "SD card in Files\n\n"
    "Keep the USB flash drive and charger attached. Start with the SD card seated.\n"
    "1. Open Files from the dock and click Mount SD. Check that /sdxc opens.\n"
    "2. Click Eject SD and wait for Safe to remove. Pull the SD card.\n"
    "3. Wait for No SD card, then reinsert it and click Mount SD again.\n"
    "4. Check that /sdxc opens again. Click Eject SD and wait for Safe to remove.\n"
    "5. Leave the card seated and press Control+Option+Escape to save both reports.\n\n"
    "If mounting fails, keep the card seated and use the shortcut to save the trace.\n"
).encode()
EHCI_SDXC_DESKTOP_CHECKLISTS = {
    "-desktop": EHCI_SDXC_DESKTOP_CHECKLIST,
    "-desktop-trace": EHCI_SDXC_TRACE_CHECKLIST,
    "-desktop-files": EHCI_SDXC_FILES_CHECKLIST,
}
EHCI_ETHERNET_RE = re.compile(r"ram-usb-v([12])-macbookpro8-1-ehci-ethernet-log-([0-9a-f]{8})")
EHCI_BCM4331_RE = re.compile(r"ram-usb-v[123456]-macbookpro8-1-ehci-wifi4331-log-([0-9a-f]{8})")
EHCI_BCM4331_FIRMWARE = "ram-usb-v2-macbookpro8-1-ehci-wifi4331-log-"
EHCI_BCM4331_CHANNEL10 = "ram-usb-v3-macbookpro8-1-ehci-wifi4331-log-"
EHCI_BCM4331_STATION = "ram-usb-v4-macbookpro8-1-ehci-wifi4331-log-"
EHCI_BCM4331_DHCP = "ram-usb-v5-macbookpro8-1-ehci-wifi4331-log-"
EHCI_BCM4331_RECONNECT = "ram-usb-v6-macbookpro8-1-ehci-wifi4331-log-"
BCM4331_UCODE_PATH = "firmware/bcm4331-ucode29.fw"
BCM4331_UCODE_SOURCE = Path("/lib/firmware/b43/ucode29_mimo.fw")
BCM4331_UCODE_SHA256 = "df16911e9ec2ae2173bcdea06e49977b544ba666222c5e5fab5be0cca47bce03"
BCM4331_RADIO_ASSETS = {
    "firmware/bcm4331-ht-init.fw": (
        2830, "1ee846e61c27505bc55d68bd1ff8155affc2771eb8244d935d329ed8c08ad764", "ht0initvals29.fw"),
    "firmware/bcm4331-ht-band.fw": (
        178, "c45a240b9bb97df9f99550abe4a2904908931c5266cf7874869e8cdf6db8a7c5", "ht0bsinitvals29.fw"),
    "firmware/bcm4331-channel10.bin": (
        65304, "4ced8b4f9f4c39bf0c89cbf72f8dcee0b227720ab62019f7489b499e7ac89e98", None),
}
BCM4331_STATION_ASSETS = {name: asset for name, asset in BCM4331_RADIO_ASSETS.items() if asset[2]}
BCM4331_STATION_ASSETS["firmware/bcm4331-station.bin"] = (
    76008, "f08da76a270c02a7b30b4dc33a79cf8337c804ecbc452d42b6b03f9a330b5a38", None)
EHCI_DESKTOP_V2_VERSION = "ram-usb-v2-macbookpro8-1-ehci-desktop"
EHCI_DESKTOP_VERSION = "ram-usb-v3-macbookpro8-1-ehci-desktop"
EHCI_DESKTOP_FILE_V4_VERSION = "ram-usb-v4-macbookpro8-1-ehci-desktop"
EHCI_DESKTOP_FILE_VERSION = "ram-usb-v5-macbookpro8-1-ehci-desktop"
EHCI_DESKTOP_BRIGHTNESS_VERSION = "ram-usb-v6-macbookpro8-1-ehci-desktop"
EHCI_DESKTOP_AUDIO_V7_VERSION = "ram-usb-v7-macbookpro8-1-ehci-desktop"
EHCI_DESKTOP_AUDIO_VERSION = "ram-usb-v8-macbookpro8-1-ehci-desktop"
EHCI_DESKTOP_TELEMETRY_VERSION = "ram-usb-v9-macbookpro8-1-ehci-desktop"
EHCI_DESKTOP_BATTERY_VERSION = "ram-usb-v10-macbookpro8-1-ehci-desktop"
EHCI_DESKTOP_ETHERNET_VERSION = "ram-usb-v11-macbookpro8-1-ehci-desktop"
EHCI_DESKTOP_WIRED_VERSIONS = {
    "connected": "ram-usb-v12-macbookpro8-1-ehci-desktop",
    "disconnected": "ram-usb-v13-macbookpro8-1-ehci-desktop",
}
EHCI_DESKTOP_WIFI_VERSION = "ram-usb-v14-macbookpro8-1-ehci-desktop"
EHCI_DESKTOP_WIFI_LOSS_VERSION = "ram-usb-v15-macbookpro8-1-ehci-desktop"
EHCI_DESKTOP_WIFI_GAP_VERSION = "ram-usb-v16-macbookpro8-1-ehci-desktop"
EHCI_DESKTOP_WIFI_RANGE_VERSION = "ram-usb-v17-macbookpro8-1-ehci-desktop"
EHCI_DESKTOP_WIFI_STARTUP_VERSION = "ram-usb-v18-macbookpro8-1-ehci-desktop"
EHCI_DESKTOP_GESTURE_VERSION = "ram-usb-v19-macbookpro8-1-ehci-desktop"
EHCI_DESKTOP_CURSOR_VERSION = "ram-usb-v20-macbookpro8-1-ehci-desktop"
EHCI_DESKTOP_CURSOR_CHECKLIST = b"""MacBook cursor settings trial

Keep the flash drive connected. Open Settings from the dock.
Scroll below the trackpad controls to Cursor shape and Cursor scale.

First boot
Confirm the default cursor is an outlined arrow.
Choose Triangle, then set Cursor scale to 150%. Watch each change.
Choose Crosshair and set Cursor scale to 200%. Watch each change.
Wait for Preferences ready before exiting.

Second boot
Check that the cursor is already a large crosshair.
Check that Settings shows Crosshair and 200%. Leave both selected.

Use SrvrOS > Return to console, or Control+Option+Escape, to finish.
Wait for Ubuntu to return. Report anything that did not match.
"""
EHCI_DESKTOP_WIFI_VERSIONS = (EHCI_DESKTOP_WIFI_VERSION, EHCI_DESKTOP_WIFI_LOSS_VERSION,
                             EHCI_DESKTOP_WIFI_GAP_VERSION, EHCI_DESKTOP_WIFI_RANGE_VERSION, EHCI_DESKTOP_WIFI_STARTUP_VERSION)
EHCI_BCM4331_PRIVATE = (EHCI_BCM4331_DHCP, EHCI_BCM4331_RECONNECT, *EHCI_DESKTOP_WIFI_VERSIONS)
EHCI_DESKTOP_RE = re.compile(r"ram-usb-v(?:[1-9]|1[0-9]|20)-macbookpro8-1-ehci-desktop-log-([0-9a-f]{8})(?:-run-[0-9a-f]{16})?")
EHCI_DESKTOP_FILES = ("fat/bin/deskd", "fat/bin/desktools", "fat/bin/deskclient", "fat/bin/deskfs",
                      "fat/share/Trackpad trial.txt")
EHCI_DESKTOP_ETHERNET_FILES = (*EHCI_DESKTOP_FILES[:-1], "fat/share/Ethernet trial.txt")
EHCI_DESKTOP_WIFI_FILES = (*EHCI_DESKTOP_FILES[:-1], "fat/share/Wi-Fi trial.txt")
EHCI_DESKTOP_WIFI_CHECKLIST = b"""MacBookPro8,1 Wi-Fi Settings trial

Leave the USB flash drive attached.
Open Settings from the dock and click Wi-Fi.
Select Demers2.4 and click Connect. Wait for Connected.
Click Disconnect and wait for Disconnected.
Select Demers2.4 again and click Connect. Wait for Connected.

Press Ctrl-Alt-Esc to save the final report and return to Ubuntu.
Use the same keyboard shortcut to finish if a step fails.
"""
EHCI_DESKTOP_WIFI_LOSS_CHECKLIST = b"""MacBookPro8,1 Wi-Fi signal-loss trial

Leave Ethernet and the USB flash drive attached.
Open Settings from the dock, then open Wi-Fi.
Select Demers2.4 and click Connect. Wait for Connected.
Wait five more seconds. Use a separate device to turn off
the Demers2.4 radio at the router or access point.
After about 15 seconds, turn that radio back on.
Leave the SrvrOS connection alone throughout both steps.
Wait 30 seconds after restoring the radio, then press Ctrl-Alt-Esc.
This saves the result and returns to Ubuntu.
If a step fails, restore the radio first and use the same shortcut.
"""
EHCI_DESKTOP_WIFI_GAP_CHECKLIST = b"""MacBookPro8,1 automatic Wi-Fi interruption trial

Leave Ethernet and the USB flash drive attached.
SrvrOS will connect to Demers2.4 automatically.
The driver will briefly drop incoming frames, then resume
reception and verify traffic through the same connection.

Leave the desktop and router alone. In about 90 seconds
SrvrOS will save the final report and return to Ubuntu.
"""
EHCI_DESKTOP_WIFI_RANGE_CHECKLIST = b"""MacBookPro8,1 out-of-range Wi-Fi trial

Start at your usual spot. Wait for the desktop to say Move.
Unplug Ethernet and power as needed. Keep USB attached and the lid open.
Walk out of range and wait for Signal lost. Stay for the return prompt.
Bring the MacBook back to its starting spot and reconnect Ethernet.
Leave Settings alone. The desktop tests recovery and saves both reports.

The trial returns to Ubuntu automatically. If you cannot complete
the move within five minutes, return to your starting spot first.
Press Ctrl-Alt-Esc to finish early.
"""
EHCI_DESKTOP_WIFI_STARTUP_CHECKLIST = b"""MacBookPro8,1 automatic Wi-Fi startup check

Leave the flash drive attached.
SrvrOS will start the BCM4331, connect to Demers2.4,
and verify gateway traffic. No input is needed.
The desktop will save both reports and return to Ubuntu.
"""
EHCI_DESKTOP_WIRED_CHECKLISTS = {
    "connected": b"""MacBookPro8,1 wired Ethernet startup

Leave Ethernet and the USB flash drive connected.
The desktop will acquire DHCP and check gateway traffic for about 20 seconds.
Both reports will save to USB and the machine will return to Ubuntu.
Press Ctrl-Alt-Esc to end early.
""",
    "disconnected": b"""MacBookPro8,1 wired Ethernet startup and cable cycles

Start with Ethernet unplugged and the USB flash drive attached.
Wait for the Connect prompt, then connect Ethernet.
Follow the desktop messages through three unplug and reconnect cycles.
Each connected phase checks gateway traffic for about 20 seconds.
Leave Ethernet connected after the final reconnect and keep USB attached.
Both reports will save to USB and the machine will return to Ubuntu.
Press Ctrl-Alt-Esc to end early.
""",
}


def ehci_desktop_wired_start(version):
    return next((start for start, prefix in EHCI_DESKTOP_WIRED_VERSIONS.items() if version.startswith(prefix)), None)


EHCI_DESKTOP_ETHERNET_CHECKLIST = b"""MacBookPro8,1 wired Ethernet trial

Start with the Ethernet cable and USB flash drive connected.
Wait for the desktop status message before changing the cable.

When prompted, unplug only the Ethernet cable.
Wait for the reconnect prompt, then reconnect Ethernet.
Leave the USB flash drive attached throughout.

The trial checks DHCP and gateway traffic before and after.
It saves both reports and returns to Ubuntu automatically.
Ctrl-Alt-Esc ends the trial early and saves diagnostics.
"""
EHCI_DESKTOP_V1_CHECKLIST = b"""Built-in trackpad trial

Move the pointer across the window and back using one finger.
Check that it moves horizontally and vertically.
If the pointer pauses on first touch, keep moving briefly.

Physically click this window's maximize button, then click it
again to restore the window. Lift your finger between clicks.

Click SrvrOS at the top left and choose Return to console.
Leave the flash drive connected for the report and restart.
The trial will end after 90 seconds if you cannot finish.
"""
EHCI_DESKTOP_V2_CHECKLIST = b"""Built-in keyboard and trackpad trial

Move the pointer across the window with the built-in trackpad.
Check that it moves horizontally and vertically.

In Text, press Control+F on the built-in keyboard.
Type Ehci-42 and check that it appears in the Find field.
Press Escape to close Find.

Click this window's maximize button with the trackpad.
Lift your finger, then click again to restore the window.

Click SrvrOS at the top left and choose Return to console.
Leave the flash drive connected for the report and restart.
The trial will end after 90 seconds if you cannot finish.
"""
EHCI_DESKTOP_CHECKLIST = b"""Built-in keyboard and trackpad trial

Move the pointer horizontally and vertically with the trackpad.

Press Control+F in Text and type Ehci-42 on the built-in keyboard.
Check that it appears in Find, then press Escape to close Find.

With the trackpad, click maximize, lift, then click again to restore.
Click SrvrOS at the top left and choose Return to console.

If the pointer fails, press Control+Alt+Escape to finish the trial.
If neither input works, wait 90 seconds for the automatic exit.
Leave the flash drive connected for the reports and restart.
"""
PRO81_SCROLL_ROWS = b"".join(f"Scroll row {row:02d}   |   Check for clean edges while moving.\n".encode() for row in range(1, 49))
PRO81_PRESENT_V1_CHECKLIST = b"""MacBook Pro display test | Two passes

PASS 1   Drag, scroll and redraw
1. Drag this window by the title bar for about 10 seconds.
   Move side to side. Watch for broken edges, trails or stalls.
2. Scroll down with two fingers, then back up.
3. Click maximize, then restore the window.
4. Choose SrvrOS > Return to console. Text will reopen.

PASS 2   Check the reopened desktop
Drag Text again, then choose SrvrOS > Return to console.
The test saves both reports and returns to Ubuntu.

Leave USB connected and the lid open. Each pass allows 150 seconds.
Control+Alt+Escape exits early. If frozen for three minutes,
photograph the screen and restart manually.

""" + PRO81_SCROLL_ROWS
PRO81_PRESENT_CHECKLIST = b"""MacBook Pro display test | Two passes

PASS 1   Drag, scroll and redraw
1. Drag this window by the title bar for about 10 seconds.
   Move side to side. Watch for broken edges, trails or stalls.
2. Snap at the top. Drag the title up into the menu and back
   down without letting go. Check that Text follows you back.
3. Scroll down and back with two fingers for about 30 seconds.
4. Click maximize, then restore the window.
5. Choose SrvrOS > Return to console. Text will reopen.

PASS 2   Check the reopened desktop
Drag Text again, then choose SrvrOS > Return to console.
The test saves both reports and returns to Ubuntu.

Leave USB connected and the lid open. Each pass allows 150 seconds.
Control+Alt+Escape exits early. If frozen for three minutes,
photograph the screen and restart manually.

""" + PRO81_SCROLL_ROWS
EHCI_DESKTOP_GESTURE_CHECKLIST = b"""Built-in trackpad scroll and drag

Point inside this Text page. Slide two fingers down, then up.
Check that the page moves both ways while the pointer stays put.
Scroll down far enough to see the numbered rows, then back here.

Press and hold on the title bar with one finger. Move it, then release.
Repeat: press and hold with one finger, then add a second finger to steer.
Hold the first finger still and keep it pressed until the window moves.
Lift the steering finger and release the click. The window should stop.

Press Control+F, type Ehci-42, then press Escape.
Click maximize, lift, then click again to restore Text.
Click SrvrOS at the top left and choose Return to console.

If the pointer fails, press Control+Alt+Escape or wait for automatic exit.
Leave the flash drive attached until Ubuntu returns.

Scroll target
""" + b"".join(f"Scroll row {row:02d}\n".encode() for row in range(1, 49))
EHCI_LID_DESKTOP_CHECKLIST = b"""MacBook desktop lid trial

When this checklist is visible, close the lid. Keep AC and USB attached.
Wait 25 seconds, then reopen the lid. This Text window should still be open.

Move the pointer horizontally and vertically using the built-in trackpad.
Press Control+F, type Ehci-42, then press Escape to close Find.
Click maximize, lift, then click again to restore the Text window.
Click SrvrOS at the top left and choose Return to console.

If the pointer fails, press Control+Alt+Escape to finish.
If the display or both inputs fail, allow 90 seconds for automatic exit.
Leave the flash drive attached until Ubuntu returns.
"""
EHCI_LID_REGULAR_V1_CHECKLIST = b"""MacBook regular desktop lid sleep

Keep the charger and USB attached. Leave this Text window open.
Close the lid for 25 seconds, reopen it, and check that Text returns.
When the desktop says Awake, repeat the close and reopen once more.

After the second wake, move the pointer horizontally and vertically.
Press Control+F, type Ehci-42, then press Escape to close Find.
Click maximize, lift, then click again to restore this Text window.
Click SrvrOS at the top left and choose Return to console.

If the pointer fails, press Control+Alt+Escape to finish.
Allow 90 seconds for automatic exit after the second wake.
Leave the flash drive attached until Ubuntu returns.
"""
EHCI_LID_REGULAR_V2_CHECKLIST = b"""MacBook regular desktop lid sleep

Keep AC, Ethernet and USB attached. Leave the SD slot empty.
Leave Text open. Wait 8 seconds, close the lid for 25s, then reopen.
When Awake appears, move Text. Wait 8 seconds and repeat once.

After the second wake, move the pointer horizontally and vertically.
Press Control+F, type Ehci-42, then press Escape to close Find.
Click maximize, lift, then click again to restore this Text window.
Click SrvrOS at the top left and choose Return to console.

If the pointer fails, press Control+Alt+Escape to finish.
Allow 90 seconds for automatic exit after the second wake.
Leave the flash drive attached until Ubuntu returns.
"""
EHCI_LID_REGULAR_CHECKLIST = b"""MacBook desktop sleep and speaker check

Keep AC, Ethernet and USB attached. Leave the SD slot empty.
Leave Text open. Wait 8 seconds, close the lid for 25s, then reopen.
Listen for speaker cues at 25% after each wake. Wait 8 seconds.
At Awake 1 of 2, move Text and repeat the 25-second close once.

At Awake 2 of 2, move the pointer left, right, up and down.
Press Control+F, type Ehci-42, then press Escape to close Find.
Click maximize, lift, then click again to restore this Text window.
Click SrvrOS at the top left and choose Return to console.

If the pointer fails, press Control+Alt+Escape to finish.
Allow 90 seconds for automatic exit after the second wake.
Leave the flash drive attached until Ubuntu returns.
"""
EHCI_LID_WIRED_CHECKLIST = b"""MacBook lid sleep with Ethernet

Keep the Ethernet cable, charger and flash drive attached.
Leave this Text window open. Wait 10 seconds for the first lease.
Close the lid for 25 seconds, reopen it, and check that Text returns.
When the desktop says Awake, wait 10 seconds before repeating once.

After the second wake, wait 10 seconds for Ethernet to reconnect.
Move the pointer horizontally and vertically. Press Control+F,
type Ehci-42, then press Escape to close Find. Click maximize,
lift, then click again to restore this Text window.
Click SrvrOS at the top left and choose Return to console.

If the pointer fails, press Control+Alt+Escape to finish.
Leave the flash drive attached until Ubuntu returns.
"""
EHCI_LID_WIFI_CHECKLIST = b"""MacBook lid sleep with Demers2.4 Wi-Fi

Keep the charger and flash drive attached. Leave this Text window open.
Wait for the Wi-Fi ready notice. Close the lid for 25 seconds, then reopen it.
After the first wake, use Control+F in Text and type Ehci-41.
Press Escape to close Find. Wait for the Wi-Fi restored notice.
Close the lid for 25 seconds a second time, then reopen it.

After the second wake, use Control+F in Text and type Ehci-42.
Press Escape to close Find. Wait for the Wi-Fi restored notice.
Move the pointer both ways, then click maximize and click again to restore.
Click SrvrOS at the top left and choose Return to console.

If the pointer fails, press Control+Alt+Escape to finish.
Leave the flash drive attached until Ubuntu returns.
"""
EHCI_LID_WIFI_SETTINGS_CHECKLIST = EHCI_LID_WIFI_CHECKLIST.replace(
    b"Wait for the Wi-Fi ready notice.", b"Open Settings from the dock and click Wi-Fi. Select Demers2.4 and click Connect.\n"
    b"Return to Text and wait for the Wi-Fi ready notice.")
EHCI_LID_DESKTOP_CHECKLISTS = {
    "-desktop": EHCI_LID_DESKTOP_CHECKLIST,
    "-regular": EHCI_LID_REGULAR_CHECKLIST,
    "-regular-wired": EHCI_LID_WIRED_CHECKLIST,
    "-regular-wifi": EHCI_LID_WIFI_CHECKLIST,
    "-regular-wifi-settings": EHCI_LID_WIFI_SETTINGS_CHECKLIST,
}
EHCI_DESKTOP_FILE_V4_CHECKLIST = b"""Flash-drive document trial

With the trackpad, click maximize, then click again to restore.
In Text, press Control+End and type Ehci-42 on the last line.
Press Control+S and wait for Saved and verified on disk.
Press Control+L, then Return to reopen this same file.
Check for Document opened, then use Control+End to check Ehci-42.

Click SrvrOS at the top left and choose Return to console.
If the pointer fails, press Control+Alt+Escape or wait 90 seconds.
Keep the flash drive connected until Ubuntu returns.

Verification text goes here:
"""
EHCI_DESKTOP_FILE_CHECKLIST = b"""Flash-drive document trial

With the trackpad, click maximize, then click again to restore.
Click the blank line below Verification text and type Ehci-42.
Press Control+S and wait for Saved and verified on disk.
Press Control+L, then Return to reopen this same file.
Check for Document opened and look for Ehci-42 on the last line.

Click SrvrOS at the top left and choose Return to console.
If the pointer fails, press Control+Alt+Escape or wait 90 seconds.
Keep the flash drive connected until Ubuntu returns.

Verification text goes here:
"""
EHCI_DESKTOP_BRIGHTNESS_CHECKLIST = b"""MacBook display brightness trial

1. Click maximize, then click again to restore this window.
2. In Text, press Control+F, type Ehci-42, then press Escape.
3. Open Settings from the SrvrOS menu at the top left.
4. In Settings, scroll down to Display brightness.
   Drag the slider to about 35%, then about 75%.
   Watch the panel dim and brighten. Note what you see.
   If it says unavailable, return to console to save the report.
5. Click SrvrOS and choose Return to console.
   If the pointer fails, press Control+Alt+Escape or wait 150 seconds.
   Keep the flash drive connected until Ubuntu returns.
"""
EHCI_DESKTOP_AUDIO_V7_CHECKLIST = b"""MacBook built-in speaker trial

1. Keep headphones unplugged.
2. Click maximize, then click again to restore this window.
3. In Text, press Control+F, type Ehci-42, then press Escape.
4. Open Settings from the SrvrOS menu at the top left.
5. Scroll down past Display brightness to Sound.
   At 25% volume, click Test sound and wait three seconds.
   Listen for three short tones: left, right, then both.
   If needed, try again at 40%. Note which tones you heard.
6. Click SrvrOS and choose Return to console to save the report.
   If the pointer fails, press Control+Alt+Escape or wait 150 seconds.
   Keep the flash drive connected until Ubuntu returns.
"""
EHCI_DESKTOP_AUDIO_CHECKLIST = EHCI_DESKTOP_AUDIO_V7_CHECKLIST.replace(
    b"wait three seconds.\n   Listen for three short tones: left, right, then both.",
    b"wait four seconds.\n   Listen for a low tone on the left, a middle tone on the right,\n   and a high tone on both sides.")
EHCI_TRIAL_MODES = {
    EHCI_TRIAL_VERSION: "split-trial",
    EHCI_KEYBOARD_VERSION: "keyboard-trial",
    EHCI_MONITOR_VERSION: "keyboard-monitor",
    EHCI_TRACKPAD_VERSION: "trackpad-trial",
}
EHCI_TRIAL_VERSIONS = tuple(EHCI_TRIAL_MODES)
# The trial stops before userspace. An empty tar needs only two zero blocks.
EHCI_TRIAL_INITRAMFS = bytes(1024)
CONFIG_VERSIONS = ("ram-usb-v2", "ram-usb-v3-inputdiag", CONFIG_VERSION, DIAGNOSTIC_VERSION)
EDP_CONFIGS = ("ram-usb-v1-intel-edp-baseline-", "ram-usb-v1-intel-edp-cycle-", "ram-usb-v1-intel-edp-flr-preflight-",
               "ram-usb-v1-intel-edp-dark-well-", "ram-usb-v1-intel-edp-pci-hold-",
               "ram-usb-v1-intel-edp-dark-pwm-", "ram-usb-v1-intel-edp-dark-pps-",
               "ram-usb-v1-intel-edp-span-handoff-")
PEER_EDP_MODES = ("peer-dma", "peer-preflight", "peer-identity", "peer-scanout", "peer-gfx-drain", "peer-rc6", "peer-display-bars", "peer-bars-drain", "peer-io-decode", "peer-fresh-range", "peer-frame", "peer-color", "peer-order", "peer-mask", "peer-signals", "peer-trace", "peer-watch", "peer-owner", "peer-bar", "peer-plan", "peer-shadow", "peer-route", "peer-retire", "peer-isolate", "peer-split", "peer-mailbox", "peer-proxy", "peer-surface", "peer-fenced-drain", "peer-upper-drain")
RELEASE_RE = re.compile(r"[0-9a-f]{16}")
AUTOTEST_RE = re.compile(r"ram-usb-v[5689]-autotest-([0-9a-f]{8})-([0-9a-f]{16})")
# Numbered v14 runs change the release and receipt name only. Keep
# group 1 as the volume for the boot recipe and the VM refusal check.
AIR62_SSD_RE = re.compile(
    r"ram-usb-(?:v(?:[1-9]|1[0-9]|2[0-9])-air62-ssd|v1[46]-air62-ssd-run-(?:[2-9]|[1-9][0-9]))-([0-9a-f]{8})")
AIR72_SSD_RE = re.compile(r"ram-usb-v1-air72-ssd-(?P<write>write-)?(?P<volume>[0-9a-f]{8})")
AIR61_SSD_RE = re.compile(r"ram-usb-v[1-5]-air61-ssd-([0-9a-f]{8})")
AIR61_WORK_RE = re.compile(r"ram-usb-v1-air61-work-([0-9a-f]{8})-([0-9a-f]{128})")
EMPTY_INITRAMFS = bytes(1024)
WORKSPACE_RE = re.compile(r"ram-usb-v7-workspace-([0-9a-f]{8})")
AIR72_PEER = "ram-usb-v1-ap-owner-air72-laptop-probe-0ef50236-auto-return"
LAPTOP_PROBE_RE = re.compile(r"ram-usb-(?:wifi-fw-v(?:[1-9]|10|11|12|13|14|15|16|17|18|19|20|21|22|23|24|25|26|27|28|29|30|31|32|33|34|35|36|37|38|39|40|41|42|43|44|45|46|47|48|49|50|51|52|53|54|55|56|57|58|59|60|61|62|63|64|65|66|67|68|69|70|71|72|73|74|75|76|77|78|79|80|81|82|83|84|85|86|87|88|89|90|91|92|93|94|95|96|97|98|99|100|101|102|103|104|105|106|107|108|109|110|111|112|113|114|115|116|117|118|119|120|121|122|123|124|125|126|127|128|129|130|131|132|133|134|135|136|137|138|139|140|141|142|143|144|145|146|147|148|149|150|151|152|153|154|155|156)|wifi-cal-v1|rtl8188cu-v[123456]|rtl8822bu-v(?:[123456789]|10)|v(?:1-intel-stolen|2-intel-stolen|3-intel-stolen|4-intel-stolen|5-intel-stolen|6-intel-stolen|7-intel-stolen|8-intel-stolen|9-intel-stolen|10-intel-stolen|11-intel-stolen|12-intel-stolen|13-intel-stolen|14-intel-stolen|15-intel-stolen|16-intel-stolen|1-intel-memory-fixture|1-intel-memory|1-intel-paired-shutdown|1-intel-gt-bootstrap(?:-(?:seconds|practical|memory|arena|context|range|primary|aux|ring-check|entry-check|wake-check(?:-rc6-idle|-vcs1(?:-c3|-rtc|-depth|-wpulse|-hreset|-hwake|-widget|-vendor|-transfer|-d3idle|-d3hot|-preack|-crst|-restart|-routes|-codec|-bcs|-pch|-c7s)?)?|handoff|progress(?:-desktop(?:-input(?:-paced)?)?)?|present|scanout|flush(?:-rc6-(?:ggtt|drain))?))?|1-intel-command-ownership|1-intel-command-memory|1-intel-ggtt-invalidate|2-intel-ggtt-invalidate|3-intel-ggtt-invalidate|1-intel-vtd-drain|1-intel-source-audit|1-intel-source-engines|1-intel-source-requester|1-intel-startup-transfer|1-intel-startup-buffers|1-intel-startup-source|1-intel-nonzero-source|1-intel-nonzero-reset|1-intel-entry-requester|1-intel-ring-reset|1-intel-ring-entry|1-intel-ring-transition|1-intel-joint-admit|1-intel-gpu-hold|1-intel-joint|1-intel-rehold|1-intel-held-interval|1-intel-held-reset|1-intel-held-requester|1-intel-requester|1-intel-engine-prepare|1-intel-takeover|1-intel-bcs-shutdown|1-intel-shutdown|1-intel-bcs-reset|1-intel-reset-ready|1-intel-completion|1-intel-readers|1-intel-hda-lease|1-intel-hda-owner|1-intel-hda|1-intel-blitter|1-intel-engines|1-intel-wake|1-intel-gt-firmware|1-intel-gt-preflight|1-intel-handoff|1-intel-window|1-intel-cache|1-intel-dma|1-intel-lifetime-fixture|2-intel-lifetime-fixture|1-intel-lifetime|1-intel-edp-baseline|1-intel-edp-cycle|1-intel-edp-flr-preflight|1-intel-edp-dark-well|1-intel-edp-pci-hold|1-intel-edp-dark-pwm|1-intel-edp-dark-pps|1-intel-edp-span-handoff(?:-drain|-flip|-peer-dma|-peer-preflight|-peer-identity|-peer-scanout|-peer-gfx-drain|-peer-rc6|-peer-display-bars|-peer-bars-drain|-peer-io-decode|-peer-fresh-range|-peer-frame|-peer-color|-peer-order|-peer-mask|-peer-signals|-peer-trace|-peer-watch|-peer-owner|-peer-bar|-peer-plan|-peer-shadow|-peer-route|-peer-retire|-peer-isolate|-peer-split|-peer-mailbox|-peer-proxy|-peer-surface|-peer-fenced-drain|-peer-upper-drain)?|1-intel-backing|1-intel-display|1-audio-listen|1-hfw|2-hfw|3-hfw|4-hfw|5-hfw|6-hfw|7-hfw|8-hfw|1-hsw|2-hsw|3-hsw|4-hsw|5-hsw|6-hsw|7-hsw|8-hsw|9-hsw|10-hsw|11-hsw|12-hsw|13-hsw|14-hsw|15-hsw|16-hsw|16-hsw-stationary|16-hsw-stationary-three|17-hsw|18-hsw|19-hsw|20-hsw|21-hsw|1-air71-battery|1-air71-smbus|1-air71-ac|1-air71-monitor|1-air71-home-ac|1-air71-power|1-ap-timer|1-ap-single|1-ap-cycles|1-ap-allidle|1-ap-owner|1-ap-owner-air72|1-ap-c3|1-ap-package|1-ap-platform|1-posix|1-storage-only|2-storage-only|3-storage-only|1-storage-wait|1-mwait|1-mwait-c3|19|23|24|25|26|27|28|31|32|33|34|35|36|38|39|40|41|42|43|44|45|46|47|48|49|51|52|60|61|62|63|64|65|66|67|68|69))-laptop-probe-([0-9a-f]{8})(-auto-return)?")

DESKTOP_RE = re.compile(r"ram-usb-v(?:17|18|20|21|22|29|30|31|36|37|53|54|55|56|57|58|59|70|71|72|73|74|75|76|77|78|79|80|81|82|1-telemetry|1-pro121-power|1-pro121-brightness|1-pro121-audio|1-pro121-wifi-inventory|1-pro121-wifi-layout|1-pro121-wifi-halted|1-pro121-wifi-start|1-pro121-wifi-copy|1-pro121-wifi-rings|1-pro121-wifi-control|1-pro121-wifi-isolation|1-pro121-wifi-requesters|1-pro121-wifi-engines|1-pro121-display|1-pro121-ggtt|1-pro121-fences|1-pro121-home|1-pro121-events|1-pro121-keys|1-pro121-illumination|1-pro121-auto|1-pro121-wake|1-pro121-private|1-retina|1-retina-pro112-interactive(?:-home(?:-unified)?)?|1-retina-pro112-apps|1-retina-pro112-forced|1-retina-pro112-live|1-retina-pro112-present|1-retina-pro112-broker|1-retina-pro112-composite|1-retina-pro112-immediate|1-retina-pro112-startup|1-retina-pro112-motion|1-retina-pro112-dual|1-retina-pro112-pair|1-retina-pro112-flip|1-retina-pro112-rehearse|1-retina-pro112-park|1-retina-pro112-wake|1-retina-pro112-series|1-retina-pro112-sample|1-retina-shot|1-sound|1-capture-write-air61|1-capture-write-air72)-desktop-([0-9a-f]{8})")
TRACKPAD_RE = re.compile(r"ram-usb-v(?:10|11|12|13|14|15|16|50|150|151|152|153|154|155|156)-trackpad-([0-9a-f]{8})-([0-9a-f]{16})")


PRO121_WAKE_LOADER = "333f7a69379b1f47e019be215885cdc078b9edd6e9255cbe2f706d6c5ec0ef06"

def digest(path):
    with path.open("rb") as stream:
        return hashlib.file_digest(stream, "sha256").hexdigest()


def air62_ssd_version(revision, volume, run=None):
    if not isinstance(volume, str) or not re.fullmatch(r"[0-9a-f]{8}", volume):
        raise ValueError("Invalid Air6,2 SSD probe volume")
    if run is not None and (revision not in (14, 16) or type(run) is not int or not 2 <= run <= 99):
        raise ValueError("Air6,2 SSD repeat runs require the automatic regular desktop and run 2 through 99")
    suffix = "" if run is None else f"-run-{run}"
    return f"ram-usb-v{revision}-air62-ssd{suffix}-{volume}"


def release_id(hashes, version=CONFIG_VERSION, *, source=None):
    # Configuration version is included so a command-line change creates a new release.
    key = version + "\n" + json.dumps(hashes, sort_keys=True)
    if source is not None:
        if not isinstance(source, str) or not re.fullmatch(r"[0-9a-f]{40}", source):
            raise ValueError("Invalid boot payload source binding")
        key += "\nsource=" + source
    return hashlib.sha256(key.encode()).hexdigest()[:16]


AIR61_HOME_RE = re.compile(r"ram-usb-v[1234567]-air61-home-([0-9a-f]{8})")


def pro112_wifi_home():
    return pro112_desktop_host() and pro112_wifi_enabled()


def air61_desktop_host():
    try:
        dmi = Path("/sys/class/dmi/id")
        return ((dmi / "product_name").read_text().strip() == "MacBookAir6,1" and
                (dmi / "board_name").read_text().strip() == "Mac-35C1E88140C3E6CF")
    except OSError:
        return False


AIR72_HOME_GUIDE = b"""MacBook Air hardware check
Keep the charger and workspace USB connected.

1. Open Wi-Fi in the top bar. Once connected, close its window.
2. Screen brightness: press F2, then F1.
3. Keyboard light: press F5, F6, F5. Pause between keys.
4. Volume: F11, F12. Press F10 twice to mute and unmute.
5. Open Settings from the dock. Choose Devices (or Gear).
   Scroll down. At low volume, click Test sound.
   If available, try headphones too, then unplug them.
6. Scroll to Power and sensors. Check CPU, fan and battery.
7. Browse a spare USB drive in Files. Eject it before removal.
   If handy, try a USB mouse, wheel and keyboard.
8. Leave Wi-Fi on. Choose SrvrOS > Return to console.
"""


AIR72_USB_GUIDE = b"""USB hub and drive check
Keep AC, the workspace drive and its hub connected.
If unsure which hub is safe, skip steps 3 and 4.

1. Open Files. Use Next to check all three USB drives.
   Open each in turn. Empty folders are OK.
2. Note the USB numbers. Leave files unchanged.
3. Eject all three. Wait for Safe to remove on each.
   If any drive is missing or busy, skip to step 5.
4. Unplug ONLY the hub without the workspace drive.
   Plug it back in. Wait for two new USB numbers.
   Browse both in Files, then eject each safely.
5. Leave Wi-Fi on. Choose SrvrOS > Return to console.
   Sign in to Ubuntu and report what you saw.
"""


AIR72_USB_WRITE_GUIDE = b"""USB write check - keep all drives and AC connected
SrvrOS tests all three spares automatically.
It creates %s on each, remounts it
and checks the contents. FAT12 uses sector
readback if flush is unavailable. Keep power on.

1. Wait 30 seconds. Leave Wi-Fi on.
2. Optional: open Files and look for the new file
   on each USB drive. Use Next to switch drives.
   Close Files. Do not unplug anything.
3. Choose SrvrOS > Return to console. This closes
   the drives and restarts the Mac.
4. Sign in to Ubuntu and tell me you're back.
"""


def usb_write_request(filename, targets):
    """Pack three local (volume ID, disk sectors, view sectors) triples."""
    if not re.fullmatch(rb"SR[0-9A-F]{6}\.TXT",filename) or len(targets)!=3:
        raise ValueError("Invalid USB write trial name or volume count")
    if len({t[0] for t in targets})!=3:
        raise ValueError("USB write trial requires distinct volume IDs")
    request=filename
    for i,(serial,disk,view) in enumerate(targets):
        if not (0<serial<2**32 and 0<view<=disk<2**32 and
                (view==disk if i==0 else view+2048<=disk)):
            raise ValueError("Invalid USB write trial layout")
        request+=struct.pack("<III",serial,disk,view)
    return request


AIR72_USB_FOUR_GUIDE = b"""USB check - keep AC, all drives and hubs connected
SrvrOS automatically tests four partitions on
one spare drive. It writes %s to each,
flushes, remounts and verifies the contents.

1. Leave Wi-Fi on. Do not open Files or unplug
   anything. Allow a minute for the test.
2. Choose SrvrOS > Return to console. This saves
   the log, closes the drives and restarts the Mac.
3. Sign in to Ubuntu and report your return.
"""


def usb_four_request(filename, sectors, ids):
    """FAT16 serial and ext2/3/4 UUIDs in on-disk byte order."""
    if (not re.fullmatch(rb"SR[0-9A-F]{6}\.TXT", filename) or
            not 2048+4*65536 <= sectors < 2**32 or
            [len(x) for x in ids] != [4,16,16,16] or len(set(ids))!=4 or
            not all(any(x) for x in ids)):
        raise ValueError("Invalid partitioned USB trial identity")
    return filename + struct.pack("<4sI", b"USR4", sectors) + b"".join(ids)


def add_usb_write_trial(path, request):
    if len(request)==72:
        expected=usb_four_request(request[:12], struct.unpack_from("<I",request,16)[0],
                                  [request[20:24],request[24:40],request[40:56],request[56:]])
        guide=AIR72_USB_FOUR_GUIDE
    elif len(request)==48:
        expected=usb_write_request(request[:12], list(struct.iter_unpack("<III",request[12:])))
        guide=AIR72_USB_WRITE_GUIDE
    else:
        raise ValueError("Invalid USB write trial request size")
    if request!=expected:
        raise ValueError("Invalid USB write trial request")
    add_home_guide(path,guide % request[:12])
    with tarfile.open(path,"a",format=tarfile.USTAR_FORMAT) as image:
        entry=tarfile.TarInfo("cfg/usb-write-trial.bin")
        if any(Path(item.name)==Path(entry.name) for item in image):
            raise ValueError("Duplicate USB write trial")
        entry.mode=0o400
        entry.size=len(request)
        image.addfile(entry,io.BytesIO(request))


AIR61_HOME_GUIDE = b"""Air6,1 Home check - leave the USB drive connected
SECOND BOOT ONLY: Stay on AC. Check Sand and Graphite in
Settings without changing them. Check Wi-Fi and the screenshot.
After 45 seconds, Ctrl+Alt+Esc. Skip the steps below.

FIRST BOOT
1. On AC check Wi-Fi. F1 then F2, leave screen above half.
   F5, wait 2 seconds, F6 to full. Try the keyboard slider.
2. Settings > Appearance > Accent color: Graphite.
   Wallpaper: select Sand. Leave both set.
   Close private windows. Cmd+Shift+3 saves a screenshot on USB.
3. Unplug AC. With Wi-Fi linked, press Ctrl+Alt+G once. Drag a
   window, scroll and test sound at low volume while Pinging.
   Look for watts then estimated time beside the battery percent.
4. After Ping OK or 90 seconds, leave the laptop untouched for
   75 seconds. Move the pointer to restore, then reconnect AC.
5. Check Wi-Fi and your screenshot in Home/Screenshots. Close
   apps. Ctrl+Alt+Esc returns to Ubuntu. Report any save errors.
"""


AIR72_LID_GUIDE = b"""MacBook Air   /   Quick lid check

Keep the charger and workspace USB attached.
Wait for Wi-Fi to show Connected, then close its menu.

1. Close the lid for five seconds. Open it.
2. Check this window and move the pointer.
   Wi-Fi should still show Connected.
3. Repeat steps 1 and 2 once.

If the screen stays dark, press Escape and report it.
Leave Wi-Fi connected. To finish, choose
SrvrOS > Return to console.
"""


AIR72_SLEEP_GUIDE = b"""MacBook Air connected idle
Keep the workspace USB connected. Start on AC.

1. Open Wi-Fi in the top bar. Wait for Connected.
   Close Wi-Fi. Press F5, pause, then F6.
2. Close the lid for 10 seconds. Open and check
   this window, lights and trackpad.
3. Unplug the charger. Wait until AC disappears.
   Close the lid for one minute, then reopen.
4. Reconnect the charger. Check Wi-Fi and AC.
   Try Test sound at low volume in Settings.
5. Stay connected. Choose SrvrOS > Return to console.

If dark after opening, press Esc to wake.
"""


AIR72_PREFLIGHT = "Air72-S3.readonly"
AIR72_PREFLIGHT_MODES = {"s3-preflight": AIR72_PREFLIGHT, "s3-rehearse": "Air72-S3.rehearse",
                          "s3-events": "Air72-S3.events", "s3-arm": "Air72-S3.arm",
                          "s3-xhci": "Air72-S3.xhci", "s3-state": "Air72-S3.state",
                          "s3-connect": "Air72-S3.connect",
                          "s3-reset": "Air72-S3.reset",
                          "s3-lid": "Air72-S3.lid",
                          "s3-route": "Air72-S3.route",
                          "s3-wake": "Air72-S3.wake",
                          "s3-peers": "Air72-S3.peers",
                          "s3-controller": "Air72-S3.controller", "s3-return": "Air72-S3.return",
                          "s3-entry": "Air72-S3.entry"}
AIR72_MARKERS = {Path(name): mode for mode, name in AIR72_PREFLIGHT_MODES.items()}
AIR72_GUIDES = {Path(name) for name in ("Home-check.txt", "Sleep-check.txt", "Home-ssd-check",
                                      "Home-ssd-rw", "Home-ssd-files", "cfg/usb-write-trial.bin")}


def air72_preflight_mode(path):
    with tarfile.open(path, "r:") as image:
        entries = [x for x in image if Path(x.name) in AIR72_MARKERS]
        if not entries:
            return None
        item = entries[0]
        if (len(entries) != 1 or not item.isfile() or item.mode != 0o444 or item.size != 1
                or image.extractfile(item).read() != b"1"
                or any(Path(x.name) in AIR72_GUIDES for x in image)):
            raise ValueError("Invalid Air7,2 preflight marker")
        return AIR72_MARKERS[Path(item.name)]


def has_air72_preflight(path):
    return air72_preflight_mode(path) is not None


def add_air72_preflight(path, mode="s3-preflight"):
    with tarfile.open(path, "a", format=tarfile.USTAR_FORMAT) as image:
        if any(Path(x.name) in AIR72_MARKERS or Path(x.name) in AIR72_GUIDES for x in image):
            raise ValueError("Conflicting Air7,2 profile")
        marker = tarfile.TarInfo(AIR72_PREFLIGHT_MODES[mode])
        marker.size = 1
        marker.mode = 0o444
        image.addfile(marker, io.BytesIO(b"1"))


def add_air72_home_guide(path, *, sleep=False):
    """Place the attended instructions only in this release's RAM image."""
    add_home_guide(path, AIR72_SLEEP_GUIDE if sleep else AIR72_HOME_GUIDE, sleep=sleep)


def add_home_guide(path, content, name="Home-check.txt", *, sleep=False):
    """Keep the sleep rehearsal separate from Home and storage trials."""
    if sleep:
        name = "Sleep-check.txt"
    with tarfile.open(path, "a", format=tarfile.USTAR_FORMAT) as image:
        names = {Path(item.name) for item in image}
        occupied = names & AIR72_GUIDES
        # The writable mount request precedes the token in a Files trial.
        if name == "Home-ssd-files":
            occupied.discard(Path("Home-ssd-rw"))
        if not names.isdisjoint(AIR72_MARKERS) or occupied or Path(name) in names:
            raise ValueError("Home checklist already present")
        guide = tarfile.TarInfo(name)
        guide.mode = 0o444
        guide.size = len(content)
        image.addfile(guide, io.BytesIO(content))


def bcm4360_option(mode):
    if mode in AIR72_PREFLIGHT_MODES:
        return "--air72-" + mode
    return "--air-bcm4360" if mode == "attach" else "--air-bcm4360-" + mode


def air_desktop_host():
    try:
        model = Path("/sys/class/dmi/id/product_name").read_text().strip()
        return {"MacBookAir7,1": AIR71_HOME, "MacBookAir7,2": AIR_HOME}.get(model)
    except OSError:
        return None


def limine_config(release, version=CONFIG_VERSION, *, legacy_wifi_calibration=False):
    if version.startswith("ram-usb-v1-pro121-auto-"):
        base=limine_config(release,version.replace("pro121-auto-","pro121-wake-",1),
                           legacy_wifi_calibration=legacy_wifi_calibration)
        return base.replace("srvros.pro121-wake=cooperative-efi",
                            "srvros.pro121-wake=cooperative-efi srvros.pro121-cycle=auto")
    if re.fullmatch(r"ram-usb-v16-hsw-stationary-three-laptop-probe-[0-9a-f]{8}-auto-return", version):
        base = limine_config(release, version.replace("stationary-three-", "stationary-"))
        return base.replace("srvros.hsw-wake=stationary-cycle", "srvros.hsw-wake=stationary-three")
    if re.fullmatch(r"ram-usb-v16-hsw-stationary-laptop-probe-[0-9a-f]{8}-auto-return", version):
        base = limine_config(release, version.replace("hsw-stationary-", "hsw-"))
        return base.replace("srvros.hsw-wake=kernel-bit-once", "srvros.hsw-wake=stationary-cycle")
    if version.startswith("ram-usb-v1-pro121-home-"):
        if version != "ram-usb-v1-pro121-home-desktop-8adf57e0":
            raise ValueError("Pro Home requires the qualified workspace")
        base = limine_config(release, version.replace("pro121-home-", "pro121-events-", 1))
        return base.replace("srvros.desktop=trial", "srvros.desktop=pro121-home").replace(
            " srvros.pro121-wait=events", "")
    if version.startswith("ram-usb-v1-pro121-events-"):
        base=limine_config(release,version.replace("pro121-events-","pro121-keys-",1),
                           legacy_wifi_calibration=legacy_wifi_calibration)
        return base.replace("srvros.smc=pro121-keys","srvros.smc=pro121-keys srvros.pro121-wait=events")

    if version.startswith("ram-usb-v7-air61-home-") and AIR61_HOME_RE.fullmatch(version):
        base = limine_config(release, version.replace("-v7-", "-v6-", 1))
        return base.replace("srvros.air61-wifi=home", "srvros.air61-wifi=profiles")
    if version.startswith("ram-usb-v6-air61-home-") and AIR61_HOME_RE.fullmatch(version):
        base = limine_config(release, version.replace("-v6-", "-v5-", 1))
        return base.replace("srvros.air61-services=home", "srvros.air61-services=home srvros.air61-wifi=home")
    if version.startswith(("ram-usb-v3-air61-home-", "ram-usb-v4-air61-home-", "ram-usb-v5-air61-home-")) and AIR61_HOME_RE.fullmatch(version):
        base = limine_config(release, "ram-usb-v2-air61-home-" + version[-8:])
        if version.startswith("ram-usb-v5-"):
            return base.replace("srvros.hsw-wake=kernel-bit-once", "srvros.hsw-wake=home-adaptive")
        if version.startswith("ram-usb-v4-"):
            return base.replace("srvros.hsw-wake=kernel-bit-once", "srvros.hsw-wake=home-adaptive-trial")
        return base.replace("srvros.hsw-wake=kernel-bit-once", "srvros.hsw-wake=home-idle-trial")
    if air61 := AIR61_HOME_RE.fullmatch(version):
        # Share v21's admission and orderly one-shot return, without its timed client.
        base = limine_config(release, f"ram-usb-v21-hsw-laptop-probe-{air61[1]}-auto-return")
        session = "srvros.desktop=session"
        if version.startswith("ram-usb-v2-air61-home-"):
            session += " srvros.air61-services=home"
        return base.replace(" srvros.hsw-client=drag", "").replace("srvros.hsw-session=home", session)
    if version.startswith("ram-usb-wifi-fw-v156-"):
        base=limine_config(release,version.replace("v156-","v152-",1),
                           legacy_wifi_calibration=legacy_wifi_calibration)
        return base.replace("srvros.wifi-desktop-reconnect=1",
                            "srvros.wifi-desktop-reconnect=1 srvros.wifi-desktop-auto-http=1")
    if version.startswith("ram-usb-wifi-fw-v155-"):
        base=limine_config(release,version.replace("v155-","v151-",1),
                           legacy_wifi_calibration=legacy_wifi_calibration)
        return base.replace("srvros.wifi-desktop-owner=1","srvros.wifi-desktop-owner=1 srvros.wifi-desktop-active-remove=1")
    if version.startswith("ram-usb-wifi-fw-v154-"):
        base=limine_config(release,version.replace("v154-","v153-",1),
                           legacy_wifi_calibration=legacy_wifi_calibration)
        return base.replace("srvros.wifi-desktop-reattach=1","srvros.wifi-desktop-reattach=1 srvros.wifi-desktop-replug=1")
    if version.startswith("ram-usb-wifi-fw-v153-"):
        base=limine_config(release,version.replace("v153-","v151-",1),
                           legacy_wifi_calibration=legacy_wifi_calibration)
        return base.replace("srvros.wifi-desktop-owner=1","srvros.wifi-desktop-owner=1 srvros.wifi-desktop-reattach=1")
    if version.startswith("ram-usb-wifi-fw-v152-"):
        base=limine_config(release,version.replace("v152-","v151-",1),
                           legacy_wifi_calibration=legacy_wifi_calibration)
        return base.replace("srvros.wifi-desktop-owner=1","srvros.wifi-desktop-owner=1 srvros.wifi-desktop-reconnect=1")
    if version.startswith("ram-usb-wifi-fw-v151-"):
        base=limine_config(release,version.replace("v151-","v149-",1),
                           legacy_wifi_calibration=legacy_wifi_calibration)
        return base.replace(" srvros.wifi-reconnect5=1 srvros.wifi-reconnect5-http=1",
                            " srvros.wifi-desktop-owner=1 srvros.trackpad=gestures")
    if version.startswith("ram-usb-wifi-fw-v150-"):
        return limine_config(release,version.replace("v150-","v138-",1),
            legacy_wifi_calibration=legacy_wifi_calibration).replace(
            "srvros.wifi-stack5=1","srvros.wifi-stack5=1 srvros.wifi-desktop-owner=1 srvros.trackpad=gestures")
    if version.startswith("ram-usb-wifi-fw-v149-"):
        return limine_config(release,version.replace("v149-","v148-",1),
            legacy_wifi_calibration=legacy_wifi_calibration).replace(
            "srvros.wifi-survey5=1","srvros.wifi-survey5=1 srvros.wifi-first-auth5=1")
    if version.startswith("ram-usb-wifi-fw-v148-"):
        return limine_config(release,version.replace("v148-","v147-",1),
            legacy_wifi_calibration=legacy_wifi_calibration).replace(
            "srvros.wifi-cal5-prime=1","srvros.wifi-cal5-prime=1 srvros.wifi-survey5=1")
    if version.startswith("ram-usb-wifi-fw-v147-"):
        return limine_config(release, version.replace("v147-", "v143-", 1),
                             legacy_wifi_calibration=legacy_wifi_calibration).replace(
            "srvros.wifi-cal5-cleanup=1", "srvros.wifi-cal5-cleanup=1 srvros.wifi-cal5-prime=1")
    if version.startswith(("ram-usb-wifi-fw-v145-", "ram-usb-wifi-fw-v146-")):
        number = "145" if version.startswith("ram-usb-wifi-fw-v145-") else "146"
        timing = "early" if number == "145" else "late"
        return limine_config(release, version.replace("v" + number + "-", "v144-", 1),
                             legacy_wifi_calibration=legacy_wifi_calibration).replace(
            "srvros.wifi-early5=1", "srvros.wifi-early5=1 srvros.wifi-early5-timing=" + timing)
    if version.startswith("ram-usb-wifi-fw-v144-"):
        if legacy_wifi_calibration or not version.endswith("-auto-return"):
            raise ValueError("Early RX comparison requires automatic journaled calibration")
        return limine_config(release,version.replace("v144-","v121-",1)).replace(
            "srvros.storage=ram", "srvros.storage=ram srvros.startup-journal=1").replace(
            "srvros.wifi-cal5=1", "srvros.wifi-cal5=1 srvros.wifi-early5=1")
    if version.startswith("ram-usb-wifi-fw-v143-"):
        if legacy_wifi_calibration or not version.endswith("-auto-return"):
            raise ValueError("HTTP reconnect requires its own automatic journaled profile")
        return limine_config(release, version.replace("v143-", "v142-", 1)).replace(
            "srvros.wifi-reconnect5=1", "srvros.wifi-reconnect5=1 srvros.wifi-reconnect5-http=1")
    if version.startswith("ram-usb-wifi-fw-v142-"):
        if legacy_wifi_calibration or not version.endswith("-auto-return"):
            raise ValueError("Journaled reconnect requires its own automatic profile")
        return limine_config(release, version.replace("v142-", "v140-", 1)).replace(
            "srvros.storage=ram", "srvros.storage=ram srvros.startup-journal=1")
    if version.startswith("ram-usb-wifi-fw-v141-"):
        if legacy_wifi_calibration or not version.endswith("-auto-return"):
            raise ValueError("Startup journal requires its own automatic diagnostic profile")
        return limine_config(release, version.replace("v141-", "v140-", 1)).replace(
            "srvros.storage=ram", "srvros.storage=ram srvros.startup-diagnostic=1")
    if version.startswith("ram-usb-wifi-fw-v140-"):
        if legacy_wifi_calibration or not version.endswith("-auto-return"):
            raise ValueError("Reconnect requires its own automatic two-connection profile")
        return limine_config(release,version.replace("v140-","v138-",1)).replace("srvros.wifi-stack5=1","srvros.wifi-stack5=1 srvros.wifi-reconnect5=1")
    if version.startswith("ram-usb-wifi-fw-v139-"):
        if legacy_wifi_calibration or not version.endswith("-auto-return"):
            raise ValueError("Native HTTP requires its own automatic profile")
        return limine_config(release,version.replace("v139-","v138-",1)).replace("srvros.wifi-stack5=1","srvros.wifi-stack5=1 srvros.wifi-http5=1")
    if version.startswith("ram-usb-wifi-fw-v138-"):
        if legacy_wifi_calibration or not version.endswith("-auto-return"):
            raise ValueError("Calibration cleanup RX requires automatic production stack save/return")
        return limine_config(release,version.replace("v138-","v137-",1)).replace("srvros.wifi-cal5=1","srvros.wifi-cal5=1 srvros.wifi-cal5-cleanup=1")
    if version.startswith("ram-usb-wifi-fw-v137-"):
        if legacy_wifi_calibration or not version.endswith("-auto-return"):
            raise ValueError("Production stack probe requires automatic save/return")
        return limine_config(release,version.replace("v137-","v135-",1)).replace("srvros.wifi-stream5=1","srvros.wifi-stream5=1 srvros.wifi-stack5=1")
    if version.startswith("ram-usb-wifi-fw-v136-"):
        if legacy_wifi_calibration or not version.endswith("-auto-return"):
            raise ValueError("Bounded streaming DHCP retry requires automatic save/return")
        return limine_config(release,version.replace("v136-","v135-",1)).replace("srvros.wifi-stream5=1","srvros.wifi-stream5=1 srvros.wifi-stream5-dhcp=1")
    if version.startswith("ram-usb-wifi-fw-v135-"):
        if legacy_wifi_calibration or not version.endswith("-auto-return"):
            raise ValueError("Encrypted stream requires automatic save/return")
        return limine_config(release,version.replace("v135-","v128-",1)).replace("srvros.wifi-eapol5=1","srvros.wifi-eapol5=1 srvros.wifi-stream5=1")
    if version.startswith("ram-usb-wifi-fw-v134-"):
        if legacy_wifi_calibration or not version.endswith("-auto-return"):
            raise ValueError("Controller NoOp fence requires automatic save/return")
        return limine_config(release,version.replace("v134-","v126-",1)).replace("srvros.wifi-tx5-owner=1","srvros.wifi-tx5-owner=1 srvros.wifi-nop5=1")
    if version.startswith("ram-usb-wifi-fw-v133-"):
        return limine_config(release,version.replace("v133-","v132-",1),legacy_wifi_calibration=legacy_wifi_calibration).replace("srvros.wifi-provider5=1","srvros.wifi-provider5=1 srvros.wifi-reuse5=1")
    if version.startswith("ram-usb-wifi-fw-v132-"):
        return limine_config(release,version.replace("v132-","v131-",1),legacy_wifi_calibration=legacy_wifi_calibration).replace("srvros.wifi-data5=1","srvros.wifi-data5=1 srvros.wifi-provider5=1")
    if version.startswith("ram-usb-wifi-fw-v131-"):
        return limine_config(release,version.replace("v131-","v130-",1),legacy_wifi_calibration=legacy_wifi_calibration).replace("srvros.wifi-wpa5=1","srvros.wifi-wpa5=1 srvros.wifi-data5=1")
    if version.startswith("ram-usb-wifi-fw-v130-"):
        return limine_config(release,version.replace("v130-","v129-",1),legacy_wifi_calibration=legacy_wifi_calibration)
    if version.startswith("ram-usb-wifi-fw-v129-"):
        if legacy_wifi_calibration or not version.endswith("-auto-return"):raise ValueError("5GHz four-way trial requires automatic save/return")
        return limine_config(release,version.replace("v129-","v128-",1)).replace("srvros.wifi-eapol5=1","srvros.wifi-eapol5=1 srvros.wifi-wpa5=1")
    if version.startswith("ram-usb-wifi-fw-v128-"):
        if legacy_wifi_calibration or not version.endswith("-auto-return"):raise ValueError("5GHz EAPOL M1 capture requires automatic save/return")
        return limine_config(release,version.replace("v128-","v127-",1)).replace("srvros.wifi-join5=1","srvros.wifi-join5=1 srvros.wifi-eapol5=1")
    if version.startswith("ram-usb-wifi-fw-v127-"):
        if legacy_wifi_calibration or not version.endswith("-auto-return"):
            raise ValueError("5GHz live management requires automatic save/return")
        config=limine_config(release,version.replace("v127-","v126-",1))
        return config.replace("srvros.wifi-tx5-owner=1","srvros.wifi-tx5-owner=1 srvros.wifi-join5=1")
    if version.startswith("ram-usb-wifi-fw-v126-"):
        if legacy_wifi_calibration or not version.endswith("-auto-return"):
            raise ValueError("5GHz empty data OUT ownership requires automatic save/return")
        config=limine_config(release,version.replace("v126-","v125-",1))
        return config.replace("srvros.wifi-peer5=1","srvros.wifi-peer5=1 srvros.wifi-tx5-owner=1")
    if version.startswith("ram-usb-wifi-fw-v125-"):
        if legacy_wifi_calibration or not version.endswith("-auto-return"):
            raise ValueError("5GHz private peer binding requires automatic save/return")
        config=limine_config(release,version.replace("v125-","v124-",1))
        return config.replace("srvros.wifi-handoff5=1","srvros.wifi-handoff5=1 srvros.wifi-peer5=1")
    if version.startswith("ram-usb-wifi-fw-v124-"):
        if legacy_wifi_calibration or not version.endswith("-auto-return"):
            raise ValueError("5GHz stopped-context handoff requires automatic save/return")
        config=limine_config(release,version.replace("v124-","v123-",1))
        return config.replace("srvros.wifi-power5=1","srvros.wifi-power5=1 srvros.wifi-handoff5=1")
    if version.startswith("ram-usb-wifi-fw-v123-"):
        if legacy_wifi_calibration or not version.endswith("-auto-return"):
            raise ValueError("5GHz power transaction requires automatic save/return")
        config=limine_config(release,version.replace("v123-","v122-",1))
        return config.replace("srvros.wifi-discovery5=1","srvros.wifi-discovery5=1 srvros.wifi-power5=1")
    if version.startswith("ram-usb-wifi-fw-v122-"):
        if legacy_wifi_calibration or not version.endswith("-auto-return"):
            raise ValueError("5GHz discovery requires automatic save/return")
        config=limine_config(release,version.replace("v122-","v121-",1))
        return config.replace("srvros.wifi-cal5=1","srvros.wifi-cal5=1 srvros.wifi-discovery5=1")
    if version.startswith("ram-usb-wifi-fw-v121-"):
        if legacy_wifi_calibration or not version.endswith("-auto-return"):
            raise ValueError("5GHz calibration requires automatic save/return")
        config=limine_config(release,version.replace("v121-","v120-",1))
        return config.replace("srvros.wifi-channel-vco5=1","srvros.wifi-channel-vco5=1 srvros.wifi-cal5=1")
    if version.startswith("ram-usb-wifi-fw-v120-"):
        if legacy_wifi_calibration or not version.endswith("-auto-return"):
            raise ValueError("Channel VCO requires automatic save/return")
        config=limine_config(release,version.replace("v120-","v119-",1))
        return config.replace("srvros.wifi-vco5=1","srvros.wifi-vco5=1 srvros.wifi-channel-vco5=1")
    if version.startswith("ram-usb-wifi-fw-v119-"):
        if legacy_wifi_calibration or not version.endswith("-auto-return"):
            raise ValueError("Common VCO requires automatic save/return")
        config=limine_config(release,version.replace("v119-","v118-",1))
        return config.replace("srvros.wifi-dac5=1","srvros.wifi-dac5=1 srvros.wifi-vco5=1")
    if version.startswith("ram-usb-wifi-fw-v118-"):
        if legacy_wifi_calibration or not version.endswith("-auto-return"):
            raise ValueError("Common DAC requires automatic save/return")
        config=limine_config(release,version.replace("v118-","v117-",1))
        return config.replace("srvros.wifi-trim5-channel=1","srvros.wifi-trim5-channel=1 srvros.wifi-dac5=1")
    if version.startswith("ram-usb-wifi-fw-v117-"):
        if legacy_wifi_calibration or not version.endswith("-auto-return"):
            raise ValueError("Fresh trim lifetime requires automatic save/return")
        config=limine_config(release,version.replace("v117-","v116-",1))
        return config.replace("srvros.wifi-held-channel=1","srvros.wifi-held-channel=1 srvros.wifi-trim5-channel=1")
    if version.startswith("ram-usb-wifi-fw-v116-"):
        if legacy_wifi_calibration or not version.endswith("-auto-return"):
            raise ValueError("Held channel requires automatic save/return")
        config=limine_config(release,version.replace("v116-","v115-",1))
        return config.replace("srvros.wifi-bbp5-cycle=1","srvros.wifi-bbp5-cycle=1 srvros.wifi-held-channel=1")
    if version.startswith("ram-usb-wifi-fw-v115-"):
        if legacy_wifi_calibration or not version.endswith("-auto-return"):
            raise ValueError("BBP5 restoration requires automatic save/return")
        config=limine_config(release,version.replace("v115-","v114-",1))
        return config.replace("srvros.wifi-pa5-cycle=1","srvros.wifi-pa5-cycle=1 srvros.wifi-bbp5-cycle=1")
    if version.startswith("ram-usb-wifi-fw-v114-"):
        if legacy_wifi_calibration or not version.endswith("-auto-return"):
            raise ValueError("PA5 restoration requires automatic save/return")
        config=limine_config(release,version.replace("v114-","v113-",1))
        return config.replace("srvros.wifi-frontend=1","srvros.wifi-frontend=1 srvros.wifi-pa5-cycle=1")
    if version.startswith("ram-usb-wifi-fw-v113-"):
        if legacy_wifi_calibration or not version.endswith("-auto-return"):
            raise ValueError("Frontend inventory requires automatic save/return")
        config=limine_config(release,version.replace("v113-","v112-",1))
        return config.replace("srvros.wifi-a20-cycle=1","srvros.wifi-a20-cycle=1 srvros.wifi-frontend=1")
    if version.startswith("ram-usb-wifi-fw-v112-"):
        if legacy_wifi_calibration or not version.endswith("-auto-return"):
            raise ValueError("A20 table restoration requires automatic save/return")
        config=limine_config(release,version.replace("v112-","v110-",1))
        return config.replace("srvros.wifi-5ghz-channel=1","srvros.wifi-5ghz-channel=1 srvros.wifi-a20-cycle=1")
    if version.startswith("ram-usb-wifi-fw-v111-"):
        if legacy_wifi_calibration or not version.endswith("-auto-return"):
            raise ValueError("A20 inventory requires automatic save/return")
        config=limine_config(release,version.replace("v111-","v110-",1))
        return config.replace("srvros.wifi-5ghz-channel=1","srvros.wifi-5ghz-channel=1 srvros.wifi-a20-inventory=1")
    if version.startswith("ram-usb-wifi-fw-v110-"):
        if legacy_wifi_calibration or not version.endswith("-auto-return"):
            raise ValueError("5GHz channel161 restoration requires automatic save/return")
        config=limine_config(release,version.replace("v110-","v109-",1))
        return config.replace("srvros.wifi-5ghz-band=1","srvros.wifi-5ghz-band=1 srvros.wifi-5ghz-channel=1")
    if version.startswith("ram-usb-wifi-fw-v109-"):
        if legacy_wifi_calibration or not version.endswith("-auto-return"):
            raise ValueError("5GHz band restoration test requires automatic save/return")
        config=limine_config(release,version.replace("v109-","v108-",1))
        return config.replace("srvros.wifi-5ghz-prereq=1","srvros.wifi-5ghz-prereq=1 srvros.wifi-5ghz-band=1")
    if version.startswith("ram-usb-wifi-fw-v108-"):
        if legacy_wifi_calibration or not version.endswith("-auto-return"):
            raise ValueError("5GHz prerequisite inventory requires automatic save/return")
        config=limine_config(release,version.replace("v108-","v69-",1))
        return config.replace("srvros.wifi-rf-vga=1","srvros.wifi-rf-vga=1 srvros.wifi-5ghz-prereq=1")
    if version.startswith("ram-usb-wifi-fw-v107-"):
        if legacy_wifi_calibration or not version.endswith("-auto-return"):
            raise ValueError("Wi-Fi channel diagnosis requires automatic save/return")
        config=limine_config(release,version.replace("v107-","v106-",1))
        return config.replace("srvros.wifi-desktop-empty=1","srvros.wifi-desktop-empty=1 srvros.wifi-channel-diagnosis=1")
    if version.startswith("ram-usb-wifi-fw-v106-"):
        if legacy_wifi_calibration or not version.endswith("-auto-return"):
            raise ValueError("Empty-result Wi-Fi desktop trial requires automatic save/return")
        config=limine_config(release,version.replace("v106-","v105-",1))
        return config.replace("srvros.trackpad=gestures","srvros.trackpad=gestures srvros.wifi-desktop-empty=1")
    if version.startswith("ram-usb-wifi-fw-v105-"):
        if legacy_wifi_calibration or not version.endswith("-auto-return"):
            raise ValueError("Wi-Fi desktop input trial requires automatic save/return")
        config=limine_config(release,version.replace("v105-","v104-",1))
        assert "srvros.trackpad=" not in config
        return config.replace("srvros.wifi-log-isolation=1","srvros.wifi-log-isolation=1 srvros.trackpad=gestures")
    if version.startswith("ram-usb-wifi-fw-v104-"):
        if legacy_wifi_calibration or not version.endswith("-auto-return"):
            raise ValueError("Isolated Wi-Fi trial requires automatic save/return")
        config=limine_config(release,version.replace("v104-","v103-",1))
        return config.replace("srvros.wifi-desktop-trial=1","srvros.wifi-desktop-trial=1 srvros.wifi-log-isolation=1")
    if version.startswith("ram-usb-wifi-fw-v103-"):
        if legacy_wifi_calibration or not version.endswith("-auto-return"):
            raise ValueError("Wi-Fi desktop trial requires automatic save/return")
        parent=version.replace("ram-usb-wifi-fw-v103-","ram-usb-wifi-fw-v102-",1)
        config=limine_config(release,parent)
        assert config.count("srvros.wifi-scan-batch=1")==1
        return config.replace("srvros.wifi-scan-batch=1","srvros.wifi-scan-batch=1 srvros.wifi-desktop-trial=1")
    if legacy_wifi_calibration and not version.startswith(("ram-usb-v43-","ram-usb-v44-")):
        raise ValueError("Legacy calibration applies only to collided v43/v44")
    if version.startswith(AIR71_SAVED):
        if version != AIR71_SAVED + "v22-desktop-6ada85bb":
            raise ValueError("Air7,1 Home with saved networks requires the verified workspace")
        base = limine_config(release, version.replace(AIR71_SAVED, AIR71_WIFI, 1))
        return base.replace("srvros.bcm4360=wifi", "srvros.bcm4360=saved srvros.battery=on")
    if version.startswith(AIR71_SAVEDCHECK):
        if version != AIR71_SAVEDCHECK + "v22-desktop-6ada85bb":
            raise ValueError("Air7,1 Home saved profile check requires the verified workspace")
        base = limine_config(release, version.replace(AIR71_SAVEDCHECK, AIR71_WIFI, 1))
        return base.replace("srvros.bcm4360=wifi", "srvros.bcm4360=savedcheck srvros.battery=on")
    if version.startswith(AIR71_DAILY):
        if version != AIR71_DAILY + "v22-desktop-6ada85bb":
            raise ValueError("Air7,1 Home daily requires the verified workspace")
        base = limine_config(release, version.replace(AIR71_DAILY, AIR71_WIFI, 1))
        return base.replace("srvros.bcm4360=wifi", "srvros.bcm4360=daily srvros.battery=on")
    if version.startswith(AIR71_CONNECTED):
        if version != AIR71_CONNECTED + "v22-desktop-6ada85bb":
            raise ValueError("Air7,1 Home connected requires the verified workspace")
        base = limine_config(release, version.replace(AIR71_CONNECTED, AIR71_WIFI, 1))
        return base.replace("srvros.bcm4360=wifi", "srvros.bcm4360=connected srvros.battery=on")
    if version.startswith(AIR71_RECONNECT):
        if version != AIR71_RECONNECT + "v22-desktop-6ada85bb":
            raise ValueError("Air7,1 Home reconnect requires the verified workspace")
        base = limine_config(release, version.replace(AIR71_RECONNECT, AIR71_WIFI, 1))
        return base.replace("srvros.bcm4360=wifi", "srvros.bcm4360=reconnect")
    if version.startswith(AIR71_WIFI):
        if version != AIR71_WIFI + "v22-desktop-6ada85bb":
            raise ValueError("Air7,1 Wi-Fi Home requires the verified workspace")
        base = limine_config(release, version.replace(AIR71_WIFI, AIR71_WPA, 1))
        return base.replace("srvros.bcm4360=wpa-proof", "srvros.bcm4360=wifi").replace(
            "srvros.smc=read-only", "srvros.smc=air71-range")
    if version.startswith(AIR71_GATEWAY):
        if version != AIR71_GATEWAY + "v22-desktop-6ada85bb":
            raise ValueError("Air7,1 GATEWAY requires the verified workspace and desktop profile")
        base = limine_config(release, version.replace(AIR71_GATEWAY, AIR71_WPA, 1))
        return base.replace("srvros.bcm4360=wpa-proof", "srvros.bcm4360=gateway")
    if version.startswith(AIR71_ENDURANCE):
        if version != AIR71_ENDURANCE + "v22-desktop-6ada85bb":
            raise ValueError("Air7,1 ENDURANCE requires the verified workspace and desktop profile")
        base = limine_config(release, version.replace(AIR71_ENDURANCE, AIR71_WPA, 1))
        return base.replace("srvros.bcm4360=wpa-proof", "srvros.bcm4360=endurance")
    if version.startswith(AIR71_WORKER):
        if version != AIR71_WORKER + "v22-desktop-6ada85bb":
            raise ValueError("Air7,1 WORKER requires the verified workspace and desktop profile")
        base = limine_config(release, version.replace(AIR71_WORKER, AIR71_WPA, 1))
        return base.replace("srvros.bcm4360=wpa-proof", "srvros.bcm4360=worker")
    if version.startswith(AIR71_HTTP):
        if version != AIR71_HTTP + "v22-desktop-6ada85bb":
            raise ValueError("Air7,1 HTTP requires the verified workspace and desktop profile")
        base = limine_config(release, version.replace(AIR71_HTTP, AIR71_WPA, 1))
        return base.replace("srvros.bcm4360=wpa-proof", "srvros.bcm4360=http")
    if version.startswith(AIR71_DHCP):
        if version != AIR71_DHCP + "v22-desktop-6ada85bb":
            raise ValueError("Air7,1 DHCP requires the verified workspace and desktop profile")
        base = limine_config(release, version.replace(AIR71_DHCP, AIR71_WPA, 1))
        return base.replace("srvros.bcm4360=wpa-proof", "srvros.bcm4360=dhcp")
    if version.startswith(AIR71_WPA):
        return limine_config(release, version.replace(AIR71_WPA, AIR_BCM4360_PROOF, 1))
    if version.startswith(AIR71_ASSOC):
        return limine_config(release, version.replace(AIR71_ASSOC, AIR_BCM4360_ASSOC, 1))
    if version.startswith(AIR71_PROBE):
        return limine_config(release, version.replace(AIR71_PROBE, AIR_BCM4360_PROBE, 1))
    if version.startswith(AIR71_HOLD):
        return limine_config(release, version.replace(AIR71_HOLD, AIR_BCM4360_HOLD, 1))
    if version.startswith(AIR71_DISCOVER):
        config = limine_config(release, version.replace(AIR71_DISCOVER, AIR_BCM4360_RECEIVE, 1))
        return config.replace("srvros.bcm4360=receive", "srvros.bcm4360=discover")
    if version.startswith(AIR71_SUSTAIN):
        config = limine_config(release, version.replace(AIR71_SUSTAIN, AIR_BCM4360_RECEIVE, 1))
        return config.replace("srvros.bcm4360=receive", "srvros.bcm4360=sustain")
    if version.startswith(AIR71_RECEIVE):
        return limine_config(release, version.replace(AIR71_RECEIVE, AIR_BCM4360_RECEIVE, 1))
    if version.startswith(AIR71_PREPARE):
        return limine_config(release, version.replace(AIR71_PREPARE, AIR_BCM4360_PREPARE, 1))
    if version.startswith(AIR71_ATTACH):
        return limine_config(release, version.replace(AIR71_ATTACH, AIR_BCM4360, 1))
    for mode, prefix in AIR61_RADIO.items():
        if version.startswith(prefix):
            return limine_config(release, version.replace(prefix, AIR_BCM4360_MODES[mode][0], 1))
    for mode, (prefix, _) in AIR_BCM4360_MODES.items():
        if version.startswith(prefix):
            if not re.fullmatch(r"v22-desktop-[0-9a-f]{8}", version[len(prefix):]):
                raise ValueError("Invalid Air BCM4360 profile")
            if mode in ("park", "idle", "rc6", "discharge") and version[len(prefix):] != "v22-desktop-0ef50236":
                raise ValueError("Power measurement requires the reference Air7,2 workspace")
            config = limine_config(release, version.replace(prefix, AIR_HOME, 1))
            return config.replace("srvros.usb-network=ecm", "srvros.bcm4360=" + mode)
    if version.startswith(AIR_EDIMAX):
        auto = version.startswith(AIR_EDIMAX_AUTO)
        replug = version.startswith(AIR_EDIMAX_REPLUG)
        surprise = version.startswith(AIR_EDIMAX_SURPRISE)
        prefix = AIR_EDIMAX_SURPRISE if surprise else AIR_EDIMAX_REPLUG if replug else AIR_EDIMAX_AUTO if auto else AIR_EDIMAX
        if not re.fullmatch(r"v22-desktop-[0-9a-f]{8}", version[len(prefix):]):
            raise ValueError("Invalid Edimax Home configuration")
        config = limine_config(release, version.replace(prefix, AIR_HOME, 1))
        return config.replace("srvros.usb-network=ecm", "srvros.usb-network=edimax5" + ("-surprise" if surprise else "-replug" if replug else "-auto" if auto else ""))
    if re.fullmatch(AIR71_HOME + r"v55-range-desktop-[0-9a-f]{8}", version):
        return limine_config(release, version.replace("v55-range-", "v55-")).replace(
            "srvros.smc=read-only", "srvros.smc=air71-range")
    if re.fullmatch(AIR71_HOME + r"v55-keys-desktop-[0-9a-f]{8}", version):
        return limine_config(release, version.replace("v55-keys-", "v55-")).replace(
            "srvros.smc=read-only", "srvros.smc=air71-keys")
    if version.startswith(AIR_HOME_PREFIXES):
        parent = "ram-usb-" + version.removeprefix(next(p for p in AIR_HOME_PREFIXES if version.startswith(p)))
        if not HOME_RE.fullmatch(parent):
            raise ValueError("Invalid Air Home configuration")
        config = limine_config(release, parent).replace("srvros.desktop=trial", "srvros.desktop=session")
        return config.replace("/SrvrOS hardware test ", "/SrvrOS Home ")
    if version.startswith("ram-usb-v16-intel-stolen-"):
        return limine_config(release,version.replace("v16-intel","v13-intel",1)).replace("=range-observation","=submission-guard")
    if version.startswith("ram-usb-v15-intel-stolen-"):
        return limine_config(release,version.replace("v15-intel","v13-intel",1)).replace("=range-observation","=firmware-import")
    if version.startswith("ram-usb-v14-intel-stolen-"):
        return limine_config(release,version.replace("v14-intel","v13-intel",1)).replace("=range-observation","=private-range")
    if version.startswith(("ram-usb-v11-intel-stolen-","ram-usb-v12-intel-stolen-","ram-usb-v13-intel-stolen-")):
        return limine_config(release,"ram-usb-v10-intel-stolen-"+version.split("-intel-stolen-",1)[1])
    if version.startswith("ram-usb-v10-intel-stolen-"):
        base=limine_config(release,version.replace("ram-usb-v10-intel-stolen-","ram-usb-v9-intel-stolen-",1))
        return base.replace("srvros.intel-stolen=read-only","srvros.intel-stolen=read-only srvros.intel-scanout=range-observation")
    if version.startswith("ram-usb-v9-intel-stolen-"):
        return limine_config(release,version.replace("ram-usb-v9-intel-stolen-","ram-usb-v8-intel-stolen-",1))
    if version.startswith("ram-usb-v8-intel-stolen-"):
        return limine_config(release,version.replace("ram-usb-v8-intel-stolen-","ram-usb-v7-intel-stolen-",1))
    if version.startswith("ram-usb-v7-intel-stolen-"):
        return limine_config(release,version.replace("ram-usb-v7-intel-stolen-","ram-usb-v6-intel-stolen-",1))
    if version.startswith("ram-usb-v6-intel-stolen-"):
        return limine_config(release,version.replace("ram-usb-v6-intel-stolen-","ram-usb-v5-intel-stolen-",1))
    if version.startswith("ram-usb-v5-intel-stolen-"):
        return limine_config(release,version.replace("ram-usb-v5-intel-stolen-","ram-usb-v4-intel-stolen-",1))
    if version.startswith("ram-usb-v4-intel-stolen-"):
        return limine_config(release,version.replace("ram-usb-v4-intel-stolen-","ram-usb-v3-intel-stolen-",1))
    if version.startswith("ram-usb-v3-intel-stolen-"):
        return limine_config(release,version.replace("ram-usb-v3-intel-stolen-","ram-usb-v2-intel-stolen-",1))
    if version.startswith("ram-usb-v2-intel-stolen-"):
        return limine_config(release,version.replace("ram-usb-v2-intel-stolen-","ram-usb-v1-intel-window-",1)).replace("srvros.intel-window=read-only","srvros.intel-window=read-only srvros.intel-stolen=read-only")
    if version.startswith("ram-usb-v1-intel-stolen-"):
        return limine_config(release,version.replace("intel-stolen-","intel-window-",1)).replace("srvros.intel-window=read-only","srvros.intel-window=read-only srvros.intel-stolen=read-only")
    if version.startswith("ram-usb-v1-intel-gt-bootstrap-context-"):
        return limine_config(release,version.replace("intel-gt-bootstrap-context-","intel-gt-bootstrap-",1)).replace("srvros.intel-ring=gt-bootstrap-v1","srvros.intel-ring=gt-bootstrap-context-v1")
    if version.startswith("ram-usb-v1-intel-gt-bootstrap-arena-"):
        return limine_config(release,version.replace("intel-gt-bootstrap-arena-","intel-gt-bootstrap-",1)).replace("srvros.intel-ring=gt-bootstrap-v1","srvros.intel-ring=gt-bootstrap-arena-v1")
    if version.startswith(AIR_RING_CHECK):
        parent = version.replace(AIR_RING_CHECK, AIR_SCANOUT, 1)
        return limine_config(release, parent).replace("gt-bootstrap-scanout-v1", "gt-bootstrap-ring-check-v1")
    if version.startswith(AIR_ENTRY_CHECK):
        parent = version.replace(AIR_ENTRY_CHECK, AIR_SCANOUT, 1)
        return limine_config(release, parent).replace("gt-bootstrap-scanout-v1", "gt-bootstrap-entry-check-v1")
    if version.startswith("ram-usb-v1-ap-allidle-"):
        if version != "ram-usb-v1-ap-allidle-laptop-probe-6ada85bb-auto-return":
            raise ValueError("Unexpected allidle wake recipe")
        return limine_config(release, version.replace("ap-allidle-", "ap-timer-")).replace(
            "srvros.ap-timer=poll-v1", "srvros.ap-timer=allidle-v1")
    if version.startswith("ram-usb-v1-ap-cycles-"):
        if version != "ram-usb-v1-ap-cycles-laptop-probe-6ada85bb-auto-return":
            raise ValueError("Unexpected cycles wake recipe")
        return limine_config(release, version.replace("ap-cycles-", "ap-timer-")).replace(
            "srvros.ap-timer=poll-v1", "srvros.ap-timer=cycles-v1")
    if version.startswith("ram-usb-v1-ap-single-"):
        if version != "ram-usb-v1-ap-single-laptop-probe-6ada85bb-auto-return":
            raise ValueError("Unexpected single wake recipe")
        return limine_config(release, version.replace("ap-single-", "ap-timer-")).replace(
            "srvros.ap-timer=poll-v1", "srvros.ap-timer=single-v1")
    if version.startswith(AIR_VCS1_WPULSE):
        parent = version.replace(AIR_VCS1_WPULSE, AIR_WAKE_CHECK, 1)
        return limine_config(release, parent).replace("gt-bootstrap-wake-check-v1", "gt-bootstrap-wake-check-vcs1-wpulse-v1")
    if version.startswith(AIR_VCS1_HRESET):
        parent = version.replace(AIR_VCS1_HRESET, AIR_WAKE_CHECK, 1)
        return limine_config(release, parent).replace("gt-bootstrap-wake-check-v1", "gt-bootstrap-wake-check-vcs1-hreset-v1")
    if version.startswith(AIR_VCS1_HWAKE):
        parent = version.replace(AIR_VCS1_HWAKE, AIR_WAKE_CHECK, 1)
        return limine_config(release, parent).replace("gt-bootstrap-wake-check-v1", "gt-bootstrap-wake-check-vcs1-hwake-v1")
    if version.startswith(AIR_VCS1_WIDGET):
        parent = version.replace(AIR_VCS1_WIDGET, AIR_WAKE_CHECK, 1)
        return limine_config(release, parent).replace("gt-bootstrap-wake-check-v1", "gt-bootstrap-wake-check-vcs1-widget-v1")
    if version.startswith(AIR_VCS1_VENDOR):
        parent = version.replace(AIR_VCS1_VENDOR, AIR_WAKE_CHECK, 1)
        return limine_config(release, parent).replace("gt-bootstrap-wake-check-v1", "gt-bootstrap-wake-check-vcs1-vendor-v1")
    if version.startswith(AIR_VCS1_TRANSFER):
        parent = version.replace(AIR_VCS1_TRANSFER, AIR_WAKE_CHECK, 1)
        return limine_config(release, parent).replace("gt-bootstrap-wake-check-v1", "gt-bootstrap-wake-check-vcs1-transfer-v1")
    if version.startswith(AIR_VCS1_D3IDLE):
        parent = version.replace(AIR_VCS1_D3IDLE, AIR_WAKE_CHECK, 1)
        return limine_config(release, parent).replace("gt-bootstrap-wake-check-v1", "gt-bootstrap-wake-check-vcs1-d3idle-v1")
    if version.startswith(AIR_VCS1_D3HOT):
        parent = version.replace(AIR_VCS1_D3HOT, AIR_WAKE_CHECK, 1)
        return limine_config(release, parent).replace("gt-bootstrap-wake-check-v1", "gt-bootstrap-wake-check-vcs1-d3hot-v1")
    if version.startswith(AIR_VCS1_PREACK):
        parent = version.replace(AIR_VCS1_PREACK, AIR_WAKE_CHECK, 1)
        return limine_config(release, parent).replace("gt-bootstrap-wake-check-v1", "gt-bootstrap-wake-check-vcs1-preack-v1")
    if version.startswith(AIR_VCS1_CRST):
        parent = version.replace(AIR_VCS1_CRST, AIR_WAKE_CHECK, 1)
        return limine_config(release, parent).replace("gt-bootstrap-wake-check-v1", "gt-bootstrap-wake-check-vcs1-crst-v1")
    if version.startswith(AIR_VCS1_RESTART):
        parent = version.replace(AIR_VCS1_RESTART, AIR_WAKE_CHECK, 1)
        return limine_config(release, parent).replace("gt-bootstrap-wake-check-v1", "gt-bootstrap-wake-check-vcs1-restart-v1")
    if version.startswith(AIR_VCS1_ROUTES):
        parent = version.replace(AIR_VCS1_ROUTES, AIR_WAKE_CHECK, 1)
        return limine_config(release, parent).replace("gt-bootstrap-wake-check-v1", "gt-bootstrap-wake-check-vcs1-routes-v1")
    if version.startswith(AIR_VCS1_CODEC):
        parent = version.replace(AIR_VCS1_CODEC, AIR_WAKE_CHECK, 1)
        return limine_config(release, parent).replace("gt-bootstrap-wake-check-v1", "gt-bootstrap-wake-check-vcs1-codec-v1")
    if version.startswith(AIR_VCS1_BCS):
        parent = version.replace(AIR_VCS1_BCS, AIR_WAKE_CHECK, 1)
        return limine_config(release, parent).replace("gt-bootstrap-wake-check-v1", "gt-bootstrap-wake-check-vcs1-bcs-v1")
    if version.startswith(AIR_VCS1_PCH):
        parent = version.replace(AIR_VCS1_PCH, AIR_WAKE_CHECK, 1)
        return limine_config(release, parent).replace("gt-bootstrap-wake-check-v1", "gt-bootstrap-wake-check-vcs1-pch-v1")
    if version.startswith(AIR_VCS1_C7S):
        parent = version.replace(AIR_VCS1_C7S, AIR_WAKE_CHECK, 1)
        return limine_config(release, parent).replace("gt-bootstrap-wake-check-v1", "gt-bootstrap-wake-check-vcs1-c7s-v1")
    if version.startswith(AIR_VCS1_DEPTH):
        parent = version.replace(AIR_VCS1_DEPTH, AIR_WAKE_CHECK, 1)
        return limine_config(release, parent).replace("gt-bootstrap-wake-check-v1", "gt-bootstrap-wake-check-vcs1-depth-v1")
    if version.startswith(AIR_VCS1_RTC):
        parent = version.replace(AIR_VCS1_RTC, AIR_WAKE_CHECK, 1)
        return limine_config(release, parent).replace("gt-bootstrap-wake-check-v1", "gt-bootstrap-wake-check-vcs1-rtc-v1")
    if version.startswith(AIR_RC6_IDLE):
        parent = version.replace(AIR_RC6_IDLE, AIR_WAKE_CHECK, 1)
        return limine_config(release, parent).replace("gt-bootstrap-wake-check-v1", "gt-bootstrap-wake-check-rc6-idle-v1")
    if version.startswith(AIR_VCS1_C3):
        parent = version.replace(AIR_VCS1_C3, AIR_VCS1, 1)
        return limine_config(release, parent).replace("gt-bootstrap-wake-check-vcs1-v1", "gt-bootstrap-wake-check-vcs1-c3-v1")
    if version.startswith(AIR_VCS1):
        parent = version.replace(AIR_VCS1, AIR_WAKE_CHECK, 1)
        return limine_config(release, parent).replace("gt-bootstrap-wake-check-v1", "gt-bootstrap-wake-check-vcs1-v1")
    if version.startswith(AIR_WAKE_CHECK):
        parent = version.replace(AIR_WAKE_CHECK, AIR_SCANOUT, 1)
        return limine_config(release, parent).replace("gt-bootstrap-scanout-v1", "gt-bootstrap-wake-check-v1")
    if version.startswith(AIR_OBSERVER):
        parent = version.replace(AIR_OBSERVER, AIR_SCANOUT, 1)
        return limine_config(release, parent).replace(
            "gt-bootstrap-scanout-v1", "gt-bootstrap-handoff-v1").replace(
            "srvros.intel-wake=trial", "srvros.intel-wake=disabled")
    if version.startswith(AIR_DESKTOP_PACED):
        parent = version.replace(AIR_DESKTOP_PACED, AIR_DESKTOP_INPUT, 1)
        return limine_config(release, parent).replace("gt-desktop-v2", "gt-desktop-v3")
    if version.startswith(AIR_DESKTOP_INPUT):
        parent = version.replace(AIR_DESKTOP_INPUT, AIR_DESKTOP, 1)
        return limine_config(release, parent).replace(
            "gt-desktop-v1", "gt-desktop-v2 srvros.trackpad=gestures")
    if version.startswith(AIR_DESKTOP):
        parent = version.replace(AIR_DESKTOP, AIR_PROGRESS, 1)
        return limine_config(release, parent).replace("gt-bootstrap-scanout-v3", "gt-desktop-v1")
    if version.startswith(AIR_PROGRESS):
        parent = version.replace(AIR_PROGRESS, AIR_SCANOUT, 1)
        return limine_config(release, parent).replace("gt-bootstrap-scanout-v1", "gt-bootstrap-scanout-v3")
    if version.startswith(AIR_PRESENT):
        parent = version.replace(AIR_PRESENT, AIR_SCANOUT, 1)
        return limine_config(release, parent).replace("gt-bootstrap-scanout-v1", "gt-bootstrap-scanout-v2")
    if version.startswith(AIR_SCANOUT):
        parent = version.replace(AIR_SCANOUT, "ram-usb-v1-intel-gt-bootstrap-", 1)
        return limine_config(release, parent).replace(
            "srvros.intel-ring=gt-bootstrap-v1", "srvros.intel-ring=gt-bootstrap-scanout-v1")
    for park_mode in ("rc6-ggtt", "rc6-drain"):
        if version.startswith(f"ram-usb-v1-intel-gt-bootstrap-flush-{park_mode}-"):
            return limine_config(release, version.replace(f"flush-{park_mode}-", "flush-", 1)).replace(
                "srvros.intel-ring=gt-bootstrap-flush-v1",
                f"srvros.intel-ring=gt-bootstrap-flush-v1 srvros.intel-park={park_mode}-v1")
    if version.startswith("ram-usb-v1-intel-gt-bootstrap-flush-"):
        return limine_config(release, version.replace("intel-gt-bootstrap-flush-", "intel-gt-bootstrap-", 1)).replace(
            "srvros.intel-ring=gt-bootstrap-v1", "srvros.intel-ring=gt-bootstrap-flush-v1")
    if version.startswith("ram-usb-v1-intel-gt-bootstrap-aux-"):
        return limine_config(release, version.replace("intel-gt-bootstrap-aux-", "intel-gt-bootstrap-", 1)).replace(
            "srvros.intel-ring=gt-bootstrap-v1", "srvros.intel-ring=gt-bootstrap-aux-v1")
    if version.startswith("ram-usb-v1-intel-gt-bootstrap-primary-"):
        return limine_config(release, version.replace("intel-gt-bootstrap-primary-", "intel-gt-bootstrap-", 1)).replace(
            "srvros.intel-ring=gt-bootstrap-v1", "srvros.intel-ring=gt-bootstrap-primary-v1")
    if version.startswith("ram-usb-v1-intel-gt-bootstrap-range-"):
        return limine_config(release,version.replace("intel-gt-bootstrap-range-","intel-gt-bootstrap-",1)).replace("srvros.intel-ring=gt-bootstrap-v1","srvros.intel-ring=gt-bootstrap-range-v1")
    if version.startswith("ram-usb-v1-intel-gt-bootstrap-memory-"):
        return limine_config(release,version.replace("intel-gt-bootstrap-memory-","intel-gt-bootstrap-",1)).replace("srvros.intel-ring=gt-bootstrap-v1","srvros.intel-ring=gt-bootstrap-memory-v1")
    if version.startswith("ram-usb-v1-intel-gt-bootstrap-practical-"):
        return limine_config(release,version.replace("intel-gt-bootstrap-practical-","intel-gt-bootstrap-",1)).replace("srvros.intel-ring=gt-bootstrap-v1","srvros.intel-ring=gt-bootstrap-practical-v1")
    if version.startswith("ram-usb-v1-intel-gt-bootstrap-seconds-"):
        return limine_config(release,version.replace("intel-gt-bootstrap-seconds-","intel-gt-bootstrap-",1)).replace("srvros.intel-ring=gt-bootstrap-v1","srvros.intel-ring=gt-bootstrap-seconds-v1")
    if version.startswith("ram-usb-v1-intel-gt-bootstrap-"):
        return limine_config(release,version.replace("ram-usb-v1-intel-gt-bootstrap-","ram-usb-v1-intel-ring-entry-",1)).replace("srvros.intel-ring=entry-v1","srvros.intel-ring=gt-bootstrap-v1")
    if version.startswith("ram-usb-v1-intel-command-ownership-"):
        return limine_config(release,version.replace("ram-usb-v1-intel-command-ownership-","ram-usb-v1-intel-vtd-drain-",1))
    if version.startswith("ram-usb-v1-intel-command-memory-"):
        return limine_config(release,version.replace("ram-usb-v1-intel-command-memory-","ram-usb-v1-intel-vtd-drain-",1))
    for prefix in ("ram-usb-v1-intel-ggtt-invalidate-","ram-usb-v2-intel-ggtt-invalidate-","ram-usb-v3-intel-ggtt-invalidate-"):
        if version.startswith(prefix):
            return limine_config(release,version.replace(prefix,"ram-usb-v1-intel-vtd-drain-",1))
    if version.startswith("ram-usb-v1-intel-vtd-drain-"):
        return limine_config(release,version.replace("ram-usb-v1-intel-vtd-drain-","ram-usb-v1-intel-source-audit-",1)).replace("srvros.intel-ring=source-audit-v1","srvros.intel-ring=vtd-drain-v1")
    if version.startswith("ram-usb-v1-intel-source-audit-"):
        return limine_config(release,version.replace("ram-usb-v1-intel-source-audit-","ram-usb-v1-intel-source-engines-",1)).replace("srvros.intel-ring=source-engines-v1","srvros.intel-ring=source-audit-v1")
    if version.startswith("ram-usb-v1-intel-source-engines-"):
        return limine_config(release,version.replace("ram-usb-v1-intel-source-engines-","ram-usb-v1-intel-source-requester-",1)).replace("srvros.intel-ring=source-requester-v1","srvros.intel-ring=source-engines-v1")
    if version.startswith("ram-usb-v1-intel-source-requester-"):
        return limine_config(release,version.replace("ram-usb-v1-intel-source-requester-","ram-usb-v1-intel-startup-transfer-",1)).replace("srvros.intel-ring=startup-transfer-v1","srvros.intel-ring=source-requester-v1")
    if version.startswith("ram-usb-v1-intel-startup-transfer-"):
        return limine_config(release,version.replace("ram-usb-v1-intel-startup-transfer-","ram-usb-v1-intel-startup-buffers-",1)).replace("srvros.intel-ring=startup-buffers-v1","srvros.intel-ring=startup-transfer-v1")
    if version.startswith("ram-usb-v1-intel-startup-buffers-"):
        return limine_config(release,version.replace("ram-usb-v1-intel-startup-buffers-","ram-usb-v1-intel-startup-source-",1)).replace("srvros.intel-ring=startup-source-v1","srvros.intel-ring=startup-buffers-v1")
    if version.startswith("ram-usb-v1-intel-startup-source-"):
        return limine_config(release,version.replace("ram-usb-v1-intel-startup-source-","ram-usb-v1-intel-nonzero-source-",1)).replace("srvros.intel-ring=nonzero-source-v1","srvros.intel-ring=startup-source-v1")
    if version.startswith("ram-usb-v1-intel-nonzero-source-"):
        return limine_config(release,version.replace("ram-usb-v1-intel-nonzero-source-","ram-usb-v1-intel-nonzero-reset-",1)).replace("srvros.intel-ring=nonzero-reset-v1","srvros.intel-ring=nonzero-source-v1")
    if version.startswith("ram-usb-v1-intel-nonzero-reset-"):
        return limine_config(release,version.replace("ram-usb-v1-intel-nonzero-reset-","ram-usb-v1-intel-ring-entry-",1)).replace("srvros.intel-ring=entry-v1","srvros.intel-ring=nonzero-reset-v1")
    entry_requester=version.startswith("ram-usb-v1-intel-entry-requester-")
    if entry_requester:version=version.replace("ram-usb-v1-intel-entry-requester-","ram-usb-v1-intel-ring-reset-",1)
    ring_reset=version.startswith("ram-usb-v1-intel-ring-reset-")
    if ring_reset:version=version.replace("ram-usb-v1-intel-ring-reset-","ram-usb-v1-intel-joint-",1)
    ring_entry=version.startswith("ram-usb-v1-intel-ring-entry-")
    if ring_entry:version=version.replace("ram-usb-v1-intel-ring-entry-","ram-usb-v1-intel-completion-",1)
    ring_transition=version.startswith("ram-usb-v1-intel-ring-transition-")
    if ring_transition:version=version.replace("ram-usb-v1-intel-ring-transition-","ram-usb-v1-intel-completion-",1)
    entry_admit=version.startswith("ram-usb-v1-intel-joint-admit-")
    if entry_admit:version=version.replace("ram-usb-v1-intel-joint-admit-","ram-usb-v1-intel-joint-",1)
    gpu_hold=version.startswith("ram-usb-v1-intel-gpu-hold-")
    if gpu_hold:version=version.replace("ram-usb-v1-intel-gpu-hold-","ram-usb-v1-intel-joint-",1)
    joint=version.startswith("ram-usb-v1-intel-joint-")
    if joint:version=version.replace("ram-usb-v1-intel-joint-","ram-usb-v1-intel-rehold-",1)
    rehold=version.startswith("ram-usb-v1-intel-rehold-")
    if rehold:version=version.replace("ram-usb-v1-intel-rehold-","ram-usb-v1-intel-held-interval-",1)
    held_interval=version.startswith("ram-usb-v1-intel-held-interval-")
    if held_interval:version=version.replace("ram-usb-v1-intel-held-interval-","ram-usb-v1-intel-held-reset-",1)
    autotest = AUTOTEST_RE.fullmatch(version)
    workspace = WORKSPACE_RE.fullmatch(version)
    trackpad = TRACKPAD_RE.fullmatch(version)
    desktop = DESKTOP_RE.fullmatch(version)
    probe = LAPTOP_PROBE_RE.fullmatch(version)
    air61_ssd = AIR61_SSD_RE.fullmatch(version)
    if desktop and version.startswith("ram-usb-v1-capture-write-"):
        base="74" if version.startswith("ram-usb-v1-capture-write-air61-") else "80"
        return limine_config(release,f"ram-usb-v{base}-desktop-{desktop[1]}").replace(
            "srvros.desktop-audio-io=on","srvros.desktop-audio-io=on srvros.capture-write-timing=on")
    if probe and version.startswith(("ram-usb-v1-air71-battery-", "ram-usb-v1-air71-smbus-", "ram-usb-v1-air71-ac-", "ram-usb-v1-air71-monitor-", "ram-usb-v1-air71-home-ac-")):
        if not probe[2]:
            raise ValueError("Air7,1 battery capture requires automatic return")
        if version.startswith("ram-usb-v1-air71-home-ac-"):
            return limine_config(release,version.replace("v1-air71-home-ac-", "v68-",1))
        if version.startswith("ram-usb-v1-air71-monitor-"):
            return limine_config(release,version.replace("v1-air71-monitor-", "v67-",1))
        if version.startswith("ram-usb-v1-air71-ac-"):
            return limine_config(release,version.replace("v1-air71-ac-", "v63-",1))
        if version.startswith("ram-usb-v1-air71-smbus-"):
            return limine_config(release,version.replace("v1-air71-smbus-", "v46-",1))
        return limine_config(release,version.replace("v1-air71-battery-", "v31-",1))
    if probe and version.startswith(EDP_CONFIGS):
        prefix = next(prefix for prefix in EDP_CONFIGS if version.startswith(prefix))
        base = version.replace(prefix, "ram-usb-v1-intel-backing-", 1)
        options = "srvros.intel-backing=read-only srvros.intel-cache=read-only srvros.intel-edp-baseline=on"
        if prefix == EDP_CONFIGS[-1]:
            mode = next((mode for mode in ("drain", "flip", *PEER_EDP_MODES) if version.startswith(prefix + mode + "-")), "one")
            if mode != "one":
                base = version.replace(prefix + mode + "-", "ram-usb-v1-intel-backing-", 1)
            options += " srvros.intel-edp-handoff=" + mode
        elif prefix != EDP_CONFIGS[0]:
            options += " srvros.intel-edp-cycle=on"
        if prefix == EDP_CONFIGS[2]:
            options += " srvros.intel-edp-flr=preflight"
        elif prefix == EDP_CONFIGS[3]:
            options += " srvros.intel-edp-flr=dark-well"
        elif prefix == EDP_CONFIGS[4]:
            options += " srvros.intel-edp-flr=pci-hold"
        elif prefix == EDP_CONFIGS[5]:
            options += " srvros.intel-edp-flr=dark-pwm"
        elif prefix == EDP_CONFIGS[6]:
            options += " srvros.intel-edp-flr=dark-pps"
        return limine_config(release, base).replace("srvros.intel-backing=read-only", options)
    if probe and version.startswith("ram-usb-v1-intel-memory-"):
        fixture=version.startswith("ram-usb-v1-intel-memory-fixture-")
        base=version.replace("intel-memory-fixture","intel-backing") if fixture else version.replace("intel-memory","intel-backing")
        config=limine_config(release,base)
        return config.replace("srvros.intel-backing=read-only", "srvros.intel-memory=fixture" if fixture else "srvros.intel-backing=read-only srvros.intel-memory=backing")
    if probe and version.startswith("ram-usb-v1-intel-paired-shutdown-"):
        prior=limine_config(release,version.replace("intel-paired-shutdown-","intel-shutdown-",1))
        return prior.replace("srvros.intel-shutdown=qualify", "srvros.intel-shutdown=qualify srvros.intel-hda-bcs=joint-owner-v1")
    air61_work = AIR61_WORK_RE.fullmatch(version)
    if air61_work:
        cmdline = (f"srvros.storage=ram srvros.capture=air61-ssd-work "
                   f"srvros.workspace-volume={air61_work[1]} srvros.ssd-fixture={air61_work[2]}")
    elif air72_ssd := AIR72_SSD_RE.fullmatch(version):
        mode = "write" if air72_ssd["write"] else "read-only"
        cmdline = (f"srvros.storage=ram srvros.capture=air72-ssd-{mode} "
                   f"srvros.workspace-volume={air72_ssd['volume']} srvros.ssd-release={release}")
    elif air62_ssd := AIR62_SSD_RE.fullmatch(version):
        revision = int(version.split("-")[2][1:])
        mode = ("srvros.desktop=session srvros.ssd=read-only" if revision in (15, 16, 17, 18, 19, 20, 21, 22, 23, 24, 25, 26, 27, 28, 29)
                else "srvros.capture=air62-ssd-read-only")
        cmdline = (f"srvros.storage=ram {mode} "
                   f"srvros.workspace-volume={air62_ssd[1]} srvros.ssd-release={release}")
        if revision in (17, 18, 19, 20, 21, 22, 23, 24, 25, 26, 27, 28, 29):
            # The regular Air6,2 session has no capture or trial selector.
            cmdline = cmdline.replace("srvros.ssd-release=", "srvros.desktop-release=")
            if revision >= 18:
                cmdline += " srvros.ssd-health=read"
            if revision >= 19:
                cmdline += " srvros.air62-home=" + {19: "trial", 20: "daily", 21: "scanout", 22: "backing", 23: "ggtt", 24: "map", 25: "flip", 26: "motion", 27: "present", 28: "wifi", 29: "saved"}[revision]
        elif revision in (13, 14, 15, 16):
            cmdline += " srvros.ssd-browse=files" if revision in (14, 16) else " srvros.ssd-browse=desktop"
        elif revision in (11, 12):
            cmdline += " srvros.ssd-browse=explore" if revision == 12 else " srvros.ssd-browse=general"
        elif revision == 10:
            cmdline += " srvros.ssd-browse=auto"
        elif revision == 9:
            cmdline += " srvros.ssd-browse=1"
        elif revision == 8:
            # Preserve verification of the retired writable RAM profile.
            cmdline += " srvros.ssd-browse=1 srvros.ram-writable=on"
        else:
            if revision >= 2:
                cmdline += " srvros.ssd-partition-read=1"
            if revision == 3:
                cmdline += " srvros.ssd-efi-fat32=1"
            if revision >= 4:
                cmdline += " srvros.ssd-ext4-super=1"
            if revision >= 5:
                cmdline += " srvros.ssd-ext4-walk=1"
            if revision >= 6:
                cmdline += " srvros.ssd-ext4-files=1"
            if revision >= 7:
                cmdline += " srvros.ssd-ext4-ranges=1"
    elif air61_ssd:
        cmdline = (f"srvros.storage=ram srvros.capture=air61-ssd-read-only "
                   f"srvros.workspace-volume={air61_ssd[1]} srvros.ssd-release={release}")
        if version.startswith(("ram-usb-v2-", "ram-usb-v3-", "ram-usb-v4-", "ram-usb-v5-")):
            cmdline += " srvros.ssd-port-state=1"
        if version.startswith(("ram-usb-v3-", "ram-usb-v4-", "ram-usb-v5-")):
            cmdline += " srvros.ssd-reset=port0"
        if version.startswith(("ram-usb-v4-", "ram-usb-v5-")):
            cmdline += " srvros.ssd-partition-read=1"
        if version.startswith("ram-usb-v5-"):
            cmdline += " srvros.ssd-discovery=normal"
    elif probe:
        cmdline = (f"srvros.storage=ram srvros.workspace-volume={probe[1]} "
                   f"srvros.desktop-release={release} srvros.laptop-services=probe-autoreboot")
        if version.startswith(("ram-usb-v1-intel-held-reset-","ram-usb-v1-intel-held-requester-","ram-usb-v1-intel-requester-","ram-usb-v1-intel-engine-prepare-","ram-usb-v1-intel-takeover-","ram-usb-v1-intel-bcs-shutdown-","ram-usb-v1-intel-shutdown-","ram-usb-v1-intel-bcs-reset-","ram-usb-v1-intel-reset-ready-","ram-usb-v1-intel-completion-","ram-usb-v1-intel-readers-","ram-usb-v1-intel-hda-lease-","ram-usb-v1-intel-hda-owner-","ram-usb-v1-intel-hda-","ram-usb-v1-intel-blitter-","ram-usb-v1-intel-engines-","ram-usb-v1-intel-wake-","ram-usb-v1-intel-gt-firmware-","ram-usb-v1-intel-gt-preflight-","ram-usb-v1-intel-handoff-","ram-usb-v1-intel-window-","ram-usb-v1-intel-cache-","ram-usb-v1-intel-dma-","ram-usb-v1-intel-display-","ram-usb-v1-intel-backing-","ram-usb-v1-intel-lifetime-","ram-usb-v2-intel-lifetime-fixture-")):
            cmdline = (f"srvros.storage=ram srvros.workspace-volume={probe[1]} "
                       f"srvros.desktop-release={release} srvros.capture=intel-display")
            if version.startswith(("ram-usb-v1-intel-held-reset-","ram-usb-v1-intel-held-requester-","ram-usb-v1-intel-requester-","ram-usb-v1-intel-engine-prepare-","ram-usb-v1-intel-takeover-","ram-usb-v1-intel-bcs-shutdown-","ram-usb-v1-intel-shutdown-","ram-usb-v1-intel-bcs-reset-","ram-usb-v1-intel-reset-ready-","ram-usb-v1-intel-completion-","ram-usb-v1-intel-readers-","ram-usb-v1-intel-hda-lease-","ram-usb-v1-intel-hda-owner-","ram-usb-v1-intel-hda-","ram-usb-v1-intel-blitter-","ram-usb-v1-intel-engines-","ram-usb-v1-intel-wake-","ram-usb-v1-intel-gt-firmware-","ram-usb-v1-intel-gt-preflight-","ram-usb-v1-intel-handoff-","ram-usb-v1-intel-window-","ram-usb-v1-intel-cache-","ram-usb-v1-intel-dma-","ram-usb-v1-intel-backing-","ram-usb-v1-intel-lifetime-","ram-usb-v2-intel-lifetime-fixture-")) and not version.startswith(("ram-usb-v1-intel-lifetime-fixture-","ram-usb-v2-intel-lifetime-fixture-")):cmdline += " srvros.intel-backing=read-only"
            if version.startswith(("ram-usb-v1-intel-held-reset-","ram-usb-v1-intel-held-requester-","ram-usb-v1-intel-requester-","ram-usb-v1-intel-engine-prepare-","ram-usb-v1-intel-takeover-","ram-usb-v1-intel-bcs-shutdown-","ram-usb-v1-intel-shutdown-","ram-usb-v1-intel-bcs-reset-","ram-usb-v1-intel-reset-ready-","ram-usb-v1-intel-completion-","ram-usb-v1-intel-readers-","ram-usb-v1-intel-hda-lease-","ram-usb-v1-intel-hda-owner-","ram-usb-v1-intel-hda-","ram-usb-v1-intel-blitter-","ram-usb-v1-intel-engines-","ram-usb-v1-intel-wake-","ram-usb-v1-intel-gt-firmware-","ram-usb-v1-intel-gt-preflight-","ram-usb-v1-intel-handoff-","ram-usb-v1-intel-window-","ram-usb-v1-intel-cache-")): cmdline += " srvros.intel-cache=read-only"
            if version.startswith(("ram-usb-v1-intel-held-reset-","ram-usb-v1-intel-held-requester-","ram-usb-v1-intel-requester-","ram-usb-v1-intel-engine-prepare-","ram-usb-v1-intel-takeover-","ram-usb-v1-intel-bcs-shutdown-","ram-usb-v1-intel-shutdown-","ram-usb-v1-intel-bcs-reset-","ram-usb-v1-intel-reset-ready-","ram-usb-v1-intel-completion-","ram-usb-v1-intel-readers-","ram-usb-v1-intel-hda-lease-","ram-usb-v1-intel-hda-owner-","ram-usb-v1-intel-hda-","ram-usb-v1-intel-blitter-","ram-usb-v1-intel-engines-","ram-usb-v1-intel-wake-","ram-usb-v1-intel-gt-firmware-","ram-usb-v1-intel-gt-preflight-","ram-usb-v1-intel-handoff-","ram-usb-v1-intel-window-")): cmdline += " srvros.intel-window=read-only"
            if version.startswith(("ram-usb-v1-intel-held-reset-","ram-usb-v1-intel-held-requester-","ram-usb-v1-intel-requester-","ram-usb-v1-intel-engine-prepare-","ram-usb-v1-intel-takeover-","ram-usb-v1-intel-bcs-shutdown-","ram-usb-v1-intel-shutdown-","ram-usb-v1-intel-bcs-reset-","ram-usb-v1-intel-reset-ready-","ram-usb-v1-intel-completion-","ram-usb-v1-intel-readers-","ram-usb-v1-intel-hda-lease-","ram-usb-v1-intel-hda-owner-","ram-usb-v1-intel-hda-","ram-usb-v1-intel-blitter-","ram-usb-v1-intel-engines-","ram-usb-v1-intel-wake-","ram-usb-v1-intel-gt-firmware-","ram-usb-v1-intel-gt-preflight-","ram-usb-v1-intel-handoff-")):cmdline += " srvros.intel-handoff=qualify"
            if version.startswith(("ram-usb-v1-intel-held-reset-","ram-usb-v1-intel-held-requester-","ram-usb-v1-intel-requester-","ram-usb-v1-intel-engine-prepare-","ram-usb-v1-intel-takeover-","ram-usb-v1-intel-bcs-shutdown-","ram-usb-v1-intel-shutdown-","ram-usb-v1-intel-bcs-reset-","ram-usb-v1-intel-reset-ready-","ram-usb-v1-intel-completion-","ram-usb-v1-intel-readers-","ram-usb-v1-intel-hda-lease-","ram-usb-v1-intel-hda-owner-","ram-usb-v1-intel-hda-","ram-usb-v1-intel-blitter-","ram-usb-v1-intel-engines-","ram-usb-v1-intel-wake-","ram-usb-v1-intel-gt-firmware-","ram-usb-v1-intel-gt-preflight-")):cmdline += " srvros.intel-gt-preflight=read-only"
            if version.startswith(("ram-usb-v1-intel-held-reset-","ram-usb-v1-intel-held-requester-","ram-usb-v1-intel-requester-","ram-usb-v1-intel-engine-prepare-","ram-usb-v1-intel-takeover-","ram-usb-v1-intel-bcs-shutdown-","ram-usb-v1-intel-shutdown-","ram-usb-v1-intel-bcs-reset-","ram-usb-v1-intel-reset-ready-","ram-usb-v1-intel-completion-","ram-usb-v1-intel-readers-","ram-usb-v1-intel-hda-lease-","ram-usb-v1-intel-hda-owner-","ram-usb-v1-intel-hda-","ram-usb-v1-intel-blitter-","ram-usb-v1-intel-engines-","ram-usb-v1-intel-wake-","ram-usb-v1-intel-gt-firmware-")):cmdline += " srvros.intel-firmware=read-only"
            if version.startswith(("ram-usb-v1-intel-held-reset-","ram-usb-v1-intel-held-requester-","ram-usb-v1-intel-requester-","ram-usb-v1-intel-engine-prepare-","ram-usb-v1-intel-takeover-","ram-usb-v1-intel-bcs-shutdown-","ram-usb-v1-intel-shutdown-","ram-usb-v1-intel-bcs-reset-","ram-usb-v1-intel-reset-ready-","ram-usb-v1-intel-completion-","ram-usb-v1-intel-blitter-","ram-usb-v1-intel-engines-","ram-usb-v1-intel-wake-")):cmdline += " srvros.intel-wake=trial"
            if version.startswith(("ram-usb-v1-intel-held-reset-","ram-usb-v1-intel-held-requester-","ram-usb-v1-intel-requester-","ram-usb-v1-intel-engine-prepare-","ram-usb-v1-intel-takeover-","ram-usb-v1-intel-bcs-shutdown-","ram-usb-v1-intel-shutdown-","ram-usb-v1-intel-bcs-reset-","ram-usb-v1-intel-reset-ready-","ram-usb-v1-intel-completion-","ram-usb-v1-intel-blitter-","ram-usb-v1-intel-engines-")):cmdline += " srvros.intel-engines=read-only"
            if version.startswith(("ram-usb-v1-intel-held-reset-","ram-usb-v1-intel-held-requester-","ram-usb-v1-intel-requester-","ram-usb-v1-intel-engine-prepare-","ram-usb-v1-intel-takeover-","ram-usb-v1-intel-bcs-shutdown-","ram-usb-v1-intel-bcs-reset-","ram-usb-v1-intel-reset-ready-","ram-usb-v1-intel-completion-")):cmdline += " srvros.intel-completion=read-only"
            if version.startswith(("ram-usb-v1-intel-held-reset-","ram-usb-v1-intel-held-requester-","ram-usb-v1-intel-requester-","ram-usb-v1-intel-engine-prepare-","ram-usb-v1-intel-takeover-")):cmdline += " srvros.intel-takeover=preflight"
            if version.startswith(("ram-usb-v1-intel-held-reset-","ram-usb-v1-intel-held-requester-")):cmdline += " srvros.intel-held-requester=read-only"
            if version.startswith("ram-usb-v1-intel-held-reset-"):cmdline += " srvros.intel-bcs-reset=held-blitter-only"
            if version.startswith("ram-usb-v1-intel-requester-"):cmdline += " srvros.intel-requester=read-only"
            if version.startswith(("ram-usb-v1-intel-held-reset-","ram-usb-v1-intel-held-requester-","ram-usb-v1-intel-engine-prepare-")):cmdline += " srvros.intel-engines-prepare=request-cancel"
            if version.startswith("ram-usb-v1-intel-shutdown-"):cmdline += " srvros.intel-shutdown=qualify"
            if version.startswith(("ram-usb-v1-intel-bcs-shutdown-","ram-usb-v1-intel-bcs-reset-")):cmdline += " srvros.intel-bcs-reset=blitter-only"
            if version.startswith("ram-usb-v1-intel-bcs-shutdown-"):cmdline += " srvros.intel-shutdown=observe-disabled"
            if version.startswith("ram-usb-v1-intel-reset-ready-"):cmdline += " srvros.intel-reset-ready=request-cancel"
            if version.startswith("ram-usb-v1-intel-readers-"):cmdline += " srvros.intel-hda=lease-trial srvros.intel-hda-policy=cooperative-efi-v1 srvros.intel-readers=read-only"
            if version.startswith("ram-usb-v1-intel-hda-lease-"):cmdline += " srvros.intel-hda=lease-trial srvros.intel-hda-policy=cooperative-efi-v1"
            elif version.startswith("ram-usb-v1-intel-hda-owner-"):cmdline += " srvros.intel-hda=owner-trial srvros.intel-hda-policy=cooperative-efi-v1"
            elif version.startswith("ram-usb-v1-intel-hda-"):cmdline += " srvros.intel-hda=read-only"
            if version.startswith(("ram-usb-v1-intel-shutdown-","ram-usb-v1-intel-blitter-")):cmdline += " srvros.intel-blitter=retire"
            if version.startswith("ram-usb-v1-intel-dma-"):cmdline += " srvros.intel-dma=read-only"
            if version.startswith(("ram-usb-v1-intel-lifetime-fixture-","ram-usb-v2-intel-lifetime-fixture-")):cmdline += " srvros.intel-lifetime=fixture"
            elif version.startswith("ram-usb-v1-intel-lifetime-"):cmdline += " srvros.intel-lifetime=shadow"
        if version.startswith(("ram-usb-v23-","ram-usb-v25-","ram-usb-v26-")):
            cmdline = (f"srvros.storage=ram srvros.workspace-volume={probe[1]} "
                       f"srvros.desktop-release={release} srvros.capture=idle "
                       "srvros.laptop-services=brightness srvros.trackpad=gestures "
                       "srvros.audio=hda srvros.usb-network=ecm srvros.sensors=cpu srvros.smc=read-only")
        if version.startswith(("ram-usb-v25-","ram-usb-v26-")): cmdline=cmdline.replace("srvros.capture=idle","srvros.capture=desktop-idle")
        if version.startswith("ram-usb-v26-"): cmdline += " srvros.power=read-only"
        if version.startswith("ram-usb-v24-"):
            cmdline = (f"srvros.storage=ram srvros.workspace-volume={probe[1]} "
                       f"srvros.desktop-release={release} srvros.capture=aml srvros.aml=probe")
        if version.startswith(("ram-usb-v31-","ram-usb-v32-","ram-usb-v33-","ram-usb-v34-","ram-usb-v36-","ram-usb-v38-","ram-usb-v40-","ram-usb-v41-","ram-usb-v42-","ram-usb-v43-","ram-usb-v44-","ram-usb-v45-","ram-usb-v46-","ram-usb-v47-","ram-usb-v48-","ram-usb-v49-","ram-usb-v51-","ram-usb-v52-","ram-usb-v61-","ram-usb-v62-","ram-usb-v63-","ram-usb-v64-","ram-usb-v65-","ram-usb-v66-","ram-usb-v67-","ram-usb-v68-","ram-usb-v69-")):
            cmdline = (f"srvros.storage=ram srvros.workspace-volume={probe[1]} "
                       f"srvros.desktop-release={release} srvros.capture=battery")
            if version.startswith("ram-usb-v69-"): cmdline += "-home-work srvros.trackpad=gestures"
            if version.startswith("ram-usb-v63-"): cmdline += "-smbus-transitions"
            if version.startswith("ram-usb-v32-"): cmdline += "-transitions"
            if version.startswith("ram-usb-v33-"): cmdline += "-service"
            if version.startswith("ram-usb-v34-"): cmdline += "-usb-read"
            if version.startswith("ram-usb-v36-"): cmdline += "-usb-write"
            if version.startswith("ram-usb-v38-"): cmdline += "-filesystem"
            if version.startswith("ram-usb-v40-"): cmdline += "-desktop srvros.trackpad=gestures"
            if version.startswith("ram-usb-v41-"): cmdline += "-text srvros.trackpad=gestures"
            if version.startswith(("ram-usb-v52-","ram-usb-v68-")): cmdline += "-home-transitions srvros.trackpad=gestures"
            if version.startswith(("ram-usb-v51-","ram-usb-v67-")): cmdline += "-home-desktop srvros.trackpad=gestures"
            if version.startswith(("ram-usb-v49-","ram-usb-v66-")): cmdline += "-home-session srvros.trackpad=gestures"
            if version.startswith(("ram-usb-v48-","ram-usb-v65-")): cmdline += "-home"
            if version.startswith(("ram-usb-v47-","ram-usb-v64-")): cmdline += "-smbus-files srvros.trackpad=gestures"
            if version.startswith(("ram-usb-v46-","ram-usb-v62-")): cmdline += "-smbus"
            if version.startswith("ram-usb-v45-"): cmdline += "-query"
            if version.startswith("ram-usb-v44-"): cmdline += "-controls srvros.trackpad=gestures"
            if version.startswith("ram-usb-v43-"): cmdline += "-app-files srvros.trackpad=gestures"
            if version.startswith("ram-usb-v42-"): cmdline += "-load srvros.trackpad=gestures"
        if version.startswith(("ram-usb-v35-","ram-usb-v1-mwait-","ram-usb-v1-ap-c3-","ram-usb-v1-ap-package-","ram-usb-v1-ap-platform-")):
            cmdline = (f"srvros.storage=ram srvros.workspace-volume={probe[1]} "
                       f"srvros.desktop-release={release} srvros.capture=cpu-load "
                       "srvros.sensors=cpu srvros.smc=read-only srvros.power=read-only")
        if version.startswith(("ram-usb-rtl8822bu-v1-", "ram-usb-rtl8822bu-v2-", "ram-usb-rtl8822bu-v3-", "ram-usb-rtl8822bu-v4-", "ram-usb-rtl8822bu-v5-", "ram-usb-rtl8822bu-v6-", "ram-usb-rtl8822bu-v7-", "ram-usb-rtl8822bu-v8-", "ram-usb-rtl8822bu-v9-", "ram-usb-rtl8822bu-v10-")):
            if not probe[2]:
                raise ValueError("RTL8822BU capture requires automatic return")
            cmdline = (f"srvros.storage=ram srvros.workspace-volume={probe[1]} "
                       f"srvros.desktop-release={release} srvros.capture=wifi-rtl8822bu")
            if version.startswith("ram-usb-rtl8822bu-v2-"):
                cmdline += "-firmware"
            if version.startswith("ram-usb-rtl8822bu-v3-"):
                cmdline += "-board"
            if version.startswith("ram-usb-rtl8822bu-v4-"):
                cmdline += "-phy"
            if version.startswith("ram-usb-rtl8822bu-v5-"):
                cmdline += "-passive"
            if version.startswith("ram-usb-rtl8822bu-v6-"):
                cmdline += "-wpa2"
            if version.startswith("ram-usb-rtl8822bu-v7-"):
                cmdline += "-desktop"
            if version.startswith("ram-usb-rtl8822bu-v8-"):
                cmdline += "-auto"
            if version.startswith("ram-usb-rtl8822bu-v9-"):
                cmdline += "-replug"
            if version.startswith("ram-usb-rtl8822bu-v10-"):
                cmdline += "-replug-check"
            cmdline += " srvros.startup-journal=1"
        if version.startswith(("ram-usb-rtl8188cu-v1-","ram-usb-rtl8188cu-v2-","ram-usb-rtl8188cu-v3-","ram-usb-rtl8188cu-v4-","ram-usb-rtl8188cu-v5-","ram-usb-rtl8188cu-v6-")):
            if not probe[2]:
                raise ValueError("RTL8188CU identity requires automatic return")
            cmdline = (f"srvros.storage=ram srvros.workspace-volume={probe[1]} "
                       f"srvros.desktop-release={release} srvros.capture=wifi-rtl8188cu")
            if version.startswith("ram-usb-rtl8188cu-v2-"):
                cmdline += "-firmware"
            if version.startswith("ram-usb-rtl8188cu-v3-"):
                cmdline += "-passive"
            if version.startswith("ram-usb-rtl8188cu-v4-"):
                cmdline += "-wpa2"
            if version.startswith("ram-usb-rtl8188cu-v5-"):
                cmdline += "-ip"
            if version.startswith("ram-usb-rtl8188cu-v6-"):
                cmdline += "-desktop"
            cmdline += " srvros.startup-journal=1"
        if version.startswith("ram-usb-v39-"):
            cmdline = (f"srvros.storage=ram srvros.workspace-volume={probe[1]} "
                       f"srvros.desktop-release={release} srvros.capture=wifi srvros.usb-wifi=probe")
        if version.startswith("ram-usb-wifi-cal-v1-") or legacy_wifi_calibration:
            cmdline = (f"srvros.storage=ram srvros.workspace-volume={probe[1]} "
                       f"srvros.desktop-release={release} srvros.capture=wifi-calibration srvros.usb-wifi=probe")
        if version.startswith(("ram-usb-wifi-fw-v1-","ram-usb-wifi-fw-v2-","ram-usb-wifi-fw-v3-","ram-usb-wifi-fw-v4-","ram-usb-wifi-fw-v5-","ram-usb-wifi-fw-v6-","ram-usb-wifi-fw-v7-","ram-usb-wifi-fw-v8-","ram-usb-wifi-fw-v9-","ram-usb-wifi-fw-v10-","ram-usb-wifi-fw-v11-","ram-usb-wifi-fw-v12-","ram-usb-wifi-fw-v13-","ram-usb-wifi-fw-v14-","ram-usb-wifi-fw-v15-","ram-usb-wifi-fw-v16-","ram-usb-wifi-fw-v17-","ram-usb-wifi-fw-v18-","ram-usb-wifi-fw-v19-","ram-usb-wifi-fw-v20-","ram-usb-wifi-fw-v21-","ram-usb-wifi-fw-v22-","ram-usb-wifi-fw-v23-","ram-usb-wifi-fw-v24-","ram-usb-wifi-fw-v25-","ram-usb-wifi-fw-v26-","ram-usb-wifi-fw-v27-","ram-usb-wifi-fw-v28-","ram-usb-wifi-fw-v29-","ram-usb-wifi-fw-v30-","ram-usb-wifi-fw-v31-","ram-usb-wifi-fw-v32-","ram-usb-wifi-fw-v33-","ram-usb-wifi-fw-v34-","ram-usb-wifi-fw-v35-","ram-usb-wifi-fw-v36-","ram-usb-wifi-fw-v37-","ram-usb-wifi-fw-v38-","ram-usb-wifi-fw-v39-","ram-usb-wifi-fw-v40-","ram-usb-wifi-fw-v41-","ram-usb-wifi-fw-v42-","ram-usb-wifi-fw-v43-","ram-usb-wifi-fw-v44-","ram-usb-wifi-fw-v45-","ram-usb-wifi-fw-v46-","ram-usb-wifi-fw-v47-","ram-usb-wifi-fw-v48-","ram-usb-wifi-fw-v49-","ram-usb-wifi-fw-v50-","ram-usb-wifi-fw-v51-","ram-usb-wifi-fw-v52-","ram-usb-wifi-fw-v53-","ram-usb-wifi-fw-v54-","ram-usb-wifi-fw-v55-","ram-usb-wifi-fw-v56-","ram-usb-wifi-fw-v57-","ram-usb-wifi-fw-v58-","ram-usb-wifi-fw-v59-","ram-usb-wifi-fw-v60-","ram-usb-wifi-fw-v61-","ram-usb-wifi-fw-v62-","ram-usb-wifi-fw-v63-","ram-usb-wifi-fw-v64-","ram-usb-wifi-fw-v65-","ram-usb-wifi-fw-v66-","ram-usb-wifi-fw-v67-","ram-usb-wifi-fw-v68-","ram-usb-wifi-fw-v69-","ram-usb-wifi-fw-v70-","ram-usb-wifi-fw-v71-","ram-usb-wifi-fw-v72-","ram-usb-wifi-fw-v73-","ram-usb-wifi-fw-v74-","ram-usb-wifi-fw-v75-","ram-usb-wifi-fw-v76-","ram-usb-wifi-fw-v77-","ram-usb-wifi-fw-v78-","ram-usb-wifi-fw-v79-","ram-usb-wifi-fw-v80-","ram-usb-wifi-fw-v81-","ram-usb-wifi-fw-v82-","ram-usb-wifi-fw-v83-","ram-usb-wifi-fw-v84-","ram-usb-wifi-fw-v85-","ram-usb-wifi-fw-v86-","ram-usb-wifi-fw-v87-","ram-usb-wifi-fw-v88-","ram-usb-wifi-fw-v89-","ram-usb-wifi-fw-v90-","ram-usb-wifi-fw-v91-","ram-usb-wifi-fw-v92-","ram-usb-wifi-fw-v93-","ram-usb-wifi-fw-v94-","ram-usb-wifi-fw-v95-","ram-usb-wifi-fw-v96-","ram-usb-wifi-fw-v97-","ram-usb-wifi-fw-v98-","ram-usb-wifi-fw-v99-","ram-usb-wifi-fw-v100-","ram-usb-wifi-fw-v101-","ram-usb-wifi-fw-v102-")):
            cmdline = (f"srvros.storage=ram srvros.workspace-volume={probe[1]} "
                       f"srvros.desktop-release={release} srvros.capture=wifi-firmware srvros.usb-wifi=probe")
        if version.startswith(("ram-usb-wifi-fw-v2-","ram-usb-wifi-fw-v3-","ram-usb-wifi-fw-v4-","ram-usb-wifi-fw-v5-","ram-usb-wifi-fw-v6-","ram-usb-wifi-fw-v7-","ram-usb-wifi-fw-v8-","ram-usb-wifi-fw-v9-","ram-usb-wifi-fw-v10-","ram-usb-wifi-fw-v11-","ram-usb-wifi-fw-v12-","ram-usb-wifi-fw-v13-","ram-usb-wifi-fw-v14-","ram-usb-wifi-fw-v15-","ram-usb-wifi-fw-v16-","ram-usb-wifi-fw-v17-","ram-usb-wifi-fw-v18-","ram-usb-wifi-fw-v19-","ram-usb-wifi-fw-v20-","ram-usb-wifi-fw-v21-","ram-usb-wifi-fw-v22-","ram-usb-wifi-fw-v23-","ram-usb-wifi-fw-v24-","ram-usb-wifi-fw-v25-","ram-usb-wifi-fw-v26-","ram-usb-wifi-fw-v27-","ram-usb-wifi-fw-v28-","ram-usb-wifi-fw-v29-","ram-usb-wifi-fw-v30-","ram-usb-wifi-fw-v31-","ram-usb-wifi-fw-v32-","ram-usb-wifi-fw-v33-","ram-usb-wifi-fw-v34-","ram-usb-wifi-fw-v35-","ram-usb-wifi-fw-v36-","ram-usb-wifi-fw-v37-","ram-usb-wifi-fw-v38-","ram-usb-wifi-fw-v39-","ram-usb-wifi-fw-v40-","ram-usb-wifi-fw-v41-","ram-usb-wifi-fw-v42-","ram-usb-wifi-fw-v43-","ram-usb-wifi-fw-v44-","ram-usb-wifi-fw-v45-","ram-usb-wifi-fw-v46-","ram-usb-wifi-fw-v47-","ram-usb-wifi-fw-v48-","ram-usb-wifi-fw-v49-","ram-usb-wifi-fw-v50-","ram-usb-wifi-fw-v51-","ram-usb-wifi-fw-v52-","ram-usb-wifi-fw-v53-","ram-usb-wifi-fw-v54-","ram-usb-wifi-fw-v55-","ram-usb-wifi-fw-v56-","ram-usb-wifi-fw-v57-","ram-usb-wifi-fw-v58-","ram-usb-wifi-fw-v59-","ram-usb-wifi-fw-v60-","ram-usb-wifi-fw-v61-","ram-usb-wifi-fw-v62-","ram-usb-wifi-fw-v63-","ram-usb-wifi-fw-v64-","ram-usb-wifi-fw-v65-","ram-usb-wifi-fw-v66-","ram-usb-wifi-fw-v67-","ram-usb-wifi-fw-v68-","ram-usb-wifi-fw-v69-","ram-usb-wifi-fw-v70-","ram-usb-wifi-fw-v71-","ram-usb-wifi-fw-v72-","ram-usb-wifi-fw-v73-","ram-usb-wifi-fw-v74-","ram-usb-wifi-fw-v75-","ram-usb-wifi-fw-v76-","ram-usb-wifi-fw-v77-","ram-usb-wifi-fw-v78-","ram-usb-wifi-fw-v79-","ram-usb-wifi-fw-v80-","ram-usb-wifi-fw-v81-","ram-usb-wifi-fw-v82-","ram-usb-wifi-fw-v83-","ram-usb-wifi-fw-v84-","ram-usb-wifi-fw-v85-","ram-usb-wifi-fw-v86-","ram-usb-wifi-fw-v87-","ram-usb-wifi-fw-v88-","ram-usb-wifi-fw-v89-","ram-usb-wifi-fw-v90-","ram-usb-wifi-fw-v91-","ram-usb-wifi-fw-v92-","ram-usb-wifi-fw-v93-","ram-usb-wifi-fw-v94-","ram-usb-wifi-fw-v95-","ram-usb-wifi-fw-v96-","ram-usb-wifi-fw-v97-","ram-usb-wifi-fw-v98-","ram-usb-wifi-fw-v99-","ram-usb-wifi-fw-v100-","ram-usb-wifi-fw-v101-","ram-usb-wifi-fw-v102-")): cmdline += " srvros.wifi-mac-startup=1"
        if version.startswith(("ram-usb-wifi-fw-v3-","ram-usb-wifi-fw-v4-","ram-usb-wifi-fw-v5-","ram-usb-wifi-fw-v6-","ram-usb-wifi-fw-v7-","ram-usb-wifi-fw-v8-","ram-usb-wifi-fw-v9-","ram-usb-wifi-fw-v10-","ram-usb-wifi-fw-v11-","ram-usb-wifi-fw-v12-","ram-usb-wifi-fw-v13-","ram-usb-wifi-fw-v14-","ram-usb-wifi-fw-v15-","ram-usb-wifi-fw-v16-","ram-usb-wifi-fw-v17-","ram-usb-wifi-fw-v18-","ram-usb-wifi-fw-v19-","ram-usb-wifi-fw-v20-","ram-usb-wifi-fw-v21-","ram-usb-wifi-fw-v22-","ram-usb-wifi-fw-v23-","ram-usb-wifi-fw-v24-","ram-usb-wifi-fw-v25-","ram-usb-wifi-fw-v26-","ram-usb-wifi-fw-v27-","ram-usb-wifi-fw-v28-","ram-usb-wifi-fw-v29-","ram-usb-wifi-fw-v30-","ram-usb-wifi-fw-v31-","ram-usb-wifi-fw-v32-","ram-usb-wifi-fw-v33-","ram-usb-wifi-fw-v34-","ram-usb-wifi-fw-v35-","ram-usb-wifi-fw-v36-","ram-usb-wifi-fw-v37-","ram-usb-wifi-fw-v38-","ram-usb-wifi-fw-v39-","ram-usb-wifi-fw-v40-","ram-usb-wifi-fw-v41-","ram-usb-wifi-fw-v42-","ram-usb-wifi-fw-v43-","ram-usb-wifi-fw-v44-","ram-usb-wifi-fw-v45-","ram-usb-wifi-fw-v46-","ram-usb-wifi-fw-v47-","ram-usb-wifi-fw-v48-","ram-usb-wifi-fw-v49-","ram-usb-wifi-fw-v50-","ram-usb-wifi-fw-v51-","ram-usb-wifi-fw-v52-","ram-usb-wifi-fw-v53-","ram-usb-wifi-fw-v54-","ram-usb-wifi-fw-v55-","ram-usb-wifi-fw-v56-","ram-usb-wifi-fw-v57-","ram-usb-wifi-fw-v58-","ram-usb-wifi-fw-v59-","ram-usb-wifi-fw-v60-","ram-usb-wifi-fw-v61-","ram-usb-wifi-fw-v62-","ram-usb-wifi-fw-v63-","ram-usb-wifi-fw-v64-","ram-usb-wifi-fw-v65-","ram-usb-wifi-fw-v66-","ram-usb-wifi-fw-v67-","ram-usb-wifi-fw-v68-","ram-usb-wifi-fw-v69-","ram-usb-wifi-fw-v70-","ram-usb-wifi-fw-v71-","ram-usb-wifi-fw-v72-","ram-usb-wifi-fw-v73-","ram-usb-wifi-fw-v74-","ram-usb-wifi-fw-v75-","ram-usb-wifi-fw-v76-","ram-usb-wifi-fw-v77-","ram-usb-wifi-fw-v78-","ram-usb-wifi-fw-v79-","ram-usb-wifi-fw-v80-","ram-usb-wifi-fw-v81-","ram-usb-wifi-fw-v82-","ram-usb-wifi-fw-v83-","ram-usb-wifi-fw-v84-","ram-usb-wifi-fw-v85-","ram-usb-wifi-fw-v86-","ram-usb-wifi-fw-v87-","ram-usb-wifi-fw-v88-","ram-usb-wifi-fw-v89-","ram-usb-wifi-fw-v90-","ram-usb-wifi-fw-v91-","ram-usb-wifi-fw-v92-","ram-usb-wifi-fw-v93-","ram-usb-wifi-fw-v94-","ram-usb-wifi-fw-v95-","ram-usb-wifi-fw-v96-","ram-usb-wifi-fw-v97-","ram-usb-wifi-fw-v98-","ram-usb-wifi-fw-v99-","ram-usb-wifi-fw-v100-","ram-usb-wifi-fw-v101-","ram-usb-wifi-fw-v102-")): cmdline += " srvros.wifi-mcu-probe=1"
        if version.startswith(("ram-usb-wifi-fw-v4-","ram-usb-wifi-fw-v5-","ram-usb-wifi-fw-v6-","ram-usb-wifi-fw-v7-","ram-usb-wifi-fw-v8-","ram-usb-wifi-fw-v9-","ram-usb-wifi-fw-v10-","ram-usb-wifi-fw-v11-","ram-usb-wifi-fw-v12-","ram-usb-wifi-fw-v13-","ram-usb-wifi-fw-v14-","ram-usb-wifi-fw-v15-","ram-usb-wifi-fw-v16-","ram-usb-wifi-fw-v17-","ram-usb-wifi-fw-v18-","ram-usb-wifi-fw-v19-","ram-usb-wifi-fw-v20-","ram-usb-wifi-fw-v21-","ram-usb-wifi-fw-v22-","ram-usb-wifi-fw-v23-","ram-usb-wifi-fw-v24-","ram-usb-wifi-fw-v25-","ram-usb-wifi-fw-v26-","ram-usb-wifi-fw-v27-","ram-usb-wifi-fw-v28-","ram-usb-wifi-fw-v29-","ram-usb-wifi-fw-v30-","ram-usb-wifi-fw-v31-","ram-usb-wifi-fw-v32-","ram-usb-wifi-fw-v33-","ram-usb-wifi-fw-v34-","ram-usb-wifi-fw-v35-","ram-usb-wifi-fw-v36-","ram-usb-wifi-fw-v37-","ram-usb-wifi-fw-v38-","ram-usb-wifi-fw-v39-","ram-usb-wifi-fw-v40-","ram-usb-wifi-fw-v41-","ram-usb-wifi-fw-v42-","ram-usb-wifi-fw-v43-","ram-usb-wifi-fw-v44-","ram-usb-wifi-fw-v45-","ram-usb-wifi-fw-v46-","ram-usb-wifi-fw-v47-","ram-usb-wifi-fw-v48-","ram-usb-wifi-fw-v49-","ram-usb-wifi-fw-v50-","ram-usb-wifi-fw-v51-","ram-usb-wifi-fw-v52-","ram-usb-wifi-fw-v53-","ram-usb-wifi-fw-v54-","ram-usb-wifi-fw-v55-","ram-usb-wifi-fw-v56-","ram-usb-wifi-fw-v57-","ram-usb-wifi-fw-v58-","ram-usb-wifi-fw-v59-","ram-usb-wifi-fw-v60-","ram-usb-wifi-fw-v61-","ram-usb-wifi-fw-v62-","ram-usb-wifi-fw-v63-","ram-usb-wifi-fw-v64-","ram-usb-wifi-fw-v65-","ram-usb-wifi-fw-v66-","ram-usb-wifi-fw-v67-","ram-usb-wifi-fw-v68-","ram-usb-wifi-fw-v69-","ram-usb-wifi-fw-v70-","ram-usb-wifi-fw-v71-","ram-usb-wifi-fw-v72-","ram-usb-wifi-fw-v73-","ram-usb-wifi-fw-v74-","ram-usb-wifi-fw-v75-","ram-usb-wifi-fw-v76-","ram-usb-wifi-fw-v77-","ram-usb-wifi-fw-v78-","ram-usb-wifi-fw-v79-","ram-usb-wifi-fw-v80-","ram-usb-wifi-fw-v81-","ram-usb-wifi-fw-v82-","ram-usb-wifi-fw-v83-","ram-usb-wifi-fw-v84-","ram-usb-wifi-fw-v85-","ram-usb-wifi-fw-v86-","ram-usb-wifi-fw-v87-","ram-usb-wifi-fw-v88-","ram-usb-wifi-fw-v89-","ram-usb-wifi-fw-v90-","ram-usb-wifi-fw-v91-","ram-usb-wifi-fw-v92-","ram-usb-wifi-fw-v93-","ram-usb-wifi-fw-v94-","ram-usb-wifi-fw-v95-","ram-usb-wifi-fw-v96-","ram-usb-wifi-fw-v97-","ram-usb-wifi-fw-v98-","ram-usb-wifi-fw-v99-","ram-usb-wifi-fw-v100-","ram-usb-wifi-fw-v101-","ram-usb-wifi-fw-v102-")): cmdline += " srvros.wifi-radio-reset=1"
        if version.startswith(("ram-usb-wifi-fw-v5-","ram-usb-wifi-fw-v6-","ram-usb-wifi-fw-v7-","ram-usb-wifi-fw-v8-","ram-usb-wifi-fw-v9-","ram-usb-wifi-fw-v10-","ram-usb-wifi-fw-v11-","ram-usb-wifi-fw-v12-","ram-usb-wifi-fw-v13-","ram-usb-wifi-fw-v14-","ram-usb-wifi-fw-v15-","ram-usb-wifi-fw-v16-","ram-usb-wifi-fw-v17-","ram-usb-wifi-fw-v18-","ram-usb-wifi-fw-v19-","ram-usb-wifi-fw-v20-","ram-usb-wifi-fw-v21-","ram-usb-wifi-fw-v22-","ram-usb-wifi-fw-v23-","ram-usb-wifi-fw-v24-","ram-usb-wifi-fw-v25-","ram-usb-wifi-fw-v26-","ram-usb-wifi-fw-v27-","ram-usb-wifi-fw-v28-","ram-usb-wifi-fw-v29-","ram-usb-wifi-fw-v30-","ram-usb-wifi-fw-v31-","ram-usb-wifi-fw-v32-","ram-usb-wifi-fw-v33-","ram-usb-wifi-fw-v34-","ram-usb-wifi-fw-v35-","ram-usb-wifi-fw-v36-","ram-usb-wifi-fw-v37-","ram-usb-wifi-fw-v38-","ram-usb-wifi-fw-v39-","ram-usb-wifi-fw-v40-","ram-usb-wifi-fw-v41-","ram-usb-wifi-fw-v42-","ram-usb-wifi-fw-v43-","ram-usb-wifi-fw-v44-","ram-usb-wifi-fw-v45-","ram-usb-wifi-fw-v46-","ram-usb-wifi-fw-v47-","ram-usb-wifi-fw-v48-","ram-usb-wifi-fw-v49-","ram-usb-wifi-fw-v50-","ram-usb-wifi-fw-v51-","ram-usb-wifi-fw-v52-","ram-usb-wifi-fw-v53-","ram-usb-wifi-fw-v54-","ram-usb-wifi-fw-v55-","ram-usb-wifi-fw-v56-","ram-usb-wifi-fw-v57-","ram-usb-wifi-fw-v58-","ram-usb-wifi-fw-v59-","ram-usb-wifi-fw-v60-","ram-usb-wifi-fw-v61-","ram-usb-wifi-fw-v62-","ram-usb-wifi-fw-v63-","ram-usb-wifi-fw-v64-","ram-usb-wifi-fw-v65-","ram-usb-wifi-fw-v66-","ram-usb-wifi-fw-v67-","ram-usb-wifi-fw-v68-","ram-usb-wifi-fw-v69-","ram-usb-wifi-fw-v70-","ram-usb-wifi-fw-v71-","ram-usb-wifi-fw-v72-","ram-usb-wifi-fw-v73-","ram-usb-wifi-fw-v74-","ram-usb-wifi-fw-v75-","ram-usb-wifi-fw-v76-","ram-usb-wifi-fw-v77-","ram-usb-wifi-fw-v78-","ram-usb-wifi-fw-v79-","ram-usb-wifi-fw-v80-","ram-usb-wifi-fw-v81-","ram-usb-wifi-fw-v82-","ram-usb-wifi-fw-v83-","ram-usb-wifi-fw-v84-","ram-usb-wifi-fw-v85-","ram-usb-wifi-fw-v86-","ram-usb-wifi-fw-v87-","ram-usb-wifi-fw-v88-","ram-usb-wifi-fw-v89-","ram-usb-wifi-fw-v90-","ram-usb-wifi-fw-v91-","ram-usb-wifi-fw-v92-","ram-usb-wifi-fw-v93-","ram-usb-wifi-fw-v94-","ram-usb-wifi-fw-v95-","ram-usb-wifi-fw-v96-","ram-usb-wifi-fw-v97-","ram-usb-wifi-fw-v98-","ram-usb-wifi-fw-v99-","ram-usb-wifi-fw-v100-","ram-usb-wifi-fw-v101-","ram-usb-wifi-fw-v102-")): cmdline += " srvros.wifi-write-probe=1"
        if version.startswith(("ram-usb-wifi-fw-v6-","ram-usb-wifi-fw-v7-","ram-usb-wifi-fw-v8-","ram-usb-wifi-fw-v9-","ram-usb-wifi-fw-v10-","ram-usb-wifi-fw-v11-","ram-usb-wifi-fw-v12-","ram-usb-wifi-fw-v13-","ram-usb-wifi-fw-v14-","ram-usb-wifi-fw-v15-","ram-usb-wifi-fw-v16-","ram-usb-wifi-fw-v17-","ram-usb-wifi-fw-v18-","ram-usb-wifi-fw-v19-","ram-usb-wifi-fw-v20-","ram-usb-wifi-fw-v21-","ram-usb-wifi-fw-v22-","ram-usb-wifi-fw-v23-","ram-usb-wifi-fw-v24-","ram-usb-wifi-fw-v25-","ram-usb-wifi-fw-v26-","ram-usb-wifi-fw-v27-","ram-usb-wifi-fw-v28-","ram-usb-wifi-fw-v29-","ram-usb-wifi-fw-v30-","ram-usb-wifi-fw-v31-","ram-usb-wifi-fw-v32-","ram-usb-wifi-fw-v33-","ram-usb-wifi-fw-v34-","ram-usb-wifi-fw-v35-","ram-usb-wifi-fw-v36-","ram-usb-wifi-fw-v37-","ram-usb-wifi-fw-v38-","ram-usb-wifi-fw-v39-","ram-usb-wifi-fw-v40-","ram-usb-wifi-fw-v41-","ram-usb-wifi-fw-v42-","ram-usb-wifi-fw-v43-","ram-usb-wifi-fw-v44-","ram-usb-wifi-fw-v45-","ram-usb-wifi-fw-v46-","ram-usb-wifi-fw-v47-","ram-usb-wifi-fw-v48-","ram-usb-wifi-fw-v49-","ram-usb-wifi-fw-v50-","ram-usb-wifi-fw-v51-","ram-usb-wifi-fw-v52-","ram-usb-wifi-fw-v53-","ram-usb-wifi-fw-v54-","ram-usb-wifi-fw-v55-","ram-usb-wifi-fw-v56-","ram-usb-wifi-fw-v57-","ram-usb-wifi-fw-v58-","ram-usb-wifi-fw-v59-","ram-usb-wifi-fw-v60-","ram-usb-wifi-fw-v61-","ram-usb-wifi-fw-v62-","ram-usb-wifi-fw-v63-","ram-usb-wifi-fw-v64-","ram-usb-wifi-fw-v65-","ram-usb-wifi-fw-v66-","ram-usb-wifi-fw-v67-","ram-usb-wifi-fw-v68-","ram-usb-wifi-fw-v69-","ram-usb-wifi-fw-v70-","ram-usb-wifi-fw-v71-","ram-usb-wifi-fw-v72-","ram-usb-wifi-fw-v73-","ram-usb-wifi-fw-v74-","ram-usb-wifi-fw-v75-","ram-usb-wifi-fw-v76-","ram-usb-wifi-fw-v77-","ram-usb-wifi-fw-v78-","ram-usb-wifi-fw-v79-","ram-usb-wifi-fw-v80-","ram-usb-wifi-fw-v81-","ram-usb-wifi-fw-v82-","ram-usb-wifi-fw-v83-","ram-usb-wifi-fw-v84-","ram-usb-wifi-fw-v85-","ram-usb-wifi-fw-v86-","ram-usb-wifi-fw-v87-","ram-usb-wifi-fw-v88-","ram-usb-wifi-fw-v89-","ram-usb-wifi-fw-v90-","ram-usb-wifi-fw-v91-","ram-usb-wifi-fw-v92-","ram-usb-wifi-fw-v93-","ram-usb-wifi-fw-v94-","ram-usb-wifi-fw-v95-","ram-usb-wifi-fw-v96-","ram-usb-wifi-fw-v97-","ram-usb-wifi-fw-v98-","ram-usb-wifi-fw-v99-","ram-usb-wifi-fw-v100-","ram-usb-wifi-fw-v101-","ram-usb-wifi-fw-v102-")): cmdline += " srvros.wifi-pair-probe=1"
        if version.startswith(("ram-usb-wifi-fw-v7-","ram-usb-wifi-fw-v8-","ram-usb-wifi-fw-v9-","ram-usb-wifi-fw-v10-","ram-usb-wifi-fw-v11-","ram-usb-wifi-fw-v12-","ram-usb-wifi-fw-v13-","ram-usb-wifi-fw-v14-","ram-usb-wifi-fw-v15-","ram-usb-wifi-fw-v16-","ram-usb-wifi-fw-v17-","ram-usb-wifi-fw-v18-","ram-usb-wifi-fw-v19-","ram-usb-wifi-fw-v20-","ram-usb-wifi-fw-v21-","ram-usb-wifi-fw-v22-","ram-usb-wifi-fw-v23-","ram-usb-wifi-fw-v24-","ram-usb-wifi-fw-v25-","ram-usb-wifi-fw-v26-","ram-usb-wifi-fw-v27-","ram-usb-wifi-fw-v28-","ram-usb-wifi-fw-v29-","ram-usb-wifi-fw-v30-","ram-usb-wifi-fw-v31-","ram-usb-wifi-fw-v32-","ram-usb-wifi-fw-v33-","ram-usb-wifi-fw-v34-","ram-usb-wifi-fw-v35-","ram-usb-wifi-fw-v36-","ram-usb-wifi-fw-v37-","ram-usb-wifi-fw-v38-","ram-usb-wifi-fw-v39-","ram-usb-wifi-fw-v40-","ram-usb-wifi-fw-v41-","ram-usb-wifi-fw-v42-","ram-usb-wifi-fw-v43-","ram-usb-wifi-fw-v44-","ram-usb-wifi-fw-v45-","ram-usb-wifi-fw-v46-","ram-usb-wifi-fw-v47-","ram-usb-wifi-fw-v48-","ram-usb-wifi-fw-v49-","ram-usb-wifi-fw-v50-","ram-usb-wifi-fw-v51-","ram-usb-wifi-fw-v52-","ram-usb-wifi-fw-v53-","ram-usb-wifi-fw-v54-","ram-usb-wifi-fw-v55-","ram-usb-wifi-fw-v56-","ram-usb-wifi-fw-v57-","ram-usb-wifi-fw-v58-","ram-usb-wifi-fw-v59-","ram-usb-wifi-fw-v60-","ram-usb-wifi-fw-v61-","ram-usb-wifi-fw-v62-","ram-usb-wifi-fw-v63-","ram-usb-wifi-fw-v64-","ram-usb-wifi-fw-v65-","ram-usb-wifi-fw-v66-","ram-usb-wifi-fw-v67-","ram-usb-wifi-fw-v68-","ram-usb-wifi-fw-v69-","ram-usb-wifi-fw-v70-","ram-usb-wifi-fw-v71-","ram-usb-wifi-fw-v72-","ram-usb-wifi-fw-v73-","ram-usb-wifi-fw-v74-","ram-usb-wifi-fw-v75-","ram-usb-wifi-fw-v76-","ram-usb-wifi-fw-v77-","ram-usb-wifi-fw-v78-","ram-usb-wifi-fw-v79-","ram-usb-wifi-fw-v80-","ram-usb-wifi-fw-v81-","ram-usb-wifi-fw-v82-","ram-usb-wifi-fw-v83-","ram-usb-wifi-fw-v84-","ram-usb-wifi-fw-v85-","ram-usb-wifi-fw-v86-","ram-usb-wifi-fw-v87-","ram-usb-wifi-fw-v88-","ram-usb-wifi-fw-v89-","ram-usb-wifi-fw-v90-","ram-usb-wifi-fw-v91-","ram-usb-wifi-fw-v92-","ram-usb-wifi-fw-v93-","ram-usb-wifi-fw-v94-","ram-usb-wifi-fw-v95-","ram-usb-wifi-fw-v96-","ram-usb-wifi-fw-v97-","ram-usb-wifi-fw-v98-","ram-usb-wifi-fw-v99-","ram-usb-wifi-fw-v100-","ram-usb-wifi-fw-v101-","ram-usb-wifi-fw-v102-")): cmdline += " srvros.wifi-timing-probe=1"
        if version.startswith(("ram-usb-wifi-fw-v8-","ram-usb-wifi-fw-v9-","ram-usb-wifi-fw-v10-","ram-usb-wifi-fw-v11-","ram-usb-wifi-fw-v12-","ram-usb-wifi-fw-v13-","ram-usb-wifi-fw-v14-","ram-usb-wifi-fw-v15-","ram-usb-wifi-fw-v16-","ram-usb-wifi-fw-v17-","ram-usb-wifi-fw-v18-","ram-usb-wifi-fw-v19-","ram-usb-wifi-fw-v20-","ram-usb-wifi-fw-v21-","ram-usb-wifi-fw-v22-","ram-usb-wifi-fw-v23-","ram-usb-wifi-fw-v24-","ram-usb-wifi-fw-v25-","ram-usb-wifi-fw-v26-","ram-usb-wifi-fw-v27-","ram-usb-wifi-fw-v28-","ram-usb-wifi-fw-v29-","ram-usb-wifi-fw-v30-","ram-usb-wifi-fw-v31-","ram-usb-wifi-fw-v32-","ram-usb-wifi-fw-v33-","ram-usb-wifi-fw-v34-","ram-usb-wifi-fw-v35-","ram-usb-wifi-fw-v36-","ram-usb-wifi-fw-v37-","ram-usb-wifi-fw-v38-","ram-usb-wifi-fw-v39-","ram-usb-wifi-fw-v40-","ram-usb-wifi-fw-v41-","ram-usb-wifi-fw-v42-","ram-usb-wifi-fw-v43-","ram-usb-wifi-fw-v44-","ram-usb-wifi-fw-v45-","ram-usb-wifi-fw-v46-","ram-usb-wifi-fw-v47-","ram-usb-wifi-fw-v48-","ram-usb-wifi-fw-v49-","ram-usb-wifi-fw-v50-","ram-usb-wifi-fw-v51-","ram-usb-wifi-fw-v52-","ram-usb-wifi-fw-v53-","ram-usb-wifi-fw-v54-","ram-usb-wifi-fw-v55-","ram-usb-wifi-fw-v56-","ram-usb-wifi-fw-v57-","ram-usb-wifi-fw-v58-","ram-usb-wifi-fw-v59-","ram-usb-wifi-fw-v60-","ram-usb-wifi-fw-v61-","ram-usb-wifi-fw-v62-","ram-usb-wifi-fw-v63-","ram-usb-wifi-fw-v64-","ram-usb-wifi-fw-v65-","ram-usb-wifi-fw-v66-","ram-usb-wifi-fw-v67-","ram-usb-wifi-fw-v68-","ram-usb-wifi-fw-v69-","ram-usb-wifi-fw-v70-","ram-usb-wifi-fw-v71-","ram-usb-wifi-fw-v72-","ram-usb-wifi-fw-v73-","ram-usb-wifi-fw-v74-","ram-usb-wifi-fw-v75-","ram-usb-wifi-fw-v76-","ram-usb-wifi-fw-v77-","ram-usb-wifi-fw-v78-","ram-usb-wifi-fw-v79-","ram-usb-wifi-fw-v80-","ram-usb-wifi-fw-v81-","ram-usb-wifi-fw-v82-","ram-usb-wifi-fw-v83-","ram-usb-wifi-fw-v84-","ram-usb-wifi-fw-v85-","ram-usb-wifi-fw-v86-","ram-usb-wifi-fw-v87-","ram-usb-wifi-fw-v88-","ram-usb-wifi-fw-v89-","ram-usb-wifi-fw-v90-","ram-usb-wifi-fw-v91-","ram-usb-wifi-fw-v92-","ram-usb-wifi-fw-v93-","ram-usb-wifi-fw-v94-","ram-usb-wifi-fw-v95-","ram-usb-wifi-fw-v96-","ram-usb-wifi-fw-v97-","ram-usb-wifi-fw-v98-","ram-usb-wifi-fw-v99-","ram-usb-wifi-fw-v100-","ram-usb-wifi-fw-v101-","ram-usb-wifi-fw-v102-")): cmdline += " srvros.wifi-mac-basics=1"
        if version.startswith(("ram-usb-wifi-fw-v9-","ram-usb-wifi-fw-v10-","ram-usb-wifi-fw-v11-","ram-usb-wifi-fw-v12-","ram-usb-wifi-fw-v13-","ram-usb-wifi-fw-v14-","ram-usb-wifi-fw-v15-","ram-usb-wifi-fw-v16-","ram-usb-wifi-fw-v17-","ram-usb-wifi-fw-v18-","ram-usb-wifi-fw-v19-","ram-usb-wifi-fw-v20-","ram-usb-wifi-fw-v21-","ram-usb-wifi-fw-v22-","ram-usb-wifi-fw-v23-","ram-usb-wifi-fw-v24-","ram-usb-wifi-fw-v25-","ram-usb-wifi-fw-v26-","ram-usb-wifi-fw-v27-","ram-usb-wifi-fw-v28-","ram-usb-wifi-fw-v29-","ram-usb-wifi-fw-v30-","ram-usb-wifi-fw-v31-","ram-usb-wifi-fw-v32-","ram-usb-wifi-fw-v33-","ram-usb-wifi-fw-v34-","ram-usb-wifi-fw-v35-","ram-usb-wifi-fw-v36-","ram-usb-wifi-fw-v37-","ram-usb-wifi-fw-v38-","ram-usb-wifi-fw-v39-","ram-usb-wifi-fw-v40-","ram-usb-wifi-fw-v41-","ram-usb-wifi-fw-v42-","ram-usb-wifi-fw-v43-","ram-usb-wifi-fw-v44-","ram-usb-wifi-fw-v45-","ram-usb-wifi-fw-v46-","ram-usb-wifi-fw-v47-","ram-usb-wifi-fw-v48-","ram-usb-wifi-fw-v49-","ram-usb-wifi-fw-v50-","ram-usb-wifi-fw-v51-","ram-usb-wifi-fw-v52-","ram-usb-wifi-fw-v53-","ram-usb-wifi-fw-v54-","ram-usb-wifi-fw-v55-","ram-usb-wifi-fw-v56-","ram-usb-wifi-fw-v57-","ram-usb-wifi-fw-v58-","ram-usb-wifi-fw-v59-","ram-usb-wifi-fw-v60-","ram-usb-wifi-fw-v61-","ram-usb-wifi-fw-v62-","ram-usb-wifi-fw-v63-","ram-usb-wifi-fw-v64-","ram-usb-wifi-fw-v65-","ram-usb-wifi-fw-v66-","ram-usb-wifi-fw-v67-","ram-usb-wifi-fw-v68-","ram-usb-wifi-fw-v69-","ram-usb-wifi-fw-v70-","ram-usb-wifi-fw-v71-","ram-usb-wifi-fw-v72-","ram-usb-wifi-fw-v73-","ram-usb-wifi-fw-v74-","ram-usb-wifi-fw-v75-","ram-usb-wifi-fw-v76-","ram-usb-wifi-fw-v77-","ram-usb-wifi-fw-v78-","ram-usb-wifi-fw-v79-","ram-usb-wifi-fw-v80-","ram-usb-wifi-fw-v81-","ram-usb-wifi-fw-v82-","ram-usb-wifi-fw-v83-","ram-usb-wifi-fw-v84-","ram-usb-wifi-fw-v85-","ram-usb-wifi-fw-v86-","ram-usb-wifi-fw-v87-","ram-usb-wifi-fw-v88-","ram-usb-wifi-fw-v89-","ram-usb-wifi-fw-v90-","ram-usb-wifi-fw-v91-","ram-usb-wifi-fw-v92-","ram-usb-wifi-fw-v93-","ram-usb-wifi-fw-v94-","ram-usb-wifi-fw-v95-","ram-usb-wifi-fw-v96-","ram-usb-wifi-fw-v97-","ram-usb-wifi-fw-v98-","ram-usb-wifi-fw-v99-","ram-usb-wifi-fw-v100-","ram-usb-wifi-fw-v101-","ram-usb-wifi-fw-v102-")): cmdline += " srvros.wifi-mac-format=1"
        if version.startswith(("ram-usb-wifi-fw-v10-","ram-usb-wifi-fw-v11-","ram-usb-wifi-fw-v12-","ram-usb-wifi-fw-v13-","ram-usb-wifi-fw-v14-","ram-usb-wifi-fw-v15-","ram-usb-wifi-fw-v16-","ram-usb-wifi-fw-v17-","ram-usb-wifi-fw-v18-","ram-usb-wifi-fw-v19-","ram-usb-wifi-fw-v20-","ram-usb-wifi-fw-v21-","ram-usb-wifi-fw-v22-","ram-usb-wifi-fw-v23-","ram-usb-wifi-fw-v24-","ram-usb-wifi-fw-v25-","ram-usb-wifi-fw-v26-","ram-usb-wifi-fw-v27-","ram-usb-wifi-fw-v28-","ram-usb-wifi-fw-v29-","ram-usb-wifi-fw-v30-","ram-usb-wifi-fw-v31-","ram-usb-wifi-fw-v32-","ram-usb-wifi-fw-v33-","ram-usb-wifi-fw-v34-","ram-usb-wifi-fw-v35-","ram-usb-wifi-fw-v36-","ram-usb-wifi-fw-v37-","ram-usb-wifi-fw-v38-","ram-usb-wifi-fw-v39-","ram-usb-wifi-fw-v40-","ram-usb-wifi-fw-v41-","ram-usb-wifi-fw-v42-","ram-usb-wifi-fw-v43-","ram-usb-wifi-fw-v44-","ram-usb-wifi-fw-v45-","ram-usb-wifi-fw-v46-","ram-usb-wifi-fw-v47-","ram-usb-wifi-fw-v48-","ram-usb-wifi-fw-v49-","ram-usb-wifi-fw-v50-","ram-usb-wifi-fw-v51-","ram-usb-wifi-fw-v52-","ram-usb-wifi-fw-v53-","ram-usb-wifi-fw-v54-","ram-usb-wifi-fw-v55-","ram-usb-wifi-fw-v56-","ram-usb-wifi-fw-v57-","ram-usb-wifi-fw-v58-","ram-usb-wifi-fw-v59-","ram-usb-wifi-fw-v60-","ram-usb-wifi-fw-v61-","ram-usb-wifi-fw-v62-","ram-usb-wifi-fw-v63-","ram-usb-wifi-fw-v64-","ram-usb-wifi-fw-v65-","ram-usb-wifi-fw-v66-","ram-usb-wifi-fw-v67-","ram-usb-wifi-fw-v68-","ram-usb-wifi-fw-v69-","ram-usb-wifi-fw-v70-","ram-usb-wifi-fw-v71-","ram-usb-wifi-fw-v72-","ram-usb-wifi-fw-v73-","ram-usb-wifi-fw-v74-","ram-usb-wifi-fw-v75-","ram-usb-wifi-fw-v76-","ram-usb-wifi-fw-v77-","ram-usb-wifi-fw-v78-","ram-usb-wifi-fw-v79-","ram-usb-wifi-fw-v80-","ram-usb-wifi-fw-v81-","ram-usb-wifi-fw-v82-","ram-usb-wifi-fw-v83-","ram-usb-wifi-fw-v84-","ram-usb-wifi-fw-v85-","ram-usb-wifi-fw-v86-","ram-usb-wifi-fw-v87-","ram-usb-wifi-fw-v88-","ram-usb-wifi-fw-v89-","ram-usb-wifi-fw-v90-","ram-usb-wifi-fw-v91-","ram-usb-wifi-fw-v92-","ram-usb-wifi-fw-v93-","ram-usb-wifi-fw-v94-","ram-usb-wifi-fw-v95-","ram-usb-wifi-fw-v96-","ram-usb-wifi-fw-v97-","ram-usb-wifi-fw-v98-","ram-usb-wifi-fw-v99-","ram-usb-wifi-fw-v100-","ram-usb-wifi-fw-v101-","ram-usb-wifi-fw-v102-")): cmdline += " srvros.wifi-bbp-ready=1"
        if version.startswith(("ram-usb-wifi-fw-v11-","ram-usb-wifi-fw-v12-","ram-usb-wifi-fw-v13-","ram-usb-wifi-fw-v14-","ram-usb-wifi-fw-v15-","ram-usb-wifi-fw-v16-","ram-usb-wifi-fw-v17-","ram-usb-wifi-fw-v18-","ram-usb-wifi-fw-v19-","ram-usb-wifi-fw-v20-","ram-usb-wifi-fw-v21-","ram-usb-wifi-fw-v22-","ram-usb-wifi-fw-v23-","ram-usb-wifi-fw-v24-","ram-usb-wifi-fw-v25-","ram-usb-wifi-fw-v26-","ram-usb-wifi-fw-v27-","ram-usb-wifi-fw-v28-","ram-usb-wifi-fw-v29-","ram-usb-wifi-fw-v30-","ram-usb-wifi-fw-v31-","ram-usb-wifi-fw-v32-","ram-usb-wifi-fw-v33-","ram-usb-wifi-fw-v34-","ram-usb-wifi-fw-v35-","ram-usb-wifi-fw-v36-","ram-usb-wifi-fw-v37-","ram-usb-wifi-fw-v38-","ram-usb-wifi-fw-v39-","ram-usb-wifi-fw-v40-","ram-usb-wifi-fw-v41-","ram-usb-wifi-fw-v42-","ram-usb-wifi-fw-v43-","ram-usb-wifi-fw-v44-","ram-usb-wifi-fw-v45-","ram-usb-wifi-fw-v46-","ram-usb-wifi-fw-v47-","ram-usb-wifi-fw-v48-","ram-usb-wifi-fw-v49-","ram-usb-wifi-fw-v50-","ram-usb-wifi-fw-v51-","ram-usb-wifi-fw-v52-","ram-usb-wifi-fw-v53-","ram-usb-wifi-fw-v54-","ram-usb-wifi-fw-v55-","ram-usb-wifi-fw-v56-","ram-usb-wifi-fw-v57-","ram-usb-wifi-fw-v58-","ram-usb-wifi-fw-v59-","ram-usb-wifi-fw-v60-","ram-usb-wifi-fw-v61-","ram-usb-wifi-fw-v62-","ram-usb-wifi-fw-v63-","ram-usb-wifi-fw-v64-","ram-usb-wifi-fw-v65-","ram-usb-wifi-fw-v66-","ram-usb-wifi-fw-v67-","ram-usb-wifi-fw-v68-","ram-usb-wifi-fw-v69-","ram-usb-wifi-fw-v70-","ram-usb-wifi-fw-v71-","ram-usb-wifi-fw-v72-","ram-usb-wifi-fw-v73-","ram-usb-wifi-fw-v74-","ram-usb-wifi-fw-v75-","ram-usb-wifi-fw-v76-","ram-usb-wifi-fw-v77-","ram-usb-wifi-fw-v78-","ram-usb-wifi-fw-v79-","ram-usb-wifi-fw-v80-","ram-usb-wifi-fw-v81-","ram-usb-wifi-fw-v82-","ram-usb-wifi-fw-v83-","ram-usb-wifi-fw-v84-","ram-usb-wifi-fw-v85-","ram-usb-wifi-fw-v86-","ram-usb-wifi-fw-v87-","ram-usb-wifi-fw-v88-","ram-usb-wifi-fw-v89-","ram-usb-wifi-fw-v90-","ram-usb-wifi-fw-v91-","ram-usb-wifi-fw-v92-","ram-usb-wifi-fw-v93-","ram-usb-wifi-fw-v94-","ram-usb-wifi-fw-v95-","ram-usb-wifi-fw-v96-","ram-usb-wifi-fw-v97-","ram-usb-wifi-fw-v98-","ram-usb-wifi-fw-v99-","ram-usb-wifi-fw-v100-","ram-usb-wifi-fw-v101-","ram-usb-wifi-fw-v102-")): cmdline += " srvros.wifi-bbp-core=1"
        if version.startswith(("ram-usb-wifi-fw-v12-","ram-usb-wifi-fw-v13-","ram-usb-wifi-fw-v14-","ram-usb-wifi-fw-v15-","ram-usb-wifi-fw-v16-","ram-usb-wifi-fw-v17-","ram-usb-wifi-fw-v18-","ram-usb-wifi-fw-v19-","ram-usb-wifi-fw-v20-","ram-usb-wifi-fw-v21-","ram-usb-wifi-fw-v22-","ram-usb-wifi-fw-v23-","ram-usb-wifi-fw-v24-","ram-usb-wifi-fw-v25-","ram-usb-wifi-fw-v26-","ram-usb-wifi-fw-v27-","ram-usb-wifi-fw-v28-","ram-usb-wifi-fw-v29-","ram-usb-wifi-fw-v30-","ram-usb-wifi-fw-v31-","ram-usb-wifi-fw-v32-","ram-usb-wifi-fw-v33-","ram-usb-wifi-fw-v34-","ram-usb-wifi-fw-v35-","ram-usb-wifi-fw-v36-","ram-usb-wifi-fw-v37-","ram-usb-wifi-fw-v38-","ram-usb-wifi-fw-v39-","ram-usb-wifi-fw-v40-","ram-usb-wifi-fw-v41-","ram-usb-wifi-fw-v42-","ram-usb-wifi-fw-v43-","ram-usb-wifi-fw-v44-","ram-usb-wifi-fw-v45-","ram-usb-wifi-fw-v46-","ram-usb-wifi-fw-v47-","ram-usb-wifi-fw-v48-","ram-usb-wifi-fw-v49-","ram-usb-wifi-fw-v50-","ram-usb-wifi-fw-v51-","ram-usb-wifi-fw-v52-","ram-usb-wifi-fw-v53-","ram-usb-wifi-fw-v54-","ram-usb-wifi-fw-v55-","ram-usb-wifi-fw-v56-","ram-usb-wifi-fw-v57-","ram-usb-wifi-fw-v58-","ram-usb-wifi-fw-v59-","ram-usb-wifi-fw-v60-","ram-usb-wifi-fw-v61-","ram-usb-wifi-fw-v62-","ram-usb-wifi-fw-v63-","ram-usb-wifi-fw-v64-","ram-usb-wifi-fw-v65-","ram-usb-wifi-fw-v66-","ram-usb-wifi-fw-v67-","ram-usb-wifi-fw-v68-","ram-usb-wifi-fw-v69-","ram-usb-wifi-fw-v70-","ram-usb-wifi-fw-v71-","ram-usb-wifi-fw-v72-","ram-usb-wifi-fw-v73-","ram-usb-wifi-fw-v74-","ram-usb-wifi-fw-v75-","ram-usb-wifi-fw-v76-","ram-usb-wifi-fw-v77-","ram-usb-wifi-fw-v78-","ram-usb-wifi-fw-v79-","ram-usb-wifi-fw-v80-","ram-usb-wifi-fw-v81-","ram-usb-wifi-fw-v82-","ram-usb-wifi-fw-v83-","ram-usb-wifi-fw-v84-","ram-usb-wifi-fw-v85-","ram-usb-wifi-fw-v86-","ram-usb-wifi-fw-v87-","ram-usb-wifi-fw-v88-","ram-usb-wifi-fw-v89-","ram-usb-wifi-fw-v90-","ram-usb-wifi-fw-v91-","ram-usb-wifi-fw-v92-","ram-usb-wifi-fw-v93-","ram-usb-wifi-fw-v94-","ram-usb-wifi-fw-v95-","ram-usb-wifi-fw-v96-","ram-usb-wifi-fw-v97-","ram-usb-wifi-fw-v98-","ram-usb-wifi-fw-v99-","ram-usb-wifi-fw-v100-","ram-usb-wifi-fw-v101-","ram-usb-wifi-fw-v102-")): cmdline += " srvros.wifi-bbp-front=1"
        if version.startswith(("ram-usb-wifi-fw-v13-","ram-usb-wifi-fw-v14-","ram-usb-wifi-fw-v15-","ram-usb-wifi-fw-v16-","ram-usb-wifi-fw-v17-","ram-usb-wifi-fw-v18-","ram-usb-wifi-fw-v19-","ram-usb-wifi-fw-v20-","ram-usb-wifi-fw-v21-","ram-usb-wifi-fw-v22-","ram-usb-wifi-fw-v23-","ram-usb-wifi-fw-v24-","ram-usb-wifi-fw-v25-","ram-usb-wifi-fw-v26-","ram-usb-wifi-fw-v27-","ram-usb-wifi-fw-v28-","ram-usb-wifi-fw-v29-","ram-usb-wifi-fw-v30-","ram-usb-wifi-fw-v31-","ram-usb-wifi-fw-v32-","ram-usb-wifi-fw-v33-","ram-usb-wifi-fw-v34-","ram-usb-wifi-fw-v35-","ram-usb-wifi-fw-v36-","ram-usb-wifi-fw-v37-","ram-usb-wifi-fw-v38-","ram-usb-wifi-fw-v39-","ram-usb-wifi-fw-v40-","ram-usb-wifi-fw-v41-","ram-usb-wifi-fw-v42-","ram-usb-wifi-fw-v43-","ram-usb-wifi-fw-v44-","ram-usb-wifi-fw-v45-","ram-usb-wifi-fw-v46-","ram-usb-wifi-fw-v47-","ram-usb-wifi-fw-v48-","ram-usb-wifi-fw-v49-","ram-usb-wifi-fw-v50-","ram-usb-wifi-fw-v51-","ram-usb-wifi-fw-v52-","ram-usb-wifi-fw-v53-","ram-usb-wifi-fw-v54-","ram-usb-wifi-fw-v55-","ram-usb-wifi-fw-v56-","ram-usb-wifi-fw-v57-","ram-usb-wifi-fw-v58-","ram-usb-wifi-fw-v59-","ram-usb-wifi-fw-v60-","ram-usb-wifi-fw-v61-","ram-usb-wifi-fw-v62-","ram-usb-wifi-fw-v63-","ram-usb-wifi-fw-v64-","ram-usb-wifi-fw-v65-","ram-usb-wifi-fw-v66-","ram-usb-wifi-fw-v67-","ram-usb-wifi-fw-v68-","ram-usb-wifi-fw-v69-","ram-usb-wifi-fw-v70-","ram-usb-wifi-fw-v71-","ram-usb-wifi-fw-v72-","ram-usb-wifi-fw-v73-","ram-usb-wifi-fw-v74-","ram-usb-wifi-fw-v75-","ram-usb-wifi-fw-v76-","ram-usb-wifi-fw-v77-","ram-usb-wifi-fw-v78-","ram-usb-wifi-fw-v79-","ram-usb-wifi-fw-v80-","ram-usb-wifi-fw-v81-","ram-usb-wifi-fw-v82-","ram-usb-wifi-fw-v83-","ram-usb-wifi-fw-v84-","ram-usb-wifi-fw-v85-","ram-usb-wifi-fw-v86-","ram-usb-wifi-fw-v87-","ram-usb-wifi-fw-v88-","ram-usb-wifi-fw-v89-","ram-usb-wifi-fw-v90-","ram-usb-wifi-fw-v91-","ram-usb-wifi-fw-v92-","ram-usb-wifi-fw-v93-","ram-usb-wifi-fw-v94-","ram-usb-wifi-fw-v95-","ram-usb-wifi-fw-v96-","ram-usb-wifi-fw-v97-","ram-usb-wifi-fw-v98-","ram-usb-wifi-fw-v99-","ram-usb-wifi-fw-v100-","ram-usb-wifi-fw-v101-","ram-usb-wifi-fw-v102-")): cmdline += " srvros.wifi-bbp-agc=1"
        if version.startswith(("ram-usb-wifi-fw-v14-","ram-usb-wifi-fw-v15-","ram-usb-wifi-fw-v16-","ram-usb-wifi-fw-v17-","ram-usb-wifi-fw-v18-","ram-usb-wifi-fw-v19-","ram-usb-wifi-fw-v20-","ram-usb-wifi-fw-v21-","ram-usb-wifi-fw-v22-","ram-usb-wifi-fw-v23-","ram-usb-wifi-fw-v24-","ram-usb-wifi-fw-v25-","ram-usb-wifi-fw-v26-","ram-usb-wifi-fw-v27-","ram-usb-wifi-fw-v28-","ram-usb-wifi-fw-v29-","ram-usb-wifi-fw-v30-","ram-usb-wifi-fw-v31-","ram-usb-wifi-fw-v32-","ram-usb-wifi-fw-v33-","ram-usb-wifi-fw-v34-","ram-usb-wifi-fw-v35-","ram-usb-wifi-fw-v36-","ram-usb-wifi-fw-v37-","ram-usb-wifi-fw-v38-","ram-usb-wifi-fw-v39-","ram-usb-wifi-fw-v40-","ram-usb-wifi-fw-v41-","ram-usb-wifi-fw-v42-","ram-usb-wifi-fw-v43-","ram-usb-wifi-fw-v44-","ram-usb-wifi-fw-v45-","ram-usb-wifi-fw-v46-","ram-usb-wifi-fw-v47-","ram-usb-wifi-fw-v48-","ram-usb-wifi-fw-v49-","ram-usb-wifi-fw-v50-","ram-usb-wifi-fw-v51-","ram-usb-wifi-fw-v52-","ram-usb-wifi-fw-v53-","ram-usb-wifi-fw-v54-","ram-usb-wifi-fw-v55-","ram-usb-wifi-fw-v56-","ram-usb-wifi-fw-v57-","ram-usb-wifi-fw-v58-","ram-usb-wifi-fw-v59-","ram-usb-wifi-fw-v60-","ram-usb-wifi-fw-v61-","ram-usb-wifi-fw-v62-","ram-usb-wifi-fw-v63-","ram-usb-wifi-fw-v64-","ram-usb-wifi-fw-v65-","ram-usb-wifi-fw-v66-","ram-usb-wifi-fw-v67-","ram-usb-wifi-fw-v68-","ram-usb-wifi-fw-v69-","ram-usb-wifi-fw-v70-","ram-usb-wifi-fw-v71-","ram-usb-wifi-fw-v72-","ram-usb-wifi-fw-v73-","ram-usb-wifi-fw-v74-","ram-usb-wifi-fw-v75-","ram-usb-wifi-fw-v76-","ram-usb-wifi-fw-v77-","ram-usb-wifi-fw-v78-","ram-usb-wifi-fw-v79-","ram-usb-wifi-fw-v80-","ram-usb-wifi-fw-v81-","ram-usb-wifi-fw-v82-","ram-usb-wifi-fw-v83-","ram-usb-wifi-fw-v84-","ram-usb-wifi-fw-v85-","ram-usb-wifi-fw-v86-","ram-usb-wifi-fw-v87-","ram-usb-wifi-fw-v88-","ram-usb-wifi-fw-v89-","ram-usb-wifi-fw-v90-","ram-usb-wifi-fw-v91-","ram-usb-wifi-fw-v92-","ram-usb-wifi-fw-v93-","ram-usb-wifi-fw-v94-","ram-usb-wifi-fw-v95-","ram-usb-wifi-fw-v96-","ram-usb-wifi-fw-v97-","ram-usb-wifi-fw-v98-","ram-usb-wifi-fw-v99-","ram-usb-wifi-fw-v100-","ram-usb-wifi-fw-v101-","ram-usb-wifi-fw-v102-")): cmdline += " srvros.wifi-bbp-batch=1"
        if version.startswith(("ram-usb-wifi-fw-v15-","ram-usb-wifi-fw-v16-","ram-usb-wifi-fw-v17-","ram-usb-wifi-fw-v18-","ram-usb-wifi-fw-v19-","ram-usb-wifi-fw-v20-","ram-usb-wifi-fw-v21-","ram-usb-wifi-fw-v22-","ram-usb-wifi-fw-v23-","ram-usb-wifi-fw-v24-","ram-usb-wifi-fw-v25-","ram-usb-wifi-fw-v26-","ram-usb-wifi-fw-v27-","ram-usb-wifi-fw-v28-","ram-usb-wifi-fw-v29-","ram-usb-wifi-fw-v30-","ram-usb-wifi-fw-v31-","ram-usb-wifi-fw-v32-","ram-usb-wifi-fw-v33-","ram-usb-wifi-fw-v34-","ram-usb-wifi-fw-v35-","ram-usb-wifi-fw-v36-","ram-usb-wifi-fw-v37-","ram-usb-wifi-fw-v38-","ram-usb-wifi-fw-v39-","ram-usb-wifi-fw-v40-","ram-usb-wifi-fw-v41-","ram-usb-wifi-fw-v42-","ram-usb-wifi-fw-v43-","ram-usb-wifi-fw-v44-","ram-usb-wifi-fw-v45-","ram-usb-wifi-fw-v46-","ram-usb-wifi-fw-v47-","ram-usb-wifi-fw-v48-","ram-usb-wifi-fw-v49-","ram-usb-wifi-fw-v50-","ram-usb-wifi-fw-v51-","ram-usb-wifi-fw-v52-","ram-usb-wifi-fw-v53-","ram-usb-wifi-fw-v54-","ram-usb-wifi-fw-v55-","ram-usb-wifi-fw-v56-","ram-usb-wifi-fw-v57-","ram-usb-wifi-fw-v58-","ram-usb-wifi-fw-v59-","ram-usb-wifi-fw-v60-","ram-usb-wifi-fw-v61-","ram-usb-wifi-fw-v62-","ram-usb-wifi-fw-v63-","ram-usb-wifi-fw-v64-","ram-usb-wifi-fw-v65-","ram-usb-wifi-fw-v66-","ram-usb-wifi-fw-v67-","ram-usb-wifi-fw-v68-","ram-usb-wifi-fw-v69-","ram-usb-wifi-fw-v70-","ram-usb-wifi-fw-v71-","ram-usb-wifi-fw-v72-","ram-usb-wifi-fw-v73-","ram-usb-wifi-fw-v74-","ram-usb-wifi-fw-v75-","ram-usb-wifi-fw-v76-","ram-usb-wifi-fw-v77-","ram-usb-wifi-fw-v78-","ram-usb-wifi-fw-v79-","ram-usb-wifi-fw-v80-","ram-usb-wifi-fw-v81-","ram-usb-wifi-fw-v82-","ram-usb-wifi-fw-v83-","ram-usb-wifi-fw-v84-","ram-usb-wifi-fw-v85-","ram-usb-wifi-fw-v86-","ram-usb-wifi-fw-v87-","ram-usb-wifi-fw-v88-","ram-usb-wifi-fw-v89-","ram-usb-wifi-fw-v90-","ram-usb-wifi-fw-v91-","ram-usb-wifi-fw-v92-","ram-usb-wifi-fw-v93-","ram-usb-wifi-fw-v94-","ram-usb-wifi-fw-v95-","ram-usb-wifi-fw-v96-","ram-usb-wifi-fw-v97-","ram-usb-wifi-fw-v98-","ram-usb-wifi-fw-v99-","ram-usb-wifi-fw-v100-","ram-usb-wifi-fw-v101-","ram-usb-wifi-fw-v102-")): cmdline += " srvros.wifi-compact=1"
        if version.startswith(("ram-usb-wifi-fw-v16-","ram-usb-wifi-fw-v17-","ram-usb-wifi-fw-v18-","ram-usb-wifi-fw-v19-","ram-usb-wifi-fw-v20-","ram-usb-wifi-fw-v21-","ram-usb-wifi-fw-v22-","ram-usb-wifi-fw-v23-","ram-usb-wifi-fw-v24-","ram-usb-wifi-fw-v25-","ram-usb-wifi-fw-v26-","ram-usb-wifi-fw-v27-","ram-usb-wifi-fw-v28-","ram-usb-wifi-fw-v29-","ram-usb-wifi-fw-v30-","ram-usb-wifi-fw-v31-","ram-usb-wifi-fw-v32-","ram-usb-wifi-fw-v33-","ram-usb-wifi-fw-v34-","ram-usb-wifi-fw-v35-","ram-usb-wifi-fw-v36-","ram-usb-wifi-fw-v37-","ram-usb-wifi-fw-v38-","ram-usb-wifi-fw-v39-","ram-usb-wifi-fw-v40-","ram-usb-wifi-fw-v41-","ram-usb-wifi-fw-v42-","ram-usb-wifi-fw-v43-","ram-usb-wifi-fw-v44-","ram-usb-wifi-fw-v45-","ram-usb-wifi-fw-v46-","ram-usb-wifi-fw-v47-","ram-usb-wifi-fw-v48-","ram-usb-wifi-fw-v49-","ram-usb-wifi-fw-v50-","ram-usb-wifi-fw-v51-","ram-usb-wifi-fw-v52-","ram-usb-wifi-fw-v53-","ram-usb-wifi-fw-v54-","ram-usb-wifi-fw-v55-","ram-usb-wifi-fw-v56-","ram-usb-wifi-fw-v57-","ram-usb-wifi-fw-v58-","ram-usb-wifi-fw-v59-","ram-usb-wifi-fw-v60-","ram-usb-wifi-fw-v61-","ram-usb-wifi-fw-v62-","ram-usb-wifi-fw-v63-","ram-usb-wifi-fw-v64-","ram-usb-wifi-fw-v65-","ram-usb-wifi-fw-v66-","ram-usb-wifi-fw-v67-","ram-usb-wifi-fw-v68-","ram-usb-wifi-fw-v69-","ram-usb-wifi-fw-v70-","ram-usb-wifi-fw-v71-","ram-usb-wifi-fw-v72-","ram-usb-wifi-fw-v73-","ram-usb-wifi-fw-v74-","ram-usb-wifi-fw-v75-","ram-usb-wifi-fw-v76-","ram-usb-wifi-fw-v77-","ram-usb-wifi-fw-v78-","ram-usb-wifi-fw-v79-","ram-usb-wifi-fw-v80-","ram-usb-wifi-fw-v81-","ram-usb-wifi-fw-v82-","ram-usb-wifi-fw-v83-","ram-usb-wifi-fw-v84-","ram-usb-wifi-fw-v85-","ram-usb-wifi-fw-v86-","ram-usb-wifi-fw-v87-","ram-usb-wifi-fw-v88-","ram-usb-wifi-fw-v89-","ram-usb-wifi-fw-v90-","ram-usb-wifi-fw-v91-","ram-usb-wifi-fw-v92-","ram-usb-wifi-fw-v93-","ram-usb-wifi-fw-v94-","ram-usb-wifi-fw-v95-","ram-usb-wifi-fw-v96-","ram-usb-wifi-fw-v97-","ram-usb-wifi-fw-v98-","ram-usb-wifi-fw-v99-","ram-usb-wifi-fw-v100-","ram-usb-wifi-fw-v101-","ram-usb-wifi-fw-v102-")): cmdline += " srvros.wifi-agc-more=1"
        if version.startswith(("ram-usb-wifi-fw-v17-","ram-usb-wifi-fw-v18-","ram-usb-wifi-fw-v19-","ram-usb-wifi-fw-v20-","ram-usb-wifi-fw-v21-","ram-usb-wifi-fw-v22-","ram-usb-wifi-fw-v23-","ram-usb-wifi-fw-v24-","ram-usb-wifi-fw-v25-","ram-usb-wifi-fw-v26-","ram-usb-wifi-fw-v27-","ram-usb-wifi-fw-v28-","ram-usb-wifi-fw-v29-","ram-usb-wifi-fw-v30-","ram-usb-wifi-fw-v31-","ram-usb-wifi-fw-v32-","ram-usb-wifi-fw-v33-","ram-usb-wifi-fw-v34-","ram-usb-wifi-fw-v35-","ram-usb-wifi-fw-v36-","ram-usb-wifi-fw-v37-","ram-usb-wifi-fw-v38-","ram-usb-wifi-fw-v39-","ram-usb-wifi-fw-v40-","ram-usb-wifi-fw-v41-","ram-usb-wifi-fw-v42-","ram-usb-wifi-fw-v43-","ram-usb-wifi-fw-v44-","ram-usb-wifi-fw-v45-","ram-usb-wifi-fw-v46-","ram-usb-wifi-fw-v47-","ram-usb-wifi-fw-v48-","ram-usb-wifi-fw-v49-","ram-usb-wifi-fw-v50-","ram-usb-wifi-fw-v51-","ram-usb-wifi-fw-v52-","ram-usb-wifi-fw-v53-","ram-usb-wifi-fw-v54-","ram-usb-wifi-fw-v55-","ram-usb-wifi-fw-v56-","ram-usb-wifi-fw-v57-","ram-usb-wifi-fw-v58-","ram-usb-wifi-fw-v59-","ram-usb-wifi-fw-v60-","ram-usb-wifi-fw-v61-","ram-usb-wifi-fw-v62-","ram-usb-wifi-fw-v63-","ram-usb-wifi-fw-v64-","ram-usb-wifi-fw-v65-","ram-usb-wifi-fw-v66-","ram-usb-wifi-fw-v67-","ram-usb-wifi-fw-v68-","ram-usb-wifi-fw-v69-","ram-usb-wifi-fw-v70-","ram-usb-wifi-fw-v71-","ram-usb-wifi-fw-v72-","ram-usb-wifi-fw-v73-","ram-usb-wifi-fw-v74-","ram-usb-wifi-fw-v75-","ram-usb-wifi-fw-v76-","ram-usb-wifi-fw-v77-","ram-usb-wifi-fw-v78-","ram-usb-wifi-fw-v79-","ram-usb-wifi-fw-v80-","ram-usb-wifi-fw-v81-","ram-usb-wifi-fw-v82-","ram-usb-wifi-fw-v83-","ram-usb-wifi-fw-v84-","ram-usb-wifi-fw-v85-","ram-usb-wifi-fw-v86-","ram-usb-wifi-fw-v87-","ram-usb-wifi-fw-v88-","ram-usb-wifi-fw-v89-","ram-usb-wifi-fw-v90-","ram-usb-wifi-fw-v91-","ram-usb-wifi-fw-v92-","ram-usb-wifi-fw-v93-","ram-usb-wifi-fw-v94-","ram-usb-wifi-fw-v95-","ram-usb-wifi-fw-v96-","ram-usb-wifi-fw-v97-","ram-usb-wifi-fw-v98-","ram-usb-wifi-fw-v99-","ram-usb-wifi-fw-v100-","ram-usb-wifi-fw-v101-","ram-usb-wifi-fw-v102-")): cmdline += " srvros.wifi-agc-next=1"
        if version.startswith(("ram-usb-wifi-fw-v18-","ram-usb-wifi-fw-v19-","ram-usb-wifi-fw-v20-","ram-usb-wifi-fw-v21-","ram-usb-wifi-fw-v22-","ram-usb-wifi-fw-v23-","ram-usb-wifi-fw-v24-","ram-usb-wifi-fw-v25-","ram-usb-wifi-fw-v26-","ram-usb-wifi-fw-v27-","ram-usb-wifi-fw-v28-","ram-usb-wifi-fw-v29-","ram-usb-wifi-fw-v30-","ram-usb-wifi-fw-v31-","ram-usb-wifi-fw-v32-","ram-usb-wifi-fw-v33-","ram-usb-wifi-fw-v34-","ram-usb-wifi-fw-v35-","ram-usb-wifi-fw-v36-","ram-usb-wifi-fw-v37-","ram-usb-wifi-fw-v38-","ram-usb-wifi-fw-v39-","ram-usb-wifi-fw-v40-","ram-usb-wifi-fw-v41-","ram-usb-wifi-fw-v42-","ram-usb-wifi-fw-v43-","ram-usb-wifi-fw-v44-","ram-usb-wifi-fw-v45-","ram-usb-wifi-fw-v46-","ram-usb-wifi-fw-v47-","ram-usb-wifi-fw-v48-","ram-usb-wifi-fw-v49-","ram-usb-wifi-fw-v50-","ram-usb-wifi-fw-v51-","ram-usb-wifi-fw-v52-","ram-usb-wifi-fw-v53-","ram-usb-wifi-fw-v54-","ram-usb-wifi-fw-v55-","ram-usb-wifi-fw-v56-","ram-usb-wifi-fw-v57-","ram-usb-wifi-fw-v58-","ram-usb-wifi-fw-v59-","ram-usb-wifi-fw-v60-","ram-usb-wifi-fw-v61-","ram-usb-wifi-fw-v62-","ram-usb-wifi-fw-v63-","ram-usb-wifi-fw-v64-","ram-usb-wifi-fw-v65-","ram-usb-wifi-fw-v66-","ram-usb-wifi-fw-v67-","ram-usb-wifi-fw-v68-","ram-usb-wifi-fw-v69-","ram-usb-wifi-fw-v70-","ram-usb-wifi-fw-v71-","ram-usb-wifi-fw-v72-","ram-usb-wifi-fw-v73-","ram-usb-wifi-fw-v74-","ram-usb-wifi-fw-v75-","ram-usb-wifi-fw-v76-","ram-usb-wifi-fw-v77-","ram-usb-wifi-fw-v78-","ram-usb-wifi-fw-v79-","ram-usb-wifi-fw-v80-","ram-usb-wifi-fw-v81-","ram-usb-wifi-fw-v82-","ram-usb-wifi-fw-v83-","ram-usb-wifi-fw-v84-","ram-usb-wifi-fw-v85-","ram-usb-wifi-fw-v86-","ram-usb-wifi-fw-v87-","ram-usb-wifi-fw-v88-","ram-usb-wifi-fw-v89-","ram-usb-wifi-fw-v90-","ram-usb-wifi-fw-v91-","ram-usb-wifi-fw-v92-","ram-usb-wifi-fw-v93-","ram-usb-wifi-fw-v94-","ram-usb-wifi-fw-v95-","ram-usb-wifi-fw-v96-","ram-usb-wifi-fw-v97-","ram-usb-wifi-fw-v98-","ram-usb-wifi-fw-v99-","ram-usb-wifi-fw-v100-","ram-usb-wifi-fw-v101-","ram-usb-wifi-fw-v102-")): cmdline += " srvros.wifi-agc-tail=1"
        if version.startswith(("ram-usb-wifi-fw-v19-","ram-usb-wifi-fw-v20-","ram-usb-wifi-fw-v21-","ram-usb-wifi-fw-v22-","ram-usb-wifi-fw-v23-","ram-usb-wifi-fw-v24-","ram-usb-wifi-fw-v25-","ram-usb-wifi-fw-v26-","ram-usb-wifi-fw-v27-","ram-usb-wifi-fw-v28-","ram-usb-wifi-fw-v29-","ram-usb-wifi-fw-v30-","ram-usb-wifi-fw-v31-","ram-usb-wifi-fw-v32-","ram-usb-wifi-fw-v33-","ram-usb-wifi-fw-v34-","ram-usb-wifi-fw-v35-","ram-usb-wifi-fw-v36-","ram-usb-wifi-fw-v37-","ram-usb-wifi-fw-v38-","ram-usb-wifi-fw-v39-","ram-usb-wifi-fw-v40-","ram-usb-wifi-fw-v41-","ram-usb-wifi-fw-v42-","ram-usb-wifi-fw-v43-","ram-usb-wifi-fw-v44-","ram-usb-wifi-fw-v45-","ram-usb-wifi-fw-v46-","ram-usb-wifi-fw-v47-","ram-usb-wifi-fw-v48-","ram-usb-wifi-fw-v49-","ram-usb-wifi-fw-v50-","ram-usb-wifi-fw-v51-","ram-usb-wifi-fw-v52-","ram-usb-wifi-fw-v53-","ram-usb-wifi-fw-v54-","ram-usb-wifi-fw-v55-","ram-usb-wifi-fw-v56-","ram-usb-wifi-fw-v57-","ram-usb-wifi-fw-v58-","ram-usb-wifi-fw-v59-","ram-usb-wifi-fw-v60-","ram-usb-wifi-fw-v61-","ram-usb-wifi-fw-v62-","ram-usb-wifi-fw-v63-","ram-usb-wifi-fw-v64-","ram-usb-wifi-fw-v65-","ram-usb-wifi-fw-v66-","ram-usb-wifi-fw-v67-","ram-usb-wifi-fw-v68-","ram-usb-wifi-fw-v69-","ram-usb-wifi-fw-v70-","ram-usb-wifi-fw-v71-","ram-usb-wifi-fw-v72-","ram-usb-wifi-fw-v73-","ram-usb-wifi-fw-v74-","ram-usb-wifi-fw-v75-","ram-usb-wifi-fw-v76-","ram-usb-wifi-fw-v77-","ram-usb-wifi-fw-v78-","ram-usb-wifi-fw-v79-","ram-usb-wifi-fw-v80-","ram-usb-wifi-fw-v81-","ram-usb-wifi-fw-v82-","ram-usb-wifi-fw-v83-","ram-usb-wifi-fw-v84-","ram-usb-wifi-fw-v85-","ram-usb-wifi-fw-v86-","ram-usb-wifi-fw-v87-","ram-usb-wifi-fw-v88-","ram-usb-wifi-fw-v89-","ram-usb-wifi-fw-v90-","ram-usb-wifi-fw-v91-","ram-usb-wifi-fw-v92-","ram-usb-wifi-fw-v93-","ram-usb-wifi-fw-v94-","ram-usb-wifi-fw-v95-","ram-usb-wifi-fw-v96-","ram-usb-wifi-fw-v97-","ram-usb-wifi-fw-v98-","ram-usb-wifi-fw-v99-","ram-usb-wifi-fw-v100-","ram-usb-wifi-fw-v101-","ram-usb-wifi-fw-v102-")): cmdline += " srvros.wifi-rxc-start=1"
        if version.startswith(("ram-usb-wifi-fw-v20-","ram-usb-wifi-fw-v21-","ram-usb-wifi-fw-v22-","ram-usb-wifi-fw-v23-","ram-usb-wifi-fw-v24-","ram-usb-wifi-fw-v25-","ram-usb-wifi-fw-v26-","ram-usb-wifi-fw-v27-","ram-usb-wifi-fw-v28-","ram-usb-wifi-fw-v29-","ram-usb-wifi-fw-v30-","ram-usb-wifi-fw-v31-","ram-usb-wifi-fw-v32-","ram-usb-wifi-fw-v33-","ram-usb-wifi-fw-v34-","ram-usb-wifi-fw-v35-","ram-usb-wifi-fw-v36-","ram-usb-wifi-fw-v37-","ram-usb-wifi-fw-v38-","ram-usb-wifi-fw-v39-","ram-usb-wifi-fw-v40-","ram-usb-wifi-fw-v41-","ram-usb-wifi-fw-v42-","ram-usb-wifi-fw-v43-","ram-usb-wifi-fw-v44-","ram-usb-wifi-fw-v45-","ram-usb-wifi-fw-v46-","ram-usb-wifi-fw-v47-","ram-usb-wifi-fw-v48-","ram-usb-wifi-fw-v49-","ram-usb-wifi-fw-v50-","ram-usb-wifi-fw-v51-","ram-usb-wifi-fw-v52-","ram-usb-wifi-fw-v53-","ram-usb-wifi-fw-v54-","ram-usb-wifi-fw-v55-","ram-usb-wifi-fw-v56-","ram-usb-wifi-fw-v57-","ram-usb-wifi-fw-v58-","ram-usb-wifi-fw-v59-","ram-usb-wifi-fw-v60-","ram-usb-wifi-fw-v61-","ram-usb-wifi-fw-v62-","ram-usb-wifi-fw-v63-","ram-usb-wifi-fw-v64-","ram-usb-wifi-fw-v65-","ram-usb-wifi-fw-v66-","ram-usb-wifi-fw-v67-","ram-usb-wifi-fw-v68-","ram-usb-wifi-fw-v69-","ram-usb-wifi-fw-v70-","ram-usb-wifi-fw-v71-","ram-usb-wifi-fw-v72-","ram-usb-wifi-fw-v73-","ram-usb-wifi-fw-v74-","ram-usb-wifi-fw-v75-","ram-usb-wifi-fw-v76-","ram-usb-wifi-fw-v77-","ram-usb-wifi-fw-v78-","ram-usb-wifi-fw-v79-","ram-usb-wifi-fw-v80-","ram-usb-wifi-fw-v81-","ram-usb-wifi-fw-v82-","ram-usb-wifi-fw-v83-","ram-usb-wifi-fw-v84-","ram-usb-wifi-fw-v85-","ram-usb-wifi-fw-v86-","ram-usb-wifi-fw-v87-","ram-usb-wifi-fw-v88-","ram-usb-wifi-fw-v89-","ram-usb-wifi-fw-v90-","ram-usb-wifi-fw-v91-","ram-usb-wifi-fw-v92-","ram-usb-wifi-fw-v93-","ram-usb-wifi-fw-v94-","ram-usb-wifi-fw-v95-","ram-usb-wifi-fw-v96-","ram-usb-wifi-fw-v97-","ram-usb-wifi-fw-v98-","ram-usb-wifi-fw-v99-","ram-usb-wifi-fw-v100-","ram-usb-wifi-fw-v101-","ram-usb-wifi-fw-v102-")): cmdline += " srvros.wifi-rxc-tail=1"
        if version.startswith(("ram-usb-wifi-fw-v21-","ram-usb-wifi-fw-v22-","ram-usb-wifi-fw-v23-","ram-usb-wifi-fw-v24-","ram-usb-wifi-fw-v25-","ram-usb-wifi-fw-v26-","ram-usb-wifi-fw-v27-","ram-usb-wifi-fw-v28-","ram-usb-wifi-fw-v29-","ram-usb-wifi-fw-v30-","ram-usb-wifi-fw-v31-","ram-usb-wifi-fw-v32-","ram-usb-wifi-fw-v33-","ram-usb-wifi-fw-v34-","ram-usb-wifi-fw-v35-","ram-usb-wifi-fw-v36-","ram-usb-wifi-fw-v37-","ram-usb-wifi-fw-v38-","ram-usb-wifi-fw-v39-","ram-usb-wifi-fw-v40-","ram-usb-wifi-fw-v41-","ram-usb-wifi-fw-v42-","ram-usb-wifi-fw-v43-","ram-usb-wifi-fw-v44-","ram-usb-wifi-fw-v45-","ram-usb-wifi-fw-v46-","ram-usb-wifi-fw-v47-","ram-usb-wifi-fw-v48-","ram-usb-wifi-fw-v49-","ram-usb-wifi-fw-v50-","ram-usb-wifi-fw-v51-","ram-usb-wifi-fw-v52-","ram-usb-wifi-fw-v53-","ram-usb-wifi-fw-v54-","ram-usb-wifi-fw-v55-","ram-usb-wifi-fw-v56-","ram-usb-wifi-fw-v57-","ram-usb-wifi-fw-v58-","ram-usb-wifi-fw-v59-","ram-usb-wifi-fw-v60-","ram-usb-wifi-fw-v61-","ram-usb-wifi-fw-v62-","ram-usb-wifi-fw-v63-","ram-usb-wifi-fw-v64-","ram-usb-wifi-fw-v65-","ram-usb-wifi-fw-v66-","ram-usb-wifi-fw-v67-","ram-usb-wifi-fw-v68-","ram-usb-wifi-fw-v69-","ram-usb-wifi-fw-v70-","ram-usb-wifi-fw-v71-","ram-usb-wifi-fw-v72-","ram-usb-wifi-fw-v73-","ram-usb-wifi-fw-v74-","ram-usb-wifi-fw-v75-","ram-usb-wifi-fw-v76-","ram-usb-wifi-fw-v77-","ram-usb-wifi-fw-v78-","ram-usb-wifi-fw-v79-","ram-usb-wifi-fw-v80-","ram-usb-wifi-fw-v81-","ram-usb-wifi-fw-v82-","ram-usb-wifi-fw-v83-","ram-usb-wifi-fw-v84-","ram-usb-wifi-fw-v85-","ram-usb-wifi-fw-v86-","ram-usb-wifi-fw-v87-","ram-usb-wifi-fw-v88-","ram-usb-wifi-fw-v89-","ram-usb-wifi-fw-v90-","ram-usb-wifi-fw-v91-","ram-usb-wifi-fw-v92-","ram-usb-wifi-fw-v93-","ram-usb-wifi-fw-v94-","ram-usb-wifi-fw-v95-","ram-usb-wifi-fw-v96-","ram-usb-wifi-fw-v97-","ram-usb-wifi-fw-v98-","ram-usb-wifi-fw-v99-","ram-usb-wifi-fw-v100-","ram-usb-wifi-fw-v101-","ram-usb-wifi-fw-v102-")): cmdline += " srvros.wifi-txbe-start=1"
        if version.startswith("ram-usb-wifi-fw-v22-"): cmdline += " srvros.wifi-txbe-next=1"
        if version.startswith("ram-usb-wifi-fw-v23-"): cmdline += " srvros.wifi-txbe-observe=1"
        if version.startswith("ram-usb-wifi-fw-v24-"): cmdline += " srvros.wifi-txbe-first=1"
        if version.startswith("ram-usb-wifi-fw-v25-"): cmdline += " srvros.wifi-txbe-second=1"
        if version.startswith("ram-usb-wifi-fw-v26-"): cmdline += " srvros.wifi-txbe-access=1"
        if version.startswith("ram-usb-wifi-fw-v27-"): cmdline += " srvros.wifi-txbe-direct=1"
        if version.startswith("ram-usb-wifi-fw-v28-"): cmdline += " srvros.wifi-clock=1"
        if version.startswith("ram-usb-wifi-fw-v29-"): cmdline += " srvros.wifi-clock-direct=1"
        if version.startswith("ram-usb-wifi-fw-v30-"): cmdline += " srvros.wifi-clock-pair=1"
        if version.startswith(("ram-usb-wifi-fw-v31-","ram-usb-wifi-fw-v32-","ram-usb-wifi-fw-v33-","ram-usb-wifi-fw-v34-","ram-usb-wifi-fw-v35-","ram-usb-wifi-fw-v36-","ram-usb-wifi-fw-v37-","ram-usb-wifi-fw-v38-","ram-usb-wifi-fw-v39-","ram-usb-wifi-fw-v40-","ram-usb-wifi-fw-v41-","ram-usb-wifi-fw-v42-","ram-usb-wifi-fw-v43-","ram-usb-wifi-fw-v44-","ram-usb-wifi-fw-v45-","ram-usb-wifi-fw-v46-","ram-usb-wifi-fw-v47-","ram-usb-wifi-fw-v48-","ram-usb-wifi-fw-v49-","ram-usb-wifi-fw-v50-","ram-usb-wifi-fw-v51-","ram-usb-wifi-fw-v52-","ram-usb-wifi-fw-v53-","ram-usb-wifi-fw-v54-","ram-usb-wifi-fw-v55-","ram-usb-wifi-fw-v56-","ram-usb-wifi-fw-v57-","ram-usb-wifi-fw-v58-","ram-usb-wifi-fw-v59-","ram-usb-wifi-fw-v60-","ram-usb-wifi-fw-v61-","ram-usb-wifi-fw-v62-","ram-usb-wifi-fw-v63-","ram-usb-wifi-fw-v64-","ram-usb-wifi-fw-v65-","ram-usb-wifi-fw-v66-","ram-usb-wifi-fw-v67-","ram-usb-wifi-fw-v68-","ram-usb-wifi-fw-v69-","ram-usb-wifi-fw-v70-","ram-usb-wifi-fw-v71-","ram-usb-wifi-fw-v72-","ram-usb-wifi-fw-v73-","ram-usb-wifi-fw-v74-","ram-usb-wifi-fw-v75-","ram-usb-wifi-fw-v76-","ram-usb-wifi-fw-v77-","ram-usb-wifi-fw-v78-","ram-usb-wifi-fw-v79-","ram-usb-wifi-fw-v80-","ram-usb-wifi-fw-v81-","ram-usb-wifi-fw-v82-","ram-usb-wifi-fw-v83-","ram-usb-wifi-fw-v84-","ram-usb-wifi-fw-v85-","ram-usb-wifi-fw-v86-","ram-usb-wifi-fw-v87-","ram-usb-wifi-fw-v88-","ram-usb-wifi-fw-v89-","ram-usb-wifi-fw-v90-","ram-usb-wifi-fw-v91-","ram-usb-wifi-fw-v92-","ram-usb-wifi-fw-v93-","ram-usb-wifi-fw-v94-","ram-usb-wifi-fw-v95-","ram-usb-wifi-fw-v96-","ram-usb-wifi-fw-v97-","ram-usb-wifi-fw-v98-","ram-usb-wifi-fw-v99-","ram-usb-wifi-fw-v100-","ram-usb-wifi-fw-v101-","ram-usb-wifi-fw-v102-")): cmdline += " srvros.wifi-bbp-table=1"
        if version.startswith(("ram-usb-wifi-fw-v32-","ram-usb-wifi-fw-v33-")): cmdline += " srvros.wifi-mac-snapshot=1"
        if version.startswith("ram-usb-wifi-fw-v33-"): cmdline += " srvros.wifi-mac-raw=1"
        if version.startswith(("ram-usb-wifi-fw-v34-","ram-usb-wifi-fw-v35-","ram-usb-wifi-fw-v36-","ram-usb-wifi-fw-v37-","ram-usb-wifi-fw-v38-","ram-usb-wifi-fw-v39-","ram-usb-wifi-fw-v40-","ram-usb-wifi-fw-v41-","ram-usb-wifi-fw-v42-","ram-usb-wifi-fw-v43-","ram-usb-wifi-fw-v44-","ram-usb-wifi-fw-v45-","ram-usb-wifi-fw-v46-","ram-usb-wifi-fw-v47-","ram-usb-wifi-fw-v48-","ram-usb-wifi-fw-v49-","ram-usb-wifi-fw-v50-","ram-usb-wifi-fw-v51-","ram-usb-wifi-fw-v52-","ram-usb-wifi-fw-v53-","ram-usb-wifi-fw-v54-","ram-usb-wifi-fw-v55-","ram-usb-wifi-fw-v56-","ram-usb-wifi-fw-v57-","ram-usb-wifi-fw-v58-","ram-usb-wifi-fw-v59-","ram-usb-wifi-fw-v60-","ram-usb-wifi-fw-v61-","ram-usb-wifi-fw-v62-","ram-usb-wifi-fw-v63-","ram-usb-wifi-fw-v64-","ram-usb-wifi-fw-v65-","ram-usb-wifi-fw-v66-","ram-usb-wifi-fw-v67-","ram-usb-wifi-fw-v68-","ram-usb-wifi-fw-v69-","ram-usb-wifi-fw-v70-","ram-usb-wifi-fw-v71-","ram-usb-wifi-fw-v72-","ram-usb-wifi-fw-v73-","ram-usb-wifi-fw-v74-","ram-usb-wifi-fw-v75-","ram-usb-wifi-fw-v76-","ram-usb-wifi-fw-v77-","ram-usb-wifi-fw-v78-","ram-usb-wifi-fw-v79-","ram-usb-wifi-fw-v80-","ram-usb-wifi-fw-v81-","ram-usb-wifi-fw-v82-","ram-usb-wifi-fw-v83-","ram-usb-wifi-fw-v84-","ram-usb-wifi-fw-v85-","ram-usb-wifi-fw-v86-","ram-usb-wifi-fw-v87-","ram-usb-wifi-fw-v88-","ram-usb-wifi-fw-v89-","ram-usb-wifi-fw-v90-","ram-usb-wifi-fw-v91-","ram-usb-wifi-fw-v92-","ram-usb-wifi-fw-v93-","ram-usb-wifi-fw-v94-","ram-usb-wifi-fw-v95-","ram-usb-wifi-fw-v96-","ram-usb-wifi-fw-v97-","ram-usb-wifi-fw-v98-","ram-usb-wifi-fw-v99-","ram-usb-wifi-fw-v100-","ram-usb-wifi-fw-v101-","ram-usb-wifi-fw-v102-")): cmdline += " srvros.wifi-mac-route=1"
        if version.startswith(("ram-usb-wifi-fw-v35-","ram-usb-wifi-fw-v36-","ram-usb-wifi-fw-v37-","ram-usb-wifi-fw-v38-","ram-usb-wifi-fw-v39-","ram-usb-wifi-fw-v40-","ram-usb-wifi-fw-v41-","ram-usb-wifi-fw-v42-","ram-usb-wifi-fw-v43-","ram-usb-wifi-fw-v44-","ram-usb-wifi-fw-v45-","ram-usb-wifi-fw-v46-","ram-usb-wifi-fw-v47-","ram-usb-wifi-fw-v48-","ram-usb-wifi-fw-v49-","ram-usb-wifi-fw-v50-","ram-usb-wifi-fw-v51-","ram-usb-wifi-fw-v52-","ram-usb-wifi-fw-v53-","ram-usb-wifi-fw-v54-","ram-usb-wifi-fw-v55-","ram-usb-wifi-fw-v56-","ram-usb-wifi-fw-v57-","ram-usb-wifi-fw-v58-","ram-usb-wifi-fw-v59-","ram-usb-wifi-fw-v60-","ram-usb-wifi-fw-v61-","ram-usb-wifi-fw-v62-","ram-usb-wifi-fw-v63-","ram-usb-wifi-fw-v64-","ram-usb-wifi-fw-v65-","ram-usb-wifi-fw-v66-","ram-usb-wifi-fw-v67-","ram-usb-wifi-fw-v68-","ram-usb-wifi-fw-v69-","ram-usb-wifi-fw-v70-","ram-usb-wifi-fw-v71-","ram-usb-wifi-fw-v72-","ram-usb-wifi-fw-v73-","ram-usb-wifi-fw-v74-","ram-usb-wifi-fw-v75-","ram-usb-wifi-fw-v76-","ram-usb-wifi-fw-v77-","ram-usb-wifi-fw-v78-","ram-usb-wifi-fw-v79-","ram-usb-wifi-fw-v80-","ram-usb-wifi-fw-v81-","ram-usb-wifi-fw-v82-","ram-usb-wifi-fw-v83-","ram-usb-wifi-fw-v84-","ram-usb-wifi-fw-v85-","ram-usb-wifi-fw-v86-","ram-usb-wifi-fw-v87-","ram-usb-wifi-fw-v88-","ram-usb-wifi-fw-v89-","ram-usb-wifi-fw-v90-","ram-usb-wifi-fw-v91-","ram-usb-wifi-fw-v92-","ram-usb-wifi-fw-v93-","ram-usb-wifi-fw-v94-","ram-usb-wifi-fw-v95-","ram-usb-wifi-fw-v96-","ram-usb-wifi-fw-v97-","ram-usb-wifi-fw-v98-","ram-usb-wifi-fw-v99-","ram-usb-wifi-fw-v100-","ram-usb-wifi-fw-v101-","ram-usb-wifi-fw-v102-")): cmdline += " srvros.wifi-mac-policy=1"
        if version.startswith("ram-usb-wifi-fw-v36-"): cmdline += " srvros.wifi-mac-policy-observe=1"
        if version.startswith(("ram-usb-wifi-fw-v37-","ram-usb-wifi-fw-v38-","ram-usb-wifi-fw-v39-","ram-usb-wifi-fw-v40-","ram-usb-wifi-fw-v41-","ram-usb-wifi-fw-v42-","ram-usb-wifi-fw-v43-","ram-usb-wifi-fw-v44-","ram-usb-wifi-fw-v45-","ram-usb-wifi-fw-v46-","ram-usb-wifi-fw-v47-","ram-usb-wifi-fw-v48-","ram-usb-wifi-fw-v49-","ram-usb-wifi-fw-v50-","ram-usb-wifi-fw-v51-","ram-usb-wifi-fw-v52-","ram-usb-wifi-fw-v53-","ram-usb-wifi-fw-v54-","ram-usb-wifi-fw-v55-","ram-usb-wifi-fw-v56-","ram-usb-wifi-fw-v57-","ram-usb-wifi-fw-v58-","ram-usb-wifi-fw-v59-","ram-usb-wifi-fw-v60-","ram-usb-wifi-fw-v61-","ram-usb-wifi-fw-v62-","ram-usb-wifi-fw-v63-","ram-usb-wifi-fw-v64-","ram-usb-wifi-fw-v65-","ram-usb-wifi-fw-v66-","ram-usb-wifi-fw-v67-","ram-usb-wifi-fw-v68-","ram-usb-wifi-fw-v69-","ram-usb-wifi-fw-v70-","ram-usb-wifi-fw-v71-","ram-usb-wifi-fw-v72-","ram-usb-wifi-fw-v73-","ram-usb-wifi-fw-v74-","ram-usb-wifi-fw-v75-","ram-usb-wifi-fw-v76-","ram-usb-wifi-fw-v77-","ram-usb-wifi-fw-v78-","ram-usb-wifi-fw-v79-","ram-usb-wifi-fw-v80-","ram-usb-wifi-fw-v81-","ram-usb-wifi-fw-v82-","ram-usb-wifi-fw-v83-","ram-usb-wifi-fw-v84-","ram-usb-wifi-fw-v85-","ram-usb-wifi-fw-v86-","ram-usb-wifi-fw-v87-","ram-usb-wifi-fw-v88-","ram-usb-wifi-fw-v89-","ram-usb-wifi-fw-v90-","ram-usb-wifi-fw-v91-","ram-usb-wifi-fw-v92-","ram-usb-wifi-fw-v93-","ram-usb-wifi-fw-v94-","ram-usb-wifi-fw-v95-","ram-usb-wifi-fw-v96-","ram-usb-wifi-fw-v97-","ram-usb-wifi-fw-v98-","ram-usb-wifi-fw-v99-","ram-usb-wifi-fw-v100-","ram-usb-wifi-fw-v101-","ram-usb-wifi-fw-v102-")): cmdline += " srvros.wifi-mac-policy-validate=1"
        if version.startswith(("ram-usb-wifi-fw-v38-","ram-usb-wifi-fw-v39-","ram-usb-wifi-fw-v40-","ram-usb-wifi-fw-v41-","ram-usb-wifi-fw-v42-","ram-usb-wifi-fw-v43-","ram-usb-wifi-fw-v44-","ram-usb-wifi-fw-v45-","ram-usb-wifi-fw-v46-","ram-usb-wifi-fw-v47-","ram-usb-wifi-fw-v48-","ram-usb-wifi-fw-v49-","ram-usb-wifi-fw-v50-","ram-usb-wifi-fw-v51-","ram-usb-wifi-fw-v52-","ram-usb-wifi-fw-v53-","ram-usb-wifi-fw-v54-","ram-usb-wifi-fw-v55-","ram-usb-wifi-fw-v56-","ram-usb-wifi-fw-v57-","ram-usb-wifi-fw-v58-","ram-usb-wifi-fw-v59-","ram-usb-wifi-fw-v60-","ram-usb-wifi-fw-v61-","ram-usb-wifi-fw-v62-","ram-usb-wifi-fw-v63-","ram-usb-wifi-fw-v64-","ram-usb-wifi-fw-v65-","ram-usb-wifi-fw-v66-","ram-usb-wifi-fw-v67-","ram-usb-wifi-fw-v68-","ram-usb-wifi-fw-v69-","ram-usb-wifi-fw-v70-","ram-usb-wifi-fw-v71-","ram-usb-wifi-fw-v72-","ram-usb-wifi-fw-v73-","ram-usb-wifi-fw-v74-","ram-usb-wifi-fw-v75-","ram-usb-wifi-fw-v76-","ram-usb-wifi-fw-v77-","ram-usb-wifi-fw-v78-","ram-usb-wifi-fw-v79-","ram-usb-wifi-fw-v80-","ram-usb-wifi-fw-v81-","ram-usb-wifi-fw-v82-","ram-usb-wifi-fw-v83-","ram-usb-wifi-fw-v84-","ram-usb-wifi-fw-v85-","ram-usb-wifi-fw-v86-","ram-usb-wifi-fw-v87-","ram-usb-wifi-fw-v88-","ram-usb-wifi-fw-v89-","ram-usb-wifi-fw-v90-","ram-usb-wifi-fw-v91-","ram-usb-wifi-fw-v92-","ram-usb-wifi-fw-v93-","ram-usb-wifi-fw-v94-","ram-usb-wifi-fw-v95-","ram-usb-wifi-fw-v96-","ram-usb-wifi-fw-v97-","ram-usb-wifi-fw-v98-","ram-usb-wifi-fw-v99-","ram-usb-wifi-fw-v100-","ram-usb-wifi-fw-v101-","ram-usb-wifi-fw-v102-")): cmdline += " srvros.wifi-mac-protect=1"
        if version.startswith(("ram-usb-wifi-fw-v39-","ram-usb-wifi-fw-v40-","ram-usb-wifi-fw-v41-","ram-usb-wifi-fw-v42-","ram-usb-wifi-fw-v43-","ram-usb-wifi-fw-v44-","ram-usb-wifi-fw-v45-","ram-usb-wifi-fw-v46-","ram-usb-wifi-fw-v47-","ram-usb-wifi-fw-v48-","ram-usb-wifi-fw-v49-","ram-usb-wifi-fw-v50-","ram-usb-wifi-fw-v51-","ram-usb-wifi-fw-v52-","ram-usb-wifi-fw-v53-","ram-usb-wifi-fw-v54-","ram-usb-wifi-fw-v55-","ram-usb-wifi-fw-v56-","ram-usb-wifi-fw-v57-","ram-usb-wifi-fw-v58-","ram-usb-wifi-fw-v59-","ram-usb-wifi-fw-v60-","ram-usb-wifi-fw-v61-","ram-usb-wifi-fw-v62-","ram-usb-wifi-fw-v63-","ram-usb-wifi-fw-v64-","ram-usb-wifi-fw-v65-","ram-usb-wifi-fw-v66-","ram-usb-wifi-fw-v67-","ram-usb-wifi-fw-v68-","ram-usb-wifi-fw-v69-","ram-usb-wifi-fw-v70-","ram-usb-wifi-fw-v71-","ram-usb-wifi-fw-v72-","ram-usb-wifi-fw-v73-","ram-usb-wifi-fw-v74-","ram-usb-wifi-fw-v75-","ram-usb-wifi-fw-v76-","ram-usb-wifi-fw-v77-","ram-usb-wifi-fw-v78-","ram-usb-wifi-fw-v79-","ram-usb-wifi-fw-v80-","ram-usb-wifi-fw-v81-","ram-usb-wifi-fw-v82-","ram-usb-wifi-fw-v83-","ram-usb-wifi-fw-v84-","ram-usb-wifi-fw-v85-","ram-usb-wifi-fw-v86-","ram-usb-wifi-fw-v87-","ram-usb-wifi-fw-v88-","ram-usb-wifi-fw-v89-","ram-usb-wifi-fw-v90-","ram-usb-wifi-fw-v91-","ram-usb-wifi-fw-v92-","ram-usb-wifi-fw-v93-","ram-usb-wifi-fw-v94-","ram-usb-wifi-fw-v95-","ram-usb-wifi-fw-v96-","ram-usb-wifi-fw-v97-","ram-usb-wifi-fw-v98-","ram-usb-wifi-fw-v99-","ram-usb-wifi-fw-v100-","ram-usb-wifi-fw-v101-","ram-usb-wifi-fw-v102-")): cmdline += " srvros.wifi-mac-contention=1"
        if version.startswith(("ram-usb-wifi-fw-v40-","ram-usb-wifi-fw-v41-","ram-usb-wifi-fw-v42-","ram-usb-wifi-fw-v43-","ram-usb-wifi-fw-v44-","ram-usb-wifi-fw-v45-","ram-usb-wifi-fw-v46-","ram-usb-wifi-fw-v47-","ram-usb-wifi-fw-v48-","ram-usb-wifi-fw-v49-","ram-usb-wifi-fw-v50-","ram-usb-wifi-fw-v51-","ram-usb-wifi-fw-v52-","ram-usb-wifi-fw-v53-","ram-usb-wifi-fw-v54-","ram-usb-wifi-fw-v55-","ram-usb-wifi-fw-v56-","ram-usb-wifi-fw-v57-","ram-usb-wifi-fw-v58-","ram-usb-wifi-fw-v59-","ram-usb-wifi-fw-v60-","ram-usb-wifi-fw-v61-","ram-usb-wifi-fw-v62-","ram-usb-wifi-fw-v63-","ram-usb-wifi-fw-v64-","ram-usb-wifi-fw-v65-","ram-usb-wifi-fw-v66-","ram-usb-wifi-fw-v67-","ram-usb-wifi-fw-v68-","ram-usb-wifi-fw-v69-","ram-usb-wifi-fw-v70-","ram-usb-wifi-fw-v71-","ram-usb-wifi-fw-v72-","ram-usb-wifi-fw-v73-","ram-usb-wifi-fw-v74-","ram-usb-wifi-fw-v75-","ram-usb-wifi-fw-v76-","ram-usb-wifi-fw-v77-","ram-usb-wifi-fw-v78-","ram-usb-wifi-fw-v79-","ram-usb-wifi-fw-v80-","ram-usb-wifi-fw-v81-","ram-usb-wifi-fw-v82-","ram-usb-wifi-fw-v83-","ram-usb-wifi-fw-v84-","ram-usb-wifi-fw-v85-","ram-usb-wifi-fw-v86-","ram-usb-wifi-fw-v87-","ram-usb-wifi-fw-v88-","ram-usb-wifi-fw-v89-","ram-usb-wifi-fw-v90-","ram-usb-wifi-fw-v91-","ram-usb-wifi-fw-v92-","ram-usb-wifi-fw-v93-","ram-usb-wifi-fw-v94-","ram-usb-wifi-fw-v95-","ram-usb-wifi-fw-v96-","ram-usb-wifi-fw-v97-","ram-usb-wifi-fw-v98-","ram-usb-wifi-fw-v99-","ram-usb-wifi-fw-v100-","ram-usb-wifi-fw-v101-","ram-usb-wifi-fw-v102-")): cmdline += " srvros.wifi-mac-txsw=1"
        if version.startswith(("ram-usb-wifi-fw-v41-","ram-usb-wifi-fw-v42-","ram-usb-wifi-fw-v43-","ram-usb-wifi-fw-v44-","ram-usb-wifi-fw-v45-","ram-usb-wifi-fw-v46-","ram-usb-wifi-fw-v47-","ram-usb-wifi-fw-v48-","ram-usb-wifi-fw-v49-","ram-usb-wifi-fw-v50-","ram-usb-wifi-fw-v51-","ram-usb-wifi-fw-v52-","ram-usb-wifi-fw-v53-","ram-usb-wifi-fw-v54-","ram-usb-wifi-fw-v55-","ram-usb-wifi-fw-v56-","ram-usb-wifi-fw-v57-","ram-usb-wifi-fw-v58-","ram-usb-wifi-fw-v59-","ram-usb-wifi-fw-v60-","ram-usb-wifi-fw-v61-","ram-usb-wifi-fw-v62-","ram-usb-wifi-fw-v63-","ram-usb-wifi-fw-v64-","ram-usb-wifi-fw-v65-","ram-usb-wifi-fw-v66-","ram-usb-wifi-fw-v67-","ram-usb-wifi-fw-v68-","ram-usb-wifi-fw-v69-","ram-usb-wifi-fw-v70-","ram-usb-wifi-fw-v71-","ram-usb-wifi-fw-v72-","ram-usb-wifi-fw-v73-","ram-usb-wifi-fw-v74-","ram-usb-wifi-fw-v75-","ram-usb-wifi-fw-v76-","ram-usb-wifi-fw-v77-","ram-usb-wifi-fw-v78-","ram-usb-wifi-fw-v79-","ram-usb-wifi-fw-v80-","ram-usb-wifi-fw-v81-","ram-usb-wifi-fw-v82-","ram-usb-wifi-fw-v83-","ram-usb-wifi-fw-v84-","ram-usb-wifi-fw-v85-","ram-usb-wifi-fw-v86-","ram-usb-wifi-fw-v87-","ram-usb-wifi-fw-v88-","ram-usb-wifi-fw-v89-","ram-usb-wifi-fw-v90-","ram-usb-wifi-fw-v91-","ram-usb-wifi-fw-v92-","ram-usb-wifi-fw-v93-","ram-usb-wifi-fw-v94-","ram-usb-wifi-fw-v95-","ram-usb-wifi-fw-v96-","ram-usb-wifi-fw-v97-","ram-usb-wifi-fw-v98-","ram-usb-wifi-fw-v99-","ram-usb-wifi-fw-v100-","ram-usb-wifi-fw-v101-","ram-usb-wifi-fw-v102-")): cmdline += " srvros.wifi-mac-beacon=1"
        if version.startswith(("ram-usb-wifi-fw-v42-","ram-usb-wifi-fw-v43-","ram-usb-wifi-fw-v44-","ram-usb-wifi-fw-v45-","ram-usb-wifi-fw-v46-","ram-usb-wifi-fw-v47-","ram-usb-wifi-fw-v48-","ram-usb-wifi-fw-v49-","ram-usb-wifi-fw-v50-","ram-usb-wifi-fw-v51-","ram-usb-wifi-fw-v52-","ram-usb-wifi-fw-v53-","ram-usb-wifi-fw-v54-","ram-usb-wifi-fw-v55-","ram-usb-wifi-fw-v56-","ram-usb-wifi-fw-v57-","ram-usb-wifi-fw-v58-","ram-usb-wifi-fw-v59-","ram-usb-wifi-fw-v60-","ram-usb-wifi-fw-v61-","ram-usb-wifi-fw-v62-","ram-usb-wifi-fw-v63-","ram-usb-wifi-fw-v64-","ram-usb-wifi-fw-v65-","ram-usb-wifi-fw-v66-","ram-usb-wifi-fw-v67-","ram-usb-wifi-fw-v68-","ram-usb-wifi-fw-v69-","ram-usb-wifi-fw-v70-","ram-usb-wifi-fw-v71-","ram-usb-wifi-fw-v72-","ram-usb-wifi-fw-v73-","ram-usb-wifi-fw-v74-","ram-usb-wifi-fw-v75-","ram-usb-wifi-fw-v76-","ram-usb-wifi-fw-v77-","ram-usb-wifi-fw-v78-","ram-usb-wifi-fw-v79-","ram-usb-wifi-fw-v80-","ram-usb-wifi-fw-v81-","ram-usb-wifi-fw-v82-","ram-usb-wifi-fw-v83-","ram-usb-wifi-fw-v84-","ram-usb-wifi-fw-v85-","ram-usb-wifi-fw-v86-","ram-usb-wifi-fw-v87-","ram-usb-wifi-fw-v88-","ram-usb-wifi-fw-v89-","ram-usb-wifi-fw-v90-","ram-usb-wifi-fw-v91-","ram-usb-wifi-fw-v92-","ram-usb-wifi-fw-v93-","ram-usb-wifi-fw-v94-","ram-usb-wifi-fw-v95-","ram-usb-wifi-fw-v96-","ram-usb-wifi-fw-v97-","ram-usb-wifi-fw-v98-","ram-usb-wifi-fw-v99-","ram-usb-wifi-fw-v100-","ram-usb-wifi-fw-v101-","ram-usb-wifi-fw-v102-")): cmdline += " srvros.wifi-mac-vht=1"
        if version.startswith(("ram-usb-wifi-fw-v43-","ram-usb-wifi-fw-v44-","ram-usb-wifi-fw-v45-","ram-usb-wifi-fw-v46-","ram-usb-wifi-fw-v47-","ram-usb-wifi-fw-v48-","ram-usb-wifi-fw-v49-","ram-usb-wifi-fw-v50-","ram-usb-wifi-fw-v51-","ram-usb-wifi-fw-v52-","ram-usb-wifi-fw-v53-","ram-usb-wifi-fw-v54-","ram-usb-wifi-fw-v55-","ram-usb-wifi-fw-v56-","ram-usb-wifi-fw-v57-","ram-usb-wifi-fw-v58-","ram-usb-wifi-fw-v59-","ram-usb-wifi-fw-v60-","ram-usb-wifi-fw-v61-","ram-usb-wifi-fw-v62-","ram-usb-wifi-fw-v63-","ram-usb-wifi-fw-v64-","ram-usb-wifi-fw-v65-","ram-usb-wifi-fw-v66-","ram-usb-wifi-fw-v67-","ram-usb-wifi-fw-v68-","ram-usb-wifi-fw-v69-","ram-usb-wifi-fw-v70-","ram-usb-wifi-fw-v71-","ram-usb-wifi-fw-v72-","ram-usb-wifi-fw-v73-","ram-usb-wifi-fw-v74-","ram-usb-wifi-fw-v75-","ram-usb-wifi-fw-v76-","ram-usb-wifi-fw-v77-","ram-usb-wifi-fw-v78-","ram-usb-wifi-fw-v79-","ram-usb-wifi-fw-v80-","ram-usb-wifi-fw-v81-","ram-usb-wifi-fw-v82-","ram-usb-wifi-fw-v83-","ram-usb-wifi-fw-v84-","ram-usb-wifi-fw-v85-","ram-usb-wifi-fw-v86-","ram-usb-wifi-fw-v87-","ram-usb-wifi-fw-v88-","ram-usb-wifi-fw-v89-","ram-usb-wifi-fw-v90-","ram-usb-wifi-fw-v91-","ram-usb-wifi-fw-v92-","ram-usb-wifi-fw-v93-","ram-usb-wifi-fw-v94-","ram-usb-wifi-fw-v95-","ram-usb-wifi-fw-v96-","ram-usb-wifi-fw-v97-","ram-usb-wifi-fw-v98-","ram-usb-wifi-fw-v99-","ram-usb-wifi-fw-v100-","ram-usb-wifi-fw-v101-","ram-usb-wifi-fw-v102-")): cmdline += " srvros.wifi-mac-buffer=1"
        if version.startswith(("ram-usb-wifi-fw-v44-","ram-usb-wifi-fw-v45-","ram-usb-wifi-fw-v46-","ram-usb-wifi-fw-v47-","ram-usb-wifi-fw-v48-","ram-usb-wifi-fw-v49-","ram-usb-wifi-fw-v50-","ram-usb-wifi-fw-v51-","ram-usb-wifi-fw-v52-","ram-usb-wifi-fw-v53-","ram-usb-wifi-fw-v54-","ram-usb-wifi-fw-v55-","ram-usb-wifi-fw-v56-","ram-usb-wifi-fw-v57-","ram-usb-wifi-fw-v58-","ram-usb-wifi-fw-v59-","ram-usb-wifi-fw-v60-","ram-usb-wifi-fw-v61-","ram-usb-wifi-fw-v62-","ram-usb-wifi-fw-v63-","ram-usb-wifi-fw-v64-","ram-usb-wifi-fw-v65-","ram-usb-wifi-fw-v66-","ram-usb-wifi-fw-v67-","ram-usb-wifi-fw-v68-","ram-usb-wifi-fw-v69-","ram-usb-wifi-fw-v70-","ram-usb-wifi-fw-v71-","ram-usb-wifi-fw-v72-","ram-usb-wifi-fw-v73-","ram-usb-wifi-fw-v74-","ram-usb-wifi-fw-v75-","ram-usb-wifi-fw-v76-","ram-usb-wifi-fw-v77-","ram-usb-wifi-fw-v78-","ram-usb-wifi-fw-v79-","ram-usb-wifi-fw-v80-","ram-usb-wifi-fw-v81-","ram-usb-wifi-fw-v82-","ram-usb-wifi-fw-v83-","ram-usb-wifi-fw-v84-","ram-usb-wifi-fw-v85-","ram-usb-wifi-fw-v86-","ram-usb-wifi-fw-v87-","ram-usb-wifi-fw-v88-","ram-usb-wifi-fw-v89-","ram-usb-wifi-fw-v90-","ram-usb-wifi-fw-v91-","ram-usb-wifi-fw-v92-","ram-usb-wifi-fw-v93-","ram-usb-wifi-fw-v94-","ram-usb-wifi-fw-v95-","ram-usb-wifi-fw-v96-","ram-usb-wifi-fw-v97-","ram-usb-wifi-fw-v98-","ram-usb-wifi-fw-v99-","ram-usb-wifi-fw-v100-","ram-usb-wifi-fw-v101-","ram-usb-wifi-fw-v102-")): cmdline += " srvros.wifi-mac-fce-observe=1"
        if version.startswith(("ram-usb-wifi-fw-v45-","ram-usb-wifi-fw-v46-","ram-usb-wifi-fw-v47-","ram-usb-wifi-fw-v48-","ram-usb-wifi-fw-v49-","ram-usb-wifi-fw-v50-","ram-usb-wifi-fw-v51-","ram-usb-wifi-fw-v52-","ram-usb-wifi-fw-v53-","ram-usb-wifi-fw-v54-","ram-usb-wifi-fw-v55-","ram-usb-wifi-fw-v56-","ram-usb-wifi-fw-v57-","ram-usb-wifi-fw-v58-","ram-usb-wifi-fw-v59-","ram-usb-wifi-fw-v60-","ram-usb-wifi-fw-v61-","ram-usb-wifi-fw-v62-","ram-usb-wifi-fw-v63-","ram-usb-wifi-fw-v64-","ram-usb-wifi-fw-v65-","ram-usb-wifi-fw-v66-","ram-usb-wifi-fw-v67-","ram-usb-wifi-fw-v68-","ram-usb-wifi-fw-v69-","ram-usb-wifi-fw-v70-","ram-usb-wifi-fw-v71-","ram-usb-wifi-fw-v72-","ram-usb-wifi-fw-v73-","ram-usb-wifi-fw-v74-","ram-usb-wifi-fw-v75-","ram-usb-wifi-fw-v76-","ram-usb-wifi-fw-v77-","ram-usb-wifi-fw-v78-","ram-usb-wifi-fw-v79-","ram-usb-wifi-fw-v80-","ram-usb-wifi-fw-v81-","ram-usb-wifi-fw-v82-","ram-usb-wifi-fw-v83-","ram-usb-wifi-fw-v84-","ram-usb-wifi-fw-v85-","ram-usb-wifi-fw-v86-","ram-usb-wifi-fw-v87-","ram-usb-wifi-fw-v88-","ram-usb-wifi-fw-v89-","ram-usb-wifi-fw-v90-","ram-usb-wifi-fw-v91-","ram-usb-wifi-fw-v92-","ram-usb-wifi-fw-v93-","ram-usb-wifi-fw-v94-","ram-usb-wifi-fw-v95-","ram-usb-wifi-fw-v96-","ram-usb-wifi-fw-v97-","ram-usb-wifi-fw-v98-","ram-usb-wifi-fw-v99-","ram-usb-wifi-fw-v100-","ram-usb-wifi-fw-v101-","ram-usb-wifi-fw-v102-")): cmdline += " srvros.wifi-mac-fce-validate=1"
        if version.startswith(("ram-usb-wifi-fw-v46-","ram-usb-wifi-fw-v47-","ram-usb-wifi-fw-v48-","ram-usb-wifi-fw-v49-","ram-usb-wifi-fw-v50-","ram-usb-wifi-fw-v51-","ram-usb-wifi-fw-v52-","ram-usb-wifi-fw-v53-","ram-usb-wifi-fw-v54-","ram-usb-wifi-fw-v55-","ram-usb-wifi-fw-v56-","ram-usb-wifi-fw-v57-","ram-usb-wifi-fw-v58-","ram-usb-wifi-fw-v59-","ram-usb-wifi-fw-v60-","ram-usb-wifi-fw-v61-","ram-usb-wifi-fw-v62-","ram-usb-wifi-fw-v63-","ram-usb-wifi-fw-v64-","ram-usb-wifi-fw-v65-","ram-usb-wifi-fw-v66-","ram-usb-wifi-fw-v67-","ram-usb-wifi-fw-v68-","ram-usb-wifi-fw-v69-","ram-usb-wifi-fw-v70-","ram-usb-wifi-fw-v71-","ram-usb-wifi-fw-v72-","ram-usb-wifi-fw-v73-","ram-usb-wifi-fw-v74-","ram-usb-wifi-fw-v75-","ram-usb-wifi-fw-v76-","ram-usb-wifi-fw-v77-","ram-usb-wifi-fw-v78-","ram-usb-wifi-fw-v79-","ram-usb-wifi-fw-v80-","ram-usb-wifi-fw-v81-","ram-usb-wifi-fw-v82-","ram-usb-wifi-fw-v83-","ram-usb-wifi-fw-v84-","ram-usb-wifi-fw-v85-","ram-usb-wifi-fw-v86-","ram-usb-wifi-fw-v87-","ram-usb-wifi-fw-v88-","ram-usb-wifi-fw-v89-","ram-usb-wifi-fw-v90-","ram-usb-wifi-fw-v91-","ram-usb-wifi-fw-v92-","ram-usb-wifi-fw-v93-","ram-usb-wifi-fw-v94-","ram-usb-wifi-fw-v95-","ram-usb-wifi-fw-v96-","ram-usb-wifi-fw-v97-","ram-usb-wifi-fw-v98-","ram-usb-wifi-fw-v99-","ram-usb-wifi-fw-v100-","ram-usb-wifi-fw-v101-","ram-usb-wifi-fw-v102-")): cmdline += " srvros.wifi-mac-ampdu=1"
        if version.startswith(("ram-usb-wifi-fw-v47-","ram-usb-wifi-fw-v48-","ram-usb-wifi-fw-v49-","ram-usb-wifi-fw-v50-","ram-usb-wifi-fw-v51-","ram-usb-wifi-fw-v52-","ram-usb-wifi-fw-v53-","ram-usb-wifi-fw-v54-","ram-usb-wifi-fw-v55-","ram-usb-wifi-fw-v56-","ram-usb-wifi-fw-v57-","ram-usb-wifi-fw-v58-","ram-usb-wifi-fw-v59-","ram-usb-wifi-fw-v60-","ram-usb-wifi-fw-v61-","ram-usb-wifi-fw-v62-","ram-usb-wifi-fw-v63-","ram-usb-wifi-fw-v64-","ram-usb-wifi-fw-v65-","ram-usb-wifi-fw-v66-","ram-usb-wifi-fw-v67-","ram-usb-wifi-fw-v68-","ram-usb-wifi-fw-v69-","ram-usb-wifi-fw-v70-","ram-usb-wifi-fw-v71-","ram-usb-wifi-fw-v72-","ram-usb-wifi-fw-v73-","ram-usb-wifi-fw-v74-","ram-usb-wifi-fw-v75-","ram-usb-wifi-fw-v76-","ram-usb-wifi-fw-v77-","ram-usb-wifi-fw-v78-","ram-usb-wifi-fw-v79-","ram-usb-wifi-fw-v80-","ram-usb-wifi-fw-v81-","ram-usb-wifi-fw-v82-","ram-usb-wifi-fw-v83-","ram-usb-wifi-fw-v84-","ram-usb-wifi-fw-v85-","ram-usb-wifi-fw-v86-","ram-usb-wifi-fw-v87-","ram-usb-wifi-fw-v88-","ram-usb-wifi-fw-v89-","ram-usb-wifi-fw-v90-","ram-usb-wifi-fw-v91-","ram-usb-wifi-fw-v92-","ram-usb-wifi-fw-v93-","ram-usb-wifi-fw-v94-","ram-usb-wifi-fw-v95-","ram-usb-wifi-fw-v96-","ram-usb-wifi-fw-v97-","ram-usb-wifi-fw-v98-","ram-usb-wifi-fw-v99-","ram-usb-wifi-fw-v100-","ram-usb-wifi-fw-v101-","ram-usb-wifi-fw-v102-")): cmdline += " srvros.wifi-bbp-after-mac=1"
        if version.startswith(("ram-usb-wifi-fw-v48-","ram-usb-wifi-fw-v49-","ram-usb-wifi-fw-v50-","ram-usb-wifi-fw-v51-","ram-usb-wifi-fw-v52-","ram-usb-wifi-fw-v53-","ram-usb-wifi-fw-v54-","ram-usb-wifi-fw-v55-","ram-usb-wifi-fw-v56-","ram-usb-wifi-fw-v57-","ram-usb-wifi-fw-v58-","ram-usb-wifi-fw-v59-","ram-usb-wifi-fw-v60-","ram-usb-wifi-fw-v61-","ram-usb-wifi-fw-v62-","ram-usb-wifi-fw-v63-","ram-usb-wifi-fw-v64-","ram-usb-wifi-fw-v65-","ram-usb-wifi-fw-v66-","ram-usb-wifi-fw-v67-","ram-usb-wifi-fw-v68-","ram-usb-wifi-fw-v69-","ram-usb-wifi-fw-v70-","ram-usb-wifi-fw-v71-","ram-usb-wifi-fw-v72-","ram-usb-wifi-fw-v73-","ram-usb-wifi-fw-v74-","ram-usb-wifi-fw-v75-","ram-usb-wifi-fw-v76-","ram-usb-wifi-fw-v77-","ram-usb-wifi-fw-v78-","ram-usb-wifi-fw-v79-","ram-usb-wifi-fw-v80-","ram-usb-wifi-fw-v81-","ram-usb-wifi-fw-v82-","ram-usb-wifi-fw-v83-","ram-usb-wifi-fw-v84-","ram-usb-wifi-fw-v85-","ram-usb-wifi-fw-v86-","ram-usb-wifi-fw-v87-","ram-usb-wifi-fw-v88-","ram-usb-wifi-fw-v89-","ram-usb-wifi-fw-v90-","ram-usb-wifi-fw-v91-","ram-usb-wifi-fw-v92-","ram-usb-wifi-fw-v93-","ram-usb-wifi-fw-v94-","ram-usb-wifi-fw-v95-","ram-usb-wifi-fw-v96-","ram-usb-wifi-fw-v97-","ram-usb-wifi-fw-v98-","ram-usb-wifi-fw-v99-","ram-usb-wifi-fw-v100-","ram-usb-wifi-fw-v101-","ram-usb-wifi-fw-v102-")): cmdline += " srvros.wifi-bbp-switch=1"
        if version.startswith(("ram-usb-wifi-fw-v49-","ram-usb-wifi-fw-v50-","ram-usb-wifi-fw-v51-","ram-usb-wifi-fw-v52-","ram-usb-wifi-fw-v53-","ram-usb-wifi-fw-v54-","ram-usb-wifi-fw-v55-","ram-usb-wifi-fw-v56-","ram-usb-wifi-fw-v57-","ram-usb-wifi-fw-v58-","ram-usb-wifi-fw-v59-","ram-usb-wifi-fw-v60-","ram-usb-wifi-fw-v61-","ram-usb-wifi-fw-v62-","ram-usb-wifi-fw-v63-","ram-usb-wifi-fw-v64-","ram-usb-wifi-fw-v65-","ram-usb-wifi-fw-v66-","ram-usb-wifi-fw-v67-","ram-usb-wifi-fw-v68-","ram-usb-wifi-fw-v69-","ram-usb-wifi-fw-v70-","ram-usb-wifi-fw-v71-","ram-usb-wifi-fw-v72-","ram-usb-wifi-fw-v73-","ram-usb-wifi-fw-v74-","ram-usb-wifi-fw-v75-","ram-usb-wifi-fw-v76-","ram-usb-wifi-fw-v77-","ram-usb-wifi-fw-v78-","ram-usb-wifi-fw-v79-","ram-usb-wifi-fw-v80-","ram-usb-wifi-fw-v81-","ram-usb-wifi-fw-v82-","ram-usb-wifi-fw-v83-","ram-usb-wifi-fw-v84-","ram-usb-wifi-fw-v85-","ram-usb-wifi-fw-v86-","ram-usb-wifi-fw-v87-","ram-usb-wifi-fw-v88-","ram-usb-wifi-fw-v89-","ram-usb-wifi-fw-v90-","ram-usb-wifi-fw-v91-","ram-usb-wifi-fw-v92-","ram-usb-wifi-fw-v93-","ram-usb-wifi-fw-v94-","ram-usb-wifi-fw-v95-","ram-usb-wifi-fw-v96-","ram-usb-wifi-fw-v97-","ram-usb-wifi-fw-v98-","ram-usb-wifi-fw-v99-","ram-usb-wifi-fw-v100-","ram-usb-wifi-fw-v101-","ram-usb-wifi-fw-v102-")): cmdline += " srvros.wifi-dcoc=1"
        if version.startswith(("ram-usb-wifi-fw-v50-","ram-usb-wifi-fw-v51-","ram-usb-wifi-fw-v52-","ram-usb-wifi-fw-v53-","ram-usb-wifi-fw-v54-","ram-usb-wifi-fw-v55-","ram-usb-wifi-fw-v56-","ram-usb-wifi-fw-v57-","ram-usb-wifi-fw-v58-","ram-usb-wifi-fw-v59-","ram-usb-wifi-fw-v60-","ram-usb-wifi-fw-v61-","ram-usb-wifi-fw-v62-","ram-usb-wifi-fw-v63-","ram-usb-wifi-fw-v64-","ram-usb-wifi-fw-v65-","ram-usb-wifi-fw-v66-","ram-usb-wifi-fw-v67-","ram-usb-wifi-fw-v68-","ram-usb-wifi-fw-v69-","ram-usb-wifi-fw-v70-","ram-usb-wifi-fw-v71-","ram-usb-wifi-fw-v72-","ram-usb-wifi-fw-v73-","ram-usb-wifi-fw-v74-","ram-usb-wifi-fw-v75-","ram-usb-wifi-fw-v76-","ram-usb-wifi-fw-v77-","ram-usb-wifi-fw-v78-","ram-usb-wifi-fw-v79-","ram-usb-wifi-fw-v80-","ram-usb-wifi-fw-v81-","ram-usb-wifi-fw-v82-","ram-usb-wifi-fw-v83-","ram-usb-wifi-fw-v84-","ram-usb-wifi-fw-v85-","ram-usb-wifi-fw-v86-","ram-usb-wifi-fw-v87-","ram-usb-wifi-fw-v88-","ram-usb-wifi-fw-v89-","ram-usb-wifi-fw-v90-","ram-usb-wifi-fw-v91-","ram-usb-wifi-fw-v92-","ram-usb-wifi-fw-v93-","ram-usb-wifi-fw-v94-","ram-usb-wifi-fw-v95-","ram-usb-wifi-fw-v96-","ram-usb-wifi-fw-v97-","ram-usb-wifi-fw-v98-","ram-usb-wifi-fw-v99-","ram-usb-wifi-fw-v100-","ram-usb-wifi-fw-v101-","ram-usb-wifi-fw-v102-")): cmdline += " srvros.wifi-skey=1"
        if version.startswith(("ram-usb-wifi-fw-v51-","ram-usb-wifi-fw-v52-","ram-usb-wifi-fw-v53-","ram-usb-wifi-fw-v54-","ram-usb-wifi-fw-v55-","ram-usb-wifi-fw-v56-","ram-usb-wifi-fw-v57-","ram-usb-wifi-fw-v58-","ram-usb-wifi-fw-v59-","ram-usb-wifi-fw-v60-","ram-usb-wifi-fw-v61-","ram-usb-wifi-fw-v62-","ram-usb-wifi-fw-v63-","ram-usb-wifi-fw-v64-","ram-usb-wifi-fw-v65-","ram-usb-wifi-fw-v66-","ram-usb-wifi-fw-v67-","ram-usb-wifi-fw-v68-","ram-usb-wifi-fw-v69-","ram-usb-wifi-fw-v70-","ram-usb-wifi-fw-v71-","ram-usb-wifi-fw-v72-","ram-usb-wifi-fw-v73-","ram-usb-wifi-fw-v74-","ram-usb-wifi-fw-v75-","ram-usb-wifi-fw-v76-","ram-usb-wifi-fw-v77-","ram-usb-wifi-fw-v78-","ram-usb-wifi-fw-v79-","ram-usb-wifi-fw-v80-","ram-usb-wifi-fw-v81-","ram-usb-wifi-fw-v82-","ram-usb-wifi-fw-v83-","ram-usb-wifi-fw-v84-","ram-usb-wifi-fw-v85-","ram-usb-wifi-fw-v86-","ram-usb-wifi-fw-v87-","ram-usb-wifi-fw-v88-","ram-usb-wifi-fw-v89-","ram-usb-wifi-fw-v90-","ram-usb-wifi-fw-v91-","ram-usb-wifi-fw-v92-","ram-usb-wifi-fw-v93-","ram-usb-wifi-fw-v94-","ram-usb-wifi-fw-v95-","ram-usb-wifi-fw-v96-","ram-usb-wifi-fw-v97-","ram-usb-wifi-fw-v98-","ram-usb-wifi-fw-v99-","ram-usb-wifi-fw-v100-","ram-usb-wifi-fw-v101-","ram-usb-wifi-fw-v102-")): cmdline += " srvros.wifi-wcid=1"
        if version.startswith(("ram-usb-wifi-fw-v52-","ram-usb-wifi-fw-v53-","ram-usb-wifi-fw-v54-","ram-usb-wifi-fw-v55-","ram-usb-wifi-fw-v56-","ram-usb-wifi-fw-v57-","ram-usb-wifi-fw-v58-","ram-usb-wifi-fw-v59-","ram-usb-wifi-fw-v60-","ram-usb-wifi-fw-v61-","ram-usb-wifi-fw-v62-","ram-usb-wifi-fw-v63-","ram-usb-wifi-fw-v64-","ram-usb-wifi-fw-v65-","ram-usb-wifi-fw-v66-","ram-usb-wifi-fw-v67-","ram-usb-wifi-fw-v68-","ram-usb-wifi-fw-v69-","ram-usb-wifi-fw-v70-","ram-usb-wifi-fw-v71-","ram-usb-wifi-fw-v72-","ram-usb-wifi-fw-v73-","ram-usb-wifi-fw-v74-","ram-usb-wifi-fw-v75-","ram-usb-wifi-fw-v76-","ram-usb-wifi-fw-v77-","ram-usb-wifi-fw-v78-","ram-usb-wifi-fw-v79-","ram-usb-wifi-fw-v80-","ram-usb-wifi-fw-v81-","ram-usb-wifi-fw-v82-","ram-usb-wifi-fw-v83-","ram-usb-wifi-fw-v84-","ram-usb-wifi-fw-v85-","ram-usb-wifi-fw-v86-","ram-usb-wifi-fw-v87-","ram-usb-wifi-fw-v88-","ram-usb-wifi-fw-v89-","ram-usb-wifi-fw-v90-","ram-usb-wifi-fw-v91-","ram-usb-wifi-fw-v92-","ram-usb-wifi-fw-v93-","ram-usb-wifi-fw-v94-","ram-usb-wifi-fw-v95-","ram-usb-wifi-fw-v96-","ram-usb-wifi-fw-v97-","ram-usb-wifi-fw-v98-","ram-usb-wifi-fw-v99-","ram-usb-wifi-fw-v100-","ram-usb-wifi-fw-v101-","ram-usb-wifi-fw-v102-")): cmdline += " srvros.wifi-mac-tail=1"
        if version.startswith(("ram-usb-wifi-fw-v53-","ram-usb-wifi-fw-v54-","ram-usb-wifi-fw-v55-","ram-usb-wifi-fw-v56-","ram-usb-wifi-fw-v57-","ram-usb-wifi-fw-v58-","ram-usb-wifi-fw-v59-","ram-usb-wifi-fw-v60-","ram-usb-wifi-fw-v61-","ram-usb-wifi-fw-v62-","ram-usb-wifi-fw-v63-","ram-usb-wifi-fw-v64-","ram-usb-wifi-fw-v65-","ram-usb-wifi-fw-v66-","ram-usb-wifi-fw-v67-","ram-usb-wifi-fw-v68-","ram-usb-wifi-fw-v69-","ram-usb-wifi-fw-v70-","ram-usb-wifi-fw-v71-","ram-usb-wifi-fw-v72-","ram-usb-wifi-fw-v73-","ram-usb-wifi-fw-v74-","ram-usb-wifi-fw-v75-","ram-usb-wifi-fw-v76-","ram-usb-wifi-fw-v77-","ram-usb-wifi-fw-v78-","ram-usb-wifi-fw-v79-","ram-usb-wifi-fw-v80-","ram-usb-wifi-fw-v81-","ram-usb-wifi-fw-v82-","ram-usb-wifi-fw-v83-","ram-usb-wifi-fw-v84-","ram-usb-wifi-fw-v85-","ram-usb-wifi-fw-v86-","ram-usb-wifi-fw-v87-","ram-usb-wifi-fw-v88-","ram-usb-wifi-fw-v89-","ram-usb-wifi-fw-v90-","ram-usb-wifi-fw-v91-","ram-usb-wifi-fw-v92-","ram-usb-wifi-fw-v93-","ram-usb-wifi-fw-v94-","ram-usb-wifi-fw-v95-","ram-usb-wifi-fw-v96-","ram-usb-wifi-fw-v97-","ram-usb-wifi-fw-v98-","ram-usb-wifi-fw-v99-","ram-usb-wifi-fw-v100-","ram-usb-wifi-fw-v101-","ram-usb-wifi-fw-v102-")): cmdline += " srvros.wifi-mac-fixed=1"
        if version.startswith(("ram-usb-wifi-fw-v54-","ram-usb-wifi-fw-v55-","ram-usb-wifi-fw-v56-","ram-usb-wifi-fw-v57-","ram-usb-wifi-fw-v58-","ram-usb-wifi-fw-v59-","ram-usb-wifi-fw-v60-","ram-usb-wifi-fw-v61-","ram-usb-wifi-fw-v62-","ram-usb-wifi-fw-v63-","ram-usb-wifi-fw-v64-","ram-usb-wifi-fw-v65-","ram-usb-wifi-fw-v66-","ram-usb-wifi-fw-v67-","ram-usb-wifi-fw-v68-","ram-usb-wifi-fw-v69-","ram-usb-wifi-fw-v70-","ram-usb-wifi-fw-v71-","ram-usb-wifi-fw-v72-","ram-usb-wifi-fw-v73-","ram-usb-wifi-fw-v74-","ram-usb-wifi-fw-v75-","ram-usb-wifi-fw-v76-","ram-usb-wifi-fw-v77-","ram-usb-wifi-fw-v78-","ram-usb-wifi-fw-v79-","ram-usb-wifi-fw-v80-","ram-usb-wifi-fw-v81-","ram-usb-wifi-fw-v82-","ram-usb-wifi-fw-v83-","ram-usb-wifi-fw-v84-","ram-usb-wifi-fw-v85-","ram-usb-wifi-fw-v86-","ram-usb-wifi-fw-v87-","ram-usb-wifi-fw-v88-","ram-usb-wifi-fw-v89-","ram-usb-wifi-fw-v90-","ram-usb-wifi-fw-v91-","ram-usb-wifi-fw-v92-","ram-usb-wifi-fw-v93-","ram-usb-wifi-fw-v94-","ram-usb-wifi-fw-v95-","ram-usb-wifi-fw-v96-","ram-usb-wifi-fw-v97-","ram-usb-wifi-fw-v98-","ram-usb-wifi-fw-v99-","ram-usb-wifi-fw-v100-","ram-usb-wifi-fw-v101-","ram-usb-wifi-fw-v102-")): cmdline += " srvros.wifi-efuse-map=1"
        if version.startswith(("ram-usb-wifi-fw-v55-","ram-usb-wifi-fw-v56-","ram-usb-wifi-fw-v57-","ram-usb-wifi-fw-v58-","ram-usb-wifi-fw-v59-","ram-usb-wifi-fw-v60-","ram-usb-wifi-fw-v61-","ram-usb-wifi-fw-v62-","ram-usb-wifi-fw-v63-","ram-usb-wifi-fw-v64-","ram-usb-wifi-fw-v65-","ram-usb-wifi-fw-v66-","ram-usb-wifi-fw-v67-","ram-usb-wifi-fw-v68-","ram-usb-wifi-fw-v69-","ram-usb-wifi-fw-v70-","ram-usb-wifi-fw-v71-","ram-usb-wifi-fw-v72-","ram-usb-wifi-fw-v73-","ram-usb-wifi-fw-v74-","ram-usb-wifi-fw-v75-","ram-usb-wifi-fw-v76-","ram-usb-wifi-fw-v77-","ram-usb-wifi-fw-v78-","ram-usb-wifi-fw-v79-","ram-usb-wifi-fw-v80-","ram-usb-wifi-fw-v81-","ram-usb-wifi-fw-v82-","ram-usb-wifi-fw-v83-","ram-usb-wifi-fw-v84-","ram-usb-wifi-fw-v85-","ram-usb-wifi-fw-v86-","ram-usb-wifi-fw-v87-","ram-usb-wifi-fw-v88-","ram-usb-wifi-fw-v89-","ram-usb-wifi-fw-v90-","ram-usb-wifi-fw-v91-","ram-usb-wifi-fw-v92-","ram-usb-wifi-fw-v93-","ram-usb-wifi-fw-v94-","ram-usb-wifi-fw-v95-","ram-usb-wifi-fw-v96-","ram-usb-wifi-fw-v97-","ram-usb-wifi-fw-v98-","ram-usb-wifi-fw-v99-","ram-usb-wifi-fw-v100-","ram-usb-wifi-fw-v101-","ram-usb-wifi-fw-v102-")): cmdline += " srvros.wifi-mac-address=1"
        if version.startswith(("ram-usb-wifi-fw-v56-","ram-usb-wifi-fw-v57-","ram-usb-wifi-fw-v58-","ram-usb-wifi-fw-v59-","ram-usb-wifi-fw-v60-","ram-usb-wifi-fw-v61-","ram-usb-wifi-fw-v62-","ram-usb-wifi-fw-v63-","ram-usb-wifi-fw-v64-","ram-usb-wifi-fw-v65-","ram-usb-wifi-fw-v66-","ram-usb-wifi-fw-v67-","ram-usb-wifi-fw-v68-","ram-usb-wifi-fw-v69-","ram-usb-wifi-fw-v70-","ram-usb-wifi-fw-v71-","ram-usb-wifi-fw-v72-","ram-usb-wifi-fw-v73-","ram-usb-wifi-fw-v74-","ram-usb-wifi-fw-v75-","ram-usb-wifi-fw-v76-","ram-usb-wifi-fw-v77-","ram-usb-wifi-fw-v78-","ram-usb-wifi-fw-v79-","ram-usb-wifi-fw-v80-","ram-usb-wifi-fw-v81-","ram-usb-wifi-fw-v82-","ram-usb-wifi-fw-v83-","ram-usb-wifi-fw-v84-","ram-usb-wifi-fw-v85-","ram-usb-wifi-fw-v86-","ram-usb-wifi-fw-v87-","ram-usb-wifi-fw-v88-","ram-usb-wifi-fw-v89-","ram-usb-wifi-fw-v90-","ram-usb-wifi-fw-v91-","ram-usb-wifi-fw-v92-","ram-usb-wifi-fw-v93-","ram-usb-wifi-fw-v94-","ram-usb-wifi-fw-v95-","ram-usb-wifi-fw-v96-","ram-usb-wifi-fw-v97-","ram-usb-wifi-fw-v98-","ram-usb-wifi-fw-v99-","ram-usb-wifi-fw-v100-","ram-usb-wifi-fw-v101-","ram-usb-wifi-fw-v102-")): cmdline += " srvros.wifi-mac-address-validate=1"
        if version.startswith(("ram-usb-wifi-fw-v57-","ram-usb-wifi-fw-v58-","ram-usb-wifi-fw-v59-","ram-usb-wifi-fw-v60-","ram-usb-wifi-fw-v61-","ram-usb-wifi-fw-v62-","ram-usb-wifi-fw-v63-","ram-usb-wifi-fw-v64-","ram-usb-wifi-fw-v65-","ram-usb-wifi-fw-v66-","ram-usb-wifi-fw-v67-","ram-usb-wifi-fw-v68-","ram-usb-wifi-fw-v69-","ram-usb-wifi-fw-v70-","ram-usb-wifi-fw-v71-","ram-usb-wifi-fw-v72-","ram-usb-wifi-fw-v73-","ram-usb-wifi-fw-v74-","ram-usb-wifi-fw-v75-","ram-usb-wifi-fw-v76-","ram-usb-wifi-fw-v77-","ram-usb-wifi-fw-v78-","ram-usb-wifi-fw-v79-","ram-usb-wifi-fw-v80-","ram-usb-wifi-fw-v81-","ram-usb-wifi-fw-v82-","ram-usb-wifi-fw-v83-","ram-usb-wifi-fw-v84-","ram-usb-wifi-fw-v85-","ram-usb-wifi-fw-v86-","ram-usb-wifi-fw-v87-","ram-usb-wifi-fw-v88-","ram-usb-wifi-fw-v89-","ram-usb-wifi-fw-v90-","ram-usb-wifi-fw-v91-","ram-usb-wifi-fw-v92-","ram-usb-wifi-fw-v93-","ram-usb-wifi-fw-v94-","ram-usb-wifi-fw-v95-","ram-usb-wifi-fw-v96-","ram-usb-wifi-fw-v97-","ram-usb-wifi-fw-v98-","ram-usb-wifi-fw-v99-","ram-usb-wifi-fw-v100-","ram-usb-wifi-fw-v101-","ram-usb-wifi-fw-v102-")): cmdline += " srvros.wifi-mac-board=1"
        if version.startswith(("ram-usb-wifi-fw-v58-","ram-usb-wifi-fw-v59-","ram-usb-wifi-fw-v60-","ram-usb-wifi-fw-v61-","ram-usb-wifi-fw-v62-","ram-usb-wifi-fw-v63-","ram-usb-wifi-fw-v64-","ram-usb-wifi-fw-v65-","ram-usb-wifi-fw-v66-","ram-usb-wifi-fw-v67-","ram-usb-wifi-fw-v68-","ram-usb-wifi-fw-v69-","ram-usb-wifi-fw-v70-","ram-usb-wifi-fw-v71-","ram-usb-wifi-fw-v72-","ram-usb-wifi-fw-v73-","ram-usb-wifi-fw-v74-","ram-usb-wifi-fw-v75-","ram-usb-wifi-fw-v76-","ram-usb-wifi-fw-v77-","ram-usb-wifi-fw-v78-","ram-usb-wifi-fw-v79-","ram-usb-wifi-fw-v80-","ram-usb-wifi-fw-v81-","ram-usb-wifi-fw-v82-","ram-usb-wifi-fw-v83-","ram-usb-wifi-fw-v84-","ram-usb-wifi-fw-v85-","ram-usb-wifi-fw-v86-","ram-usb-wifi-fw-v87-","ram-usb-wifi-fw-v88-","ram-usb-wifi-fw-v89-","ram-usb-wifi-fw-v90-","ram-usb-wifi-fw-v91-","ram-usb-wifi-fw-v92-","ram-usb-wifi-fw-v93-","ram-usb-wifi-fw-v94-","ram-usb-wifi-fw-v95-","ram-usb-wifi-fw-v96-","ram-usb-wifi-fw-v97-","ram-usb-wifi-fw-v98-","ram-usb-wifi-fw-v99-","ram-usb-wifi-fw-v100-","ram-usb-wifi-fw-v101-","ram-usb-wifi-fw-v102-")): cmdline += " srvros.wifi-ant-snapshot=1"
        if version.startswith(("ram-usb-wifi-fw-v59-","ram-usb-wifi-fw-v60-","ram-usb-wifi-fw-v61-","ram-usb-wifi-fw-v62-","ram-usb-wifi-fw-v63-","ram-usb-wifi-fw-v64-","ram-usb-wifi-fw-v65-","ram-usb-wifi-fw-v66-","ram-usb-wifi-fw-v67-","ram-usb-wifi-fw-v68-","ram-usb-wifi-fw-v69-","ram-usb-wifi-fw-v70-","ram-usb-wifi-fw-v71-","ram-usb-wifi-fw-v72-","ram-usb-wifi-fw-v73-","ram-usb-wifi-fw-v74-","ram-usb-wifi-fw-v75-","ram-usb-wifi-fw-v76-","ram-usb-wifi-fw-v77-","ram-usb-wifi-fw-v78-","ram-usb-wifi-fw-v79-","ram-usb-wifi-fw-v80-","ram-usb-wifi-fw-v81-","ram-usb-wifi-fw-v82-","ram-usb-wifi-fw-v83-","ram-usb-wifi-fw-v84-","ram-usb-wifi-fw-v85-","ram-usb-wifi-fw-v86-","ram-usb-wifi-fw-v87-","ram-usb-wifi-fw-v88-","ram-usb-wifi-fw-v89-","ram-usb-wifi-fw-v90-","ram-usb-wifi-fw-v91-","ram-usb-wifi-fw-v92-","ram-usb-wifi-fw-v93-","ram-usb-wifi-fw-v94-","ram-usb-wifi-fw-v95-","ram-usb-wifi-fw-v96-","ram-usb-wifi-fw-v97-","ram-usb-wifi-fw-v98-","ram-usb-wifi-fw-v99-","ram-usb-wifi-fw-v100-","ram-usb-wifi-fw-v101-","ram-usb-wifi-fw-v102-")): cmdline += " srvros.wifi-ant-init=1"
        if version.startswith(("ram-usb-wifi-fw-v60-","ram-usb-wifi-fw-v61-","ram-usb-wifi-fw-v62-","ram-usb-wifi-fw-v63-","ram-usb-wifi-fw-v64-","ram-usb-wifi-fw-v65-","ram-usb-wifi-fw-v66-","ram-usb-wifi-fw-v67-","ram-usb-wifi-fw-v68-","ram-usb-wifi-fw-v69-","ram-usb-wifi-fw-v70-","ram-usb-wifi-fw-v71-","ram-usb-wifi-fw-v72-","ram-usb-wifi-fw-v73-","ram-usb-wifi-fw-v74-","ram-usb-wifi-fw-v75-","ram-usb-wifi-fw-v76-","ram-usb-wifi-fw-v77-","ram-usb-wifi-fw-v78-","ram-usb-wifi-fw-v79-","ram-usb-wifi-fw-v80-","ram-usb-wifi-fw-v81-","ram-usb-wifi-fw-v82-","ram-usb-wifi-fw-v83-","ram-usb-wifi-fw-v84-","ram-usb-wifi-fw-v85-","ram-usb-wifi-fw-v86-","ram-usb-wifi-fw-v87-","ram-usb-wifi-fw-v88-","ram-usb-wifi-fw-v89-","ram-usb-wifi-fw-v90-","ram-usb-wifi-fw-v91-","ram-usb-wifi-fw-v92-","ram-usb-wifi-fw-v93-","ram-usb-wifi-fw-v94-","ram-usb-wifi-fw-v95-","ram-usb-wifi-fw-v96-","ram-usb-wifi-fw-v97-","ram-usb-wifi-fw-v98-","ram-usb-wifi-fw-v99-","ram-usb-wifi-fw-v100-","ram-usb-wifi-fw-v101-","ram-usb-wifi-fw-v102-")): cmdline += " srvros.wifi-rf-probe=1"
        if version.startswith(("ram-usb-wifi-fw-v61-","ram-usb-wifi-fw-v62-","ram-usb-wifi-fw-v63-","ram-usb-wifi-fw-v64-","ram-usb-wifi-fw-v65-")): cmdline += " srvros.wifi-rf-central=1"
        if version.startswith(("ram-usb-wifi-fw-v62-","ram-usb-wifi-fw-v63-","ram-usb-wifi-fw-v64-","ram-usb-wifi-fw-v65-")): cmdline += " srvros.wifi-rf-six=1"
        if version.startswith(("ram-usb-wifi-fw-v63-","ram-usb-wifi-fw-v64-","ram-usb-wifi-fw-v65-")): cmdline += " srvros.wifi-rf-csr=1"
        if version.startswith(("ram-usb-wifi-fw-v64-","ram-usb-wifi-fw-v65-")): cmdline += " srvros.wifi-rf-write=1"
        if version.startswith("ram-usb-wifi-fw-v65-"): cmdline += " srvros.wifi-rf-state=1"
        if version.startswith(("ram-usb-wifi-fw-v66-","ram-usb-wifi-fw-v67-","ram-usb-wifi-fw-v68-","ram-usb-wifi-fw-v69-","ram-usb-wifi-fw-v70-","ram-usb-wifi-fw-v71-","ram-usb-wifi-fw-v72-","ram-usb-wifi-fw-v73-","ram-usb-wifi-fw-v74-","ram-usb-wifi-fw-v75-","ram-usb-wifi-fw-v76-","ram-usb-wifi-fw-v77-","ram-usb-wifi-fw-v78-","ram-usb-wifi-fw-v79-","ram-usb-wifi-fw-v80-","ram-usb-wifi-fw-v81-","ram-usb-wifi-fw-v82-","ram-usb-wifi-fw-v83-","ram-usb-wifi-fw-v84-","ram-usb-wifi-fw-v85-","ram-usb-wifi-fw-v86-","ram-usb-wifi-fw-v87-","ram-usb-wifi-fw-v88-","ram-usb-wifi-fw-v89-","ram-usb-wifi-fw-v90-","ram-usb-wifi-fw-v91-","ram-usb-wifi-fw-v92-","ram-usb-wifi-fw-v93-","ram-usb-wifi-fw-v94-","ram-usb-wifi-fw-v95-","ram-usb-wifi-fw-v96-","ram-usb-wifi-fw-v97-","ram-usb-wifi-fw-v98-","ram-usb-wifi-fw-v99-","ram-usb-wifi-fw-v100-","ram-usb-wifi-fw-v101-","ram-usb-wifi-fw-v102-")): cmdline += " srvros.wifi-rf-table=1"
        if version.startswith(("ram-usb-wifi-fw-v67-","ram-usb-wifi-fw-v68-","ram-usb-wifi-fw-v69-","ram-usb-wifi-fw-v70-","ram-usb-wifi-fw-v71-","ram-usb-wifi-fw-v72-","ram-usb-wifi-fw-v73-","ram-usb-wifi-fw-v74-","ram-usb-wifi-fw-v75-","ram-usb-wifi-fw-v76-","ram-usb-wifi-fw-v77-","ram-usb-wifi-fw-v78-","ram-usb-wifi-fw-v79-","ram-usb-wifi-fw-v80-","ram-usb-wifi-fw-v81-","ram-usb-wifi-fw-v82-","ram-usb-wifi-fw-v83-","ram-usb-wifi-fw-v84-","ram-usb-wifi-fw-v85-","ram-usb-wifi-fw-v86-","ram-usb-wifi-fw-v87-","ram-usb-wifi-fw-v88-","ram-usb-wifi-fw-v89-","ram-usb-wifi-fw-v90-","ram-usb-wifi-fw-v91-","ram-usb-wifi-fw-v92-","ram-usb-wifi-fw-v93-","ram-usb-wifi-fw-v94-","ram-usb-wifi-fw-v95-","ram-usb-wifi-fw-v96-","ram-usb-wifi-fw-v97-","ram-usb-wifi-fw-v98-","ram-usb-wifi-fw-v99-","ram-usb-wifi-fw-v100-","ram-usb-wifi-fw-v101-","ram-usb-wifi-fw-v102-")): cmdline += " srvros.wifi-rf-bank5=1"
        if version.startswith(("ram-usb-wifi-fw-v68-","ram-usb-wifi-fw-v69-","ram-usb-wifi-fw-v70-","ram-usb-wifi-fw-v71-","ram-usb-wifi-fw-v72-","ram-usb-wifi-fw-v73-","ram-usb-wifi-fw-v74-","ram-usb-wifi-fw-v75-","ram-usb-wifi-fw-v76-","ram-usb-wifi-fw-v77-","ram-usb-wifi-fw-v78-","ram-usb-wifi-fw-v79-","ram-usb-wifi-fw-v80-","ram-usb-wifi-fw-v81-","ram-usb-wifi-fw-v82-","ram-usb-wifi-fw-v83-","ram-usb-wifi-fw-v84-","ram-usb-wifi-fw-v85-","ram-usb-wifi-fw-v86-","ram-usb-wifi-fw-v87-","ram-usb-wifi-fw-v88-","ram-usb-wifi-fw-v89-","ram-usb-wifi-fw-v90-","ram-usb-wifi-fw-v91-","ram-usb-wifi-fw-v92-","ram-usb-wifi-fw-v93-","ram-usb-wifi-fw-v94-","ram-usb-wifi-fw-v95-","ram-usb-wifi-fw-v96-","ram-usb-wifi-fw-v97-","ram-usb-wifi-fw-v98-","ram-usb-wifi-fw-v99-","ram-usb-wifi-fw-v100-","ram-usb-wifi-fw-v101-","ram-usb-wifi-fw-v102-")): cmdline += " srvros.wifi-rf-bank6=1"
        if version.startswith(("ram-usb-wifi-fw-v69-","ram-usb-wifi-fw-v70-","ram-usb-wifi-fw-v71-","ram-usb-wifi-fw-v72-","ram-usb-wifi-fw-v73-","ram-usb-wifi-fw-v74-","ram-usb-wifi-fw-v75-","ram-usb-wifi-fw-v76-","ram-usb-wifi-fw-v77-","ram-usb-wifi-fw-v78-","ram-usb-wifi-fw-v79-","ram-usb-wifi-fw-v80-","ram-usb-wifi-fw-v81-","ram-usb-wifi-fw-v82-","ram-usb-wifi-fw-v83-","ram-usb-wifi-fw-v84-","ram-usb-wifi-fw-v85-","ram-usb-wifi-fw-v86-","ram-usb-wifi-fw-v87-","ram-usb-wifi-fw-v88-","ram-usb-wifi-fw-v89-","ram-usb-wifi-fw-v90-","ram-usb-wifi-fw-v91-","ram-usb-wifi-fw-v92-","ram-usb-wifi-fw-v93-","ram-usb-wifi-fw-v94-","ram-usb-wifi-fw-v95-","ram-usb-wifi-fw-v96-","ram-usb-wifi-fw-v97-","ram-usb-wifi-fw-v98-","ram-usb-wifi-fw-v99-","ram-usb-wifi-fw-v100-","ram-usb-wifi-fw-v101-","ram-usb-wifi-fw-v102-")): cmdline += " srvros.wifi-rf-vga=1"
        if version.startswith(("ram-usb-wifi-fw-v70-","ram-usb-wifi-fw-v71-","ram-usb-wifi-fw-v72-","ram-usb-wifi-fw-v73-","ram-usb-wifi-fw-v74-","ram-usb-wifi-fw-v75-","ram-usb-wifi-fw-v76-","ram-usb-wifi-fw-v77-","ram-usb-wifi-fw-v78-","ram-usb-wifi-fw-v79-","ram-usb-wifi-fw-v80-","ram-usb-wifi-fw-v81-","ram-usb-wifi-fw-v82-","ram-usb-wifi-fw-v83-","ram-usb-wifi-fw-v84-","ram-usb-wifi-fw-v85-","ram-usb-wifi-fw-v86-","ram-usb-wifi-fw-v87-","ram-usb-wifi-fw-v88-","ram-usb-wifi-fw-v89-","ram-usb-wifi-fw-v90-","ram-usb-wifi-fw-v91-","ram-usb-wifi-fw-v92-","ram-usb-wifi-fw-v93-","ram-usb-wifi-fw-v94-","ram-usb-wifi-fw-v95-","ram-usb-wifi-fw-v96-","ram-usb-wifi-fw-v97-","ram-usb-wifi-fw-v98-","ram-usb-wifi-fw-v99-","ram-usb-wifi-fw-v100-","ram-usb-wifi-fw-v101-","ram-usb-wifi-fw-v102-")): cmdline += " srvros.wifi-rf-g20=1"
        if version.startswith(("ram-usb-wifi-fw-v71-","ram-usb-wifi-fw-v72-","ram-usb-wifi-fw-v73-","ram-usb-wifi-fw-v74-","ram-usb-wifi-fw-v75-","ram-usb-wifi-fw-v76-","ram-usb-wifi-fw-v77-","ram-usb-wifi-fw-v78-","ram-usb-wifi-fw-v79-","ram-usb-wifi-fw-v80-","ram-usb-wifi-fw-v81-","ram-usb-wifi-fw-v82-","ram-usb-wifi-fw-v83-","ram-usb-wifi-fw-v84-","ram-usb-wifi-fw-v85-","ram-usb-wifi-fw-v86-","ram-usb-wifi-fw-v87-","ram-usb-wifi-fw-v88-","ram-usb-wifi-fw-v89-","ram-usb-wifi-fw-v90-","ram-usb-wifi-fw-v91-","ram-usb-wifi-fw-v92-","ram-usb-wifi-fw-v93-","ram-usb-wifi-fw-v94-","ram-usb-wifi-fw-v95-","ram-usb-wifi-fw-v96-","ram-usb-wifi-fw-v97-","ram-usb-wifi-fw-v98-","ram-usb-wifi-fw-v99-","ram-usb-wifi-fw-v100-","ram-usb-wifi-fw-v101-","ram-usb-wifi-fw-v102-")): cmdline += " srvros.wifi-rf-trim=1"
        if version.startswith(("ram-usb-wifi-fw-v72-","ram-usb-wifi-fw-v73-","ram-usb-wifi-fw-v74-","ram-usb-wifi-fw-v75-","ram-usb-wifi-fw-v76-","ram-usb-wifi-fw-v77-","ram-usb-wifi-fw-v78-","ram-usb-wifi-fw-v79-","ram-usb-wifi-fw-v80-","ram-usb-wifi-fw-v81-","ram-usb-wifi-fw-v82-","ram-usb-wifi-fw-v83-","ram-usb-wifi-fw-v84-","ram-usb-wifi-fw-v85-","ram-usb-wifi-fw-v86-","ram-usb-wifi-fw-v87-","ram-usb-wifi-fw-v88-","ram-usb-wifi-fw-v89-","ram-usb-wifi-fw-v90-","ram-usb-wifi-fw-v91-","ram-usb-wifi-fw-v92-","ram-usb-wifi-fw-v93-","ram-usb-wifi-fw-v94-","ram-usb-wifi-fw-v95-","ram-usb-wifi-fw-v96-","ram-usb-wifi-fw-v97-","ram-usb-wifi-fw-v98-","ram-usb-wifi-fw-v99-","ram-usb-wifi-fw-v100-","ram-usb-wifi-fw-v101-","ram-usb-wifi-fw-v102-")): cmdline += " srvros.wifi-rf-cal=1"
        if version.startswith(("ram-usb-wifi-fw-v73-","ram-usb-wifi-fw-v74-","ram-usb-wifi-fw-v75-","ram-usb-wifi-fw-v76-","ram-usb-wifi-fw-v77-","ram-usb-wifi-fw-v78-","ram-usb-wifi-fw-v79-","ram-usb-wifi-fw-v80-","ram-usb-wifi-fw-v81-","ram-usb-wifi-fw-v82-","ram-usb-wifi-fw-v83-","ram-usb-wifi-fw-v84-","ram-usb-wifi-fw-v85-","ram-usb-wifi-fw-v86-","ram-usb-wifi-fw-v87-","ram-usb-wifi-fw-v88-","ram-usb-wifi-fw-v89-","ram-usb-wifi-fw-v90-","ram-usb-wifi-fw-v91-","ram-usb-wifi-fw-v92-","ram-usb-wifi-fw-v93-","ram-usb-wifi-fw-v94-","ram-usb-wifi-fw-v95-","ram-usb-wifi-fw-v96-","ram-usb-wifi-fw-v97-","ram-usb-wifi-fw-v98-","ram-usb-wifi-fw-v99-","ram-usb-wifi-fw-v100-","ram-usb-wifi-fw-v101-","ram-usb-wifi-fw-v102-")): cmdline += " srvros.wifi-rf-wait=1"
        if version.startswith(("ram-usb-wifi-fw-v74-","ram-usb-wifi-fw-v75-","ram-usb-wifi-fw-v76-","ram-usb-wifi-fw-v77-","ram-usb-wifi-fw-v78-","ram-usb-wifi-fw-v79-","ram-usb-wifi-fw-v80-","ram-usb-wifi-fw-v81-","ram-usb-wifi-fw-v82-","ram-usb-wifi-fw-v83-","ram-usb-wifi-fw-v84-","ram-usb-wifi-fw-v85-","ram-usb-wifi-fw-v86-","ram-usb-wifi-fw-v87-","ram-usb-wifi-fw-v88-","ram-usb-wifi-fw-v89-","ram-usb-wifi-fw-v90-","ram-usb-wifi-fw-v91-","ram-usb-wifi-fw-v92-","ram-usb-wifi-fw-v93-","ram-usb-wifi-fw-v94-","ram-usb-wifi-fw-v95-","ram-usb-wifi-fw-v96-","ram-usb-wifi-fw-v97-","ram-usb-wifi-fw-v98-","ram-usb-wifi-fw-v99-","ram-usb-wifi-fw-v100-","ram-usb-wifi-fw-v101-","ram-usb-wifi-fw-v102-")): cmdline += " srvros.wifi-path=1"
        if version.startswith(("ram-usb-wifi-fw-v75-","ram-usb-wifi-fw-v76-","ram-usb-wifi-fw-v77-","ram-usb-wifi-fw-v78-","ram-usb-wifi-fw-v79-","ram-usb-wifi-fw-v80-","ram-usb-wifi-fw-v81-","ram-usb-wifi-fw-v82-","ram-usb-wifi-fw-v83-","ram-usb-wifi-fw-v84-","ram-usb-wifi-fw-v85-","ram-usb-wifi-fw-v86-","ram-usb-wifi-fw-v87-","ram-usb-wifi-fw-v88-","ram-usb-wifi-fw-v89-","ram-usb-wifi-fw-v90-","ram-usb-wifi-fw-v91-","ram-usb-wifi-fw-v92-","ram-usb-wifi-fw-v93-","ram-usb-wifi-fw-v94-","ram-usb-wifi-fw-v95-","ram-usb-wifi-fw-v96-","ram-usb-wifi-fw-v97-","ram-usb-wifi-fw-v98-","ram-usb-wifi-fw-v99-","ram-usb-wifi-fw-v100-","ram-usb-wifi-fw-v101-","ram-usb-wifi-fw-v102-")): cmdline += " srvros.wifi-channel-state=1"
        if version.startswith(("ram-usb-wifi-fw-v76-","ram-usb-wifi-fw-v77-","ram-usb-wifi-fw-v78-","ram-usb-wifi-fw-v79-","ram-usb-wifi-fw-v80-","ram-usb-wifi-fw-v81-","ram-usb-wifi-fw-v82-","ram-usb-wifi-fw-v83-","ram-usb-wifi-fw-v84-","ram-usb-wifi-fw-v85-","ram-usb-wifi-fw-v86-","ram-usb-wifi-fw-v87-","ram-usb-wifi-fw-v88-","ram-usb-wifi-fw-v89-","ram-usb-wifi-fw-v90-","ram-usb-wifi-fw-v91-","ram-usb-wifi-fw-v92-","ram-usb-wifi-fw-v93-","ram-usb-wifi-fw-v94-","ram-usb-wifi-fw-v95-","ram-usb-wifi-fw-v96-","ram-usb-wifi-fw-v97-","ram-usb-wifi-fw-v98-","ram-usb-wifi-fw-v99-","ram-usb-wifi-fw-v100-","ram-usb-wifi-fw-v101-","ram-usb-wifi-fw-v102-")): cmdline += " srvros.wifi-channel-observe=1"
        if version.startswith(("ram-usb-wifi-fw-v77-","ram-usb-wifi-fw-v78-","ram-usb-wifi-fw-v79-","ram-usb-wifi-fw-v80-","ram-usb-wifi-fw-v81-","ram-usb-wifi-fw-v82-","ram-usb-wifi-fw-v83-","ram-usb-wifi-fw-v84-","ram-usb-wifi-fw-v85-","ram-usb-wifi-fw-v86-","ram-usb-wifi-fw-v87-","ram-usb-wifi-fw-v88-","ram-usb-wifi-fw-v89-","ram-usb-wifi-fw-v90-","ram-usb-wifi-fw-v91-","ram-usb-wifi-fw-v92-","ram-usb-wifi-fw-v93-","ram-usb-wifi-fw-v94-","ram-usb-wifi-fw-v95-","ram-usb-wifi-fw-v96-","ram-usb-wifi-fw-v97-","ram-usb-wifi-fw-v98-","ram-usb-wifi-fw-v99-","ram-usb-wifi-fw-v100-","ram-usb-wifi-fw-v101-","ram-usb-wifi-fw-v102-")): cmdline += " srvros.wifi-vco-ready=1"
        if version.startswith(("ram-usb-wifi-fw-v78-","ram-usb-wifi-fw-v79-","ram-usb-wifi-fw-v80-","ram-usb-wifi-fw-v81-","ram-usb-wifi-fw-v82-","ram-usb-wifi-fw-v83-","ram-usb-wifi-fw-v84-","ram-usb-wifi-fw-v85-","ram-usb-wifi-fw-v86-","ram-usb-wifi-fw-v87-","ram-usb-wifi-fw-v88-","ram-usb-wifi-fw-v89-","ram-usb-wifi-fw-v90-","ram-usb-wifi-fw-v91-","ram-usb-wifi-fw-v92-","ram-usb-wifi-fw-v93-","ram-usb-wifi-fw-v94-","ram-usb-wifi-fw-v95-","ram-usb-wifi-fw-v96-","ram-usb-wifi-fw-v97-","ram-usb-wifi-fw-v98-","ram-usb-wifi-fw-v99-","ram-usb-wifi-fw-v100-","ram-usb-wifi-fw-v101-","ram-usb-wifi-fw-v102-")): cmdline += " srvros.wifi-usb-cycle=1"
        if version.startswith(("ram-usb-wifi-fw-v79-","ram-usb-wifi-fw-v80-","ram-usb-wifi-fw-v81-","ram-usb-wifi-fw-v82-","ram-usb-wifi-fw-v83-","ram-usb-wifi-fw-v84-","ram-usb-wifi-fw-v85-","ram-usb-wifi-fw-v86-","ram-usb-wifi-fw-v87-","ram-usb-wifi-fw-v88-","ram-usb-wifi-fw-v89-","ram-usb-wifi-fw-v90-","ram-usb-wifi-fw-v91-","ram-usb-wifi-fw-v92-","ram-usb-wifi-fw-v93-","ram-usb-wifi-fw-v94-","ram-usb-wifi-fw-v95-","ram-usb-wifi-fw-v96-","ram-usb-wifi-fw-v97-","ram-usb-wifi-fw-v98-","ram-usb-wifi-fw-v99-","ram-usb-wifi-fw-v100-","ram-usb-wifi-fw-v101-","ram-usb-wifi-fw-v102-")): cmdline += " srvros.wifi-bw-observe=1"
        if version.startswith(("ram-usb-wifi-fw-v80-","ram-usb-wifi-fw-v81-","ram-usb-wifi-fw-v82-","ram-usb-wifi-fw-v83-","ram-usb-wifi-fw-v84-","ram-usb-wifi-fw-v85-","ram-usb-wifi-fw-v86-","ram-usb-wifi-fw-v87-","ram-usb-wifi-fw-v88-","ram-usb-wifi-fw-v89-","ram-usb-wifi-fw-v90-","ram-usb-wifi-fw-v91-","ram-usb-wifi-fw-v92-","ram-usb-wifi-fw-v93-","ram-usb-wifi-fw-v94-","ram-usb-wifi-fw-v95-","ram-usb-wifi-fw-v96-","ram-usb-wifi-fw-v97-","ram-usb-wifi-fw-v98-","ram-usb-wifi-fw-v99-","ram-usb-wifi-fw-v100-","ram-usb-wifi-fw-v101-","ram-usb-wifi-fw-v102-")): cmdline += " srvros.wifi-bbp20=1"
        if version.startswith(("ram-usb-wifi-fw-v81-","ram-usb-wifi-fw-v82-","ram-usb-wifi-fw-v83-","ram-usb-wifi-fw-v84-","ram-usb-wifi-fw-v85-","ram-usb-wifi-fw-v86-","ram-usb-wifi-fw-v87-","ram-usb-wifi-fw-v88-","ram-usb-wifi-fw-v89-","ram-usb-wifi-fw-v90-","ram-usb-wifi-fw-v91-","ram-usb-wifi-fw-v92-","ram-usb-wifi-fw-v93-","ram-usb-wifi-fw-v94-","ram-usb-wifi-fw-v95-","ram-usb-wifi-fw-v96-","ram-usb-wifi-fw-v97-","ram-usb-wifi-fw-v98-","ram-usb-wifi-fw-v99-","ram-usb-wifi-fw-v100-","ram-usb-wifi-fw-v101-","ram-usb-wifi-fw-v102-")): cmdline += " srvros.wifi-channel-probe=1"
        if version.startswith(("ram-usb-wifi-fw-v82-","ram-usb-wifi-fw-v83-","ram-usb-wifi-fw-v84-","ram-usb-wifi-fw-v85-","ram-usb-wifi-fw-v86-","ram-usb-wifi-fw-v87-","ram-usb-wifi-fw-v88-","ram-usb-wifi-fw-v89-","ram-usb-wifi-fw-v90-","ram-usb-wifi-fw-v91-","ram-usb-wifi-fw-v92-","ram-usb-wifi-fw-v93-","ram-usb-wifi-fw-v94-","ram-usb-wifi-fw-v95-","ram-usb-wifi-fw-v96-","ram-usb-wifi-fw-v97-","ram-usb-wifi-fw-v98-","ram-usb-wifi-fw-v99-","ram-usb-wifi-fw-v100-","ram-usb-wifi-fw-v101-","ram-usb-wifi-fw-v102-")): cmdline += " srvros.wifi-band2g=1"
        if version.startswith(("ram-usb-wifi-fw-v83-","ram-usb-wifi-fw-v84-","ram-usb-wifi-fw-v85-","ram-usb-wifi-fw-v86-","ram-usb-wifi-fw-v87-","ram-usb-wifi-fw-v88-","ram-usb-wifi-fw-v89-","ram-usb-wifi-fw-v90-","ram-usb-wifi-fw-v91-","ram-usb-wifi-fw-v92-","ram-usb-wifi-fw-v93-","ram-usb-wifi-fw-v94-","ram-usb-wifi-fw-v95-","ram-usb-wifi-fw-v96-","ram-usb-wifi-fw-v97-","ram-usb-wifi-fw-v98-","ram-usb-wifi-fw-v99-","ram-usb-wifi-fw-v100-","ram-usb-wifi-fw-v101-","ram-usb-wifi-fw-v102-")): cmdline += " srvros.wifi-synth1=1"
        if version.startswith(("ram-usb-wifi-fw-v84-","ram-usb-wifi-fw-v85-","ram-usb-wifi-fw-v86-","ram-usb-wifi-fw-v87-","ram-usb-wifi-fw-v88-","ram-usb-wifi-fw-v89-","ram-usb-wifi-fw-v90-","ram-usb-wifi-fw-v91-","ram-usb-wifi-fw-v92-","ram-usb-wifi-fw-v93-","ram-usb-wifi-fw-v94-","ram-usb-wifi-fw-v95-","ram-usb-wifi-fw-v96-","ram-usb-wifi-fw-v97-","ram-usb-wifi-fw-v98-","ram-usb-wifi-fw-v99-","ram-usb-wifi-fw-v100-","ram-usb-wifi-fw-v101-","ram-usb-wifi-fw-v102-")): cmdline += " srvros.wifi-post=1"
        if version.startswith(("ram-usb-wifi-fw-v85-","ram-usb-wifi-fw-v86-","ram-usb-wifi-fw-v87-","ram-usb-wifi-fw-v88-","ram-usb-wifi-fw-v89-","ram-usb-wifi-fw-v90-","ram-usb-wifi-fw-v91-","ram-usb-wifi-fw-v92-","ram-usb-wifi-fw-v93-","ram-usb-wifi-fw-v94-","ram-usb-wifi-fw-v95-","ram-usb-wifi-fw-v96-","ram-usb-wifi-fw-v97-","ram-usb-wifi-fw-v98-","ram-usb-wifi-fw-v99-","ram-usb-wifi-fw-v100-","ram-usb-wifi-fw-v101-","ram-usb-wifi-fw-v102-")): cmdline += " srvros.wifi-gain=1"
        if version.startswith(("ram-usb-wifi-fw-v86-","ram-usb-wifi-fw-v87-","ram-usb-wifi-fw-v88-","ram-usb-wifi-fw-v89-","ram-usb-wifi-fw-v90-","ram-usb-wifi-fw-v91-","ram-usb-wifi-fw-v92-","ram-usb-wifi-fw-v93-","ram-usb-wifi-fw-v94-","ram-usb-wifi-fw-v95-","ram-usb-wifi-fw-v96-","ram-usb-wifi-fw-v97-","ram-usb-wifi-fw-v98-","ram-usb-wifi-fw-v99-","ram-usb-wifi-fw-v100-","ram-usb-wifi-fw-v101-","ram-usb-wifi-fw-v102-")): cmdline += " srvros.wifi-channel-bbp=1"
        if version.startswith(("ram-usb-wifi-fw-v87-","ram-usb-wifi-fw-v88-","ram-usb-wifi-fw-v89-","ram-usb-wifi-fw-v90-","ram-usb-wifi-fw-v91-","ram-usb-wifi-fw-v92-","ram-usb-wifi-fw-v93-","ram-usb-wifi-fw-v94-","ram-usb-wifi-fw-v95-","ram-usb-wifi-fw-v96-","ram-usb-wifi-fw-v97-","ram-usb-wifi-fw-v98-","ram-usb-wifi-fw-v99-","ram-usb-wifi-fw-v100-","ram-usb-wifi-fw-v101-","ram-usb-wifi-fw-v102-")): cmdline += " srvros.wifi-post-vco=1"
        if version.startswith(("ram-usb-wifi-fw-v88-","ram-usb-wifi-fw-v89-","ram-usb-wifi-fw-v90-","ram-usb-wifi-fw-v91-","ram-usb-wifi-fw-v92-","ram-usb-wifi-fw-v93-","ram-usb-wifi-fw-v94-","ram-usb-wifi-fw-v95-","ram-usb-wifi-fw-v96-","ram-usb-wifi-fw-v97-","ram-usb-wifi-fw-v98-","ram-usb-wifi-fw-v99-","ram-usb-wifi-fw-v100-","ram-usb-wifi-fw-v101-","ram-usb-wifi-fw-v102-")): cmdline += " srvros.wifi-agc-state=1"
        if version.startswith(("ram-usb-wifi-fw-v89-","ram-usb-wifi-fw-v90-","ram-usb-wifi-fw-v91-","ram-usb-wifi-fw-v92-","ram-usb-wifi-fw-v93-","ram-usb-wifi-fw-v94-","ram-usb-wifi-fw-v95-","ram-usb-wifi-fw-v96-","ram-usb-wifi-fw-v97-","ram-usb-wifi-fw-v98-","ram-usb-wifi-fw-v99-","ram-usb-wifi-fw-v100-","ram-usb-wifi-fw-v101-","ram-usb-wifi-fw-v102-")): cmdline += " srvros.wifi-rx-lifecycle=1"
        if version.startswith(("ram-usb-wifi-fw-v90-","ram-usb-wifi-fw-v91-","ram-usb-wifi-fw-v92-","ram-usb-wifi-fw-v93-","ram-usb-wifi-fw-v94-","ram-usb-wifi-fw-v95-","ram-usb-wifi-fw-v96-","ram-usb-wifi-fw-v97-","ram-usb-wifi-fw-v98-","ram-usb-wifi-fw-v99-","ram-usb-wifi-fw-v100-","ram-usb-wifi-fw-v101-","ram-usb-wifi-fw-v102-")): cmdline += " srvros.wifi-mac-cycle=1"
        if version.startswith(("ram-usb-wifi-fw-v91-","ram-usb-wifi-fw-v92-","ram-usb-wifi-fw-v93-","ram-usb-wifi-fw-v94-","ram-usb-wifi-fw-v95-","ram-usb-wifi-fw-v96-","ram-usb-wifi-fw-v97-","ram-usb-wifi-fw-v98-","ram-usb-wifi-fw-v99-","ram-usb-wifi-fw-v100-","ram-usb-wifi-fw-v101-","ram-usb-wifi-fw-v102-")): cmdline += " srvros.wifi-cal-probe=1"
        if version.startswith(("ram-usb-wifi-fw-v92-","ram-usb-wifi-fw-v93-","ram-usb-wifi-fw-v94-","ram-usb-wifi-fw-v95-","ram-usb-wifi-fw-v96-","ram-usb-wifi-fw-v97-","ram-usb-wifi-fw-v98-","ram-usb-wifi-fw-v99-","ram-usb-wifi-fw-v100-","ram-usb-wifi-fw-v101-","ram-usb-wifi-fw-v102-")): cmdline += " srvros.wifi-poweron=1"
        if version.startswith("ram-usb-wifi-fw-v93-"): cmdline += " srvros.wifi-passive=1"
        if version.startswith(("ram-usb-wifi-fw-v94-","ram-usb-wifi-fw-v95-","ram-usb-wifi-fw-v96-","ram-usb-wifi-fw-v97-","ram-usb-wifi-fw-v98-","ram-usb-wifi-fw-v99-","ram-usb-wifi-fw-v100-","ram-usb-wifi-fw-v101-","ram-usb-wifi-fw-v102-")): cmdline += " srvros.wifi-window=1"
        if version.startswith(("ram-usb-wifi-fw-v95-","ram-usb-wifi-fw-v96-","ram-usb-wifi-fw-v97-","ram-usb-wifi-fw-v98-","ram-usb-wifi-fw-v99-","ram-usb-wifi-fw-v100-","ram-usb-wifi-fw-v101-","ram-usb-wifi-fw-v102-")): cmdline += " srvros.wifi-window-long=1"
        if version.startswith(("ram-usb-wifi-fw-v96-","ram-usb-wifi-fw-v97-","ram-usb-wifi-fw-v98-","ram-usb-wifi-fw-v99-","ram-usb-wifi-fw-v100-","ram-usb-wifi-fw-v101-","ram-usb-wifi-fw-v102-")): cmdline += " srvros.wifi-discovery=1"
        if version.startswith("ram-usb-wifi-fw-v97-"): cmdline += " srvros.wifi-channel-preview=1"
        if version.startswith(("ram-usb-wifi-fw-v98-","ram-usb-wifi-fw-v99-","ram-usb-wifi-fw-v100-","ram-usb-wifi-fw-v101-","ram-usb-wifi-fw-v102-")): cmdline += " srvros.wifi-channel-tune=1"
        if version.startswith(("ram-usb-wifi-fw-v99-","ram-usb-wifi-fw-v100-","ram-usb-wifi-fw-v101-","ram-usb-wifi-fw-v102-")): cmdline += " srvros.wifi-channel-receive=1"
        if version.startswith(("ram-usb-wifi-fw-v100-","ram-usb-wifi-fw-v101-","ram-usb-wifi-fw-v102-")): cmdline += " srvros.wifi-scan=1"
        if version.startswith(("ram-usb-wifi-fw-v101-","ram-usb-wifi-fw-v102-")):
            if not probe[2]: raise ValueError("Scan retry requires automatic return")
            cmdline += " srvros.wifi-scan-retry=1"
        if version.startswith("ram-usb-wifi-fw-v102-"): cmdline += " srvros.wifi-scan-batch=1"
        if version.startswith("ram-usb-v1-mwait-c3-"): cmdline += " srvros.idle=mwait-c3-test"
        elif version.startswith("ram-usb-v1-mwait-"): cmdline += " srvros.idle=mwait-wakeup-test"
        if version.startswith(("ram-usb-v1-ap-c3-","ram-usb-v1-ap-package-","ram-usb-v1-ap-platform-")): cmdline += " srvros.idle=mwait-c3-test srvros.ap=c3-test"
        if version.startswith(("ram-usb-v1-ap-package-","ram-usb-v1-ap-platform-")): cmdline += " srvros.ap-package=read-only"
        if version.startswith("ram-usb-v1-ap-platform-"): cmdline += " srvros.ap-platform=read-only"
        if version.startswith(("ram-usb-v1-hfw-","ram-usb-v2-hfw-","ram-usb-v3-hfw-","ram-usb-v4-hfw-","ram-usb-v5-hfw-","ram-usb-v6-hfw-","ram-usb-v7-hfw-","ram-usb-v8-hfw-")):
            cmdline=(f"srvros.storage=ram srvros.workspace-volume={probe[1]} "
                     f"srvros.desktop-release={release} srvros.capture=haswell-firmware")
        if version.startswith(("ram-usb-v4-hfw-","ram-usb-v5-hfw-","ram-usb-v6-hfw-","ram-usb-v7-hfw-","ram-usb-v8-hfw-")): cmdline += " srvros.hsw-cache=alias-nx-preinit"
        if version.startswith(("ram-usb-v5-hfw-","ram-usb-v6-hfw-","ram-usb-v7-hfw-","ram-usb-v8-hfw-")): cmdline += " srvros.ecam=air61-2m-test"
        if version.startswith("ram-usb-v6-hfw-"): cmdline += " srvros.vtd-window=air61-no-read"
        if version.startswith("ram-usb-v7-hfw-"): cmdline += " srvros.vtd-window=air61-two-pass-no-read"
        if version.startswith("ram-usb-v8-hfw-"): cmdline += " srvros.vtd-window=air61-two-pass-read-only"
        if version.startswith("ram-usb-v3-hfw-"): cmdline += " srvros.hsw-cache=alias-nx"
        if version.startswith("ram-usb-v2-hfw-"): cmdline += " srvros.hsw-cache=context-only"
        if version.startswith(("ram-usb-v1-hsw-","ram-usb-v2-hsw-","ram-usb-v3-hsw-","ram-usb-v4-hsw-","ram-usb-v5-hsw-","ram-usb-v6-hsw-","ram-usb-v7-hsw-","ram-usb-v8-hsw-","ram-usb-v9-hsw-","ram-usb-v10-hsw-","ram-usb-v11-hsw-","ram-usb-v12-hsw-","ram-usb-v13-hsw-","ram-usb-v14-hsw-","ram-usb-v15-hsw-","ram-usb-v16-hsw-","ram-usb-v17-hsw-","ram-usb-v18-hsw-","ram-usb-v19-hsw-","ram-usb-v20-hsw-","ram-usb-v21-hsw-")):
            cmdline=(f"srvros.storage=ram srvros.workspace-volume={probe[1]} "
                     f"srvros.desktop-release={release} srvros.capture=haswell-backing")
        if version.startswith(("ram-usb-v2-hsw-","ram-usb-v3-hsw-","ram-usb-v4-hsw-","ram-usb-v5-hsw-","ram-usb-v6-hsw-","ram-usb-v7-hsw-","ram-usb-v8-hsw-","ram-usb-v9-hsw-","ram-usb-v10-hsw-","ram-usb-v11-hsw-","ram-usb-v12-hsw-","ram-usb-v13-hsw-","ram-usb-v14-hsw-","ram-usb-v15-hsw-","ram-usb-v16-hsw-","ram-usb-v17-hsw-","ram-usb-v18-hsw-","ram-usb-v19-hsw-","ram-usb-v20-hsw-","ram-usb-v21-hsw-")): cmdline += " srvros.hsw-cpu-control=read-only"
        if version.startswith(("ram-usb-v3-hsw-","ram-usb-v4-hsw-","ram-usb-v5-hsw-","ram-usb-v6-hsw-","ram-usb-v7-hsw-","ram-usb-v8-hsw-","ram-usb-v9-hsw-","ram-usb-v10-hsw-","ram-usb-v11-hsw-","ram-usb-v12-hsw-","ram-usb-v13-hsw-","ram-usb-v14-hsw-","ram-usb-v15-hsw-","ram-usb-v16-hsw-","ram-usb-v17-hsw-","ram-usb-v18-hsw-","ram-usb-v19-hsw-","ram-usb-v20-hsw-","ram-usb-v21-hsw-")): cmdline += " srvros.hsw-fences=linux-model-32"
        if version.startswith(("ram-usb-v4-hsw-","ram-usb-v5-hsw-","ram-usb-v6-hsw-","ram-usb-v7-hsw-","ram-usb-v8-hsw-","ram-usb-v9-hsw-","ram-usb-v10-hsw-","ram-usb-v11-hsw-","ram-usb-v12-hsw-","ram-usb-v13-hsw-","ram-usb-v14-hsw-","ram-usb-v15-hsw-","ram-usb-v16-hsw-","ram-usb-v17-hsw-","ram-usb-v18-hsw-","ram-usb-v19-hsw-","ram-usb-v20-hsw-","ram-usb-v21-hsw-")): cmdline += " srvros.hsw-slots=observe"
        if version.startswith(("ram-usb-v5-hsw-","ram-usb-v6-hsw-","ram-usb-v7-hsw-","ram-usb-v8-hsw-","ram-usb-v9-hsw-","ram-usb-v10-hsw-","ram-usb-v11-hsw-","ram-usb-v12-hsw-","ram-usb-v13-hsw-","ram-usb-v14-hsw-","ram-usb-v15-hsw-","ram-usb-v16-hsw-","ram-usb-v17-hsw-","ram-usb-v18-hsw-","ram-usb-v19-hsw-","ram-usb-v20-hsw-","ram-usb-v21-hsw-")): cmdline += " srvros.hsw-table=observe"
        if version.startswith(("ram-usb-v6-hsw-","ram-usb-v7-hsw-","ram-usb-v8-hsw-","ram-usb-v9-hsw-","ram-usb-v10-hsw-","ram-usb-v11-hsw-","ram-usb-v12-hsw-","ram-usb-v13-hsw-","ram-usb-v14-hsw-","ram-usb-v15-hsw-","ram-usb-v16-hsw-","ram-usb-v17-hsw-","ram-usb-v18-hsw-","ram-usb-v19-hsw-","ram-usb-v20-hsw-","ram-usb-v21-hsw-")): cmdline += " srvros.hsw-route=observe"
        if version.startswith(("ram-usb-v7-hsw-","ram-usb-v8-hsw-","ram-usb-v9-hsw-","ram-usb-v10-hsw-","ram-usb-v11-hsw-","ram-usb-v12-hsw-","ram-usb-v13-hsw-","ram-usb-v14-hsw-","ram-usb-v15-hsw-","ram-usb-v16-hsw-","ram-usb-v17-hsw-","ram-usb-v18-hsw-","ram-usb-v19-hsw-","ram-usb-v20-hsw-","ram-usb-v21-hsw-")): cmdline += " srvros.hsw-physical=observe"
        if version.startswith(("ram-usb-v8-hsw-","ram-usb-v9-hsw-","ram-usb-v10-hsw-","ram-usb-v11-hsw-","ram-usb-v12-hsw-","ram-usb-v13-hsw-","ram-usb-v14-hsw-","ram-usb-v15-hsw-","ram-usb-v16-hsw-","ram-usb-v17-hsw-","ram-usb-v18-hsw-","ram-usb-v19-hsw-","ram-usb-v20-hsw-","ram-usb-v21-hsw-")): cmdline += " srvros.hsw-ram=observe"
        if version.startswith(("ram-usb-v9-hsw-","ram-usb-v10-hsw-","ram-usb-v11-hsw-","ram-usb-v12-hsw-","ram-usb-v13-hsw-","ram-usb-v14-hsw-","ram-usb-v15-hsw-","ram-usb-v16-hsw-","ram-usb-v17-hsw-","ram-usb-v18-hsw-","ram-usb-v19-hsw-","ram-usb-v20-hsw-","ram-usb-v21-hsw-")): cmdline += " srvros.hsw-copy=cpu-only"
        if version.startswith(("ram-usb-v10-hsw-","ram-usb-v11-hsw-","ram-usb-v12-hsw-","ram-usb-v13-hsw-","ram-usb-v14-hsw-","ram-usb-v15-hsw-","ram-usb-v16-hsw-","ram-usb-v17-hsw-","ram-usb-v18-hsw-","ram-usb-v19-hsw-","ram-usb-v20-hsw-","ram-usb-v21-hsw-")): cmdline += " srvros.hsw-flush=cpu-only"
        if version.startswith(("ram-usb-v11-hsw-","ram-usb-v12-hsw-","ram-usb-v13-hsw-","ram-usb-v14-hsw-","ram-usb-v15-hsw-","ram-usb-v16-hsw-","ram-usb-v17-hsw-","ram-usb-v18-hsw-","ram-usb-v19-hsw-","ram-usb-v20-hsw-","ram-usb-v21-hsw-")): cmdline += " srvros.hsw-gt=observe"
        if version.startswith(("ram-usb-v12-hsw-","ram-usb-v13-hsw-","ram-usb-v14-hsw-","ram-usb-v15-hsw-","ram-usb-v16-hsw-","ram-usb-v17-hsw-","ram-usb-v18-hsw-","ram-usb-v19-hsw-","ram-usb-v20-hsw-","ram-usb-v21-hsw-")): cmdline += " srvros.hsw-opregion=observe"
        if version.startswith(("ram-usb-v13-hsw-","ram-usb-v14-hsw-","ram-usb-v15-hsw-","ram-usb-v16-hsw-","ram-usb-v17-hsw-","ram-usb-v18-hsw-","ram-usb-v19-hsw-","ram-usb-v20-hsw-","ram-usb-v21-hsw-")): cmdline += " srvros.hsw-wake=kernel-bit-once"
        if version.startswith(("ram-usb-v14-hsw-","ram-usb-v15-hsw-","ram-usb-v16-hsw-","ram-usb-v17-hsw-","ram-usb-v18-hsw-","ram-usb-v19-hsw-","ram-usb-v20-hsw-","ram-usb-v21-hsw-")): cmdline += " srvros.hsw-bcs=disable-idle-once"
        if version.startswith(("ram-usb-v15-hsw-","ram-usb-v16-hsw-","ram-usb-v17-hsw-","ram-usb-v18-hsw-","ram-usb-v19-hsw-","ram-usb-v20-hsw-","ram-usb-v21-hsw-")): cmdline += " srvros.hsw-bind=rehearse-one"
        if version.startswith("ram-usb-v16-hsw-"): cmdline += " srvros.hsw-flip=pattern-and-return"
        if version.startswith("ram-usb-v17-hsw-"): cmdline = cmdline.replace("hsw-bind=rehearse-one","hsw-bind=two-private") + " srvros.hsw-flip=motion-and-return"
        if version.startswith("ram-usb-v18-hsw-"): cmdline = cmdline.replace("hsw-bind=rehearse-one","hsw-bind=two-private") + " srvros.hsw-flip=desktop-and-return"
        if version.startswith(("ram-usb-v19-hsw-","ram-usb-v20-hsw-","ram-usb-v21-hsw-")): cmdline = cmdline.replace("hsw-bind=rehearse-one","hsw-bind=two-private") + " srvros.hsw-flip=desktop-and-return srvros.hsw-client=drag srvros.trackpad=gestures"
        if version.startswith(("ram-usb-v20-hsw-","ram-usb-v21-hsw-")): cmdline += " srvros.hsw-services=system"
        if version.startswith("ram-usb-v21-hsw-"): cmdline += " srvros.hsw-session=home"
        if version.startswith(("ram-usb-v1-ap-owner-", "ram-usb-v1-ap-timer-")):
            cmdline=(f"srvros.storage=ram srvros.workspace-volume={probe[1]} "
                     f"srvros.desktop-release={release} srvros.capture=ap-ownership")
            if version.startswith("ram-usb-v1-ap-owner-air72-"):
                if version != AIR72_PEER:
                    raise ValueError("Unexpected Air7,2 secondary core profile")
                cmdline += " srvros.ap-peer=air72-c3-v1"
            if version.startswith("ram-usb-v1-ap-timer-"):
                if version != "ram-usb-v1-ap-timer-laptop-probe-6ada85bb-auto-return":
                    raise ValueError("Unexpected Air7,1 timer recipe")
                cmdline += " srvros.ap-timer=poll-v1"
        if version.startswith("ram-usb-v1-air71-power-"): cmdline += " srvros.battery-preflight=air71"
        if version.startswith("ram-usb-v60-"): cmdline += " srvros.battery-preflight=air61"
        if version.startswith("ram-usb-v1-storage-wait-"): cmdline += " srvros.capture=storage-wait"
        if version.startswith("ram-usb-v1-posix-"):
            cmdline = (f"srvros.storage=ram srvros.workspace-volume={probe[1]} "
                       f"srvros.desktop-release={release} srvros.capture=posix srvros.trackpad=gestures")
        if version.startswith("ram-usb-v1-audio-listen-"):
            cmdline=(f"srvros.storage=ram srvros.workspace-volume={probe[1]} "
                     f"srvros.desktop-release={release} srvros.capture=audio-listen-30 srvros.audio=hda")
        if version.startswith(("ram-usb-v1-storage-only-","ram-usb-v2-storage-only-","ram-usb-v3-storage-only-")):
            cmdline=(f"srvros.storage=ram srvros.workspace-volume={probe[1]} "
                     f"srvros.desktop-release={release} srvros.capture=storage-only srvros.audio=hda")
        if version.startswith(("ram-usb-v2-storage-only-","ram-usb-v3-storage-only-")): cmdline += " srvros.storage-roles=on"
        if version.startswith("ram-usb-v3-storage-only-"): cmdline += " srvros.storage-metadata=on"
        if probe[2]: cmdline += " srvros.capture-failure=reboot"
        if version.startswith(("ram-usb-v27-","ram-usb-v28-")): cmdline += " srvros.capture=keyboard"
    elif desktop:
        cmdline = (f"srvros.storage=ram srvros.workspace-volume={desktop[1]} "
                   "srvros.trackpad=gestures srvros.desktop=trial")
        if version.startswith(("ram-usb-v1-retina-", "ram-usb-v1-sound-")):
            cmdline = cmdline.replace("srvros.desktop=trial", "srvros.desktop=retina-trial")
            cmdline += f" srvros.desktop-release={release}"
            if version.startswith("ram-usb-v1-retina-pro112-interactive-home-unified-"):
                cmdline += " srvros.vtd-window=pro112-read-only srvros.pro112-interactive=full"
            elif version.startswith("ram-usb-v1-retina-pro112-interactive-home-"):
                cmdline += " srvros.vtd-window=pro112-read-only srvros.pro112-interactive=home"
            elif version.startswith("ram-usb-v1-retina-pro112-interactive-"):
                cmdline += " srvros.vtd-window=pro112-read-only srvros.pro112-interactive=once"
            elif version.startswith("ram-usb-v1-retina-pro112-apps-"):
                cmdline += " srvros.vtd-window=pro112-read-only srvros.pro112-apps=once"
            if version.startswith("ram-usb-v1-retina-pro112-forced-"):
                cmdline += " srvros.vtd-window=pro112-read-only srvros.pro112-forced=once"
            if version.startswith("ram-usb-v1-retina-pro112-live-"):
                cmdline += " srvros.vtd-window=pro112-read-only srvros.pro112-live=once"
            if version.startswith("ram-usb-v1-retina-pro112-present-"):
                cmdline += " srvros.vtd-window=pro112-read-only srvros.pro112-present=once"
            if version.startswith("ram-usb-v1-retina-pro112-broker-"):
                cmdline += " srvros.pro112-broker=ram"
            if version.startswith("ram-usb-v1-retina-pro112-composite-"):
                cmdline += " srvros.vtd-window=pro112-read-only srvros.pro112-composite=once"
            if version.startswith("ram-usb-v1-retina-pro112-immediate-"):
                cmdline += " srvros.vtd-window=pro112-read-only srvros.pro112-immediate=once"
            if version.startswith("ram-usb-v1-retina-pro112-startup-"):
                cmdline += " srvros.vtd-window=pro112-read-only srvros.pro112-startup=once"
            if version.startswith("ram-usb-v1-retina-pro112-motion-"):
                cmdline += " srvros.vtd-window=pro112-read-only srvros.pro112-motion=once"
            if version.startswith("ram-usb-v1-retina-pro112-dual-"):
                cmdline += " srvros.vtd-window=pro112-read-only srvros.pro112-dual=once"
            if version.startswith("ram-usb-v1-retina-pro112-pair-"):
                cmdline += " srvros.vtd-window=pro112-read-only srvros.pro112-pair=once"
            if version.startswith("ram-usb-v1-retina-pro112-flip-"):
                cmdline += " srvros.vtd-window=pro112-read-only srvros.pro112-flip=once"
            if version.startswith("ram-usb-v1-retina-pro112-rehearse-"):
                cmdline += " srvros.vtd-window=pro112-read-only srvros.pro112-rehearse=once"
            if version.startswith("ram-usb-v1-retina-pro112-park-"):
                cmdline += " srvros.vtd-window=pro112-no-read srvros.pro112-park=once"
            if version.startswith("ram-usb-v1-retina-pro112-wake-"):
                cmdline += " srvros.vtd-window=pro112-no-read srvros.pro112-wake=once"
            if version.startswith("ram-usb-v1-retina-pro112-series-"):
                cmdline += " srvros.vtd-window=pro112-no-read"
            if version.startswith("ram-usb-v1-retina-pro112-sample-"):
                cmdline += " srvros.vtd-window=pro112-read-only"
            if version.startswith("ram-usb-v1-retina-shot-"):
                cmdline += " srvros.retina-screenshot=1"
            if version.startswith("ram-usb-v1-sound-"):
                cmdline += " srvros.sound-trial=1 srvros.desktop-scale=2 srvros.laptop-services=brightness srvros.audio=hda"
        if version.startswith(("ram-usb-v18-","ram-usb-v20-","ram-usb-v21-","ram-usb-v22-")):
            cmdline += f" srvros.desktop-release={release} srvros.laptop-services=" + ("brightness" if version.startswith(("ram-usb-v20-","ram-usb-v21-","ram-usb-v22-")) else "probe")
        if version.startswith("ram-usb-v21-"): cmdline += " srvros.audio=hda srvros.aml=probe srvros.usb-network=ecm srvros.sensors=cpu srvros.smc=read-only"
        # The optional synchronous AML probe stalled on the physical MacBook
        # before workspace logging/desktop startup. Keep diagnostics opt-in;
        # preserve v21's exact recipe so installed images remain verifiable.
        if version.startswith("ram-usb-v22-"): cmdline += " srvros.audio=hda srvros.usb-network=ecm srvros.sensors=cpu srvros.smc=read-only"
        if version.startswith(("ram-usb-v29-","ram-usb-v30-","ram-usb-v31-","ram-usb-v36-","ram-usb-v37-")):
            cmdline += f" srvros.desktop-release={release} srvros.desktop-scale=2 srvros.laptop-services=" + ("brightness" if version.startswith(("ram-usb-v30-","ram-usb-v31-","ram-usb-v36-","ram-usb-v37-")) else "probe")
        if version.startswith(("ram-usb-v31-","ram-usb-v36-","ram-usb-v37-")): cmdline += " srvros.audio=hda"
        if version.startswith(("ram-usb-v36-","ram-usb-v37-")): cmdline += " srvros.sensors=cpu srvros.smc=read-only"
        if version.startswith("ram-usb-v37-"): cmdline += " srvros.usb-network=ecm"
        if version.startswith(("ram-usb-v1-telemetry-","ram-usb-v1-pro121-power-","ram-usb-v1-pro121-brightness-","ram-usb-v1-pro121-audio-", "ram-usb-v1-pro121-wifi-inventory-", "ram-usb-v1-pro121-wifi-isolation-", "ram-usb-v1-pro121-wifi-requesters-", "ram-usb-v1-pro121-keys-", "ram-usb-v1-pro121-illumination-", "ram-usb-v1-pro121-wifi-engines-", "ram-usb-v1-pro121-display-", "ram-usb-v1-pro121-ggtt-", "ram-usb-v1-pro121-fences-", "ram-usb-v1-pro121-wake-", "ram-usb-v1-pro121-private-", "ram-usb-v1-pro121-wifi-layout-", "ram-usb-v1-pro121-wifi-halted-", "ram-usb-v1-pro121-wifi-start-", "ram-usb-v1-pro121-wifi-copy-", "ram-usb-v1-pro121-wifi-rings-", "ram-usb-v1-pro121-wifi-control-")):
            cmdline += f" srvros.desktop-release={release} srvros.sensors=cpu srvros.smc=read-only"
        if version.startswith(("ram-usb-v1-pro121-power-","ram-usb-v1-pro121-brightness-","ram-usb-v1-pro121-audio-", "ram-usb-v1-pro121-wifi-inventory-", "ram-usb-v1-pro121-wifi-isolation-", "ram-usb-v1-pro121-wifi-requesters-", "ram-usb-v1-pro121-keys-", "ram-usb-v1-pro121-illumination-", "ram-usb-v1-pro121-wifi-engines-", "ram-usb-v1-pro121-display-", "ram-usb-v1-pro121-ggtt-", "ram-usb-v1-pro121-fences-", "ram-usb-v1-pro121-wake-", "ram-usb-v1-pro121-private-", "ram-usb-v1-pro121-wifi-layout-", "ram-usb-v1-pro121-wifi-halted-", "ram-usb-v1-pro121-wifi-start-", "ram-usb-v1-pro121-wifi-copy-", "ram-usb-v1-pro121-wifi-rings-", "ram-usb-v1-pro121-wifi-control-")):
            cmdline += " srvros.pro121-power=read-only"
        if version.startswith(("ram-usb-v1-pro121-brightness-","ram-usb-v1-pro121-audio-", "ram-usb-v1-pro121-wifi-inventory-", "ram-usb-v1-pro121-wifi-isolation-", "ram-usb-v1-pro121-wifi-requesters-", "ram-usb-v1-pro121-keys-", "ram-usb-v1-pro121-illumination-", "ram-usb-v1-pro121-wifi-engines-", "ram-usb-v1-pro121-display-", "ram-usb-v1-pro121-ggtt-", "ram-usb-v1-pro121-fences-", "ram-usb-v1-pro121-wake-", "ram-usb-v1-pro121-private-", "ram-usb-v1-pro121-wifi-layout-", "ram-usb-v1-pro121-wifi-halted-", "ram-usb-v1-pro121-wifi-start-", "ram-usb-v1-pro121-wifi-copy-", "ram-usb-v1-pro121-wifi-rings-", "ram-usb-v1-pro121-wifi-control-")):
            cmdline += " srvros.pro121-brightness=trial"
        if version.startswith(("ram-usb-v1-pro121-audio-", "ram-usb-v1-pro121-wifi-inventory-", "ram-usb-v1-pro121-wifi-isolation-", "ram-usb-v1-pro121-wifi-requesters-", "ram-usb-v1-pro121-keys-", "ram-usb-v1-pro121-illumination-", "ram-usb-v1-pro121-wifi-engines-", "ram-usb-v1-pro121-display-", "ram-usb-v1-pro121-ggtt-", "ram-usb-v1-pro121-fences-", "ram-usb-v1-pro121-wake-", "ram-usb-v1-pro121-private-", "ram-usb-v1-pro121-wifi-layout-", "ram-usb-v1-pro121-wifi-halted-", "ram-usb-v1-pro121-wifi-start-", "ram-usb-v1-pro121-wifi-copy-", "ram-usb-v1-pro121-wifi-rings-", "ram-usb-v1-pro121-wifi-control-")):
            cmdline += " srvros.audio=pro121"
        if version.startswith(("ram-usb-v1-pro121-wifi-inventory-", "ram-usb-v1-pro121-wifi-isolation-", "ram-usb-v1-pro121-wifi-requesters-", "ram-usb-v1-pro121-keys-", "ram-usb-v1-pro121-illumination-", "ram-usb-v1-pro121-wifi-engines-", "ram-usb-v1-pro121-display-", "ram-usb-v1-pro121-ggtt-", "ram-usb-v1-pro121-fences-", "ram-usb-v1-pro121-wake-", "ram-usb-v1-pro121-private-", "ram-usb-v1-pro121-wifi-layout-", "ram-usb-v1-pro121-wifi-halted-", "ram-usb-v1-pro121-wifi-start-", "ram-usb-v1-pro121-wifi-copy-", "ram-usb-v1-pro121-wifi-rings-", "ram-usb-v1-pro121-wifi-control-")):
            cmdline += " srvros.bcm43602=inventory"
        if version.startswith("ram-usb-v1-pro121-wifi-isolation-"):
            cmdline += " srvros.bcm43602-dma=observe"
        if version.startswith("ram-usb-v1-pro121-wifi-requesters-"):
            cmdline += " srvros.bcm43602-dma=requesters"
        if version.startswith(("ram-usb-v1-pro121-keys-", "ram-usb-v1-pro121-illumination-", "ram-usb-v1-pro121-wifi-engines-", "ram-usb-v1-pro121-display-", "ram-usb-v1-pro121-ggtt-", "ram-usb-v1-pro121-fences-", "ram-usb-v1-pro121-wake-", "ram-usb-v1-pro121-private-")):
            cmdline += " srvros.bcm43602-dma=engines"
        if version.startswith(("ram-usb-v1-pro121-display-", "ram-usb-v1-pro121-ggtt-", "ram-usb-v1-pro121-fences-", "ram-usb-v1-pro121-wake-", "ram-usb-v1-pro121-private-",)):
            cmdline += " srvros.pro121-display=observe"
        if version.startswith(("ram-usb-v1-pro121-ggtt-", "ram-usb-v1-pro121-fences-", "ram-usb-v1-pro121-wake-", "ram-usb-v1-pro121-private-",)):
            cmdline += " srvros.pro121-ggtt=read-only"
        if version.startswith(("ram-usb-v1-pro121-fences-", "ram-usb-v1-pro121-wake-", "ram-usb-v1-pro121-private-",)):
            cmdline += " srvros.pro121-fences=read-only"
        if version.startswith("ram-usb-v1-pro121-keys-"):
            cmdline = cmdline.replace("srvros.smc=read-only", "srvros.smc=pro121-keys")
        if version.startswith(("ram-usb-v1-pro121-illumination-", "ram-usb-v1-pro121-keys-")):
            cmdline += " srvros.pro121-illumination=read-only srvros.power=read-only"
        if version.startswith(("ram-usb-v1-pro121-wake-", "ram-usb-v1-pro121-private-")):
            cmdline += " srvros.pro121-private=ram"
        if version.startswith("ram-usb-v1-pro121-wake-"):
            cmdline += " srvros.pro121-wake=cooperative-efi"
        if version.startswith("ram-usb-v1-pro121-wifi-layout-"):
            cmdline += " srvros.bcm43602-layout=trial"
        if version.startswith("ram-usb-v1-pro121-wifi-halted-"):
            cmdline += " srvros.bcm43602-layout=halted"
        if version.startswith("ram-usb-v1-pro121-wifi-start-"):
            cmdline += " srvros.bcm43602-fw=start"
        if version.startswith("ram-usb-v1-pro121-wifi-copy-"):
            cmdline += " srvros.bcm43602-fw=copy"
        if version.startswith("ram-usb-v1-pro121-wifi-rings-"):
            cmdline += " srvros.bcm43602-fw=rings"
        if version.startswith("ram-usb-v1-pro121-wifi-control-"):
            cmdline += " srvros.bcm43602-fw=control"
        if version.startswith("ram-usb-v53-"):
            cmdline += f" srvros.desktop-release={release}"
        if version.startswith(("ram-usb-v56-","ram-usb-v57-","ram-usb-v59-")):
            cmdline += f" srvros.desktop-release={release} srvros.laptop-services=brightness"
        if version.startswith(("ram-usb-v57-","ram-usb-v59-")): cmdline += " srvros.audio=hda"
        if version.startswith("ram-usb-v59-"): cmdline += " srvros.sensors=cpu srvros.smc=read-only"
        if version.startswith(("ram-usb-v54-","ram-usb-v55-","ram-usb-v70-","ram-usb-v71-","ram-usb-v72-","ram-usb-v73-","ram-usb-v74-","ram-usb-v75-","ram-usb-v76-","ram-usb-v77-","ram-usb-v78-","ram-usb-v79-","ram-usb-v80-","ram-usb-v81-","ram-usb-v82-")):
            cmdline = cmdline.replace("srvros.desktop=trial", "srvros.desktop=session")
            cmdline += f" srvros.desktop-release={release} srvros.battery=on"
        if version.startswith(("ram-usb-v55-","ram-usb-v73-","ram-usb-v75-","ram-usb-v76-")):
            cmdline += " srvros.laptop-services=brightness srvros.audio=hda srvros.sensors=cpu srvros.smc=read-only srvros.usb-network=ecm"
        if version.startswith(("ram-usb-v71-","ram-usb-v72-","ram-usb-v74-","ram-usb-v77-","ram-usb-v78-","ram-usb-v79-","ram-usb-v80-","ram-usb-v81-","ram-usb-v82-")):
            cmdline += " srvros.laptop-services=brightness srvros.audio=hda srvros.sensors=cpu srvros.smc=read-only"
        if version.startswith(("ram-usb-v78-","ram-usb-v82-")): cmdline += " srvros.desktop-power=on srvros.power=read-only"
        if version.startswith(("ram-usb-v72-","ram-usb-v79-")): cmdline += " srvros.desktop-reopen-test=on"
        if version.startswith("ram-usb-v76-"): cmdline += " srvros.desktop-guide=window-navigation"
        if version.startswith("ram-usb-v75-"): cmdline += " srvros.desktop-guide=application-lifecycle"
        if version.startswith(("ram-usb-v74-","ram-usb-v80-")): cmdline += " srvros.desktop-audio-io=on"
        if version.startswith(("ram-usb-v77-","ram-usb-v81-")): cmdline += " srvros.desktop-audio-io=attended"
        if version.startswith("ram-usb-v73-"): cmdline += " srvros.desktop-capacity-test=on"
        if version.startswith("ram-usb-v58-"):
            cmdline += f" srvros.desktop-release={release} srvros.desktop-check=devices"
            cmdline += " srvros.laptop-services=brightness srvros.audio=hda srvros.usb-network=ecm srvros.sensors=cpu srvros.smc=read-only"
    elif trackpad:
        volume, run = trackpad.groups()
        mode="gestures" if version.startswith(("ram-usb-v50-","ram-usb-v12-","ram-usb-v13-","ram-usb-v14-","ram-usb-v15-","ram-usb-v16-")) else "pointer" if version.startswith("ram-usb-v11-") else "capture"
        # The regular desktop must discover input via the board defaults.
        selector=f"srvros.trackpad-apps={run}" if version.startswith(("ram-usb-v150-","ram-usb-v151-","ram-usb-v152-","ram-usb-v153-","ram-usb-v154-","ram-usb-v155-","ram-usb-v156-")) else f"srvros.trackpad={mode}"
        cmdline = (f"srvros.storage=ram srvros.workspace-volume={volume} {selector} "
                   f"srvros.trackpad-run={run} srvros.trackpad-release={release}")
        if version.startswith(("ram-usb-v13-","ram-usb-v14-","ram-usb-v15-","ram-usb-v16-")): cmdline += f" srvros.desktop-io={run}"
        if version.startswith(("ram-usb-v50-","ram-usb-v150-","ram-usb-v151-","ram-usb-v152-","ram-usb-v153-","ram-usb-v154-","ram-usb-v155-","ram-usb-v156-")): cmdline += f" srvros.trackpad-policy={run}"
        if version.startswith(("ram-usb-v151-","ram-usb-v152-","ram-usb-v153-","ram-usb-v154-","ram-usb-v155-","ram-usb-v156-")): cmdline += f" srvros.trackpad-light={run}"
        if version.startswith(("ram-usb-v152-","ram-usb-v153-","ram-usb-v154-","ram-usb-v155-","ram-usb-v156-")): cmdline += f" srvros.trackpad-power={run}"
        if version.startswith(("ram-usb-v153-","ram-usb-v154-","ram-usb-v155-","ram-usb-v156-")): cmdline += f" srvros.trackpad-sensors={run}"
        if version.startswith(("ram-usb-v154-","ram-usb-v155-","ram-usb-v156-")): cmdline += f" srvros.trackpad-keys={run}"
        if version.startswith(("ram-usb-v155-","ram-usb-v156-")): cmdline += f" srvros.trackpad-range={run}"
        if version.startswith("ram-usb-v156-"): cmdline += f" srvros.trackpad-audio={run}"
    elif autotest:
        volume, run = autotest.groups()
        cmdline = (f"srvros.storage=ram srvros.autotest-volume={volume} "
                   f"srvros.autotest-run={run} srvros.autotest-release={release}")
        if version.startswith('ram-usb-v9-'):
            cmdline += ' srvros.autotest-repeat=5'
    elif workspace:
        cmdline = f"srvros.storage=ram srvros.workspace-volume={workspace[1]}"
    elif version == CONFIG_VERSION:
        cmdline = "srvros.storage=ram"
    elif sdxc := EHCI_SDXC_RE.fullmatch(version):
        mode = "sdxc-desktop" if sdxc[2] in EHCI_SDXC_DESKTOP_CHECKLISTS else "sdxc" + (sdxc[2] or "-probe")
        cmdline = f"srvros.storage=ram srvros.ehci={mode} srvros.ehci-release={release} srvros.ehci-log-volume={sdxc[1]}"
    elif version == PRO81_WIFI_DESKTOP_VERSION:
        cmdline = "srvros.storage=ram srvros.ehci=trackpad"
    elif display := EHCI_DISPLAY_RE.fullmatch(version):
        cmdline = f"srvros.storage=ram srvros.ehci=display{display[2] or '-probe'} srvros.ehci-release={release} srvros.ehci-log-volume={display[1]}"
    elif lid := EHCI_LID_RE.fullmatch(version):
        mode = {"-regular-wifi-settings": "trackpad srvros.pro81-wifi-resume-check=1",
                "-regular-wifi": "s3-regular-wifi", "-regular-wired": "s3-regular-wired", "-regular": "s3-regular", "-desktop": "s3-desktop", "-sleep": "s3-lid-sleep",
                "-s3": "s3-preflight", None: "lid-probe"}[lid[2]]
        cmdline = f"srvros.storage=ram srvros.ehci={mode} srvros.ehci-release={release} srvros.ehci-log-volume={lid[1]}"
    elif ethernet := EHCI_ETHERNET_RE.fullmatch(version):
        mode = "ethernet-dhcp" if ethernet[1] == "2" else "ethernet-probe"
        cmdline = f"srvros.storage=ram srvros.ehci={mode} srvros.ehci-release={release} srvros.ehci-log-volume={ethernet[2]}"
    elif wifi4331 := EHCI_BCM4331_RE.fullmatch(version):
        mode = ("wifi4331-reconnect" if version.startswith(EHCI_BCM4331_RECONNECT) else
                "wifi4331-dhcp" if version.startswith(EHCI_BCM4331_DHCP) else
                "wifi4331-station" if version.startswith(EHCI_BCM4331_STATION) else
                "wifi4331-channel10" if version.startswith(EHCI_BCM4331_CHANNEL10) else
                "wifi4331-firmware" if version.startswith(EHCI_BCM4331_FIRMWARE) else "wifi4331-probe")
        cmdline = f"srvros.storage=ram srvros.ehci={mode} srvros.ehci-release={release} srvros.ehci-log-volume={wifi4331[1]}"
    elif logfile := EHCI_TRACKPAD_LOG_RE.fullmatch(version):
        cmdline = f"srvros.storage=ram srvros.ehci=trackpad-trial srvros.ehci-release={release} srvros.ehci-log-volume={logfile[1]}"
    elif logfile := EHCI_DESKTOP_RE.fullmatch(version):
        if wired_start := ehci_desktop_wired_start(version):
            mode = f"desktop-ethernet-{wired_start}"
        elif version.startswith(EHCI_DESKTOP_CURSOR_VERSION):
            mode = "desktop-cursor"
        elif version.startswith(EHCI_DESKTOP_GESTURE_VERSION):
            mode = "topcase-gestures"
        elif version.startswith(EHCI_DESKTOP_WIFI_STARTUP_VERSION):
            mode = "desktop-wifi-startup"
        elif version.startswith(EHCI_DESKTOP_WIFI_RANGE_VERSION):
            mode = "desktop-wifi-range"
        elif version.startswith(EHCI_DESKTOP_WIFI_GAP_VERSION):
            mode = "desktop-wifi-gap"
        elif version.startswith(EHCI_DESKTOP_WIFI_LOSS_VERSION):
            mode = "desktop-wifi-loss"
        elif version.startswith(EHCI_DESKTOP_WIFI_VERSION):
            mode = "desktop-wifi"
        elif version.startswith(EHCI_DESKTOP_ETHERNET_VERSION):
            mode = "desktop-ethernet"
        elif version.startswith(EHCI_DESKTOP_BATTERY_VERSION):
            mode = "desktop-battery"
        elif version.startswith(EHCI_DESKTOP_TELEMETRY_VERSION):
            mode = "desktop-telemetry"
        elif version.startswith((EHCI_DESKTOP_AUDIO_VERSION, EHCI_DESKTOP_AUDIO_V7_VERSION)):
            mode = "desktop-audio"
        elif version.startswith(EHCI_DESKTOP_BRIGHTNESS_VERSION):
            mode = "desktop-brightness"
        elif version.startswith((EHCI_DESKTOP_FILE_VERSION, EHCI_DESKTOP_FILE_V4_VERSION)):
            mode = "desktop-file"
        else:
            mode = "topcase-desktop" if version.startswith(EHCI_DESKTOP_VERSION) else "trackpad-desktop"
        cmdline = f"srvros.storage=ram srvros.ehci={mode} srvros.ehci-release={release} srvros.ehci-log-volume={logfile[1]}"
    elif version in EHCI_TRIAL_VERSIONS:
        mode = EHCI_TRIAL_MODES[version]
        cmdline = f"srvros.storage=ram srvros.ehci={mode} srvros.ehci-release={release}"
    elif version == DIAGNOSTIC_VERSION:
        cmdline = "srvros.log=debug srvros.storage=ram srvros.inputdiag=1 srvros.inputprobe=1"
    else:
        cmdline = "srvros.log=debug srvros.storage=ram"
        if version == "ram-usb-v3-inputdiag":
            cmdline += " srvros.inputdiag=1"
    if held_interval:cmdline += " srvros.intel-interval=read-only"
    if rehold:cmdline += " srvros.intel-rehold=request-cancel"
    if joint:cmdline += " srvros.intel-joint=hda-claim"
    if gpu_hold or entry_requester:cmdline += " srvros.intel-gpu-requester=hold"
    if entry_admit:cmdline += " srvros.intel-admission=disabled-bcs-v1"
    if ring_entry:cmdline += " srvros.intel-ring=entry-v1"
    if ring_reset:cmdline += " srvros.intel-ring=reset-v1"
    if ring_transition:cmdline += " srvros.intel-ring=handoff-v1"
    resolution="    resolution: 2880x1800\n" if desktop and version.startswith(("ram-usb-v1-retina-","ram-usb-v1-sound-","ram-usb-v29-","ram-usb-v30-","ram-usb-v31-","ram-usb-v36-","ram-usb-v37-")) else ""
    if (EHCI_DESKTOP_RE.fullmatch(version) or EHCI_ETHERNET_RE.fullmatch(version) or
            EHCI_BCM4331_RE.fullmatch(version) or EHCI_LID_RE.fullmatch(version) or EHCI_DISPLAY_RE.fullmatch(version) or EHCI_SDXC_RE.fullmatch(version)):
        resolution = "    resolution: 1280x800\n"
    return f"""timeout: 0
serial: yes

/SrvrOS hardware test {release}
{resolution}    protocol: limine
    path: boot():/EFI/srvros/{release}/srvros.elf
    cmdline: {cmdline}
    module_path: boot():/EFI/srvros/{release}/initramfs.tar
    module_string: initramfs
"""


def verify_files(directory, expected_release=None):
    """Verify the complete payload and its manifest file hashes."""
    loader = directory / "loader"
    if directory.is_symlink() or loader.is_symlink() or not loader.is_dir():
        raise ValueError("Boot payload must have a real loader directory")
    # The installer sizes and retires complete releases. An unlisted entry
    # must never be copied to, or pruned from, the EFI partition.
    manifest_path = directory / "manifest.json"
    if manifest_path.is_symlink() or not manifest_path.is_file():
        raise ValueError("Boot manifest must be a regular file")
    manifest = json.loads(manifest_path.read_text())
    files = FILES
    if manifest.get("config_version", "").startswith(AIR_HOME_PREFIXES):
        if (AIR_HANDOFF not in manifest["sha256"] or manifest.get("efi_trace_version") != 1
                or manifest.get("efi_config_handoff") != 1 or "native_scanout_version" in manifest
                or "desktop_present_version" in manifest):
            raise ValueError("Incomplete Air Home handoff")
    if manifest.get("config_version", "").startswith((AIR_OBSERVER, AIR_RING_CHECK, AIR_ENTRY_CHECK, AIR_WAKE_CHECK)):
        if (AIR_HANDOFF not in manifest["sha256"] or manifest.get("efi_trace_version") != 1
                or manifest.get("efi_config_handoff") != 1 or "native_scanout_version" in manifest
                or not manifest["config_version"].endswith("-auto-return")):
            raise ValueError("Incomplete handoff observation profile")
        version = manifest["config_version"]
        census = next((n for n, prefix in enumerate((AIR_WAKE_CHECK, AIR_ENTRY_CHECK, AIR_RING_CHECK), 1)
                       if version.startswith(prefix)), None)
        if version.startswith(AIR_VCS1_WPULSE):
            census = 24
        elif version.startswith(AIR_VCS1_HRESET):
            census = 23
        elif version.startswith(AIR_VCS1_HWAKE):
            census = 22
        elif version.startswith(AIR_VCS1_WIDGET):
            census = 21
        elif version.startswith(AIR_VCS1_VENDOR):
            census = 20
        elif version.startswith(AIR_VCS1_TRANSFER):
            census = 19
        elif version.startswith(AIR_VCS1_D3IDLE):
            census = 18
        elif version.startswith(AIR_VCS1_D3HOT):
            census = 17
        elif version.startswith(AIR_VCS1_PREACK):
            census = 16
        elif version.startswith(AIR_VCS1_CRST):
            census = 15
        elif version.startswith(AIR_VCS1_RESTART):
            census = 14
        elif version.startswith(AIR_VCS1_ROUTES):
            census = 13
        elif version.startswith(AIR_VCS1_CODEC):
            census = 12
        elif version.startswith(AIR_VCS1_BCS):
            census = 11
        elif version.startswith(AIR_VCS1_PCH):
            census = 10
        elif version.startswith(AIR_VCS1_C7S):
            census = 9
        elif version.startswith(AIR_VCS1_DEPTH):
            census = 8
        elif version.startswith(AIR_VCS1_RTC):
            census = 7
        elif version.startswith(AIR_RC6_IDLE):
            census = 6
        elif version.startswith(AIR_VCS1):
            census = 5 if version.startswith(AIR_VCS1_C3) else 4
        if manifest.get("wake_census_version") != census:
            raise ValueError("Mismatched wake census profile")
    if manifest.get("config_version", "").startswith(AIR_DESKTOP):
        expected = (3 if manifest["config_version"].startswith(AIR_DESKTOP_PACED) else
                    2 if manifest["config_version"].startswith(AIR_DESKTOP_INPUT) else 1)
        if (type(manifest.get("desktop_present_version")) is not int
                or manifest["desktop_present_version"] != expected or manifest.get("progress_updates") != 64):
            raise ValueError("Incomplete native desktop profile")
    elif "desktop_present_version" in manifest:
        raise ValueError("Unexpected native desktop profile")
    # Earlier v3 stages have either no progress metadata (31 updates)
    # or peer_steps_version=1 (39). Never mix two progress layouts.
    if "progress_updates" in manifest and (
            not manifest.get("config_version", "").startswith(AIR_PROGRESS)
            or "peer_steps_version" in manifest or type(manifest["progress_updates"]) is not int
            or manifest["progress_updates"] not in (50, 59, 61, 64)):
        raise ValueError("Incomplete native scanout display progress profile")
    if "peer_steps_version" in manifest and (
            not manifest.get("config_version", "").startswith(AIR_PROGRESS)
            or type(manifest["peer_steps_version"]) is not int or manifest["peer_steps_version"] != 1):
        raise ValueError("Incomplete native scanout peer progress profile")
    if manifest.get("config_version", "").startswith((AIR_PRESENT, AIR_PROGRESS)):
        expected = 3 if manifest["config_version"].startswith(AIR_PROGRESS) else 2
        if (AIR_HANDOFF not in manifest["sha256"] or manifest.get("native_scanout_version") != expected
                or manifest.get("efi_config_handoff") != 1 or manifest.get("efi_trace_version") != 1
                or "wake_census_version" in manifest or not manifest["config_version"].endswith("-auto-return")):
            raise ValueError("Incomplete native scanout boot profile")
    if manifest.get("config_version", "").startswith(AIR_SCANOUT):
        if (AIR_HANDOFF not in manifest["sha256"] or manifest.get("native_scanout_version") != 1
                or not manifest["config_version"].endswith("-auto-return")):
            raise ValueError("Incomplete native scanout boot profile")
    if AIR_HANDOFF in manifest["sha256"]:
        if not manifest.get("config_version", "").startswith((*AIR_HOME_PREFIXES, AIR_OBSERVER, AIR_RING_CHECK, AIR_ENTRY_CHECK, AIR_WAKE_CHECK, AIR_PROGRESS, AIR_PRESENT, AIR_SCANOUT, "ram-usb-v1-intel-gt-bootstrap-flush-")) or manifest.get("source_bound") is not True:
            raise ValueError("Unexpected EFI handoff helper")
        files = (*FILES, AIR_HANDOFF)
    if AIR_PEER in manifest["sha256"]:
        if (not manifest.get("config_version", "").startswith(EDP_CONFIGS[-1] + "peer-preflight-")
                or manifest.get("source_bound") is not True):
            raise ValueError("Unexpected EFI peer-root preparation helper")
        files = (*files, AIR_PEER)
    expected = {*files, "loader", "manifest.json"}
    entries = [*directory.iterdir(), *loader.iterdir()]
    if {p.relative_to(directory).as_posix() for p in entries} != expected:
        raise ValueError("Unexpected boot payload contents")
    if any(p.is_symlink() or not p.is_file() for p in entries if p != loader):
        raise ValueError("Boot artifacts must be regular files")
    if expected_release is None and RELEASE_RE.fullmatch(directory.name):
        expected_release = directory.name
    if expected_release is not None and manifest["release"] != expected_release:
        raise ValueError("Boot manifest does not match selected release")
    hashes = manifest["sha256"]
    if set(hashes) != set(files):
        raise ValueError("Unexpected files in boot manifest")
    for name in files:
        path = directory / name
        if digest(path) != hashes[name]:
            raise ValueError(f"Boot artifact failed verification: {path}")
    if manifest.get("config_version", "").startswith("ram-usb-v1-pro121-auto-"):
        kernel=(directory / "srvros.elf").read_bytes()
        if (manifest["config_version"] != "ram-usb-v1-pro121-auto-desktop-8adf57e0" or
                hashes["loader/BOOTX64.EFI"] != PRO121_WAKE_LOADER or
                b"pro121-traffic: passes=" not in kernel or b"pro121-cycle: USB clean" not in kernel):
            raise ValueError("Wrong Pro automatic volume, EFI loader or kernel")
        with tarfile.open(directory / "initramfs.tar", "r:") as image:
            if sorted(m.name for m in image)!=["./init","./srvros.exfat"] or not all(m.isfile() for m in image):
                raise ValueError("Unexpected Pro automatic RAM contents")
    if manifest.get("config_version", "").startswith("ram-usb-v1-pro121-wake-"):
        if (manifest["config_version"] != "ram-usb-v1-pro121-wake-desktop-8adf57e0" or
                hashes["loader/BOOTX64.EFI"] != PRO121_WAKE_LOADER or
                b"pro121-wake: phase=" not in (directory / "srvros.elf").read_bytes()):
            raise ValueError("Wrong Pro wake volume, EFI loader or kernel")
    if manifest.get("config_version", "").startswith("ram-usb-v1-pro121-home-"):
        if b"pro121-home: refused" not in (directory / "srvros.elf").read_bytes():
            raise ValueError("Pro Home kernel required")
        with tarfile.open(directory / "initramfs.tar", "r:") as image:
            if sorted(m.name for m in image) != ["./init", "./srvros.exfat"] or not all(m.isfile() for m in image):
                raise ValueError("Pro Home requires only init and the compact desktop")
    if manifest.get("config_version", "").startswith(("ram-usb-v1-pro121-events-", "ram-usb-v1-pro121-wifi-isolation-", "ram-usb-v1-pro121-wifi-requesters-", "ram-usb-v1-pro121-keys-", "ram-usb-v1-pro121-illumination-", "ram-usb-v1-pro121-wifi-engines-", "ram-usb-v1-pro121-display-", "ram-usb-v1-pro121-ggtt-", "ram-usb-v1-pro121-fences-", "ram-usb-v1-pro121-wake-", "ram-usb-v1-pro121-private-")):
        with tarfile.open(directory / "initramfs.tar", "r:") as image:
            if any(m.name.lstrip("./") == BCM43602_PATH for m in image):
                raise ValueError("Firmware forbidden in isolation observation")
    if manifest.get("config_version", "").startswith(("ram-usb-v1-pro121-wifi-start-", "ram-usb-v1-pro121-wifi-copy-", "ram-usb-v1-pro121-wifi-rings-", "ram-usb-v1-pro121-wifi-control-")):
        with tarfile.open(directory / "initramfs.tar", "r:") as image:
            members = [m for m in image if m.name.lstrip("./") == BCM43602_PATH]
            if len(members) != 1 or not members[0].isfile() or members[0].size != 635449:
                raise ValueError("Missing or ambiguous BCM43602 image")
            check_bcm43602(image.extractfile(members[0]).read())
    return manifest


BCM43602_PATH = "firmware/brcmfmac43602-pcie.bin"
BCM43602_SHA256 = "bf4cfc23ee952a3d82ef33a0f5f87853201c98f1bed034876a910f354f37862d"


def check_bcm43602(data):
    if len(data) != 635449 or hashlib.sha256(data).hexdigest() != BCM43602_SHA256:
        raise ValueError("Unexpected BCM43602 station firmware")


def add_bcm43602(path):
    source = Path("/lib/firmware/brcm/brcmfmac43602-pcie.bin.zst")
    data = subprocess.run(["zstd", "-dc", str(source)], check=True, stdout=subprocess.PIPE).stdout
    check_bcm43602(data)
    with tarfile.open(path, "a", format=tarfile.USTAR_FORMAT) as image:
        if any(m.name.lstrip("./") == BCM43602_PATH for m in image):
            raise ValueError("Duplicate BCM43602 image")
        item = tarfile.TarInfo(BCM43602_PATH)
        item.size = len(data)
        item.mode = 0o400
        image.addfile(item, io.BytesIO(data))


def bcm4331_assets(profile, station, key):
    entries = {BCM4331_UCODE_PATH: BCM4331_UCODE_SOURCE.read_bytes()}
    if len(entries[BCM4331_UCODE_PATH]) != 43224 or hashlib.sha256(entries[BCM4331_UCODE_PATH]).hexdigest() != BCM4331_UCODE_SHA256:
        raise ValueError("BCM4331 microcode differs from the Ubuntu reference")
    if profile is not None:
        assets = BCM4331_STATION_ASSETS if station else BCM4331_RADIO_ASSETS
        for member, (size, expected, filename) in assets.items():
            path = BCM4331_UCODE_SOURCE.parent / filename if filename else Path(profile)
            data = path.read_bytes()
            if len(data) != size or hashlib.sha256(data).hexdigest() != expected:
                raise ValueError(f"BCM4331 radio asset mismatch: {member}")
            entries[member] = data
    if key is not None:
        from bcm4331_station_key import ARCHIVE_NAME, read_station_key
        entries[ARCHIVE_NAME] = read_station_key(key)
    return entries


def add_bcm4331_assets(image, profile, station, key):
    for member, data in bcm4331_assets(profile, station, key).items():
        item = tarfile.TarInfo(member)
        item.mode = 0o600
        item.size = len(data)
        image.addfile(item, io.BytesIO(data))


def verify_air62_browse_archive(path, home=False):
    with tarfile.open(path, "r:") as archive:
        if archive.getnames() != ["./init", "./srvros.exfat"]:
            raise ValueError("Missing Air6,2 SSD desktop archive")
        init, volume = archive.getmembers()
        # Existing Home installations include the long audio fixture. Verify
        # both layouts during upgrades, keeping the SSD-first image distinct.
        sizes = (36 << 20, 54 << 20) if home else (40 << 20,)
        if (not init.isfile() or not volume.isfile() or volume.size not in sizes or
                archive.extractfile(init).read(4) != b"\x7fELF" or
                archive.extractfile(volume).read(11)[3:] != b"EXFAT   "):
            raise ValueError("Invalid Air6,2 SSD desktop image")


def verify(directory, expected_release=None):
    manifest = verify_files(directory, expected_release)
    hashes = manifest["sha256"]
    payload = {name: hashes[name] for name in hashes if not name.endswith("limine.conf")}
    # Older installs have no config_version field. Verify against their original
    # recipe so a config update can retain the working previous release.
    version = manifest.get("config_version")
    if version is None:
        version = next((v for v in CONFIG_VERSIONS if release_id(payload, v) == manifest["release"]), None)
    ehci_profile = version in EHCI_TRIAL_VERSIONS or (isinstance(version, str) and
        (EHCI_TRACKPAD_LOG_RE.fullmatch(version) or EHCI_ETHERNET_RE.fullmatch(version) or
         EHCI_BCM4331_RE.fullmatch(version) or EHCI_LID_RE.fullmatch(version) or EHCI_DISPLAY_RE.fullmatch(version) or EHCI_SDXC_RE.fullmatch(version)))
    lid = EHCI_LID_RE.fullmatch(version) if isinstance(version, str) else None
    lid_desktop = bool(lid and lid[2] in EHCI_LID_DESKTOP_CHECKLISTS)
    lid_wifi = bool(lid and lid[2] in ("-regular-wifi", "-regular-wifi-settings"))
    sdxc = EHCI_SDXC_RE.fullmatch(version) if isinstance(version, str) else None
    sdxc_desktop = bool(sdxc and sdxc[2] in EHCI_SDXC_DESKTOP_CHECKLISTS)
    pro81_wifi_desktop = version == PRO81_WIFI_DESKTOP_VERSION
    display = EHCI_DISPLAY_RE.fullmatch(version) if isinstance(version, str) else None
    display_regular = bool(display and display[2] == "-regular")
    display_desktop = bool(display and display[2] == "-desktop")
    ehci_desktop = display_desktop or lid_desktop or sdxc_desktop or (isinstance(version, str) and EHCI_DESKTOP_RE.fullmatch(version))
    if not ehci_profile and not ehci_desktop and not pro81_wifi_desktop and version not in CONFIG_VERSIONS and not (isinstance(version, str) and
            (AIR72_SSD_RE.fullmatch(version) or AIR62_SSD_RE.fullmatch(version) or AIR61_SSD_RE.fullmatch(version) or AIR61_WORK_RE.fullmatch(version) or
             AUTOTEST_RE.fullmatch(version) or WORKSPACE_RE.fullmatch(version) or TRACKPAD_RE.fullmatch(version) or DESKTOP_RE.fullmatch(version) or AIR61_HOME_RE.fullmatch(version) or version.startswith(AIR_HOME_PREFIXES) or LAPTOP_PROBE_RE.fullmatch(version))):
        raise ValueError("Unknown boot configuration version")
    source = None
    if version.startswith((*EDP_CONFIGS, "ram-usb-v1-air72-ssd-", "ram-usb-v16-intel-stolen-", "ram-usb-v15-intel-stolen-", "ram-usb-v14-intel-stolen-", "ram-usb-v12-intel-stolen-","ram-usb-v13-intel-stolen-")) and manifest.get("source_bound") is not True:
        raise ValueError("Missing boot payload source binding")
    if "source_bound" in manifest:
        if manifest["source_bound"] is not True or not version.startswith((*EDP_CONFIGS, "ram-usb-v1-air72-ssd-", *AIR_HOME_PREFIXES, AIR_OBSERVER, AIR_RING_CHECK, AIR_ENTRY_CHECK, AIR_WAKE_CHECK, AIR_PROGRESS, AIR_PRESENT, AIR_SCANOUT, "ram-usb-v1-intel-engine-prepare-", "ram-usb-v16-intel-stolen-", "ram-usb-v15-intel-stolen-", "ram-usb-v14-intel-stolen-", "ram-usb-v12-intel-stolen-","ram-usb-v13-intel-stolen-", "ram-usb-v1-intel-gt-bootstrap-range-", "ram-usb-v1-intel-gt-bootstrap-primary-", "ram-usb-v1-intel-gt-bootstrap-aux-", "ram-usb-v1-intel-gt-bootstrap-flush-")):
            raise ValueError("Unexpected boot payload source binding")
        source = manifest.get("git_head")
        if source is None:
            raise ValueError("Missing boot payload source binding")
    release = release_id(payload, version, source=source)
    expected = [limine_config(release, version)]
    # Independently published v43/v44 Wi-Fi and battery recipes collided.
    # Accept only either exact historical recipe, with identical config copies.
    # New calibration stages use wifi-cal-v1; never mint another ambiguous release.
    if version.startswith(("ram-usb-v43-","ram-usb-v44-")):
        expected.append(limine_config(release, version, legacy_wifi_calibration=True))
    config = (directory / "limine.conf").read_text()
    if manifest["release"] != release or config not in expected or (directory / "loader/limine.conf").read_text() != config:
        raise ValueError("Boot configuration or release identity mismatch")
    if lid_wifi or pro81_wifi_desktop or version.startswith((EHCI_BCM4331_FIRMWARE, EHCI_BCM4331_CHANNEL10, EHCI_BCM4331_STATION, *EHCI_BCM4331_PRIVATE)):
        from bcm4331_station_key import ARCHIVE_NAME, SIZE, validate_station_key
        assets = {BCM4331_UCODE_PATH: (43224, BCM4331_UCODE_SHA256, None)}
        if version.startswith(EHCI_BCM4331_CHANNEL10):
            assets.update(BCM4331_RADIO_ASSETS)
        if lid_wifi or pro81_wifi_desktop or version.startswith((EHCI_BCM4331_STATION, *EHCI_BCM4331_PRIVATE)):
            assets.update(BCM4331_STATION_ASSETS)
        station_key_present = lid_wifi or pro81_wifi_desktop or version.startswith(EHCI_BCM4331_PRIVATE)
        desktop_members = EHCI_DESKTOP_FILES if lid_wifi else EHCI_DESKTOP_WIFI_FILES if version.startswith(EHCI_DESKTOP_WIFI_VERSIONS) else ()
        expected_names = list(desktop_members) + list(assets) + ([ARCHIVE_NAME] if station_key_present else [])
        with tarfile.open(directory / "initramfs.tar", "r:") as image:
            members = image.getmembers()
            if pro81_wifi_desktop:
                regular, members = members[:-len(expected_names)], members[-len(expected_names):]
                names = {entry.name.removeprefix("./") for entry in regular}
                if names.intersection(expected_names) or "srvros.exfat" not in names:
                    raise ValueError("Unexpected ordinary BCM4331 desktop boot files")
            if [entry.name for entry in members] != expected_names:
                raise ValueError("Unexpected BCM4331 firmware archive")
            for entry in members[len(desktop_members):]:
                if entry.name == ARCHIVE_NAME:
                    if not entry.isfile() or entry.size != SIZE or entry.mode != 0o600:
                        raise ValueError("Invalid BCM4331 station key archive entry")
                    validate_station_key(image.extractfile(entry).read())
                    continue
                size, expected, _ = assets[entry.name]
                if not entry.isfile() or entry.size != size or hashlib.sha256(image.extractfile(entry).read()).hexdigest() != expected:
                    raise ValueError("BCM4331 firmware or radio asset does not match the qualified image")
    elif display_regular:
        with tarfile.open(directory / "initramfs.tar", "r:") as image:
            if image.getnames() != ["srvros.exfat"] or not image.getmember("srvros.exfat").isfile() or image.getmember("srvros.exfat").size != 40 * 1024**2:
                raise ValueError("Expected compact ordinary desktop volume")
    elif ehci_profile and not ehci_desktop and (directory / "initramfs.tar").read_bytes() != EHCI_TRIAL_INITRAMFS:
        raise ValueError("EHCI trial requires an empty initramfs")
    if ehci_desktop:
        opens_system = version.startswith((EHCI_DESKTOP_TELEMETRY_VERSION, EHCI_DESKTOP_BATTERY_VERSION))
        wired_start = ehci_desktop_wired_start(version)
        ethernet = wired_start or version.startswith(EHCI_DESKTOP_ETHERNET_VERSION)
        wifi = version.startswith(EHCI_DESKTOP_WIFI_VERSIONS)
        files = EHCI_DESKTOP_WIFI_FILES if wifi else EHCI_DESKTOP_ETHERNET_FILES if ethernet else (
            EHCI_DESKTOP_FILES[:-1] if opens_system else EHCI_DESKTOP_FILES)
        with tarfile.open(directory / "initramfs.tar", "r:") as image:
            names = tuple(image.getnames())
            if (names[:len(files)] if wifi or lid_wifi else names) != files or not all(item.isfile() for item in image):
                raise ValueError("Unexpected EHCI desktop boot files")
            if display_desktop:
                checklist = PRO81_PRESENT_V1_CHECKLIST if version.startswith(EHCI_DISPLAY_VERSION) else PRO81_PRESENT_CHECKLIST
            elif lid_desktop:
                checklist = EHCI_LID_DESKTOP_CHECKLISTS[lid[2]]
            elif sdxc_desktop:
                checklist = EHCI_SDXC_DESKTOP_CHECKLISTS[sdxc[2]]
            elif wifi:
                checklist = (EHCI_DESKTOP_WIFI_STARTUP_CHECKLIST if version.startswith(EHCI_DESKTOP_WIFI_STARTUP_VERSION) else
                             EHCI_DESKTOP_WIFI_RANGE_CHECKLIST if version.startswith(EHCI_DESKTOP_WIFI_RANGE_VERSION) else
                             EHCI_DESKTOP_WIFI_GAP_CHECKLIST if version.startswith(EHCI_DESKTOP_WIFI_GAP_VERSION) else
                             EHCI_DESKTOP_WIFI_LOSS_CHECKLIST if version.startswith(EHCI_DESKTOP_WIFI_LOSS_VERSION) else
                             EHCI_DESKTOP_WIFI_CHECKLIST)
            elif wired_start:
                checklist = EHCI_DESKTOP_WIRED_CHECKLISTS[wired_start]
            elif ethernet:
                checklist = EHCI_DESKTOP_ETHERNET_CHECKLIST
            elif opens_system:
                checklist = None
            elif version.startswith(EHCI_DESKTOP_AUDIO_VERSION):
                checklist = EHCI_DESKTOP_AUDIO_CHECKLIST
            elif version.startswith(EHCI_DESKTOP_AUDIO_V7_VERSION):
                checklist = EHCI_DESKTOP_AUDIO_V7_CHECKLIST
            elif version.startswith(EHCI_DESKTOP_BRIGHTNESS_VERSION):
                checklist = EHCI_DESKTOP_BRIGHTNESS_CHECKLIST
            elif version.startswith(EHCI_DESKTOP_CURSOR_VERSION):
                checklist = EHCI_DESKTOP_CURSOR_CHECKLIST
            elif version.startswith(EHCI_DESKTOP_FILE_VERSION):
                checklist = EHCI_DESKTOP_FILE_CHECKLIST
            elif version.startswith(EHCI_DESKTOP_FILE_V4_VERSION):
                checklist = EHCI_DESKTOP_FILE_V4_CHECKLIST
            elif version.startswith(EHCI_DESKTOP_GESTURE_VERSION):
                checklist = EHCI_DESKTOP_GESTURE_CHECKLIST
            elif version.startswith(EHCI_DESKTOP_VERSION):
                checklist = EHCI_DESKTOP_CHECKLIST
            elif version.startswith(EHCI_DESKTOP_V2_VERSION):
                checklist = EHCI_DESKTOP_V2_CHECKLIST
            else:
                checklist = EHCI_DESKTOP_V1_CHECKLIST
            accepted = (checklist,)
            if lid_desktop and lid[2] == "-regular":
                accepted += (EHCI_LID_REGULAR_V1_CHECKLIST, EHCI_LID_REGULAR_V2_CHECKLIST)
            if checklist is not None and image.extractfile(files[-1]).read() not in accepted:
                raise ValueError("Missing EHCI desktop checklist")
    if AIR62_SSD_RE.fullmatch(version) and int(version.split("-")[2][1:]) >= 8:
        verify_air62_browse_archive(directory / "initramfs.tar", home=int(version.split("-")[2][1:]) >= 19)
    elif AIR72_SSD_RE.fullmatch(version) or AIR62_SSD_RE.fullmatch(version) or AIR61_SSD_RE.fullmatch(version) or AIR61_WORK_RE.fullmatch(version):
        archive = directory / "initramfs.tar"
        if archive.stat().st_size != len(EMPTY_INITRAMFS) or archive.read_bytes() != EMPTY_INITRAMFS:
            raise ValueError("Air SSD probe requires an empty boot archive")

    if version.startswith(("ram-usb-wifi-fw-v1-","ram-usb-wifi-fw-v2-","ram-usb-wifi-fw-v3-","ram-usb-wifi-fw-v4-","ram-usb-wifi-fw-v5-","ram-usb-wifi-fw-v6-","ram-usb-wifi-fw-v7-","ram-usb-wifi-fw-v8-","ram-usb-wifi-fw-v9-","ram-usb-wifi-fw-v10-","ram-usb-wifi-fw-v11-","ram-usb-wifi-fw-v12-","ram-usb-wifi-fw-v13-","ram-usb-wifi-fw-v14-","ram-usb-wifi-fw-v15-","ram-usb-wifi-fw-v16-","ram-usb-wifi-fw-v17-","ram-usb-wifi-fw-v18-","ram-usb-wifi-fw-v19-","ram-usb-wifi-fw-v20-","ram-usb-wifi-fw-v21-","ram-usb-wifi-fw-v22-","ram-usb-wifi-fw-v23-","ram-usb-wifi-fw-v24-","ram-usb-wifi-fw-v25-","ram-usb-wifi-fw-v26-","ram-usb-wifi-fw-v27-","ram-usb-wifi-fw-v28-","ram-usb-wifi-fw-v29-","ram-usb-wifi-fw-v30-","ram-usb-wifi-fw-v31-","ram-usb-wifi-fw-v32-","ram-usb-wifi-fw-v33-","ram-usb-wifi-fw-v34-","ram-usb-wifi-fw-v35-","ram-usb-wifi-fw-v36-","ram-usb-wifi-fw-v37-","ram-usb-wifi-fw-v38-","ram-usb-wifi-fw-v39-","ram-usb-wifi-fw-v40-","ram-usb-wifi-fw-v41-","ram-usb-wifi-fw-v42-","ram-usb-wifi-fw-v43-","ram-usb-wifi-fw-v44-","ram-usb-wifi-fw-v45-","ram-usb-wifi-fw-v46-","ram-usb-wifi-fw-v47-","ram-usb-wifi-fw-v48-","ram-usb-wifi-fw-v49-","ram-usb-wifi-fw-v50-","ram-usb-wifi-fw-v51-","ram-usb-wifi-fw-v52-","ram-usb-wifi-fw-v53-","ram-usb-wifi-fw-v54-","ram-usb-wifi-fw-v55-","ram-usb-wifi-fw-v56-","ram-usb-wifi-fw-v57-","ram-usb-wifi-fw-v58-","ram-usb-wifi-fw-v59-","ram-usb-wifi-fw-v60-","ram-usb-wifi-fw-v61-","ram-usb-wifi-fw-v62-","ram-usb-wifi-fw-v63-","ram-usb-wifi-fw-v64-","ram-usb-wifi-fw-v65-","ram-usb-wifi-fw-v66-","ram-usb-wifi-fw-v67-","ram-usb-wifi-fw-v68-","ram-usb-wifi-fw-v69-","ram-usb-wifi-fw-v70-","ram-usb-wifi-fw-v71-","ram-usb-wifi-fw-v72-","ram-usb-wifi-fw-v73-","ram-usb-wifi-fw-v74-","ram-usb-wifi-fw-v75-","ram-usb-wifi-fw-v76-","ram-usb-wifi-fw-v77-","ram-usb-wifi-fw-v78-","ram-usb-wifi-fw-v79-","ram-usb-wifi-fw-v80-","ram-usb-wifi-fw-v81-","ram-usb-wifi-fw-v82-","ram-usb-wifi-fw-v83-","ram-usb-wifi-fw-v84-","ram-usb-wifi-fw-v85-","ram-usb-wifi-fw-v86-","ram-usb-wifi-fw-v87-","ram-usb-wifi-fw-v88-","ram-usb-wifi-fw-v89-","ram-usb-wifi-fw-v90-","ram-usb-wifi-fw-v91-","ram-usb-wifi-fw-v92-","ram-usb-wifi-fw-v93-","ram-usb-wifi-fw-v94-","ram-usb-wifi-fw-v95-","ram-usb-wifi-fw-v96-","ram-usb-wifi-fw-v97-","ram-usb-wifi-fw-v98-","ram-usb-wifi-fw-v99-","ram-usb-wifi-fw-v100-","ram-usb-wifi-fw-v101-","ram-usb-wifi-fw-v102-")) or version.startswith(("ram-usb-wifi-fw-v116-","ram-usb-wifi-fw-v117-","ram-usb-wifi-fw-v118-","ram-usb-wifi-fw-v119-","ram-usb-wifi-fw-v120-")):
        from wifi_firmware_package import verify_initramfs
        verify_initramfs(directory / "initramfs.tar")
    if version.startswith(AIR_EDIMAX):
        from wifi_firmware_package import verify_initramfs as verify_firmware
        from wifi_wpa5_credentials import verify_initramfs as verify_private_pmk
        verify_firmware(directory / "initramfs.tar")
        verify_private_pmk(directory / "initramfs.tar", False)
    if version.startswith("ram-usb-wifi-fw-v134-"):
        from wifi_firmware_package import verify_initramfs as verify_firmware
        verify_firmware(directory / "initramfs.tar")
    if version.startswith(("ram-usb-wifi-fw-v129-","ram-usb-wifi-fw-v130-","ram-usb-wifi-fw-v131-","ram-usb-wifi-fw-v132-","ram-usb-wifi-fw-v133-","ram-usb-wifi-fw-v135-","ram-usb-wifi-fw-v136-","ram-usb-wifi-fw-v137-","ram-usb-wifi-fw-v138-","ram-usb-wifi-fw-v139-","ram-usb-wifi-fw-v140-","ram-usb-wifi-fw-v141-","ram-usb-wifi-fw-v142-","ram-usb-wifi-fw-v143-","ram-usb-wifi-fw-v147-","ram-usb-wifi-fw-v148-","ram-usb-wifi-fw-v149-","ram-usb-wifi-fw-v150-","ram-usb-wifi-fw-v151-","ram-usb-wifi-fw-v152-","ram-usb-wifi-fw-v153-","ram-usb-wifi-fw-v154-","ram-usb-wifi-fw-v155-","ram-usb-wifi-fw-v156-")):
        from wifi_firmware_package import verify_initramfs as verify_firmware
        verify_firmware(directory / "initramfs.tar")
        from wifi_wpa5_credentials import verify_initramfs as verify_private_pmk
        verify_private_pmk(directory / "initramfs.tar",True)
    if version.startswith(("ram-usb-wifi-fw-v144-","ram-usb-wifi-fw-v145-","ram-usb-wifi-fw-v146-")):
        from wifi_firmware_package import verify_initramfs as verify_firmware
        verify_firmware(directory / "initramfs.tar")
        from wifi_wpa5_credentials import verify_initramfs as verify_no_pmk
        verify_no_pmk(directory / "initramfs.tar",False)
    if version.startswith(("ram-usb-wifi-fw-v141-","ram-usb-wifi-fw-v142-","ram-usb-wifi-fw-v143-","ram-usb-wifi-fw-v147-","ram-usb-wifi-fw-v148-","ram-usb-wifi-fw-v149-","ram-usb-wifi-fw-v144-","ram-usb-wifi-fw-v145-","ram-usb-wifi-fw-v146-","ram-usb-wifi-fw-v151-","ram-usb-wifi-fw-v152-","ram-usb-wifi-fw-v153-","ram-usb-wifi-fw-v154-","ram-usb-wifi-fw-v155-","ram-usb-wifi-fw-v156-")):
        from startup_journal import verify_initramfs as verify_startup_journal
        verify_startup_journal(directory / "initramfs.tar")
    if version.startswith(("ram-usb-rtl8822bu-", "ram-usb-rtl8188cu-")):
        from startup_journal import verify_initramfs as verify_startup_journal
        verify_startup_journal(directory / "initramfs.tar")
    if version.startswith(("ram-usb-rtl8822bu-v2-", "ram-usb-rtl8822bu-v3-", "ram-usb-rtl8822bu-v4-", "ram-usb-rtl8822bu-v5-", "ram-usb-rtl8822bu-v6-", "ram-usb-rtl8822bu-v7-", "ram-usb-rtl8822bu-v8-", "ram-usb-rtl8822bu-v9-", "ram-usb-rtl8822bu-v10-")):
        from rtl8822bu_firmware import verify_initramfs as verify_netgear
        verify_netgear(directory / "initramfs.tar")
    if version.startswith(("ram-usb-rtl8822bu-v4-", "ram-usb-rtl8822bu-v5-", "ram-usb-rtl8822bu-v6-", "ram-usb-rtl8822bu-v7-", "ram-usb-rtl8822bu-v8-", "ram-usb-rtl8822bu-v9-", "ram-usb-rtl8822bu-v10-")):
        from rtl8822bu_phy import verify_initramfs as verify_netgear_phy
        verify_netgear_phy(directory / "initramfs.tar")
    if version.startswith("ram-usb-rtl8822bu-"):
        from rtl8188cu_credentials import verify_initramfs as verify_station_credential
        verify_station_credential(directory / "initramfs.tar",
                                  version.startswith(("ram-usb-rtl8822bu-v6-", "ram-usb-rtl8822bu-v7-", "ram-usb-rtl8822bu-v8-", "ram-usb-rtl8822bu-v9-", "ram-usb-rtl8822bu-v10-")),
                                  netgear=True, preserve_ip=version.startswith(("ram-usb-rtl8822bu-v7-", "ram-usb-rtl8822bu-v8-", "ram-usb-rtl8822bu-v9-", "ram-usb-rtl8822bu-v10-")))
    if version.startswith(("ram-usb-rtl8188cu-v2-","ram-usb-rtl8188cu-v3-","ram-usb-rtl8188cu-v4-","ram-usb-rtl8188cu-v5-","ram-usb-rtl8188cu-v6-")):
        from rtl8188cu_firmware import verify_initramfs as verify_realtek
        verify_realtek(directory / "initramfs.tar")
    if version.startswith(("ram-usb-rtl8188cu-v3-","ram-usb-rtl8188cu-v4-","ram-usb-rtl8188cu-v5-","ram-usb-rtl8188cu-v6-")):
        from rtl8188cu_passive import verify_initramfs as verify_realtek_passive
        verify_realtek_passive(directory / "initramfs.tar")
    if version.startswith("ram-usb-rtl8188cu-"):
        from rtl8188cu_credentials import verify_initramfs as verify_realtek_credential
        verify_realtek_credential(directory / "initramfs.tar", version.startswith(("ram-usb-rtl8188cu-v4-","ram-usb-rtl8188cu-v5-","ram-usb-rtl8188cu-v6-")))
    return manifest


def check_pro121_home_pair(kernel, image):
    # Require both page flips and the scanline fallback on fresh stages.
    # Archived releases remain verifiable under their original profile.
    required = (b"pro121-home: refused", b"pro121-home-scan: v2 active=",
                b"pro121-home-scan: updates=", b"pro121-cache: result=",
                b"wake=0 writes=0 grants=0", b"pro121-scan-check: active=",
                b"pro121-flip: ready, two 2560x1600 surfaces", b"pro121-flip: frames=")
    incompatible = (b"pro121-wake:", b"pro121-gt:", b"pro121-retire:", b"pro121-cycle:",
                    b"pro121-pass:", b"pro121-publish:", b"pro121-shapes:")
    if (not all(tag in kernel for tag in required) or any(tag in kernel for tag in incompatible)
            or b"deskd: gfx-present begin" not in image
            or b"deskd: Pro Home scanline hints v2, shared wait 10000 us" not in image):
        raise ValueError("Build the matched offline Pro Home image with make pro121-home")


def stage(diagnostic=False, autotest_volume=None, run_id=None, workspace_volume=None, repeat=1, trackpad_run=None, pointer=False, gestures=False, desktop_io=False, desktop_volume=None, air61_idle_trial=False, laptop_probe_volume=None, idle_capture=False, aml_capture=False, desktop_idle_capture=False, power_telemetry=False, battery_capture=False, battery_transitions=False, battery_service=False, hold_on_failure=False, battery_usb_read=False, battery_usb_write=False, battery_filesystem=False, keyboard_capture=False, cpu_load_capture=False, desktop_scale=1, desktop_brightness=False, desktop_audio=False, desktop_sensors=False, desktop_network=False, battery_desktop=False, battery_text=False, battery_load=False, battery_app_files=False, battery_controls=False, battery_query=False, battery_smbus=False, battery_smbus_files=False, battery_home=False, battery_home_session=False, wifi_capture=False, wifi_calibration=False, wifi_firmware_package=None, wifi_mac_startup=False, wifi_mcu_probe=False, wifi_radio_reset=False, wifi_write_probe=False, wifi_pair_probe=False, wifi_timing_probe=False, wifi_mac_basics=False, wifi_mac_format=False, wifi_bbp_ready=False, wifi_bbp_core=False, wifi_bbp_front=False, wifi_bbp_agc=False, wifi_bbp_batch=False, wifi_compact=False, wifi_agc_more=False, wifi_agc_next=False, wifi_agc_tail=False, wifi_rxc_start=False, wifi_rxc_tail=False, wifi_txbe_start=False, wifi_txbe_next=False, wifi_txbe_observe=False, wifi_txbe_first=False, wifi_txbe_second=False, wifi_txbe_access=False, wifi_txbe_direct=False, wifi_clock=False, wifi_clock_direct=False, wifi_clock_pair=False, wifi_bbp_table=False, wifi_mac_snapshot=False, wifi_mac_raw=False, wifi_mac_route=False, wifi_mac_policy=False, wifi_mac_policy_observe=False, wifi_mac_policy_validate=False, wifi_mac_protect=False, wifi_mac_contention=False, wifi_mac_txsw=False, wifi_mac_beacon=False, wifi_mac_vht=False, wifi_mac_buffer=False, wifi_mac_fce_observe=False, wifi_mac_fce_validate=False, wifi_mac_ampdu=False, wifi_bbp_after_mac=False, wifi_bbp_switch=False, wifi_dcoc=False, wifi_skey=False, wifi_wcid=False, wifi_mac_tail=False, wifi_mac_fixed=False, wifi_efuse_map=False, wifi_mac_address=False, wifi_mac_address_validate=False, wifi_mac_board=False, wifi_ant_snapshot=False, wifi_ant_init=False, wifi_rf_probe=False, wifi_rf_central=False, wifi_rf_six=False, wifi_rf_csr=False, wifi_rf_write=False, wifi_rf_state=False, wifi_rf_table=False, wifi_rf_bank5=False, wifi_rf_bank6=False, wifi_rf_vga=False, wifi_rf_g20=False, wifi_rf_trim=False, wifi_rf_cal=False, wifi_rf_wait=False, wifi_path=False, wifi_channel_state=False, wifi_channel_observe=False, wifi_vco_ready=False, wifi_usb_cycle=False, wifi_bw_observe=False, wifi_bbp20=False, wifi_channel_probe=False, wifi_band2g=False, wifi_synth1=False, wifi_post=False, wifi_gain=False, wifi_channel_bbp=False, wifi_post_vco=False, wifi_agc_state=False, wifi_rx_lifecycle=False, wifi_mac_cycle=False, wifi_cal_probe=False, wifi_poweron=False, wifi_passive=False, wifi_window=False, wifi_window_long=False, wifi_discovery=False, wifi_channel_preview=False, wifi_channel_tune=False, wifi_channel_receive=False, wifi_scan=False, wifi_scan_retry=False, wifi_scan_batch=False, wifi_desktop_trial=False, wifi_log_isolation=False, wifi_desktop_input=False, wifi_desktop_empty=False, wifi_channel_diagnosis=False, battery_home_desktop=False, battery_home_transitions=False, battery_home_work=False, tap_typing=False, desktop_basic=False, desktop_battery=False, desktop_services=False, desktop_device_checks=False, battery_preflight=False, battery_air61=False, storage_wait_capture=False, desktop_reopen_test=False, posix_capture=False, desktop_capacity_test=False, desktop_lifecycle_trial=False, desktop_audio_io_test=False, desktop_audio_io_attended=False, desktop_navigation_trial=False, desktop_power_test=False, mwait_wakeup_test=False, mwait_deep_test=False, ap_ownership_test=False, air72_peer_idle=False, ap_timer_test=False, ap_coordinated_c3=False, ap_package_audit=False, ap_platform_audit=False, wifi_5ghz_prereq=False, wifi_5ghz_band=False, wifi_5ghz_channel=False, wifi_a20_inventory=False, wifi_a20_cycle=False, wifi_frontend=False, wifi_pa5_cycle=False, wifi_bbp5_cycle=False, wifi_held_channel=False, wifi_trim5_channel=False, haswell_backing_capture=False, wifi_dac5=False, wifi_vco5=False, haswell_tilectl=False, wifi_channel_vco5=False, wifi_cal5=False, wifi_discovery5=False, haswell_home=False, haswell_sustained=False, haswell_drag=False, haswell_desktop=False, haswell_motion=False, haswell_flip_once=False, haswell_stationary=False, haswell_rehearse=False, haswell_park_once=False, haswell_wake_once=False, haswell_opregion=False, haswell_gt=False, haswell_flush=False, haswell_copy=False, haswell_ram=False, haswell_physical=False, haswell_route=False, haswell_table=False, haswell_slots=False, haswell_linux_fences=False, haswell_firmware_capture=False, wifi_power5=False, haswell_cache_context=False, wifi_handoff5=False, haswell_alias_context=False, haswell_alias_preinit=False, wifi_peer5=False, wifi_tx5_owner=False, wifi_join5=False, wifi_eapol5=False, haswell_ecam_boot=False, haswell_window=False, wifi_wpa5=False, wifi_wpa5_pmk=None, wifi_data5=False, wifi_provider5=False, wifi_reuse5=False, wifi_nop5=False, haswell_read_qualification=False, haswell_register_sample=False, audio_listen=False, desktop_capture_write_timing=False, wifi_stream5=False, wifi_stream5_dhcp=False, wifi_stack5=False, wifi_cal5_cleanup=False, wifi_http5=False, wifi_reconnect5=False, startup_journal=None, wifi_reconnect5_journal=False, wifi_reconnect5_http=False, wifi_early5=False, wifi_early5_timing=None, wifi_cal5_prime=False, storage_only_capture=False, storage_command_trace=False, wifi_survey5=False, wifi_first_auth5=False, storage_metadata_trace=False, wifi_desktop_owner=False, wifi_desktop_reconnect=False, wifi_desktop_auto_http=False, wifi_desktop_reattach=False, wifi_desktop_replug=False, wifi_desktop_active_remove=False, desktop_retina=False, desktop_retina_screenshot=False, desktop_sound_trial=False, rtl8188cu_identity=False, rtl8188cu_firmware=None, rtl8188cu_passive=None, rtl8188cu_wpa2=None, rtl8188cu_ip=False, rtl8188cu_desktop=False, rtl8822bu_identity=False, rtl8822bu_firmware=None, rtl8822bu_board=False, rtl8822bu_phy=None, rtl8822bu_passive=False, rtl8822bu_wpa2=None, rtl8822bu_desktop=False, rtl8822bu_auto=False, rtl8822bu_replug=False, rtl8822bu_replug_check=False, air62_ssd_probe_volume=None, air62_ssd_partition_read=False, air62_ssd_efi_fat32=False, air62_ssd_ext4_super=False, air62_ssd_ext4_walk=False, air62_ssd_ext4_files=False, air62_ssd_ext4_ranges=False, air62_ssd_browse=False, air62_ssd_auto=False, air62_ssd_general=False, air62_ssd_desktop=False, air61_ssd_probe_volume=None, air61_ssd_port_state=False, air61_ssd_reset=False, air61_ssd_partition_read=False, air61_ssd_discovery=False, air61_work_proof=None, *, ehci_bcm4331_volume=None, ehci_bcm4331_firmware=False, ehci_bcm4331_profile=None, ehci_bcm4331_station=False, ehci_bcm4331_station_key=None, ehci_bcm4331_reconnect=False, ehci_ethernet_volume=None, ehci_ethernet_dhcp=False, ehci_sdxc_volume=None, ehci_sdxc_run=None, ehci_sdxc_read=False, ehci_sdxc_mount=False, ehci_sdxc_write=False, ehci_sdxc_desktop=False, ehci_sdxc_auto=False, ehci_lid_volume=None, ehci_lid_run=None, ehci_lid_s3=False, ehci_lid_sleep=False, ehci_lid_desktop=False, ehci_lid_regular=False, ehci_lid_wired=False, ehci_lid_wifi=False, pro81_wifi_desktop=False, ehci_split_trial=False, ehci_keyboard_trial=False, ehci_keyboard_monitor=False, ehci_trackpad_trial=False, ehci_trackpad_log_volume=None, ehci_desktop_volume=None, ehci_desktop_run=None, ehci_desktop_cursor=False, ehci_desktop_file=False, ehci_desktop_brightness=False, ehci_desktop_audio=False, ehci_desktop_telemetry=False, ehci_desktop_battery=False, ehci_desktop_ethernet=False, ehci_desktop_wired=None, ehci_desktop_wifi=False, ehci_desktop_wifi_loss=False, ehci_desktop_wifi_gap=False, ehci_desktop_wifi_range=False, ehci_desktop_wifi_startup=False, intel_display_capture=False, intel_edp_baseline=False, intel_edp_cycle=False, intel_edp_flr_preflight=False, intel_edp_dark_well=False, intel_edp_pci_hold=False, intel_edp_dark_pwm=False, intel_edp_dark_pps=False, intel_edp_span_handoff=False, intel_backing_capture=False, intel_lifetime_capture=False, intel_lifetime_fixture=False, intel_dma_capture=False, intel_cache_capture=False, intel_window_capture=False, intel_handoff_capture=False, intel_gt_preflight_capture=False, intel_gt_firmware_capture=False, intel_requester=False, intel_engine_prepare=False, intel_takeover_preflight=False, intel_bcs_shutdown_trial=False, intel_shutdown_trial=False, intel_bcs_reset_trial=False, intel_reset_ready_trial=False, intel_completion_audit=False, intel_reader_audit=False, intel_hda_lease_trial=False, intel_hda_owner_trial=False, intel_hda_capture=False, intel_blitter_trial=False, intel_engine_capture=False, intel_wake_trial=False, intel_held_requester=False, intel_held_reset=False, intel_memory_capture=False, intel_memory_fixture=False, intel_held_interval=False, intel_rehold=False, intel_joint=False, intel_gpu_hold=False, intel_hda_shutdown=False, intel_joint_admit=False, intel_ring_transition=False, intel_gt_bootstrap=False, intel_ring_entry=False, intel_ring_reset=False, intel_entry_requester=False, intel_nonzero_reset=False, intel_nonzero_source=False, intel_startup_source=False, intel_startup_buffers=False, intel_startup_transfer=False, intel_source_requester=False, intel_source_engines=False, intel_source_audit=False, intel_vtd_drain=False, intel_ggtt_invalidate=False, intel_command_memory=False, intel_command_ownership=False, intel_gt_seconds=False, intel_gt_memory=False, intel_gt_range=False, intel_gt_primary=False, intel_gt_aux=False, intel_gt_flush=False, intel_gt_practical=False, intel_gt_arena=False, intel_bcs_context=False, intel_stolen_capture=False, air_edimax_package=None, air_bcm4360=False, air_edimax_auto=False, air_edimax_replug=False, air_edimax_surprise=False,
          ehci_display_volume=None, ehci_display_run=None, ehci_display_mode=None, compact_trackpad=False, regular_trackpad=False, air62_light=False, air62_power=False, air62_sensors=False, air62_keys=False, air62_range=False, air62_audio=False,
          pro121_power=False, pro121_brightness=False, pro121_audio=False, pro121_wifi_inventory=False, pro121_wifi_layout=False, pro121_wifi_halted=False, pro121_wifi_start=False, pro121_wifi_copy=False, pro121_wifi_rings=False, pro121_wifi_control=False, pro121_wifi_isolation=False, pro121_wifi_requesters=False, pro121_wifi_engines=False, pro121_display=False, pro121_ggtt=False, pro121_fences=False, pro121_events=False, pro121_keys=False, pro121_illumination=False, pro121_private=False, pro121_wake=False, pro121_auto=False,
          air71_keylight=False, air71_keylight_range=False, air71_cpu_wake=False,
          air62_ssd_run=None, air62_ssd_session=False, air62_desktop_volume=None,
          air62_home_volume=None, air62_home_trial=False, air62_ssd_first=False, air62_scanout=False, air62_backing=False, air62_ggtt=False, air62_map=False, air62_flip=False, air62_motion=False, air62_present=False, air62_wifi=False, air62_saved=False, pro121_home=False,
          air72_ssd_probe_volume=None, air72_ssd_write=False):
    if sum((air62_scanout, air62_backing, air62_ggtt, air62_map, air62_flip, air62_motion, air62_present, air62_wifi, air62_saved)) > 1:
        raise ValueError("Choose one Air6,2 display observation")
    if (air62_scanout or air62_backing or air62_ggtt or air62_map or air62_flip or air62_motion or air62_present or air62_wifi or air62_saved) and (air62_desktop_volume is None or air62_ssd_first or air62_home_trial):
        raise ValueError("Air6,2 scanout requires the USB Home desktop")
    if air62_ssd_first and air62_desktop_volume is None:
        raise ValueError("SSD-first requires the Air6,2 desktop volume")
    if air62_home_trial and air62_home_volume is None:
        raise ValueError("Air6,2 Home trial requires a workspace")
    # Regular Air6,2 desktop uses the synchronized kernel. Keep the
    # explicit Home-only selector for direct-framebuffer recovery.
    if air62_desktop_volume is not None and not any((air62_saved, air62_wifi, air62_ssd_first, air62_scanout, air62_backing,
                                                     air62_ggtt, air62_map, air62_flip, air62_motion)):
        air62_present = True
    if air62_home_volume is not None:
        if air62_desktop_volume is not None:
            raise ValueError("Choose one Air6,2 profile")
        air62_desktop_volume = air62_home_volume
    if air62_desktop_volume is not None:
        if (air62_ssd_probe_volume is not None or air62_ssd_run is not None or air62_ssd_partition_read or
                air62_ssd_efi_fat32 or air62_ssd_ext4_super or air62_ssd_ext4_walk or air62_ssd_ext4_files or
                air62_ssd_ext4_ranges or air62_ssd_browse or air62_ssd_auto or air62_ssd_general or
                air62_ssd_desktop or air62_ssd_session):
            raise ValueError("The standard Air6,2 desktop cannot be combined with an SSD trial")
        air62_ssd_probe_volume = air62_desktop_volume
        air62_ssd_browse = air62_ssd_general = air62_ssd_desktop = True
    if air71_cpu_wake:
        allowed = {"air71_cpu_wake", "mwait_deep_test", "cpu_load_capture", "laptop_probe_volume", "repeat", "desktop_scale"}
        if (not cpu_load_capture or not laptop_probe_volume or repeat != 1 or desktop_scale != 1 or
                any(v for k, v in locals().copy().items() if k not in allowed and k != "allowed")):
            raise ValueError("Air7,1 wake tracing requires a standalone CPU load capture (v35 or C3)")
    if pro121_power or pro121_brightness or pro121_audio or pro121_wifi_inventory or pro121_wifi_layout or pro121_wifi_halted or pro121_wifi_start or pro121_wifi_copy or pro121_wifi_rings or pro121_wifi_control or pro121_wifi_isolation or pro121_wifi_requesters or pro121_wifi_engines or pro121_display or pro121_ggtt or pro121_fences or pro121_home or pro121_events or pro121_keys or pro121_illumination or pro121_private or pro121_wake or pro121_auto:
        if sum((pro121_power,pro121_brightness,pro121_audio,pro121_wifi_inventory,pro121_wifi_layout,pro121_wifi_halted,pro121_wifi_start,pro121_wifi_copy,pro121_wifi_rings,pro121_wifi_control,pro121_wifi_isolation,pro121_wifi_requesters,pro121_wifi_engines,pro121_display,pro121_ggtt,pro121_fences,pro121_home,pro121_events,pro121_keys,pro121_illumination,pro121_private,pro121_wake,pro121_auto))!=1:
            raise ValueError("Choose one Pro12,1 desktop trial")
        allowed = {"pro121_power", "pro121_brightness", "pro121_audio", "pro121_wifi_inventory", "pro121_wifi_layout", "pro121_wifi_halted", "pro121_wifi_start", "pro121_wifi_copy", "pro121_wifi_rings", "pro121_wifi_control", "pro121_wifi_isolation", "pro121_wifi_requesters", "pro121_wifi_engines", "pro121_display", "pro121_ggtt", "pro121_fences", "pro121_home", "pro121_events", "pro121_keys", "pro121_illumination", "pro121_private", "pro121_wake", "pro121_auto", "desktop_volume", "repeat", "desktop_scale"}
        if not desktop_volume or repeat != 1 or desktop_scale != 1 or any(
                value for key, value in locals().copy().items() if key not in allowed and key != "allowed"):
            raise ValueError("Pro12,1 trial requires its own desktop volume")
    if air_bcm4360 is True:
        air_bcm4360 = "attach"
    if air_bcm4360 and air_bcm4360 not in ("desktop-guide", "desktop-sleep", "desktop-lid", *AIR72_PREFLIGHT_MODES, "desktop-usb-guide", "desktop-ssd-check", "desktop-ssd-rw", "desktop-ssd-files", "desktop-usb-writes", "desktop-profiles", "desktop-profiles-guide", "sustain", "discover", "dhcp", "http", "worker", "endurance", "gateway", "wifi", "reconnect", "connected", "daily", "saved", "savedcheck") and air_bcm4360 not in AIR_BCM4360_MODES:
        raise ValueError("Invalid BCM4360 mode")
    if air_bcm4360 and (not desktop_volume or repeat != 1 or desktop_scale != 1 or
            any(v for k, v in locals().copy().items()
                if k not in ("desktop_volume", "air_bcm4360", "repeat", "desktop_scale"))):
        raise ValueError("BCM4360 requires a separate Air desktop volume trial")
    if sum((air_edimax_auto, air_edimax_replug, air_edimax_surprise))>1:
        raise ValueError("Choose one Air Edimax test")
    if air_edimax_auto or air_edimax_replug or air_edimax_surprise or air_edimax_package is not None:
        if (not air_edimax_package or not desktop_volume or repeat != 1 or desktop_scale != 1 or
                any(v for k, v in locals().copy().items()
                    if k not in ("desktop_volume", "air_edimax_package", "air_edimax_auto", "air_edimax_replug", "air_edimax_surprise", "repeat", "desktop_scale"))):
            raise ValueError("Edimax requires ordinary Air Home without other profiles")
    if intel_edp_baseline or intel_edp_cycle or intel_edp_flr_preflight or intel_edp_dark_well or intel_edp_pci_hold or intel_edp_dark_pwm or intel_edp_dark_pps or intel_edp_span_handoff:
        allowed = {"intel_edp_baseline", "intel_edp_cycle", "intel_edp_flr_preflight", "intel_edp_dark_well", "intel_edp_pci_hold", "intel_edp_dark_pwm", "intel_edp_dark_pps", "intel_edp_span_handoff",
                   "laptop_probe_volume", "repeat", "desktop_scale"}
        if (sum((intel_edp_baseline, intel_edp_cycle, intel_edp_flr_preflight, intel_edp_dark_well, intel_edp_pci_hold, intel_edp_dark_pwm, intel_edp_dark_pps, bool(intel_edp_span_handoff))) != 1 or not laptop_probe_volume or repeat != 1 or desktop_scale != 1 or
                any(v for k, v in locals().copy().items() if k not in allowed and k != "allowed")):
            raise ValueError("eDP baseline requires its own silent automatic workspace profile")
    if intel_stolen_capture:
        if intel_stolen_capture is not True and intel_stolen_capture not in ("scanout-range","private-range","firmware-import","submission-guard"):
            raise ValueError("Unknown stolen census mode")
        if not laptop_probe_volume or repeat!=1 or desktop_scale!=1 or any(v for k,v in locals().copy().items() if k not in {"intel_stolen_capture","laptop_probe_volume","repeat","desktop_scale"}):
            raise ValueError("Stolen census requires its own read-only automatic workspace profile")
        intel_window_capture=True
    if intel_bcs_context:
        if intel_gt_arena:raise ValueError("Context image requires its own exclusive profile")
        intel_gt_arena=True
    if intel_gt_seconds or intel_gt_practical or intel_gt_memory or intel_gt_arena or intel_gt_range or intel_gt_primary or intel_gt_aux or intel_gt_flush:
        if intel_gt_bootstrap or sum((intel_gt_seconds,intel_gt_practical,intel_gt_memory,intel_gt_arena,intel_gt_range,intel_gt_primary,intel_gt_aux,bool(intel_gt_flush)))!=1:raise ValueError("Choose one GT timing image")
        intel_gt_bootstrap=True
    if desktop_sound_trial:
        allowed = {"desktop_sound_trial", "desktop_volume", "repeat", "desktop_scale"}
        if not desktop_volume or repeat != 1 or desktop_scale != 1 or any(
                value for key, value in locals().copy().items() if key not in allowed and key != "allowed"):
            raise ValueError("Sound trial requires its own desktop volume")
    if desktop_retina or desktop_retina_screenshot:
        if desktop_retina and desktop_retina_screenshot:
            raise ValueError("Choose one Retina trial")
        allowed = {"desktop_retina", "desktop_retina_screenshot", "desktop_volume", "repeat", "desktop_scale"}
        if not desktop_volume or repeat != 1 or desktop_scale != 1 or any(
                value for key, value in locals().copy().items() if key not in allowed and key != "allowed"):
            raise ValueError("Retina trial requires its own desktop volume and the model default scale")
    if (storage_command_trace or storage_metadata_trace) and not storage_only_capture:

        raise ValueError("Command attribution requires the explicit storage-only control")
    if storage_only_capture:
        allowed={"storage_only_capture","storage_command_trace","storage_metadata_trace","laptop_probe_volume","repeat","desktop_scale"}
        if not laptop_probe_volume or repeat!=1 or desktop_scale!=1 or any(v for k,v in locals().copy().items() if k not in allowed and k!="allowed"):
            raise ValueError("Storage-only comparison requires its own automatic workspace profile")
    if intel_command_ownership:
        if intel_command_memory:
            raise ValueError("Choose only the command ownership profile")
        intel_command_memory=True
    if intel_command_memory:
        if intel_ggtt_invalidate or intel_vtd_drain or intel_source_audit:
            raise ValueError("Choose only the private command-memory profile")
        intel_ggtt_invalidate=True
    if intel_ggtt_invalidate:
        if intel_vtd_drain or intel_source_audit:
            raise ValueError("Choose only the combined GGTT profile")
        intel_vtd_drain=True
    if intel_vtd_drain:
        if intel_source_audit:
            raise ValueError("Choose the distinct drain or audit profile")
        intel_source_audit=True
    if intel_source_audit:
        if not laptop_probe_volume or repeat!=1 or desktop_scale!=1 or any(v for k,v in locals().copy().items() if k not in {"intel_command_ownership","intel_command_memory","intel_ggtt_invalidate","intel_source_audit","intel_vtd_drain","laptop_probe_volume","repeat","desktop_scale"}):
            raise ValueError("Source audit requires its separate automatic workspace profile")
        intel_source_engines=True
    if intel_source_engines:
        if not intel_source_audit and (not laptop_probe_volume or repeat!=1 or desktop_scale!=1 or any(v for k,v in locals().copy().items() if k not in {"intel_source_engines","laptop_probe_volume","repeat","desktop_scale"})):
            raise ValueError("Source engines require their separate automatic workspace profile")
        intel_source_requester=True
    if intel_source_requester:
        if not intel_source_engines and (not laptop_probe_volume or repeat!=1 or desktop_scale!=1 or any(v for k,v in locals().copy().items() if k not in {"intel_source_requester","laptop_probe_volume","repeat","desktop_scale"})):
            raise ValueError("Source requester requires its separate automatic workspace profile")
        intel_startup_transfer=True
    if intel_startup_transfer:
        if not intel_source_requester and (not laptop_probe_volume or repeat!=1 or desktop_scale!=1 or any(v for k,v in locals().copy().items() if k not in {"intel_startup_transfer","laptop_probe_volume","repeat","desktop_scale"})):
            raise ValueError("Startup transfer requires its separate automatic workspace profile")
        intel_startup_buffers=True
    if intel_startup_buffers:
        if not intel_startup_transfer and any(v for k,v in locals().copy().items() if k not in {"intel_startup_buffers","laptop_probe_volume","repeat","desktop_scale"}):
            raise ValueError("Startup buffers require their distinct automatic workspace profile")
        intel_startup_source=True
    if intel_startup_source:
        if not intel_startup_buffers and any(v for k,v in locals().copy().items() if k not in {"intel_startup_source","laptop_probe_volume","repeat","desktop_scale"}):
            raise ValueError("Startup source requires its own exclusive profile")
        intel_nonzero_source=True
    if intel_nonzero_source:
        if not intel_startup_source and any(v for k,v in locals().copy().items() if k not in {"intel_nonzero_source","laptop_probe_volume","repeat","desktop_scale"}):
            raise ValueError("Nonzero source requires its own exclusive profile")
        intel_nonzero_reset=True
    if intel_nonzero_reset:
        if not intel_nonzero_source and any(v for k,v in locals().copy().items() if k not in {"intel_nonzero_reset","laptop_probe_volume","repeat","desktop_scale"}):
            raise ValueError("Nonzero reset requires its own exclusive profile")
        intel_ring_entry=True
    if intel_entry_requester:
        if any(v for k,v in locals().copy().items() if k not in {"intel_entry_requester","laptop_probe_volume","repeat","desktop_scale"}):
            raise ValueError("Entry requester requires its own exclusive profile")
        intel_ring_reset=True
    if intel_ring_reset:
        if not intel_entry_requester and any(v for k,v in locals().copy().items() if k not in {"intel_ring_reset","laptop_probe_volume","repeat","desktop_scale"}):
            raise ValueError("Ring reset requires its own exclusive profile")
        intel_joint=True
    if intel_gt_bootstrap:
        if any(v for k,v in locals().copy().items() if k not in {"intel_bcs_context","intel_gt_arena","intel_gt_memory","intel_gt_range","intel_gt_primary","intel_gt_aux","intel_gt_flush","intel_gt_practical","intel_gt_seconds","intel_gt_bootstrap","laptop_probe_volume","repeat","desktop_scale"}):
            raise ValueError("Full GT bootstrap requires its own exclusive automatic workspace profile")
        intel_ring_entry=True
    if intel_ring_entry:
        if not intel_gt_bootstrap and not intel_nonzero_reset and any(v for k,v in locals().copy().items() if k not in {"intel_ring_entry","laptop_probe_volume","repeat","desktop_scale"}):
            raise ValueError("Ring entry requires its own exclusive profile")
        intel_completion_audit=True
    if intel_ring_transition:
        if any(v for k,v in locals().copy().items() if k not in {"intel_ring_transition","laptop_probe_volume","repeat","desktop_scale"}):
            raise ValueError("Ring transition requires its own exclusive profile")
        intel_completion_audit=True
    if intel_joint_admit:
        if intel_joint or intel_gpu_hold or intel_hda_shutdown:raise ValueError("Joint admission requires its own exclusive profile")
        intel_joint=True
    if intel_gpu_hold:
        intel_joint=True
    if intel_hda_shutdown:
        if intel_shutdown_trial:raise ValueError("HDA BCS shutdown requires its exclusive profile")
        intel_shutdown_trial=True
    if intel_joint:
        if intel_rehold or intel_held_interval or intel_held_reset:raise ValueError("Joint HDA/GPU requires its own exclusive profile")
        intel_rehold=True
    if intel_held_interval and intel_held_reset:raise ValueError("Select one held interval or reset profile")
    if intel_rehold:
        if intel_held_interval or intel_held_reset:raise ValueError("Rehold requires its own exclusive profile")
        intel_held_interval=True
    if intel_held_interval:intel_held_reset=True
    if sum((intel_memory_capture,intel_memory_fixture,intel_held_reset,intel_held_requester,intel_requester,intel_engine_prepare,intel_takeover_preflight,intel_bcs_shutdown_trial,intel_shutdown_trial,intel_bcs_reset_trial,intel_reset_ready_trial,intel_completion_audit,intel_reader_audit,intel_hda_lease_trial,intel_hda_owner_trial,intel_hda_capture,intel_blitter_trial,intel_engine_capture,intel_wake_trial,intel_gt_firmware_capture,intel_gt_preflight_capture,intel_handoff_capture,intel_window_capture,intel_cache_capture,intel_dma_capture,intel_display_capture,intel_backing_capture,intel_lifetime_capture,intel_lifetime_fixture))>1:raise ValueError("Select only one Intel observation profile")

    if desktop_capture_write_timing and not (desktop_audio_io_test and desktop_volume and desktop_battery and desktop_services):
        raise ValueError("Capture write timing requires the automatic combined desktop audio/disk profile")
    if audio_listen:
        allowed={"audio_listen","laptop_probe_volume","repeat","desktop_scale"}
        if not laptop_probe_volume or repeat!=1 or desktop_scale!=1 or any(v for k,v in locals().copy().items() if k not in allowed and k!="allowed"):
            raise ValueError("Audio listening requires its own automatic workspace profile")
    if haswell_register_sample and (haswell_read_qualification or haswell_window or not haswell_ecam_boot or hold_on_failure):
        raise ValueError("register sampler requires a separate explicit ECAM profile and automatic return")
    if haswell_read_qualification and (haswell_window or not haswell_ecam_boot or hold_on_failure):
        raise ValueError("two-pass qualification requires separate explicit ECAM profile and automatic return")
    if wifi_early5_timing is not None and (wifi_early5_timing not in ("early", "late") or not wifi_early5):
        raise ValueError("RX timing comparison requires explicit early-RX owner and early/late arm")
    if wifi_early5 and (not wifi_cal5 or not startup_journal or hold_on_failure or wifi_desktop_trial or any((wifi_discovery5,wifi_power5,wifi_handoff5,wifi_peer5,wifi_tx5_owner,wifi_join5,wifi_eapol5,wifi_wpa5,wifi_data5,wifi_provider5,wifi_reuse5,wifi_nop5,wifi_stream5,wifi_stream5_dhcp,wifi_stack5,wifi_cal5_cleanup,wifi_http5,wifi_reconnect5,wifi_reconnect5_journal,wifi_reconnect5_http)) or wifi_wpa5_pmk is not None):
        raise ValueError("Early RX requires separate automatic journaled calibration without network or credentials")
    if wifi_first_auth5 and not wifi_survey5:
        raise ValueError("First AUTH trace requires the full survey HTTP profile")
    if wifi_survey5 and not (wifi_cal5_prime and (wifi_reconnect5_http or wifi_desktop_owner)):
        raise ValueError("Discovery continuation requires the primed journaled HTTP reconnect profile")
    if wifi_cal5_prime and not (wifi_reconnect5_http or wifi_desktop_owner):
        raise ValueError("Calibration priming requires the journaled HTTP reconnect profile")
    if wifi_reconnect5_http and not (wifi_reconnect5_journal and startup_journal and wifi_reconnect5):
        raise ValueError("HTTP reconnect requires explicit journaled two-connection stage")
    if wifi_reconnect5_journal and not (startup_journal and wifi_reconnect5):
        raise ValueError("Journaled reconnect requires its descriptor and complete reconnect profile")
    if (rtl8188cu_ip or rtl8188cu_desktop) and rtl8188cu_wpa2 is None:
        raise ValueError("RTL8188CU data requires the private station credential")
    if rtl8188cu_ip and rtl8188cu_desktop:
        raise ValueError("Choose the RTL8188CU IP probe or desktop connection trial")
    if rtl8188cu_wpa2 is not None and rtl8188cu_passive is None:
        raise ValueError("RTL8188CUS WPA2 requires the accepted passive radio profile")
    if rtl8188cu_passive is not None and rtl8188cu_firmware is None:
        raise ValueError("RTL8188CUS passive capture requires the pinned firmware")
    if rtl8188cu_identity or rtl8188cu_firmware is not None:
        if rtl8188cu_identity and rtl8188cu_firmware is not None:
            raise ValueError("Choose one RTL8188CUS profile")
        allowed = {"rtl8188cu_identity", "rtl8188cu_firmware", "rtl8188cu_passive", "rtl8188cu_wpa2", "rtl8188cu_ip", "rtl8188cu_desktop", "laptop_probe_volume", "startup_journal",
                   "repeat", "desktop_scale"}
        if not laptop_probe_volume or not startup_journal or repeat != 1 or desktop_scale != 1 or any(
                value for key, value in locals().copy().items() if key not in allowed and key != "allowed"):
            raise ValueError("RTL8188CU identity requires a separate automatic profile with a bound startup journal")
    if sum((rtl8822bu_auto, rtl8822bu_desktop, rtl8822bu_replug, rtl8822bu_replug_check)) > 1:
        raise ValueError("Choose one Netgear desktop trial")
    if (rtl8822bu_desktop or rtl8822bu_auto or rtl8822bu_replug or rtl8822bu_replug_check) and rtl8822bu_wpa2 is None:
        raise ValueError("Netgear desktop trial requires the private station record")
    if rtl8822bu_wpa2 is not None and not rtl8822bu_passive:
        raise ValueError("RTL8822BU WPA2 requires the passive receive profile")
    if rtl8822bu_passive and rtl8822bu_phy is None:
        raise ValueError("RTL8822BU passive capture requires its pinned PHY profile")
    if rtl8822bu_phy is not None and (rtl8822bu_board or rtl8822bu_firmware is None):
        raise ValueError("RTL8822BU PHY capture requires the pinned firmware and a separate profile")
    if rtl8822bu_board and rtl8822bu_firmware is None:
        raise ValueError("RTL8822BU board capture requires the pinned firmware")
    if rtl8822bu_identity or rtl8822bu_firmware is not None:
        if rtl8822bu_identity and rtl8822bu_firmware is not None:
            raise ValueError("Choose one RTL8822BU profile")
        allowed = {"rtl8822bu_identity", "rtl8822bu_firmware", "rtl8822bu_board", "rtl8822bu_phy", "rtl8822bu_passive", "rtl8822bu_wpa2", "rtl8822bu_desktop", "rtl8822bu_auto", "rtl8822bu_replug", "rtl8822bu_replug_check", "laptop_probe_volume", "startup_journal", "repeat", "desktop_scale"}
        if not laptop_probe_volume or not startup_journal or repeat != 1 or desktop_scale != 1 or any(
                value for key, value in locals().copy().items() if key not in allowed and key != "allowed"):
            raise ValueError("RTL8822BU capture requires a separate automatic profile with a bound startup journal")
    if startup_journal and not (wifi_reconnect5 or wifi_early5 or wifi_desktop_owner or rtl8822bu_identity or rtl8822bu_firmware is not None or rtl8188cu_identity or rtl8188cu_firmware is not None):
        raise ValueError("Startup journal requires the explicit reconnect startup diagnostic")
    if wifi_reconnect5 and (not wifi_stack5 or not wifi_cal5_cleanup or wifi_http5 or wifi_stream5_dhcp or hold_on_failure or wifi_desktop_trial):
        raise ValueError("Reconnect requires the separate automatic cleanup stack profile without HTTP or DHCP-stream mode")
    if wifi_desktop_auto_http and not wifi_desktop_reconnect:
        raise ValueError("Automatic Edimax HTTP requires desktop reconnect")
    if wifi_desktop_reconnect and not wifi_desktop_owner:
        raise ValueError("Desktop reconnect requires the primed desktop owner")
    if wifi_desktop_active_remove and (not wifi_desktop_owner or wifi_desktop_reconnect or wifi_desktop_reattach):
        raise ValueError("Active Wi-Fi removal requires the single-connection desktop profile")
    if wifi_desktop_replug and not wifi_desktop_reattach:
        raise ValueError("Wi-Fi reload after replug requires the USB reattachment profile")
    if wifi_desktop_reattach and (not wifi_desktop_owner or wifi_desktop_reconnect):
        raise ValueError("Desktop USB reattachment requires the primed single-connection desktop owner")
    if wifi_desktop_owner and (not (wifi_stack5 and wifi_cal5_cleanup and wifi_cal5_prime and
            wifi_survey5 and wifi_first_auth5 and startup_journal) or wifi_http5 or
            wifi_reconnect5 or wifi_desktop_trial or hold_on_failure or not wifi_firmware_package or not laptop_probe_volume):
        raise ValueError("Desktop Wi-Fi owner requires the automatic cleanup stack workspace profile")
    if wifi_http5 and (not wifi_cal5_cleanup or not wifi_stack5):raise ValueError("Native HTTP requires the complete cleanup production stack profile")
    if wifi_cal5_cleanup and not wifi_stack5:raise ValueError("Cleanup RX requires the separate production stack profile")
    if wifi_stack5 and (not wifi_stream5 or wifi_stream5_dhcp):raise ValueError("Production stack probe requires its separate encrypted-stream parent")
    if wifi_stream5_dhcp and not wifi_stream5:raise ValueError("DHCP retry requires explicit encrypted-stream parent")
    if wifi_stream5 and (not wifi_eapol5 or not wifi_wpa5_pmk or hold_on_failure or wifi_desktop_trial or wifi_wpa5 or wifi_data5 or wifi_provider5 or wifi_reuse5 or wifi_nop5):
        raise ValueError("Encrypted stream requires automatic EAPOL parent,private PMK and its separate owner without legacy WPA/data/provider/reuse/NoOp")
    if wifi_nop5 and (not wifi_tx5_owner or hold_on_failure or wifi_desktop_trial or wifi_join5 or wifi_eapol5 or wifi_wpa5 or wifi_data5 or wifi_provider5 or wifi_reuse5 or wifi_stream5 or wifi_wpa5_pmk is not None):
        raise ValueError("Controller NoOp fence requires automatic tx5-owner parent without live management,keys,data or private PMK")
    if wifi_reuse5 and not wifi_provider5:raise ValueError("page reuse requires explicit provider5 parent")
    if wifi_provider5 and not wifi_data5:raise ValueError("provider handoff requires explicit data5 parent")
    if wifi_data5 and not wifi_wpa5:raise ValueError("encrypted data requires explicit WPA5 parent")
    if wifi_wpa5 and (not wifi_eapol5 or hold_on_failure or not wifi_wpa5_pmk):
        raise ValueError("WPA5 requires explicit EAPOL parent,private PMK and automatic return")
    if wifi_wpa5_pmk and not (wifi_wpa5 or wifi_stream5):raise ValueError("private PMK requires explicit WPA5 or encrypted-stream profile")
    if haswell_window and (not haswell_ecam_boot or hold_on_failure):
        raise ValueError("window-only profile requires explicit ECAM and automatic return")
    if haswell_ecam_boot and (not haswell_alias_preinit or hold_on_failure):
        raise ValueError("ECAM boot requires the complete pre-init profile and automatic return")
    if haswell_alias_preinit and not haswell_alias_context:
        raise ValueError("Pre-init alias context requires the explicit alias profile")
    if haswell_alias_context and not (haswell_cache_context and haswell_firmware_capture):
        raise ValueError("Alias/NX context requires the explicit firmware and cache context profile")
    if haswell_cache_context and not haswell_firmware_capture:
        raise ValueError("Cache context requires the dedicated firmware profile")
    if haswell_firmware_capture:
        allowed={"haswell_register_sample","haswell_read_qualification","haswell_window","haswell_ecam_boot","haswell_alias_preinit","haswell_alias_context","haswell_cache_context","haswell_firmware_capture","laptop_probe_volume","hold_on_failure","repeat","desktop_scale"}
        if not laptop_probe_volume or repeat!=1 or desktop_scale!=1 or any(v for k,v in locals().copy().items() if k not in allowed and k!="allowed"):
            raise ValueError("Haswell firmware capture requires its own explicit workspace profile")
    if haswell_home and not haswell_sustained:
        raise ValueError("Air Home requires the sustained services profile")
    if haswell_sustained and not haswell_drag:
        raise ValueError("Sustained services require the attended drag profile")
    if haswell_drag and not haswell_desktop:
        raise ValueError("Air trackpad drag requires the desktop trial")
    if haswell_stationary is not False and haswell_stationary is not True and haswell_stationary != "three":
        raise ValueError("Invalid stationary cycle selection")
    if haswell_stationary and not haswell_flip_once:
        raise ValueError("Stationary cycle requires the single flip profile")
    if sum((haswell_desktop,haswell_motion,haswell_flip_once))>1:
        raise ValueError("Air desktop, motion and single flip are separate trials")
    if (haswell_desktop or haswell_motion or haswell_flip_once) and not haswell_rehearse:
        raise ValueError("Air flip requires explicit mapping rehearsal")
    if haswell_rehearse and not haswell_park_once:
        raise ValueError("Air mapping rehearsal requires explicit idle BCS disable")
    if haswell_park_once and not haswell_wake_once:
        raise ValueError("Air BCS trial requires explicit temporary wake")
    if haswell_wake_once and (not haswell_opregion or hold_on_failure):
        raise ValueError("Air wake requires full firmware preflight and automatic return")
    if haswell_opregion and not haswell_gt:
        raise ValueError("Haswell OpRegion observation requires GT preflight")
    if haswell_gt and not haswell_flush:
        raise ValueError("Haswell GT preflight requires the CPU timing profile")
    if haswell_flush and not haswell_copy:
        raise ValueError("Haswell private cache timing requires the CPU copy profile")
    if haswell_copy and not haswell_ram:
        raise ValueError("Haswell CPU copy requires allocator inspection")
    if haswell_ram and not haswell_physical:
        raise ValueError("Haswell allocator inspection requires the full physical survey")
    if haswell_physical and not haswell_route:
        raise ValueError("Haswell physical survey requires the paired display route")
    if haswell_route and not haswell_table:
        raise ValueError("Haswell route capture requires the full table survey")
    if haswell_table and not haswell_slots:
        raise ValueError("Haswell table survey requires the two-slot comparison")
    if haswell_slots and (not haswell_linux_fences or hold_on_failure):
        raise ValueError("Haswell slot survey requires Linux-model fences and automatic return")
    if haswell_linux_fences and not haswell_tilectl:
        raise ValueError("Linux-model fences require the explicit TILECTL Haswell profile")
    if haswell_tilectl and not haswell_backing_capture:
        raise ValueError("TILECTL requires the dedicated Haswell backing capture")
    if intel_memory_capture or intel_memory_fixture or intel_held_reset or intel_held_requester or intel_requester or intel_engine_prepare or intel_takeover_preflight or intel_bcs_shutdown_trial or intel_shutdown_trial or intel_bcs_reset_trial or intel_reset_ready_trial or intel_completion_audit or intel_reader_audit or intel_hda_lease_trial or intel_hda_owner_trial or intel_hda_capture or intel_blitter_trial or intel_engine_capture or intel_wake_trial or intel_gt_firmware_capture or intel_gt_preflight_capture or intel_handoff_capture or intel_window_capture or intel_cache_capture or intel_dma_capture or intel_display_capture or intel_backing_capture or intel_lifetime_capture or intel_lifetime_fixture:
        allowed={"intel_stolen_capture","intel_bcs_context","intel_gt_arena","intel_gt_memory","intel_gt_range","intel_gt_primary","intel_gt_aux","intel_gt_flush","intel_gt_practical","intel_gt_seconds","intel_gt_bootstrap","intel_command_ownership","intel_command_memory","intel_ggtt_invalidate","intel_source_audit","intel_vtd_drain","intel_source_engines","intel_source_requester","intel_startup_transfer","intel_startup_buffers","intel_startup_source","intel_nonzero_source","intel_nonzero_reset","intel_entry_requester","intel_ring_reset","intel_ring_entry","intel_ring_transition","intel_joint_admit","intel_hda_shutdown","intel_gpu_hold","intel_joint","intel_rehold","intel_held_interval","intel_memory_capture","intel_memory_fixture","intel_held_reset","intel_held_requester","intel_requester","intel_engine_prepare","intel_takeover_preflight","intel_bcs_shutdown_trial","intel_shutdown_trial","intel_bcs_reset_trial","intel_reset_ready_trial","intel_completion_audit","intel_reader_audit","intel_hda_lease_trial","intel_hda_owner_trial","intel_hda_capture","intel_blitter_trial","intel_engine_capture","intel_wake_trial","intel_gt_firmware_capture","intel_gt_preflight_capture","intel_handoff_capture","intel_window_capture","intel_cache_capture","intel_dma_capture","intel_display_capture","intel_backing_capture","intel_lifetime_capture","intel_lifetime_fixture","laptop_probe_volume","repeat","desktop_scale"}
        if not laptop_probe_volume or repeat!=1 or desktop_scale!=1 or any(v for k,v in locals().copy().items() if k not in allowed and k!="allowed"):
            raise ValueError("Intel display observation requires its own unattended workspace profile")
    if haswell_backing_capture:
        allowed={"haswell_home","haswell_sustained","haswell_drag","haswell_desktop","haswell_motion","haswell_flip_once","haswell_stationary","haswell_rehearse","haswell_park_once","haswell_wake_once","haswell_opregion","haswell_gt","haswell_flush","haswell_copy","haswell_ram","haswell_physical","haswell_route","haswell_table","haswell_slots","haswell_linux_fences","haswell_tilectl","haswell_backing_capture","laptop_probe_volume","hold_on_failure","repeat","desktop_scale"}
        if not laptop_probe_volume or repeat!=1 or desktop_scale!=1 or any(v for k,v in locals().copy().items() if k not in allowed and k!="allowed"):
            raise ValueError("Haswell backing capture requires its own explicit workspace profile")
    if ap_platform_audit and not ap_package_audit:
        raise ValueError("Platform audit requires explicit package audit")
    if ap_package_audit and not ap_coordinated_c3:
        raise ValueError("Package audit requires explicit coordinated C3")
    if ap_coordinated_c3:
        allowed={"ap_platform_audit","ap_package_audit","ap_coordinated_c3","laptop_probe_volume","cpu_load_capture","hold_on_failure","repeat","desktop_scale"}
        if not laptop_probe_volume or not cpu_load_capture or repeat!=1 or desktop_scale!=1 or any(v for k,v in locals().copy().items() if k not in allowed and k!="allowed"):
            raise ValueError("Coordinated C3 requires its own explicit CPU-load workspace profile")
    if air72_peer_idle:
        if (air_desktop_host() != AIR_HOME or
                (laptop_probe_volume or "").replace("-", "").lower() != "0ef50236" or
                repeat != 1 or desktop_scale != 1 or any(v for k,v in locals().copy().items()
                if k not in {"air72_peer_idle", "laptop_probe_volume", "repeat", "desktop_scale"})):
            raise ValueError("Secondary idle requires a separate returning MacBookAir7,2 workspace profile")
    if ap_ownership_test or ap_timer_test:
        if ap_timer_test and (ap_ownership_test or hold_on_failure or
                              (laptop_probe_volume or "").replace("-", "").lower() != "6ada85bb"):
            raise ValueError("Air7,1 timer requires its own returning workspace profile")
        allowed={"ap_ownership_test","ap_timer_test","laptop_probe_volume","hold_on_failure","repeat","desktop_scale"}
        if not laptop_probe_volume or repeat!=1 or desktop_scale!=1 or any(v for k,v in locals().copy().items() if k not in allowed and k!="allowed"):
            raise ValueError("AP ownership requires its own explicit workspace profile")
    if mwait_deep_test and mwait_wakeup_test:
        raise ValueError("Select one MWAIT trial")
    if (mwait_wakeup_test or mwait_deep_test) and not cpu_load_capture:
        raise ValueError("MWAIT wakeup trial requires the explicit CPU-load capture")
    if air71_keylight or air71_keylight_range:
        allowed={"desktop_volume","desktop_battery","desktop_services","air71_keylight","air71_keylight_range","repeat","desktop_scale"}
        if (not desktop_volume or not desktop_battery or not desktop_services or repeat!=1 or desktop_scale!=1
            or any(v for k,v in locals().copy().items() if k not in allowed and k!="allowed")
            or (air71_keylight and air71_keylight_range) or air_desktop_host()!=AIR71_HOME):
            raise ValueError("Keyboard light requires ordinary Air7,1 Home with battery and services")
    if desktop_navigation_trial:
        allowed={"desktop_volume","desktop_battery","desktop_services","desktop_navigation_trial","repeat","desktop_scale"}
        if not desktop_volume or not desktop_battery or not desktop_services or repeat!=1 or desktop_scale!=1 or any(v for k,v in locals().copy().items() if k not in allowed and k!="allowed"):
            raise ValueError("Navigation trial requires its own combined Air7,2 desktop profile")
    if desktop_lifecycle_trial:
        allowed={"desktop_volume","desktop_battery","desktop_services","desktop_lifecycle_trial","repeat","desktop_scale"}
        if not desktop_volume or not desktop_battery or not desktop_services or repeat!=1 or desktop_scale!=1 or any(v for k,v in locals().copy().items() if k not in allowed and k!="allowed"):
            raise ValueError("Lifecycle trial requires its own combined Air7,2 desktop profile")
    if desktop_capacity_test:
        allowed={"desktop_volume","desktop_battery","desktop_services","desktop_capacity_test","repeat","desktop_scale"}
        if not desktop_volume or not desktop_battery or not desktop_services or repeat!=1 or desktop_scale!=1 or any(v for k,v in locals().copy().items() if k not in allowed and k!="allowed"):
            raise ValueError("Capacity diagnostic requires its own combined Air7,2 desktop profile")
    if posix_capture:
        allowed={"laptop_probe_volume", "posix_capture", "repeat", "desktop_scale"}
        if not laptop_probe_volume or repeat!=1 or desktop_scale!=1 or any(v for k,v in locals().copy().items() if k not in allowed and k!="allowed"):
            raise ValueError("POSIX capture requires its own automatic laptop probe profile")
    if (wifi_capture or wifi_calibration) and hold_on_failure:
        raise ValueError("Wi-Fi capture requires automatic return")
    if storage_wait_capture:
        allowed={"laptop_probe_volume", "storage_wait_capture", "repeat", "desktop_scale"}
        if not laptop_probe_volume or repeat!=1 or desktop_scale!=1 or any(v for k,v in locals().copy().items() if k not in allowed and k!="allowed"):
            raise ValueError("Storage wait comparison requires its own automatic laptop probe profile")
    if any((desktop_power_test,desktop_audio_io_attended,desktop_audio_io_test,desktop_reopen_test)):
        allowed={"desktop_volume","desktop_battery","desktop_services","desktop_power_test",
                 "desktop_audio_io_attended","desktop_audio_io_test","desktop_reopen_test","desktop_capture_write_timing",
                 "battery_air61","repeat","desktop_scale"}
        if (not desktop_volume or not desktop_battery or not desktop_services or repeat!=1 or desktop_scale!=1
            or sum(map(bool,(desktop_power_test,desktop_audio_io_attended,desktop_audio_io_test,desktop_reopen_test)))!=1
            or any(v for k,v in locals().copy().items() if k not in allowed and k!="allowed")):
            raise ValueError("Desktop diagnostic requires its own unscaled combined Air battery profile")
    if battery_home_work and not battery_air61:raise ValueError("Attended Home work currently requires Air6,1 profile")
    if battery_air61 and desktop_battery:
        allowed={"desktop_volume", "desktop_battery", "desktop_services", "desktop_reopen_test", "desktop_audio_io_test", "desktop_audio_io_attended", "desktop_power_test", "desktop_capture_write_timing", "battery_air61", "repeat", "desktop_scale"}
        if not desktop_volume or repeat!=1 or desktop_scale!=1 or any(v for k,v in locals().copy().items() if k not in allowed and k!="allowed"):
            raise ValueError("Air6,1 ordinary battery requires its own unscaled desktop profile")
    elif battery_air61:
        allowed={"laptop_probe_volume", "battery_air61", "battery_smbus", "battery_transitions", "battery_smbus_files", "battery_home", "battery_home_session", "battery_home_desktop", "battery_home_transitions", "battery_home_work", "repeat", "desktop_scale"}
        if not laptop_probe_volume or repeat!=1 or desktop_scale!=1 or any(v for k,v in locals().copy().items() if k not in allowed and k!="allowed"):
            raise ValueError("Air6,1 battery requires its own automatic sampling or bounded SMBus profile")
    if battery_capture in ("air71", "air71-smbus", "air71-ac", "air71-monitor", "air71-home-ac"):
        allowed={"laptop_probe_volume","battery_capture","repeat","desktop_scale"}
        if not laptop_probe_volume or repeat!=1 or desktop_scale!=1 or any(v for k,v in locals().copy().items() if k not in allowed and k!="allowed"):
            raise ValueError("Air7,1 requires an isolated automatic battery capture")
    if battery_preflight:
        if battery_preflight not in (True, "air71") or (battery_preflight == "air71" and hold_on_failure):
            raise ValueError("Unknown preflight or missing Air7,1 automatic return")
        allowed={"laptop_probe_volume", "battery_preflight", "hold_on_failure", "repeat", "desktop_scale"}
        if not laptop_probe_volume or repeat!=1 or desktop_scale!=1 or any(v for k,v in locals().copy().items() if k not in allowed and k!="allowed"):
            raise ValueError("Battery preflight requires its own unscaled laptop-probe profile")
    if (battery_usb_read or battery_usb_write or battery_filesystem or battery_desktop or battery_text or battery_load or battery_app_files or battery_controls or battery_query or battery_smbus or battery_smbus_files or battery_home or battery_home_session or battery_home_desktop or battery_home_transitions or battery_home_work) and hold_on_failure:
        raise ValueError("USB overlap requires automatic checkpoint/return")
    if hold_on_failure and laptop_probe_volume is None:
        raise ValueError("Hold-on-failure requires a laptop probe profile")
    if battery_transitions and battery_capture:
        raise ValueError("Battery sample and transition captures are separate profiles")
    if desktop_device_checks and (desktop_volume is None or desktop_scale != 1 or any((desktop_basic, desktop_battery, desktop_services, desktop_brightness, desktop_audio, desktop_sensors, desktop_network))):
        raise ValueError("Device checks require their own unscaled desktop volume profile")
    if desktop_services and not desktop_battery:
        raise ValueError("Laptop services require the explicit ordinary battery desktop profile")
    if desktop_battery and (desktop_volume is None or desktop_basic or desktop_scale != 1 or desktop_brightness or desktop_audio or desktop_sensors or desktop_network):
        raise ValueError("Battery desktop requires its own unscaled Home profile")
    if desktop_basic and (desktop_volume is None or desktop_scale != 1 or desktop_network):
        raise ValueError("Basic desktop requires an unscaled volume; only explicit brightness/audio/sensors are optional")
    if desktop_network and not desktop_sensors:
        raise ValueError("desktop network requires the scaled sensor/audio profile")
    telemetry_only = desktop_basic and desktop_sensors and not (desktop_audio or desktop_brightness)
    if desktop_sensors and not desktop_audio and not telemetry_only:
        raise ValueError("desktop sensors require the explicit audio/brightness profile")
    if desktop_audio and not desktop_brightness:
        raise ValueError("desktop audio requires explicit brightness profile")
    if desktop_brightness and ((desktop_scale!=2 and not desktop_basic) or desktop_volume is None):
        raise ValueError("desktop brightness requires a scaled desktop volume")
    if desktop_scale not in (1,2) or (desktop_scale!=1 and desktop_volume is None):
        raise ValueError("Desktop scale requires desktop volume and scale 1 or 2")
    if power_telemetry and not desktop_idle_capture:
        raise ValueError("Power telemetry requires the explicit desktop idle capture")
    if wifi_eapol5 and (not wifi_join5 or hold_on_failure or wifi_desktop_trial):raise ValueError("5GHz M1 capture requires automatic complete live management parent")
    if wifi_join5 and (not wifi_tx5_owner or hold_on_failure or wifi_desktop_trial):raise ValueError("5GHz live management requires automatic complete empty data OUT parent")
    if wifi_tx5_owner and (not wifi_peer5 or hold_on_failure or wifi_desktop_trial):raise ValueError("5GHz empty data OUT ownership requires automatic complete private peer parent")
    if wifi_peer5 and (not wifi_handoff5 or hold_on_failure or wifi_desktop_trial):raise ValueError("5GHz private peer binding requires automatic complete handoff parent")
    if wifi_handoff5 and (not wifi_power5 or hold_on_failure or wifi_desktop_trial):raise ValueError("5GHz handoff requires automatic complete power parent")
    if wifi_power5 and (not wifi_discovery5 or hold_on_failure or wifi_desktop_trial):raise ValueError("5GHz power requires automatic complete discovery parent")
    if wifi_discovery5 and (not wifi_cal5 or hold_on_failure or wifi_desktop_trial):raise ValueError("5GHz discovery requires automatic calibration parent")
    if wifi_cal5 and (not wifi_channel_vco5 or hold_on_failure):raise ValueError("5GHz calibration requires automatic selected VCO parent")
    if wifi_channel_vco5 and (not wifi_vco5 or hold_on_failure):raise ValueError("Channel VCO requires automatic common VCO parent")
    if wifi_vco5 and (not wifi_dac5 or hold_on_failure):raise ValueError("Common VCO requires automatic common DAC profile")
    if wifi_dac5 and (not wifi_trim5_channel or hold_on_failure):raise ValueError("Common DAC requires automatic fresh trim/held channel profile")
    if wifi_trim5_channel and (not wifi_held_channel or hold_on_failure):raise ValueError("Fresh trim lifetime requires automatic held-channel profile")
    if wifi_held_channel and (not wifi_bbp5_cycle or hold_on_failure):raise ValueError("Held channel requires automatic BBP5 profile")
    if wifi_bbp5_cycle and (not wifi_pa5_cycle or hold_on_failure):raise ValueError("BBP5 restoration requires automatic PA5 profile")
    if wifi_pa5_cycle and (not wifi_frontend or hold_on_failure):raise ValueError("PA5 restoration requires automatic frontend profile")
    if wifi_frontend and (not wifi_a20_cycle or wifi_a20_inventory or not wifi_5ghz_channel or not wifi_5ghz_band or not wifi_5ghz_prereq or hold_on_failure):raise ValueError("Frontend inventory requires automatic integrated A20 profile")
    if wifi_a20_cycle and (wifi_a20_inventory or not wifi_5ghz_channel or not wifi_5ghz_band or not wifi_5ghz_prereq or hold_on_failure):raise ValueError("A20 restoration requires automatic5GHz channel profile without inventory-only mode")
    if wifi_a20_inventory and (not wifi_5ghz_channel or not wifi_5ghz_band or not wifi_5ghz_prereq or hold_on_failure):raise ValueError("A20 inventory requires automatic5GHz channel profile")
    if wifi_5ghz_channel and (not wifi_5ghz_band or not wifi_5ghz_prereq or hold_on_failure):
        raise ValueError("5GHz channel161 restoration requires automatic band/prerequisite profile")
    if wifi_5ghz_band and (not wifi_5ghz_prereq or hold_on_failure):
        raise ValueError("5GHz band restoration requires automatic prerequisite inventory")
    if wifi_5ghz_prereq:
        allowed=set("mac_startup mcu_probe radio_reset write_probe pair_probe timing_probe mac_basics mac_format bbp_ready bbp_core bbp_front bbp_agc bbp_batch compact agc_more agc_next agc_tail rxc_start rxc_tail txbe_start bbp_table mac_route mac_policy mac_policy_validate mac_protect mac_contention mac_txsw mac_beacon mac_vht mac_buffer mac_fce_observe mac_fce_validate mac_ampdu bbp_after_mac bbp_switch dcoc skey wcid mac_tail mac_fixed efuse_map mac_address mac_address_validate mac_board ant_snapshot ant_init rf_probe rf_table rf_bank5 rf_bank6 rf_vga firmware_package 5ghz_prereq 5ghz_band 5ghz_channel a20_inventory a20_cycle frontend pa5_cycle bbp5_cycle held_channel trim5_channel dac5 vco5 channel_vco5 cal5 discovery5 power5 handoff5 peer5 tx5_owner join5 eapol5 wpa5 wpa5_pmk data5 provider5 reuse5 nop5 stream5 stream5_dhcp stack5 cal5_cleanup http5 reconnect5 reconnect5_journal reconnect5_http early5 early5_timing cal5_prime survey5 first_auth5 desktop_owner desktop_reconnect desktop_auto_http desktop_reattach desktop_replug desktop_active_remove".split())
        if hold_on_failure or not wifi_rf_vga or not wifi_firmware_package or any(v for k,v in locals().copy().items() if k.startswith("wifi_") and k[5:] not in allowed):
            raise ValueError("5GHz prerequisite inventory requires only the complete VGA firmware chain and automatic return")
    if wifi_channel_diagnosis and (not wifi_desktop_empty or hold_on_failure):raise ValueError("Channel diagnosis requires complete automatic empty-cache profile")
    if wifi_desktop_empty and (not wifi_desktop_input or hold_on_failure):raise ValueError("Empty-result Wi-Fi desktop requires input-enabled isolated attended profile")
    if wifi_desktop_input and (not wifi_log_isolation or hold_on_failure):raise ValueError("Wi-Fi input trial requires isolated attended profile")
    if wifi_log_isolation and (not wifi_desktop_trial or hold_on_failure):raise ValueError("Isolated Wi-Fi logging requires automatic attended scan")
    if wifi_desktop_trial and (not wifi_scan_batch or hold_on_failure):raise ValueError("Wi-Fi desktop trial requires automatic full scan-batch profile")
    if wifi_scan_batch and (not wifi_scan_retry or hold_on_failure or mwait_wakeup_test or mwait_deep_test): raise ValueError("Scan batch requires automatic full scan-retry profile")
    if wifi_scan_retry and (not wifi_scan or hold_on_failure): raise ValueError("Scan retry requires automatic full scan profile")
    if wifi_scan and (not wifi_channel_receive or hold_on_failure): raise ValueError("Passive scan requires automatic full channel-receive profile")
    if wifi_channel_receive and (not wifi_channel_tune or hold_on_failure): raise ValueError("Channel receive requires automatic full channel-tune profile")
    if wifi_channel_tune and (not wifi_discovery or wifi_channel_preview or hold_on_failure): raise ValueError("Channel tune requires its own automatic full discovery profile")
    if wifi_channel_preview and (not wifi_discovery or hold_on_failure): raise ValueError("Channel preview requires automatic full discovery profile")
    if wifi_discovery and (not wifi_window_long or hold_on_failure): raise ValueError("Discovery requires automatic long-window profile and whole prior proof")
    if wifi_window_long and not wifi_window: raise ValueError("Long receive window requires --wifi-window and whole power-on proof")
    if wifi_window and (not wifi_poweron or wifi_passive): raise ValueError("Receive window requires whole power-on proof and excludes single passive profile")
    if wifi_passive and not wifi_poweron: raise ValueError("Passive receive requires whole power-on calibration and MAC/RX proof")
    if wifi_poweron and not wifi_cal_probe: raise ValueError("Power-on calibration requires full register probe and MAC/RX proof")
    if wifi_cal_probe and not wifi_mac_cycle: raise ValueError("Calibration register probe requires whole MAC cycle proof")
    if wifi_mac_cycle and not wifi_rx_lifecycle: raise ValueError("MAC cycle requires whole retained RX lifecycle proof")
    if wifi_rx_lifecycle and not wifi_agc_state: raise ValueError("RX lifecycle requires whole AGC software-state proof")
    if wifi_agc_state and not wifi_post_vco: raise ValueError("AGC state requires whole post-channel VCO proof")
    if wifi_post_vco and not wifi_channel_bbp: raise ValueError("post-tune VCO requires full channel1 BBP proof")
    if wifi_channel_bbp and not wifi_gain: raise ValueError("channel BBP setup requires full RX gain proof")
    if wifi_gain and not wifi_post: raise ValueError("RX gain capture requires full post-tune proof")
    if wifi_post and not wifi_synth1: raise ValueError("Post-tune tail requires exact fixed channel1 synthesizer proof")
    if wifi_synth1 and not wifi_band2g: raise ValueError("Fixed channel1 synthesizer requires exact band setup")
    if wifi_band2g and not wifi_channel_probe: raise ValueError("2GHz band setup requires exact captured channel prerequisites")
    if wifi_channel_probe and not wifi_bbp20: raise ValueError("Channel prerequisite reads require BBP20 layout")
    if wifi_bbp20 and not wifi_bw_observe: raise ValueError("BBP20 layout requires fixed bandwidth response")
    if wifi_bw_observe and not wifi_usb_cycle: raise ValueError("Bandwidth observation requires USB cycle setup")
    if wifi_usb_cycle and not wifi_vco_ready: raise ValueError("USB cycle setup requires early-clear-aware inventory")
    if wifi_vco_ready and not wifi_channel_observe: raise ValueError("VCO timing variant requires separate IBI9 observation")
    if wifi_channel_observe and not wifi_channel_state: raise ValueError("IBI9 observation requires channel prerequisite inventory")
    if wifi_channel_state and not wifi_path: raise ValueError("Channel prerequisite inventory requires exact path setup")
    if wifi_path and not wifi_rf_wait: raise ValueError("One-chain path setup requires exact delayed VCO observation")
    if wifi_rf_wait and not wifi_rf_cal: raise ValueError("Delayed VCO observation requires exact DAC/VCO initiation")
    if wifi_rf_cal and not wifi_rf_trim: raise ValueError("RF DAC/VCO requires exact fresh trim observation")
    if wifi_rf_trim and not wifi_rf_g20: raise ValueError("RF trim observation requires exact G20 observation")
    if wifi_rf_g20 and not wifi_rf_vga: raise ValueError("RF G20 observation requires exact VGA observation")
    if wifi_rf_vga and not wifi_rf_bank6: raise ValueError("RF VGA observation requires exact bank6 observation")
    if wifi_rf_bank6 and not wifi_rf_bank5: raise ValueError("RF bank6 observation requires exact bank5 observation")
    if wifi_rf_bank5 and not wifi_rf_table: raise ValueError("RF bank5 observation requires central RF table observation")
    if wifi_rf_table and (not wifi_rf_probe or any((wifi_rf_central,wifi_rf_six,wifi_rf_csr,wifi_rf_write,wifi_rf_state))): raise ValueError("RF table observation requires RF probe and excludes prior central comparison modes")
    if wifi_rf_state and not wifi_rf_write: raise ValueError("RF state requires direct RF write comparison")
    if wifi_rf_write and not wifi_rf_csr: raise ValueError("RF direct write requires RF CSR comparison")
    if wifi_rf_csr and not wifi_rf_six: raise ValueError("RF CSR comparison requires RF six observation")
    if wifi_rf_six and not wifi_rf_central: raise ValueError("RF six observation requires central RF initialization")
    if wifi_rf_central and not wifi_rf_probe: raise ValueError("Central RF initialization requires RF read probe")
    if wifi_rf_probe and not wifi_ant_init: raise ValueError("RF read probe requires antenna initialization")
    if wifi_ant_init and not wifi_ant_snapshot: raise ValueError("Antenna initialization requires antenna snapshot")
    if wifi_ant_snapshot and not wifi_mac_board: raise ValueError("Antenna snapshot requires board prerequisites")
    if wifi_mac_board and not wifi_mac_address_validate: raise ValueError("Board prerequisites require captured private MAC setup")
    if wifi_mac_address_validate and not wifi_mac_address: raise ValueError("Captured MAC readback requires private MAC setup")
    if wifi_mac_address and not wifi_efuse_map: raise ValueError("Private MAC setup requires physical EFUSE map")
    if wifi_efuse_map and not wifi_mac_fixed: raise ValueError("Physical EFUSE map requires fixed MAC controls")
    if wifi_mac_fixed and not wifi_mac_tail: raise ValueError("Fixed MAC controls require post-WCID snapshot")
    if wifi_mac_tail and not wifi_wcid: raise ValueError("MAC tail capture requires WCID prerequisites")
    if wifi_wcid and not wifi_skey: raise ValueError("WCID reset requires shared-key prerequisites")
    if wifi_skey and not wifi_dcoc: raise ValueError("Shared-key reset requires DCOC prerequisites")
    if wifi_dcoc and not wifi_bbp_switch: raise ValueError("DCOC requires G20 switch prerequisites")
    if wifi_bbp_switch and not wifi_bbp_after_mac: raise ValueError("BBP switch requires post-MAC full table")
    if wifi_bbp_after_mac and not wifi_mac_ampdu: raise ValueError("BBP after MAC requires AMPDU prerequisites")
    if wifi_mac_ampdu and not wifi_mac_fce_validate: raise ValueError("AMPDU requires exact FCE prerequisites")
    if wifi_mac_fce_validate and not wifi_mac_fce_observe: raise ValueError("FCE validation requires FCE observation prerequisites")
    if wifi_mac_fce_observe and not wifi_mac_buffer: raise ValueError("FCE observation requires packet-buffer prerequisites")
    if wifi_mac_buffer and not wifi_mac_vht: raise ValueError("MAC packet-buffer settings require VHT prerequisites")
    if wifi_mac_vht and not wifi_mac_beacon: raise ValueError("MAC VHT settings require beacon-offset prerequisites")
    if wifi_mac_beacon and not wifi_mac_txsw: raise ValueError("MAC beacon offsets require TX software control prerequisites")
    if wifi_mac_txsw and not wifi_mac_contention: raise ValueError("MAC TX software controls require contention prerequisites")
    if wifi_mac_contention and not wifi_mac_protect: raise ValueError("MAC contention requires protection prerequisites")
    if wifi_mac_protect and not wifi_mac_policy_validate: raise ValueError("MAC protection requires exact policy prerequisites")
    if wifi_mac_policy_validate and (not wifi_mac_policy or wifi_mac_policy_observe): raise ValueError("Policy validation requires policy without observation mode")
    if wifi_mac_policy_observe and not wifi_mac_policy: raise ValueError("Policy observation requires policy prerequisites")
    if wifi_mac_policy and not wifi_mac_route: raise ValueError("MAC policy requires route prerequisites")
    if wifi_mac_route and (not wifi_bbp_table or wifi_mac_snapshot or wifi_mac_raw): raise ValueError("MAC route requires BBP prerequisites without snapshot/raw modes")
    if wifi_mac_raw and not wifi_mac_snapshot: raise ValueError("Raw MAC inventory requires snapshot prerequisites")
    if wifi_mac_snapshot and not wifi_bbp_table: raise ValueError("MAC snapshot requires full BBP observation")
    if wifi_bbp_table and (not wifi_txbe_start or wifi_clock or wifi_clock_direct or wifi_clock_pair or wifi_txbe_next or wifi_txbe_observe or wifi_txbe_first or wifi_txbe_second or wifi_txbe_access or wifi_txbe_direct): raise ValueError("BBP table requires start and excludes other TXBE alternatives")
    if wifi_clock_pair and (not wifi_txbe_start or wifi_clock or wifi_clock_direct or wifi_txbe_next or wifi_txbe_observe or wifi_txbe_first or wifi_txbe_second or wifi_txbe_access or wifi_txbe_direct): raise ValueError("Clock pair requires start and excludes other TXBE alternatives")
    if wifi_clock_direct and (not wifi_txbe_start or wifi_clock or wifi_txbe_next or wifi_txbe_observe or wifi_txbe_first or wifi_txbe_second or wifi_txbe_access or wifi_txbe_direct): raise ValueError("Clock direct requires start and excludes other TXBE alternatives")
    if wifi_clock and (not wifi_txbe_start or wifi_txbe_next or wifi_txbe_observe or wifi_txbe_first or wifi_txbe_second or wifi_txbe_access or wifi_txbe_direct): raise ValueError("Clock diagnostic requires start and excludes next/observe/first/second/access/direct")
    if wifi_txbe_direct and (not wifi_txbe_start or wifi_txbe_next or wifi_txbe_observe or wifi_txbe_first or wifi_txbe_second or wifi_txbe_access): raise ValueError("TXBE direct requires start and excludes next/observe/first/second/access")
    if wifi_txbe_access and (not wifi_txbe_start or wifi_txbe_next or wifi_txbe_observe or wifi_txbe_first or wifi_txbe_second): raise ValueError("TXBE access requires start and excludes next/observe/first/second")
    if wifi_txbe_second and (not wifi_txbe_start or wifi_txbe_next or wifi_txbe_observe or wifi_txbe_first): raise ValueError("TXBE second requires start and excludes next/observe/first")
    if wifi_txbe_first and (not wifi_txbe_start or wifi_txbe_next or wifi_txbe_observe): raise ValueError("TXBE first requires start and excludes next/observe")
    if wifi_txbe_observe and (not wifi_txbe_start or wifi_txbe_next): raise ValueError("TXBE observation requires start and excludes next")
    if wifi_txbe_next and not wifi_txbe_start: raise ValueError("TXBE next requires TXBE start phase")
    if wifi_txbe_start and not wifi_rxc_tail: raise ValueError("TXBE start requires RXC tail phase")
    if wifi_rxc_tail and not wifi_rxc_start: raise ValueError("RXC tail requires RXC start phase")
    if wifi_rxc_start and not wifi_agc_tail: raise ValueError("RXC start requires AGC tail phase")
    if wifi_agc_tail and not wifi_agc_next: raise ValueError("AGC tail requires previous AGC phase")
    if wifi_agc_next and not wifi_agc_more: raise ValueError("Next AGC requires previous AGC phase")
    if wifi_agc_more and not wifi_compact: raise ValueError("Additional AGC requires compact setup")
    if wifi_compact and not wifi_bbp_batch: raise ValueError("Compact setup requires batching profile")
    if wifi_bbp_batch and not wifi_bbp_agc: raise ValueError("BBP batch requires AGC setup")
    if wifi_bbp_agc and not wifi_bbp_front: raise ValueError("BBP AGC requires initial IBI/AGC setup")
    if wifi_bbp_front and not wifi_bbp_core: raise ValueError("BBP front requires CORE setup")
    if wifi_bbp_core and not wifi_bbp_ready: raise ValueError("BBP CORE requires readiness")
    if wifi_bbp_ready and not wifi_mac_format: raise ValueError("BBP readiness requires MAC format")
    if wifi_mac_format and not wifi_mac_basics: raise ValueError("MAC format requires MAC basics")
    if wifi_mac_basics and not wifi_timing_probe: raise ValueError("MAC basics requires timing probe")
    if wifi_timing_probe and not wifi_pair_probe: raise ValueError("Timing probe requires pair probe")
    if wifi_pair_probe and not wifi_write_probe: raise ValueError("Pair probe requires write probe")
    if wifi_write_probe and not wifi_radio_reset: raise ValueError("Write probe requires radio reset")
    if wifi_radio_reset and not wifi_mcu_probe: raise ValueError("Radio reset requires MCU probe")
    if wifi_mcu_probe and (not wifi_firmware_package or not wifi_mac_startup): raise ValueError("MCU probe requires firmware package and MAC startup")
    if wifi_mac_startup and not wifi_firmware_package: raise ValueError("MAC startup requires firmware package")
    if (idle_capture or aml_capture or desktop_idle_capture or battery_capture or battery_transitions or battery_service or battery_usb_read or battery_usb_write or battery_filesystem or battery_desktop or battery_text or battery_load or battery_app_files or battery_controls or battery_query or battery_smbus or battery_smbus_files or battery_home or battery_home_session or battery_home_desktop or battery_home_transitions or battery_home_work or keyboard_capture or cpu_load_capture or wifi_capture or wifi_calibration or wifi_firmware_package) and laptop_probe_volume is None:
        raise ValueError("Idle/AML capture requires a laptop probe volume")
    if sum(map(bool,(idle_capture,aml_capture,desktop_idle_capture,battery_capture,battery_transitions,battery_service,battery_usb_read,battery_usb_write,battery_filesystem,battery_desktop,battery_text,battery_load,battery_app_files,battery_controls,battery_query,battery_smbus,battery_smbus_files,battery_home,battery_home_session,battery_home_desktop,battery_home_transitions,battery_home_work,keyboard_capture,cpu_load_capture,wifi_capture,wifi_calibration,bool(wifi_firmware_package))))>1:
        raise ValueError("Idle and AML captures are separate profiles")
    if air62_audio and not air62_range:
        raise ValueError("Air6,2 audio requires the full desktop trial")
    if air62_range and not air62_keys:
        raise ValueError("Full range requires keyboard illumination")
    if air62_keys and not air62_sensors:
        raise ValueError("Air6,2 illumination requires the sensor desktop")
    if air62_sensors and not air62_power:
        raise ValueError("Air6,2 sensors require the battery desktop")
    if air62_power and not air62_light:
        raise ValueError("Air6,2 power requires the brightness desktop")
    if air62_light and not regular_trackpad:
        raise ValueError("Brightness keys require the Air6,2 app session")
    if regular_trackpad and not (compact_trackpad and tap_typing):
        raise ValueError("Regular trackpad desktop requires the compact tap/typing profile")
    if tap_typing and (desktop_io or trackpad_run is None):
        raise ValueError("Tap/typing trial requires its own trackpad run")
    gestures=gestures or desktop_io or tap_typing
    pointer=pointer or gestures
    if pointer and trackpad_run is None:
        raise ValueError("Pointer trial requires a trackpad run")
    if repeat not in (1, 5) or (repeat != 1 and (autotest_volume is None or run_id is None)):
        raise ValueError('Invalid automated-test repeat count')
    version = DIAGNOSTIC_VERSION if diagnostic else CONFIG_VERSION
    if workspace_volume is not None:
        version = f"ram-usb-v7-workspace-{workspace_volume}"
        if diagnostic or autotest_volume is not None or run_id is not None or not WORKSPACE_RE.fullmatch(version):
            raise ValueError("Invalid or conflicting workspace profile")
    if autotest_volume is not None or run_id is not None:
        version = f"ram-usb-v{9 if repeat == 5 else 8}-autotest-{autotest_volume}-{run_id}"
        if diagnostic or not AUTOTEST_RE.fullmatch(version):
            raise ValueError("Invalid or conflicting automated-test profile")
    if trackpad_run is not None:
        version = f"ram-usb-v{156 if air62_audio else 155 if air62_range else 154 if air62_keys else 153 if air62_sensors else 152 if air62_power else 151 if air62_light else 150 if regular_trackpad else 50 if tap_typing else 16 if desktop_io else 12 if gestures else 11 if pointer else 10}-trackpad-{workspace_volume}-{trackpad_run}"
        if diagnostic or autotest_volume is not None or run_id is not None or repeat != 1 or not TRACKPAD_RE.fullmatch(version):
            raise ValueError("Invalid or conflicting trackpad profile")
    if desktop_volume is not None:
        version = f"ram-usb-v{(78 if battery_air61 else 82) if desktop_power_test else (77 if battery_air61 else 81) if desktop_audio_io_attended else 76 if desktop_navigation_trial else 75 if desktop_lifecycle_trial else (74 if battery_air61 else 80) if desktop_audio_io_test else 73 if desktop_capacity_test else (72 if battery_air61 else 79) if desktop_reopen_test else 71 if battery_air61 and desktop_services else 70 if battery_air61 and desktop_battery else 58 if desktop_device_checks else 55 if desktop_services else 54 if desktop_battery else 59 if desktop_basic and desktop_sensors else 57 if desktop_basic and desktop_audio else 56 if desktop_basic and desktop_brightness else 53 if desktop_basic else 37 if desktop_network else 36 if desktop_sensors else 31 if desktop_audio else 30 if desktop_brightness else 29 if desktop_scale==2 else 22}-desktop-{desktop_volume}"
        if pro121_power:
            version = f"ram-usb-v1-pro121-power-desktop-{desktop_volume}"
        if pro121_brightness:
            version = f"ram-usb-v1-pro121-brightness-desktop-{desktop_volume}"
        if pro121_wifi_rings:
            version = f"ram-usb-v1-pro121-wifi-rings-desktop-{desktop_volume}"
        if pro121_wifi_control:
            version = f"ram-usb-v1-pro121-wifi-control-desktop-{desktop_volume}"
        if pro121_wifi_isolation:
            version = f"ram-usb-v1-pro121-wifi-isolation-desktop-{desktop_volume}"
        if pro121_wifi_requesters:
            version = f"ram-usb-v1-pro121-wifi-requesters-desktop-{desktop_volume}"
        if pro121_home:
            if desktop_volume != "8adf57e0":
                raise ValueError("Pro Home requires the qualified workspace")
            version = f"ram-usb-v1-pro121-home-desktop-{desktop_volume}"
        if pro121_events:
            version = f"ram-usb-v1-pro121-events-desktop-{desktop_volume}"
        if pro121_keys:
            version = f"ram-usb-v1-pro121-keys-desktop-{desktop_volume}"
        if pro121_illumination:
            version = f"ram-usb-v1-pro121-illumination-desktop-{desktop_volume}"
        if pro121_wake or pro121_auto:
            if desktop_volume != "8adf57e0":
                raise ValueError("Pro wake requires the qualified workspace")
            version = ("ram-usb-v1-pro121-auto-desktop-" if pro121_auto else
                       "ram-usb-v1-pro121-wake-desktop-") + desktop_volume
        if pro121_private:
            version = f"ram-usb-v1-pro121-private-desktop-{desktop_volume}"
        if pro121_fences:
            version = f"ram-usb-v1-pro121-fences-desktop-{desktop_volume}"
        if pro121_ggtt:
            version = f"ram-usb-v1-pro121-ggtt-desktop-{desktop_volume}"
        if pro121_display:
            version = f"ram-usb-v1-pro121-display-desktop-{desktop_volume}"
        if pro121_wifi_engines:
            version = f"ram-usb-v1-pro121-wifi-engines-desktop-{desktop_volume}"
        if pro121_wifi_copy:
            version = f"ram-usb-v1-pro121-wifi-copy-desktop-{desktop_volume}"
        if pro121_wifi_start:
            version = f"ram-usb-v1-pro121-wifi-start-desktop-{desktop_volume}"
        if pro121_wifi_halted:
            version = f"ram-usb-v1-pro121-wifi-halted-desktop-{desktop_volume}"
        if pro121_wifi_layout:
            version = f"ram-usb-v1-pro121-wifi-layout-desktop-{desktop_volume}"
        if pro121_wifi_inventory:
            version = f"ram-usb-v1-pro121-wifi-inventory-desktop-{desktop_volume}"
        if pro121_audio:
            version = f"ram-usb-v1-pro121-audio-desktop-{desktop_volume}"
        if telemetry_only:
            version = f"ram-usb-v1-telemetry-desktop-{desktop_volume}"
        if desktop_retina or desktop_retina_screenshot:
            profile = "retina-shot" if desktop_retina_screenshot else "retina"
            version = f"ram-usb-v1-{profile}-desktop-{desktop_volume}"
        if desktop_sound_trial:
            version = f"ram-usb-v1-sound-desktop-{desktop_volume}"
        if desktop_capture_write_timing:
            version=f"ram-usb-v1-capture-write-{'air61' if battery_air61 else 'air72'}-desktop-{desktop_volume}"
        if diagnostic or autotest_volume is not None or run_id is not None or workspace_volume is not None or trackpad_run is not None or pointer or repeat != 1 or not DESKTOP_RE.fullmatch(version):
            raise ValueError("Invalid or conflicting native desktop profile")
    if laptop_probe_volume is not None:
        version=f"ram-usb-v{69 if battery_air61 and battery_home_work else 68 if battery_air61 and battery_home_transitions else 67 if battery_air61 and battery_home_desktop else 66 if battery_air61 and battery_home_session else 65 if battery_air61 and battery_home else 64 if battery_air61 and battery_smbus_files else 63 if battery_air61 and battery_transitions else 62 if battery_air61 and battery_smbus else 61 if battery_air61 else 60 if battery_preflight else 52 if battery_home_transitions else 51 if battery_home_desktop else 49 if battery_home_session else 48 if battery_home else 47 if battery_smbus_files else 46 if battery_smbus else 45 if battery_query else 44 if battery_controls else 43 if battery_app_files else 42 if battery_load else 41 if battery_text else 40 if battery_desktop else 38 if battery_filesystem else 35 if cpu_load_capture else 28 if keyboard_capture else 36 if battery_usb_write else 34 if battery_usb_read else 33 if battery_service else 32 if battery_transitions else 31 if battery_capture else 26 if power_telemetry else 25 if desktop_idle_capture else 24 if aml_capture else 23 if idle_capture else 19}-laptop-probe-{laptop_probe_volume}"
        if battery_capture == "air71": version=f"ram-usb-v1-air71-battery-laptop-probe-{laptop_probe_volume}"
        if battery_capture == "air71-smbus": version=f"ram-usb-v1-air71-smbus-laptop-probe-{laptop_probe_volume}"
        if battery_capture == "air71-ac": version=f"ram-usb-v1-air71-ac-laptop-probe-{laptop_probe_volume}"
        if battery_capture == "air71-monitor": version=f"ram-usb-v1-air71-monitor-laptop-probe-{laptop_probe_volume}"
        if battery_capture == "air71-home-ac": version=f"ram-usb-v1-air71-home-ac-laptop-probe-{laptop_probe_volume}"
        if battery_preflight == "air71": version=f"ram-usb-v1-air71-power-laptop-probe-{laptop_probe_volume}"
        if intel_display_capture: version=f"ram-usb-v1-intel-display-laptop-probe-{laptop_probe_volume}"
        if intel_ring_transition:version=f"ram-usb-v1-intel-ring-transition-laptop-probe-{laptop_probe_volume}"
        elif intel_joint_admit:version=f"ram-usb-v1-intel-joint-admit-laptop-probe-{laptop_probe_volume}"
        elif intel_gpu_hold:version=f"ram-usb-v1-intel-gpu-hold-laptop-probe-{laptop_probe_volume}"
        elif intel_joint:version=f"ram-usb-v1-intel-joint-laptop-probe-{laptop_probe_volume}"
        elif intel_rehold:version=f"ram-usb-v1-intel-rehold-laptop-probe-{laptop_probe_volume}"
        elif intel_held_interval:version=f"ram-usb-v1-intel-held-interval-laptop-probe-{laptop_probe_volume}"
        elif intel_held_reset:version=f"ram-usb-v1-intel-held-reset-laptop-probe-{laptop_probe_volume}"
        elif intel_held_requester:version=f"ram-usb-v1-intel-held-requester-laptop-probe-{laptop_probe_volume}"
        elif intel_requester:version=f"ram-usb-v1-intel-requester-laptop-probe-{laptop_probe_volume}"
        elif intel_engine_prepare:version=f"ram-usb-v1-intel-engine-prepare-laptop-probe-{laptop_probe_volume}"
        elif intel_takeover_preflight:version=f"ram-usb-v1-intel-takeover-laptop-probe-{laptop_probe_volume}"
        if intel_bcs_shutdown_trial:version=f"ram-usb-v1-intel-bcs-shutdown-laptop-probe-{laptop_probe_volume}"
        if intel_hda_shutdown:version=f"ram-usb-v1-intel-paired-shutdown-laptop-probe-{laptop_probe_volume}"
        elif intel_shutdown_trial:version=f"ram-usb-v1-intel-shutdown-laptop-probe-{laptop_probe_volume}"
        if intel_bcs_reset_trial:version=f"ram-usb-v1-intel-bcs-reset-laptop-probe-{laptop_probe_volume}"
        elif intel_reset_ready_trial:version=f"ram-usb-v1-intel-reset-ready-laptop-probe-{laptop_probe_volume}"
        elif intel_completion_audit:version=f"ram-usb-v1-intel-completion-laptop-probe-{laptop_probe_volume}"
        elif intel_reader_audit:version=f"ram-usb-v1-intel-readers-laptop-probe-{laptop_probe_volume}"
        elif intel_hda_lease_trial:version=f"ram-usb-v1-intel-hda-lease-laptop-probe-{laptop_probe_volume}"
        elif intel_hda_owner_trial:version=f"ram-usb-v1-intel-hda-owner-laptop-probe-{laptop_probe_volume}"
        elif intel_hda_capture:version=f"ram-usb-v1-intel-hda-laptop-probe-{laptop_probe_volume}"
        if intel_blitter_trial:version=f"ram-usb-v1-intel-blitter-laptop-probe-{laptop_probe_volume}"
        elif intel_engine_capture:version=f"ram-usb-v1-intel-engines-laptop-probe-{laptop_probe_volume}"
        elif intel_wake_trial:version=f"ram-usb-v1-intel-wake-laptop-probe-{laptop_probe_volume}"
        if intel_gt_firmware_capture:version=f"ram-usb-v1-intel-gt-firmware-laptop-probe-{laptop_probe_volume}"
        if intel_gt_preflight_capture:version=f"ram-usb-v1-intel-gt-preflight-laptop-probe-{laptop_probe_volume}"
        if intel_handoff_capture:version=f"ram-usb-v1-intel-handoff-laptop-probe-{laptop_probe_volume}"
        if intel_window_capture:version=f"ram-usb-v1-intel-window-laptop-probe-{laptop_probe_volume}"
        if intel_cache_capture:version=f"ram-usb-v1-intel-cache-laptop-probe-{laptop_probe_volume}"
        if intel_dma_capture:version=f"ram-usb-v1-intel-dma-laptop-probe-{laptop_probe_volume}"
        for selected, prefix in zip((intel_edp_baseline, intel_edp_cycle, intel_edp_flr_preflight, intel_edp_dark_well, intel_edp_pci_hold, intel_edp_dark_pwm, intel_edp_dark_pps, intel_edp_span_handoff), EDP_CONFIGS):
            if selected:
                suffix = selected + "-" if selected in ("drain", "flip", *PEER_EDP_MODES) else ""
                version = f"{prefix}{suffix}laptop-probe-{laptop_probe_volume}"
        if intel_backing_capture: version=f"ram-usb-v1-intel-backing-laptop-probe-{laptop_probe_volume}"
        if intel_memory_capture:version=f"ram-usb-v1-intel-memory-laptop-probe-{laptop_probe_volume}"
        if intel_memory_fixture:version=f"ram-usb-v1-intel-memory-fixture-laptop-probe-{laptop_probe_volume}"
        if intel_lifetime_capture:version=f"ram-usb-v1-intel-lifetime-laptop-probe-{laptop_probe_volume}"
        if intel_lifetime_fixture:version=f"ram-usb-v2-intel-lifetime-fixture-laptop-probe-{laptop_probe_volume}"
        if intel_ring_transition:version=f"ram-usb-v1-intel-ring-transition-laptop-probe-{laptop_probe_volume}"
        if audio_listen: version=f"ram-usb-v1-audio-listen-laptop-probe-{laptop_probe_volume}"
        if ap_coordinated_c3: version=f"ram-usb-v1-ap-c3-laptop-probe-{laptop_probe_volume}"
        if ap_package_audit: version=f"ram-usb-v1-ap-package-laptop-probe-{laptop_probe_volume}"
        if ap_platform_audit: version=f"ram-usb-v1-ap-platform-laptop-probe-{laptop_probe_volume}"
        if haswell_firmware_capture: version=f"ram-usb-v{8 if haswell_register_sample else 7 if haswell_read_qualification else 6 if haswell_window else 5 if haswell_ecam_boot else 4 if haswell_alias_preinit else 3 if haswell_alias_context else 2 if haswell_cache_context else 1}-hfw-laptop-probe-{laptop_probe_volume}"
        if haswell_backing_capture: version=f"ram-usb-v{21 if haswell_home else 20 if haswell_sustained else 19 if haswell_drag else 18 if haswell_desktop else 17 if haswell_motion else 16 if haswell_flip_once else 15 if haswell_rehearse else 14 if haswell_park_once else 13 if haswell_wake_once else 12 if haswell_opregion else 11 if haswell_gt else 10 if haswell_flush else 9 if haswell_copy else 8 if haswell_ram else 7 if haswell_physical else 6 if haswell_route else 5 if haswell_table else 4 if haswell_slots else 3 if haswell_linux_fences else 2 if haswell_tilectl else 1}-hsw-laptop-probe-{laptop_probe_volume}"
        if ap_timer_test:
            test = ap_timer_test if ap_timer_test in ("single", "cycles", "allidle") else "timer"
            version=f"ram-usb-v1-ap-{test}-laptop-probe-{laptop_probe_volume}"
        if haswell_stationary == "three": version=f"ram-usb-v16-hsw-stationary-three-laptop-probe-{laptop_probe_volume}"
        elif haswell_stationary: version=f"ram-usb-v16-hsw-stationary-laptop-probe-{laptop_probe_volume}"
        if air72_peer_idle: version=AIR72_PEER.removesuffix("-auto-return")
        if ap_ownership_test: version=f"ram-usb-v1-ap-owner-laptop-probe-{laptop_probe_volume}"
        if posix_capture: version=f"ram-usb-v1-posix-laptop-probe-{laptop_probe_volume}"
        if storage_wait_capture: version=f"ram-usb-v1-storage-wait-laptop-probe-{laptop_probe_volume}"
        if rtl8822bu_identity: version=f"ram-usb-rtl8822bu-v1-laptop-probe-{laptop_probe_volume}"
        if rtl8822bu_firmware is not None: version=f"ram-usb-rtl8822bu-v2-laptop-probe-{laptop_probe_volume}"
        if rtl8822bu_board: version=f"ram-usb-rtl8822bu-v3-laptop-probe-{laptop_probe_volume}"
        if rtl8822bu_phy is not None:
            version=f"ram-usb-rtl8822bu-v{10 if rtl8822bu_replug_check else 9 if rtl8822bu_replug else 8 if rtl8822bu_auto else 7 if rtl8822bu_desktop else 6 if rtl8822bu_wpa2 is not None else 5 if rtl8822bu_passive else 4}-laptop-probe-{laptop_probe_volume}"
        if rtl8188cu_identity: version=f"ram-usb-rtl8188cu-v1-laptop-probe-{laptop_probe_volume}"
        if rtl8188cu_firmware is not None:
            revision = 6 if rtl8188cu_desktop else 5 if rtl8188cu_ip else 4 if rtl8188cu_wpa2 is not None else 3 if rtl8188cu_passive is not None else 2
            version=f"ram-usb-rtl8188cu-v{revision}-laptop-probe-{laptop_probe_volume}"
        if wifi_capture: version=f"ram-usb-v39-laptop-probe-{laptop_probe_volume}"
        if wifi_calibration: version=f"ram-usb-wifi-cal-v1-laptop-probe-{laptop_probe_volume}"
        if wifi_desktop_owner:
            version=f"ram-usb-wifi-fw-v{156 if wifi_desktop_auto_http else 155 if wifi_desktop_active_remove else 154 if wifi_desktop_replug else 153 if wifi_desktop_reattach else 152 if wifi_desktop_reconnect else 151}-laptop-probe-{laptop_probe_volume}"
        elif wifi_firmware_package: version=f"ram-usb-wifi-fw-v{149 if wifi_first_auth5 else 148 if wifi_survey5 else 147 if wifi_cal5_prime else 146 if wifi_early5_timing == "late" else 145 if wifi_early5_timing == "early" else 144 if wifi_early5 else 143 if wifi_reconnect5_http else 142 if wifi_reconnect5_journal else 141 if startup_journal else 140 if wifi_reconnect5 else 139 if wifi_http5 else 138 if wifi_cal5_cleanup else 137 if wifi_stack5 else 136 if wifi_stream5_dhcp else 135 if wifi_stream5 else 134 if wifi_nop5 else 133 if wifi_reuse5 else 132 if wifi_provider5 else 131 if wifi_data5 else 130 if wifi_wpa5 else 128 if wifi_eapol5 else 127 if wifi_join5 else 126 if wifi_tx5_owner else 125 if wifi_peer5 else 124 if wifi_handoff5 else 123 if wifi_power5 else 122 if wifi_discovery5 else 121 if wifi_cal5 else 120 if wifi_channel_vco5 else 119 if wifi_vco5 else 118 if wifi_dac5 else 117 if wifi_trim5_channel else 116 if wifi_held_channel else 115 if wifi_bbp5_cycle else 114 if wifi_pa5_cycle else 113 if wifi_frontend else 112 if wifi_a20_cycle else 111 if wifi_a20_inventory else 110 if wifi_5ghz_channel else 109 if wifi_5ghz_band else 108 if wifi_5ghz_prereq else 107 if wifi_channel_diagnosis else 106 if wifi_desktop_empty else 105 if wifi_desktop_input else 104 if wifi_log_isolation else 103 if wifi_desktop_trial else 102 if wifi_scan_batch else 101 if wifi_scan_retry else 100 if wifi_scan else 99 if wifi_channel_receive else 98 if wifi_channel_tune else 97 if wifi_channel_preview else 96 if wifi_discovery else 95 if wifi_window_long else 94 if wifi_window else 93 if wifi_passive else 92 if wifi_poweron else 91 if wifi_cal_probe else 90 if wifi_mac_cycle else 89 if wifi_rx_lifecycle else 88 if wifi_agc_state else 87 if wifi_post_vco else 86 if wifi_channel_bbp else 85 if wifi_gain else 84 if wifi_post else 83 if wifi_synth1 else 82 if wifi_band2g else 81 if wifi_channel_probe else 80 if wifi_bbp20 else 79 if wifi_bw_observe else 78 if wifi_usb_cycle else 77 if wifi_vco_ready else 76 if wifi_channel_observe else 75 if wifi_channel_state else 74 if wifi_path else 73 if wifi_rf_wait else 72 if wifi_rf_cal else 71 if wifi_rf_trim else 70 if wifi_rf_g20 else 69 if wifi_rf_vga else 68 if wifi_rf_bank6 else 67 if wifi_rf_bank5 else 66 if wifi_rf_table else 65 if wifi_rf_state else 64 if wifi_rf_write else 63 if wifi_rf_csr else 62 if wifi_rf_six else 61 if wifi_rf_central else 60 if wifi_rf_probe else 59 if wifi_ant_init else 58 if wifi_ant_snapshot else 57 if wifi_mac_board else 56 if wifi_mac_address_validate else 55 if wifi_mac_address else 54 if wifi_efuse_map else 53 if wifi_mac_fixed else 52 if wifi_mac_tail else 51 if wifi_wcid else 50 if wifi_skey else 49 if wifi_dcoc else 48 if wifi_bbp_switch else 47 if wifi_bbp_after_mac else 46 if wifi_mac_ampdu else 45 if wifi_mac_fce_validate else 44 if wifi_mac_fce_observe else 43 if wifi_mac_buffer else 42 if wifi_mac_vht else 41 if wifi_mac_beacon else 40 if wifi_mac_txsw else 39 if wifi_mac_contention else 38 if wifi_mac_protect else 37 if wifi_mac_policy_validate else 36 if wifi_mac_policy_observe else 35 if wifi_mac_policy else 34 if wifi_mac_route else 33 if wifi_mac_raw else 32 if wifi_mac_snapshot else 31 if wifi_bbp_table else 30 if wifi_clock_pair else 29 if wifi_clock_direct else 28 if wifi_clock else 27 if wifi_txbe_direct else 26 if wifi_txbe_access else 25 if wifi_txbe_second else 24 if wifi_txbe_first else 23 if wifi_txbe_observe else 22 if wifi_txbe_next else 21 if wifi_txbe_start else 20 if wifi_rxc_tail else 19 if wifi_rxc_start else 18 if wifi_agc_tail else 17 if wifi_agc_next else 16 if wifi_agc_more else 15 if wifi_compact else 14 if wifi_bbp_batch else 13 if wifi_bbp_agc else 12 if wifi_bbp_front else 11 if wifi_bbp_core else 10 if wifi_bbp_ready else 9 if wifi_mac_format else 8 if wifi_mac_basics else 7 if wifi_timing_probe else 6 if wifi_pair_probe else 5 if wifi_write_probe else 4 if wifi_radio_reset else 3 if wifi_mcu_probe else 2 if wifi_mac_startup else 1}-laptop-probe-{laptop_probe_volume}"
        if storage_only_capture: version=f"ram-usb-v{3 if storage_metadata_trace else 2 if storage_command_trace else 1}-storage-only-laptop-probe-{laptop_probe_volume}"

        if mwait_wakeup_test: version=f"ram-usb-v1-mwait-laptop-probe-{laptop_probe_volume}"
        if mwait_deep_test: version=f"ram-usb-v1-mwait-c3-laptop-probe-{laptop_probe_volume}"
        if intel_ring_entry:version=f"ram-usb-v1-intel-ring-entry-laptop-probe-{laptop_probe_volume}"
        air71_helper = intel_gt_flush in ("desktop-air71", "scanout-air71", "handoff-air71", "wake-check-air71", "wake-check-vcs1-air71", "wake-check-vcs1-wpulse-air71", "wake-check-vcs1-hreset-air71", "wake-check-vcs1-hwake-air71", "wake-check-vcs1-widget-air71", "wake-check-vcs1-vendor-air71", "wake-check-vcs1-transfer-air71", "wake-check-vcs1-d3idle-air71", "wake-check-vcs1-d3hot-air71", "wake-check-vcs1-preack-air71", "wake-check-vcs1-crst-air71", "wake-check-vcs1-restart-air71", "wake-check-vcs1-routes-air71", "wake-check-vcs1-codec-air71", "wake-check-vcs1-bcs-air71", "wake-check-vcs1-pch-air71", "wake-check-vcs1-c7s-air71", "wake-check-vcs1-depth-air71", "wake-check-vcs1-rtc-air71", "wake-check-rc6-idle-air71", "wake-check-vcs1-c3-air71", "ring-check-air71")
        if air71_helper:
            intel_gt_flush = intel_gt_flush.removesuffix("-air71")
        if intel_gt_flush in ("desktop", "scanout", "handoff", "wake-check", "wake-check-vcs1", "wake-check-vcs1-wpulse", "wake-check-vcs1-hreset", "wake-check-vcs1-hwake", "wake-check-vcs1-widget", "wake-check-vcs1-vendor", "wake-check-vcs1-transfer", "wake-check-vcs1-d3idle", "wake-check-vcs1-d3hot", "wake-check-vcs1-preack", "wake-check-vcs1-crst", "wake-check-vcs1-restart", "wake-check-vcs1-routes", "wake-check-vcs1-codec", "wake-check-vcs1-bcs", "wake-check-vcs1-pch", "wake-check-vcs1-c7s", "wake-check-vcs1-depth", "wake-check-vcs1-rtc", "wake-check-rc6-idle", "wake-check-vcs1-c3", "entry-check", "ring-check"):
            if hold_on_failure:
                raise ValueError("The early GPU kernel requires the auto-return recipe")
            prefix = {"desktop": AIR_DESKTOP_PACED, "scanout": AIR_PROGRESS, "handoff": AIR_OBSERVER, "wake-check": AIR_WAKE_CHECK, "wake-check-vcs1": AIR_VCS1, "wake-check-vcs1-wpulse": AIR_VCS1_WPULSE, "wake-check-vcs1-hreset": AIR_VCS1_HRESET, "wake-check-vcs1-hwake": AIR_VCS1_HWAKE, "wake-check-vcs1-widget": AIR_VCS1_WIDGET, "wake-check-vcs1-vendor": AIR_VCS1_VENDOR, "wake-check-vcs1-transfer": AIR_VCS1_TRANSFER, "wake-check-vcs1-d3idle": AIR_VCS1_D3IDLE, "wake-check-vcs1-d3hot": AIR_VCS1_D3HOT, "wake-check-vcs1-preack": AIR_VCS1_PREACK, "wake-check-vcs1-crst": AIR_VCS1_CRST, "wake-check-vcs1-restart": AIR_VCS1_RESTART, "wake-check-vcs1-routes": AIR_VCS1_ROUTES, "wake-check-vcs1-codec": AIR_VCS1_CODEC, "wake-check-vcs1-bcs": AIR_VCS1_BCS, "wake-check-vcs1-pch": AIR_VCS1_PCH, "wake-check-vcs1-c7s": AIR_VCS1_C7S, "wake-check-vcs1-depth": AIR_VCS1_DEPTH, "wake-check-vcs1-rtc": AIR_VCS1_RTC, "wake-check-rc6-idle": AIR_RC6_IDLE, "wake-check-vcs1-c3": AIR_VCS1_C3,
                      "entry-check": AIR_ENTRY_CHECK, "ring-check": AIR_RING_CHECK}[intel_gt_flush]
            version = f"{prefix}laptop-probe-{laptop_probe_volume}"
        elif intel_gt_bootstrap:version=f"ram-usb-v1-intel-gt-bootstrap-{'context-' if intel_bcs_context else 'arena-' if intel_gt_arena else f'flush-{intel_gt_flush}-' if isinstance(intel_gt_flush,str) else 'flush-' if intel_gt_flush else 'aux-' if intel_gt_aux else 'primary-' if intel_gt_primary else 'range-' if intel_gt_range else 'memory-' if intel_gt_memory else 'practical-' if intel_gt_practical else 'seconds-' if intel_gt_seconds else ''}laptop-probe-{laptop_probe_volume}"
        if intel_ring_reset:version=f"ram-usb-v1-intel-ring-reset-laptop-probe-{laptop_probe_volume}"
        if intel_command_ownership:version=f"ram-usb-v1-intel-command-ownership-laptop-probe-{laptop_probe_volume}"
        elif intel_command_memory:version=f"ram-usb-v1-intel-command-memory-laptop-probe-{laptop_probe_volume}"
        elif intel_ggtt_invalidate:version=f"ram-usb-v3-intel-ggtt-invalidate-laptop-probe-{laptop_probe_volume}"
        elif intel_vtd_drain:version=f"ram-usb-v1-intel-vtd-drain-laptop-probe-{laptop_probe_volume}"
        elif intel_source_audit:version=f"ram-usb-v1-intel-source-audit-laptop-probe-{laptop_probe_volume}"
        elif intel_source_engines:version=f"ram-usb-v1-intel-source-engines-laptop-probe-{laptop_probe_volume}"
        elif intel_source_requester:version=f"ram-usb-v1-intel-source-requester-laptop-probe-{laptop_probe_volume}"
        elif intel_startup_transfer:version=f"ram-usb-v1-intel-startup-transfer-laptop-probe-{laptop_probe_volume}"
        elif intel_startup_buffers:version=f"ram-usb-v1-intel-startup-buffers-laptop-probe-{laptop_probe_volume}"
        elif intel_startup_source:version=f"ram-usb-v1-intel-startup-source-laptop-probe-{laptop_probe_volume}"
        elif intel_nonzero_source:version=f"ram-usb-v1-intel-nonzero-source-laptop-probe-{laptop_probe_volume}"
        elif intel_nonzero_reset:version=f"ram-usb-v1-intel-nonzero-reset-laptop-probe-{laptop_probe_volume}"
        if intel_entry_requester:version=f"ram-usb-v1-intel-entry-requester-laptop-probe-{laptop_probe_volume}"
        if intel_stolen_capture:
            revision=16 if intel_stolen_capture=="submission-guard" else 15 if intel_stolen_capture=="firmware-import" else 14 if intel_stolen_capture=="private-range" else 13 if intel_stolen_capture=="scanout-range" else 9
            version=f"ram-usb-v{revision}-intel-stolen-laptop-probe-{laptop_probe_volume}"
        if not hold_on_failure and (not battery_transitions or battery_air61) and not keyboard_capture and not cpu_load_capture: version += "-auto-return"
        if diagnostic or autotest_volume is not None or run_id is not None or workspace_volume is not None or trackpad_run is not None or pointer or repeat != 1 or desktop_volume is not None or not LAPTOP_PROBE_RE.fullmatch(version):
            raise ValueError("Invalid or conflicting automatic laptop probe profile")
    if ehci_ethernet_dhcp and ehci_ethernet_volume is None:
        raise ValueError("The EHCI Ethernet DHCP trial needs a workspace volume")
    if ehci_ethernet_volume is not None and not re.fullmatch(r"[0-9a-f]{8}", ehci_ethernet_volume):
        raise ValueError("Specify an eight-digit exFAT volume ID with the EHCI Ethernet probe")
    if ehci_bcm4331_volume is not None and not re.fullmatch(r"[0-9a-f]{8}", ehci_bcm4331_volume):
        raise ValueError("Specify an eight-digit exFAT volume ID with the BCM4331 probe")
    if ehci_bcm4331_firmware and ehci_bcm4331_volume is None:
        raise ValueError("The BCM4331 firmware trial requires a workspace volume")
    wifi_trials = (ehci_desktop_wifi_loss, ehci_desktop_wifi_gap, ehci_desktop_wifi_range, ehci_desktop_wifi_startup)
    if any(wifi_trials) and not ehci_desktop_wifi:
        raise ValueError("The BCM4331 diagnostic trials require the Wi-Fi desktop profile")
    if sum(wifi_trials) > 1:
        raise ValueError("Choose one BCM4331 desktop diagnostic trial")
    bcm4331_desktop = ehci_desktop_wifi or ehci_lid_wifi or pro81_wifi_desktop
    if bcm4331_desktop and (ehci_bcm4331_profile is None or ehci_bcm4331_station_key is None):
        raise ValueError("The BCM4331 desktop trial requires the station profile and key")
    if ehci_bcm4331_profile is not None and not (ehci_bcm4331_firmware or bcm4331_desktop):
        raise ValueError("The BCM4331 channel 10 trial needs the firmware profile")
    if ehci_bcm4331_station and ehci_bcm4331_profile is None:
        raise ValueError("The BCM4331 station trial requires the station radio profile")
    if ehci_bcm4331_station_key is not None and not (ehci_bcm4331_station or bcm4331_desktop):
        raise ValueError("The BCM4331 station key requires the station trial")
    if ehci_bcm4331_reconnect and ehci_bcm4331_station_key is None:
        raise ValueError("The BCM4331 reconnect trial requires a private station key")
    bcm4331_version = (6 if ehci_bcm4331_reconnect else 5 if ehci_bcm4331_station_key is not None else 4 if ehci_bcm4331_station else
                       3 if ehci_bcm4331_profile is not None else 2 if ehci_bcm4331_firmware else 1)
    if ehci_trackpad_log_volume is not None:
        if not ehci_trackpad_trial or not re.fullmatch(r"[0-9a-f]{8}", ehci_trackpad_log_volume):
            raise ValueError("Specify an eight-digit exFAT volume ID with the EHCI trackpad trial")
    if ehci_sdxc_volume is not None and not re.fullmatch(r"[0-9a-f]{8}", ehci_sdxc_volume):
        raise ValueError("Specify an eight-digit exFAT volume ID with the SDXC host probe")
    sdxc_modes = (ehci_sdxc_read, ehci_sdxc_mount, ehci_sdxc_write, ehci_sdxc_desktop, ehci_sdxc_auto)
    if any(sdxc_modes) and ehci_sdxc_volume is None:
        raise ValueError("The active SDXC trials need a workspace volume")
    if sum(sdxc_modes) > 1:
        raise ValueError("Choose one SDXC trial")
    if ehci_sdxc_run is not None and (ehci_sdxc_volume is None or not RELEASE_RE.fullmatch(ehci_sdxc_run)):
        raise ValueError("Specify a 16-digit lowercase hexadecimal run ID with the SDXC host probe")
    if ehci_display_mode not in (None, "own", "flip", "wake", "ring", "present", "motion", "desktop", "regular") or (ehci_display_mode and not ehci_display_volume):
        raise ValueError("Select an EHCI display mode and workspace")
    if ehci_display_volume is not None and not re.fullmatch(r"[0-9a-f]{8}", ehci_display_volume):
        raise ValueError("Specify an eight-digit exFAT volume ID with the display probe")
    if ehci_display_run is not None and (ehci_display_volume is None or not RELEASE_RE.fullmatch(ehci_display_run)):
        raise ValueError("Specify a 16-digit lowercase hexadecimal run ID with the display probe")
    if ehci_lid_volume is not None and not re.fullmatch(r"[0-9a-f]{8}", ehci_lid_volume):
        raise ValueError("Specify an eight-digit exFAT volume ID with the EHCI lid trial")
    if (ehci_lid_s3 or ehci_lid_sleep or ehci_lid_desktop or ehci_lid_regular or ehci_lid_wired or ehci_lid_wifi) and ehci_lid_volume is None:
        raise ValueError("The EHCI S3 trial needs a workspace volume")
    if sum((ehci_lid_s3, ehci_lid_sleep, ehci_lid_desktop, ehci_lid_regular, ehci_lid_wired, ehci_lid_wifi)) > 1:
        raise ValueError("Choose one EHCI S3 mode")
    if ehci_lid_run is not None and (ehci_lid_volume is None or not RELEASE_RE.fullmatch(ehci_lid_run)):
        raise ValueError("Specify a 16-digit lowercase hexadecimal run ID with the EHCI lid trial")
    display_prefix = EHCI_DISPLAY_DESKTOP_VERSION if ehci_display_mode in ("desktop", "regular") else EHCI_DISPLAY_VERSION
    ehci_profiles = [
        profile for selected, profile in (
            (ehci_ethernet_volume is not None, f"ram-usb-v{2 if ehci_ethernet_dhcp else 1}-macbookpro8-1-ehci-ethernet-log-{ehci_ethernet_volume}"),
            (ehci_bcm4331_volume is not None, f"ram-usb-v{bcm4331_version}-macbookpro8-1-ehci-wifi4331-log-{ehci_bcm4331_volume}"),
            (ehci_display_volume is not None, f"{display_prefix}{ehci_display_volume}"),
            (ehci_lid_volume is not None, f"{EHCI_LID_VERSION}{ehci_lid_volume}"),
            (ehci_sdxc_volume is not None, f"{EHCI_SDXC_VERSION}{ehci_sdxc_volume}"),
            (ehci_split_trial, EHCI_TRIAL_VERSION),
            (ehci_keyboard_trial, EHCI_KEYBOARD_VERSION),
            (ehci_keyboard_monitor, EHCI_MONITOR_VERSION),
            (ehci_trackpad_trial, EHCI_TRACKPAD_VERSION),
        ) if selected
    ]
    if ehci_profiles:
        if version != CONFIG_VERSION or len(ehci_profiles) != 1:
            raise ValueError("Choose one EHCI RAM-only trial profile")
        version = ehci_profiles[0]
        if ehci_trackpad_log_volume is not None:
            version += f"-log-{ehci_trackpad_log_volume}"
        if ehci_lid_wifi:
            version += "-regular-wifi-settings"
        elif ehci_lid_wired:
            version += "-regular-wired"
        elif ehci_lid_regular:
            version += "-regular"
        elif ehci_lid_desktop:
            version += "-desktop"
        elif ehci_lid_sleep:
            version += "-sleep"
        elif ehci_lid_s3:
            version += "-s3"
        if ehci_display_mode:
            version += "-" + ehci_display_mode
        if ehci_display_run is not None:
            version += f"-run-{ehci_display_run}"
        if ehci_lid_run is not None:
            version += f"-run-{ehci_lid_run}"
        if ehci_sdxc_read:
            version += "-read"
        elif ehci_sdxc_mount:
            version += "-mount"
        elif ehci_sdxc_write:
            version += "-write"
        elif ehci_sdxc_desktop:
            version += "-desktop-files"
        elif ehci_sdxc_auto:
            version += "-auto"
        if ehci_sdxc_run is not None:
            version += f"-run-{ehci_sdxc_run}"
    if ehci_desktop_run is not None and (ehci_desktop_volume is None or not RELEASE_RE.fullmatch(ehci_desktop_run)):
        raise ValueError("Specify a 16-digit lowercase hexadecimal run ID with the EHCI desktop trial")
    if ehci_desktop_wired and (ehci_desktop_wired not in EHCI_DESKTOP_WIRED_VERSIONS or not ehci_desktop_ethernet):
        raise ValueError("Wired boot qualification requires the EHCI desktop Ethernet trial")
    workspace_trials = (ehci_desktop_cursor, ehci_desktop_file, ehci_desktop_brightness, ehci_desktop_audio, ehci_desktop_telemetry,
                        ehci_desktop_battery, ehci_desktop_ethernet, ehci_desktop_wifi)
    if any(workspace_trials) and ehci_desktop_volume is None:
        raise ValueError("The EHCI desktop trial requires its workspace volume")
    if sum(workspace_trials) > 1:
        raise ValueError("Choose one EHCI desktop trial")
    if ehci_desktop_volume is not None:
        if version != CONFIG_VERSION or not re.fullmatch(r"[0-9a-f]{8}", ehci_desktop_volume):
            raise ValueError("Specify one EHCI desktop profile and its eight-digit exFAT volume ID")
        profile = EHCI_DESKTOP_WIRED_VERSIONS[ehci_desktop_wired] if ehci_desktop_wired else (
            EHCI_DESKTOP_WIFI_STARTUP_VERSION if ehci_desktop_wifi_startup else
            EHCI_DESKTOP_WIFI_RANGE_VERSION if ehci_desktop_wifi_range else
            EHCI_DESKTOP_WIFI_GAP_VERSION if ehci_desktop_wifi_gap else
            EHCI_DESKTOP_WIFI_LOSS_VERSION if ehci_desktop_wifi_loss else
            EHCI_DESKTOP_WIFI_VERSION if ehci_desktop_wifi else
            EHCI_DESKTOP_ETHERNET_VERSION if ehci_desktop_ethernet else
            EHCI_DESKTOP_BATTERY_VERSION if ehci_desktop_battery else
            EHCI_DESKTOP_TELEMETRY_VERSION if ehci_desktop_telemetry else
            EHCI_DESKTOP_AUDIO_VERSION if ehci_desktop_audio else
            EHCI_DESKTOP_BRIGHTNESS_VERSION if ehci_desktop_brightness else
            EHCI_DESKTOP_CURSOR_VERSION if ehci_desktop_cursor else
            EHCI_DESKTOP_FILE_VERSION if ehci_desktop_file else EHCI_DESKTOP_GESTURE_VERSION)
        version = f"{profile}-log-{ehci_desktop_volume}"
        if ehci_desktop_run is not None:
            version += f"-run-{ehci_desktop_run}"
    if air62_ssd_session and not air62_ssd_desktop:
        raise ValueError("Air6,2 SSD session requires the regular desktop")
    if air62_ssd_run is not None and not (air62_ssd_probe_volume and air62_ssd_desktop and air62_ssd_auto):
        raise ValueError("Air6,2 SSD run numbers require the automatic regular desktop")
    if air62_ssd_desktop and not air62_ssd_general:
        raise ValueError("Regular SSD desktop requires general reads")
    if air62_ssd_general and not (air62_ssd_auto or air62_ssd_browse):
        raise ValueError("General SSD access requires a desktop trial")
    if air62_ssd_auto and air62_ssd_browse:
        raise ValueError("Select one Air6,2 desktop trial")
    air62_ssd_browse = air62_ssd_browse or air62_ssd_auto
    if air62_ssd_browse and (not air62_ssd_probe_volume or air62_ssd_partition_read):
        raise ValueError("Air6,2 browsing requires a standalone probe volume")
    if air62_ssd_ext4_ranges and not air62_ssd_ext4_files:
        raise ValueError("Air6,2 range trial requires file inspection")
    if air62_ssd_ext4_files and not air62_ssd_ext4_walk:
        raise ValueError("Air6,2 file inspection requires directory traversal")
    if air62_ssd_ext4_walk and not air62_ssd_ext4_super:
        raise ValueError("Air6,2 directory traversal requires the ext4 superblock proof")
    if air62_ssd_ext4_super and (air62_ssd_efi_fat32 or not air62_ssd_partition_read):
        raise ValueError("Air6,2 ext4 requires partition reads without the FAT32 trial")
    if air62_ssd_efi_fat32 and not air62_ssd_partition_read:
        raise ValueError("EFI FAT32 requires Air6,2 partition reads")
    if air62_ssd_partition_read and not air62_ssd_probe_volume:
        raise ValueError("Air6,2 partition reads require a probe volume")
    if air62_ssd_probe_volume is not None:
        revision = ((14 if air62_ssd_auto else 13) if air62_ssd_desktop else
                    (12 if air62_ssd_auto else 11) if air62_ssd_general else
                    10 if air62_ssd_auto else 9 if air62_ssd_browse else 7 if air62_ssd_ext4_ranges else 6 if air62_ssd_ext4_files else
                    5 if air62_ssd_ext4_walk else 4 if air62_ssd_ext4_super else
                    3 if air62_ssd_efi_fat32 else 2 if air62_ssd_partition_read else 1)
        if air62_desktop_volume is not None:
            revision = (29 if air62_saved else 28 if air62_wifi else 27 if air62_present else 26 if air62_motion else 25 if air62_flip else 24 if air62_map else 23 if air62_ggtt else 22 if air62_backing else 21 if air62_scanout else
                        18 if air62_ssd_first else 19 if air62_home_trial else 20)
        elif air62_ssd_session:
            revision = 16 if air62_ssd_auto else 15
        version62 = air62_ssd_version(revision, air62_ssd_probe_volume, air62_ssd_run)
        if (not AIR62_SSD_RE.fullmatch(version62) or version != CONFIG_VERSION or startup_journal or
                wifi_firmware_package or wifi_wpa5_pmk or air61_ssd_probe_volume is not None):
            raise ValueError("Air6,2 SSD probe requires a standalone RAM profile")
        version = version62
    if air61_ssd_discovery and not air61_ssd_partition_read:
        raise ValueError("Air6,1 normal discovery requires the partition-read profile")
    if air61_ssd_partition_read and not air61_ssd_reset:
        raise ValueError("Air6,1 partition reads require the port 0 SATA reset")
    if air61_ssd_reset and not air61_ssd_port_state:
        raise ValueError("Air6,1 SATA reset requires port-state tracing")
    if air61_ssd_port_state and not air61_ssd_probe_volume:
        raise ValueError("AHCI port-state capture requires an Air6,1 SSD probe volume")
    if air61_work_proof is not None and (not air61_ssd_probe_volume or air61_ssd_port_state):
        raise ValueError("Internal work partition requires its own SSD profile and evidence volume")
    if air61_ssd_probe_volume is not None:
        if version != CONFIG_VERSION or startup_journal or wifi_firmware_package or wifi_wpa5_pmk:
            raise ValueError("Air6,1 SSD probe is a standalone boot profile")
        revision = 5 if air61_ssd_discovery else 4 if air61_ssd_partition_read else 3 if air61_ssd_reset else 2 if air61_ssd_port_state else 1
        version = f"ram-usb-v{revision}-air61-ssd-{air61_ssd_probe_volume}"
        if air61_work_proof is not None:
            version = f"ram-usb-v1-air61-work-{air61_ssd_probe_volume}-{air61_work_proof}"
        if not (AIR61_SSD_RE.fullmatch(version) or AIR61_WORK_RE.fullmatch(version)):
            raise ValueError("Invalid Air6,1 SSD evidence volume")
    if air72_ssd_write and air72_ssd_probe_volume is None:
        raise ValueError("Air7,2 SSD writes require a USB workspace")
    if air72_ssd_probe_volume is not None:
        if version != CONFIG_VERSION or startup_journal or wifi_firmware_package or wifi_wpa5_pmk:
            raise ValueError("Choose the standalone Air7,2 SSD check")
        mode = "write-" if air72_ssd_write else ""
        version = f"ram-usb-v1-air72-ssd-{mode}{air72_ssd_probe_volume}"
        if not re.fullmatch("[0-9a-f]{8}",air72_ssd_probe_volume):
            raise ValueError("Invalid Air7,2 evidence volume")
    if pro81_wifi_desktop:
        if version != CONFIG_VERSION or startup_journal or wifi_firmware_package or wifi_wpa5_pmk:
            raise ValueError("Choose the standalone MacBook Wi-Fi desktop profile")
        version = PRO81_WIFI_DESKTOP_VERSION
    sources = {
        "loader/BOOTX64.EFI": ROOT / "build/limine-binary/BOOTX64.EFI",
        "srvros.elf": ROOT / ("build/intel-edp-peer-dma/srvros.elf" if intel_edp_span_handoff in PEER_EDP_MODES else "build/intel-edp-alias-flip/srvros.elf" if intel_edp_span_handoff == "flip" else "build/intel-edp-span-drain/srvros.elf" if intel_edp_span_handoff == "drain" else "build/intel-edp-baseline/srvros.elf" if intel_edp_baseline or intel_edp_cycle or intel_edp_flr_preflight or intel_edp_dark_well or intel_edp_pci_hold or intel_edp_dark_pwm or intel_edp_dark_pps or intel_edp_span_handoff else "build/intel-stolen/srvros.elf" if intel_stolen_capture else "build/intel-bcs-context/srvros.elf" if intel_bcs_context else "build/intel-gt-arena/srvros.elf" if intel_gt_arena else "build/intel-gt-flush/srvros.elf" if intel_gt_flush else "build/intel-gt-aux/srvros.elf" if intel_gt_aux else "build/intel-gt-primary/srvros.elf" if intel_gt_primary else "build/intel-gt-range/srvros.elf" if intel_gt_range else "build/intel-gt-memory/srvros.elf" if intel_gt_memory else "build/intel-gt-practical/srvros.elf" if intel_gt_practical else "build/intel-gt-seconds/srvros.elf" if intel_gt_seconds else "build/intel-gt-bootstrap/srvros.elf" if intel_gt_bootstrap else "build/intel-command-ownership/srvros.elf" if intel_command_ownership else "build/intel-command-memory/srvros.elf" if intel_command_memory else "build/intel-ggtt-native/srvros.elf" if intel_ggtt_invalidate else "build/intel-vtd-drain/srvros.elf" if intel_vtd_drain else "build/intel-source-audit/srvros.elf" if intel_source_audit else "build/intel-source-engines/srvros.elf" if intel_source_engines else "build/intel-source-requester/srvros.elf" if intel_source_requester else "build/intel-startup-transfer/srvros.elf" if intel_startup_transfer else "build/intel-startup-buffers/srvros.elf" if intel_startup_buffers else "build/intel-startup-source/srvros.elf" if intel_startup_source else "build/intel-nonzero-source/srvros.elf" if intel_nonzero_source else "build/intel-nonzero-reset/srvros.elf" if intel_nonzero_reset else "build/intel-entry-requester/srvros.elf" if intel_entry_requester else "build/intel-ring-reset/srvros.elf" if intel_ring_reset else "build/intel-ring-entry/srvros.elf" if intel_ring_entry else "build/intel-ring-transition/srvros.elf" if intel_ring_transition else "build/intel-joint-admit/srvros.elf" if intel_joint_admit else "build/intel-hda-shutdown/srvros.elf" if intel_hda_shutdown else "build/intel-memory/srvros.elf" if (intel_memory_capture or intel_memory_fixture) else "build/intel-gpu-hold/srvros.elf" if intel_gpu_hold else "build/intel-joint/srvros.elf" if intel_joint else "build/intel-rehold/srvros.elf" if intel_rehold else "build/intel-held-interval/srvros.elf" if intel_held_interval else "build/intel-held-reset/srvros.elf" if intel_held_reset else "build/intel-held-requester/srvros.elf" if intel_held_requester else "build/intel-requester/srvros.elf" if intel_requester else "build/intel-engine-prepare/srvros.elf" if intel_engine_prepare else "build/intel-takeover/srvros.elf" if intel_takeover_preflight else "build/intel-bcs-shutdown/srvros.elf" if intel_bcs_shutdown_trial else "build/intel-shutdown/srvros.elf" if intel_shutdown_trial else "build/air61-register-sample/srvros.elf" if haswell_register_sample else "build/air61-read-window/srvros.elf" if haswell_read_qualification else "build/intel-bcs-reset/srvros.elf" if intel_bcs_reset_trial else "build/intel-reset-ready/srvros.elf" if intel_reset_ready_trial else "build/intel-completion/srvros.elf" if intel_completion_audit else "build/intel-readers/srvros.elf" if intel_reader_audit else "build/intel-hda-lease/srvros.elf" if intel_hda_lease_trial else "build/intel-hda-owner/srvros.elf" if intel_hda_owner_trial else "build/intel-hda/srvros.elf" if intel_hda_capture else "build/intel-blitter/srvros.elf" if intel_blitter_trial else "build/intel-engines/srvros.elf" if intel_engine_capture else "build/intel-wake/srvros.elf" if intel_wake_trial else "build/ap-probe/srvros.elf" if (haswell_firmware_capture or haswell_backing_capture or ap_ownership_test or ap_timer_test or ap_coordinated_c3) else "build/acpi-air71-battery/srvros.elf" if battery_capture in ("air71", "air71-smbus", "air71-ac", "air71-monitor", "air71-home-ac") else "build/acpi-air61-battery/srvros.elf" if battery_air61 else "build/acpi-battery/srvros.elf" if (desktop_battery or battery_capture or battery_transitions or battery_service or battery_usb_read or battery_usb_write or battery_filesystem or battery_desktop or battery_text or battery_load or battery_app_files or battery_controls or battery_query or battery_smbus or battery_smbus_files or battery_home or battery_home_session or battery_home_desktop or battery_home_transitions or battery_home_work) else "build/kernel/srvros.elf"),
        "initramfs.tar": ROOT / "build/initramfs.tar",
    }
    profiles = [key for key in ("unified", "home", "interactive", "apps", "forced", "live", "present", "broker", "composite", "immediate", "startup", "motion", "dual", "pair", "flip", "rehearse", "park", "wake", "route", "opregion", "gt", "bind", "series", "sample", "window",
                                "alias", "ecam", "display")
                if os.environ.get("SRVROS_PRO112_" + key.upper()) == "1"]
    battery_profiles = [key for key in ("info", "values", "desktop")
                        if os.environ.get("SRVROS_PRO112_BATTERY_" + key.upper()) == "1"]
    wifi112 = os.environ.get("SRVROS_PRO112_WIFI") == "1"
    if wifi112 and (profiles != ["unified"] or battery_profiles):
        raise ValueError("Pro11,2 Wi-Fi requires Unified Home without battery diagnostics")
    if profiles == ["unified"] and not battery_profiles:
        wifi112 = wifi112 or pro112_wifi_home()
    if len(battery_profiles) > 1:
        raise ValueError("Choose one battery diagnostic")
    if battery_profiles and profiles != ["unified"]:
        raise ValueError("Pro11,2 battery selection requires the Unified Retina trial")
    if profiles:
        if len(profiles) != 1:
            raise ValueError("Choose one Pro11,2 diagnostic")
        if not desktop_retina or version != f"ram-usb-v1-retina-desktop-{desktop_volume}":
            raise ValueError("Pro11,2 display observation requires the dedicated Retina trial")
        profile = "interactive" if profiles[0] in ("home","unified") else profiles[0]
        if profile in ("interactive", "apps", "forced", "live", "present", "broker", "composite", "immediate", "startup", "motion", "dual", "pair", "flip", "rehearse", "park", "wake", "route", "opregion", "gt", "bind", "series", "sample"):
            token = profile if profile in ("sample", "wake", "park", "rehearse", "flip", "pair", "dual", "motion", "startup", "immediate", "composite", "broker", "present", "live", "forced", "apps", "interactive") else "series"
            if profiles[0]=="home": token="interactive-home"
            if profiles[0]=="unified": token="interactive-home-unified"
            version = f"ram-usb-v1-retina-pro112-{token}-desktop-{desktop_volume}"
        if profiles == ["unified"]:
            # Keep the metadata-only and bounded value builds explicit.
            profile = "wifi" if wifi112 else "battery-" + (battery_profiles[0] if battery_profiles else "desktop")
        sources["srvros.elf"] = ROOT / "build" / ("pro112-" + profile) / "srvros.elf"
    elif pro121_wake or pro121_auto:
        image = ROOT / ("build/pro121-auto" if pro121_auto else "build/pro121-wake")
        sources["srvros.elf"] = image / "srvros.elf"
        if pro121_auto:
            sources["initramfs.tar"] = image / "initramfs.tar"
        if digest(sources["loader/BOOTX64.EFI"]) != PRO121_WAKE_LOADER:
            raise ValueError("Unexpected Pro wake EFI loader")
    elif ap_platform_audit and version == "ram-usb-v1-ap-platform-laptop-probe-6ada85bb":
        sources["srvros.elf"] = ROOT / "build/air71-platform/srvros.elf"
    elif ap_package_audit and version == "ram-usb-v1-ap-package-laptop-probe-6ada85bb":
        sources["srvros.elf"] = ROOT / "build/air71-package/srvros.elf"
    elif ap_coordinated_c3 and version == "ram-usb-v1-ap-c3-laptop-probe-6ada85bb":
        sources["srvros.elf"] = ROOT / "build/air71-c3/srvros.elf"
    elif ap_timer_test == "allidle":
        if version != "ram-usb-v1-ap-allidle-laptop-probe-6ada85bb-auto-return":
            raise ValueError("Wrong Air7,1 allidle wake profile")
        sources["srvros.elf"] = ROOT / "build/air71-allidle/srvros.elf"
    elif ap_timer_test == "cycles":
        if version != "ram-usb-v1-ap-cycles-laptop-probe-6ada85bb-auto-return":
            raise ValueError("Wrong Air7,1 cycles wake profile")
        sources["srvros.elf"] = ROOT / "build/air71-cycles/srvros.elf"
    elif ap_timer_test == "single":
        if version != "ram-usb-v1-ap-single-laptop-probe-6ada85bb-auto-return":
            raise ValueError("Wrong Air7,1 single wake profile")
        sources["srvros.elf"] = ROOT / "build/air71-single/srvros.elf"
    elif ap_timer_test:
        if version != "ram-usb-v1-ap-timer-laptop-probe-6ada85bb-auto-return":
            raise ValueError("Wrong Air7,1 timer profile")
        sources["srvros.elf"] = ROOT / "build/air71-ap-timer/srvros.elf"
    elif air72_peer_idle:
        if version != AIR72_PEER:
            raise ValueError("Wrong Air7,2 secondary core profile")
        sources["srvros.elf"] = ROOT / "build/air72-peer/srvros.elf"
    elif ap_ownership_test and version == "ram-usb-v1-ap-owner-laptop-probe-6ada85bb-auto-return":
        sources["srvros.elf"] = ROOT / "build/air71-ap/srvros.elf"
    elif air71_cpu_wake:
        if version != ("ram-usb-v1-mwait-c3-laptop-probe-6ada85bb" if mwait_deep_test else "ram-usb-v35-laptop-probe-6ada85bb"):
            raise ValueError("Wrong Air7,1 wake capture profile")
        sources["srvros.elf"] = ROOT / "build/air71-cpu-wake/srvros.elf"
    elif haswell_desktop:
        sources["srvros.elf"] = ROOT / "build/air61-desktop/srvros.elf"
    elif haswell_motion:
        sources["srvros.elf"] = ROOT / "build/air61-motion/srvros.elf"
    elif haswell_stationary:
        sources["srvros.elf"] = ROOT / "build/air61-stationary/srvros.elf"
    elif haswell_flip_once:
        sources["srvros.elf"] = ROOT / "build/air61-flip/srvros.elf"
    elif haswell_rehearse:
        sources["srvros.elf"] = ROOT / "build/air61-rehearse/srvros.elf"
    elif haswell_park_once:
        sources["srvros.elf"] = ROOT / "build/air61-park/srvros.elf"
    elif haswell_wake_once:
        sources["srvros.elf"] = ROOT / "build/air61-wake/srvros.elf"
    if haswell_home:
        sources["initramfs.tar"] = ROOT / "build/air61-home/initramfs.tar"
    elif haswell_desktop:
        sources["initramfs.tar"] = ROOT / "build/air61-desktop/initramfs.tar"
    elif haswell_slots:
        sources["initramfs.tar"] = ROOT / "build/air61-slots/initramfs.tar"
    if air62_saved:
        sources["srvros.elf"] = ROOT / "build/air62-saved/srvros.elf"
    elif air62_wifi:
        sources["srvros.elf"] = ROOT / "build/air62-wifi/srvros.elf"
    elif air62_present:
        sources["srvros.elf"] = ROOT / "build/air62-present/srvros.elf"
    elif air62_motion:
        sources["srvros.elf"] = ROOT / "build/air62-motion/srvros.elf"
    elif air62_flip:
        sources["srvros.elf"] = ROOT / "build/air62-flip/srvros.elf"
    elif air62_map:
        sources["srvros.elf"] = ROOT / "build/air62-rehearse/srvros.elf"
    if air62_desktop_volume is not None and not air62_ssd_first:
        sources["initramfs.tar"] = ROOT / "build/air62-home-image/initramfs.tar"
    elif air62_ssd_browse:
        sources["initramfs.tar"] = ROOT / "build/air62-ssd-image/initramfs.tar"
    if compact_trackpad:
        if not TRACKPAD_RE.fullmatch(version) or not version.startswith(("ram-usb-v10-", "ram-usb-v11-", "ram-usb-v12-", "ram-usb-v50-", "ram-usb-v150-", "ram-usb-v151-","ram-usb-v152-","ram-usb-v153-","ram-usb-v154-","ram-usb-v155-","ram-usb-v156-")):
            raise ValueError("Compact trackpad image requires v10 capture, v11 pointer, v12 gestures, v50 tap/typing or v150/v151/v152/v153/v154/v155/v156 apps")
        image = "trackpad-capture" if version.startswith("ram-usb-v10-") else "trackpad-pointer"
        if version.startswith(("ram-usb-v150-","ram-usb-v151-","ram-usb-v152-","ram-usb-v153-","ram-usb-v154-","ram-usb-v155-","ram-usb-v156-")): image="air62-desktop-image"
        sources["initramfs.tar"] = ROOT / "build" / image / "initramfs.tar"
    if pro121_events or pro121_keys:
        sources["initramfs.tar"] = ROOT / "build/pro121-keys/initramfs.tar"
    if pro121_home:
        sources["srvros.elf"] = ROOT / "build/pro121-home/srvros.elf"
        sources["initramfs.tar"] = ROOT / "build/pro121-home/initramfs.tar"
        if digest(sources["loader/BOOTX64.EFI"]) != PRO121_WAKE_LOADER:
            raise ValueError("Unexpected Pro EFI loader")
    if ehci_display_mode == "regular":
        sources["initramfs.tar"] = ROOT / "build/pro81-regular/srvros.exfat"
    elif ehci_display_mode:
        sources["srvros.elf"] = ROOT / f"build/pro81-{ehci_display_mode}/srvros.elf"
    home = air_desktop_host() if desktop_volume and HOME_RE.fullmatch(version) else None
    if air_bcm4360 in ("desktop-ssd-check", "desktop-ssd-rw", "desktop-ssd-files") and home != AIR_HOME:
        raise ValueError("The SSD profile requires MacBookAir7,2 Home")
    if air_bcm4360=="desktop-usb-writes" and home!=AIR_HOME:
        raise ValueError("The USB write trial requires MacBookAir7,2 Home")
    air61_guide = air_bcm4360 == "desktop-profiles-guide"
    if air61_guide:
        air_bcm4360 = "desktop-profiles"
    air61_wifi = air_bcm4360 in ("desktop", "desktop-profiles") and not home and air61_desktop_host()
    if air_bcm4360 == "desktop-profiles" and (not air61_wifi or version != f"ram-usb-v22-desktop-{desktop_volume}"):
        raise ValueError("Saved Wi-Fi profile staging requires MacBookAir6,1 Home")
    if air_bcm4360 in ("sustain", "discover", "dhcp", "http", "worker", "endurance", "gateway", "wifi", "reconnect", "connected", "daily", "saved", "savedcheck") and home != AIR71_HOME:
        raise ValueError("This BCM4360 mode requires MacBookAir7,1")
    if air_bcm4360 and home == AIR71_HOME:
        if air_bcm4360 in ("tx-hold", "probe-once", "associate", "wpa-proof", "dhcp", "http", "worker", "endurance", "gateway", "wifi", "reconnect", "connected", "daily", "saved", "savedcheck") and desktop_volume != "6ada85bb":
            raise ValueError("Air7,1 transmit testing requires the verified workspace")
        if air_bcm4360 not in ("attach", "prepare", "receive", "sustain", "discover", "tx-hold", "probe-once", "associate", "wpa-proof", "dhcp", "http", "worker", "endurance", "gateway", "wifi", "reconnect", "connected", "daily", "saved", "savedcheck") or version != f"ram-usb-v22-desktop-{desktop_volume}":
            raise ValueError("MacBookAir7,1 permits only BCM4360 attach, prepare, receive, sustain, discover, tx-hold, probe-once, associate, wpa-proof, dhcp, http, worker, endurance, gateway, wifi or reconnect")
        home = {"attach": AIR71_ATTACH, "prepare": AIR71_PREPARE, "receive": AIR71_RECEIVE,
                "sustain": AIR71_SUSTAIN, "discover": AIR71_DISCOVER, "tx-hold": AIR71_HOLD,
                "probe-once": AIR71_PROBE, "associate": AIR71_ASSOC, "wpa-proof": AIR71_WPA, "dhcp": AIR71_DHCP, "http": AIR71_HTTP, "worker": AIR71_WORKER, "endurance": AIR71_ENDURANCE, "gateway": AIR71_GATEWAY, "wifi": AIR71_WIFI, "reconnect": AIR71_RECONNECT, "connected": AIR71_CONNECTED, "daily": AIR71_DAILY, "saved": AIR71_SAVED, "savedcheck": AIR71_SAVEDCHECK}[air_bcm4360]
    elif air_bcm4360 and home != AIR_HOME and not air61_wifi:
        if (home or air_bcm4360 not in AIR61_RADIO or not air61_desktop_host()
                or version != f"ram-usb-v22-desktop-{desktop_volume}"):
            raise ValueError("BCM4360 requires MacBookAir7,2 or MacBookAir6,1 attach/prepare/receive/tx-hold/probe-once/associate/wpa-proof/check/home")
        home = AIR61_RADIO[air_bcm4360]
    if (air71_keylight or air71_keylight_range) and (home!=AIR71_HOME or version!=f"ram-usb-v55-desktop-{desktop_volume}"):
        raise ValueError("Unexpected keyboard light parent")
    if air_edimax_package and home != AIR_HOME:
        raise ValueError("Edimax Home requires MacBookAir7,2")
    if air61_idle_trial:
        if not desktop_volume or version != f"ram-usb-v22-desktop-{desktop_volume}" or not air61_desktop_host():
            raise ValueError("Idle wake trial requires ordinary Air6,1 Home")
        if air61_idle_trial is not True and air61_idle_trial != "adaptive":
            raise ValueError("Unknown Air6,1 idle policy")
        version = f"ram-usb-v{4 if air61_idle_trial == 'adaptive' else 3}-air61-home-{desktop_volume}"
        sources["srvros.elf"] = ROOT / "build/air61-idle/srvros.elf"
        sources["initramfs.tar"] = ROOT / "build/air61-home/initramfs.tar"
    elif home in (AIR71_ATTACH, AIR71_PREPARE, AIR71_RECEIVE, AIR71_SUSTAIN, AIR71_DISCOVER, AIR71_HOLD, AIR71_PROBE, AIR71_ASSOC, AIR71_WPA, AIR71_DHCP, AIR71_HTTP, AIR71_WORKER, AIR71_ENDURANCE, AIR71_GATEWAY, AIR71_WIFI, AIR71_RECONNECT, AIR71_CONNECTED, AIR71_DAILY, AIR71_SAVED, AIR71_SAVEDCHECK):
        version = version.replace("ram-usb-", home, 1)
        sources["srvros.elf"] = ROOT / f"build/air71-{air_bcm4360}/srvros.elf"
        sources[AIR_HANDOFF] = ROOT / "build/intel-gt-air71/AIRBOOT.EFI"
    elif home in AIR61_RADIO.values():
        sources["initramfs.tar"] = ROOT / "build/air61-home/initramfs.tar"
        version = version.replace("ram-usb-", home, 1)
        sources["srvros.elf"] = ROOT / "build/air72-bcm4360/srvros.elf"
        sources[AIR_HANDOFF] = ROOT / "build/intel-gt-early/AIRBOOT.EFI"
    elif desktop_volume and version == f"ram-usb-v22-desktop-{desktop_volume}" and air61_desktop_host():
        # Only ordinary staging follows this host's explicit package selection.
        if not home and not air_bcm4360 and (ROOT / "build/air61-wifi/home.enabled").is_file():
            air_bcm4360 = "desktop-profiles"
            air61_wifi = True
        revision = 7 if air_bcm4360 == "desktop-profiles" else 6 if air61_wifi else 5
        version = f"ram-usb-v{revision}-air61-home-{desktop_volume}"
        sources["srvros.elf"] = ROOT / ("build/air61-wifi/srvros.elf" if air61_wifi else "build/air61-services/srvros.elf")
        sources["initramfs.tar"] = ROOT / "build/air61-home/initramfs.tar"
    elif desktop_volume and version == f"ram-usb-v22-desktop-{desktop_volume}" and pro112_desktop_host():
        # Match Unified Home qualification, including the local Wi-Fi package.
        version = f"ram-usb-v1-retina-pro112-interactive-home-unified-desktop-{desktop_volume}"
        wifi112 = pro112_wifi_enabled()
        sources["srvros.elf"] = ROOT / "build" / ("pro112-wifi" if wifi112 else "pro112-battery-desktop") / "srvros.elf"
    elif home == AIR71_HOME:
        version = version.replace("ram-usb-", AIR71_HOME, 1)
        if air71_keylight or air71_keylight_range:
            version = version.replace("v55-", "v55-range-" if air71_keylight_range else "v55-keys-", 1)
        kernel = "air71-services" if desktop_services else "air71-desktop"
        sources["srvros.elf"] = ROOT / "build" / kernel / "srvros.elf"
        sources[AIR_HANDOFF] = ROOT / "build/intel-gt-air71/AIRBOOT.EFI"
    elif home == AIR_HOME:
        # Only an explicit local package selection opts ordinary Home into
        # the private image. Never infer consent from a leftover test ELF.
        if (not air_bcm4360 and not air_edimax_package and version.startswith("ram-usb-v22-desktop-")
                and (ROOT / "build/air72-bcm4360/home.enabled").is_file()):
            air_bcm4360 = "desktop"
        if air_bcm4360:
            profile = "desktop" if air_bcm4360 in ("desktop-guide", "desktop-sleep", "desktop-lid", *AIR72_PREFLIGHT_MODES, "desktop-usb-guide", "desktop-ssd-check", "desktop-ssd-rw", "desktop-ssd-files", "desktop-usb-writes") else air_bcm4360
            prefix = AIR_BCM4360_MODES[profile][0]
            kernel = {"park": "air72-park", "idle": "air72-idle", "rc6": "air72-rc6"}.get(air_bcm4360, "air72-bcm4360")
            if air_bcm4360=="desktop-usb-writes":
                kernel="air72-usb-writes"
            sources["srvros.elf"] = ROOT / "build" / kernel / "srvros.elf"
        else:
            prefix = (AIR_EDIMAX_SURPRISE if air_edimax_surprise else
                      AIR_EDIMAX_REPLUG if air_edimax_replug else
                      AIR_EDIMAX_AUTO if air_edimax_auto else
                      AIR_EDIMAX if air_edimax_package else AIR_HOME)
            sources["srvros.elf"] = ROOT / "build/air72-desktop/srvros.elf"
        version = version.replace("ram-usb-", prefix, 1)
        sources[AIR_HANDOFF] = ROOT / "build/intel-gt-early/AIRBOOT.EFI"
    elif intel_gt_flush in ("desktop", "scanout", "handoff", "wake-check", "wake-check-vcs1", "wake-check-vcs1-wpulse", "wake-check-vcs1-hreset", "wake-check-vcs1-hwake", "wake-check-vcs1-widget", "wake-check-vcs1-vendor", "wake-check-vcs1-transfer", "wake-check-vcs1-d3idle", "wake-check-vcs1-d3hot", "wake-check-vcs1-preack", "wake-check-vcs1-crst", "wake-check-vcs1-restart", "wake-check-vcs1-routes", "wake-check-vcs1-codec", "wake-check-vcs1-bcs", "wake-check-vcs1-pch", "wake-check-vcs1-c7s", "wake-check-vcs1-depth", "wake-check-vcs1-rtc", "wake-check-rc6-idle", "wake-check-vcs1-c3", "entry-check", "ring-check"):
        if intel_gt_flush != "desktop":
            sources["initramfs.tar"] = ROOT / "build/intel-gt-scanout/initramfs.tar"
        sources["srvros.elf"] = ROOT / f"build/intel-gt-{intel_gt_flush}/srvros.elf"
        if air71_helper and intel_gt_flush in ("desktop", "scanout"):
            sources["srvros.elf"] = ROOT / f"build/intel-gt-air71-{intel_gt_flush}/srvros.elf"
        sources[AIR_HANDOFF] = ROOT / ("build/intel-gt-air71/AIRBOOT.EFI" if air71_helper else "build/intel-gt-early/AIRBOOT.EFI")
    elif intel_gt_flush:
        sources[AIR_HANDOFF] = ROOT / "build/intel-gt-flush/AIRBOOT.EFI"
    if intel_edp_span_handoff == "peer-preflight":
        sources[AIR_PEER] = ROOT / "build/intel-air-peer-preflight/AIRPEER.EFI"
    STAGE.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(prefix="stage-", dir=STAGE) as tmp:
        target = Path(tmp)
        (target / "loader").mkdir()
        for name, source in sources.items():
            if wifi112 and name == "srvros.elf":
                (target / name).touch(mode=0o600)
                shutil.copyfile(source, target / name)
            elif pro81_wifi_desktop and name == "initramfs.tar":
                private = target / name
                private.touch(mode=0o600)
                shutil.copyfile(source, private)
                with tarfile.open(private, "a", format=tarfile.USTAR_FORMAT) as image:
                    add_bcm4331_assets(image, ehci_bcm4331_profile, True, ehci_bcm4331_station_key)
            elif ehci_bcm4331_firmware and name == "initramfs.tar":
                with tarfile.open(target / name, "w", format=tarfile.USTAR_FORMAT) as image:
                    add_bcm4331_assets(image, ehci_bcm4331_profile, ehci_bcm4331_station, ehci_bcm4331_station_key)
                if ehci_bcm4331_station_key is not None:
                    (target / name).chmod(0o600)
            elif ehci_display_mode == "regular" and name == "initramfs.tar":
                with tarfile.open(target / name, "w", format=tarfile.USTAR_FORMAT) as image:
                    member = tarfile.TarInfo("srvros.exfat")
                    member.size = source.stat().st_size
                    with source.open("rb") as volume:
                        image.addfile(member, volume)
            elif ehci_profiles and not (ehci_display_mode == "desktop" or ehci_lid_desktop or ehci_lid_regular or ehci_lid_wired or ehci_lid_wifi or ehci_sdxc_desktop) and name == "initramfs.tar":
                (target / name).write_bytes(EHCI_TRIAL_INITRAMFS)
            elif (ehci_display_mode == "desktop" or ehci_desktop_volume is not None or ehci_lid_desktop or ehci_lid_regular or ehci_lid_wired or ehci_lid_wifi or ehci_sdxc_desktop) and name == "initramfs.tar":
                with tarfile.open(target / name, "w", format=tarfile.USTAR_FORMAT) as image:
                    executables = tuple((ROOT / "build/userspace" / f"{Path(member).name}.elf").read_bytes()
                                        for member in EHCI_DESKTOP_FILES[:-1])
                    checklist = PRO81_PRESENT_CHECKLIST if ehci_display_mode == "desktop" else EHCI_LID_WIFI_SETTINGS_CHECKLIST if ehci_lid_wifi else EHCI_LID_WIRED_CHECKLIST if ehci_lid_wired else EHCI_LID_REGULAR_CHECKLIST if ehci_lid_regular else EHCI_LID_DESKTOP_CHECKLIST if ehci_lid_desktop else (
                        EHCI_SDXC_FILES_CHECKLIST if ehci_sdxc_desktop else
                        EHCI_DESKTOP_WIRED_CHECKLISTS[ehci_desktop_wired] if ehci_desktop_wired else
                        EHCI_DESKTOP_WIFI_STARTUP_CHECKLIST if ehci_desktop_wifi_startup else
                        EHCI_DESKTOP_WIFI_RANGE_CHECKLIST if ehci_desktop_wifi_range else
                        EHCI_DESKTOP_WIFI_GAP_CHECKLIST if ehci_desktop_wifi_gap else
                        EHCI_DESKTOP_WIFI_LOSS_CHECKLIST if ehci_desktop_wifi_loss else
                        EHCI_DESKTOP_WIFI_CHECKLIST if ehci_desktop_wifi else
                        EHCI_DESKTOP_ETHERNET_CHECKLIST if ehci_desktop_ethernet else
                        EHCI_DESKTOP_AUDIO_CHECKLIST if ehci_desktop_audio else
                        EHCI_DESKTOP_BRIGHTNESS_CHECKLIST if ehci_desktop_brightness else
                        EHCI_DESKTOP_CURSOR_CHECKLIST if ehci_desktop_cursor else
                        EHCI_DESKTOP_FILE_CHECKLIST if ehci_desktop_file else EHCI_DESKTOP_GESTURE_CHECKLIST)
                    opens_system = ehci_desktop_telemetry or ehci_desktop_battery
                    files = EHCI_DESKTOP_WIFI_FILES if ehci_desktop_wifi else EHCI_DESKTOP_ETHERNET_FILES if ehci_desktop_ethernet else (
                        EHCI_DESKTOP_FILES[:-1] if opens_system else EHCI_DESKTOP_FILES)
                    items = executables if opens_system else (*executables, checklist)
                    for member, data in zip(files, items):
                        item = tarfile.TarInfo(member)
                        item.mode = 0o755 if member.startswith("fat/bin/") else 0o644
                        item.size = len(data)
                        image.addfile(item, io.BytesIO(data))
                    if ehci_desktop_wifi or ehci_lid_wifi:
                        add_bcm4331_assets(image, ehci_bcm4331_profile, True, ehci_bcm4331_station_key)
                if ehci_desktop_wifi or ehci_lid_wifi:
                    (target / name).chmod(0o600)
            elif name == "initramfs.tar" and not air62_ssd_browse and (air72_ssd_probe_volume is not None or air62_ssd_probe_volume is not None or air61_ssd_probe_volume is not None):
                (target / name).write_bytes(EMPTY_INITRAMFS)
            elif name == "initramfs.tar":
                copy_sparse_image(source, target / name)
                if air_bcm4360 in AIR72_PREFLIGHT_MODES:
                    add_air72_preflight(target / name, air_bcm4360)
                elif air_bcm4360 == "desktop-lid":
                    add_home_guide(target / name, AIR72_LID_GUIDE, sleep=True)
                elif air_bcm4360 in ("desktop-guide", "desktop-sleep"):
                    add_air72_home_guide(target / name, sleep=air_bcm4360 == "desktop-sleep")
                elif air_bcm4360 in ("desktop-ssd-rw", "desktop-ssd-files"):
                    add_home_guide(target / name, b"Ubuntu ext4 rw\n", "Home-ssd-rw")
                    if air_bcm4360 == "desktop-ssd-files":
                        add_home_guide(target / name, secrets.token_hex(8).encode(), "Home-ssd-files")
                elif air_bcm4360 == "desktop-ssd-check":
                    add_home_guide(target / name, b"Files\n", "Home-ssd-check")
                elif air_bcm4360 == "desktop-usb-guide":
                    add_home_guide(target / name, AIR72_USB_GUIDE)
                elif air_bcm4360=="desktop-usb-writes":
                    request=(ROOT/"build/air72-usb-writes/targets.bin").read_bytes()
                    add_usb_write_trial(target/name,request)
                elif air61_guide:
                    add_home_guide(target / name, AIR61_HOME_GUIDE)
                shutil.copymode(source, target / name)
            else:
                shutil.copyfile(source, target / name)
        if pro121_wifi_start or pro121_wifi_copy or pro121_wifi_rings or pro121_wifi_control:
            (target / "initramfs.tar").chmod(0o600)
            add_bcm43602(target / "initramfs.tar")
        if pro121_home or home or air72_ssd_probe_volume or air62_ssd_probe_volume or air61_ssd_port_state or air61_work_proof is not None:
            # Keep the unstripped build locally. Strip only the EFI copy
            # before hashing it, retaining symbols for exact-stage VM checks.
            subprocess.run(["objcopy", "--strip-debug", str(target / "srvros.elf")], check=True)
        if pro121_home:
            check_pro121_home_pair((target / "srvros.elf").read_bytes(), (target / "initramfs.tar").read_bytes())
        from wifi_wpa5_credentials import verify_initramfs as verify_private_pmk
        if wifi_wpa5 or wifi_stream5 or air_edimax_package:verify_private_pmk(target / "initramfs.tar",False)
        if wifi_firmware_package or air_edimax_package:
            from wifi_firmware_package import add_to_initramfs
            add_to_initramfs(Path(air_edimax_package or wifi_firmware_package), target / "initramfs.tar")
        if wifi_wpa5 or wifi_stream5:
            from wifi_wpa5_credentials import add_to_initramfs as add_private_pmk
            add_private_pmk(Path(wifi_wpa5_pmk),target / "initramfs.tar")
        if rtl8822bu_firmware is not None:
            from rtl8822bu_firmware import add_to_initramfs as add_netgear
            add_netgear(Path(rtl8822bu_firmware), target / "initramfs.tar")
        if rtl8822bu_phy is not None:
            from rtl8822bu_phy import add_to_initramfs as add_netgear_phy
            add_netgear_phy(Path(rtl8822bu_phy), target / "initramfs.tar")
        if rtl8188cu_firmware is not None:
            from rtl8188cu_firmware import add_to_initramfs as add_realtek
            add_realtek(Path(rtl8188cu_firmware), target / "initramfs.tar")
        if rtl8188cu_passive is not None:
            from rtl8188cu_passive import add_to_initramfs as add_realtek_passive
            add_realtek_passive(Path(rtl8188cu_passive), target / "initramfs.tar")
        if rtl8822bu_wpa2 is not None:
            from rtl8188cu_credentials import add_to_initramfs as add_netgear_credential
            add_netgear_credential(rtl8822bu_wpa2, target / "initramfs.tar", netgear=True)
        if rtl8188cu_wpa2 is not None:
            from rtl8188cu_credentials import add_to_initramfs as add_realtek_credential
            add_realtek_credential(rtl8188cu_wpa2, target / "initramfs.tar")
        if startup_journal:
            from startup_journal import add_to_initramfs as add_startup_journal
            add_startup_journal(Path(startup_journal), target / "initramfs.tar")
        hashes = {name: digest(target / name) for name in sources}
        git_head = subprocess.check_output(["git", "rev-parse", "HEAD"], cwd=ROOT, text=True).strip()
        bind_source = bool(home or air72_ssd_probe_volume) or intel_engine_prepare or intel_stolen_capture in ("scanout-range","private-range","firmware-import","submission-guard") or intel_edp_baseline or intel_edp_cycle or intel_edp_flr_preflight or intel_edp_dark_well or intel_edp_pci_hold or intel_edp_dark_pwm or intel_edp_dark_pps or intel_edp_span_handoff or intel_gt_range or intel_gt_primary or intel_gt_aux or intel_gt_flush
        release = release_id(hashes, version, source=git_head if bind_source else None)
        (target / "limine.conf").write_text(limine_config(release, version))
        # GRUB splits the EFI file path into directory and filename nodes.
        # Limine 11 reads only the first node, so it searches one level up.
        # Keep both locations for GRUB and firmware with a single path node.
        shutil.copyfile(target / "limine.conf", target / "loader/limine.conf")
        hashes["limine.conf"] = digest(target / "limine.conf")
        hashes["loader/limine.conf"] = hashes["limine.conf"]
        manifest = {"release": release, "sha256": hashes, "config_version": version,
                    "git_head": git_head,
                    "git_dirty": bool(subprocess.check_output(["git", "status", "--porcelain"], cwd=ROOT))}
        if home:
            manifest.update(efi_config_handoff=1, efi_trace_version=1)
        if intel_edp_span_handoff in ("one", "drain"):
            manifest["span_handoff_version"] = 3 if intel_edp_span_handoff == "drain" else 2
        if intel_edp_span_handoff == "flip":
            manifest["alias_flip_version"] = ALIAS_FLIP_VERSION
        if intel_edp_span_handoff in PEER_EDP_MODES:
            manifest["peer_dma_boot_version"] = PEER_DMA_BOOT_VERSION
        if intel_edp_span_handoff == "peer-preflight":
            manifest["efi_trace_version"] = 1
            manifest["air_peer_transition_version"] = 1
            manifest["air_peer_audit_version"] = 3
            manifest["air_peer_route_version"] = 1
            manifest["air_peer_lifetime_version"] = 1
            manifest["air_peer_clone_version"] = 1
            manifest["air_peer_graphics_transition_version"] = 1
        if intel_gt_flush in ("handoff", "wake-check", "wake-check-vcs1", "wake-check-vcs1-wpulse", "wake-check-vcs1-hreset", "wake-check-vcs1-hwake", "wake-check-vcs1-widget", "wake-check-vcs1-vendor", "wake-check-vcs1-transfer", "wake-check-vcs1-d3idle", "wake-check-vcs1-d3hot", "wake-check-vcs1-preack", "wake-check-vcs1-crst", "wake-check-vcs1-restart", "wake-check-vcs1-routes", "wake-check-vcs1-codec", "wake-check-vcs1-bcs", "wake-check-vcs1-pch", "wake-check-vcs1-c7s", "wake-check-vcs1-depth", "wake-check-vcs1-rtc", "wake-check-rc6-idle", "wake-check-vcs1-c3", "entry-check", "ring-check"):
            if intel_gt_flush in ("wake-check", "wake-check-vcs1", "wake-check-vcs1-wpulse", "wake-check-vcs1-hreset", "wake-check-vcs1-hwake", "wake-check-vcs1-widget", "wake-check-vcs1-vendor", "wake-check-vcs1-transfer", "wake-check-vcs1-d3idle", "wake-check-vcs1-d3hot", "wake-check-vcs1-preack", "wake-check-vcs1-crst", "wake-check-vcs1-restart", "wake-check-vcs1-routes", "wake-check-vcs1-codec", "wake-check-vcs1-bcs", "wake-check-vcs1-pch", "wake-check-vcs1-c7s", "wake-check-vcs1-depth", "wake-check-vcs1-rtc", "wake-check-rc6-idle", "wake-check-vcs1-c3", "entry-check", "ring-check"):
                manifest["wake_census_version"] = {"wake-check": 1, "wake-check-vcs1": 4, "wake-check-vcs1-wpulse": 24, "wake-check-vcs1-hreset": 23, "wake-check-vcs1-hwake": 22, "wake-check-vcs1-widget": 21, "wake-check-vcs1-vendor": 20, "wake-check-vcs1-transfer": 19, "wake-check-vcs1-d3idle": 18, "wake-check-vcs1-d3hot": 17, "wake-check-vcs1-preack": 16, "wake-check-vcs1-crst": 15, "wake-check-vcs1-restart": 14, "wake-check-vcs1-routes": 13, "wake-check-vcs1-codec": 12, "wake-check-vcs1-bcs": 11, "wake-check-vcs1-pch": 10, "wake-check-vcs1-c7s": 9, "wake-check-vcs1-depth": 8, "wake-check-vcs1-rtc": 7, "wake-check-rc6-idle": 6, "wake-check-vcs1-c3": 5, "entry-check": 2, "ring-check": 3}[intel_gt_flush]
            manifest["efi_trace_version"] = 1
            manifest["efi_config_handoff"] = 1
        elif intel_gt_flush in ("desktop", "scanout"):
            if intel_gt_flush == "desktop":
                manifest["desktop_present_version"] = 3
            manifest["native_scanout_version"] = 3
            manifest["progress_updates"] = 64
            manifest["efi_trace_version"] = 1
            manifest["efi_config_handoff"] = 1
        elif intel_gt_flush:
            manifest["efi_trace_version"] = 1
            manifest["efi_config_handoff"] = 1
            manifest["efi_eg2_clients"] = 1
            manifest["efi_eg2_panel"] = 1
            manifest["efi_gop_routes"] = 1
            manifest["efi_display_branch"] = 1
            manifest["efi_protocol_inventory"] = 1
            manifest["efi_bcs_marker"] = 1
            manifest["efi_plane_layout"] = 1
            manifest["efi_scanout_span"] = 1
            manifest["peer_dma_version"] = 2
            manifest["bcs_stop_version"] = 1
            manifest["peer_stop_version"] = 1
            manifest["gt_arbiter_version"] = 1
            manifest["cold_rc6_version"] = 3
            manifest["idle_policy_version"] = 1
            manifest["software_park_version"] = {"rc6-ggtt": 13, "rc6-drain": 15}.get(intel_gt_flush, 12)
            manifest["park_timing_file_version"] = 1
            if intel_gt_flush == "rc6-drain":
                manifest["park_dma_version"] = 4
            manifest["pipe_writer_version"] = 1
            manifest["scanout_backing_guard_version"] = 2
            manifest["boot_surface_owner_version"] = 2
        if intel_stolen_capture:manifest['stolen_progress_version']=1
        if bind_source:
            manifest["source_bound"] = True
        (target / "manifest.json").write_text(json.dumps(manifest, indent=2) + "\n")
        verify(target, release)
        destination = STAGE / release
        if destination.exists():
            verify(destination)
        else:
            target.rename(destination)
    if intel_gt_flush not in ("desktop", "scanout", "handoff", "wake-check", "wake-check-vcs1", "wake-check-vcs1-wpulse", "wake-check-vcs1-hreset", "wake-check-vcs1-hwake", "wake-check-vcs1-widget", "wake-check-vcs1-vendor", "wake-check-vcs1-transfer", "wake-check-vcs1-d3idle", "wake-check-vcs1-d3hot", "wake-check-vcs1-preack", "wake-check-vcs1-crst", "wake-check-vcs1-restart", "wake-check-vcs1-routes", "wake-check-vcs1-codec", "wake-check-vcs1-bcs", "wake-check-vcs1-pch", "wake-check-vcs1-c7s", "wake-check-vcs1-depth", "wake-check-vcs1-rtc", "wake-check-rc6-idle", "wake-check-vcs1-c3", "entry-check", "ring-check"):
        atomic_write(STAGE / "latest", (release + "\n").encode(), 0o644)
    print(f"Staged {release}: {destination}")
    if intel_gt_flush in ("desktop", "scanout", "handoff", "wake-check", "wake-check-vcs1", "wake-check-vcs1-wpulse", "wake-check-vcs1-hreset", "wake-check-vcs1-hwake", "wake-check-vcs1-widget", "wake-check-vcs1-vendor", "wake-check-vcs1-transfer", "wake-check-vcs1-d3idle", "wake-check-vcs1-d3hot", "wake-check-vcs1-preack", "wake-check-vcs1-crst", "wake-check-vcs1-restart", "wake-check-vcs1-routes", "wake-check-vcs1-codec", "wake-check-vcs1-bcs", "wake-check-vcs1-pch", "wake-check-vcs1-c7s", "wake-check-vcs1-depth", "wake-check-vcs1-rtc", "wake-check-rc6-idle", "wake-check-vcs1-c3", "entry-check", "ring-check"):
        print(f"Verify the exact stage with python3 tools/test_intel_gt_early_q35.py --release {release}")
    elif "srvros.wifi-band2g=1" in (destination/"limine.conf").read_text().split():
        print("Offline regression only: captured EW-7711MAC is 5GHz-only; this 2.4GHz profile cannot be installed")
    else:print("Install with: sudo python3 tools/hardware_boot.py install")
    return release


def grub_config(uuid, current, previous=None, *, handoff_releases=(), trace_releases=(), air_peer_releases=()):
    if not re.fullmatch(r"[0-9A-Fa-f-]+", uuid):
        raise ValueError("Unexpected EFI filesystem UUID")
    lines = ["set timeout_style=menu", "set timeout=5"]
    if trace_releases:
        lines += ["function air_mark {", '    if [ "$air_release" = "$air_expected" ]; then',
                  '        set air_state="$1"', f"        save_env -f /EFI/srvros/{air_efi_trace.GRUB} air_state",
                  "    fi", "}"]
    for role, release in (("current", current), ("previous", previous)):
        if release is None:
            continue
        if not RELEASE_RE.fullmatch(release):
            raise ValueError("Invalid release identifier")
        lines += [f"menuentry 'SrvrOS ({role}, RAM filesystem) - {release}' --id srvros-{role} {{",
                  "    insmod part_gpt", "    insmod fat", "    insmod chain",
                  f"    search --no-floppy --fs-uuid --set=root {uuid}"]
        if release in air_peer_releases:
            lines.append("    echo 'SrvrOS: preparing the read-only EFI peer-root checkpoint'")
            helper = AIR_PEER
        elif release in handoff_releases:
            lines.append("    echo 'SrvrOS: reading the EFI display handoff'")
            helper = AIR_HANDOFF
        else:
            helper = None
        if helper:
            chain = f"chainloader /EFI/srvros/{release}/{helper}"
            if release in trace_releases:
                trace = "/EFI/srvros/" + air_efi_trace.GRUB
                lines += ["    insmod loadenv", "    unset air_release",
                          f"    load_env -f {trace} air_release air_nonce",
                          f"    set air_expected={release}", "    air_mark selected",
                          f"    if {chain}; then", "        air_mark loaded",
                          "        if boot; then air_mark returned; else air_mark start-failed; fi",
                          "    else", "        air_mark load-failed", "    fi"]
            else:
                lines += [f"    if {chain}; then", "        boot", "    fi"]
            lines.append("    echo 'SrvrOS: starting Limine'")
        lines += [f"    chainloader /EFI/srvros/{release}/loader/BOOTX64.EFI", "}"]
    return "\n".join(lines) + "\n"


def host_uuid():
    if not Path("/sys/firmware/efi").is_dir():
        raise RuntimeError("This installer requires a Linux UEFI boot")
    mounts = json.loads(subprocess.check_output(
        ["findmnt", "-J", "-M", str(ESP), "-o", "TARGET,FSTYPE,UUID,OPTIONS"], text=True))["filesystems"]
    if len(mounts) != 1 or mounts[0]["fstype"] != "vfat" or "rw" not in mounts[0]["options"].split(","):
        raise RuntimeError("/boot/efi must be a separately mounted, writable FAT EFI partition")
    # A Mac without Secure Boot has no SecureBoot variable. Other hosts must expose it.
    variables = list(Path("/sys/firmware/efi/efivars").glob("SecureBoot-*"))
    if variables:
        data = variables[0].read_bytes()
        if len(data) != 5 or data[4] != 0:
            raise RuntimeError("Secure Boot is enabled or unreadable; unsigned SrvrOS cannot be installed by this helper")
    else:
        state = subprocess.run(["mokutil", "--sb-state"], text=True,
                               stdout=subprocess.PIPE, stderr=subprocess.STDOUT).stdout
        if "doesn't support Secure Boot" not in state:
            raise RuntimeError("Cannot establish that Secure Boot is disabled")
    return mounts[0]["uuid"]


def atomic_write(path, data, mode):
    with tempfile.NamedTemporaryFile(dir=path.parent, delete=False) as stream:
        temp = Path(stream.name)
        try:
            stream.write(data)
            stream.flush()
            os.fsync(stream.fileno())
            os.chmod(temp, mode)
            os.replace(temp, path)
        finally:
            temp.unlink(missing_ok=True)


def install(release=None, keep_previous=False, *, validate_menu=None):
    if os.geteuid() != 0:
        raise RuntimeError("Installation needs root: sudo python3 tools/hardware_boot.py install")
    release = release or (STAGE / "latest").read_text().strip()
    if not RELEASE_RE.fullmatch(release):
        raise ValueError("Invalid staged release")
    source = STAGE / release
    manifest = verify(source, release)
    if manifest.get("config_version") == AIR72_PEER and air_desktop_host() != AIR_HOME:
        raise ValueError("Air7,2 secondary core test requires MacBookAir7,2")
    if manifest.get("config_version", "").startswith(("ram-usb-rtl8188cu-v4-","ram-usb-rtl8188cu-v5-","ram-usb-rtl8188cu-v6-")) and ESP.stat().st_mode & 0o077:
        raise ValueError("The Realtek WPA2 profile requires a root-only EFI mount")
    if manifest.get("config_version", "").startswith(("ram-usb-rtl8822bu-v6-", "ram-usb-rtl8822bu-v7-", "ram-usb-rtl8822bu-v8-", "ram-usb-rtl8822bu-v9-", "ram-usb-rtl8822bu-v10-")) and ESP.stat().st_mode & 0o077:
        raise ValueError("The Netgear WPA2 profile requires a root-only EFI mount")
    if "srvros.wifi-band2g=1" in (source/"limine.conf").read_text().split():
        raise ValueError("Captured EW-7711MAC 7392:a711 is 5GHz-only; 2.4GHz RF profiles are offline regression artifacts, not installable hardware trials")
    uuid = host_uuid()
    for program in ("update-grub", "grub-script-check"):
        if shutil.which(program) is None:
            raise RuntimeError(f"Missing host command: {program}")
    state_path = BASE / "state.json"
    old = {}
    if BASE.exists():
        if not state_path.is_file():
            raise RuntimeError(f"Refusing to adopt unmanaged directory {BASE}")
        old = json.loads(state_path.read_text())
        if old.get("owner") != MARKER:
            raise RuntimeError("Unrecognized boot installation state")
        for key in ("current", "previous"):
            if old.get(key) and not RELEASE_RE.fullmatch(old[key]):
                raise ValueError("Invalid installed release identifier")
        if old.get("current"):
            verify(BASE / old["current"])
    if SNIPPET.exists() and MARKER not in SNIPPET.read_text().splitlines():
        raise RuntimeError(f"Refusing to replace unmanaged {SNIPPET}")
    previous = old.get("current") if old.get("current") != release else old.get("previous")
    if keep_previous:
        previous = old.get("previous")
        if not previous or previous == release:
            raise ValueError("No distinct previous release to preserve")
    handoff_releases = {release} if AIR_HANDOFF in manifest["sha256"] else set()
    air_peer_releases = {release} if AIR_PEER in manifest["sha256"] else set()
    trace_releases = {release} if manifest.get("efi_trace_version") == 1 else set()
    if release in trace_releases:
        air_efi_trace.check_reseed(BASE)
    if previous:
        previous_files = verify(BASE / previous)["sha256"]
        if AIR_HANDOFF in previous_files:
            handoff_releases.add(previous)
        if AIR_PEER in previous_files:
            air_peer_releases.add(previous)
    # Refuse before any installation mutations if the recorded release that
    # would be retired is no longer a verified payload. Recheck before deletion.
    # With recovery pinned the superseded trial is the old current.
    # Never sweep unrelated directories, including unreferenced payloads.
    obsolete = old.get("current" if keep_previous else "previous")
    if obsolete and obsolete not in (release, previous):
        verify(BASE / obsolete)
    config = grub_config(uuid, release, previous, handoff_releases=handoff_releases,
                         trace_releases=trace_releases, air_peer_releases=air_peer_releases)
    subprocess.run(["grub-script-check"], input=config, text=True, check=True)
    destination = BASE / release
    needed = sum((source / name).stat().st_size for name in (*manifest["sha256"], "manifest.json"))
    if not destination.exists() and shutil.disk_usage(ESP).free < needed + 32 * 1024 * 1024:
        raise RuntimeError("EFI partition needs space for a new release plus a 32 MiB margin")
    BASE.mkdir(parents=True, exist_ok=True)
    # Record ownership before copying, so an interrupted first install is recoverable.
    if not state_path.exists():
        atomic_write(state_path, (json.dumps({"owner": MARKER, "current": None}) + "\n").encode(), 0o644)
    if destination.exists():
        verify(destination)
    else:
        with tempfile.TemporaryDirectory(prefix="upload-", dir=BASE) as tmp:
            payload = Path(tmp) / "payload"
            (payload / "loader").mkdir(parents=True)
            for name in (*manifest["sha256"], "manifest.json"):
                shutil.copyfile(source / name, payload / name)
            verify(payload, release)
            os.sync()
            payload.rename(destination)
    if release in trace_releases:
        progress = air_efi_trace.seed(release)
        # Replace the extended receipt first so an interrupted install can retry.
        for name in (air_efi_trace.PROBE, air_efi_trace.GRUB):
            atomic_write(BASE/name, progress[name], 0o644)
    # Keep Ubuntu's existing GRUB_DEFAULT and firmware boot order. Only add entries.
    script = "#!/bin/sh\n" + MARKER + "\ncat <<'SRVROS_GRUB'\n" + config + "SRVROS_GRUB\n"
    backups = {path: (path.read_bytes(), path.stat().st_mode & 0o777) if path.exists() else None
               for path in (SNIPPET, GRUB_CFG, state_path)}
    try:
        atomic_write(SNIPPET, script.encode(), 0o755)
        subprocess.run(["update-grub"], check=True)
        subprocess.run(["grub-script-check", str(GRUB_CFG)], check=True)
        if validate_menu is not None:
            # Let a site-specific policy reject the new menu while rollback is possible.
            validate_menu(release, previous)
        atomic_write(state_path, (json.dumps({"owner": MARKER, "current": release,
                     "previous": previous}, indent=2) + "\n").encode(), 0o644)
    except BaseException:
        for path, backup in backups.items():
            if backup is None:
                path.unlink(missing_ok=True)
            else:
                atomic_write(path, *backup)
        raise
    os.sync()
    # Remove only the obsolete release previously recorded by this installer.
    if obsolete and obsolete not in (release, previous):
        verify(BASE / obsolete)
        shutil.rmtree(BASE / obsolete)
    print(f"Installed {release}. Ubuntu's default and EFI boot order are unchanged.")
    print("Select SrvrOS in the five-second GRUB menu, or: sudo grub-reboot srvros-current")
    print("No reboot has been requested.")
    if AUTOTEST_RE.fullmatch(manifest.get("config_version", "")):
        print("Automated test profile: matching USB request enables log writes and guest reboot.")
    elif TRACKPAD_RE.fullmatch(manifest.get("config_version", "")):
        print("Trackpad capture: interactive gestures/keyboard, UUID-selected workspace report, then halt.")
    elif manifest.get("config_version", "").startswith(("ram-usb-v27-","ram-usb-v28-")):
        print("Guided keyboard test: on-screen prompts, up to 90 seconds per step, save result and return; halt if saving fails.")
    elif AIR61_HOME_RE.fullmatch(manifest.get("config_version", "")):
        print("Air6,1 Home uses tear-free presentation until exit. Save work and press Ctrl+Alt+Esc to return to Ubuntu.")
    elif LAPTOP_PROBE_RE.fullmatch(manifest.get("config_version", "")):
        print("Laptop diagnostics: new unattended stages return on handled failure; guided/held profiles retain the failure screen.")
    elif manifest.get("config_version", "").startswith(("ram-usb-v77-","ram-usb-v81-")):
        print("Attended audio/USB load: Help checklist opens automatically; 30-minute load, then save and exit manually. No automatic reboot.")
    elif manifest.get("config_version", "").startswith("ram-usb-v1-retina-shot-"):
        print("Retina screenshot saves and returns automatically. Leave the workspace connected.")
    elif manifest.get("config_version", "").startswith("ram-usb-v1-retina-"):
        print("Retina checklist opens in Help. Return to console saves logs, unmounts the workspace and reboots.")
    elif manifest.get("config_version", "").startswith("ram-usb-v76-"):
        print("Attended window/dock/navigation checklist opens automatically in Help; no timer. Save, Return to console, then reboot manually.")
    elif manifest.get("config_version", "").startswith("ram-usb-v75-"):
        print("Attended application lifecycle checklist opens automatically in Help; no timed exit. Save, Return to console, then reboot manually.")
    elif manifest.get("config_version", "").startswith(("ram-usb-v74-","ram-usb-v80-","ram-usb-v1-capture-write-")):
        print("Automatic audio/USB stress: 30 minutes of continuous playback and verified filesystem work; listen only, normal retirement/unmount and Ubuntu return.")
    elif manifest.get("config_version", "").startswith("ram-usb-v73-"):
        print("Automatic capacity test: two rounds of 24 mixed apps, screenshots and normal retirement; returns after save/unmount, no input required.")
    elif manifest.get("config_version", "").startswith(("ram-usb-v72-","ram-usb-v79-")):
        print("Automated two-session startup diagnostic; normal return to Ubuntu, fatal mounted ownership halts for photograph/recovery.")
    elif manifest.get("config_version", "").startswith(("ram-usb-v54-","ram-usb-v55-","ram-usb-v70-","ram-usb-v71-")):
        print("Ordinary Home with opt-in battery monitoring; no timed exit. Ctrl+Alt+Esc returns to monitor; reboot flushes/unmounts.")
    elif manifest.get("config_version", "").startswith(("ram-usb-v78-","ram-usb-v82-")):
        print("Automatic desktop power test: idle/app/recovery phases, saved diagnostics and normal unmount/Ubuntu return; no input required.")
    elif manifest.get("config_version", "").startswith("ram-usb-v1-sound-"):
        print("Wired headphone and Sound menu trial: Help checklist, USB log save and automatic Ubuntu return on exit.")
    elif DESKTOP_RE.fullmatch(manifest.get("config_version", "")):
        print("Native desktop trial: on-screen checklist, prepared USB workspace, no timed exit or automatic reboot.")
    elif AIR72_SSD_RE.fullmatch(manifest.get("config_version", "")):
        mode = "Ubuntu write" if AIR72_SSD_RE.fullmatch(manifest["config_version"])["write"] else "read-only"
        print(f"Air7,2 {mode} SSD test. Keep the USB workspace connected for the report and automatic return.")
    elif WORKSPACE_RE.fullmatch(manifest.get("config_version", "")):
        print("Workspace profile: prepared UUID-selected USB volume mounted at /work; boot filesystem stays in RAM.")
    else:
        print("Guest root filesystem/log changes are held in RAM.")


def compact_volume_uuid(value):
    if not re.fullmatch(r"(?:[0-9a-fA-F]{8}|[0-9a-fA-F]{4}-[0-9a-fA-F]{4})",value):
        raise argparse.ArgumentTypeError("Expected an eight-digit exFAT UUID, optionally hyphenated")
    return value.replace("-", "").lower()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("action", choices=("stage", "install"))
    parser.add_argument("--air62-home-volume", type=compact_volume_uuid, metavar="UUID",
                        help="Air6,2 persistent USB Home with optional read-only SSD")
    parser.add_argument("--air62-home-trial", action="store_true", help="open the Home acceptance checklist")
    parser.add_argument("--air62-desktop-volume", type=compact_volume_uuid, metavar="UUID",
                        help="stage synchronized Air6,2 USB Home with laptop services and optional read-only SSD")
    parser.add_argument("--air62-saved", action="store_true",
                        help="Air6,2 private desktop with saved Wi-Fi and automatic connection")
    parser.add_argument("--air62-wifi", action="store_true",
                        help="private Air6,2 synchronized Home with session-only BCM4360 Wi-Fi")
    parser.add_argument("--air62-present", action="store_true",
                        help="explicitly select the standard synchronized Air6,2 Home compositor")
    parser.add_argument("--air62-motion", action="store_true",
                        help="Air6,2 dedicated 180-frame double-buffer trial before Home")
    parser.add_argument("--air62-flip", action="store_true",
                        help="Air6,2 dedicated identical-frame round trip before Home")
    parser.add_argument("--air62-map", action="store_true",
                        help="dedicated Air6,2 off-screen GGTT bind and restore, no plane writes")
    parser.add_argument("--air62-ggtt", action="store_true",
                        help="classify the read-only Air6,2 GGTT snapshot before USB Home")
    parser.add_argument("--air62-backing", action="store_true",
                        help="inspect Air6,2 display backing and free RAM read-only before USB Home")
    parser.add_argument("--air62-scanout", action="store_true",
                        help="observe the Air6,2 inherited display read-only before USB Home")
    parser.add_argument("--air62-ssd-first", action="store_true",
                        help="use the earlier v18 read-only SSD-first desktop with --air62-desktop-volume")
    parser.add_argument("--air62-ssd-run", type=int, metavar="N",
                        help="stage one repeated automatic desktop trial with a separate receipt (2-99)")
    parser.add_argument("--air62-ssd-session", action="store_true",
                        help="use the regular Air6,2 desktop session with the read-only internal SSD")
    parser.add_argument("--air62-ssd-desktop", action="store_true",
                        help="start the regular desktop with read-only SSD links and paged Files")
    parser.add_argument("--air62-ssd-general", action="store_true",
                        help="allow on-demand public ext4 reads with --air62-ssd-auto or --air62-ssd-browse")
    parser.add_argument("--air62-ssd-auto", action="store_true",
                        help="automate read-only Air6,2 console, Files, Text, idle and restart checks")
    parser.add_argument("--air62-ssd-browse", action="store_true",
                        help="attended read-only /ssd desktop and console trial")
    parser.add_argument("--air62-ssd-ext4-ranges", action="store_true",
                        help="select the pinned large, fragmented and sparse file trial")
    parser.add_argument("--air62-ssd-ext4-files", action="store_true",
                        help="verify three pinned Ubuntu license files after read-only traversal")
    parser.add_argument("--air62-ssd-ext4-walk", action="store_true",
                        help="Validate ext4 groups and traverse the captured Air6,2 directory path")
    parser.add_argument("--air62-ssd-ext4-super", action="store_true",
                        help="Inspect the Air6,2 Ubuntu superblock without mounting or replay")
    parser.add_argument("--air62-ssd-efi-fat32", action="store_true",
                        help="Mount the verified Air6,2 EFI view read-only and hash Ubuntu files")
    parser.add_argument("--air62-ssd-partition-read", action="store_true",
                        help="discover both Air6,2 GPT views and sample the EFI partition")
    parser.add_argument("--air62-ssd-probe-volume", type=compact_volume_uuid,
                        help="standalone Air6,2 read-only SSD trial, USB receipt volume")
    parser.add_argument("--air72-ssd-write-volume", type=compact_volume_uuid,
                        help="Air7,2 one-shot Ubuntu write check with marker and USB receipt")
    parser.add_argument("--air72-ssd-probe-volume", type=compact_volume_uuid,
                        help="automatic Air7,2 read-only Ubuntu SSD check with USB receipt")
    parser.add_argument("--air61-ssd-probe-volume", type=compact_volume_uuid,
                        help="standalone read-only Air6,1 SSD probe; UUID names the USB receipt workspace")
    parser.add_argument("--air61-ssd-port-state", action="store_true",
                        help="retain bounded Air6,1 AHCI port snapshots in a separate USB receipt")
    parser.add_argument("--air61-ssd-reset", action="store_true",
                        help="one SATA reset of port 0 before the Air6,1 SSD probe")
    parser.add_argument("--air61-ssd-partition-read", action="store_true",
                        help="exercise bounded read-only AHCI batches through the EFI partition path")
    parser.add_argument("--air61-ssd-discovery", action="store_true",
                        help="run the read-only partition trial at normal AHCI discovery")
    parser.add_argument("--diagnostic", action="store_true", help="stage verbose input-probe boot")
    ethernet = parser.add_mutually_exclusive_group()
    ethernet.add_argument("--ehci-display-own", type=compact_volume_uuid, metavar="UUID",
                          help="MacBookPro8,1 private buffer rehearsal without GPU writes")
    ethernet.add_argument("--ehci-display-regular", type=compact_volume_uuid, metavar="UUID",
                          help="MacBookPro8,1 ordinary kernel, desktop apps and console handback twice")
    ethernet.add_argument("--ehci-display-desktop", type=compact_volume_uuid, metavar="UUID",
                          help="MacBookPro8,1 double-buffered deskd trial with drag, exit and reopen")
    ethernet.add_argument("--ehci-display-motion", type=compact_volume_uuid, metavar="UUID",
                          help="MacBookPro8,1 double-buffered motion, release and reopen trial")
    ethernet.add_argument("--ehci-display-present", type=compact_volume_uuid, metavar="UUID",
                          help="MacBookPro8,1 parked blitter, verify GGTT handback then flip and restore")
    ethernet.add_argument("--ehci-display-ring", type=compact_volume_uuid, metavar="UUID",
                          help="MacBookPro8,1 standalone empty blitter disable, no flip")
    ethernet.add_argument("--ehci-display-wake", type=compact_volume_uuid, metavar="UUID",
                          help="MacBookPro8,1 forcewake and ring snapshots without binding or flipping")
    ethernet.add_argument("--ehci-display-flip", type=compact_volume_uuid, metavar="UUID",
                          help="MacBookPro8,1 single surface flip and restore")
    ethernet.add_argument("--ehci-display-probe", type=compact_volume_uuid, metavar="UUID",
                          help="stage the MacBookPro8,1 read-only Sandy Bridge display probe with USB reports")
    parser.add_argument("--ehci-display-run", metavar="ID", help="give a repeated display probe distinct USB reports")
    ethernet.add_argument("--ehci-lid-probe", type=compact_volume_uuid, metavar="UUID",
                          help="stage the MacBookPro8,1 lid state trial with two USB reports")
    ethernet.add_argument("--ehci-sdxc-probe", type=compact_volume_uuid, metavar="UUID",
                          help="stage the MacBookPro8,1 read-only SDXC host probe with two USB reports")
    ethernet.add_argument("--ehci-sdxc-read", type=compact_volume_uuid, metavar="UUID",
                          help="stage MacBookPro8,1 SDXC initialization and read-only block comparison")
    ethernet.add_argument("--ehci-sdxc-mount", type=compact_volume_uuid, metavar="UUID",
                          help="stage the MacBookPro8,1 SDXC read-only exFAT trial")
    ethernet.add_argument("--ehci-sdxc-write", type=compact_volume_uuid, metavar="UUID",
                          help="stage the MacBookPro8,1 SDXC exFAT scratch-file trial")
    ethernet.add_argument("--ehci-sdxc-desktop", type=compact_volume_uuid, metavar="UUID",
                          help="stage the MacBookPro8,1 Files SDXC mount and eject trial")
    ethernet.add_argument("--ehci-sdxc-auto", type=compact_volume_uuid, metavar="UUID",
                          help="stage an unattended read-only SDXC initialization trace")
    parser.add_argument("--ehci-sdxc-run", metavar="ID",
                        help="generate a distinct release for a repeated SDXC probe")
    ethernet.add_argument("--ehci-s3-preflight", type=compact_volume_uuid, metavar="UUID",
                          help="stage the MacBookPro8,1 awake S3 firmware and USB preflight")
    ethernet.add_argument("--ehci-s3-lid-sleep", type=compact_volume_uuid, metavar="UUID",
                          help="stage the MacBookPro8,1 attended native lid sleep and wake trial")
    ethernet.add_argument("--ehci-s3-regular", type=compact_volume_uuid, metavar="UUID",
                          help="stage two lid cycles in the MacBookPro8,1 regular desktop")
    ethernet.add_argument("--ehci-s3-wired", type=compact_volume_uuid, metavar="UUID",
                          help="stage two MacBookPro8,1 desktop lid cycles with wired Ethernet")
    ethernet.add_argument("--ehci-s3-wifi", type=compact_volume_uuid, metavar="UUID",
                          help="stage two MacBookPro8,1 desktop lid cycles with BCM4331 Wi-Fi")
    ethernet.add_argument("--pro81-wifi-desktop", action="store_true",
                          help="stage the ordinary MacBookPro8,1 desktop with private BCM4331 assets")
    ethernet.add_argument("--ehci-s3-desktop", type=compact_volume_uuid, metavar="UUID",
                          help="stage the MacBookPro8,1 attended desktop S3 trial")
    parser.add_argument("--ehci-lid-run", metavar="ID",
                        help="generate a distinct release for a repeated EHCI lid trial")
    ethernet.add_argument("--ehci-ethernet-dhcp", type=compact_volume_uuid, metavar="UUID",
                          help="stage the MacBookPro8,1 Ethernet packet and DHCP trial")
    ethernet.add_argument("--ehci-ethernet-probe", type=compact_volume_uuid, metavar="UUID",
                        help="stage the MacBookPro8,1 Ethernet PHY probe with two USB reports")
    ethernet.add_argument("--ehci-bcm4331-probe", type=compact_volume_uuid, metavar="UUID",
                          help="stage the MacBookPro8,1 internal Wi-Fi topology probe with two USB reports")
    ethernet.add_argument("--ehci-bcm4331-firmware", type=compact_volume_uuid, metavar="UUID",
                          help="stage a BCM4331 microcode startup using the local Ubuntu b43 firmware")
    ethernet.add_argument("--ehci-bcm4331-channel10", type=compact_volume_uuid, metavar="UUID",
                          help="stage BCM4331 HT PHY and passive channel 10 receive")
    ethernet.add_argument("--ehci-bcm4331-station", type=compact_volume_uuid, metavar="UUID",
                          help="stage BCM4331 channel 10 station association")
    ethernet.add_argument("--ehci-bcm4331-dhcp", type=compact_volume_uuid, metavar="UUID",
                          help="stage BCM4331 association, WPA2 and Wi-Fi DHCP")
    ethernet.add_argument("--ehci-bcm4331-reconnect", type=compact_volume_uuid, metavar="UUID",
                          help="stage two BCM4331 Wi-Fi connections with gateway echo and disconnect checks")
    parser.add_argument("--bcm4331-station-key", type=Path, metavar="PATH", help="one-shot private station key record")
    parser.add_argument("--bcm4331-radio-profile", type=Path, metavar="PATH", help="local channel 10 BCMA trace profile")
    parser.add_argument("--ehci-split-trial", action="store_true", help="stage the attended MacBookPro8,1 EHCI split trial")
    parser.add_argument("--ehci-trackpad-log-volume", metavar="UUID", help="save the EHCI trackpad result to this prepared exFAT workspace")
    parser.add_argument("--ehci-trackpad-trial", action="store_true", help="stage the attended MacBookPro8,1 EHCI trackpad trial")
    parser.add_argument("--ehci-desktop-trial", metavar="UUID", help="stage the attended MacBookPro8,1 desktop input trial with USB logging")
    parser.add_argument("--ehci-desktop-cursor", action="store_true", help="stage the attended MacBook cursor preference trial")
    parser.add_argument("--ehci-desktop-file", action="store_true", help="keep the EHCI trial workspace mounted for the Text file round trip")
    parser.add_argument("--ehci-desktop-brightness", action="store_true", help="stage the MacBookPro8,1 Settings brightness trial")
    parser.add_argument("--ehci-desktop-audio", action="store_true", help="stage the MacBookPro8,1 built-in speaker trial")
    parser.add_argument("--ehci-desktop-telemetry", action="store_true", help="stage the automatic MacBookPro8,1 CPU and fan trial")
    parser.add_argument("--ehci-desktop-ethernet", action="store_true", help="stage the MacBookPro8,1 desktop cable trial")
    parser.add_argument("--ehci-desktop-wifi", action="store_true", help="stage the MacBookPro8,1 BCM4331 Settings trial")
    parser.add_argument("--ehci-desktop-wifi-loss", action="store_true", help="observe BCM4331 data recovery after a radio outage")
    parser.add_argument("--ehci-desktop-wifi-gap", action="store_true", help="automatically verify recovery from a local BCM4331 receive gap")
    parser.add_argument("--ehci-desktop-wifi-range", action="store_true", help="verify BCM4331 Wi-Fi while the MacBook moves out of range and back")
    parser.add_argument("--ehci-desktop-wifi-startup", action="store_true", help="verify BCM4331 desktop startup and gateway traffic automatically")
    parser.add_argument("--ehci-desktop-wired", choices=EHCI_DESKTOP_WIRED_VERSIONS,
                        help="qualify normal wired startup with or without carrier at boot")
    parser.add_argument("--ehci-desktop-battery", action="store_true", help="stage the MacBookPro8,1 charger transition trial")
    parser.add_argument("--ehci-desktop-run", metavar="ID", help="give a repeated EHCI desktop trial distinct USB report names")
    parser.add_argument("--ehci-keyboard-monitor", action="store_true", help="stage the RAM-only MacBookPro8,1 keyboard monitor")
    parser.add_argument("--ehci-keyboard-trial", action="store_true", help="stage the attended MacBookPro8,1 EHCI keyboard trial")
    parser.add_argument("--release", help="install this exact staged release")
    parser.add_argument("--keep-previous", action="store_true", help="retain the verified existing recovery entry during install")
    parser.add_argument("--desktop-navigation-trial",action="store_true",help="attended window/dock/keyboard checklist; opens Help automatically, no timed exit")
    parser.add_argument("--desktop-lifecycle-trial",action="store_true",help="attended owned-dialog/quit/reopen checklist; opens Help automatically, no timed exit")
    parser.add_argument("--desktop-capacity-test",action="store_true",help="automatic two-round 24-app capacity test; saves and returns without input")
    parser.add_argument("--desktop-audio-io-attended",action="store_true",help="attended Air desktop with automatic 30-minute audio/disk load and guest checklist; manual exit")
    parser.add_argument("--audio-listen",action="store_true",help="automatic 30-second speaker channel check at25 percent, quiet restore and Ubuntu return")
    parser.add_argument("--capture-write-timing",action="store_true",help="separate versioned write-timing profile for automatic audio/disk stress")
    parser.add_argument("--desktop-audio-io-test",action="store_true",help="automatic 30-minute Air PCM and verified USB stress; listening only")
    parser.add_argument("--desktop-reopen-test",action="store_true",help="automated two-session Air startup diagnostic; fatal mounted faults halt")
    parser.add_argument("--pro121-home", action="store_true", help="MacBookPro12,1 double-buffered offline Home on the qualified USB workspace")
    parser.add_argument("--pro121-events",action="store_true",help="Pro12,1 desktop event wait trial with F5/F6 enabled and Wi-Fi fenced")
    parser.add_argument("--pro121-keys",action="store_true",help="Pro12,1 attended keyboard brightness keys and sensor trial")
    parser.add_argument("--pro121-illumination",action="store_true",help="Pro12,1 read-only keyboard illumination and ambient light trial")
    parser.add_argument("--pro121-auto",action="store_true",help="Pro12,1 GPU diagnostic with timed Help and clean automatic reboot")
    parser.add_argument("--pro121-wake",action="store_true",help="Pro12,1 cooperative EFI forcewake and queue trial")
    parser.add_argument("--pro121-private",action="store_true",help="MacBookPro12,1 private graphics RAM lifecycle with Wi-Fi fenced")
    parser.add_argument("--pro121-fences",action="store_true",help="MacBookPro12,1 read-only fence and GGTT alias audit with Wi-Fi fenced")
    parser.add_argument("--pro121-ggtt",action="store_true",help="MacBookPro12,1 read-only GGTT and framebuffer backing audit with Wi-Fi fenced")
    parser.add_argument("--pro121-display",action="store_true",help="MacBookPro12,1 read-only inherited scanout observation with Wi-Fi fenced")
    parser.add_argument("--pro121-wifi-engines",action="store_true",help="MacBookPro12,1 inherited engine and DMA buffer audit with Wi-Fi fenced")
    parser.add_argument("--pro121-wifi-requesters",action="store_true",help="MacBookPro12,1 PCI requester snapshots with BCM43602 fenced")
    parser.add_argument("--pro121-wifi-isolation",action="store_true",help="MacBookPro12,1 BCM43602 VT-d observation with bus mastering disabled")
    parser.add_argument("--pro121-wifi-control",action="store_true",help="MacBookPro12,1 fenced control descriptor and buffer teardown test")
    parser.add_argument("--pro121-wifi-rings",action="store_true",help="MacBookPro12,1 BCM43602 v5 ring inspection and shutdown mailbox with DMA disabled")
    parser.add_argument("--pro121-wifi-copy",action="store_true",help="MacBookPro12,1 BCM43602 upload and readback only, no execution")
    parser.add_argument("--pro121-wifi-start",action="store_true",help="MacBookPro12,1 local BCM43602 station firmware startup check")
    parser.add_argument("--pro121-wifi-halted",action="store_true",help="MacBookPro12,1 BCM43602 RAM check with temporary halted CR4 clock")
    parser.add_argument("--pro121-wifi-layout",action="store_true",help="MacBookPro12,1 desktop with BCM43602 CR4 bank and board check")
    parser.add_argument("--pro121-wifi-inventory",action="store_true",help="MacBookPro12,1 desktop with BCM43602 component inventory only")
    parser.add_argument("--pro121-audio",action="store_true",help="MacBookPro12,1 CS4208 desktop trial including brightness and power reporting")
    parser.add_argument("--pro121-brightness",action="store_true",help="MacBookPro12,1 attended display brightness trial including read-only power reporting")
    parser.add_argument("--pro121-power",action="store_true",help="MacBookPro12,1 read-only CPU, fan, battery and AC trial with --desktop-volume")
    parser.add_argument("--desktop-basic",action="store_true",help="unscaled desktop/input; optional --desktop-brightness, --desktop-audio and --desktop-sensors")
    parser.add_argument("--desktop-network",action="store_true",help="enable ECM on the scaled sensor desktop")
    parser.add_argument("--desktop-sensors",action="store_true",help="enable read-only CPU and fan telemetry with --desktop-basic alone or the audio desktop")
    parser.add_argument("--desktop-audio",action="store_true",help="enable HDA in the explicit brightness trial")
    parser.add_argument("--desktop-brightness",action="store_true",help="enable brightness only in the scaled desktop trial")
    parser.add_argument("--desktop-sound-trial", action="store_true", help="attended Sound and headphone checklist with automatic log save and Ubuntu return")
    parser.add_argument("--desktop-retina", action="store_true", help="attended Retina default checklist with automatic log save and Ubuntu return")
    parser.add_argument("--desktop-retina-screenshot", action="store_true", help="automatic 1.75x Retina screenshot, USB log save and Ubuntu return")
    parser.add_argument("--desktop-device-checks", action="store_true", help="attended audio/Ethernet/input checklist with Help at startup; battery off")
    parser.add_argument("--desktop-scale",type=int,choices=(1,2),default=1,help="explicit desktop integer scale")
    parser.add_argument("--air-edimax-surprise", action="store_true", help="Air live unplug and automatic recovery test")
    parser.add_argument("--air-edimax-replug", action="store_true", help="Air HTTP and file test with one prompted adapter replacement")
    bcm_group = parser.add_mutually_exclusive_group()
    bcm_group.add_argument(bcm4360_option("s3-preflight"), dest="air_bcm4360",
                           action="store_const", const="s3-preflight",
                           help="Read Air7,2 sleep resources, save to USB and return without starting Wi-Fi or sleeping")
    bcm_group.add_argument(bcm4360_option("s3-rehearse"), dest="air_bcm4360",
                           action="store_const", const="s3-rehearse",
                           help="Build, check and retire an Air7,2 wake page without requesting sleep")
    bcm_group.add_argument(bcm4360_option("s3-events"), dest="air_bcm4360",
                           action="store_const", const="s3-events",
                           help="Check Air7,2 ACPI mode, EC lid reads and lid GPE rollback while awake")
    bcm_group.add_argument(bcm4360_option("s3-lid"), dest="air_bcm4360",
                           action="store_const", const="s3-lid",
                           help="Observe an attended lid opening with the Air7,2 awake, then rebuild USB")
    bcm_group.add_argument(bcm4360_option("s3-entry"), dest="air_bcm4360",
                           action="store_const", const="s3-entry",
                           help="attended Air7,2 S3 from Home, power-button wake and return to Home")
    bcm_group.add_argument(bcm4360_option("s3-return"), dest="air_bcm4360",
                           action="store_const", const="s3-return",
                           help="test the Air wake page CPU return and PCI mappings while awake")
    bcm_group.add_argument(bcm4360_option("s3-controller"), dest="air_bcm4360",
                           action="store_const", const="s3-controller",
                           help="Rehearse Air7,2 GN46 and ECSS around the awake vector, then restore both")
    bcm_group.add_argument(bcm4360_option("s3-peers"), dest="air_bcm4360",
                           action="store_const", const="s3-peers",
                           help="Pause Air7,2 camera, WLAN and NHI bus mastering during the awake wake check")
    bcm_group.add_argument(bcm4360_option("s3-wake"), dest="air_bcm4360",
                           action="store_const", const="s3-wake",
                           help="Clear inherited Air7,2 wake status and rehearse wake sources without sleeping")
    bcm_group.add_argument(bcm4360_option("s3-route"), dest="air_bcm4360",
                           action="store_const", const="s3-route",
                           help="Sample lid, EC and wake status with the Air7,2 awake, then rebuild USB")
    bcm_group.add_argument(bcm4360_option("s3-reset"), dest="air_bcm4360",
                           action="store_const", const="s3-reset",
                           help="Rebuild Air7,2 USB after controller reset and check workspace identity without sleeping")
    bcm_group.add_argument(bcm4360_option("s3-connect"), dest="air_bcm4360",
                           action="store_const", const="s3-connect",
                           help="Initialize Air7,2 ECSS to awake, verify lid arming, wake address, timer and USB without sleeping")
    bcm_group.add_argument(bcm4360_option("s3-state"), dest="air_bcm4360",
                           action="store_const", const="s3-state",
                           help="Rehearse powered xHCI and CPU timer recovery on Air7,2 with the lid open")
    bcm_group.add_argument(bcm4360_option("s3-xhci"), dest="air_bcm4360",
                           action="store_const", const="s3-xhci",
                           help="Halt and restart the Air7,2 USB controller around awake lid arming")
    bcm_group.add_argument(bcm4360_option("s3-arm"), dest="air_bcm4360",
                           action="store_const", const="s3-arm",
                           help="Park USB writes and test two reversible Air7,2 EC and GPE lid wake cycles while awake")
    bcm_group.add_argument(bcm4360_option("desktop-lid"), dest="air_bcm4360",
                           action="store_const", const="desktop-lid",
                           help="Check two short lid closures on AC in Air7,2 Home using connected idle")
    bcm_group.add_argument(bcm4360_option("desktop-sleep"), dest="air_bcm4360",
                           action="store_const", const="desktop-sleep",
                           help="Check connected idle on AC and battery in Air7,2 Home")
    bcm_group.add_argument(bcm4360_option("desktop-profiles-guide"), dest="air_bcm4360",
                           action="store_const", const="desktop-profiles-guide",
                           help="Open the attended checklist in private Air6,1 Home")
    bcm_group.add_argument(bcm4360_option("saved"), dest="air_bcm4360", action="store_const",
                           const="saved", help="Air7,1 private Home with saved Wi-Fi profiles")
    bcm_group.add_argument(bcm4360_option("savedcheck"), dest="air_bcm4360", action="store_const",
                           const="savedcheck", help="Air7,1 saved Wi-Fi Home with bounded example.com checks")
    bcm_group.add_argument(bcm4360_option("daily"), dest="air_bcm4360", action="store_const",
                           const="daily", help="Air7,1 Home with interactive Wi-Fi and battery monitoring")
    bcm_group.add_argument(bcm4360_option("connected"), dest="air_bcm4360", action="store_const",
                           const="connected", help="Air7,1 Home with battery monitoring and bounded example.com checks")
    bcm_group.add_argument(bcm4360_option("reconnect"), dest="air_bcm4360", action="store_const",
                           const="reconnect", help="Air7,1 Home reconnect and bounded example.com checks")
    bcm_group.add_argument(bcm4360_option("wifi"), dest="air_bcm4360", action="store_const",
                           const="wifi", help="Air7,1 interactive Wi-Fi Home with local network selection")
    bcm_group.add_argument(bcm4360_option("gateway"), dest="air_bcm4360", action="store_const",
                           const="gateway", help="Air7,1 endurance with bounded encrypted gateway ARP replies")
    bcm_group.add_argument(bcm4360_option("endurance"), dest="air_bcm4360", action="store_const",
                           const="endurance", help="Air7,1 two one-minute WPA2 series with three example.com GETs each")
    bcm_group.add_argument(bcm4360_option("worker"), dest="air_bcm4360", action="store_const",
                           const="worker", help="Air7,1 two WPA2 connections with three example.com GETs each")
    bcm_group.add_argument(bcm4360_option("http"), dest="air_bcm4360", action="store_const",
                           const="http", help="Air7,1 local WPA2 prompt, DHCP, DNS and one example.com GET")
    bcm_group.add_argument(bcm4360_option("dhcp"), dest="air_bcm4360", action="store_const",
                           const="dhcp", help="Air7,1 local WPA2 prompt and one bounded DHCP exchange")
    bcm_group.add_argument(bcm4360_option("discover"), dest="air_bcm4360", action="store_const",
                           const="discover", help="Passive BCM4360 network discovery on Air7,1")
    bcm_group.add_argument(bcm4360_option("sustain"), dest="air_bcm4360", action="store_const",
                           const="sustain", help="Check repeated receive and ring wrap on Air7,1")
    bcm_group.add_argument(bcm4360_option("desktop-profiles"), dest="air_bcm4360",
                           action="store_const", const="desktop-profiles",
                           help="Use Settings and saved BCM4360 networks in private Air6,1 Home")
    bcm_group.add_argument(bcm4360_option("desktop-ssd-files"), dest="air_bcm4360",
                           action="store_const", const="desktop-ssd-files",
                           help="Air7,2 only, automate Files on the writable Ubuntu SSD with a fresh fixture token")
    bcm_group.add_argument(bcm4360_option("desktop-ssd-rw"), dest="air_bcm4360",
                           action="store_const", const="desktop-ssd-rw",
                           help="Mount the Ubuntu partition read-write in Air7,2 Home")
    bcm_group.add_argument(bcm4360_option("desktop-ssd-check"), dest="air_bcm4360",
                           action="store_const", const="desktop-ssd-check",
                           help="Run the automatic Files and Text read-only SSD check in Air7,2 Home")
    bcm_group.add_argument(bcm4360_option("desktop-usb-writes"), dest="air_bcm4360",
                           action="store_const", const="desktop-usb-writes",
                           help="Run the explicit three-volume write trial using the local targets.bin")
    bcm_group.add_argument(bcm4360_option("desktop-usb-guide"), dest="air_bcm4360",
                           action="store_const", const="desktop-usb-guide",
                           help="Open the attended USB hub and drive checklist in Air7,2 Home")
    bcm_group.add_argument(bcm4360_option("desktop-guide"), dest="air_bcm4360",
                           action="store_const", const="desktop-guide",
                           help="Open a hardware checklist in Text in ordinary Air7,2 Wi-Fi Home")
    for mode, (_, description) in AIR_BCM4360_MODES.items():
        bcm_group.add_argument(bcm4360_option(mode), dest="air_bcm4360", action="store_const",
                               const=mode, default=False, help=description)
    parser.add_argument("--air-edimax-auto", action="store_true", help="test the Air Edimax Settings provider once and return without a password")
    parser.add_argument("--air-edimax-package", help="verified MT7610 firmware directory for Air Home (no credentials)")
    idle_group = parser.add_mutually_exclusive_group()
    idle_group.add_argument("--air61-adaptive-trial", dest="air61_idle_trial",
                            action="store_const", const="adaptive", default=False,
                            help="Air6,1 Home battery comparison with drag-aware wake release")
    idle_group.add_argument("--air61-idle-trial", action="store_true",
                        help="Air6,1 isolated Home trial with bounded forcewake releases between frames")
    parser.add_argument("--desktop-volume", type=compact_volume_uuid, help="stage the desktop on this compact USB UUID (automatic Home display on Air6,1, Air7,2 and Pro11,2)")
    parser.add_argument("--laptop-probe-volume", type=compact_volume_uuid, help="stage unattended laptop diagnostics on this prepared USB UUID")
    parser.add_argument("--desktop-power-test",action="store_true",help="automatic Air battery desktop idle/app/recovery power capture")
    parser.add_argument("--power-telemetry",action="store_true",help="opt-in read-only CPU energy/frequency diagnostics during --desktop-idle-capture; completion is not power acceptance")
    parser.add_argument("--hold-on-failure",action="store_true",help="explicit attended diagnostic: retain failure screen instead of automatic return")
    parser.add_argument("--posix-capture",action="store_true",help="automatic bounded POSIX, TLS, SQLite and desktop regression; saves and returns")
    capture=parser.add_mutually_exclusive_group()
    capture.add_argument("--wifi-calibration",action="store_true",help="capture logical EFUSE after logging, redact MAC, save and return")
    parser.add_argument("--wifi-mac-route",action="store_true",help="fixed FCE/WMM initialization; no BBP table writes")
    parser.add_argument("--wifi-mac-policy", action="store_true", help="Bounded common MAC policy trial")
    parser.add_argument("--wifi-mac-policy-observe", action="store_true", help="Observe all policy readbacks without accepting mismatches")
    parser.add_argument("--wifi-mac-policy-validate", action="store_true", help="Validate captured exact policy readbacks")
    parser.add_argument("--wifi-mac-protect", action="store_true", help="Bounded CCK OFDM GF protection trial")
    parser.add_argument("--wifi-mac-contention", action="store_true", help="Bounded mixed mode TXOP RTS trial")
    parser.add_argument("--wifi-mac-txsw", action="store_true", help="Bounded TX software control trial")
    parser.add_argument("--wifi-mac-beacon", action="store_true", help="Bounded beacon-offset initialization trial")
    parser.add_argument("--wifi-mac-vht", action="store_true", help="Bounded VHT protection/fallback trial")
    parser.add_argument("--wifi-mac-buffer", action="store_true", help="Bounded packet-buffer configuration trial")
    parser.add_argument("--wifi-mac-fce-observe", action="store_true", help="Observe FCE control readback without accepting it")
    parser.add_argument("--wifi-mac-fce-validate", action="store_true", help="Validate the exact captured FCE write1/read5 profile")
    parser.add_argument("--wifi-mac-ampdu",action="store_true",help="Bounded aggregation-length initialization trial")
    parser.add_argument("--wifi-bbp-after-mac",action="store_true",help="Observe full baseband table after accepted MAC prerequisites")
    parser.add_argument("--wifi-bbp-switch",action="store_true",help="Fixed G-band20MHz baseband switch observation")
    parser.add_argument("--wifi-dcoc",action="store_true",help="Fixed DCOC table observation after G20 switch")
    parser.add_argument("--wifi-skey",action="store_true",help="Fixed shared-key reset after DCOC")
    parser.add_argument("--wifi-wcid",action="store_true",help="Fixed WCID reset after shared-key reset")
    parser.add_argument("--wifi-mac-tail",action="store_true",help="Fixed read-only post-WCID MAC observation")
    parser.add_argument("--wifi-mac-fixed",action="store_true",help="Four fixed MAC controls after snapshot")
    parser.add_argument("--wifi-efuse-map",action="store_true",help="Physical EFUSE usage-map read after fixed MAC controls")
    parser.add_argument("--wifi-mac-address",action="store_true",help="Private factory MAC/BSSID setup after physical EFUSE map")
    parser.add_argument("--wifi-mac-address-validate",action="store_true",help="Exact captured MT7610 station control readback")
    parser.add_argument("--wifi-mac-board",action="store_true",help="Captured board power/IO prerequisites after private MAC setup")
    parser.add_argument("--wifi-ant-snapshot",action="store_true",help="Read-only antenna prerequisites after board setup")
    parser.add_argument("--wifi-window-long",action="store_true",help="Extend the explicit retained receive window to10s;requires --wifi-window")
    parser.add_argument("--wifi-discovery",action="store_true",help="Collect private passive AP rows after exact long-window stop;requires --wifi-window-long")
    parser.add_argument("--wifi-eapol5",action="store_true",help="bounded post-association M1 capture;no keys or EAPOL TX")
    parser.add_argument("--wifi-join5",action="store_true",help="fixed161 matched AUTH/ASSOC/leave with fresh live RX/data OUT;no WPA2 keys or IP data")
    parser.add_argument("--wifi-tx5-owner",action="store_true",help="empty dedicated OUT04 configure/stop/disable;no TD/doorbell/network frame")
    parser.add_argument("--wifi-peer5",action="store_true",help="private current station and selected target rate binding;no TD/MAC/network OUT")
    parser.add_argument("--wifi-handoff5",action="store_true",help="empty stopped RX context handoff and exact old restoration;no TD/MAC start/network OUT")
    parser.add_argument("--wifi-power5",action="store_true",help="fixed161 fresh board power snapshot/apply/readback/restore;no network OUT")
    parser.add_argument("--wifi-discovery5",action="store_true",help="fixed161 private Demers5 discovery/PSK-CCMP selection;no authentication or network OUT")
    parser.add_argument("--wifi-early5",action="store_true",help="separate journaled calibration with32 retained main-RX pages before MAC start")
    parser.add_argument("--wifi-early5-timing",choices=("early","late"))
    parser.add_argument("--wifi-cal5",action="store_true",help="fixed161 firmware calibration and controlled passive RX;automatic save/return")
    parser.add_argument("--wifi-channel-vco5",action="store_true",help="one VCO trigger while fresh trim/channel161 bank remains selected;no RX")
    parser.add_argument("--wifi-vco5",action="store_true",help="fixed common VCO trigger and bounded timed observations;no RF lock/RX")
    parser.add_argument("--wifi-dac5",action="store_true",help="fixed common DAC reset with fresh trim selected;no VCO/RX")
    parser.add_argument("--wifi-trim5-channel",action="store_true",help="fresh fields and trim held around channel161 then inverse restoration;no DAC/VCO/RX")
    parser.add_argument("--wifi-held-channel",action="store_true",help="hold channel161 band/A20/PA/BBP then restore;no VCO/RX")
    parser.add_argument("--wifi-bbp5-cycle",action="store_true",help="fresh high-band gain and21-row A-band20MHz BBP select/readback/reverse restoration;no RX")
    parser.add_argument("--wifi-pa5-cycle",action="store_true",help="fixed external5GHz PA select/readback/reverse restoration;no BBP/VCO/RX")
    parser.add_argument("--wifi-frontend",action="store_true",help="read44 fixed PA/BBP/control originals after A20 restoration; no new register writes")
    parser.add_argument("--wifi-a20-cycle",action="store_true",help="apply/verify/reverse24 fixed high-band RF words inside selected channel161; no VCO/RX/network OUT")
    parser.add_argument("--wifi-a20-inventory",action="store_true",help="read24 fixed high-band RF originals after5GHz restoration;no new RF writes")
    parser.add_argument("--wifi-5ghz-channel",action="store_true",help="fixed161 masked fields and13-word restoration inside5GHz band transaction; no VCO/RX/network OUT")
    parser.add_argument("--wifi-5ghz-band",action="store_true",help="select fixed5GHz band and verify four-word restoration; no tuning/RX/network OUT")
    parser.add_argument("--wifi-5ghz-prereq",action="store_true",help="read fixed5GHz starting-state registers after common VGA init, save and return automatically")
    parser.add_argument("--wifi-channel-diagnosis",action="store_true",help="save anonymous advertised-channel metadata and return automatically without desktop")
    parser.add_argument("--wifi-desktop-empty",action="store_true",help="open input-enabled attended desktop for a safely completed empty scan")
    parser.add_argument("--wifi-desktop-input",action="store_true",help="enable existing trackpad gestures in isolated attended Wi-Fi trial")
    parser.add_argument("--wifi-log-isolation",action="store_true",help="pause periodic disk writes through attended radio capture; requires --wifi-desktop-trial")
    parser.add_argument("--wifi-desktop-trial",action="store_true",help="attended saved scan-to-desktop checklist; requires --wifi-scan-batch")
    parser.add_argument("--wifi-scan-batch",action="store_true",help="Up to8 distinct retained INs per US1/6/11 visit;requires automatic --wifi-scan-retry")
    parser.add_argument("--wifi-scan-retry",action="store_true",help="One retained fresh receive retry after a pre-enable completion;requires automatic --wifi-scan")
    parser.add_argument("--wifi-scan",action="store_true",help="Fixed US1/6/11 passive pilot with fresh retained receive and channel1 restoration per visit;requires --wifi-channel-receive")
    parser.add_argument("--wifi-channel-receive",action="store_true",help="Fresh channel6 receive ring/page,MAC cycle and exact stop before channel1 restoration;requires --wifi-channel-tune")
    parser.add_argument("--wifi-channel-tune",action="store_true",help="Stopped channel6 US20MHz frequency/VCO excursion and channel1 restoration;requires --wifi-discovery")
    parser.add_argument("--wifi-channel-preview",action="store_true",help="Reversible US1-11 frequency register preview after stopped discovery;requires --wifi-discovery")
    parser.add_argument("--wifi-window",action="store_true",help="Observe up to8 distinct retained IN pages;decode after parent cleanup and exact stop")
    parser.add_argument("--wifi-passive",action="store_true",help="Observe one retained main IN for up to1s;parse only after exact endpoint stop")
    parser.add_argument("--wifi-poweron",action="store_true",help="Bounded initial power-on calibration inside retained MAC/RX lifetime")
    parser.add_argument("--wifi-cal-probe",action="store_true",help="Observe reversible TX_ALC0/IBI9 writes inside bounded MAC cycle;no calibration commands")
    parser.add_argument("--wifi-mac-cycle",action="store_true",help="Bounded MAC start/snapshot/drain/restore inside retained RX trial")
    parser.add_argument("--wifi-rx-lifecycle",action="store_true",help="Configure,post and stop one retained packet IN with MAC disabled")
    parser.add_argument("--wifi-agc-state",action="store_true",help="Fresh AGC8/9 reads and bounded software gain initialization")
    parser.add_argument("--wifi-post-vco",action="store_true",help="Post-channel1 VCO trigger and fixed delayed observations")
    parser.add_argument("--wifi-channel-bbp",action="store_true",help="Fixed channel1 filter/BBP writes with captured LNA0 and full1MiB proof")
    parser.add_argument("--wifi-gain",action="store_true",help="Mapped RX gain and read-only channel-BBP inventory")
    parser.add_argument("--wifi-post",action="store_true",help="Fixed post-tune20MHz/G-band tables and internal-PA MAC tail")
    parser.add_argument("--wifi-synth1",action="store_true",help="Fixed disabled-MAC channel1 synthesizer steps/readbacks")
    parser.add_argument("--wifi-band2g",action="store_true",help="Fixed disabled-MAC2GHz band table,controls and gain words")
    parser.add_argument("--wifi-channel-probe",action="store_true",help="Read fixed RF/MAC channel prerequisites with full512KiB proof")
    parser.add_argument("--wifi-bbp20",action="store_true",help="Guarded20MHz baseband/band/CCA layout after exact bandwidth reply")
    parser.add_argument("--wifi-bw-observe",action="store_true",help="Observe fixed firmware 20MHz selection response; no ACK acceptance")
    parser.add_argument("--wifi-usb-cycle",action="store_true",help="Guarded US_CYC low-byte setup after full captured inventory")
    parser.add_argument("--wifi-vco-ready",action="store_true",help="Separate inventory admitting the exact captured early VCO-clear profile")
    parser.add_argument("--wifi-channel-observe",action="store_true",help="Separate read-only inventory recording IBI9 all-ones as raw observation only")
    parser.add_argument("--wifi-channel-state",action="store_true",help="Read-only fixed channel/calibration prerequisite inventory after exact path proof")
    parser.add_argument("--wifi-path",action="store_true",help="Fixed one-chain RX-path/TX-DAC baseband RMW after exact delayed VCO proof")
    parser.add_argument("--wifi-rf-wait",action="store_true",help="Six bounded delayed read-only VCO observations after exact initiation")
    parser.add_argument("--wifi-rf-cal",action="store_true",help="Bounded DAC power-up pulses/VCO initiation after exact fresh trim, observation only")
    parser.add_argument("--wifi-rf-trim",action="store_true",help="Fresh fixed board fields and bounded RF0:22 trim observation, 256KiB log")
    parser.add_argument("--wifi-rf-g20",action="store_true",help="Fixed default20MHz/G-band observation after exact VGA capture, 256KiB log")
    parser.add_argument("--wifi-rf-vga",action="store_true",help="Fixed VGA observation after exact bank6 capture, 256KiB log")
    parser.add_argument("--wifi-rf-bank6",action="store_true",help="Fixed bank6 observation after exact bank5 capture, 256KiB log")
    parser.add_argument("--wifi-rf-bank5",action="store_true",help="Fixed bank5 observation after exact central capture, 256KiB log")
    parser.add_argument("--wifi-rf-table",action="store_true",help="Two-pass central RF table observation, no calibration")
    parser.add_argument("--wifi-rf-state",action="store_true",help="Read-only RF bypass/control snapshot")
    parser.add_argument("--wifi-rf-write",action="store_true",help="One fixed RF0:6 direct write and readback observation")
    parser.add_argument("--wifi-rf-csr",action="store_true",help="Fixed direct RF read-selector comparison")
    parser.add_argument("--wifi-rf-six",action="store_true",help="Bounded six-write RF prefix and read-only comparison")
    parser.add_argument("--wifi-rf-central",action="store_true",help="Fixed 44-entry central RF initialization after read probe")
    parser.add_argument("--wifi-rf-probe",action="store_true",help="Read-only RF0:22 MCU transport probe after antenna setup")
    parser.add_argument("--wifi-ant-init",action="store_true",help="Fresh mapped configuration and captured antenna initialization")
    parser.add_argument("--wifi-mac-raw",action="store_true",help="raw read-only MAC inventory with transport receipts; no BBP writes")
    parser.add_argument("--wifi-mac-snapshot",action="store_true",help="read-only MAC prerequisite inventory before BBP observation")
    parser.add_argument("--wifi-bbp-table",action="store_true",help="full baseband table observation, not register acceptance")
    parser.add_argument("--wifi-clock-pair",action="store_true",help="clock prerequisite and ordered TXBE9/TXBE10 pair")
    parser.add_argument("--wifi-clock-direct",action="store_true",help="clock prerequisite plus isolated TXBE10 zero write")
    parser.add_argument("--wifi-clock",action="store_true",help="bounded PBF/MAC clock prerequisite and TXBE10 read comparison")
    parser.add_argument("--wifi-txbe-direct",action="store_true",help="isolated EP0 TXBE10 zero write and MCU/EP0 readback")
    parser.add_argument("--wifi-txbe-access",action="store_true",help="read-only MCU/EP0 comparison; requires start, excludes next/observe/first/second")
    parser.add_argument("--wifi-txbe-second",action="store_true",help="isolated TXBE10 comparison; requires start, excludes next/observe/first")
    parser.add_argument("--wifi-txbe-first",action="store_true",help="isolated TXBE9 comparison; requires start, excludes next/observe")
    parser.add_argument("--wifi-txbe-observe",action="store_true",help="read-only TXBE samples; requires start, excludes next")
    parser.add_argument("--wifi-txbe-next",action="store_true",help="fixed TXBE9/10/12/13; requires --wifi-txbe-start")
    parser.add_argument("--wifi-txbe-start",action="store_true",help="fixed TXBE0/4/6/8; requires --wifi-rxc-tail")
    parser.add_argument("--wifi-rxc-tail",action="store_true",help="fixed RXC4/5/7 and TXO8; requires --wifi-rxc-start")
    parser.add_argument("--wifi-rxc-start",action="store_true",help="fixed TXC1 and RXC1/2/3; requires --wifi-agc-tail")
    parser.add_argument("--wifi-agc-tail",action="store_true",help="fixed AGC57/59/63 and TXC0; requires --wifi-agc-next")
    parser.add_argument("--wifi-agc-next",action="store_true",help="fixed AGC33/34/37/41; requires --wifi-agc-more")
    parser.add_argument("--wifi-agc-more",action="store_true",help="fixed AGC23/24/25/26; requires --wifi-compact")
    parser.add_argument("--wifi-compact",action="store_true",help="five fixed four-pair phases; requires --wifi-bbp-batch")
    parser.add_argument("--wifi-bbp-batch",action="store_true",help="four-pair comparison; requires --wifi-bbp-agc")
    parser.add_argument("--wifi-bbp-agc",action="store_true",help="fixed AGC1/2/15/22 setup; requires --wifi-bbp-front")
    parser.add_argument("--wifi-bbp-front",action="store_true",help="fixed IBI/AGC and remaining CORE setup; requires --wifi-bbp-core")
    parser.add_argument("--wifi-bbp-core",action="store_true",help="fixed BBP CORE setup; requires --wifi-bbp-ready")
    parser.add_argument("--wifi-bbp-ready",action="store_true",help="read-only BBP readiness; requires --wifi-mac-format")
    parser.add_argument("--wifi-mac-format",action="store_true",help="fixed frame-format setup; requires --wifi-mac-basics")
    parser.add_argument("--wifi-mac-basics",action="store_true",help="fixed MAC basics initialization; requires --wifi-timing-probe")
    parser.add_argument("--wifi-timing-probe",action="store_true",help="capture distinct timing pairs with readback; requires --wifi-pair-probe")
    parser.add_argument("--wifi-pair-probe",action="store_true",help="capture two disabled-MAC write pairs; requires --wifi-write-probe")
    parser.add_argument("--wifi-write-probe",action="store_true",help="capture one disabled-MAC write reply; requires --wifi-radio-reset")
    parser.add_argument("--wifi-radio-reset",action="store_true",help="opt-in MAC/BBP reset before MCU probe; requires --wifi-mcu-probe")
    parser.add_argument("--wifi-mcu-probe",action="store_true",help="one-shot firmware register-read response capture; requires MAC startup and firmware package")
    parser.add_argument("--wifi-mac-startup",action="store_true",help="opt-in upstream MAC startup before MCU reset; requires firmware package")
    capture.add_argument("--wifi-firmware-package", type=Path, help="verified local mt7610e package; automatic MCU-readiness capture")
    parser.add_argument("--rtl8188cu-passive", type=Path,
                        help="use the measured channel 10 receive profile with --rtl8188cu-firmware")
    parser.add_argument("--rtl8188cu-wpa2", type=Path,
                        help="use a private Demers2.4 station/PMK record with --rtl8188cu-passive")
    parser.add_argument("--rtl8188cu-ip", action="store_true", help="bounded protected DHCP, DNS and HTTP trial")
    parser.add_argument("--rtl8188cu-desktop", action="store_true", help="attended Realtek Connect, Disconnect and same-boot reconnect trial")
    capture.add_argument("--rtl8188cu-firmware", type=Path,
                         help="stage a pinned RTL8188CUS firmware and license directory")
    capture.add_argument("--rtl8822bu-firmware", type=Path, help="run the Netgear firmware startup trial using this firmware directory")
    capture.add_argument("--rtl8822bu-replug-check", action="store_true", help="Netgear hub reattach with automatic post-connect traffic checks")
    capture.add_argument("--rtl8822bu-replug", action="store_true", help="attended Netgear hub reattach trial with desktop checklist")
    capture.add_argument("--rtl8822bu-auto", action="store_true", help="unattended Netgear connection and network trial")
    capture.add_argument("--rtl8822bu-desktop", action="store_true", help="attended Netgear Connect, Disconnect and same-boot reconnect trial")
    capture.add_argument("--rtl8822bu-wpa2", type=Path, help="run a bounded Netgear WPA2 exchange using this private station record")
    capture.add_argument("--rtl8822bu-passive", action="store_true", help="tune the Netgear and sample channel 10 without MAC transmit")
    capture.add_argument("--rtl8822bu-phy", type=Path, help="load the measured Netgear PHY profile with MAC traffic disabled")
    capture.add_argument("--rtl8822bu-board", action="store_true", help="capture Netgear board data with the radio gated after firmware startup")
    capture.add_argument("--rtl8822bu-identity", action="store_true", help="capture Netgear A6150 USB identity with a bound journal")
    capture.add_argument("--rtl8188cu-identity", action="store_true",
                         help="read the routed 0bda:8176 identity and save diagnostics")
    capture.add_argument("--wifi-capture",action="store_true",help="read captured Wi-Fi identity, save diagnostics and return automatically")
    parser.add_argument("--ap-coordinated-c3",action="store_true",help="explicit coordinated C3 diagnostic; requires --cpu-load-capture")
    parser.add_argument("--haswell-read-qualification",action="store_true",help="Explicit Air6,1 two-pass A-preseed qualification; zero target loads")
    parser.add_argument("--haswell-register-sample",action="store_true",help="Explicit Air6,1 two-pass guarded read-only register sampling")
    parser.add_argument("--haswell-window",action="store_true",help="Explicit Air6,1 mapping/retirement only; zero VT-d target loads")
    parser.add_argument("--haswell-ecam-boot",action="store_true",help="Explicit Air6,1 checked 2MiB ECAM adoption and dual-file raw proof")
    parser.add_argument("--haswell-alias-preinit",action="store_true",help="Capture sole-root alias/NX state before user init; report once after USB logging starts")
    parser.add_argument("--haswell-alias-context",action="store_true",help="Separate bounded RAM-only sole-managed-root census and read-only NX/EFER; no VT-d target access")
    parser.add_argument("--haswell-cache-context",action="store_true",help="Bounded read-only Air6,1 CPU cache and page-table RAM context; no VT-d mapping")
    parser.add_argument("--haswell-firmware-capture",action="store_true",help="Isolated Air6,1 firmware-only DMAR/full catalog capture; no VT-d registers")
    parser.add_argument("--haswell-home",action="store_true",help="Air6,1 bounded Home session with motion-aware workspace saves")
    parser.add_argument("--haswell-sustained",action="store_true",help="Air6,1 900-frame drag with system init and periodic USB logging")
    parser.add_argument("--haswell-drag",action="store_true",help="Air6,1 attended trackpad drag in the desktop trial")
    parser.add_argument("--haswell-desktop",action="store_true",help="Air6,1 bounded deskd cursor sweep and return")
    parser.add_argument("--haswell-motion",action="store_true",help="Air6,1 two-buffer motion and return")
    stationary_group = parser.add_mutually_exclusive_group()
    stationary_group.add_argument("--haswell-stationary-three", dest="haswell_stationary",
                                  action="store_const", const="three", default=False,
                                  help="Air6,1 three bounded wake cycles during one stationary pattern")
    stationary_group.add_argument("--haswell-stationary",action="store_true",help="Air6,1 release and reacquire wake during one stationary pattern")
    parser.add_argument("--haswell-flip-once",action="store_true",help="Air6,1 one visible pattern and return")
    parser.add_argument("--haswell-rehearse",action="store_true",help="Air6,1 one off-screen bind and restore, no flip")
    parser.add_argument("--haswell-park-once",action="store_true",help="Separate Air6,1 idle BCS disable until reset")
    parser.add_argument("--haswell-wake-once",action="store_true",help="Dedicated Air kernel, one temporary masked GT wake and release, no flip")
    parser.add_argument("--haswell-opregion",action="store_true",help="Read the captured Air OpRegion header and advertised public status fields")
    parser.add_argument("--haswell-gt",action="store_true",help="Read Haswell wake request and acknowledgement without waking the GT")
    parser.add_argument("--haswell-flush",action="store_true",help="Measure private full-frame copy and CLFLUSH against pipe A")
    parser.add_argument("--haswell-copy",action="store_true",help="Exercise the Air X-tile packer in private CPU memory without GPU writes")
    parser.add_argument("--haswell-ram",action="store_true",help="Read allocator tags for the inherited Haswell graphics references")
    parser.add_argument("--haswell-physical",action="store_true",help="Classify physical references in the compared Haswell GGTT snapshot")
    parser.add_argument("--haswell-route",action="store_true",help="Sample display controls and pipe A frame progress around the GGTT survey")
    parser.add_argument("--haswell-table",action="store_true",help="Compare every Haswell GGTT entry twice without following it")
    parser.add_argument("--haswell-slots",action="store_true",help="Observe two Air6,1 GPU-only candidate slots without writes")
    parser.add_argument("--haswell-linux-fences",action="store_true",help="Observe32 fences under the exact Linux Haswell model; not hardware ownership")
    parser.add_argument("--haswell-tilectl",action="store_true",help="Add bounded raw CPU TILECTL observations to the dedicated Haswell profile")
    parser.add_argument("--haswell-backing-capture",action="store_true",help="Isolated exact Air6,1 read-only GGTT vector pilot")
    parser.add_argument("--ap-platform-audit",action="store_true",help="Read-only graphics and latency diagnostics; requires package audit")
    parser.add_argument("--ap-package-audit",action="store_true",help="Read-only package/PCI diagnostics during coordinated C3")
    timer_group=parser.add_mutually_exclusive_group()
    timer_group.add_argument("--ap-allidle-test",dest="ap_timer_test",action="store_const",const="allidle",
                             help="Air7,1 RTC-backed four-thread core and package idle measurements after timer proof")
    timer_group.add_argument("--ap-cycles-test",dest="ap_timer_test",action="store_const",const="cycles",
                             help="Air7,1 32 guarded waits and core C3 measurements after timer proof")
    timer_group.add_argument("--ap-single-test",dest="ap_timer_test",action="store_const",const="single",
                             help="Air7,1 one guarded BSP MWAIT after timer proof")
    timer_group.add_argument("--ap-timer-test",action="store_true",help="Air7,1 early processor startup and polled timer delivery")
    parser.add_argument("--air72-peer-idle", action="store_true",
                        help="Air7,2 isolated C1 mailboxes followed by secondary-only C3 with active BSP")
    parser.add_argument("--ap-ownership-test",action="store_true",help="separate MP diagnostic kernel with bounded secondary-CPU mailboxes")
    parser.add_argument("--mwait-deep-test",action="store_true",help="explicit bounded Haswell or Air7,1 C3 hint trial; requires --cpu-load-capture")
    parser.add_argument("--mwait-wakeup-test",action="store_true",help="explicit native shallow wakeup trial; requires --cpu-load-capture")
    parser.add_argument("--air71-cpu-wake", action="store_true", help="instrument v35 or explicit C3 capture on Air7,1")
    capture.add_argument("--cpu-load-capture",action="store_true",help="bounded idle/load/recovery diagnostic; save and return on handled failure")
    capture.add_argument("--keyboard-capture",action="store_true",help="guided typing test, save results and return automatically")
    capture.add_argument("--desktop-idle-capture",action="store_true",help="measure the desktop for 60 seconds, save screenshot/logs, unmount and return")
    capture.add_argument("--battery-home-transitions",action="store_true",help="guided Home AC unplug/reconnect capture; input required, automatic return")
    capture.add_argument("--battery-home-work",action="store_true",help="attended five-minute Home typing/file capture; save and exit normally")
    capture.add_argument("--battery-home-desktop",action="store_true",help="automatic 180-second ordinary Home desktop and battery capture")
    capture.add_argument("--battery-home-session",action="store_true",help="automatic held Home session with Text/file work; requires a fresh battery-study directory")
    capture.add_argument("--battery-home",action="store_true",help="automatic held mounted-Home battery boundary; no interactive input")
    capture.add_argument("--battery-smbus-files",action="store_true",help="automatic parked SMBus and Text file-worker capture; requires fresh image")
    capture.add_argument("--battery-smbus",action="store_true",help="automatic parked native SMBus host event capture")
    capture.add_argument("--battery-query",action="store_true",help="automatic parked query-refusal/retirement capture; returns if not exercised")
    capture.add_argument("--battery-controls",action="store_true",help="automatic System start/stop study with parked workspace")
    capture.add_argument("--battery-app-files",action="store_true",help="automatic Text file-worker and battery overlap; requires a fresh image")
    capture.add_argument("--battery-load",action="store_true",help="automatic RAM Text, isolated filesystem and battery overlap; requires a fresh image")
    capture.add_argument("--battery-text",action="store_true",help="automatic RAM-only full Text editing and battery overlap; leave input alone")
    capture.add_argument("--battery-desktop",action="store_true",help="automatic RAM-only compositor and cached battery overlap; no storage load")
    capture.add_argument("--battery-filesystem",action="store_true",help="automatic battery sampling with a prepared isolated filesystem image")
    capture.add_argument("--battery-usb-write",action="store_true",help="automatic battery sampling with bounded scratch data writes and flushes")
    capture.add_argument("--battery-usb-read",action="store_true",help="automatic battery sampling with write-revoked real USB reads")
    capture.add_argument("--battery-service",action="store_true",help="unattended cached-reader and service start/stop diagnostic; checkpoint and return even on failure")
    capture.add_argument("--battery-transitions",action="store_true",help="guided AC unplug/replug diagnostic; persistent instructions and bounded waits")
    capture.add_argument("--air71-battery-home-transitions",dest="battery_capture",action="store_const",const="air71-home-ac",
                         help="Air7,1 guided Home AC, discharge and reconnect test with three screenshots")
    capture.add_argument("--air71-battery-home-desktop",dest="battery_capture",action="store_const",const="air71-monitor",
                         help="Air7,1 three-minute Home battery monitor, screenshot and clean automatic return")
    capture.add_argument("--air71-battery-transitions",dest="battery_capture",action="store_const",const="air71-ac",
                         help="Air7,1 parked AC disconnect/discharge/reconnect with prompts and automatic return")
    capture.add_argument("--air71-battery-smbus",dest="battery_capture",action="store_const",const="air71-smbus",
                         help="Air7,1 short parked SMBus event capture with automatic return")
    capture.add_argument("--air71-battery-capture",dest="battery_capture",action="store_const",const="air71",
                         help="isolated Air7,1 five-sample battery trial with automatic return")
    capture.add_argument("--battery-capture",action="store_true",help="explicit native battery diagnostic kernel; save and return only after clean teardown")
    capture.add_argument("--aml-capture",action="store_true",help="run the isolated snapshot-only AML diagnostic with workspace logging; return only after clean completion")
    capture.add_argument("--intel-memory-capture",action="store_true",help="Air7,2 full padded private backing/ownership qualification; no GPU writer")
    capture.add_argument("--intel-memory-fixture",action="store_true",help="actual backing ownership fixture; no native GPU authority")
    capture.add_argument("--intel-lifetime-capture",action="store_true",help="exact Air7,1 or Air7,2 shadow scanout ownership/lifetime trial; no GPU writes")
    capture.add_argument("--intel-lifetime-fixture",action="store_true",help="synthetic shadow scanout guest fixture; not native acceptance")
    capture.add_argument("--intel-engine-prepare",action="store_true",help="Five-engine prepare/hold/cancel; no reset or memory grant")
    capture.add_argument("--intel-ring-transition",action="store_true",help="Original-owner enabled-ring transition and fresh epoch census; no reset")
    capture.add_argument("--intel-command-ownership",action="store_true",help="Native held DMA/cache/reader admission dry run; no GPU grant")
    capture.add_argument("--intel-command-memory",action="store_true",help="Private CPU command backing/mapping ownership; no GPU submission")
    capture.add_argument("--intel-ggtt-invalidate",action="store_true",help="Combined original-held remapper and System Agent invalidation")
    capture.add_argument("--intel-vtd-drain",action="store_true",help="Original held disabled-state VT-d memory drain, distinct v36")
    capture.add_argument("--intel-source-audit",action="store_true",help="Original held PCI/cache/display-reader observation, distinct v35; no ownership grant")
    capture.add_argument("--intel-source-engines",action="store_true",help="Original-source five-engine ready hold inside maintained requester, distinct v34; no memory grant")
    capture.add_argument("--intel-source-requester",action="store_true",help="Original-source maintained PCI requester hold, distinct v33; no GPU memory grant")
    capture.add_argument("--intel-startup-transfer",action="store_true",help="Original-source address-owner lifetime, distinct v32; native missing assurances refuse")
    capture.add_argument("--intel-startup-buffers",action="store_true",help="Original-source binding of two private held buffers, distinct v31; no GPU PTE stores")
    capture.add_argument("--intel-startup-source",action="store_true",help="Original enabled/nonzero or disabled/zero reset and read-only source, distinct v30")
    capture.add_argument("--intel-nonzero-source",action="store_true",help="Original live nonzero reset then bounded read-only GGTT source binding")
    capture.add_argument("--intel-nonzero-reset",action="store_true",help="Original enabled entry then maintained nonzero-geometry BCS8 reset/preservation")
    capture.add_argument("--intel-entry-requester",action="store_true",help="Original state-aware entry/reset then bounded original-claim requester restoration")
    capture.add_argument("--intel-ring-reset",action="store_true",help="Live state-aware entry then unchanged zero-geometry reset under original owner")
    capture.add_argument("--intel-submission-guard",dest="intel_stolen_capture",action="store_const",const="submission-guard",
                         help="exclude CPU submission-register mappings through the firmware slot loan")
    capture.add_argument("--intel-firmware-import",dest="intel_stolen_capture",action="store_const",const="firmware-import",
                         help="import both firmware scanout spans and borrow one populated page, read-only")
    capture.add_argument("--intel-private-range",dest="intel_stolen_capture",action="store_const",const="private-range",
                         help="reserve and recheck a separate unmapped GGTT interval")
    capture.add_argument("--intel-scanout-range",dest="intel_stolen_capture",action="store_const",const="scanout-range",
                         help="Reread the exact second-surface GGTT range and its fences under display exclusion")
    capture.add_argument("--intel-stolen-capture",action="store_true",help="Read-only full inherited/candidate GTT census; no allocation or GPU write grant")
    capture.add_argument("--intel-bcs-context",action="store_true",help="Private CPU context image across original full-GT lifetime; no GPU mapping/submission; wire8")
    capture.add_argument("--intel-gt-arena",action="store_true",help="Private CPU command arena bound to original full-GT memory lifetime; wire7")
    capture.add_argument("--intel-gt-ring-check", dest="intel_gt_flush", action="store_const", const="ring-check",
                         default=False, help="Disable a matching empty blitter if enabled and verify GGTT before reset")
    capture.add_argument("--intel-gt-entry-check", dest="intel_gt_flush", action="store_const", const="entry-check",
                         default=False, help="Observe the disabled ring and private GGTT range before reset")
    capture.add_argument("--intel-gt-wake-check", dest="intel_gt_flush", action="store_const", const="wake-check",
                         default=False, help="Temporary forcewake and engine samples before any ring control")
    capture.add_argument("--intel-gt-desktop-air71", dest="intel_gt_flush", action="store_const", const="desktop-air71",
                         help="Air7,1 only, scanout qualification and attended double-buffered desktop")
    capture.add_argument("--intel-gt-scanout-air71", dest="intel_gt_flush", action="store_const", const="scanout-air71",
                         help="Air7,1 only, early GT reset and one scanout round trip")
    capture.add_argument("--intel-gt-ring-check-air71", dest="intel_gt_flush", action="store_const", const="ring-check-air71",
                         help="Air7,1 EFI helper and state-aware ring check before reset")
    capture.add_argument("--intel-gt-vcs1-wpulse-air71", dest="intel_gt_flush", action="store_const", const="wake-check-vcs1-wpulse-air71",
                         help="Air7,1 guarded Broadwell display power well pulse under HDMI reset")
    capture.add_argument("--intel-gt-vcs1-hreset-air71", dest="intel_gt_flush", action="store_const", const="wake-check-vcs1-hreset-air71",
                         help="Air7,1 guarded display audio link reset with well powered")
    capture.add_argument("--intel-gt-vcs1-hwake-air71", dest="intel_gt_flush", action="store_const", const="wake-check-vcs1-hwake-air71",
                         help="Air7,1 exclusive display audio hwake GET with well powered")
    capture.add_argument("--intel-gt-vcs1-widget-air71", dest="intel_gt_flush", action="store_const", const="wake-check-vcs1-widget-air71",
                         help="Air7,1 exclusive display audio widget GET with well powered")
    capture.add_argument("--intel-gt-vcs1-vendor-air71", dest="intel_gt_flush", action="store_const", const="wake-check-vcs1-vendor-air71",
                         help="Air7,1 exclusive display audio vendor GET with well powered")
    capture.add_argument("--intel-gt-vcs1-transfer-air71", dest="intel_gt_flush", action="store_const", const="wake-check-vcs1-transfer-air71",
                         help="Air7,1 overlapping display well requests and verified return")
    capture.add_argument("--intel-gt-vcs1-d3idle-air71", dest="intel_gt_flush", action="store_const", const="wake-check-vcs1-d3idle-air71",
                         help="Air7,1 coordinated C7s during PCH D0 D3hot D0")
    capture.add_argument("--intel-gt-vcs1-d3hot-air71", dest="intel_gt_flush", action="store_const", const="wake-check-vcs1-d3hot-air71",
                         help="Air7,1 isolated PCH audio D3hot and link recovery")
    capture.add_argument("--intel-gt-vcs1-preack-air71", dest="intel_gt_flush", action="store_const", const="wake-check-vcs1-preack-air71",
                         help="Air7,1 SDIN0 acknowledgement before PCH link reset")
    capture.add_argument("--intel-gt-vcs1-crst-air71", dest="intel_gt_flush", action="store_const", const="wake-check-vcs1-crst-air71",
                         help="Air7,1 D0 PCH audio pause and crst")
    capture.add_argument("--intel-gt-vcs1-restart-air71", dest="intel_gt_flush", action="store_const", const="wake-check-vcs1-restart-air71",
                         help="Air7,1 D0 PCH audio pause and restart")
    capture.add_argument("--intel-gt-vcs1-routes-air71", dest="intel_gt_flush", action="store_const", const="wake-check-vcs1-routes-air71",
                         help="Air7,1 CS4208 routes and guarded disabled tag restoration")
    capture.add_argument("--intel-gt-vcs1-codec-air71", dest="intel_gt_flush", action="store_const", const="wake-check-vcs1-codec-air71",
                         help="Air7,1 coordinated waits followed by exclusive CS4208 GET power queries")
    capture.add_argument("--intel-gt-vcs1-bcs-air71", dest="intel_gt_flush", action="store_const", const="wake-check-vcs1-bcs-air71",
                         help="Air7,1 guarded idle blitter disable and fresh census before C7s")
    capture.add_argument("--intel-gt-vcs1-pch-air71", dest="intel_gt_flush", action="store_const", const="wake-check-vcs1-pch-air71",
                         help="Air7,1 temporary onboard HDA bus-master inhibit under C7s")
    capture.add_argument("--intel-gt-vcs1-c7s-air71", dest="intel_gt_flush", action="store_const", const="wake-check-vcs1-c7s-air71",
                         help="Air7,1 RTC-protected C3/C7s/C3 comparison with temporary VCS1 10")
    capture.add_argument("--intel-gt-vcs1-depth-air71", dest="intel_gt_flush", action="store_const", const="wake-check-vcs1-depth-air71",
                         help="Air7,1 RTC-protected C3/C6/C3 comparison with temporary VCS1 10")
    capture.add_argument("--intel-gt-vcs1-rtc-air71", dest="intel_gt_flush", action="store_const", const="wake-check-vcs1-rtc-air71",
                         help="Air7,1 temporary VCS1 10 with RTC-protected idle and rollback")
    capture.add_argument("--intel-gt-rc6-idle-air71", dest="intel_gt_flush", action="store_const", const="wake-check-rc6-idle-air71",
                         help="Air7,1 inherited VCS1, RC6 and RTC-backed CPU idle capture")
    capture.add_argument("--intel-gt-vcs1-c3-air71", dest="intel_gt_flush", action="store_const", const="wake-check-vcs1-c3-air71",
                         help="Air7,1 VCS1 64/10/64 with coordinated C3 and package counters")
    capture.add_argument("--intel-gt-vcs1-air71", dest="intel_gt_flush", action="store_const", const="wake-check-vcs1-air71",
                         help="Air7,1 only, temporary VCS1 MAX_IDLE 64/10/64 RC6 comparison")
    capture.add_argument("--intel-gt-wake-check-air71", dest="intel_gt_flush", action="store_const", const="wake-check-air71",
                         help="Air7,1 EFI helper and temporary forcewake census")
    capture.add_argument("--intel-gt-handoff-air71", dest="intel_gt_flush", action="store_const", const="handoff-air71",
                         help="Air7,1 EFI helper and early observation before forcewake")
    capture.add_argument("--intel-gt-handoff", dest="intel_gt_flush", action="store_const", const="handoff",
                         default=False, help="Trace EFI and the early read-only GPU checks before forcewake")
    capture.add_argument("--intel-gt-desktop", dest="intel_gt_flush", action="store_const", const="desktop",
                         help="Air7,2 native scanout qualification and interactive double-buffered desktop")
    capture.add_argument("--intel-gt-scanout", dest="intel_gt_flush", action="store_const", const="scanout",
                         default=False, help="Post-EFI Air7,2 private framebuffer and reversible hardware flip")
    capture.add_argument("--intel-gt-flush", nargs="?", const=True, default=False, choices=("rc6-ggtt", "rc6-drain"),
                         help="Held Broadwell flush wire12 image or bounded RC6 observation")
    capture.add_argument("--intel-gt-aux", action="store_true", help="Held Broadwell auxiliary reader wire11 image")
    capture.add_argument("--intel-gt-primary", action="store_true", help="Live full-GT primary footprint wire10 image")
    capture.add_argument("--intel-gt-range", action="store_true", help="Read-only full-GT translation preservation wire9 image")
    capture.add_argument("--intel-gt-memory",dest="intel_gt_memory",action="store_true",help="Original full-GT post-reset remapper/GGTT child; isolated wire6 image")
    capture.add_argument("--intel-gt-bootstrap-practical",dest="intel_gt_practical",action="store_true",help="Measured practical GT aggregate policy; separate image and wire5")
    capture.add_argument("--intel-gt-bootstrap-seconds",dest="intel_gt_seconds",action="store_true",help="Explicit multi-second diagnostic timing; no ordinary timing acceptance")
    capture.add_argument("--intel-gt-bootstrap",action="store_true",help="Separate original full-GT reset/fence restoration/new epoch; no GPU memory grant")
    capture.add_argument("--intel-ring-entry",action="store_true",help="Original-owner state-aware ring transition and fresh epoch census; no reset")
    capture.add_argument("--intel-joint-admit",action="store_true",help="Same-owner disabled BCS observation before unchanged reset admission")
    capture.add_argument("--intel-hda-shutdown",action="store_true",help="Pre-init original HDA/BCS shutdown and preservation; no reset or memory grant")
    capture.add_argument("--intel-gpu-hold",action="store_true",help="Original-claim GPU requester inhibit/drain/restore; no memory grant")
    capture.add_argument("--intel-joint",action="store_true",help="Maintained HDA inhibition and original GPU claim under one owner; no PTE writer")
    capture.add_argument("--intel-rehold",action="store_true",help="Post-reset BCS re-arm and original-borrow child, restoring the old state; no PTE writer")
    capture.add_argument("--intel-held-interval",action="store_true",help="Original candidate GGTT entry under the post-reset preparation borrow; read-only, no GPU grant")
    capture.add_argument("--intel-held-reset",action="store_true",help="BCS8 reset under maintained five-engine preparation; no memory grant")
    capture.add_argument("--intel-held-requester",action="store_true",help="PCI AF capture during maintained five-engine preparation; no reset or memory grant")
    capture.add_argument("--intel-requester",action="store_true",help="Read-only Air7,2 PCI AF requester capture; no BME/FLR/reset writes")
    capture.add_argument("--intel-takeover-preflight",action="store_true",help="Read-only all-engine reset controls; no reset or memory grant")
    capture.add_argument("--intel-bcs-shutdown-trial",action="store_true",help="Fresh already-disabled observation within BCS reset borrow; no enabled-ring writer")
    capture.add_argument("--intel-bcs-reset-trial",action="store_true",help="Isolated BCS-only reset and preservation; no memory/cache grant")
    capture.add_argument("--intel-reset-ready-trial",action="store_true",help="Isolated bounded BCS reset request/ready/cancel; no actual reset/drain/cache authority")
    capture.add_argument("--intel-completion-audit",action="store_true",help="Isolated read-only engine/flip-wait/TLB and cache-ordering context audit; no flush/reset/invalidate permission")
    capture.add_argument("--intel-reader-audit",action="store_true",help="Isolated pinned non-posted and display-reader audit")
    capture.add_argument("--intel-hda-lease-trial",action="store_true",help="cooperative pinned HDA inhibit lease, read-only dependent check, guarded restore; no DMA drain/memory grant")
    capture.add_argument("--intel-hda-owner-trial",action="store_true",help="cooperative EFI display-HDA command16 bus-master inhibit/restore; no DMA retirement or memory transfer")
    capture.add_argument("--intel-hda-capture",action="store_true",help="isolated read-only display-HDA DMA census; no wake, MMIO/config writes or memory transfer")
    capture.add_argument("--intel-shutdown-trial",action="store_true",help="separate guarded idle blitter shutdown and fresh engine/reader preservation; no reset")
    capture.add_argument("--intel-blitter-trial",action="store_true",help="dedicated cooperative boot BCS handoff, idle-only single disable and read-only plane audit; no GPU memory transfer")
    capture.add_argument("--intel-engine-capture",action="store_true",help="dedicated read-only engine census under bounded native wake; no engine control or range transfer")
    capture.add_argument("--intel-wake-trial",action="store_true",help="dedicated CPU0 cooperative-UEFI bounded wake diagnostic; no engine control or GPU range transfer")
    capture.add_argument("--intel-gt-firmware-capture",action="store_true",help="exact Air7,1 and Air7,2 read-only firmware handoff census; no mailbox calls or native wake")
    capture.add_argument("--intel-gt-preflight-capture",action="store_true",help="exact Air7,1 and Air7,2 read-only GT request/ACK and ASLS/SWSCI preflight; no wake or engine access")
    capture.add_argument("--intel-handoff-capture",action="store_true",help="Air7,1 and Air7,2 boot CPU client exclusion and managed-range refusal qualification; no GPU writes")
    capture.add_argument("--intel-window-capture",action="store_true",help="exact Air7,1 or Air7,2 read-only aperture geometry and candidate GGTT entries")
    capture.add_argument("--intel-cache-capture",action="store_true",help="read-only CPU PAT/MTRR cache prerequisite with inherited backing preservation")
    capture.add_argument("--intel-dma-capture",action="store_true",help="exact Air7,1 or Air7,2 read-only DMA-remapping state; no control writes")
    capture.add_argument("--intel-edp-baseline", action="store_true",
                         help="Air7,2 inherited PHY, backing, and primary-plane CRC baseline")
    capture.add_argument("--intel-edp-cycle", action="store_true",
                         help="Air7,2 native isolated eDP shutdown and CRC-checked restore")
    capture.add_argument("--intel-edp-flr-preflight", action="store_true",
                         help="Air7,2 framebuffer and PCI checkpoint at the dark display boundary")
    capture.add_argument("--intel-edp-dark-well", action="store_true",
                         help="Air7,2 reversible driver display-well request at the dark boundary")
    capture.add_argument("--intel-edp-pci-hold", action="store_true",
                         help="Air7,2 reversible PCI decode close/reopen with the panel dark")
    capture.add_argument("--intel-edp-dark-pwm", action="store_true",
                         help="Air7,2 restore the original PCH PWM with the panel off")
    capture.add_argument("--intel-edp-span-handoff", nargs="?", const="one", choices=("one", "drain", "flip", *PEER_EDP_MODES),
                         help="Air7,2 span observation, PCI remapper drain, or vblank test on existing aliases")
    capture.add_argument("--intel-edp-dark-pps", action="store_true",
                         help="Air7,2 restore the panel sequencer timings after T12")
    capture.add_argument("--intel-backing-capture",action="store_true",help="exact Air7,1 or Air7,2 bounded read-only fence/GGTT observation; save and return")
    capture.add_argument("--intel-display-capture",action="store_true",help="exact Air7,1 or Air7,2 inherited display observation; no GPU control writes; save and return")
    capture.add_argument("--idle-capture", action="store_true", help="sample idle scheduling and cached devices for 60 seconds, save, unmount and return")
    parser.add_argument("--desktop-battery",action="store_true",help="ordinary Home session with explicit battery monitoring; Ctrl+Alt+Esc exits")
    parser.add_argument("--air71-keylight-range",action="store_true",help="opt in to full keyboard lighting with Air7,1 Home services")
    parser.add_argument("--air71-keylight",action="store_true",help="opt in to limited Air7,1 keyboard lighting with Home services")
    parser.add_argument("--desktop-services",action="store_true",help="add existing brightness, HDA, read-only sensors and ECM discovery to --desktop-battery")
    passive = parser.add_mutually_exclusive_group()
    passive.add_argument("--air71-battery-preflight", dest="battery_preflight", action="store_const", const="air71",
                         help="automatic passive Air7,1 PM1/GPE/EC status check")
    passive.add_argument("--battery-preflight",action="store_true",help="passive Air6,1 PM1/GPE/EC-status capture; no live battery sampling")
    parser.add_argument("--battery-air61",action="store_true",help="exact Air6,1 battery kernel; use a capture or --desktop-battery --desktop-volume")
    parser.add_argument("--storage-wait-capture",action="store_true",help="counterbalanced fixed-file USB polling/wait comparison; saves and returns automatically")
    parser.add_argument("--wifi-reuse5",action="store_true",help="bounded native reusable DMA page binding")
    parser.add_argument("--wifi-first-auth5",action="store_true",help="bounded initial AUTH radio/RX trace;requires full survey profile")
    parser.add_argument("--wifi-survey5",action="store_true",help="bounded fresh discovery windows after one primed calibration;requires HTTP reconnect")
    parser.add_argument("--wifi-cal5-prime",action="store_true",help="prime main RX before one calibration and hand a fresh ring to HTTP reconnect")
    parser.add_argument("--wifi-reconnect5-http",action="store_true",help="two fresh actual HTTP connection lifetimes;requires journaled reconnect profile")
    parser.add_argument("--wifi-reconnect5-journal",action="store_true",help="full calibration/two-connection capture with independent startup and terminal checkpoints")
    parser.add_argument("--startup-journal",type=Path,help="bound descriptor for independent EFI checkpoint capture")
    parser.add_argument("--wifi-reconnect5",action="store_true",help="two fresh native connection generations on one held adapter;requires automatic cleanup stack profile, no HTTP")
    parser.add_argument("--wifi-desktop-auto-http",action="store_true",
                        help="automatically verify ordinary HTTP on two Edimax desktop connections")
    parser.add_argument("--wifi-desktop-reconnect",action="store_true",help="two user-directed associations in the primed desktop owner trial")
    parser.add_argument("--wifi-desktop-active-remove",action="store_true",help="verify paced Wi-Fi traffic then retire the USB adapter after live removal")
    parser.add_argument("--wifi-desktop-replug",action="store_true",help="reload Wi-Fi firmware and verify a second desktop connection after reinsert")
    parser.add_argument("--wifi-desktop-reattach",action="store_true",help="prove root-port USB reattachment after a clean desktop disconnect")
    parser.add_argument("--wifi-desktop-owner",action="store_true",help="attended System Wi-Fi and USB workspace trial with the resident native owner")
    parser.add_argument("--wifi-http5",action="store_true",help="native encrypted TCP/HTTP through a prelive real process and prepared worker;requires cleanup stack profile")
    parser.add_argument("--wifi-cal5-cleanup",action="store_true",help="reserve separate immutable calibration cleanup RX entries;requires production stack profile")
    parser.add_argument("--wifi-stack5",action="store_true",help="bounded production DHCP/DNS and64 exact gateway pings through the original encrypted provider")
    parser.add_argument("--wifi-stream5-dhcp",action="store_true",help="explicit one-Discover retransmission after a bounded reply timeout;requires encrypted-stream parent")
    parser.add_argument("--wifi-stream5",action="store_true",help="separate encrypted streaming owner;strict IP setup and64 matching gateway echoes across real RX/TX ring boundaries")
    parser.add_argument("--wifi-nop5",action="store_true",help="controller-only63 NoOps,fenced descriptor rebase and64th NoOp;MAC disabled,no radio frames or keys")
    parser.add_argument("--wifi-provider5",action="store_true",help="bounded nonblocking native provider USB handoff")
    parser.add_argument("--wifi-data5",action="store_true",help="bounded authenticated encrypted DHCP/DNS/echo window")
    parser.add_argument("--wifi-wpa5",action="store_true",help="bounded software-key four-way child")
    parser.add_argument("--wifi-wpa5-pmk",type=Path,help="private 0600 PMK record for this explicit candidate")
    parser.add_argument("--storage-only-capture",action="store_true",help="isolated fixed32KiB filesystem/direct-extent write/flush/readback comparison at1%% volume")
    parser.add_argument("--storage-metadata-trace",action="store_true",help="audit all metadata fields; requires --storage-only-capture")
    parser.add_argument("--storage-command-trace",action="store_true",help="attribute existing filesystem commands; requires --storage-only-capture")
    parser.add_argument("--air61-work-proof", help="pin both GPT hashes for the internal work partition")
    args = parser.parse_args()
    if args.air72_ssd_probe_volume is not None or args.air72_ssd_write_volume is not None:
        write = args.air72_ssd_write_volume is not None
        volume = args.air72_ssd_write_volume if write else args.air72_ssd_probe_volume
        option = "--air72-ssd-write-volume" if write else "--air72-ssd-probe-volume"
        if args != parser.parse_args(["stage", option, volume]):
            parser.error("Air7,2 SSD check requires a standalone stage")
        try:
            stage(air72_ssd_probe_volume=volume, air72_ssd_write=write)
        except (OSError, ValueError, KeyError, RuntimeError, subprocess.CalledProcessError) as error:
            parser.exit(1, f"hardware-boot: {error}\n")
        return
    if args.air62_home_volume is not None or args.air62_home_trial:
        if not args.air62_home_volume or args != parser.parse_args(
                ["stage", "--air62-home-volume", args.air62_home_volume] +
                (["--air62-home-trial"] if args.air62_home_trial else [])):
            parser.error("Air6,2 Home requires a standalone stage with --air62-home-volume")
        try:
            stage(air62_home_volume=args.air62_home_volume, air62_home_trial=args.air62_home_trial)
        except (OSError, ValueError, KeyError, RuntimeError, subprocess.CalledProcessError) as error:
            parser.exit(1, f"hardware-boot: {error}\n")
        return
    if args.air62_desktop_volume is not None or args.air62_ssd_first or args.air62_scanout or args.air62_backing or args.air62_ggtt or args.air62_map or args.air62_flip or args.air62_motion or args.air62_present or args.air62_wifi or args.air62_saved:
        if not args.air62_desktop_volume or args != parser.parse_args(
                ["stage", "--air62-desktop-volume", args.air62_desktop_volume] +
                (["--air62-ssd-first"] if args.air62_ssd_first else []) +
                (["--air62-scanout"] if args.air62_scanout else []) +
                (["--air62-backing"] if args.air62_backing else []) +
                (["--air62-ggtt"] if args.air62_ggtt else []) +
                (["--air62-saved"] if args.air62_saved else []) +
                (["--air62-wifi"] if args.air62_wifi else []) +
                (["--air62-present"] if args.air62_present else []) +
                (["--air62-motion"] if args.air62_motion else []) +
                (["--air62-flip"] if args.air62_flip else []) +
                (["--air62-map"] if args.air62_map else [])):
            parser.error("--air62-desktop-volume requires a standalone stage")
        try:
            stage(air62_desktop_volume=args.air62_desktop_volume, air62_ssd_first=args.air62_ssd_first,
                  air62_scanout=args.air62_scanout, air62_backing=args.air62_backing, air62_ggtt=args.air62_ggtt,
                  air62_map=args.air62_map, air62_flip=args.air62_flip, air62_motion=args.air62_motion, air62_present=args.air62_present, air62_wifi=args.air62_wifi, air62_saved=args.air62_saved)
        except (OSError, ValueError, KeyError, RuntimeError, subprocess.CalledProcessError) as error:
            parser.exit(1, f"hardware-boot: {error}\n")
        return
    if args.air_bcm4360:
        option = bcm4360_option(args.air_bcm4360)
        if not args.desktop_volume or args != parser.parse_args(["stage", "--desktop-volume", args.desktop_volume, option]):
            parser.error(f"{option} requires stage --desktop-volume without other options")
    if args.air_edimax_surprise and (args.air_edimax_replug or args.air_edimax_auto or not args.air_edimax_package):
        parser.error("--air-edimax-surprise requires the Air firmware package and a separate test")
    if args.air_edimax_replug and (args.air_edimax_auto or not args.air_edimax_package):
        parser.error("--air-edimax-replug requires the Air firmware package and a separate test")
    if args.air_edimax_auto and not args.air_edimax_package:
        parser.error("--air-edimax-auto requires --air-edimax-package")
    if args.air_edimax_package is not None and (not args.desktop_volume or args != parser.parse_args(
            ["stage", "--desktop-volume", args.desktop_volume, "--air-edimax-package", args.air_edimax_package] +
            (["--air-edimax-surprise"] if args.air_edimax_surprise else ["--air-edimax-replug"] if args.air_edimax_replug else ["--air-edimax-auto"] if args.air_edimax_auto else []))):
        parser.error("--air-edimax-package requires stage --desktop-volume without other options")
    if (args.intel_ring_entry or args.intel_ring_transition or args.intel_joint_admit or args.intel_hda_shutdown or args.intel_gpu_hold or args.intel_joint or args.intel_rehold or args.intel_held_interval or args.intel_memory_capture or args.intel_memory_fixture or args.intel_held_reset or args.intel_held_requester or args.intel_requester or args.intel_shutdown_trial or args.intel_bcs_reset_trial or args.intel_reset_ready_trial or args.intel_completion_audit or args.intel_reader_audit or args.intel_hda_lease_trial or args.intel_hda_owner_trial or args.intel_hda_capture or args.intel_blitter_trial or args.intel_engine_capture or args.intel_wake_trial or args.intel_gt_firmware_capture or args.intel_gt_preflight_capture or args.intel_handoff_capture or args.intel_window_capture or args.intel_cache_capture or args.intel_dma_capture or args.intel_display_capture or args.intel_backing_capture or args.intel_lifetime_capture or args.intel_lifetime_fixture) and (args.action!="stage" or not args.laptop_probe_volume or args.hold_on_failure or args.battery_air61 or args.battery_preflight or args.storage_wait_capture or args.desktop_volume):
        parser.error("Intel observation requires stage --laptop-probe-volume without other profiles or --hold-on-failure")
    if args.air62_ssd_run is not None and not (args.air62_ssd_desktop and args.air62_ssd_auto and
                                                  args.air62_ssd_probe_volume and 2 <= args.air62_ssd_run <= 99):
        parser.error("--air62-ssd-run requires the automatic regular desktop and a run number from 2 to 99")
    if args.air62_ssd_session and not args.air62_ssd_desktop:
        parser.error("--air62-ssd-session requires --air62-ssd-desktop")
    if args.air62_ssd_desktop and not args.air62_ssd_general:
        parser.error("--air62-ssd-desktop requires --air62-ssd-general")
    if args.air62_ssd_general and not (args.air62_ssd_auto or args.air62_ssd_browse):
        parser.error("--air62-ssd-general requires a desktop trial")
    if args.air62_ssd_auto and args.air62_ssd_browse:
        parser.error("Select one Air6,2 desktop trial")
    if (args.air62_ssd_auto or args.air62_ssd_browse) and (not args.air62_ssd_probe_volume or args.air62_ssd_partition_read):
        parser.error("Air6,2 browsing requires a standalone probe volume")
    if args.air62_ssd_ext4_ranges and not args.air62_ssd_ext4_files:
        parser.error("Air6,2 range trial requires --air62-ssd-ext4-files")
    if args.air62_ssd_ext4_files and not args.air62_ssd_ext4_walk:
        parser.error("Air6,2 file inspection requires --air62-ssd-ext4-walk")
    if args.air62_ssd_ext4_walk and not args.air62_ssd_ext4_super:
        parser.error("Air6,2 directory traversal requires --air62-ssd-ext4-super")
    if args.air62_ssd_ext4_super and (args.air62_ssd_efi_fat32 or not args.air62_ssd_partition_read):
        parser.error("Air6,2 ext4 requires partition reads without the FAT32 trial")
    if args.air62_ssd_efi_fat32 and not args.air62_ssd_partition_read:
        parser.error("Air6,2 FAT32 requires --air62-ssd-partition-read")
    if args.air62_ssd_partition_read and not args.air62_ssd_probe_volume:
        parser.error("Air6,2 partition reads require --air62-ssd-probe-volume")
    if args.air62_ssd_probe_volume:
        recipe = ["stage", "--air62-ssd-probe-volume", args.air62_ssd_probe_volume]
        if args.air62_ssd_partition_read:
            recipe.append("--air62-ssd-partition-read")
        if args.air62_ssd_efi_fat32:
            recipe.append("--air62-ssd-efi-fat32")
        if args.air62_ssd_ext4_super:
            recipe.append("--air62-ssd-ext4-super")
        if args.air62_ssd_ext4_walk:
            recipe.append("--air62-ssd-ext4-walk")
        if args.air62_ssd_ext4_files:
            recipe.append("--air62-ssd-ext4-files")
        if args.air62_ssd_run is not None:
            recipe.extend(["--air62-ssd-run", str(args.air62_ssd_run)])
        if args.air62_ssd_session:
            recipe.append("--air62-ssd-session")
        if args.air62_ssd_desktop:
            recipe.append("--air62-ssd-desktop")
        if args.air62_ssd_general:
            recipe.append("--air62-ssd-general")
        if args.air62_ssd_auto:
            recipe.append("--air62-ssd-auto")
        elif args.air62_ssd_browse:
            recipe.append("--air62-ssd-browse")
        if args.air62_ssd_ext4_ranges:
            recipe.append("--air62-ssd-ext4-ranges")
        if args != parser.parse_args(recipe):
            parser.error("Air6,2 SSD probes use a standalone stage")
        try:
            stage(air62_ssd_probe_volume=args.air62_ssd_probe_volume,
                  air62_ssd_partition_read=args.air62_ssd_partition_read,
                  air62_ssd_efi_fat32=args.air62_ssd_efi_fat32,
                  air62_ssd_ext4_super=args.air62_ssd_ext4_super,
                  air62_ssd_ext4_walk=args.air62_ssd_ext4_walk,
                  air62_ssd_ext4_files=args.air62_ssd_ext4_files,
                  air62_ssd_ext4_ranges=args.air62_ssd_ext4_ranges, air62_ssd_browse=args.air62_ssd_browse,
                  air62_ssd_auto=args.air62_ssd_auto, air62_ssd_general=args.air62_ssd_general,
                  air62_ssd_desktop=args.air62_ssd_desktop, air62_ssd_run=args.air62_ssd_run,
                  air62_ssd_session=args.air62_ssd_session)
        except (OSError, ValueError, KeyError, RuntimeError, subprocess.CalledProcessError) as error:
            parser.exit(1, f"hardware-boot: {error}\n")
        return
    if args.air61_work_proof is not None or args.air61_ssd_probe_volume or args.air61_ssd_port_state or args.air61_ssd_reset or args.air61_ssd_partition_read or args.air61_ssd_discovery:
        if not args.air61_ssd_probe_volume:
            parser.error("Air6,1 SSD profile requires --air61-ssd-probe-volume")
        recipe = ["stage", "--air61-ssd-probe-volume", args.air61_ssd_probe_volume]
        if args.air61_work_proof is not None:
            recipe.extend(("--air61-work-proof", args.air61_work_proof))
        if args.air61_ssd_port_state:
            recipe.append("--air61-ssd-port-state")
        if args.air61_ssd_reset:
            recipe.append("--air61-ssd-reset")
        if args.air61_ssd_partition_read:
            recipe.append("--air61-ssd-partition-read")
        if args.air61_ssd_discovery:
            recipe.append("--air61-ssd-discovery")
        if args != parser.parse_args(recipe):
            parser.error("Air6,1 SSD probes use a standalone stage")
        try:
            stage(air61_ssd_probe_volume=args.air61_ssd_probe_volume,
                  air61_ssd_port_state=args.air61_ssd_port_state, air61_ssd_reset=args.air61_ssd_reset,
                  air61_ssd_partition_read=args.air61_ssd_partition_read,
                  air61_ssd_discovery=args.air61_ssd_discovery, air61_work_proof=args.air61_work_proof)
        except (OSError, ValueError, KeyError, RuntimeError, subprocess.CalledProcessError) as error:
            parser.exit(1, f"hardware-boot: {error}\n")
        return
    if args.wifi_early5_timing is not None and (args.action!="stage" or not args.wifi_early5):parser.error("RX timing comparison requires stage and explicit early-RX owner")
    if args.wifi_early5 and (args.action!="stage" or not args.wifi_cal5 or args.startup_journal is None or args.hold_on_failure or args.wifi_desktop_trial):parser.error("Early RX requires automatic journaled calibration stage")
    if args.wifi_first_auth5 and (args.action != "stage" or not args.wifi_survey5):parser.error("First AUTH trace requires survey HTTP profile")
    if args.wifi_survey5 and not (args.wifi_cal5_prime and (args.wifi_reconnect5_http or args.wifi_desktop_owner)):parser.error("Discovery continuation requires a primed connection profile")
    if args.wifi_cal5_prime and not (args.wifi_reconnect5_http or args.wifi_desktop_owner):parser.error("Calibration priming requires a primed connection profile")
    if args.wifi_reconnect5_http and not (args.wifi_reconnect5_journal and args.wifi_reconnect5 and args.startup_journal is not None):parser.error("HTTP reconnect requires journaled reconnect and an independent descriptor")
    if args.wifi_reconnect5_journal and (args.action!="stage" or not args.wifi_reconnect5 or args.startup_journal is None):parser.error("Journaled reconnect requires stage, reconnect and an independent descriptor")
    if args.wifi_reconnect5 and (args.action!="stage" or not args.wifi_stack5 or not args.wifi_cal5_cleanup or args.wifi_http5 or args.wifi_stream5_dhcp or args.hold_on_failure or args.wifi_desktop_trial):parser.error("Reconnect requires separate automatic cleanup stack stage without HTTP or DHCP-stream mode")
    if args.wifi_desktop_auto_http and not args.wifi_desktop_reconnect:
        parser.error("--wifi-desktop-auto-http requires --wifi-desktop-reconnect")
    if args.wifi_desktop_reconnect and not args.wifi_desktop_owner:
        parser.error("Desktop reconnect requires the primed desktop owner")
    if args.wifi_desktop_active_remove and (not args.wifi_desktop_owner or args.wifi_desktop_reconnect or args.wifi_desktop_reattach):
        parser.error("--wifi-desktop-active-remove requires the single-connection desktop profile")
    if args.wifi_desktop_replug and not args.wifi_desktop_reattach:
        parser.error("--wifi-desktop-replug requires --wifi-desktop-reattach")
    if args.wifi_desktop_reattach and (not args.wifi_desktop_owner or args.wifi_desktop_reconnect):
        parser.error("Desktop USB reattachment requires the primed single-connection desktop owner")
    if args.wifi_desktop_owner and (args.action!="stage" or not (args.wifi_stack5 and args.wifi_cal5_cleanup and
            args.wifi_cal5_prime and args.wifi_survey5 and args.wifi_first_auth5 and args.startup_journal) or
            args.wifi_http5 or args.wifi_reconnect5 or args.wifi_desktop_trial or args.hold_on_failure or
            not args.wifi_firmware_package or not args.laptop_probe_volume):
        parser.error("Desktop Wi-Fi owner requires the automatic cleanup stack workspace stage")
    if args.wifi_http5 and (args.action!="stage" or not args.wifi_stack5 or not args.wifi_cal5_cleanup):parser.error("Native HTTP requires cleanup production stack stage")
    if args.wifi_cal5_cleanup and (args.action!="stage" or not args.wifi_stack5):parser.error("Cleanup RX requires production stack stage")
    if args.wifi_stack5 and (args.action!="stage" or not args.wifi_stream5 or args.wifi_stream5_dhcp):parser.error("Production stack probe requires separate encrypted-stream stage")
    if args.wifi_stream5_dhcp and (args.action!="stage" or not args.wifi_stream5):parser.error("DHCP retry requires encrypted-stream stage")
    if args.wifi_stream5 and (args.action!="stage" or not args.wifi_eapol5 or not args.wifi_wpa5_pmk or args.hold_on_failure or args.wifi_desktop_trial or args.wifi_wpa5 or args.wifi_data5 or args.wifi_provider5 or args.wifi_reuse5 or args.wifi_nop5):parser.error("Encrypted stream requires stage,automatic EAPOL parent,private PMK and its separate owner")
    if args.wifi_nop5 and (args.action!="stage" or not args.wifi_tx5_owner or args.hold_on_failure or args.wifi_desktop_trial or args.wifi_join5 or args.wifi_eapol5 or args.wifi_wpa5 or args.wifi_data5 or args.wifi_provider5 or args.wifi_reuse5 or args.wifi_stream5 or args.wifi_wpa5_pmk is not None):parser.error("Controller NoOp fence requires stage,automatic tx5-owner parent and no management,key,data or private PMK input")
    if args.wifi_reuse5 and (args.action!="stage" or not args.wifi_provider5):parser.error("page reuse requires stage and provider5 parent")
    if args.wifi_provider5 and (args.action!="stage" or not args.wifi_data5):parser.error("provider handoff requires stage and data5 parent")
    if args.wifi_data5 and (args.action!="stage" or not args.wifi_wpa5):parser.error("encrypted data requires stage and WPA5 parent")
    if args.wifi_wpa5 and (args.action!="stage" or not args.wifi_eapol5 or not args.wifi_wpa5_pmk):parser.error("--wifi-wpa5 requires stage,EAPOL parent and private PMK")
    if args.wifi_wpa5_pmk and (args.action!="stage" or not (args.wifi_wpa5 or args.wifi_stream5)):parser.error("private PMK requires explicit WPA5 or encrypted-stream stage")
    if args.wifi_eapol5 and (args.action!="stage" or not args.wifi_join5 or args.hold_on_failure or args.wifi_desktop_trial):parser.error("5GHz M1 capture requires automatic complete live management parent")
    if args.wifi_join5 and (args.action!="stage" or not args.wifi_tx5_owner or args.hold_on_failure or args.wifi_desktop_trial):parser.error("5GHz live management requires automatic complete empty data OUT parent")
    if args.wifi_tx5_owner and (args.action!="stage" or not args.wifi_peer5 or args.hold_on_failure or args.wifi_desktop_trial):parser.error("5GHz empty data OUT ownership requires automatic complete private peer parent")
    if args.wifi_peer5 and (args.action!="stage" or not args.wifi_handoff5 or args.hold_on_failure or args.wifi_desktop_trial):parser.error("5GHz private peer binding requires automatic complete handoff parent")
    if args.wifi_handoff5 and (args.action!="stage" or not args.wifi_power5 or args.hold_on_failure or args.wifi_desktop_trial):parser.error("5GHz handoff requires automatic complete power parent")
    if args.wifi_power5 and (args.action!="stage" or not args.wifi_discovery5 or args.hold_on_failure or args.wifi_desktop_trial):parser.error("5GHz power requires automatic complete discovery parent")
    if args.wifi_discovery5 and (args.action!="stage" or not args.wifi_cal5 or args.hold_on_failure or args.wifi_desktop_trial):parser.error("5GHz discovery requires automatic calibration parent")
    if args.wifi_cal5 and (args.action!="stage" or not args.wifi_channel_vco5 or args.hold_on_failure):parser.error("5GHz calibration requires automatic selected VCO parent")
    if args.wifi_channel_vco5 and (args.action!="stage" or not args.wifi_vco5 or args.hold_on_failure):parser.error("Channel VCO requires automatic common VCO parent")
    if args.wifi_vco5 and (args.action!="stage" or not args.wifi_dac5 or args.hold_on_failure):parser.error("Common VCO requires automatic stage common DAC profile")
    if args.wifi_dac5 and (args.action!="stage" or not args.wifi_trim5_channel or args.hold_on_failure):parser.error("Common DAC requires automatic stage fresh trim profile")
    if args.wifi_trim5_channel and (args.action!="stage" or not args.wifi_held_channel or args.hold_on_failure):parser.error("Fresh trim lifetime requires automatic stage held-channel profile")
    if args.wifi_held_channel and (args.action!="stage" or not args.wifi_bbp5_cycle or args.hold_on_failure):parser.error("Held channel requires automatic stage BBP5 profile")
    if args.wifi_bbp5_cycle and (args.action!="stage" or not args.wifi_pa5_cycle or args.hold_on_failure):parser.error("BBP5 restoration requires automatic stage PA5 profile")
    if args.wifi_pa5_cycle and (args.action!="stage" or not args.wifi_frontend or args.hold_on_failure):parser.error("PA5 restoration requires automatic stage frontend profile")
    if args.wifi_frontend and (args.action!="stage" or not args.wifi_a20_cycle or args.wifi_a20_inventory or not args.wifi_5ghz_channel or not args.wifi_5ghz_band or not args.wifi_5ghz_prereq or args.hold_on_failure):parser.error("Frontend inventory requires automatic stage integrated A20 profile")
    if args.wifi_a20_cycle and (args.action!="stage" or args.wifi_a20_inventory or not args.wifi_5ghz_channel or not args.wifi_5ghz_band or not args.wifi_5ghz_prereq or args.hold_on_failure):parser.error("A20 restoration requires automatic stage5GHz channel/band/prerequisite profile without inventory-only mode")
    if args.wifi_a20_inventory and (args.action!="stage" or not args.wifi_5ghz_channel or not args.wifi_5ghz_band or not args.wifi_5ghz_prereq or args.hold_on_failure):parser.error("A20 inventory requires automatic stage5GHz channel/band/prerequisite profile")
    if args.wifi_5ghz_channel and (args.action!="stage" or not args.wifi_5ghz_band or not args.wifi_5ghz_prereq or args.hold_on_failure):parser.error("5GHz channel161 requires automatic stage --wifi-5ghz-band --wifi-5ghz-prereq")
    if args.wifi_5ghz_band and (args.action!="stage" or not args.wifi_5ghz_prereq or args.hold_on_failure):parser.error("5GHz band restore test requires automatic stage --wifi-5ghz-prereq")
    if args.wifi_5ghz_prereq and (args.action!="stage" or not args.wifi_rf_vga or args.hold_on_failure):parser.error("5GHz inventory requires automatic stage --wifi-rf-vga")
    if args.wifi_channel_diagnosis and (args.action!="stage" or not args.wifi_desktop_empty or args.hold_on_failure):parser.error("Channel diagnosis requires complete automatic empty-cache stage")
    if args.wifi_desktop_empty and (args.action!="stage" or not args.wifi_desktop_input or args.hold_on_failure):parser.error("Empty-result Wi-Fi desktop requires input-enabled attended stage")
    if args.wifi_desktop_input and (args.action!="stage" or not args.wifi_log_isolation or args.hold_on_failure):parser.error("Wi-Fi desktop input requires isolated attended stage")
    if args.wifi_log_isolation and (args.action!="stage" or not args.wifi_desktop_trial or args.hold_on_failure):parser.error("Isolated Wi-Fi logging requires automatic attended stage")
    if args.wifi_desktop_trial and (args.action!="stage" or not args.wifi_scan_batch or args.hold_on_failure):parser.error("Wi-Fi desktop trial requires automatic stage --wifi-scan-batch")
    if args.wifi_scan_batch and (args.action!="stage" or not args.wifi_scan_retry or args.hold_on_failure or args.mwait_wakeup_test or args.mwait_deep_test): parser.error("Scan batch requires automatic stage --wifi-scan-retry")
    if args.wifi_scan_retry and (args.action != "stage" or not args.wifi_scan or args.hold_on_failure): parser.error("Scan retry requires automatic stage --wifi-scan")
    if args.wifi_scan and (args.action != "stage" or not args.wifi_channel_receive or args.hold_on_failure): parser.error("Passive scan requires automatic stage --wifi-channel-receive")
    if args.wifi_channel_receive and (args.action != "stage" or not args.wifi_channel_tune or args.hold_on_failure): parser.error("Channel receive requires automatic stage --wifi-channel-tune")
    if args.wifi_channel_tune and (args.action != "stage" or not args.wifi_discovery or args.wifi_channel_preview or args.hold_on_failure): parser.error("Channel tune requires its own automatic stage --wifi-discovery")
    if args.wifi_channel_preview and (args.action != "stage" or not args.wifi_discovery or args.hold_on_failure): parser.error("Channel preview requires automatic stage --wifi-discovery")
    if args.wifi_discovery and (args.action != "stage" or not args.wifi_window_long or args.hold_on_failure): parser.error("Discovery requires automatic stage --wifi-window-long")
    if args.wifi_window_long and (args.action != "stage" or not args.wifi_window): parser.error("Long receive window requires stage --wifi-window")
    if args.wifi_window and (args.action != "stage" or not args.wifi_poweron or args.wifi_passive): parser.error("Receive window requires stage --wifi-poweron and excludes --wifi-passive")
    if args.wifi_passive and (args.action != "stage" or not args.wifi_poweron): parser.error("Passive receive requires stage --wifi-poweron")
    if args.wifi_poweron and (args.action != "stage" or not args.wifi_cal_probe): parser.error("Power-on calibration requires stage --wifi-cal-probe")
    if args.wifi_cal_probe and (args.action != "stage" or not args.wifi_mac_cycle): parser.error("Calibration register probe requires stage --wifi-mac-cycle")
    if args.wifi_mac_cycle and (args.action != "stage" or not args.wifi_rx_lifecycle): parser.error("MAC cycle requires stage --wifi-rx-lifecycle")
    if args.wifi_rx_lifecycle and (args.action != "stage" or not args.wifi_agc_state): parser.error("RX lifecycle requires stage --wifi-agc-state")
    if args.wifi_agc_state and (args.action != "stage" or not args.wifi_post_vco): parser.error("AGC state requires stage --wifi-post-vco")
    if args.wifi_post_vco and (args.action != "stage" or not args.wifi_channel_bbp): parser.error("post-tune VCO requires stage --wifi-channel-bbp")
    if args.wifi_channel_bbp and (args.action != "stage" or not args.wifi_gain): parser.error("channel BBP setup requires stage --wifi-gain")
    if args.wifi_gain and (args.action != "stage" or not args.wifi_post): parser.error("RX gain capture requires stage --wifi-post")
    if args.wifi_post and (args.action != "stage" or not args.wifi_synth1): parser.error("Post-tune tail requires stage --wifi-synth1")
    if args.wifi_synth1 and (args.action != "stage" or not args.wifi_band2g): parser.error("Fixed synthesizer requires stage --wifi-band2g")
    if args.wifi_band2g and (args.action != "stage" or not args.wifi_channel_probe): parser.error("2GHz band setup requires stage --wifi-channel-probe")
    if args.wifi_channel_probe and (args.action != "stage" or not args.wifi_bbp20): parser.error("Channel prerequisites require stage --wifi-bbp20")
    if args.wifi_bbp20 and (args.action != "stage" or not args.wifi_bw_observe): parser.error("BBP20 layout requires stage --wifi-bw-observe")
    if args.wifi_bw_observe and (args.action != "stage" or not args.wifi_usb_cycle): parser.error("Bandwidth observation requires stage --wifi-usb-cycle")
    if args.wifi_usb_cycle and (args.action != "stage" or not args.wifi_vco_ready): parser.error("USB cycle setup requires stage --wifi-vco-ready")
    if args.wifi_vco_ready and (args.action != "stage" or not args.wifi_channel_observe): parser.error("VCO timing variant requires stage --wifi-channel-observe")
    if args.wifi_channel_observe and (args.action != "stage" or not args.wifi_channel_state): parser.error("IBI9 observation requires stage --wifi-channel-state")
    if args.wifi_channel_state and (args.action != "stage" or not args.wifi_path): parser.error("Channel prerequisite inventory requires stage --wifi-path")
    if args.wifi_path and (args.action != "stage" or not args.wifi_rf_wait): parser.error("One-chain path setup requires stage --wifi-rf-wait")
    if args.wifi_rf_wait and (args.action != "stage" or not args.wifi_rf_cal): parser.error("Delayed VCO observation requires stage --wifi-rf-cal")
    if args.wifi_rf_cal and (args.action != "stage" or not args.wifi_rf_trim): parser.error("RF DAC/VCO requires stage --wifi-rf-trim")
    if args.wifi_rf_trim and (args.action != "stage" or not args.wifi_rf_g20): parser.error("RF trim observation requires stage --wifi-rf-g20")
    if args.wifi_rf_g20 and (args.action != "stage" or not args.wifi_rf_vga): parser.error("RF G20 observation requires stage --wifi-rf-vga")
    if args.wifi_rf_vga and (args.action != "stage" or not args.wifi_rf_bank6): parser.error("RF VGA observation requires stage --wifi-rf-bank6")
    if args.wifi_rf_bank6 and (args.action != "stage" or not args.wifi_rf_bank5): parser.error("RF bank6 observation requires stage --wifi-rf-bank5")
    if args.wifi_rf_bank5 and (args.action != "stage" or not args.wifi_rf_table): parser.error("RF bank5 observation requires stage --wifi-rf-table")
    if args.wifi_rf_table and (args.action != "stage" or not args.wifi_rf_probe): parser.error("RF table observation requires stage --wifi-rf-probe")
    if args.wifi_rf_state and (args.action != "stage" or not args.wifi_rf_write): parser.error("RF state requires stage --wifi-rf-write")
    if args.wifi_rf_write and (args.action != "stage" or not args.wifi_rf_csr): parser.error("RF direct write requires stage --wifi-rf-csr")
    if args.wifi_rf_csr and (args.action != "stage" or not args.wifi_rf_six): parser.error("RF CSR comparison requires stage --wifi-rf-six")
    if args.wifi_rf_six and (args.action != "stage" or not args.wifi_rf_central): parser.error("RF six observation requires stage --wifi-rf-central")
    if args.wifi_rf_central and (args.action != "stage" or not args.wifi_rf_probe): parser.error("Central RF initialization requires stage --wifi-rf-probe")
    if args.wifi_rf_probe and (args.action != "stage" or not args.wifi_ant_init): parser.error("RF read probe requires stage --wifi-ant-init")
    if args.wifi_ant_init and (args.action != "stage" or not args.wifi_ant_snapshot): parser.error("Antenna initialization requires stage --wifi-ant-snapshot")
    if args.wifi_ant_snapshot and (args.action != "stage" or not args.wifi_mac_board): parser.error("Antenna snapshot requires stage --wifi-mac-board")
    if args.wifi_mac_board and (args.action != "stage" or not args.wifi_mac_address_validate): parser.error("Board prerequisites require stage --wifi-mac-address-validate")
    if args.wifi_mac_address_validate and (args.action != "stage" or not args.wifi_mac_address): parser.error("Captured MAC readback requires stage --wifi-mac-address")
    if args.wifi_mac_address and (args.action != "stage" or not args.wifi_efuse_map): parser.error("Private MAC setup requires stage --wifi-efuse-map")
    if args.wifi_efuse_map and (args.action != "stage" or not args.wifi_mac_fixed): parser.error("Physical EFUSE map requires stage --wifi-mac-fixed")
    if args.wifi_mac_fixed and (args.action != "stage" or not args.wifi_mac_tail): parser.error("Fixed MAC controls require stage --wifi-mac-tail")
    if args.wifi_mac_tail and (args.action != "stage" or not args.wifi_wcid): parser.error("MAC tail capture requires stage --wifi-wcid")
    if args.wifi_wcid and (args.action != "stage" or not args.wifi_skey): parser.error("WCID reset requires stage --wifi-skey")
    if args.wifi_skey and (args.action != "stage" or not args.wifi_dcoc): parser.error("Shared-key reset requires stage --wifi-dcoc")
    if args.wifi_dcoc and (args.action != "stage" or not args.wifi_bbp_switch): parser.error("DCOC requires stage --wifi-bbp-switch")
    if args.wifi_bbp_switch and (args.action != "stage" or not args.wifi_bbp_after_mac): parser.error("BBP switch requires stage --wifi-bbp-after-mac")
    if args.wifi_bbp_after_mac and (args.action != "stage" or not args.wifi_mac_ampdu): parser.error("BBP after MAC requires stage --wifi-mac-ampdu")
    if args.wifi_mac_ampdu and (args.action != "stage" or not args.wifi_mac_fce_validate): parser.error("AMPDU requires stage --wifi-mac-fce-validate")
    if args.wifi_mac_fce_validate and (args.action != "stage" or not args.wifi_mac_fce_observe): parser.error("FCE validation requires stage --wifi-mac-fce-observe")
    if args.wifi_mac_fce_observe and (args.action != "stage" or not args.wifi_mac_buffer): parser.error("FCE observation requires stage --wifi-mac-buffer")
    if args.wifi_mac_buffer and (args.action != "stage" or not args.wifi_mac_vht): parser.error("MAC packet-buffer settings require stage --wifi-mac-vht")
    if args.wifi_mac_vht and (args.action != "stage" or not args.wifi_mac_beacon): parser.error("MAC VHT settings require stage --wifi-mac-beacon")
    if args.wifi_mac_beacon and (args.action != "stage" or not args.wifi_mac_txsw): parser.error("MAC beacon offsets require stage --wifi-mac-txsw")
    if args.wifi_mac_txsw and (args.action != "stage" or not args.wifi_mac_contention): parser.error("MAC TX software controls require stage --wifi-mac-contention")
    if args.wifi_mac_contention and (args.action != "stage" or not args.wifi_mac_protect): parser.error("MAC contention requires stage --wifi-mac-protect")
    if args.wifi_mac_protect and (args.action != "stage" or not args.wifi_mac_policy_validate): parser.error("MAC protection requires stage --wifi-mac-policy-validate")
    if args.wifi_mac_policy_validate and (args.action != "stage" or not args.wifi_mac_policy or args.wifi_mac_policy_observe): parser.error("Policy validation requires stage --wifi-mac-policy without observation mode")
    if args.wifi_mac_policy_observe and (args.action != "stage" or not args.wifi_mac_policy): parser.error("Policy observation requires stage --wifi-mac-policy")
    if args.wifi_mac_policy and (args.action != "stage" or not args.wifi_mac_route): parser.error("MAC policy requires stage --wifi-mac-route")
    if args.wifi_mac_route and (args.action != "stage" or not args.wifi_bbp_table or args.wifi_mac_snapshot or args.wifi_mac_raw): parser.error("MAC route requires stage --wifi-bbp-table without raw/snapshot modes")
    if args.wifi_mac_raw and (args.action != "stage" or not args.wifi_mac_snapshot): parser.error("Raw inventory requires stage --wifi-mac-snapshot")
    if args.wifi_mac_snapshot and (args.action != "stage" or not args.wifi_bbp_table): parser.error("MAC snapshot requires stage --wifi-bbp-table")
    if args.wifi_bbp_table and (args.action != "stage" or not args.wifi_txbe_start or args.wifi_clock or args.wifi_clock_direct or args.wifi_clock_pair or args.wifi_txbe_next or args.wifi_txbe_observe or args.wifi_txbe_first or args.wifi_txbe_second or args.wifi_txbe_access or args.wifi_txbe_direct):
        parser.error("--wifi-bbp-table requires stage --wifi-txbe-start and excludes other TXBE alternatives")
    if args.wifi_clock_pair and (args.action != "stage" or not args.wifi_txbe_start or args.wifi_clock or args.wifi_clock_direct or args.wifi_txbe_next or args.wifi_txbe_observe or args.wifi_txbe_first or args.wifi_txbe_second or args.wifi_txbe_access or args.wifi_txbe_direct):
        parser.error("--wifi-clock-pair requires stage --wifi-txbe-start and excludes other TXBE alternatives")
    if args.wifi_clock_direct and (args.action != "stage" or not args.wifi_txbe_start or args.wifi_clock or args.wifi_txbe_next or args.wifi_txbe_observe or args.wifi_txbe_first or args.wifi_txbe_second or args.wifi_txbe_access or args.wifi_txbe_direct):
        parser.error("--wifi-clock-direct requires stage --wifi-txbe-start and excludes other TXBE alternatives")
    if args.wifi_clock and (args.action != "stage" or not args.wifi_txbe_start or args.wifi_txbe_next or args.wifi_txbe_observe or args.wifi_txbe_first or args.wifi_txbe_second or args.wifi_txbe_access or args.wifi_txbe_direct):
        parser.error("--wifi-clock requires stage --wifi-txbe-start and excludes next/observe/first/second/access/direct")
    if args.wifi_txbe_direct and (args.action != "stage" or not args.wifi_txbe_start or args.wifi_txbe_next or args.wifi_txbe_observe or args.wifi_txbe_first or args.wifi_txbe_second or args.wifi_txbe_access):
        parser.error("--wifi-txbe-direct requires stage --wifi-txbe-start and excludes next/observe/first/second/access")
    if args.wifi_txbe_access and (args.action != "stage" or not args.wifi_txbe_start or args.wifi_txbe_next or args.wifi_txbe_observe or args.wifi_txbe_first or args.wifi_txbe_second):
        parser.error("--wifi-txbe-access requires stage --wifi-txbe-start and excludes next/observe/first/second")
    if args.wifi_txbe_second and (args.action != "stage" or not args.wifi_txbe_start or args.wifi_txbe_next or args.wifi_txbe_observe or args.wifi_txbe_first):
        parser.error("--wifi-txbe-second requires stage --wifi-txbe-start and excludes next/observe/first")
    if args.wifi_txbe_first and (args.action != "stage" or not args.wifi_txbe_start or args.wifi_txbe_next or args.wifi_txbe_observe):
        parser.error("--wifi-txbe-first requires stage --wifi-txbe-start and excludes next/observe")
    if args.wifi_txbe_observe and (args.action != "stage" or not args.wifi_txbe_start or args.wifi_txbe_next):
        parser.error("--wifi-txbe-observe requires stage --wifi-txbe-start and excludes --wifi-txbe-next")
    if args.wifi_txbe_next and (args.action != "stage" or not args.wifi_txbe_start):
        parser.error("--wifi-txbe-next requires stage --wifi-txbe-start")
    if args.wifi_txbe_start and (args.action != "stage" or not args.wifi_rxc_tail):
        parser.error("--wifi-txbe-start requires stage --wifi-rxc-tail")
    if args.wifi_rxc_tail and (args.action != "stage" or not args.wifi_rxc_start):
        parser.error("--wifi-rxc-tail requires stage --wifi-rxc-start")
    if args.wifi_rxc_start and (args.action != "stage" or not args.wifi_agc_tail):
        parser.error("--wifi-rxc-start requires stage --wifi-agc-tail")
    if args.wifi_agc_tail and (args.action != "stage" or not args.wifi_agc_next):
        parser.error("--wifi-agc-tail requires stage --wifi-agc-next")
    if args.wifi_agc_next and (args.action != "stage" or not args.wifi_agc_more):
        parser.error("--wifi-agc-next requires stage --wifi-agc-more")
    if args.wifi_agc_more and (args.action != "stage" or not args.wifi_compact):
        parser.error("--wifi-agc-more requires stage --wifi-compact")
    if args.wifi_compact and (args.action != "stage" or not args.wifi_bbp_batch):
        parser.error("--wifi-compact requires stage --wifi-bbp-batch")
    if args.wifi_bbp_batch and (args.action != "stage" or not args.wifi_bbp_agc):
        parser.error("--wifi-bbp-batch requires stage --wifi-bbp-agc")
    if args.wifi_bbp_agc and (args.action != "stage" or not args.wifi_bbp_front):
        parser.error("--wifi-bbp-agc requires stage --wifi-bbp-front")
    if args.wifi_bbp_front and (args.action != "stage" or not args.wifi_bbp_core):
        parser.error("--wifi-bbp-front requires stage --wifi-bbp-core")
    if args.wifi_bbp_core and (args.action != "stage" or not args.wifi_bbp_ready):
        parser.error("--wifi-bbp-core requires stage --wifi-bbp-ready")
    if args.wifi_bbp_ready and (args.action != "stage" or not args.wifi_mac_format):
        parser.error("--wifi-bbp-ready requires stage --wifi-mac-format")
    if args.wifi_mac_format and (args.action != "stage" or not args.wifi_mac_basics):
        parser.error("--wifi-mac-format requires stage --wifi-mac-basics")
    if args.wifi_mac_basics and (args.action != "stage" or not args.wifi_timing_probe):
        parser.error("--wifi-mac-basics requires stage --wifi-timing-probe")
    if args.wifi_timing_probe and (args.action != "stage" or not args.wifi_pair_probe):
        parser.error("--wifi-timing-probe requires stage --wifi-pair-probe")
    if args.wifi_pair_probe and (args.action != "stage" or not args.wifi_write_probe):
        parser.error("--wifi-pair-probe requires stage --wifi-write-probe")
    if args.wifi_write_probe and (args.action != "stage" or not args.wifi_radio_reset):
        parser.error("--wifi-write-probe requires stage --wifi-radio-reset")
    if args.wifi_radio_reset and (args.action != "stage" or not args.wifi_mcu_probe):
        parser.error("--wifi-radio-reset requires stage --wifi-mcu-probe")
    if args.wifi_mcu_probe and (args.action != "stage" or not args.wifi_mac_startup or not args.wifi_firmware_package):
        parser.error("--wifi-mcu-probe requires stage --wifi-firmware-package --wifi-mac-startup")
    if args.wifi_mac_startup and (args.action != "stage" or not args.wifi_firmware_package):
        parser.error("--wifi-mac-startup requires stage --wifi-firmware-package")
    if args.desktop_navigation_trial and (args.action != "stage" or not args.desktop_volume or not args.desktop_services or not args.desktop_battery):
        parser.error("--desktop-navigation-trial requires stage and combined battery/services desktop volume")
    if args.desktop_lifecycle_trial and (args.action != "stage" or not args.desktop_volume or not args.desktop_services or not args.desktop_battery):
        parser.error("--desktop-lifecycle-trial requires stage and combined battery/services desktop volume")
    if args.desktop_capacity_test and (args.action != "stage" or not args.desktop_volume or not args.desktop_services or not args.desktop_battery):
        parser.error("--desktop-capacity-test requires stage and combined battery/services desktop volume")
    if args.posix_capture and (args.action != "stage" or not args.laptop_probe_volume):
        parser.error("--posix-capture requires stage --laptop-probe-volume")
    if (args.storage_command_trace or args.storage_metadata_trace) and (args.action != "stage" or not args.storage_only_capture):
        parser.error("Storage traces require stage --storage-only-capture")
    if args.storage_only_capture and (args.action != "stage" or not args.laptop_probe_volume):
        parser.error("--storage-only-capture requires stage --laptop-probe-volume")
    if args.storage_wait_capture and (args.action != "stage" or not args.laptop_probe_volume):
        parser.error("--storage-wait-capture requires stage --laptop-probe-volume")
    if args.battery_air61 and (args.action != "stage" or not (args.laptop_probe_volume or (args.desktop_battery and args.desktop_volume))):
        parser.error("--battery-air61 requires stage with a laptop probe or explicit battery desktop volume")
    if args.battery_preflight and (args.action != "stage" or not args.laptop_probe_volume):
        parser.error("--battery-preflight requires stage --laptop-probe-volume")
    if args.air71_keylight_range and (args.air71_keylight or not args.desktop_services):
        parser.error("--air71-keylight-range requires --desktop-services and excludes --air71-keylight")
    if args.air71_keylight and not args.desktop_services:
        parser.error("--air71-keylight requires --desktop-services")
    if args.desktop_services and (args.action != "stage" or not args.desktop_battery):
        parser.error("--desktop-services requires stage --desktop-battery --desktop-volume")
    if args.desktop_battery and (args.action != "stage" or not args.desktop_volume):
        parser.error("--desktop-battery requires stage --desktop-volume")
    if args.hold_on_failure and (args.action != "stage" or not args.laptop_probe_volume):
        parser.error("--hold-on-failure requires stage --laptop-probe-volume")
    if args.ap_platform_audit and (args.action!="stage" or not args.ap_package_audit):
        parser.error("Platform audit requires package audit staging")
    if args.ap_package_audit and (args.action!="stage" or not args.ap_coordinated_c3):
        parser.error("Package audit requires explicit coordinated C3 staging")
    if args.air71_cpu_wake and (args.action != "stage" or not args.cpu_load_capture):
        parser.error("--air71-cpu-wake requires stage --cpu-load-capture")
    if args.ap_coordinated_c3 and (args.action!="stage" or not args.laptop_probe_volume or not args.cpu_load_capture):
        parser.error("--ap-coordinated-c3 requires stage --laptop-probe-volume --cpu-load-capture")
    if args.air72_peer_idle and (args.action!="stage" or not args.laptop_probe_volume or
            args != parser.parse_args(["stage","--laptop-probe-volume",args.laptop_probe_volume,"--air72-peer-idle"])):
        parser.error("--air72-peer-idle requires stage --laptop-probe-volume alone")
    if (args.ap_timer_test or args.ap_ownership_test) and (args.action!="stage" or not args.laptop_probe_volume):
        parser.error("--ap-ownership-test requires stage --laptop-probe-volume")
    if (args.mwait_wakeup_test or args.mwait_deep_test) and (args.action!="stage" or not args.cpu_load_capture):
        parser.error("--mwait-wakeup-test requires stage --cpu-load-capture")
    if (args.idle_capture or args.aml_capture or args.desktop_idle_capture or args.battery_capture or args.battery_transitions or args.battery_service or args.battery_usb_read or args.battery_usb_write or args.battery_filesystem or args.battery_desktop or args.battery_text or args.battery_load or args.battery_app_files or args.battery_controls or args.battery_query or args.battery_smbus or args.battery_smbus_files or args.battery_home or args.battery_home_session or args.battery_home_desktop or args.battery_home_transitions or args.battery_home_work or args.keyboard_capture or args.cpu_load_capture or args.wifi_capture or args.wifi_calibration or args.wifi_firmware_package) and (args.action != "stage" or not args.laptop_probe_volume):
        parser.error("capture requires stage --laptop-probe-volume")
    if args.power_telemetry and (args.action != "stage" or not args.desktop_idle_capture):
        parser.error("--power-telemetry requires stage --desktop-idle-capture")
    if args.laptop_probe_volume and args.action != "stage":
        parser.error("--laptop-probe-volume applies only to stage")
    if args.intel_stolen_capture and (args.action!="stage" or not args.laptop_probe_volume):
        parser.error("--intel-stolen-capture requires stage --laptop-probe-volume")
    if args.intel_bcs_context and (args.action!="stage" or not args.laptop_probe_volume):
        parser.error("--intel-bcs-context requires stage --laptop-probe-volume")
    if args.intel_gt_arena and (args.action!="stage" or not args.laptop_probe_volume):
        parser.error("--intel-gt-arena requires stage --laptop-probe-volume")
    if (args.intel_edp_baseline or args.intel_edp_cycle or args.intel_edp_flr_preflight or args.intel_edp_dark_well or args.intel_edp_pci_hold or args.intel_edp_dark_pwm or args.intel_edp_dark_pps or args.intel_edp_span_handoff) and (args.action != "stage" or not args.laptop_probe_volume):
        parser.error("eDP profiles require stage and --laptop-probe-volume")
    if args.intel_gt_flush and (args.action!="stage" or not args.laptop_probe_volume):
        parser.error("--intel-gt-flush requires stage --laptop-probe-volume")
    if args.intel_gt_aux and (args.action!="stage" or not args.laptop_probe_volume):
        parser.error("--intel-gt-aux requires stage --laptop-probe-volume")
    if args.intel_gt_primary and (args.action!="stage" or not args.laptop_probe_volume):
        parser.error("--intel-gt-primary requires stage --laptop-probe-volume")
    if args.intel_gt_range and (args.action!="stage" or not args.laptop_probe_volume):
        parser.error("--intel-gt-range requires stage --laptop-probe-volume")
    if args.intel_gt_memory and (args.action!="stage" or not args.laptop_probe_volume):
        parser.error("--intel-gt-memory requires stage --laptop-probe-volume")
    if args.intel_command_ownership and (args.action!="stage" or not args.laptop_probe_volume):
        parser.error("--intel-command-ownership requires stage --laptop-probe-volume")
    if args.intel_command_memory and (args.action!="stage" or not args.laptop_probe_volume):
        parser.error("--intel-command-memory requires stage --laptop-probe-volume")
    if args.intel_ggtt_invalidate and (args.action!="stage" or not args.laptop_probe_volume):
        parser.error("--intel-ggtt-invalidate requires stage --laptop-probe-volume")
    if args.intel_vtd_drain and (args.action!="stage" or not args.laptop_probe_volume):
        parser.error("--intel-vtd-drain requires stage --laptop-probe-volume")
    if args.intel_source_audit and (args.action!="stage" or not args.laptop_probe_volume):
        parser.error("--intel-source-audit requires stage --laptop-probe-volume")
    if args.intel_source_engines and (args.action!="stage" or not args.laptop_probe_volume):
        parser.error("--intel-source-engines requires stage --laptop-probe-volume")
    if args.intel_source_requester and (args.action!="stage" or not args.laptop_probe_volume):
        parser.error("--intel-source-requester requires stage --laptop-probe-volume")
    if args.intel_startup_transfer and (args.action!="stage" or not args.laptop_probe_volume):
        parser.error("--intel-startup-transfer requires stage --laptop-probe-volume")
    if args.intel_startup_buffers and (args.action!="stage" or not args.laptop_probe_volume):
        parser.error("--intel-startup-buffers requires stage --laptop-probe-volume")
    if args.intel_startup_source and (args.action!="stage" or not args.laptop_probe_volume):
        parser.error("--intel-startup-source requires stage --laptop-probe-volume")
    if args.intel_nonzero_source and (args.action!="stage" or not args.laptop_probe_volume):
        parser.error("--intel-nonzero-source requires stage --laptop-probe-volume")
    if args.intel_nonzero_reset and (args.action!="stage" or not args.laptop_probe_volume):
        parser.error("--intel-nonzero-reset requires stage --laptop-probe-volume")
    if args.intel_entry_requester and (args.action!="stage" or not args.laptop_probe_volume):
        parser.error("--intel-entry-requester requires stage --laptop-probe-volume")
    if args.intel_ring_reset and (args.action!="stage" or not args.laptop_probe_volume):
        parser.error("--intel-ring-reset requires stage --laptop-probe-volume")
    if args.keep_previous and args.action != "install":
        parser.error("--keep-previous applies only to install")
    if args.release and args.action != "install":
        parser.error("--release applies only to install")
    if (args.desktop_retina or args.desktop_retina_screenshot) and args.action != "stage":
        parser.error("Retina trial options apply only to stage")
    if args.desktop_sound_trial and args.action != "stage":
        parser.error("--desktop-sound-trial applies only to stage")
    if args.desktop_device_checks and args.action != "stage":
        parser.error("--desktop-device-checks applies only to stage")
    if args.desktop_network and args.action != "stage":
        parser.error("--desktop-network applies only to stage")
    if args.pro121_wifi_rings and args.action != "stage":
        parser.error("--pro121-wifi-rings applies only to stage")
    if args.pro121_wifi_control and args.action != "stage":
        parser.error("--pro121-wifi-control applies only to stage")
    if args.pro121_wifi_isolation and args.action != "stage":
        parser.error("--pro121-wifi-isolation applies only to stage")
    if args.pro121_wifi_requesters and args.action != "stage":
        parser.error("--pro121-wifi-requesters applies only to stage")
    if args.pro121_home and args.action != "stage":
        parser.error("--pro121-home applies only to stage")
    if args.pro121_events and args.action != "stage":
        parser.error("--pro121-events applies only to stage")
    if args.pro121_keys and args.action != "stage":
        parser.error("--pro121-keys applies only to stage")
    if args.pro121_illumination and args.action != "stage":
        parser.error("--pro121-illumination applies only to stage")
    if args.pro121_auto and args.action != "stage":
        parser.error("--pro121-auto applies only to stage")
    if args.pro121_wake and args.action != "stage":
        parser.error("--pro121-wake applies only to stage")
    if args.pro121_private and args.action != "stage":
        parser.error("--pro121-private applies only to stage")
    if args.pro121_fences and args.action != "stage":
        parser.error("--pro121-fences applies only to stage")
    if args.pro121_ggtt and args.action != "stage":
        parser.error("--pro121-ggtt applies only to stage")
    if args.pro121_display and args.action != "stage":
        parser.error("--pro121-display applies only to stage")
    if args.pro121_wifi_engines and args.action != "stage":
        parser.error("--pro121-wifi-engines applies only to stage")
    if args.pro121_wifi_copy and args.action != "stage":
        parser.error("--pro121-wifi-copy applies only to stage")
    if args.pro121_wifi_start and args.action != "stage":
        parser.error("--pro121-wifi-start applies only to stage")
    if args.pro121_wifi_halted and args.action != "stage":
        parser.error("--pro121-wifi-halted applies only to stage")
    if args.pro121_wifi_layout and args.action != "stage":
        parser.error("--pro121-wifi-layout applies only to stage")
    if args.pro121_wifi_inventory and args.action != "stage":
        parser.error("--pro121-wifi-inventory applies only to stage")
    if args.pro121_audio and args.action != "stage":
        parser.error("--pro121-audio applies only to stage")
    if args.pro121_brightness and args.action != "stage":
        parser.error("--pro121-brightness applies only to stage")
    if args.pro121_power and args.action != "stage":
        parser.error("--pro121-power applies only to stage")
    if args.desktop_sensors and args.action != "stage":
        parser.error("--desktop-sensors applies only to stage")
    if args.desktop_audio and args.action != "stage":
        parser.error("--desktop-audio applies only to stage")
    if args.desktop_brightness and args.action != "stage":
        parser.error("--desktop-brightness applies only to stage")
    if args.air61_idle_trial and (args.action != "stage" or not args.desktop_volume):
        parser.error("Air6,1 idle trials require stage --desktop-volume")
    if args.desktop_volume and args.action != "stage":
        parser.error("--desktop-volume applies only to stage")
    if (args.rtl8822bu_firmware is not None or args.rtl8822bu_identity or args.rtl8822bu_board or args.rtl8822bu_phy is not None or args.rtl8822bu_passive or args.rtl8822bu_wpa2 is not None or args.rtl8822bu_desktop or args.rtl8822bu_auto or args.rtl8822bu_replug or args.rtl8822bu_replug_check or args.rtl8188cu_identity or args.rtl8188cu_firmware is not None or args.rtl8188cu_passive is not None or args.rtl8188cu_wpa2 is not None or args.rtl8188cu_ip or args.rtl8188cu_desktop) and args.action != "stage":
        parser.error("Realtek USB capture profiles apply only to stage")
    if args.diagnostic and args.action != "stage":
        parser.error("--diagnostic applies only to stage")
    if args.ehci_split_trial and args.action != "stage":
        parser.error("--ehci-split-trial applies only to stage")
    if (args.ehci_sdxc_probe is not None or args.ehci_sdxc_read is not None or args.ehci_sdxc_mount is not None or
            args.ehci_sdxc_write is not None or args.ehci_sdxc_desktop is not None or args.ehci_sdxc_auto is not None or
            args.ehci_sdxc_run is not None) and args.action != "stage":
        parser.error("the EHCI SDXC options apply only to stage")
    display_mode = next((mode for mode in ("own", "flip", "wake", "ring", "present", "motion", "desktop", "regular")
                         if getattr(args, f"ehci_display_{mode}") is not None), None)
    display_volume = getattr(args, f"ehci_display_{display_mode or 'probe'}")
    if (display_volume is not None or args.ehci_display_run is not None) and args.action != "stage":
        parser.error("The EHCI display probe is a stage option")
    if (args.ehci_lid_probe is not None or args.ehci_s3_preflight is not None or args.ehci_s3_lid_sleep is not None or
            args.ehci_s3_desktop is not None or args.ehci_s3_regular is not None or args.ehci_s3_wired is not None or
            args.ehci_s3_wifi is not None or args.pro81_wifi_desktop or args.ehci_lid_run is not None) and args.action != "stage":
        parser.error("the EHCI lid options apply only to stage")
    if (args.ehci_ethernet_probe is not None or args.ehci_ethernet_dhcp is not None) and args.action != "stage":
        parser.error("the EHCI Ethernet options apply only to stage")
    bcm4331_radio = args.ehci_bcm4331_channel10 or args.ehci_bcm4331_station or args.ehci_bcm4331_dhcp or args.ehci_bcm4331_reconnect
    bcm4331_private = args.ehci_bcm4331_dhcp or args.ehci_bcm4331_reconnect
    if (args.ehci_bcm4331_probe or args.ehci_bcm4331_firmware or bcm4331_radio) and args.action != "stage":
        parser.error("the BCM4331 trial options apply only to stage")
    if bool(bcm4331_radio or args.ehci_desktop_wifi or args.ehci_s3_wifi or args.pro81_wifi_desktop) != bool(args.bcm4331_radio_profile):
        parser.error("The selected BCM4331 radio mode and --bcm4331-radio-profile require each other")
    if bool(bcm4331_private or args.ehci_desktop_wifi or args.ehci_s3_wifi or args.pro81_wifi_desktop) != bool(args.bcm4331_station_key):
        parser.error("BCM4331 DHCP, reconnect and desktop modes require --bcm4331-station-key")
    if args.ehci_trackpad_log_volume is not None and args.action != "stage":
        parser.error("--ehci-trackpad-log-volume applies only to stage")
    if args.ehci_trackpad_trial and args.action != "stage":
        parser.error("--ehci-trackpad-trial applies only to stage")
    if args.ehci_desktop_trial is not None and args.action != "stage":
        parser.error("--ehci-desktop-trial applies only to stage")
    if (args.ehci_desktop_wifi_loss or args.ehci_desktop_wifi_gap or args.ehci_desktop_wifi_range or args.ehci_desktop_wifi_startup) and not args.ehci_desktop_wifi:
        parser.error("the Wi-Fi diagnostic trial flags require --ehci-desktop-wifi")
    if args.ehci_desktop_wifi and (args.action != "stage" or args.ehci_desktop_trial is None):
        parser.error("--ehci-desktop-wifi requires staging --ehci-desktop-trial UUID")
    if args.ehci_desktop_cursor and (args.action != "stage" or args.ehci_desktop_trial is None):
        parser.error("--ehci-desktop-cursor requires staging --ehci-desktop-trial UUID")
    if args.ehci_desktop_file and (args.action != "stage" or args.ehci_desktop_trial is None):
        parser.error("--ehci-desktop-file requires staging --ehci-desktop-trial UUID")
    if args.ehci_desktop_brightness and (args.action != "stage" or args.ehci_desktop_trial is None):
        parser.error("--ehci-desktop-brightness requires staging --ehci-desktop-trial UUID")
    if args.ehci_desktop_audio and (args.action != "stage" or args.ehci_desktop_trial is None):
        parser.error("--ehci-desktop-audio requires staging --ehci-desktop-trial UUID")
    if args.ehci_desktop_telemetry and (args.action != "stage" or args.ehci_desktop_trial is None):
        parser.error("--ehci-desktop-telemetry requires staging --ehci-desktop-trial UUID")
    if args.ehci_desktop_wired and not args.ehci_desktop_ethernet:
        parser.error("--ehci-desktop-wired requires --ehci-desktop-ethernet")
    if args.ehci_desktop_ethernet and (args.action != "stage" or args.ehci_desktop_trial is None):
        parser.error("--ehci-desktop-ethernet requires staging --ehci-desktop-trial UUID")
    if args.ehci_desktop_battery and (args.action != "stage" or args.ehci_desktop_trial is None):
        parser.error("--ehci-desktop-battery requires staging --ehci-desktop-trial UUID")
    if args.ehci_desktop_run is not None and args.action != "stage":
        parser.error("--ehci-desktop-run applies only to stage")
    if args.ehci_keyboard_monitor and args.action != "stage":
        parser.error("--ehci-keyboard-monitor applies only to stage")
    if args.ehci_keyboard_trial and args.action != "stage":
        parser.error("--ehci-keyboard-trial applies only to stage")
    try:
        if args.action == "stage":
            stage(args.diagnostic, pro121_home=args.pro121_home, pro121_events=args.pro121_events, pro121_keys=args.pro121_keys, pro121_illumination=args.pro121_illumination, pro121_private=args.pro121_private, pro121_wake=args.pro121_wake, pro121_auto=args.pro121_auto, pro121_fences=args.pro121_fences, pro121_ggtt=args.pro121_ggtt, pro121_display=args.pro121_display, pro121_wifi_engines=args.pro121_wifi_engines, pro121_wifi_requesters=args.pro121_wifi_requesters, pro121_wifi_isolation=args.pro121_wifi_isolation, pro121_wifi_control=args.pro121_wifi_control, pro121_wifi_rings=args.pro121_wifi_rings, pro121_wifi_copy=args.pro121_wifi_copy, pro121_wifi_start=args.pro121_wifi_start, pro121_wifi_halted=args.pro121_wifi_halted, pro121_wifi_layout=args.pro121_wifi_layout, pro121_wifi_inventory=args.pro121_wifi_inventory, pro121_audio=args.pro121_audio, pro121_brightness=args.pro121_brightness, pro121_power=args.pro121_power,
                  air71_cpu_wake=args.air71_cpu_wake,
                  ehci_display_volume=display_volume, ehci_display_mode=display_mode, ehci_display_run=args.ehci_display_run,
                  air71_keylight=args.air71_keylight, air71_keylight_range=args.air71_keylight_range,
                  desktop_retina=args.desktop_retina, desktop_retina_screenshot=args.desktop_retina_screenshot, desktop_sound_trial=args.desktop_sound_trial, wifi_desktop_active_remove=args.wifi_desktop_active_remove, wifi_desktop_replug=args.wifi_desktop_replug, wifi_desktop_reattach=args.wifi_desktop_reattach, wifi_desktop_reconnect=args.wifi_desktop_reconnect, wifi_desktop_auto_http=args.wifi_desktop_auto_http, wifi_desktop_owner=args.wifi_desktop_owner, wifi_first_auth5=args.wifi_first_auth5, wifi_survey5=args.wifi_survey5, storage_only_capture=args.storage_only_capture, storage_command_trace=args.storage_command_trace, storage_metadata_trace=args.storage_metadata_trace, desktop_volume=args.desktop_volume, air61_idle_trial=args.air61_idle_trial, laptop_probe_volume=args.laptop_probe_volume, idle_capture=args.idle_capture, aml_capture=args.aml_capture, desktop_idle_capture=args.desktop_idle_capture, power_telemetry=args.power_telemetry, battery_capture=args.battery_capture, battery_transitions=args.battery_transitions, battery_service=args.battery_service, hold_on_failure=args.hold_on_failure, battery_usb_read=args.battery_usb_read, battery_usb_write=args.battery_usb_write, battery_filesystem=args.battery_filesystem, battery_desktop=args.battery_desktop, battery_text=args.battery_text, battery_load=args.battery_load, battery_app_files=args.battery_app_files, battery_controls=args.battery_controls, battery_query=args.battery_query, battery_smbus=args.battery_smbus, battery_smbus_files=args.battery_smbus_files, battery_home=args.battery_home, battery_home_session=args.battery_home_session, battery_home_desktop=args.battery_home_desktop, battery_home_transitions=args.battery_home_transitions, battery_home_work=args.battery_home_work, keyboard_capture=args.keyboard_capture, cpu_load_capture=args.cpu_load_capture, desktop_scale=args.desktop_scale, desktop_brightness=args.desktop_brightness, desktop_audio=args.desktop_audio, desktop_sensors=args.desktop_sensors, desktop_network=args.desktop_network, desktop_basic=args.desktop_basic, desktop_battery=args.desktop_battery, desktop_services=args.desktop_services, desktop_device_checks=args.desktop_device_checks, battery_preflight=args.battery_preflight, battery_air61=args.battery_air61, storage_wait_capture=args.storage_wait_capture, wifi_capture=args.wifi_capture, rtl8822bu_identity=args.rtl8822bu_identity, rtl8822bu_firmware=args.rtl8822bu_firmware, rtl8822bu_board=args.rtl8822bu_board, rtl8822bu_phy=args.rtl8822bu_phy, rtl8822bu_passive=args.rtl8822bu_passive, rtl8822bu_wpa2=args.rtl8822bu_wpa2, rtl8822bu_desktop=args.rtl8822bu_desktop, rtl8822bu_auto=args.rtl8822bu_auto, rtl8822bu_replug=args.rtl8822bu_replug, rtl8822bu_replug_check=args.rtl8822bu_replug_check, rtl8188cu_identity=args.rtl8188cu_identity, rtl8188cu_firmware=args.rtl8188cu_firmware, rtl8188cu_passive=args.rtl8188cu_passive, rtl8188cu_wpa2=args.rtl8188cu_wpa2, rtl8188cu_ip=args.rtl8188cu_ip, rtl8188cu_desktop=args.rtl8188cu_desktop, wifi_calibration=args.wifi_calibration, air_edimax_package=args.air_edimax_package, air_bcm4360=args.air_bcm4360, air_edimax_auto=args.air_edimax_auto, air_edimax_replug=args.air_edimax_replug, air_edimax_surprise=args.air_edimax_surprise, wifi_firmware_package=args.wifi_firmware_package, wifi_mac_startup=args.wifi_mac_startup, wifi_mcu_probe=args.wifi_mcu_probe, wifi_radio_reset=args.wifi_radio_reset, wifi_write_probe=args.wifi_write_probe, wifi_pair_probe=args.wifi_pair_probe, wifi_timing_probe=args.wifi_timing_probe, wifi_mac_basics=args.wifi_mac_basics, wifi_mac_format=args.wifi_mac_format, wifi_bbp_ready=args.wifi_bbp_ready, wifi_bbp_core=args.wifi_bbp_core, wifi_bbp_front=args.wifi_bbp_front, wifi_bbp_agc=args.wifi_bbp_agc, wifi_bbp_batch=args.wifi_bbp_batch, wifi_compact=args.wifi_compact, wifi_agc_more=args.wifi_agc_more, wifi_agc_next=args.wifi_agc_next, wifi_agc_tail=args.wifi_agc_tail, wifi_rxc_start=args.wifi_rxc_start, wifi_rxc_tail=args.wifi_rxc_tail, wifi_txbe_start=args.wifi_txbe_start, wifi_txbe_next=args.wifi_txbe_next, wifi_txbe_observe=args.wifi_txbe_observe, wifi_txbe_first=args.wifi_txbe_first, wifi_txbe_second=args.wifi_txbe_second, wifi_txbe_access=args.wifi_txbe_access, wifi_txbe_direct=args.wifi_txbe_direct, wifi_clock=args.wifi_clock, wifi_clock_direct=args.wifi_clock_direct, wifi_clock_pair=args.wifi_clock_pair, wifi_bbp_table=args.wifi_bbp_table, wifi_mac_snapshot=args.wifi_mac_snapshot, wifi_mac_raw=args.wifi_mac_raw, wifi_mac_route=args.wifi_mac_route, wifi_mac_policy=args.wifi_mac_policy, wifi_mac_policy_observe=args.wifi_mac_policy_observe, wifi_mac_policy_validate=args.wifi_mac_policy_validate, wifi_mac_protect=args.wifi_mac_protect, wifi_mac_contention=args.wifi_mac_contention, wifi_mac_txsw=args.wifi_mac_txsw, wifi_mac_beacon=args.wifi_mac_beacon, wifi_mac_vht=args.wifi_mac_vht, wifi_mac_buffer=args.wifi_mac_buffer, wifi_mac_fce_observe=args.wifi_mac_fce_observe, wifi_mac_fce_validate=args.wifi_mac_fce_validate, wifi_mac_ampdu=args.wifi_mac_ampdu, wifi_bbp_after_mac=args.wifi_bbp_after_mac, wifi_bbp_switch=args.wifi_bbp_switch, wifi_dcoc=args.wifi_dcoc, wifi_skey=args.wifi_skey, wifi_wcid=args.wifi_wcid, wifi_mac_tail=args.wifi_mac_tail, wifi_mac_fixed=args.wifi_mac_fixed, wifi_efuse_map=args.wifi_efuse_map, wifi_mac_address=args.wifi_mac_address, wifi_mac_address_validate=args.wifi_mac_address_validate, wifi_mac_board=args.wifi_mac_board, wifi_ant_snapshot=args.wifi_ant_snapshot, wifi_ant_init=args.wifi_ant_init, wifi_rf_probe=args.wifi_rf_probe, wifi_rf_central=args.wifi_rf_central, wifi_rf_six=args.wifi_rf_six, wifi_rf_csr=args.wifi_rf_csr, wifi_rf_write=args.wifi_rf_write, wifi_rf_state=args.wifi_rf_state, wifi_rf_table=args.wifi_rf_table, wifi_rf_bank5=args.wifi_rf_bank5, wifi_rf_bank6=args.wifi_rf_bank6, wifi_rf_vga=args.wifi_rf_vga, wifi_rf_g20=args.wifi_rf_g20, wifi_rf_trim=args.wifi_rf_trim, wifi_rf_cal=args.wifi_rf_cal, wifi_rf_wait=args.wifi_rf_wait, wifi_path=args.wifi_path, wifi_channel_state=args.wifi_channel_state, wifi_channel_observe=args.wifi_channel_observe, wifi_vco_ready=args.wifi_vco_ready, wifi_usb_cycle=args.wifi_usb_cycle, wifi_bw_observe=args.wifi_bw_observe, wifi_bbp20=args.wifi_bbp20, wifi_channel_probe=args.wifi_channel_probe, wifi_band2g=args.wifi_band2g, wifi_synth1=args.wifi_synth1, wifi_post=args.wifi_post, wifi_gain=args.wifi_gain, wifi_channel_bbp=args.wifi_channel_bbp, wifi_post_vco=args.wifi_post_vco, wifi_agc_state=args.wifi_agc_state, wifi_rx_lifecycle=args.wifi_rx_lifecycle, wifi_mac_cycle=args.wifi_mac_cycle, wifi_cal_probe=args.wifi_cal_probe, wifi_poweron=args.wifi_poweron, wifi_passive=args.wifi_passive, wifi_window=args.wifi_window, wifi_window_long=args.wifi_window_long, wifi_discovery=args.wifi_discovery, wifi_channel_preview=args.wifi_channel_preview, wifi_channel_tune=args.wifi_channel_tune, wifi_channel_receive=args.wifi_channel_receive, wifi_scan=args.wifi_scan, wifi_scan_retry=args.wifi_scan_retry, wifi_scan_batch=args.wifi_scan_batch, wifi_desktop_trial=args.wifi_desktop_trial, wifi_log_isolation=args.wifi_log_isolation, wifi_desktop_input=args.wifi_desktop_input, wifi_desktop_empty=args.wifi_desktop_empty, wifi_channel_diagnosis=args.wifi_channel_diagnosis, desktop_reopen_test=args.desktop_reopen_test, posix_capture=args.posix_capture, desktop_capacity_test=args.desktop_capacity_test, desktop_lifecycle_trial=args.desktop_lifecycle_trial, desktop_audio_io_test=args.desktop_audio_io_test, desktop_audio_io_attended=args.desktop_audio_io_attended, desktop_navigation_trial=args.desktop_navigation_trial, desktop_power_test=args.desktop_power_test, mwait_wakeup_test=args.mwait_wakeup_test, mwait_deep_test=args.mwait_deep_test, ap_ownership_test=args.ap_ownership_test, air72_peer_idle=args.air72_peer_idle, ap_timer_test=args.ap_timer_test, ap_coordinated_c3=args.ap_coordinated_c3, ap_package_audit=args.ap_package_audit, ap_platform_audit=args.ap_platform_audit, wifi_5ghz_prereq=args.wifi_5ghz_prereq, wifi_5ghz_band=args.wifi_5ghz_band, wifi_5ghz_channel=args.wifi_5ghz_channel, wifi_a20_inventory=args.wifi_a20_inventory, wifi_a20_cycle=args.wifi_a20_cycle, wifi_frontend=args.wifi_frontend, wifi_pa5_cycle=args.wifi_pa5_cycle, wifi_bbp5_cycle=args.wifi_bbp5_cycle, wifi_held_channel=args.wifi_held_channel, wifi_trim5_channel=args.wifi_trim5_channel, haswell_backing_capture=args.haswell_backing_capture, wifi_dac5=args.wifi_dac5, wifi_vco5=args.wifi_vco5, haswell_tilectl=args.haswell_tilectl, wifi_channel_vco5=args.wifi_channel_vco5, wifi_cal5=args.wifi_cal5, wifi_discovery5=args.wifi_discovery5, haswell_home=args.haswell_home, haswell_sustained=args.haswell_sustained, haswell_drag=args.haswell_drag, haswell_desktop=args.haswell_desktop, haswell_motion=args.haswell_motion, haswell_flip_once=args.haswell_flip_once, haswell_stationary=args.haswell_stationary, haswell_rehearse=args.haswell_rehearse, haswell_park_once=args.haswell_park_once, haswell_wake_once=args.haswell_wake_once, haswell_opregion=args.haswell_opregion, haswell_gt=args.haswell_gt, haswell_flush=args.haswell_flush, haswell_copy=args.haswell_copy, haswell_ram=args.haswell_ram, haswell_physical=args.haswell_physical, haswell_route=args.haswell_route, haswell_table=args.haswell_table, haswell_slots=args.haswell_slots, haswell_linux_fences=args.haswell_linux_fences, haswell_firmware_capture=args.haswell_firmware_capture, wifi_power5=args.wifi_power5, haswell_cache_context=args.haswell_cache_context, wifi_handoff5=args.wifi_handoff5, haswell_alias_context=args.haswell_alias_context, haswell_alias_preinit=args.haswell_alias_preinit, wifi_peer5=args.wifi_peer5, wifi_tx5_owner=args.wifi_tx5_owner, wifi_join5=args.wifi_join5, wifi_eapol5=args.wifi_eapol5, wifi_wpa5=args.wifi_wpa5, wifi_wpa5_pmk=args.wifi_wpa5_pmk, wifi_data5=args.wifi_data5, wifi_provider5=args.wifi_provider5, wifi_reuse5=args.wifi_reuse5, wifi_nop5=args.wifi_nop5, wifi_stream5=args.wifi_stream5, wifi_stream5_dhcp=args.wifi_stream5_dhcp, wifi_stack5=args.wifi_stack5, wifi_cal5_cleanup=args.wifi_cal5_cleanup, wifi_http5=args.wifi_http5, wifi_reconnect5=args.wifi_reconnect5, startup_journal=args.startup_journal, wifi_reconnect5_journal=args.wifi_reconnect5_journal, wifi_reconnect5_http=args.wifi_reconnect5_http, wifi_early5=args.wifi_early5, wifi_early5_timing=args.wifi_early5_timing, wifi_cal5_prime=args.wifi_cal5_prime, haswell_ecam_boot=args.haswell_ecam_boot, haswell_window=args.haswell_window, haswell_read_qualification=args.haswell_read_qualification, haswell_register_sample=args.haswell_register_sample, audio_listen=args.audio_listen, desktop_capture_write_timing=args.capture_write_timing, ehci_bcm4331_volume=args.ehci_bcm4331_probe or args.ehci_bcm4331_firmware or bcm4331_radio, ehci_bcm4331_firmware=bool(args.ehci_bcm4331_firmware or bcm4331_radio), ehci_bcm4331_profile=args.bcm4331_radio_profile, ehci_bcm4331_station=bool(args.ehci_bcm4331_station or bcm4331_private), ehci_bcm4331_station_key=args.bcm4331_station_key, ehci_bcm4331_reconnect=bool(args.ehci_bcm4331_reconnect), ehci_ethernet_volume=args.ehci_ethernet_probe or args.ehci_ethernet_dhcp, ehci_ethernet_dhcp=args.ehci_ethernet_dhcp is not None, ehci_sdxc_volume=args.ehci_sdxc_probe or args.ehci_sdxc_read or args.ehci_sdxc_mount or args.ehci_sdxc_write or args.ehci_sdxc_desktop or args.ehci_sdxc_auto, ehci_sdxc_run=args.ehci_sdxc_run, ehci_sdxc_read=bool(args.ehci_sdxc_read), ehci_sdxc_mount=bool(args.ehci_sdxc_mount), ehci_sdxc_write=bool(args.ehci_sdxc_write), ehci_sdxc_desktop=bool(args.ehci_sdxc_desktop), ehci_sdxc_auto=bool(args.ehci_sdxc_auto), ehci_lid_volume=args.ehci_lid_probe or args.ehci_s3_preflight or args.ehci_s3_lid_sleep or args.ehci_s3_desktop or args.ehci_s3_regular or args.ehci_s3_wired or args.ehci_s3_wifi, ehci_lid_run=args.ehci_lid_run, ehci_lid_s3=bool(args.ehci_s3_preflight), ehci_lid_sleep=bool(args.ehci_s3_lid_sleep), ehci_lid_desktop=bool(args.ehci_s3_desktop), ehci_lid_regular=bool(args.ehci_s3_regular), ehci_lid_wired=bool(args.ehci_s3_wired), ehci_lid_wifi=bool(args.ehci_s3_wifi), pro81_wifi_desktop=args.pro81_wifi_desktop, ehci_desktop_wifi=args.ehci_desktop_wifi, ehci_desktop_wifi_loss=args.ehci_desktop_wifi_loss, ehci_desktop_wifi_gap=args.ehci_desktop_wifi_gap, ehci_desktop_wifi_range=args.ehci_desktop_wifi_range, ehci_desktop_wifi_startup=args.ehci_desktop_wifi_startup, ehci_desktop_ethernet=args.ehci_desktop_ethernet, ehci_desktop_wired=args.ehci_desktop_wired, ehci_desktop_battery=args.ehci_desktop_battery, ehci_desktop_telemetry=args.ehci_desktop_telemetry, ehci_desktop_audio=args.ehci_desktop_audio, ehci_desktop_brightness=args.ehci_desktop_brightness, ehci_desktop_cursor=args.ehci_desktop_cursor, ehci_desktop_file=args.ehci_desktop_file, ehci_desktop_run=args.ehci_desktop_run, ehci_desktop_volume=args.ehci_desktop_trial.lower().replace("-", "") if args.ehci_desktop_trial is not None else None, ehci_split_trial=args.ehci_split_trial, ehci_keyboard_trial=args.ehci_keyboard_trial, ehci_keyboard_monitor=args.ehci_keyboard_monitor, ehci_trackpad_trial=args.ehci_trackpad_trial, ehci_trackpad_log_volume=args.ehci_trackpad_log_volume.lower().replace("-", "") if args.ehci_trackpad_log_volume is not None else None, intel_edp_baseline=args.intel_edp_baseline, intel_edp_cycle=args.intel_edp_cycle, intel_edp_flr_preflight=args.intel_edp_flr_preflight, intel_edp_dark_well=args.intel_edp_dark_well, intel_edp_pci_hold=args.intel_edp_pci_hold, intel_edp_dark_pwm=args.intel_edp_dark_pwm, intel_edp_dark_pps=args.intel_edp_dark_pps, intel_edp_span_handoff=args.intel_edp_span_handoff, intel_stolen_capture=args.intel_stolen_capture, intel_bcs_context=args.intel_bcs_context, intel_gt_arena=args.intel_gt_arena, intel_gt_seconds=args.intel_gt_seconds, intel_gt_memory=args.intel_gt_memory, intel_gt_range=args.intel_gt_range, intel_gt_primary=args.intel_gt_primary, intel_gt_aux=args.intel_gt_aux, intel_gt_flush=args.intel_gt_flush, intel_gt_practical=args.intel_gt_practical, intel_display_capture=args.intel_display_capture, intel_backing_capture=args.intel_backing_capture, intel_lifetime_capture=args.intel_lifetime_capture, intel_lifetime_fixture=args.intel_lifetime_fixture, intel_dma_capture=args.intel_dma_capture, intel_cache_capture=args.intel_cache_capture, intel_window_capture=args.intel_window_capture, intel_handoff_capture=args.intel_handoff_capture, intel_gt_preflight_capture=args.intel_gt_preflight_capture, intel_gt_firmware_capture=args.intel_gt_firmware_capture, intel_memory_capture=args.intel_memory_capture, intel_memory_fixture=args.intel_memory_fixture, intel_held_reset=args.intel_held_reset, intel_held_interval=args.intel_held_interval, intel_rehold=args.intel_rehold, intel_joint=args.intel_joint, intel_gpu_hold=args.intel_gpu_hold, intel_hda_shutdown=args.intel_hda_shutdown, intel_gt_bootstrap=args.intel_gt_bootstrap, intel_ring_entry=args.intel_ring_entry, intel_ring_reset=args.intel_ring_reset, intel_entry_requester=args.intel_entry_requester, intel_nonzero_reset=args.intel_nonzero_reset, intel_nonzero_source=args.intel_nonzero_source, intel_startup_source=args.intel_startup_source, intel_startup_buffers=args.intel_startup_buffers, intel_command_ownership=args.intel_command_ownership, intel_command_memory=args.intel_command_memory, intel_ggtt_invalidate=args.intel_ggtt_invalidate, intel_vtd_drain=args.intel_vtd_drain, intel_source_audit=args.intel_source_audit, intel_source_engines=args.intel_source_engines, intel_source_requester=args.intel_source_requester, intel_startup_transfer=args.intel_startup_transfer, intel_ring_transition=args.intel_ring_transition, intel_joint_admit=args.intel_joint_admit, intel_held_requester=args.intel_held_requester, intel_requester=args.intel_requester, intel_engine_prepare=args.intel_engine_prepare, intel_takeover_preflight=args.intel_takeover_preflight, intel_bcs_shutdown_trial=args.intel_bcs_shutdown_trial, intel_shutdown_trial=args.intel_shutdown_trial, intel_bcs_reset_trial=args.intel_bcs_reset_trial, intel_reset_ready_trial=args.intel_reset_ready_trial, intel_completion_audit=args.intel_completion_audit, intel_reader_audit=args.intel_reader_audit, intel_hda_lease_trial=args.intel_hda_lease_trial, intel_hda_owner_trial=args.intel_hda_owner_trial, intel_hda_capture=args.intel_hda_capture, intel_blitter_trial=args.intel_blitter_trial, intel_engine_capture=args.intel_engine_capture, intel_wake_trial=args.intel_wake_trial)

        else:
            install(args.release, keep_previous=args.keep_previous)
    except (OSError, ValueError, KeyError, RuntimeError, subprocess.CalledProcessError) as error:
        parser.exit(1, f"hardware-boot: {error}\n")


if __name__ == "__main__":
    main()
