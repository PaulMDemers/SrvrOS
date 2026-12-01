#!/usr/bin/env python3
"""Stage a RAM-backed hardware boot, then install it alongside Ubuntu's EFI loader."""
import argparse
import hashlib
import io
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import tarfile
import tempfile

ROOT = Path(__file__).resolve().parents[1]
STAGE = ROOT / "build/hardware-boot"
ESP = Path("/boot/efi")
BASE = ESP / "EFI/srvros"
SNIPPET = Path("/etc/grub.d/42_srvros")
GRUB_CFG = Path("/boot/grub/grub.cfg")
MARKER = "# Managed by SrvrOS tools/hardware_boot.py"
FILES = ("loader/BOOTX64.EFI", "srvros.elf", "initramfs.tar", "limine.conf", "loader/limine.conf")
CONFIG_VERSION = "ram-usb-v4-console"
DIAGNOSTIC_VERSION = "ram-usb-v4-diagnostic"
EHCI_TRIAL_VERSION = "ram-usb-v1-macbookpro8-1-ehci-split"
EHCI_KEYBOARD_VERSION = "ram-usb-v1-macbookpro8-1-ehci-keyboard"
EHCI_MONITOR_VERSION = "ram-usb-v1-macbookpro8-1-ehci-monitor"
EHCI_TRACKPAD_VERSION = "ram-usb-v1-macbookpro8-1-ehci-trackpad"
EHCI_TRACKPAD_LOG_RE = re.compile(re.escape(EHCI_TRACKPAD_VERSION) + r"-log-([0-9a-f]{8})")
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
EHCI_LID_REGULAR_CHECKLIST = b"""MacBook regular desktop lid sleep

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
RELEASE_RE = re.compile(r"[0-9a-f]{16}")
AUTOTEST_RE = re.compile(r"ram-usb-v[5689]-autotest-([0-9a-f]{8})-([0-9a-f]{16})")
AIR61_SSD_RE = re.compile(r"ram-usb-v[1-5]-air61-ssd-([0-9a-f]{8})")
AIR61_WORK_RE = re.compile(r"ram-usb-v1-air61-work-([0-9a-f]{8})-([0-9a-f]{128})")
EMPTY_INITRAMFS = bytes(1024)
WORKSPACE_RE = re.compile(r"ram-usb-v7-workspace-([0-9a-f]{8})")
LAPTOP_PROBE_RE = re.compile(r"ram-usb-(?:wifi-fw-v(?:[1-9]|10|11|12|13|14|15|16|17|18|19|20|21|22|23|24|25|26|27|28|29|30|31|32|33|34|35|36|37|38|39|40|41|42|43|44|45|46|47|48|49|50|51|52|53|54|55|56|57|58|59|60|61|62|63|64|65|66|67|68|69|70|71|72|73|74|75|76|77|78|79|80|81|82|83|84|85|86|87|88|89|90|91|92|93|94|95|96|97|98|99|100|101|102|103|104|105|106|107|108|109|110|111|112|113|114|115|116|117|118|119|120|121|122|123|124|125|126|127|128|129|130|131|132|133|134|135|136|137|138|139|140|141|142|143|144|145|146|147|148|149|150|151|152|153|154|155|156)|wifi-cal-v1|wifi-adapter-switch-v1|rtl8188cu-v[123456]|rtl8822bu-v(?:[123456789]|10)|v(?:1-audio-listen|1-hfw|2-hfw|3-hfw|4-hfw|5-hfw|6-hfw|7-hfw|8-hfw|1-hsw|2-hsw|3-hsw|1-ap-owner|1-ap-c3|1-ap-package|1-ap-platform|1-posix|1-storage-only|2-storage-only|3-storage-only|1-storage-wait|1-mwait|1-mwait-c3|19|23|24|25|26|27|28|31|32|33|34|35|36|38|39|40|41|42|43|44|45|46|47|48|49|51|52|60|61|62|63|64|65|66|67|68|69))-laptop-probe-([0-9a-f]{8})(-auto-return)?")

DESKTOP_RE = re.compile(r"ram-usb-v(?:17|18|20|21|22|29|30|31|36|37|53|54|55|56|57|58|59|70|71|72|73|74|75|76|77|78|79|80|81|82|1-retina|1-retina-shot|1-sound|1-capture-write-air61|1-capture-write-air72)-desktop-([0-9a-f]{8})")
TRACKPAD_RE = re.compile(r"ram-usb-v(?:10|11|12|13|14|15|16|50)-trackpad-([0-9a-f]{8})-([0-9a-f]{16})")


def digest(path):
    with path.open("rb") as stream:
        return hashlib.file_digest(stream, "sha256").hexdigest()


def release_id(hashes, version=CONFIG_VERSION):
    # Configuration version is included so a command-line change creates a new release.
    return hashlib.sha256((version + "\n" + json.dumps(hashes, sort_keys=True)).encode()).hexdigest()[:16]


def limine_config(release, version=CONFIG_VERSION, *, legacy_wifi_calibration=False):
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
    air61_work = AIR61_WORK_RE.fullmatch(version)
    if air61_work:
        cmdline = (f"srvros.storage=ram srvros.capture=air61-ssd-work "
                   f"srvros.workspace-volume={air61_work[1]} srvros.ssd-fixture={air61_work[2]}")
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
        if version.startswith("ram-usb-wifi-adapter-switch-v1-"):
            if not probe[2]:
                raise ValueError("Wi-Fi adapter switching requires automatic return")
            cmdline = (f"srvros.storage=ram srvros.workspace-volume={probe[1]} "
                       f"srvros.desktop-release={release} srvros.capture=wifi-adapter-switch "
                       "srvros.startup-journal=1")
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
        if version.startswith(("ram-usb-v1-hsw-","ram-usb-v2-hsw-","ram-usb-v3-hsw-")):
            cmdline=(f"srvros.storage=ram srvros.workspace-volume={probe[1]} "
                     f"srvros.desktop-release={release} srvros.capture=haswell-backing")
        if version.startswith(("ram-usb-v2-hsw-","ram-usb-v3-hsw-")): cmdline += " srvros.hsw-cpu-control=read-only"
        if version.startswith("ram-usb-v3-hsw-"): cmdline += " srvros.hsw-fences=linux-model-32"
        if version.startswith("ram-usb-v1-ap-owner-"):
            cmdline=(f"srvros.storage=ram srvros.workspace-volume={probe[1]} "
                     f"srvros.desktop-release={release} srvros.capture=ap-ownership")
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
        cmdline = (f"srvros.storage=ram srvros.workspace-volume={volume} srvros.trackpad={mode} "
                   f"srvros.trackpad-run={run} srvros.trackpad-release={release}")
        if version.startswith(("ram-usb-v13-","ram-usb-v14-","ram-usb-v15-","ram-usb-v16-")): cmdline += f" srvros.desktop-io={run}"
        if version.startswith("ram-usb-v50-"): cmdline += f" srvros.trackpad-policy={run}"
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
    resolution="    resolution: 2880x1800\n" if desktop and version.startswith(("ram-usb-v1-retina-","ram-usb-v1-sound-","ram-usb-v29-","ram-usb-v30-","ram-usb-v31-","ram-usb-v36-","ram-usb-v37-")) else ""
    if (EHCI_DESKTOP_RE.fullmatch(version) or EHCI_ETHERNET_RE.fullmatch(version) or
            EHCI_BCM4331_RE.fullmatch(version) or EHCI_LID_RE.fullmatch(version) or EHCI_SDXC_RE.fullmatch(version)):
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
    expected = {*FILES, "loader", "manifest.json"}
    entries = [*directory.iterdir(), *loader.iterdir()]
    if {p.relative_to(directory).as_posix() for p in entries} != expected:
        raise ValueError("Unexpected boot payload contents")
    if any(p.is_symlink() or not p.is_file() for p in entries if p != loader):
        raise ValueError("Boot artifacts must be regular files")
    manifest = json.loads((directory / "manifest.json").read_text())
    if expected_release is None and RELEASE_RE.fullmatch(directory.name):
        expected_release = directory.name
    if expected_release is not None and manifest["release"] != expected_release:
        raise ValueError("Boot manifest does not match selected release")
    hashes = manifest["sha256"]
    if set(hashes) != set(FILES):
        raise ValueError("Unexpected files in boot manifest")
    for name in FILES:
        path = directory / name
        if digest(path) != hashes[name]:
            raise ValueError(f"Boot artifact failed verification: {path}")
    return manifest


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


def verify(directory, expected_release=None):
    manifest = verify_files(directory, expected_release)
    hashes = manifest["sha256"]
    payload = {name: hashes[name] for name in FILES if not name.endswith("limine.conf")}
    # Older installs have no config_version field. Verify against their original
    # recipe so a config update can retain the working previous release.
    version = manifest.get("config_version")
    if version is None:
        version = next((v for v in CONFIG_VERSIONS if release_id(payload, v) == manifest["release"]), None)
    ehci_profile = version in EHCI_TRIAL_VERSIONS or (isinstance(version, str) and
        (EHCI_TRACKPAD_LOG_RE.fullmatch(version) or EHCI_ETHERNET_RE.fullmatch(version) or
         EHCI_BCM4331_RE.fullmatch(version) or EHCI_LID_RE.fullmatch(version) or EHCI_SDXC_RE.fullmatch(version)))
    lid = EHCI_LID_RE.fullmatch(version) if isinstance(version, str) else None
    lid_desktop = bool(lid and lid[2] in EHCI_LID_DESKTOP_CHECKLISTS)
    lid_wifi = bool(lid and lid[2] in ("-regular-wifi", "-regular-wifi-settings"))
    sdxc = EHCI_SDXC_RE.fullmatch(version) if isinstance(version, str) else None
    sdxc_desktop = bool(sdxc and sdxc[2] in EHCI_SDXC_DESKTOP_CHECKLISTS)
    pro81_wifi_desktop = version == PRO81_WIFI_DESKTOP_VERSION
    ehci_desktop = lid_desktop or sdxc_desktop or (isinstance(version, str) and EHCI_DESKTOP_RE.fullmatch(version))
    if not ehci_profile and not ehci_desktop and not pro81_wifi_desktop and version not in CONFIG_VERSIONS and not (isinstance(version, str) and
            (AIR61_SSD_RE.fullmatch(version) or AIR61_WORK_RE.fullmatch(version) or
             AUTOTEST_RE.fullmatch(version) or WORKSPACE_RE.fullmatch(version) or TRACKPAD_RE.fullmatch(version) or DESKTOP_RE.fullmatch(version) or LAPTOP_PROBE_RE.fullmatch(version))):
        raise ValueError("Unknown boot configuration version")
    release = release_id(payload, version)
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
            if lid_desktop:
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
            if checklist is not None and image.extractfile(files[-1]).read() != checklist:
                raise ValueError("Missing EHCI desktop checklist")
    if AIR61_SSD_RE.fullmatch(version) or AIR61_WORK_RE.fullmatch(version):
        archive = directory / "initramfs.tar"
        if archive.stat().st_size != len(EMPTY_INITRAMFS) or archive.read_bytes() != EMPTY_INITRAMFS:
            raise ValueError("Air6,1 SSD probe requires an empty boot archive")

    if version.startswith(("ram-usb-wifi-fw-v1-","ram-usb-wifi-fw-v2-","ram-usb-wifi-fw-v3-","ram-usb-wifi-fw-v4-","ram-usb-wifi-fw-v5-","ram-usb-wifi-fw-v6-","ram-usb-wifi-fw-v7-","ram-usb-wifi-fw-v8-","ram-usb-wifi-fw-v9-","ram-usb-wifi-fw-v10-","ram-usb-wifi-fw-v11-","ram-usb-wifi-fw-v12-","ram-usb-wifi-fw-v13-","ram-usb-wifi-fw-v14-","ram-usb-wifi-fw-v15-","ram-usb-wifi-fw-v16-","ram-usb-wifi-fw-v17-","ram-usb-wifi-fw-v18-","ram-usb-wifi-fw-v19-","ram-usb-wifi-fw-v20-","ram-usb-wifi-fw-v21-","ram-usb-wifi-fw-v22-","ram-usb-wifi-fw-v23-","ram-usb-wifi-fw-v24-","ram-usb-wifi-fw-v25-","ram-usb-wifi-fw-v26-","ram-usb-wifi-fw-v27-","ram-usb-wifi-fw-v28-","ram-usb-wifi-fw-v29-","ram-usb-wifi-fw-v30-","ram-usb-wifi-fw-v31-","ram-usb-wifi-fw-v32-","ram-usb-wifi-fw-v33-","ram-usb-wifi-fw-v34-","ram-usb-wifi-fw-v35-","ram-usb-wifi-fw-v36-","ram-usb-wifi-fw-v37-","ram-usb-wifi-fw-v38-","ram-usb-wifi-fw-v39-","ram-usb-wifi-fw-v40-","ram-usb-wifi-fw-v41-","ram-usb-wifi-fw-v42-","ram-usb-wifi-fw-v43-","ram-usb-wifi-fw-v44-","ram-usb-wifi-fw-v45-","ram-usb-wifi-fw-v46-","ram-usb-wifi-fw-v47-","ram-usb-wifi-fw-v48-","ram-usb-wifi-fw-v49-","ram-usb-wifi-fw-v50-","ram-usb-wifi-fw-v51-","ram-usb-wifi-fw-v52-","ram-usb-wifi-fw-v53-","ram-usb-wifi-fw-v54-","ram-usb-wifi-fw-v55-","ram-usb-wifi-fw-v56-","ram-usb-wifi-fw-v57-","ram-usb-wifi-fw-v58-","ram-usb-wifi-fw-v59-","ram-usb-wifi-fw-v60-","ram-usb-wifi-fw-v61-","ram-usb-wifi-fw-v62-","ram-usb-wifi-fw-v63-","ram-usb-wifi-fw-v64-","ram-usb-wifi-fw-v65-","ram-usb-wifi-fw-v66-","ram-usb-wifi-fw-v67-","ram-usb-wifi-fw-v68-","ram-usb-wifi-fw-v69-","ram-usb-wifi-fw-v70-","ram-usb-wifi-fw-v71-","ram-usb-wifi-fw-v72-","ram-usb-wifi-fw-v73-","ram-usb-wifi-fw-v74-","ram-usb-wifi-fw-v75-","ram-usb-wifi-fw-v76-","ram-usb-wifi-fw-v77-","ram-usb-wifi-fw-v78-","ram-usb-wifi-fw-v79-","ram-usb-wifi-fw-v80-","ram-usb-wifi-fw-v81-","ram-usb-wifi-fw-v82-","ram-usb-wifi-fw-v83-","ram-usb-wifi-fw-v84-","ram-usb-wifi-fw-v85-","ram-usb-wifi-fw-v86-","ram-usb-wifi-fw-v87-","ram-usb-wifi-fw-v88-","ram-usb-wifi-fw-v89-","ram-usb-wifi-fw-v90-","ram-usb-wifi-fw-v91-","ram-usb-wifi-fw-v92-","ram-usb-wifi-fw-v93-","ram-usb-wifi-fw-v94-","ram-usb-wifi-fw-v95-","ram-usb-wifi-fw-v96-","ram-usb-wifi-fw-v97-","ram-usb-wifi-fw-v98-","ram-usb-wifi-fw-v99-","ram-usb-wifi-fw-v100-","ram-usb-wifi-fw-v101-","ram-usb-wifi-fw-v102-")) or version.startswith(("ram-usb-wifi-fw-v116-","ram-usb-wifi-fw-v117-","ram-usb-wifi-fw-v118-","ram-usb-wifi-fw-v119-","ram-usb-wifi-fw-v120-")):
        from wifi_firmware_package import verify_initramfs
        verify_initramfs(directory / "initramfs.tar")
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
    if version.startswith("ram-usb-wifi-adapter-switch-v1-"):
        archive = directory / "initramfs.tar"
        from startup_journal import verify_initramfs as verify_journal
        from wifi_firmware_package import MEDIA_TEK_MEMBERS, verify_initramfs as verify_edimax
        from wifi_wpa5_credentials import verify_initramfs as verify_edimax_pmk
        from rtl8188cu_firmware import FILES as REALTEK_FIRMWARE, verify_initramfs as verify_realtek_firmware
        from rtl8188cu_passive import verify_initramfs as verify_realtek_phy
        from rtl8822bu_firmware import FILES as NETGEAR_FIRMWARE
        from rtl8822bu_phy import verify_initramfs as verify_netgear_phy
        from rtl8188cu_credentials import verify_initramfs as verify_station
        verify_journal(archive)
        realtek_members = REALTEK_FIRMWARE | NETGEAR_FIRMWARE
        verify_edimax(archive, other_firmware=realtek_members)
        verify_edimax_pmk(archive, True)
        verify_realtek_firmware(archive, files=realtek_members, other_firmware=MEDIA_TEK_MEMBERS)
        verify_realtek_phy(archive)
        verify_netgear_phy(archive)
        verify_station(archive, True)
        verify_station(archive, True, netgear=True, preserve_ip=True)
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


def stage(diagnostic=False, autotest_volume=None, run_id=None, workspace_volume=None, repeat=1, trackpad_run=None, pointer=False, gestures=False, desktop_io=False, desktop_volume=None, laptop_probe_volume=None, idle_capture=False, aml_capture=False, desktop_idle_capture=False, power_telemetry=False, battery_capture=False, battery_transitions=False, battery_service=False, hold_on_failure=False, battery_usb_read=False, battery_usb_write=False, battery_filesystem=False, keyboard_capture=False, cpu_load_capture=False, desktop_scale=1, desktop_brightness=False, desktop_audio=False, desktop_sensors=False, desktop_network=False, battery_desktop=False, battery_text=False, battery_load=False, battery_app_files=False, battery_controls=False, battery_query=False, battery_smbus=False, battery_smbus_files=False, battery_home=False, battery_home_session=False, wifi_capture=False, wifi_calibration=False, wifi_firmware_package=None, wifi_mac_startup=False, wifi_mcu_probe=False, wifi_radio_reset=False, wifi_write_probe=False, wifi_pair_probe=False, wifi_timing_probe=False, wifi_mac_basics=False, wifi_mac_format=False, wifi_bbp_ready=False, wifi_bbp_core=False, wifi_bbp_front=False, wifi_bbp_agc=False, wifi_bbp_batch=False, wifi_compact=False, wifi_agc_more=False, wifi_agc_next=False, wifi_agc_tail=False, wifi_rxc_start=False, wifi_rxc_tail=False, wifi_txbe_start=False, wifi_txbe_next=False, wifi_txbe_observe=False, wifi_txbe_first=False, wifi_txbe_second=False, wifi_txbe_access=False, wifi_txbe_direct=False, wifi_clock=False, wifi_clock_direct=False, wifi_clock_pair=False, wifi_bbp_table=False, wifi_mac_snapshot=False, wifi_mac_raw=False, wifi_mac_route=False, wifi_mac_policy=False, wifi_mac_policy_observe=False, wifi_mac_policy_validate=False, wifi_mac_protect=False, wifi_mac_contention=False, wifi_mac_txsw=False, wifi_mac_beacon=False, wifi_mac_vht=False, wifi_mac_buffer=False, wifi_mac_fce_observe=False, wifi_mac_fce_validate=False, wifi_mac_ampdu=False, wifi_bbp_after_mac=False, wifi_bbp_switch=False, wifi_dcoc=False, wifi_skey=False, wifi_wcid=False, wifi_mac_tail=False, wifi_mac_fixed=False, wifi_efuse_map=False, wifi_mac_address=False, wifi_mac_address_validate=False, wifi_mac_board=False, wifi_ant_snapshot=False, wifi_ant_init=False, wifi_rf_probe=False, wifi_rf_central=False, wifi_rf_six=False, wifi_rf_csr=False, wifi_rf_write=False, wifi_rf_state=False, wifi_rf_table=False, wifi_rf_bank5=False, wifi_rf_bank6=False, wifi_rf_vga=False, wifi_rf_g20=False, wifi_rf_trim=False, wifi_rf_cal=False, wifi_rf_wait=False, wifi_path=False, wifi_channel_state=False, wifi_channel_observe=False, wifi_vco_ready=False, wifi_usb_cycle=False, wifi_bw_observe=False, wifi_bbp20=False, wifi_channel_probe=False, wifi_band2g=False, wifi_synth1=False, wifi_post=False, wifi_gain=False, wifi_channel_bbp=False, wifi_post_vco=False, wifi_agc_state=False, wifi_rx_lifecycle=False, wifi_mac_cycle=False, wifi_cal_probe=False, wifi_poweron=False, wifi_passive=False, wifi_window=False, wifi_window_long=False, wifi_discovery=False, wifi_channel_preview=False, wifi_channel_tune=False, wifi_channel_receive=False, wifi_scan=False, wifi_scan_retry=False, wifi_scan_batch=False, wifi_desktop_trial=False, wifi_log_isolation=False, wifi_desktop_input=False, wifi_desktop_empty=False, wifi_channel_diagnosis=False, battery_home_desktop=False, battery_home_transitions=False, battery_home_work=False, tap_typing=False, desktop_basic=False, desktop_battery=False, desktop_services=False, desktop_device_checks=False, battery_preflight=False, battery_air61=False, storage_wait_capture=False, desktop_reopen_test=False, posix_capture=False, desktop_capacity_test=False, desktop_lifecycle_trial=False, desktop_audio_io_test=False, desktop_audio_io_attended=False, desktop_navigation_trial=False, desktop_power_test=False, mwait_wakeup_test=False, mwait_deep_test=False, ap_ownership_test=False, ap_coordinated_c3=False, ap_package_audit=False, ap_platform_audit=False, wifi_5ghz_prereq=False, wifi_5ghz_band=False, wifi_5ghz_channel=False, wifi_a20_inventory=False, wifi_a20_cycle=False, wifi_frontend=False, wifi_pa5_cycle=False, wifi_bbp5_cycle=False, wifi_held_channel=False, wifi_trim5_channel=False, haswell_backing_capture=False, wifi_dac5=False, wifi_vco5=False, haswell_tilectl=False, wifi_channel_vco5=False, wifi_cal5=False, wifi_discovery5=False, haswell_linux_fences=False, haswell_firmware_capture=False, wifi_power5=False, haswell_cache_context=False, wifi_handoff5=False, haswell_alias_context=False, haswell_alias_preinit=False, wifi_peer5=False, wifi_tx5_owner=False, wifi_join5=False, wifi_eapol5=False, haswell_ecam_boot=False, haswell_window=False, wifi_wpa5=False, wifi_wpa5_pmk=None, wifi_data5=False, wifi_provider5=False, wifi_reuse5=False, wifi_nop5=False, haswell_read_qualification=False, haswell_register_sample=False, audio_listen=False, desktop_capture_write_timing=False, wifi_stream5=False, wifi_stream5_dhcp=False, wifi_stack5=False, wifi_cal5_cleanup=False, wifi_http5=False, wifi_reconnect5=False, startup_journal=None, wifi_reconnect5_journal=False, wifi_reconnect5_http=False, wifi_early5=False, wifi_early5_timing=None, wifi_cal5_prime=False, storage_only_capture=False, storage_command_trace=False, wifi_survey5=False, wifi_first_auth5=False, storage_metadata_trace=False, wifi_desktop_owner=False, wifi_desktop_reconnect=False, wifi_desktop_auto_http=False, wifi_desktop_reattach=False, wifi_desktop_replug=False, wifi_desktop_active_remove=False, desktop_retina=False, desktop_retina_screenshot=False, desktop_sound_trial=False, rtl8188cu_identity=False, rtl8188cu_firmware=None, rtl8188cu_passive=None, rtl8188cu_wpa2=None, rtl8188cu_ip=False, rtl8188cu_desktop=False, rtl8822bu_identity=False, rtl8822bu_firmware=None, rtl8822bu_board=False, rtl8822bu_phy=None, rtl8822bu_passive=False, rtl8822bu_wpa2=None, rtl8822bu_desktop=False, rtl8822bu_auto=False, rtl8822bu_replug=False, rtl8822bu_replug_check=False, air61_ssd_probe_volume=None, air61_ssd_port_state=False, air61_ssd_reset=False, air61_ssd_partition_read=False, air61_ssd_discovery=False, air61_work_proof=None, *, ehci_bcm4331_volume=None, ehci_bcm4331_firmware=False, ehci_bcm4331_profile=None, ehci_bcm4331_station=False, ehci_bcm4331_station_key=None, ehci_bcm4331_reconnect=False, ehci_ethernet_volume=None, ehci_ethernet_dhcp=False, ehci_sdxc_volume=None, ehci_sdxc_run=None, ehci_sdxc_read=False, ehci_sdxc_mount=False, ehci_sdxc_write=False, ehci_sdxc_desktop=False, ehci_sdxc_auto=False, ehci_lid_volume=None, ehci_lid_run=None, ehci_lid_s3=False, ehci_lid_sleep=False, ehci_lid_desktop=False, ehci_lid_regular=False, ehci_lid_wired=False, ehci_lid_wifi=False, pro81_wifi_desktop=False, ehci_split_trial=False, ehci_keyboard_trial=False, ehci_keyboard_monitor=False, ehci_trackpad_trial=False, ehci_trackpad_log_volume=None, ehci_desktop_volume=None, ehci_desktop_run=None, ehci_desktop_cursor=False, ehci_desktop_file=False, ehci_desktop_brightness=False, ehci_desktop_audio=False, ehci_desktop_telemetry=False, ehci_desktop_battery=False, ehci_desktop_ethernet=False, ehci_desktop_wired=None, ehci_desktop_wifi=False, ehci_desktop_wifi_loss=False, ehci_desktop_wifi_gap=False, ehci_desktop_wifi_range=False, ehci_desktop_wifi_startup=False, wifi_adapter_switch=False):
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
    if wifi_adapter_switch:
        required = {"laptop_probe_volume", "startup_journal", "wifi_firmware_package", "wifi_wpa5_pmk",
                    "rtl8188cu_firmware", "rtl8188cu_passive", "rtl8188cu_wpa2",
                    "rtl8822bu_firmware", "rtl8822bu_phy", "rtl8822bu_wpa2"}
        options = locals().copy()
        if (not all(options[key] for key in required) or repeat != 1 or desktop_scale != 1 or
                any(value for key, value in options.items() if key not in required |
                    {"wifi_adapter_switch", "required", "repeat", "desktop_scale"})):
            raise ValueError("Adapter switching requires an isolated automatic profile with all three stations and a bound journal")
    if not wifi_adapter_switch and (rtl8188cu_identity or rtl8188cu_firmware is not None):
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
    if rtl8822bu_wpa2 is not None and not (rtl8822bu_passive or wifi_adapter_switch):
        raise ValueError("RTL8822BU WPA2 requires the passive receive profile")
    if rtl8822bu_passive and rtl8822bu_phy is None:
        raise ValueError("RTL8822BU passive capture requires its pinned PHY profile")
    if rtl8822bu_phy is not None and (rtl8822bu_board or rtl8822bu_firmware is None):
        raise ValueError("RTL8822BU PHY capture requires the pinned firmware and a separate profile")
    if rtl8822bu_board and rtl8822bu_firmware is None:
        raise ValueError("RTL8822BU board capture requires the pinned firmware")
    if not wifi_adapter_switch and (rtl8822bu_identity or rtl8822bu_firmware is not None):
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
    if wifi_wpa5_pmk and not (wifi_wpa5 or wifi_stream5 or wifi_adapter_switch):raise ValueError("private PMK requires explicit WPA5 or encrypted-stream profile")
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
    if haswell_linux_fences and not haswell_tilectl:
        raise ValueError("Linux-model fences require the explicit TILECTL Haswell profile")
    if haswell_tilectl and not haswell_backing_capture:
        raise ValueError("TILECTL requires the dedicated Haswell backing capture")
    if haswell_backing_capture:
        allowed={"haswell_linux_fences","haswell_tilectl","haswell_backing_capture","laptop_probe_volume","hold_on_failure","repeat","desktop_scale"}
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
    if ap_ownership_test:
        allowed={"ap_ownership_test","laptop_probe_volume","hold_on_failure","repeat","desktop_scale"}
        if not laptop_probe_volume or repeat!=1 or desktop_scale!=1 or any(v for k,v in locals().copy().items() if k not in allowed and k!="allowed"):
            raise ValueError("AP ownership requires its own explicit workspace profile")
    if mwait_deep_test and mwait_wakeup_test:
        raise ValueError("Select one MWAIT trial")
    if (mwait_wakeup_test or mwait_deep_test) and not cpu_load_capture:
        raise ValueError("MWAIT wakeup trial requires the explicit CPU-load capture")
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
    if battery_preflight:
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
    if desktop_sensors and not desktop_audio:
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
        version = f"ram-usb-v{50 if tap_typing else 16 if desktop_io else 12 if gestures else 11 if pointer else 10}-trackpad-{workspace_volume}-{trackpad_run}"
        if diagnostic or autotest_volume is not None or run_id is not None or repeat != 1 or not TRACKPAD_RE.fullmatch(version):
            raise ValueError("Invalid or conflicting trackpad profile")
    if desktop_volume is not None:
        version = f"ram-usb-v{(78 if battery_air61 else 82) if desktop_power_test else (77 if battery_air61 else 81) if desktop_audio_io_attended else 76 if desktop_navigation_trial else 75 if desktop_lifecycle_trial else (74 if battery_air61 else 80) if desktop_audio_io_test else 73 if desktop_capacity_test else (72 if battery_air61 else 79) if desktop_reopen_test else 71 if battery_air61 and desktop_services else 70 if battery_air61 and desktop_battery else 58 if desktop_device_checks else 55 if desktop_services else 54 if desktop_battery else 59 if desktop_basic and desktop_sensors else 57 if desktop_basic and desktop_audio else 56 if desktop_basic and desktop_brightness else 53 if desktop_basic else 37 if desktop_network else 36 if desktop_sensors else 31 if desktop_audio else 30 if desktop_brightness else 29 if desktop_scale==2 else 22}-desktop-{desktop_volume}"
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
        if audio_listen: version=f"ram-usb-v1-audio-listen-laptop-probe-{laptop_probe_volume}"
        if ap_coordinated_c3: version=f"ram-usb-v1-ap-c3-laptop-probe-{laptop_probe_volume}"
        if ap_package_audit: version=f"ram-usb-v1-ap-package-laptop-probe-{laptop_probe_volume}"
        if ap_platform_audit: version=f"ram-usb-v1-ap-platform-laptop-probe-{laptop_probe_volume}"
        if haswell_firmware_capture: version=f"ram-usb-v{8 if haswell_register_sample else 7 if haswell_read_qualification else 6 if haswell_window else 5 if haswell_ecam_boot else 4 if haswell_alias_preinit else 3 if haswell_alias_context else 2 if haswell_cache_context else 1}-hfw-laptop-probe-{laptop_probe_volume}"
        if haswell_backing_capture: version=f"ram-usb-v{3 if haswell_linux_fences else 2 if haswell_tilectl else 1}-hsw-laptop-probe-{laptop_probe_volume}"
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
        if wifi_adapter_switch: version=f"ram-usb-wifi-adapter-switch-v1-laptop-probe-{laptop_probe_volume}"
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
    if ehci_lid_volume is not None and not re.fullmatch(r"[0-9a-f]{8}", ehci_lid_volume):
        raise ValueError("Specify an eight-digit exFAT volume ID with the EHCI lid trial")
    if (ehci_lid_s3 or ehci_lid_sleep or ehci_lid_desktop or ehci_lid_regular or ehci_lid_wired or ehci_lid_wifi) and ehci_lid_volume is None:
        raise ValueError("The EHCI S3 trial needs a workspace volume")
    if sum((ehci_lid_s3, ehci_lid_sleep, ehci_lid_desktop, ehci_lid_regular, ehci_lid_wired, ehci_lid_wifi)) > 1:
        raise ValueError("Choose one EHCI S3 mode")
    if ehci_lid_run is not None and (ehci_lid_volume is None or not RELEASE_RE.fullmatch(ehci_lid_run)):
        raise ValueError("Specify a 16-digit lowercase hexadecimal run ID with the EHCI lid trial")
    ehci_profiles = [
        profile for selected, profile in (
            (ehci_ethernet_volume is not None, f"ram-usb-v{2 if ehci_ethernet_dhcp else 1}-macbookpro8-1-ehci-ethernet-log-{ehci_ethernet_volume}"),
            (ehci_bcm4331_volume is not None, f"ram-usb-v{bcm4331_version}-macbookpro8-1-ehci-wifi4331-log-{ehci_bcm4331_volume}"),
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
    if pro81_wifi_desktop:
        if version != CONFIG_VERSION or startup_journal or wifi_firmware_package or wifi_wpa5_pmk:
            raise ValueError("Choose the standalone MacBook Wi-Fi desktop profile")
        version = PRO81_WIFI_DESKTOP_VERSION
    sources = {
        "loader/BOOTX64.EFI": ROOT / "build/limine-binary/BOOTX64.EFI",
        "srvros.elf": ROOT / ("build/air61-register-sample/srvros.elf" if haswell_register_sample else "build/air61-read-window/srvros.elf" if haswell_read_qualification else "build/ap-probe/srvros.elf" if (haswell_firmware_capture or haswell_backing_capture or ap_ownership_test or ap_coordinated_c3) else "build/acpi-air61-battery/srvros.elf" if battery_air61 else "build/acpi-battery/srvros.elf" if (desktop_battery or battery_capture or battery_transitions or battery_service or battery_usb_read or battery_usb_write or battery_filesystem or battery_desktop or battery_text or battery_load or battery_app_files or battery_controls or battery_query or battery_smbus or battery_smbus_files or battery_home or battery_home_session or battery_home_desktop or battery_home_transitions or battery_home_work) else "build/kernel/srvros.elf"),
        "initramfs.tar": ROOT / "build/initramfs.tar",
    }
    STAGE.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(prefix="stage-", dir=STAGE) as tmp:
        target = Path(tmp)
        (target / "loader").mkdir()
        for name, source in sources.items():
            if pro81_wifi_desktop and name == "initramfs.tar":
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
            elif ehci_profiles and not (ehci_lid_desktop or ehci_lid_regular or ehci_lid_wired or ehci_lid_wifi or ehci_sdxc_desktop) and name == "initramfs.tar":
                (target / name).write_bytes(EHCI_TRIAL_INITRAMFS)
            elif (ehci_desktop_volume is not None or ehci_lid_desktop or ehci_lid_regular or ehci_lid_wired or ehci_lid_wifi or ehci_sdxc_desktop) and name == "initramfs.tar":
                with tarfile.open(target / name, "w", format=tarfile.USTAR_FORMAT) as image:
                    executables = tuple((ROOT / "build/userspace" / f"{Path(member).name}.elf").read_bytes()
                                        for member in EHCI_DESKTOP_FILES[:-1])
                    checklist = EHCI_LID_WIFI_SETTINGS_CHECKLIST if ehci_lid_wifi else EHCI_LID_WIRED_CHECKLIST if ehci_lid_wired else EHCI_LID_REGULAR_CHECKLIST if ehci_lid_regular else EHCI_LID_DESKTOP_CHECKLIST if ehci_lid_desktop else (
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
            elif name == "initramfs.tar" and air61_ssd_probe_volume is not None:
                (target / name).write_bytes(EMPTY_INITRAMFS)
            else:
                shutil.copyfile(source, target / name)
        if air61_ssd_port_state or air61_work_proof is not None:
            # Preserve the build with DWARF locally. The EFI diagnostic needs
            # only the loadable program and fits without pruning old releases.
            subprocess.run(["objcopy", "--strip-debug", str(target / "srvros.elf")], check=True)
        from wifi_wpa5_credentials import verify_initramfs as verify_private_pmk
        if wifi_wpa5 or wifi_stream5 or wifi_adapter_switch:verify_private_pmk(target / "initramfs.tar",False)
        if wifi_firmware_package:
            from wifi_firmware_package import add_to_initramfs
            add_to_initramfs(Path(wifi_firmware_package), target / "initramfs.tar")
        if wifi_wpa5 or wifi_stream5 or wifi_adapter_switch:
            from wifi_wpa5_credentials import add_to_initramfs as add_private_pmk
            add_private_pmk(Path(wifi_wpa5_pmk),target / "initramfs.tar")
        if wifi_adapter_switch:
            from rtl8188cu_firmware import FILES as REALTEK_FIRMWARE, add_to_initramfs as add_realtek_firmware
            from rtl8822bu_firmware import FILES as NETGEAR_FIRMWARE
            from wifi_firmware_package import MEDIA_TEK_MEMBERS
            archive = target / "initramfs.tar"
            add_realtek_firmware(Path(rtl8188cu_firmware), archive, existing=MEDIA_TEK_MEMBERS)
            netgear_only = {name: special for name, special in NETGEAR_FIRMWARE.items() if name not in REALTEK_FIRMWARE}
            add_realtek_firmware(Path(rtl8822bu_firmware), archive, files=netgear_only,
                                 existing=(*MEDIA_TEK_MEMBERS, *REALTEK_FIRMWARE))
        elif rtl8822bu_firmware is not None:
            from rtl8822bu_firmware import add_to_initramfs as add_netgear
            add_netgear(Path(rtl8822bu_firmware), target / "initramfs.tar")
        if rtl8822bu_phy is not None:
            from rtl8822bu_phy import add_to_initramfs as add_netgear_phy
            add_netgear_phy(Path(rtl8822bu_phy), target / "initramfs.tar")
        if rtl8188cu_firmware is not None and not wifi_adapter_switch:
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
        release = release_id(hashes, version)
        (target / "limine.conf").write_text(limine_config(release, version))
        # GRUB splits the EFI file path into directory and filename nodes.
        # Limine 11 reads only the first node, so it searches one level up.
        # Keep both locations for GRUB and firmware with a single path node.
        shutil.copyfile(target / "limine.conf", target / "loader/limine.conf")
        hashes["limine.conf"] = digest(target / "limine.conf")
        hashes["loader/limine.conf"] = hashes["limine.conf"]
        manifest = {"release": release, "sha256": hashes, "config_version": version,
                    "git_head": subprocess.check_output(["git", "rev-parse", "HEAD"], cwd=ROOT, text=True).strip(),
                    "git_dirty": bool(subprocess.check_output(["git", "status", "--porcelain"], cwd=ROOT))}
        (target / "manifest.json").write_text(json.dumps(manifest, indent=2) + "\n")
        verify(target, release)
        destination = STAGE / release
        if destination.exists():
            verify(destination)
        else:
            target.rename(destination)
    atomic_write(STAGE / "latest", (release + "\n").encode(), 0o644)
    print(f"Staged {release}: {destination}")
    if "srvros.wifi-band2g=1" in (destination/"limine.conf").read_text().split():
        print("Offline regression only: captured EW-7711MAC is 5GHz-only; this 2.4GHz profile cannot be installed")
    else:print("Install with: sudo python3 tools/hardware_boot.py install")
    return release


def grub_config(uuid, current, previous=None):
    if not re.fullmatch(r"[0-9A-Fa-f-]+", uuid):
        raise ValueError("Unexpected EFI filesystem UUID")
    lines = ["set timeout_style=menu", "set timeout=5"]
    for role, release in (("current", current), ("previous", previous)):
        if release is None:
            continue
        if not RELEASE_RE.fullmatch(release):
            raise ValueError("Invalid release identifier")
        lines += [f"menuentry 'SrvrOS ({role}, RAM filesystem) - {release}' --id srvros-{role} {{",
                  "    insmod part_gpt", "    insmod fat", "    insmod chain",
                  f"    search --no-floppy --fs-uuid --set=root {uuid}",
                  f"    chainloader /EFI/srvros/{release}/loader/BOOTX64.EFI", "}"]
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


def install(release=None, keep_previous=False):
    if os.geteuid() != 0:
        raise RuntimeError("Installation needs root: sudo python3 tools/hardware_boot.py install")
    release = release or (STAGE / "latest").read_text().strip()
    if not RELEASE_RE.fullmatch(release):
        raise ValueError("Invalid staged release")
    source = STAGE / release
    manifest = verify(source, release)
    if manifest.get("config_version", "").startswith("ram-usb-wifi-adapter-switch-v1-") and ESP.stat().st_mode & 0o077:
        raise ValueError("The Wi-Fi adapter switching profile requires a root-only EFI mount")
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
    if previous:
        verify(BASE / previous)
    # Refuse before any installation mutations if the recorded release that
    # would be retired is no longer a verified payload. Recheck before deletion.
    obsolete = old.get("previous")
    if obsolete and obsolete not in (release, previous):
        verify(BASE / obsolete)
    config = grub_config(uuid, release, previous)
    subprocess.run(["grub-script-check"], input=config, text=True, check=True)
    destination = BASE / release
    needed = sum((source / name).stat().st_size for name in (*FILES, "manifest.json"))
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
            for name in (*FILES, "manifest.json"):
                shutil.copyfile(source / name, payload / name)
            verify(payload, release)
            os.sync()
            payload.rename(destination)
    # Keep Ubuntu's existing GRUB_DEFAULT and firmware boot order. Only add entries.
    script = "#!/bin/sh\n" + MARKER + "\ncat <<'SRVROS_GRUB'\n" + config + "SRVROS_GRUB\n"
    backups = {path: (path.read_bytes(), path.stat().st_mode & 0o777) if path.exists() else None
               for path in (SNIPPET, GRUB_CFG, state_path)}
    try:
        atomic_write(SNIPPET, script.encode(), 0o755)
        subprocess.run(["update-grub"], check=True)
        subprocess.run(["grub-script-check", str(GRUB_CFG)], check=True)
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
    parser.add_argument("--desktop-basic",action="store_true",help="unscaled desktop/input; optional --desktop-brightness, --desktop-audio and --desktop-sensors")
    parser.add_argument("--desktop-network",action="store_true",help="enable ECM on the scaled sensor desktop")
    parser.add_argument("--desktop-sensors",action="store_true",help="enable read-only CPU and fan telemetry in the explicit audio desktop")
    parser.add_argument("--desktop-audio",action="store_true",help="enable HDA in the explicit brightness trial")
    parser.add_argument("--desktop-brightness",action="store_true",help="enable brightness only in the scaled desktop trial")
    parser.add_argument("--desktop-sound-trial", action="store_true", help="attended Sound and headphone checklist with automatic log save and Ubuntu return")
    parser.add_argument("--desktop-retina", action="store_true", help="attended Retina default checklist with automatic log save and Ubuntu return")
    parser.add_argument("--desktop-retina-screenshot", action="store_true", help="automatic 1.75x Retina screenshot, USB log save and Ubuntu return")
    parser.add_argument("--desktop-device-checks", action="store_true", help="attended audio/Ethernet/input checklist with Help at startup; battery off")
    parser.add_argument("--desktop-scale",type=int,choices=(1,2),default=1,help="explicit desktop integer scale")
    parser.add_argument("--desktop-volume", type=compact_volume_uuid, help="stage an interactive native desktop trial for this compact USB UUID")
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
    capture.add_argument("--wifi-adapter-switch", nargs=8, type=Path,
        metavar=("EDIMAX_FW", "EDIMAX_PMK", "REALTEK_FW", "REALTEK_PHY", "REALTEK_PMK",
                 "NETGEAR_FW", "NETGEAR_PHY", "NETGEAR_PMK"),
        help="stage the attended three-adapter trial with local firmware and private station files")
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
    parser.add_argument("--haswell-linux-fences",action="store_true",help="Observe32 fences under the exact Linux Haswell model; not hardware ownership")
    parser.add_argument("--haswell-tilectl",action="store_true",help="Add bounded raw CPU TILECTL observations to the dedicated Haswell profile")
    parser.add_argument("--haswell-backing-capture",action="store_true",help="Isolated exact Air6,1 read-only GGTT vector pilot")
    parser.add_argument("--ap-platform-audit",action="store_true",help="Read-only graphics and latency diagnostics; requires package audit")
    parser.add_argument("--ap-package-audit",action="store_true",help="Read-only package/PCI diagnostics during coordinated C3")
    parser.add_argument("--ap-ownership-test",action="store_true",help="separate MP diagnostic kernel with bounded secondary-CPU mailboxes")
    parser.add_argument("--mwait-deep-test",action="store_true",help="explicit bounded Haswell C3 hint trial; requires --cpu-load-capture")
    parser.add_argument("--mwait-wakeup-test",action="store_true",help="explicit native shallow wakeup trial; requires --cpu-load-capture")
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
    capture.add_argument("--battery-capture",action="store_true",help="explicit native battery diagnostic kernel; save and return only after clean teardown")
    capture.add_argument("--aml-capture",action="store_true",help="run the isolated snapshot-only AML diagnostic with workspace logging; return only after clean completion")
    capture.add_argument("--idle-capture", action="store_true", help="sample idle scheduling and cached devices for 60 seconds, save, unmount and return")
    parser.add_argument("--desktop-battery",action="store_true",help="ordinary Home session with explicit battery monitoring; Ctrl+Alt+Esc exits")
    parser.add_argument("--desktop-services",action="store_true",help="add existing brightness, HDA, read-only sensors and ECM discovery to --desktop-battery")
    parser.add_argument("--battery-preflight",action="store_true",help="passive Air6,1 PM1/GPE/EC-status capture; no live battery sampling")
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
    if args.wifi_adapter_switch:
        if not args.laptop_probe_volume or not args.startup_journal or args != parser.parse_args([
            "stage", "--laptop-probe-volume", args.laptop_probe_volume, "--startup-journal",
            str(args.startup_journal), "--wifi-adapter-switch", *map(str,args.wifi_adapter_switch)
        ]):
            parser.error("Wi-Fi adapter switching uses a standalone stage with --laptop-probe-volume and --startup-journal")
        edimax,edimax_key,realtek,realtek_phy,realtek_key,netgear,netgear_phy,netgear_key=args.wifi_adapter_switch
        try:
            stage(wifi_adapter_switch=True, laptop_probe_volume=args.laptop_probe_volume,
                  startup_journal=args.startup_journal, wifi_firmware_package=edimax, wifi_wpa5_pmk=edimax_key,
                  rtl8188cu_firmware=realtek, rtl8188cu_passive=realtek_phy, rtl8188cu_wpa2=realtek_key,
                  rtl8822bu_firmware=netgear, rtl8822bu_phy=netgear_phy, rtl8822bu_wpa2=netgear_key)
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
    if args.ap_coordinated_c3 and (args.action!="stage" or not args.laptop_probe_volume or not args.cpu_load_capture):
        parser.error("--ap-coordinated-c3 requires stage --laptop-probe-volume --cpu-load-capture")
    if args.ap_ownership_test and (args.action!="stage" or not args.laptop_probe_volume):
        parser.error("--ap-ownership-test requires stage --laptop-probe-volume")
    if (args.mwait_wakeup_test or args.mwait_deep_test) and (args.action!="stage" or not args.cpu_load_capture):
        parser.error("--mwait-wakeup-test requires stage --cpu-load-capture")
    if (args.idle_capture or args.aml_capture or args.desktop_idle_capture or args.battery_capture or args.battery_transitions or args.battery_service or args.battery_usb_read or args.battery_usb_write or args.battery_filesystem or args.battery_desktop or args.battery_text or args.battery_load or args.battery_app_files or args.battery_controls or args.battery_query or args.battery_smbus or args.battery_smbus_files or args.battery_home or args.battery_home_session or args.battery_home_desktop or args.battery_home_transitions or args.battery_home_work or args.keyboard_capture or args.cpu_load_capture or args.wifi_capture or args.wifi_calibration or args.wifi_firmware_package) and (args.action != "stage" or not args.laptop_probe_volume):
        parser.error("capture requires stage --laptop-probe-volume")
    if args.power_telemetry and (args.action != "stage" or not args.desktop_idle_capture):
        parser.error("--power-telemetry requires stage --desktop-idle-capture")
    if args.laptop_probe_volume and args.action != "stage":
        parser.error("--laptop-probe-volume applies only to stage")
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
    if args.desktop_sensors and args.action != "stage":
        parser.error("--desktop-sensors applies only to stage")
    if args.desktop_audio and args.action != "stage":
        parser.error("--desktop-audio applies only to stage")
    if args.desktop_brightness and args.action != "stage":
        parser.error("--desktop-brightness applies only to stage")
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
            stage(args.diagnostic, desktop_retina=args.desktop_retina, desktop_retina_screenshot=args.desktop_retina_screenshot, desktop_sound_trial=args.desktop_sound_trial, wifi_desktop_active_remove=args.wifi_desktop_active_remove, wifi_desktop_replug=args.wifi_desktop_replug, wifi_desktop_reattach=args.wifi_desktop_reattach, wifi_desktop_reconnect=args.wifi_desktop_reconnect, wifi_desktop_auto_http=args.wifi_desktop_auto_http, wifi_desktop_owner=args.wifi_desktop_owner, wifi_first_auth5=args.wifi_first_auth5, wifi_survey5=args.wifi_survey5, storage_only_capture=args.storage_only_capture, storage_command_trace=args.storage_command_trace, storage_metadata_trace=args.storage_metadata_trace, desktop_volume=args.desktop_volume, laptop_probe_volume=args.laptop_probe_volume, idle_capture=args.idle_capture, aml_capture=args.aml_capture, desktop_idle_capture=args.desktop_idle_capture, power_telemetry=args.power_telemetry, battery_capture=args.battery_capture, battery_transitions=args.battery_transitions, battery_service=args.battery_service, hold_on_failure=args.hold_on_failure, battery_usb_read=args.battery_usb_read, battery_usb_write=args.battery_usb_write, battery_filesystem=args.battery_filesystem, battery_desktop=args.battery_desktop, battery_text=args.battery_text, battery_load=args.battery_load, battery_app_files=args.battery_app_files, battery_controls=args.battery_controls, battery_query=args.battery_query, battery_smbus=args.battery_smbus, battery_smbus_files=args.battery_smbus_files, battery_home=args.battery_home, battery_home_session=args.battery_home_session, battery_home_desktop=args.battery_home_desktop, battery_home_transitions=args.battery_home_transitions, battery_home_work=args.battery_home_work, keyboard_capture=args.keyboard_capture, cpu_load_capture=args.cpu_load_capture, desktop_scale=args.desktop_scale, desktop_brightness=args.desktop_brightness, desktop_audio=args.desktop_audio, desktop_sensors=args.desktop_sensors, desktop_network=args.desktop_network, desktop_basic=args.desktop_basic, desktop_battery=args.desktop_battery, desktop_services=args.desktop_services, desktop_device_checks=args.desktop_device_checks, battery_preflight=args.battery_preflight, battery_air61=args.battery_air61, storage_wait_capture=args.storage_wait_capture, wifi_capture=args.wifi_capture, rtl8822bu_identity=args.rtl8822bu_identity, rtl8822bu_firmware=args.rtl8822bu_firmware, rtl8822bu_board=args.rtl8822bu_board, rtl8822bu_phy=args.rtl8822bu_phy, rtl8822bu_passive=args.rtl8822bu_passive, rtl8822bu_wpa2=args.rtl8822bu_wpa2, rtl8822bu_desktop=args.rtl8822bu_desktop, rtl8822bu_auto=args.rtl8822bu_auto, rtl8822bu_replug=args.rtl8822bu_replug, rtl8822bu_replug_check=args.rtl8822bu_replug_check, rtl8188cu_identity=args.rtl8188cu_identity, rtl8188cu_firmware=args.rtl8188cu_firmware, rtl8188cu_passive=args.rtl8188cu_passive, rtl8188cu_wpa2=args.rtl8188cu_wpa2, rtl8188cu_ip=args.rtl8188cu_ip, rtl8188cu_desktop=args.rtl8188cu_desktop, wifi_calibration=args.wifi_calibration, wifi_firmware_package=args.wifi_firmware_package, wifi_mac_startup=args.wifi_mac_startup, wifi_mcu_probe=args.wifi_mcu_probe, wifi_radio_reset=args.wifi_radio_reset, wifi_write_probe=args.wifi_write_probe, wifi_pair_probe=args.wifi_pair_probe, wifi_timing_probe=args.wifi_timing_probe, wifi_mac_basics=args.wifi_mac_basics, wifi_mac_format=args.wifi_mac_format, wifi_bbp_ready=args.wifi_bbp_ready, wifi_bbp_core=args.wifi_bbp_core, wifi_bbp_front=args.wifi_bbp_front, wifi_bbp_agc=args.wifi_bbp_agc, wifi_bbp_batch=args.wifi_bbp_batch, wifi_compact=args.wifi_compact, wifi_agc_more=args.wifi_agc_more, wifi_agc_next=args.wifi_agc_next, wifi_agc_tail=args.wifi_agc_tail, wifi_rxc_start=args.wifi_rxc_start, wifi_rxc_tail=args.wifi_rxc_tail, wifi_txbe_start=args.wifi_txbe_start, wifi_txbe_next=args.wifi_txbe_next, wifi_txbe_observe=args.wifi_txbe_observe, wifi_txbe_first=args.wifi_txbe_first, wifi_txbe_second=args.wifi_txbe_second, wifi_txbe_access=args.wifi_txbe_access, wifi_txbe_direct=args.wifi_txbe_direct, wifi_clock=args.wifi_clock, wifi_clock_direct=args.wifi_clock_direct, wifi_clock_pair=args.wifi_clock_pair, wifi_bbp_table=args.wifi_bbp_table, wifi_mac_snapshot=args.wifi_mac_snapshot, wifi_mac_raw=args.wifi_mac_raw, wifi_mac_route=args.wifi_mac_route, wifi_mac_policy=args.wifi_mac_policy, wifi_mac_policy_observe=args.wifi_mac_policy_observe, wifi_mac_policy_validate=args.wifi_mac_policy_validate, wifi_mac_protect=args.wifi_mac_protect, wifi_mac_contention=args.wifi_mac_contention, wifi_mac_txsw=args.wifi_mac_txsw, wifi_mac_beacon=args.wifi_mac_beacon, wifi_mac_vht=args.wifi_mac_vht, wifi_mac_buffer=args.wifi_mac_buffer, wifi_mac_fce_observe=args.wifi_mac_fce_observe, wifi_mac_fce_validate=args.wifi_mac_fce_validate, wifi_mac_ampdu=args.wifi_mac_ampdu, wifi_bbp_after_mac=args.wifi_bbp_after_mac, wifi_bbp_switch=args.wifi_bbp_switch, wifi_dcoc=args.wifi_dcoc, wifi_skey=args.wifi_skey, wifi_wcid=args.wifi_wcid, wifi_mac_tail=args.wifi_mac_tail, wifi_mac_fixed=args.wifi_mac_fixed, wifi_efuse_map=args.wifi_efuse_map, wifi_mac_address=args.wifi_mac_address, wifi_mac_address_validate=args.wifi_mac_address_validate, wifi_mac_board=args.wifi_mac_board, wifi_ant_snapshot=args.wifi_ant_snapshot, wifi_ant_init=args.wifi_ant_init, wifi_rf_probe=args.wifi_rf_probe, wifi_rf_central=args.wifi_rf_central, wifi_rf_six=args.wifi_rf_six, wifi_rf_csr=args.wifi_rf_csr, wifi_rf_write=args.wifi_rf_write, wifi_rf_state=args.wifi_rf_state, wifi_rf_table=args.wifi_rf_table, wifi_rf_bank5=args.wifi_rf_bank5, wifi_rf_bank6=args.wifi_rf_bank6, wifi_rf_vga=args.wifi_rf_vga, wifi_rf_g20=args.wifi_rf_g20, wifi_rf_trim=args.wifi_rf_trim, wifi_rf_cal=args.wifi_rf_cal, wifi_rf_wait=args.wifi_rf_wait, wifi_path=args.wifi_path, wifi_channel_state=args.wifi_channel_state, wifi_channel_observe=args.wifi_channel_observe, wifi_vco_ready=args.wifi_vco_ready, wifi_usb_cycle=args.wifi_usb_cycle, wifi_bw_observe=args.wifi_bw_observe, wifi_bbp20=args.wifi_bbp20, wifi_channel_probe=args.wifi_channel_probe, wifi_band2g=args.wifi_band2g, wifi_synth1=args.wifi_synth1, wifi_post=args.wifi_post, wifi_gain=args.wifi_gain, wifi_channel_bbp=args.wifi_channel_bbp, wifi_post_vco=args.wifi_post_vco, wifi_agc_state=args.wifi_agc_state, wifi_rx_lifecycle=args.wifi_rx_lifecycle, wifi_mac_cycle=args.wifi_mac_cycle, wifi_cal_probe=args.wifi_cal_probe, wifi_poweron=args.wifi_poweron, wifi_passive=args.wifi_passive, wifi_window=args.wifi_window, wifi_window_long=args.wifi_window_long, wifi_discovery=args.wifi_discovery, wifi_channel_preview=args.wifi_channel_preview, wifi_channel_tune=args.wifi_channel_tune, wifi_channel_receive=args.wifi_channel_receive, wifi_scan=args.wifi_scan, wifi_scan_retry=args.wifi_scan_retry, wifi_scan_batch=args.wifi_scan_batch, wifi_desktop_trial=args.wifi_desktop_trial, wifi_log_isolation=args.wifi_log_isolation, wifi_desktop_input=args.wifi_desktop_input, wifi_desktop_empty=args.wifi_desktop_empty, wifi_channel_diagnosis=args.wifi_channel_diagnosis, desktop_reopen_test=args.desktop_reopen_test, posix_capture=args.posix_capture, desktop_capacity_test=args.desktop_capacity_test, desktop_lifecycle_trial=args.desktop_lifecycle_trial, desktop_audio_io_test=args.desktop_audio_io_test, desktop_audio_io_attended=args.desktop_audio_io_attended, desktop_navigation_trial=args.desktop_navigation_trial, desktop_power_test=args.desktop_power_test, mwait_wakeup_test=args.mwait_wakeup_test, mwait_deep_test=args.mwait_deep_test, ap_ownership_test=args.ap_ownership_test, ap_coordinated_c3=args.ap_coordinated_c3, ap_package_audit=args.ap_package_audit, ap_platform_audit=args.ap_platform_audit, wifi_5ghz_prereq=args.wifi_5ghz_prereq, wifi_5ghz_band=args.wifi_5ghz_band, wifi_5ghz_channel=args.wifi_5ghz_channel, wifi_a20_inventory=args.wifi_a20_inventory, wifi_a20_cycle=args.wifi_a20_cycle, wifi_frontend=args.wifi_frontend, wifi_pa5_cycle=args.wifi_pa5_cycle, wifi_bbp5_cycle=args.wifi_bbp5_cycle, wifi_held_channel=args.wifi_held_channel, wifi_trim5_channel=args.wifi_trim5_channel, haswell_backing_capture=args.haswell_backing_capture, wifi_dac5=args.wifi_dac5, wifi_vco5=args.wifi_vco5, haswell_tilectl=args.haswell_tilectl, wifi_channel_vco5=args.wifi_channel_vco5, wifi_cal5=args.wifi_cal5, wifi_discovery5=args.wifi_discovery5, haswell_linux_fences=args.haswell_linux_fences, haswell_firmware_capture=args.haswell_firmware_capture, wifi_power5=args.wifi_power5, haswell_cache_context=args.haswell_cache_context, wifi_handoff5=args.wifi_handoff5, haswell_alias_context=args.haswell_alias_context, haswell_alias_preinit=args.haswell_alias_preinit, wifi_peer5=args.wifi_peer5, wifi_tx5_owner=args.wifi_tx5_owner, wifi_join5=args.wifi_join5, wifi_eapol5=args.wifi_eapol5, wifi_wpa5=args.wifi_wpa5, wifi_wpa5_pmk=args.wifi_wpa5_pmk, wifi_data5=args.wifi_data5, wifi_provider5=args.wifi_provider5, wifi_reuse5=args.wifi_reuse5, wifi_nop5=args.wifi_nop5, wifi_stream5=args.wifi_stream5, wifi_stream5_dhcp=args.wifi_stream5_dhcp, wifi_stack5=args.wifi_stack5, wifi_cal5_cleanup=args.wifi_cal5_cleanup, wifi_http5=args.wifi_http5, wifi_reconnect5=args.wifi_reconnect5, startup_journal=args.startup_journal, wifi_reconnect5_journal=args.wifi_reconnect5_journal, wifi_reconnect5_http=args.wifi_reconnect5_http, wifi_early5=args.wifi_early5, wifi_early5_timing=args.wifi_early5_timing, wifi_cal5_prime=args.wifi_cal5_prime, haswell_ecam_boot=args.haswell_ecam_boot, haswell_window=args.haswell_window, haswell_read_qualification=args.haswell_read_qualification, haswell_register_sample=args.haswell_register_sample, audio_listen=args.audio_listen, desktop_capture_write_timing=args.capture_write_timing, ehci_bcm4331_volume=args.ehci_bcm4331_probe or args.ehci_bcm4331_firmware or bcm4331_radio, ehci_bcm4331_firmware=bool(args.ehci_bcm4331_firmware or bcm4331_radio), ehci_bcm4331_profile=args.bcm4331_radio_profile, ehci_bcm4331_station=bool(args.ehci_bcm4331_station or bcm4331_private), ehci_bcm4331_station_key=args.bcm4331_station_key, ehci_bcm4331_reconnect=bool(args.ehci_bcm4331_reconnect), ehci_ethernet_volume=args.ehci_ethernet_probe or args.ehci_ethernet_dhcp, ehci_ethernet_dhcp=args.ehci_ethernet_dhcp is not None, ehci_sdxc_volume=args.ehci_sdxc_probe or args.ehci_sdxc_read or args.ehci_sdxc_mount or args.ehci_sdxc_write or args.ehci_sdxc_desktop or args.ehci_sdxc_auto, ehci_sdxc_run=args.ehci_sdxc_run, ehci_sdxc_read=bool(args.ehci_sdxc_read), ehci_sdxc_mount=bool(args.ehci_sdxc_mount), ehci_sdxc_write=bool(args.ehci_sdxc_write), ehci_sdxc_desktop=bool(args.ehci_sdxc_desktop), ehci_sdxc_auto=bool(args.ehci_sdxc_auto), ehci_lid_volume=args.ehci_lid_probe or args.ehci_s3_preflight or args.ehci_s3_lid_sleep or args.ehci_s3_desktop or args.ehci_s3_regular or args.ehci_s3_wired or args.ehci_s3_wifi, ehci_lid_run=args.ehci_lid_run, ehci_lid_s3=bool(args.ehci_s3_preflight), ehci_lid_sleep=bool(args.ehci_s3_lid_sleep), ehci_lid_desktop=bool(args.ehci_s3_desktop), ehci_lid_regular=bool(args.ehci_s3_regular), ehci_lid_wired=bool(args.ehci_s3_wired), ehci_lid_wifi=bool(args.ehci_s3_wifi), pro81_wifi_desktop=args.pro81_wifi_desktop, ehci_desktop_wifi=args.ehci_desktop_wifi, ehci_desktop_wifi_loss=args.ehci_desktop_wifi_loss, ehci_desktop_wifi_gap=args.ehci_desktop_wifi_gap, ehci_desktop_wifi_range=args.ehci_desktop_wifi_range, ehci_desktop_wifi_startup=args.ehci_desktop_wifi_startup, ehci_desktop_ethernet=args.ehci_desktop_ethernet, ehci_desktop_wired=args.ehci_desktop_wired, ehci_desktop_battery=args.ehci_desktop_battery, ehci_desktop_telemetry=args.ehci_desktop_telemetry, ehci_desktop_audio=args.ehci_desktop_audio, ehci_desktop_brightness=args.ehci_desktop_brightness, ehci_desktop_cursor=args.ehci_desktop_cursor, ehci_desktop_file=args.ehci_desktop_file, ehci_desktop_run=args.ehci_desktop_run, ehci_desktop_volume=args.ehci_desktop_trial.lower().replace("-", "") if args.ehci_desktop_trial is not None else None, ehci_split_trial=args.ehci_split_trial, ehci_keyboard_trial=args.ehci_keyboard_trial, ehci_keyboard_monitor=args.ehci_keyboard_monitor, ehci_trackpad_trial=args.ehci_trackpad_trial, ehci_trackpad_log_volume=args.ehci_trackpad_log_volume.lower().replace("-", "") if args.ehci_trackpad_log_volume is not None else None)

        else:
            install(args.release, keep_previous=args.keep_previous)
    except (OSError, ValueError, KeyError, RuntimeError, subprocess.CalledProcessError) as error:
        parser.exit(1, f"hardware-boot: {error}\n")


if __name__ == "__main__":
    main()
