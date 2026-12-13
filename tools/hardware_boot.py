#!/usr/bin/env python3
"""Stage a RAM-backed hardware boot, then install it alongside Ubuntu's EFI loader."""
import argparse
import air_efi_trace
import hashlib
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import tempfile

from intel_edp_alias_flip import CURRENT_VERSION as ALIAS_FLIP_VERSION
from intel_edp_peer_dma import VERSION as PEER_DMA_BOOT_VERSION
from workflow.artifacts import copy_sparse_image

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
AIR_OBSERVER = "ram-usb-v1-intel-gt-bootstrap-handoff-"
AIR_PROGRESS = "ram-usb-v1-intel-gt-bootstrap-progress-"
AIR_PRESENT = "ram-usb-v1-intel-gt-bootstrap-present-"
AIR_HOME = "ram-usb-air72-"
HOME_RE = re.compile(r"ram-usb-v(?:22|53|54|55)-desktop-[0-9a-f]{8}")
AIR_DESKTOP = AIR_PROGRESS + "desktop-"
AIR_DESKTOP_INPUT = AIR_DESKTOP + "input-"
AIR_DESKTOP_PACED = AIR_DESKTOP_INPUT + "paced-"
AIR_SCANOUT = "ram-usb-v1-intel-gt-bootstrap-scanout-"
AIR_PEER = "loader/AIRPEER.EFI"
CONFIG_VERSION = "ram-usb-v4-console"
DIAGNOSTIC_VERSION = "ram-usb-v4-diagnostic"
CONFIG_VERSIONS = ("ram-usb-v2", "ram-usb-v3-inputdiag", CONFIG_VERSION, DIAGNOSTIC_VERSION)
EDP_CONFIGS = ("ram-usb-v1-intel-edp-baseline-", "ram-usb-v1-intel-edp-cycle-", "ram-usb-v1-intel-edp-flr-preflight-",
               "ram-usb-v1-intel-edp-dark-well-", "ram-usb-v1-intel-edp-pci-hold-",
               "ram-usb-v1-intel-edp-dark-pwm-", "ram-usb-v1-intel-edp-dark-pps-",
               "ram-usb-v1-intel-edp-span-handoff-")
PEER_EDP_MODES = ("peer-dma", "peer-preflight", "peer-identity", "peer-scanout", "peer-gfx-drain", "peer-rc6", "peer-display-bars", "peer-bars-drain", "peer-io-decode", "peer-fresh-range", "peer-frame", "peer-color", "peer-order", "peer-mask", "peer-signals", "peer-trace", "peer-watch", "peer-owner", "peer-bar", "peer-plan", "peer-shadow", "peer-route", "peer-retire", "peer-isolate", "peer-split", "peer-mailbox", "peer-proxy", "peer-surface", "peer-fenced-drain", "peer-upper-drain")
RELEASE_RE = re.compile(r"[0-9a-f]{16}")
AUTOTEST_RE = re.compile(r"ram-usb-v[5689]-autotest-([0-9a-f]{8})-([0-9a-f]{16})")
WORKSPACE_RE = re.compile(r"ram-usb-v7-workspace-([0-9a-f]{8})")
LAPTOP_PROBE_RE = re.compile(r"ram-usb-v(?:1-intel-stolen|2-intel-stolen|3-intel-stolen|4-intel-stolen|5-intel-stolen|6-intel-stolen|7-intel-stolen|8-intel-stolen|9-intel-stolen|10-intel-stolen|11-intel-stolen|12-intel-stolen|13-intel-stolen|14-intel-stolen|15-intel-stolen|16-intel-stolen|1-audio-listen|1-hfw|2-hfw|3-hfw|4-hfw|5-hfw|6-hfw|7-hfw|8-hfw|1-hsw|2-hsw|3-hsw|1-intel-memory-fixture|1-intel-memory|1-intel-paired-shutdown|1-intel-gt-bootstrap(?:-(?:seconds|practical|memory|arena|context|range|primary|aux|ring-check|entry-check|wake-check|handoff|progress(?:-desktop(?:-input(?:-paced)?)?)?|present|scanout|flush(?:-rc6-(?:ggtt|drain))?))?|1-intel-command-ownership|1-intel-command-memory|1-intel-ggtt-invalidate|2-intel-ggtt-invalidate|3-intel-ggtt-invalidate|1-intel-vtd-drain|1-intel-source-audit|1-intel-source-engines|1-intel-source-requester|1-intel-startup-transfer|1-intel-startup-buffers|1-intel-startup-source|1-intel-nonzero-source|1-intel-nonzero-reset|1-intel-entry-requester|1-intel-ring-reset|1-intel-ring-entry|1-intel-ring-transition|1-intel-joint-admit|1-intel-gpu-hold|1-intel-joint|1-intel-rehold|1-intel-held-interval|1-intel-held-reset|1-intel-held-requester|1-intel-requester|1-intel-engine-prepare|1-intel-takeover|1-intel-bcs-shutdown|1-intel-shutdown|1-intel-bcs-reset|1-intel-reset-ready|1-intel-completion|1-intel-readers|1-intel-hda-lease|1-intel-hda-owner|1-intel-hda|1-intel-blitter|1-intel-engines|1-intel-wake|1-intel-gt-firmware|1-intel-gt-preflight|1-intel-handoff|1-intel-window|1-intel-cache|1-intel-dma|1-intel-lifetime-fixture|2-intel-lifetime-fixture|1-intel-lifetime|1-intel-edp-baseline|1-intel-edp-cycle|1-intel-edp-flr-preflight|1-intel-edp-dark-well|1-intel-edp-pci-hold|1-intel-edp-dark-pwm|1-intel-edp-dark-pps|1-intel-edp-span-handoff(?:-drain|-flip|-peer-dma|-peer-preflight|-peer-identity|-peer-scanout|-peer-gfx-drain|-peer-rc6|-peer-display-bars|-peer-bars-drain|-peer-io-decode|-peer-fresh-range|-peer-frame|-peer-color|-peer-order|-peer-mask|-peer-signals|-peer-trace|-peer-watch|-peer-owner|-peer-bar|-peer-plan|-peer-shadow|-peer-route|-peer-retire|-peer-isolate|-peer-split|-peer-mailbox|-peer-proxy|-peer-surface|-peer-fenced-drain|-peer-upper-drain)?|1-intel-backing|1-intel-display|1-ap-owner|1-ap-c3|1-ap-package|1-ap-platform|1-posix|1-storage-only|2-storage-only|3-storage-only|1-storage-wait|1-mwait|1-mwait-c3|19|23|24|25|26|27|28|31|32|33|34|35|36|38|40|41|42|43|44|45|46|47|48|49|51|52|60|61|62|63|64|65|66|67|68|69)-laptop-probe-([0-9a-f]{8})(-auto-return)?")
DESKTOP_RE = re.compile(r"ram-usb-v(?:17|18|20|21|22|29|30|31|36|37|53|54|55|56|57|58|59|70|71|72|73|74|75|76|77|78|79|80|81|82|1-capture-write-air61|1-capture-write-air72)-desktop-([0-9a-f]{8})")
TRACKPAD_RE = re.compile(r"ram-usb-v(?:10|11|12|13|14|15|16|50)-trackpad-([0-9a-f]{8})-([0-9a-f]{16})")


def digest(path):
    with path.open("rb") as stream:
        return hashlib.file_digest(stream, "sha256").hexdigest()


def release_id(hashes, version=CONFIG_VERSION, *, source=None):
    # Configuration version is included so a command-line change creates a new release.
    key = version + "\n" + json.dumps(hashes, sort_keys=True)
    if source is not None:
        if not isinstance(source, str) or not re.fullmatch(r"[0-9a-f]{40}", source):
            raise ValueError("Invalid boot payload source binding")
        key += "\nsource=" + source
    return hashlib.sha256(key.encode()).hexdigest()[:16]


def air_desktop_host():
    try:
        return Path("/sys/class/dmi/id/product_name").read_text().strip() == "MacBookAir7,2"
    except OSError:
        return False


def limine_config(release, version=CONFIG_VERSION):
    if version.startswith(AIR_HOME):
        parent = "ram-usb-" + version[len(AIR_HOME):]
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
    if desktop and version.startswith("ram-usb-v1-capture-write-"):
        base="74" if version.startswith("ram-usb-v1-capture-write-air61-") else "80"
        return limine_config(release,f"ram-usb-v{base}-desktop-{desktop[1]}").replace(
            "srvros.desktop-audio-io=on","srvros.desktop-audio-io=on srvros.capture-write-timing=on")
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
    if probe:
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
    resolution="    resolution: 2880x1800\n" if desktop and version.startswith(("ram-usb-v29-","ram-usb-v30-","ram-usb-v31-","ram-usb-v36-","ram-usb-v37-")) else ""
    return f"""timeout: 0
serial: yes

/SrvrOS hardware test {release}
{resolution}    protocol: limine
    path: boot():/EFI/srvros/{release}/srvros.elf
    cmdline: {cmdline}
    module_path: boot():/EFI/srvros/{release}/initramfs.tar
    module_string: initramfs
"""


def verify(directory, expected_release=None):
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
    if manifest.get("config_version", "").startswith(AIR_HOME):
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
        if not manifest.get("config_version", "").startswith((AIR_HOME, AIR_OBSERVER, AIR_RING_CHECK, AIR_ENTRY_CHECK, AIR_WAKE_CHECK, AIR_PROGRESS, AIR_PRESENT, AIR_SCANOUT, "ram-usb-v1-intel-gt-bootstrap-flush-")) or manifest.get("source_bound") is not True:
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
    payload = {name: hashes[name] for name in files if not name.endswith("limine.conf")}
    # Older installs have no config_version field. Verify against their original
    # recipe so a config update can retain the working previous release.
    version = manifest.get("config_version")
    if version is None:
        version = next((v for v in CONFIG_VERSIONS if release_id(payload, v) == manifest["release"]), None)
    if version not in CONFIG_VERSIONS and not (isinstance(version, str) and
            (AUTOTEST_RE.fullmatch(version) or WORKSPACE_RE.fullmatch(version) or TRACKPAD_RE.fullmatch(version) or DESKTOP_RE.fullmatch(version) or version.startswith(AIR_HOME) or LAPTOP_PROBE_RE.fullmatch(version))):
        raise ValueError("Unknown boot configuration version")
    source = None
    if version.startswith((*EDP_CONFIGS, "ram-usb-v16-intel-stolen-", "ram-usb-v15-intel-stolen-", "ram-usb-v14-intel-stolen-", "ram-usb-v12-intel-stolen-","ram-usb-v13-intel-stolen-")) and manifest.get("source_bound") is not True:
        raise ValueError("Missing boot payload source binding")
    if "source_bound" in manifest:
        if manifest["source_bound"] is not True or not version.startswith((*EDP_CONFIGS, AIR_HOME, AIR_OBSERVER, AIR_RING_CHECK, AIR_ENTRY_CHECK, AIR_WAKE_CHECK, AIR_PROGRESS, AIR_PRESENT, AIR_SCANOUT, "ram-usb-v1-intel-engine-prepare-", "ram-usb-v16-intel-stolen-", "ram-usb-v15-intel-stolen-", "ram-usb-v14-intel-stolen-", "ram-usb-v12-intel-stolen-","ram-usb-v13-intel-stolen-", "ram-usb-v1-intel-gt-bootstrap-range-", "ram-usb-v1-intel-gt-bootstrap-primary-", "ram-usb-v1-intel-gt-bootstrap-aux-", "ram-usb-v1-intel-gt-bootstrap-flush-")):
            raise ValueError("Unexpected boot payload source binding")
        source = manifest.get("git_head")
        if source is None:
            raise ValueError("Missing boot payload source binding")
    release = release_id(payload, version, source=source)
    if manifest["release"] != release or any(
            (directory / name).read_text() != limine_config(release, version)
            for name in ("limine.conf", "loader/limine.conf")):
        raise ValueError("Boot configuration or release identity mismatch")
    return manifest


def stage(diagnostic=False, autotest_volume=None, run_id=None, workspace_volume=None, repeat=1, trackpad_run=None, pointer=False, gestures=False, desktop_io=False, desktop_volume=None, laptop_probe_volume=None, idle_capture=False, aml_capture=False, desktop_idle_capture=False, power_telemetry=False, battery_capture=False, battery_transitions=False, battery_service=False, hold_on_failure=False, battery_usb_read=False, battery_usb_write=False, battery_filesystem=False, keyboard_capture=False, cpu_load_capture=False, desktop_scale=1, desktop_brightness=False, desktop_audio=False, desktop_sensors=False, desktop_network=False, battery_desktop=False, battery_text=False, battery_load=False, battery_app_files=False, battery_controls=False, battery_query=False, battery_smbus=False, battery_smbus_files=False, battery_home=False, battery_home_session=False, battery_home_desktop=False, battery_home_transitions=False, battery_home_work=False, tap_typing=False, desktop_basic=False, desktop_battery=False, desktop_services=False, desktop_device_checks=False, battery_preflight=False, battery_air61=False, storage_wait_capture=False, desktop_reopen_test=False, posix_capture=False, desktop_capacity_test=False, desktop_lifecycle_trial=False, desktop_audio_io_test=False, desktop_audio_io_attended=False, desktop_navigation_trial=False, desktop_power_test=False, mwait_wakeup_test=False, mwait_deep_test=False, ap_ownership_test=False, ap_coordinated_c3=False, ap_package_audit=False, ap_platform_audit=False, intel_display_capture=False, intel_edp_baseline=False, intel_edp_cycle=False, intel_edp_flr_preflight=False, intel_edp_dark_well=False, intel_edp_pci_hold=False, intel_edp_dark_pwm=False, intel_edp_dark_pps=False, intel_edp_span_handoff=False, intel_backing_capture=False, intel_lifetime_capture=False, intel_lifetime_fixture=False, haswell_backing_capture=False, intel_dma_capture=False, haswell_tilectl=False, haswell_linux_fences=False,intel_cache_capture=False,haswell_firmware_capture=False,intel_window_capture=False,haswell_cache_context=False,intel_handoff_capture=False,intel_gt_preflight_capture=False,intel_gt_firmware_capture=False,intel_requester=False,intel_engine_prepare=False,intel_takeover_preflight=False,intel_bcs_shutdown_trial=False,intel_shutdown_trial=False,intel_bcs_reset_trial=False,intel_reset_ready_trial=False,intel_completion_audit=False,intel_reader_audit=False, intel_hda_lease_trial=False,intel_hda_owner_trial=False,intel_hda_capture=False,intel_blitter_trial=False,intel_engine_capture=False,intel_wake_trial=False,haswell_alias_context=False,haswell_alias_preinit=False,haswell_ecam_boot=False,haswell_window=False,haswell_read_qualification=False,haswell_register_sample=False,audio_listen=False,desktop_capture_write_timing=False,intel_held_requester=False,intel_held_reset=False,intel_memory_capture=False,intel_memory_fixture=False,intel_held_interval=False,intel_rehold=False,intel_joint=False,intel_gpu_hold=False,intel_hda_shutdown=False,intel_joint_admit=False,intel_ring_transition=False,intel_gt_bootstrap=False,intel_ring_entry=False,intel_ring_reset=False,storage_only_capture=False,intel_entry_requester=False,storage_command_trace=False,intel_nonzero_reset=False,intel_nonzero_source=False,storage_metadata_trace=False,intel_startup_source=False,intel_startup_buffers=False,intel_startup_transfer=False,intel_source_requester=False,intel_source_engines=False,intel_source_audit=False, intel_vtd_drain=False, intel_ggtt_invalidate=False, intel_command_memory=False, intel_command_ownership=False, intel_gt_seconds=False, intel_gt_memory=False, intel_gt_range=False,intel_gt_primary=False,intel_gt_aux=False,intel_gt_flush=False,intel_gt_practical=False,intel_gt_arena=False,intel_bcs_context=False,intel_stolen_capture=False):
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
    if intel_memory_capture or intel_memory_fixture or intel_held_reset or intel_held_requester or intel_requester or intel_engine_prepare or intel_takeover_preflight or intel_bcs_shutdown_trial or intel_shutdown_trial or intel_bcs_reset_trial or intel_reset_ready_trial or intel_completion_audit or intel_reader_audit or intel_hda_lease_trial or intel_hda_owner_trial or intel_hda_capture or intel_blitter_trial or intel_engine_capture or intel_wake_trial or intel_gt_firmware_capture or intel_gt_preflight_capture or intel_handoff_capture or intel_window_capture or intel_cache_capture or intel_dma_capture or intel_display_capture or intel_backing_capture or intel_lifetime_capture or intel_lifetime_fixture:
        allowed={"intel_stolen_capture","intel_bcs_context","intel_gt_arena","intel_gt_memory","intel_gt_range","intel_gt_primary","intel_gt_aux","intel_gt_flush","intel_gt_practical","intel_gt_seconds","intel_gt_bootstrap","intel_command_ownership","intel_command_memory","intel_ggtt_invalidate","intel_source_audit","intel_vtd_drain","intel_source_engines","intel_source_requester","intel_startup_transfer","intel_startup_buffers","intel_startup_source","intel_nonzero_source","intel_nonzero_reset","intel_entry_requester","intel_ring_reset","intel_ring_entry","intel_ring_transition","intel_joint_admit","intel_hda_shutdown","intel_gpu_hold","intel_joint","intel_rehold","intel_held_interval","intel_memory_capture","intel_memory_fixture","intel_held_reset","intel_held_requester","intel_requester","intel_engine_prepare","intel_takeover_preflight","intel_bcs_shutdown_trial","intel_shutdown_trial","intel_bcs_reset_trial","intel_reset_ready_trial","intel_completion_audit","intel_reader_audit","intel_hda_lease_trial","intel_hda_owner_trial","intel_hda_capture","intel_blitter_trial","intel_engine_capture","intel_wake_trial","intel_gt_firmware_capture","intel_gt_preflight_capture","intel_handoff_capture","intel_window_capture","intel_cache_capture","intel_dma_capture","intel_display_capture","intel_backing_capture","intel_lifetime_capture","intel_lifetime_fixture","laptop_probe_volume","repeat","desktop_scale"}
        if not laptop_probe_volume or repeat!=1 or desktop_scale!=1 or any(v for k,v in locals().copy().items() if k not in allowed and k!="allowed"):
            raise ValueError("Intel display observation requires its own unattended workspace profile")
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
    if (idle_capture or aml_capture or desktop_idle_capture or battery_capture or battery_transitions or battery_service or battery_usb_read or battery_usb_write or battery_filesystem or battery_desktop or battery_text or battery_load or battery_app_files or battery_controls or battery_query or battery_smbus or battery_smbus_files or battery_home or battery_home_session or battery_home_desktop or battery_home_transitions or battery_home_work or keyboard_capture or cpu_load_capture) and laptop_probe_volume is None:
        raise ValueError("Idle/AML capture requires a laptop probe volume")
    if sum(map(bool,(idle_capture,aml_capture,desktop_idle_capture,battery_capture,battery_transitions,battery_service,battery_usb_read,battery_usb_write,battery_filesystem,battery_desktop,battery_text,battery_load,battery_app_files,battery_controls,battery_query,battery_smbus,battery_smbus_files,battery_home,battery_home_session,battery_home_desktop,battery_home_transitions,battery_home_work,keyboard_capture,cpu_load_capture)))>1:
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
        if desktop_capture_write_timing:
            version=f"ram-usb-v1-capture-write-{'air61' if battery_air61 else 'air72'}-desktop-{desktop_volume}"
        if diagnostic or autotest_volume is not None or run_id is not None or workspace_volume is not None or trackpad_run is not None or pointer or repeat != 1 or not DESKTOP_RE.fullmatch(version):
            raise ValueError("Invalid or conflicting native desktop profile")
    if laptop_probe_volume is not None:
        version=f"ram-usb-v{69 if battery_air61 and battery_home_work else 68 if battery_air61 and battery_home_transitions else 67 if battery_air61 and battery_home_desktop else 66 if battery_air61 and battery_home_session else 65 if battery_air61 and battery_home else 64 if battery_air61 and battery_smbus_files else 63 if battery_air61 and battery_transitions else 62 if battery_air61 and battery_smbus else 61 if battery_air61 else 60 if battery_preflight else 52 if battery_home_transitions else 51 if battery_home_desktop else 49 if battery_home_session else 48 if battery_home else 47 if battery_smbus_files else 46 if battery_smbus else 45 if battery_query else 44 if battery_controls else 43 if battery_app_files else 42 if battery_load else 41 if battery_text else 40 if battery_desktop else 38 if battery_filesystem else 35 if cpu_load_capture else 28 if keyboard_capture else 36 if battery_usb_write else 34 if battery_usb_read else 33 if battery_service else 32 if battery_transitions else 31 if battery_capture else 26 if power_telemetry else 25 if desktop_idle_capture else 24 if aml_capture else 23 if idle_capture else 19}-laptop-probe-{laptop_probe_volume}"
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
        if haswell_backing_capture: version=f"ram-usb-v{3 if haswell_linux_fences else 2 if haswell_tilectl else 1}-hsw-laptop-probe-{laptop_probe_volume}"
        if ap_ownership_test: version=f"ram-usb-v1-ap-owner-laptop-probe-{laptop_probe_volume}"
        if posix_capture: version=f"ram-usb-v1-posix-laptop-probe-{laptop_probe_volume}"
        if storage_wait_capture: version=f"ram-usb-v1-storage-wait-laptop-probe-{laptop_probe_volume}"
        if storage_only_capture: version=f"ram-usb-v{3 if storage_metadata_trace else 2 if storage_command_trace else 1}-storage-only-laptop-probe-{laptop_probe_volume}"
        if mwait_wakeup_test: version=f"ram-usb-v1-mwait-laptop-probe-{laptop_probe_volume}"
        if mwait_deep_test: version=f"ram-usb-v1-mwait-c3-laptop-probe-{laptop_probe_volume}"
        if intel_ring_entry:version=f"ram-usb-v1-intel-ring-entry-laptop-probe-{laptop_probe_volume}"
        if intel_gt_flush in ("desktop", "scanout", "handoff", "wake-check", "entry-check", "ring-check"):
            if hold_on_failure:
                raise ValueError("The early GPU kernel requires the auto-return recipe")
            prefix = {"desktop": AIR_DESKTOP_PACED, "scanout": AIR_PROGRESS, "handoff": AIR_OBSERVER, "wake-check": AIR_WAKE_CHECK,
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
    sources = {
        "loader/BOOTX64.EFI": ROOT / "build/limine-binary/BOOTX64.EFI",
        "srvros.elf": ROOT / ("build/intel-edp-peer-dma/srvros.elf" if intel_edp_span_handoff in PEER_EDP_MODES else "build/intel-edp-alias-flip/srvros.elf" if intel_edp_span_handoff == "flip" else "build/intel-edp-span-drain/srvros.elf" if intel_edp_span_handoff == "drain" else "build/intel-edp-baseline/srvros.elf" if intel_edp_baseline or intel_edp_cycle or intel_edp_flr_preflight or intel_edp_dark_well or intel_edp_pci_hold or intel_edp_dark_pwm or intel_edp_dark_pps or intel_edp_span_handoff else "build/intel-stolen/srvros.elf" if intel_stolen_capture else "build/intel-bcs-context/srvros.elf" if intel_bcs_context else "build/intel-gt-arena/srvros.elf" if intel_gt_arena else "build/intel-gt-flush/srvros.elf" if intel_gt_flush else "build/intel-gt-aux/srvros.elf" if intel_gt_aux else "build/intel-gt-primary/srvros.elf" if intel_gt_primary else "build/intel-gt-range/srvros.elf" if intel_gt_range else "build/intel-gt-memory/srvros.elf" if intel_gt_memory else "build/intel-gt-practical/srvros.elf" if intel_gt_practical else "build/intel-gt-seconds/srvros.elf" if intel_gt_seconds else "build/intel-gt-bootstrap/srvros.elf" if intel_gt_bootstrap else "build/intel-command-ownership/srvros.elf" if intel_command_ownership else "build/intel-command-memory/srvros.elf" if intel_command_memory else "build/intel-ggtt-native/srvros.elf" if intel_ggtt_invalidate else "build/intel-vtd-drain/srvros.elf" if intel_vtd_drain else "build/intel-source-audit/srvros.elf" if intel_source_audit else "build/intel-source-engines/srvros.elf" if intel_source_engines else "build/intel-source-requester/srvros.elf" if intel_source_requester else "build/intel-startup-transfer/srvros.elf" if intel_startup_transfer else "build/intel-startup-buffers/srvros.elf" if intel_startup_buffers else "build/intel-startup-source/srvros.elf" if intel_startup_source else "build/intel-nonzero-source/srvros.elf" if intel_nonzero_source else "build/intel-nonzero-reset/srvros.elf" if intel_nonzero_reset else "build/intel-entry-requester/srvros.elf" if intel_entry_requester else "build/intel-ring-reset/srvros.elf" if intel_ring_reset else "build/intel-ring-entry/srvros.elf" if intel_ring_entry else "build/intel-ring-transition/srvros.elf" if intel_ring_transition else "build/intel-joint-admit/srvros.elf" if intel_joint_admit else "build/intel-hda-shutdown/srvros.elf" if intel_hda_shutdown else "build/intel-memory/srvros.elf" if (intel_memory_capture or intel_memory_fixture) else "build/intel-gpu-hold/srvros.elf" if intel_gpu_hold else "build/intel-joint/srvros.elf" if intel_joint else "build/intel-rehold/srvros.elf" if intel_rehold else "build/intel-held-interval/srvros.elf" if intel_held_interval else "build/intel-held-reset/srvros.elf" if intel_held_reset else "build/intel-held-requester/srvros.elf" if intel_held_requester else "build/intel-requester/srvros.elf" if intel_requester else "build/intel-engine-prepare/srvros.elf" if intel_engine_prepare else "build/intel-takeover/srvros.elf" if intel_takeover_preflight else "build/intel-bcs-shutdown/srvros.elf" if intel_bcs_shutdown_trial else "build/intel-shutdown/srvros.elf" if intel_shutdown_trial else "build/air61-register-sample/srvros.elf" if haswell_register_sample else "build/air61-read-window/srvros.elf" if haswell_read_qualification else "build/intel-bcs-reset/srvros.elf" if intel_bcs_reset_trial else "build/intel-reset-ready/srvros.elf" if intel_reset_ready_trial else "build/intel-completion/srvros.elf" if intel_completion_audit else "build/intel-readers/srvros.elf" if intel_reader_audit else "build/intel-hda-lease/srvros.elf" if intel_hda_lease_trial else "build/intel-hda-owner/srvros.elf" if intel_hda_owner_trial else "build/intel-hda/srvros.elf" if intel_hda_capture else "build/intel-blitter/srvros.elf" if intel_blitter_trial else "build/intel-engines/srvros.elf" if intel_engine_capture else "build/intel-wake/srvros.elf" if intel_wake_trial else "build/ap-probe/srvros.elf" if (haswell_firmware_capture or haswell_backing_capture or ap_ownership_test or ap_coordinated_c3) else "build/acpi-air61-battery/srvros.elf" if battery_air61 else "build/acpi-battery/srvros.elf" if (desktop_battery or battery_capture or battery_transitions or battery_service or battery_usb_read or battery_usb_write or battery_filesystem or battery_desktop or battery_text or battery_load or battery_app_files or battery_controls or battery_query or battery_smbus or battery_smbus_files or battery_home or battery_home_session or battery_home_desktop or battery_home_transitions or battery_home_work) else "build/kernel/srvros.elf"),
        "initramfs.tar": ROOT / "build/initramfs.tar",
    }
    home = bool(desktop_volume and HOME_RE.fullmatch(version) and air_desktop_host())
    if home:
        version = version.replace("ram-usb-", AIR_HOME, 1)
        sources["srvros.elf"] = ROOT / "build/air72-desktop/srvros.elf"
        sources[AIR_HANDOFF] = ROOT / "build/intel-gt-early/AIRBOOT.EFI"
    elif intel_gt_flush in ("desktop", "scanout", "handoff", "wake-check", "entry-check", "ring-check"):
        if intel_gt_flush != "desktop":
            sources["initramfs.tar"] = ROOT / "build/intel-gt-scanout/initramfs.tar"
        sources["srvros.elf"] = ROOT / f"build/intel-gt-{intel_gt_flush}/srvros.elf"
        sources[AIR_HANDOFF] = ROOT / "build/intel-gt-early/AIRBOOT.EFI"
    elif intel_gt_flush:
        sources[AIR_HANDOFF] = ROOT / "build/intel-gt-flush/AIRBOOT.EFI"
    if intel_edp_span_handoff == "peer-preflight":
        sources[AIR_PEER] = ROOT / "build/intel-air-peer-preflight/AIRPEER.EFI"
    STAGE.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(prefix="stage-", dir=STAGE) as tmp:
        target = Path(tmp)
        (target / "loader").mkdir()
        for name, source in sources.items():
            if name == "initramfs.tar":
                copy_sparse_image(source, target / name)
                shutil.copymode(source, target / name)
            else:
                shutil.copyfile(source, target / name)
        hashes = {name: digest(target / name) for name in sources}
        git_head = subprocess.check_output(["git", "rev-parse", "HEAD"], cwd=ROOT, text=True).strip()
        bind_source = home or intel_engine_prepare or intel_stolen_capture in ("scanout-range","private-range","firmware-import","submission-guard") or intel_edp_baseline or intel_edp_cycle or intel_edp_flr_preflight or intel_edp_dark_well or intel_edp_pci_hold or intel_edp_dark_pwm or intel_edp_dark_pps or intel_edp_span_handoff or intel_gt_range or intel_gt_primary or intel_gt_aux or intel_gt_flush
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
        if intel_gt_flush in ("handoff", "wake-check", "entry-check", "ring-check"):
            if intel_gt_flush in ("wake-check", "entry-check", "ring-check"):
                manifest["wake_census_version"] = {"wake-check": 1, "entry-check": 2, "ring-check": 3}[intel_gt_flush]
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
    if intel_gt_flush not in ("desktop", "scanout", "handoff", "wake-check", "entry-check", "ring-check"):
        atomic_write(STAGE / "latest", (release + "\n").encode(), 0o644)
    print(f"Staged {release}: {destination}")
    if intel_gt_flush in ("desktop", "scanout", "handoff", "wake-check", "entry-check", "ring-check"):
        print(f"Verify the exact stage with python3 tools/test_intel_gt_early_q35.py --release {release}")
    else:
        print("Install with: sudo python3 tools/hardware_boot.py install")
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


def install(release=None, keep_previous=False):
    if os.geteuid() != 0:
        raise RuntimeError("Installation needs root: sudo python3 tools/hardware_boot.py install")
    release = release or (STAGE / "latest").read_text().strip()
    if not RELEASE_RE.fullmatch(release):
        raise ValueError("Invalid staged release")
    source = STAGE / release
    manifest = verify(source, release)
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
    obsolete = old.get("previous")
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
    parser.add_argument("--diagnostic", action="store_true", help="stage verbose input-probe boot")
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
    parser.add_argument("--desktop-device-checks", action="store_true", help="attended audio/Ethernet/input checklist with Help at startup; battery off")
    parser.add_argument("--desktop-scale",type=int,choices=(1,2),default=1,help="explicit desktop integer scale")
    parser.add_argument("--desktop-volume", type=compact_volume_uuid, help="stage the desktop on this compact USB UUID (automatic Home display on Air7,2)")
    parser.add_argument("--laptop-probe-volume", type=compact_volume_uuid, help="stage unattended laptop diagnostics on this prepared USB UUID")
    parser.add_argument("--desktop-power-test",action="store_true",help="automatic Air battery desktop idle/app/recovery power capture")
    parser.add_argument("--power-telemetry",action="store_true",help="opt-in read-only CPU energy/frequency diagnostics during --desktop-idle-capture; completion is not power acceptance")
    parser.add_argument("--hold-on-failure",action="store_true",help="explicit attended diagnostic: retain failure screen instead of automatic return")
    parser.add_argument("--posix-capture",action="store_true",help="automatic bounded POSIX, TLS, SQLite and desktop regression; saves and returns")
    capture=parser.add_mutually_exclusive_group()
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
    capture.add_argument("--intel-memory-capture",action="store_true",help="Air7,2 full padded private backing/ownership qualification; no GPU writer")
    capture.add_argument("--intel-memory-fixture",action="store_true",help="actual backing ownership fixture; no native GPU authority")
    capture.add_argument("--intel-lifetime-capture",action="store_true",help="exact Air7,2 shadow scanout ownership/lifetime trial; no GPU writes")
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
    capture.add_argument("--intel-gt-firmware-capture",action="store_true",help="exact Air7,2 read-only firmware handoff census; no mailbox calls or native wake")
    capture.add_argument("--intel-gt-preflight-capture",action="store_true",help="exact Air7,2 read-only GT request/ACK and ASLS/SWSCI preflight; no wake or engine access")
    capture.add_argument("--intel-handoff-capture",action="store_true",help="Air7,2 boot CPU client exclusion and managed-range refusal qualification; no GPU writes")
    capture.add_argument("--intel-window-capture",action="store_true",help="exact Air7,2 read-only aperture geometry and candidate GGTT entries")
    capture.add_argument("--intel-cache-capture",action="store_true",help="read-only CPU PAT/MTRR cache prerequisite with inherited backing preservation")
    capture.add_argument("--intel-dma-capture",action="store_true",help="exact Air7,2 read-only DMA-remapping state; no control writes")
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
    capture.add_argument("--intel-backing-capture",action="store_true",help="exact Air7,2 bounded read-only fence/GGTT observation; save and return")
    capture.add_argument("--intel-display-capture",action="store_true",help="exact Air7,2 inherited display observation; no GPU control writes; save and return")
    capture.add_argument("--idle-capture", action="store_true", help="sample idle scheduling and cached devices for 60 seconds, save, unmount and return")
    parser.add_argument("--desktop-battery",action="store_true",help="ordinary Home session with explicit battery monitoring; Ctrl+Alt+Esc exits")
    parser.add_argument("--desktop-services",action="store_true",help="add existing brightness, HDA, read-only sensors and ECM discovery to --desktop-battery")
    parser.add_argument("--battery-preflight",action="store_true",help="passive Air6,1 PM1/GPE/EC-status capture; no live battery sampling")
    parser.add_argument("--battery-air61",action="store_true",help="exact Air6,1 battery kernel; use a capture or --desktop-battery --desktop-volume")
    parser.add_argument("--storage-wait-capture",action="store_true",help="counterbalanced fixed-file USB polling/wait comparison; saves and returns automatically")
    parser.add_argument("--storage-only-capture",action="store_true",help="isolated fixed32KiB filesystem/direct-extent write/flush/readback comparison at1%% volume")
    parser.add_argument("--storage-metadata-trace",action="store_true",help="audit all metadata fields; requires --storage-only-capture")
    parser.add_argument("--storage-command-trace",action="store_true",help="attribute existing filesystem commands; requires --storage-only-capture")
    args = parser.parse_args()
    if (args.intel_ring_entry or args.intel_ring_transition or args.intel_joint_admit or args.intel_hda_shutdown or args.intel_gpu_hold or args.intel_joint or args.intel_rehold or args.intel_held_interval or args.intel_memory_capture or args.intel_memory_fixture or args.intel_held_reset or args.intel_held_requester or args.intel_requester or args.intel_shutdown_trial or args.intel_bcs_reset_trial or args.intel_reset_ready_trial or args.intel_completion_audit or args.intel_reader_audit or args.intel_hda_lease_trial or args.intel_hda_owner_trial or args.intel_hda_capture or args.intel_blitter_trial or args.intel_engine_capture or args.intel_wake_trial or args.intel_gt_firmware_capture or args.intel_gt_preflight_capture or args.intel_handoff_capture or args.intel_window_capture or args.intel_cache_capture or args.intel_dma_capture or args.intel_display_capture or args.intel_backing_capture or args.intel_lifetime_capture or args.intel_lifetime_fixture) and (args.action!="stage" or not args.laptop_probe_volume or args.hold_on_failure or args.battery_air61 or args.battery_preflight or args.storage_wait_capture or args.desktop_volume):
        parser.error("Intel observation requires stage --laptop-probe-volume without other profiles or --hold-on-failure")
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
    if (args.idle_capture or args.aml_capture or args.desktop_idle_capture or args.battery_capture or args.battery_transitions or args.battery_service or args.battery_usb_read or args.battery_usb_write or args.battery_filesystem or args.battery_desktop or args.battery_text or args.battery_load or args.battery_app_files or args.battery_controls or args.battery_query or args.battery_smbus or args.battery_smbus_files or args.battery_home or args.battery_home_session or args.battery_home_desktop or args.battery_home_transitions or args.battery_home_work or args.keyboard_capture or args.cpu_load_capture) and (args.action != "stage" or not args.laptop_probe_volume):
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
    if args.diagnostic and args.action != "stage":
        parser.error("--diagnostic applies only to stage")
    try:
        if args.action == "stage":
            stage(args.diagnostic, intel_edp_baseline=args.intel_edp_baseline, intel_edp_cycle=args.intel_edp_cycle, intel_edp_flr_preflight=args.intel_edp_flr_preflight, intel_edp_dark_well=args.intel_edp_dark_well, intel_edp_pci_hold=args.intel_edp_pci_hold, intel_edp_dark_pwm=args.intel_edp_dark_pwm,intel_edp_dark_pps=args.intel_edp_dark_pps, intel_edp_span_handoff=args.intel_edp_span_handoff, intel_stolen_capture=args.intel_stolen_capture, intel_bcs_context=args.intel_bcs_context, intel_gt_arena=args.intel_gt_arena, intel_gt_seconds=args.intel_gt_seconds, intel_gt_memory=args.intel_gt_memory,intel_gt_range=args.intel_gt_range, intel_gt_primary=args.intel_gt_primary, intel_gt_aux=args.intel_gt_aux, intel_gt_flush=args.intel_gt_flush, intel_gt_practical=args.intel_gt_practical, desktop_volume=args.desktop_volume, laptop_probe_volume=args.laptop_probe_volume, idle_capture=args.idle_capture, aml_capture=args.aml_capture, desktop_idle_capture=args.desktop_idle_capture, power_telemetry=args.power_telemetry, battery_capture=args.battery_capture, battery_transitions=args.battery_transitions, battery_service=args.battery_service, hold_on_failure=args.hold_on_failure, battery_usb_read=args.battery_usb_read, battery_usb_write=args.battery_usb_write, battery_filesystem=args.battery_filesystem, battery_desktop=args.battery_desktop, battery_text=args.battery_text, battery_load=args.battery_load, battery_app_files=args.battery_app_files, battery_controls=args.battery_controls, battery_query=args.battery_query, battery_smbus=args.battery_smbus, battery_smbus_files=args.battery_smbus_files, battery_home=args.battery_home,battery_home_session=args.battery_home_session,battery_home_desktop=args.battery_home_desktop,battery_home_transitions=args.battery_home_transitions,battery_home_work=args.battery_home_work, keyboard_capture=args.keyboard_capture, cpu_load_capture=args.cpu_load_capture, desktop_scale=args.desktop_scale, desktop_brightness=args.desktop_brightness, desktop_audio=args.desktop_audio, desktop_sensors=args.desktop_sensors, desktop_network=args.desktop_network, desktop_basic=args.desktop_basic, desktop_battery=args.desktop_battery, desktop_services=args.desktop_services, desktop_device_checks=args.desktop_device_checks,battery_preflight=args.battery_preflight,battery_air61=args.battery_air61,storage_wait_capture=args.storage_wait_capture,storage_only_capture=args.storage_only_capture,storage_command_trace=args.storage_command_trace,storage_metadata_trace=args.storage_metadata_trace,desktop_reopen_test=args.desktop_reopen_test,posix_capture=args.posix_capture,desktop_capacity_test=args.desktop_capacity_test,desktop_lifecycle_trial=args.desktop_lifecycle_trial,desktop_audio_io_test=args.desktop_audio_io_test,desktop_audio_io_attended=args.desktop_audio_io_attended,desktop_navigation_trial=args.desktop_navigation_trial,desktop_power_test=args.desktop_power_test,mwait_wakeup_test=args.mwait_wakeup_test,mwait_deep_test=args.mwait_deep_test,ap_ownership_test=args.ap_ownership_test,ap_coordinated_c3=args.ap_coordinated_c3,ap_package_audit=args.ap_package_audit,ap_platform_audit=args.ap_platform_audit,intel_display_capture=args.intel_display_capture,intel_backing_capture=args.intel_backing_capture,intel_lifetime_capture=args.intel_lifetime_capture,intel_lifetime_fixture=args.intel_lifetime_fixture,haswell_backing_capture=args.haswell_backing_capture,intel_dma_capture=args.intel_dma_capture,intel_cache_capture=args.intel_cache_capture,intel_window_capture=args.intel_window_capture,haswell_firmware_capture=args.haswell_firmware_capture,haswell_tilectl=args.haswell_tilectl,haswell_linux_fences=args.haswell_linux_fences,haswell_cache_context=args.haswell_cache_context,intel_handoff_capture=args.intel_handoff_capture,intel_gt_preflight_capture=args.intel_gt_preflight_capture,intel_gt_firmware_capture=args.intel_gt_firmware_capture,intel_memory_capture=args.intel_memory_capture,intel_memory_fixture=args.intel_memory_fixture,intel_held_reset=args.intel_held_reset,intel_held_interval=args.intel_held_interval,intel_rehold=args.intel_rehold,intel_joint=args.intel_joint,intel_gpu_hold=args.intel_gpu_hold,intel_hda_shutdown=args.intel_hda_shutdown,intel_gt_bootstrap=args.intel_gt_bootstrap,intel_ring_entry=args.intel_ring_entry,intel_ring_reset=args.intel_ring_reset,intel_entry_requester=args.intel_entry_requester,intel_nonzero_reset=args.intel_nonzero_reset,intel_nonzero_source=args.intel_nonzero_source,intel_startup_source=args.intel_startup_source,intel_startup_buffers=args.intel_startup_buffers,intel_command_ownership=args.intel_command_ownership,intel_command_memory=args.intel_command_memory,intel_ggtt_invalidate=args.intel_ggtt_invalidate,intel_vtd_drain=args.intel_vtd_drain,intel_source_audit=args.intel_source_audit,intel_source_engines=args.intel_source_engines,intel_source_requester=args.intel_source_requester,intel_startup_transfer=args.intel_startup_transfer,intel_ring_transition=args.intel_ring_transition,intel_joint_admit=args.intel_joint_admit,intel_held_requester=args.intel_held_requester,intel_requester=args.intel_requester,intel_engine_prepare=args.intel_engine_prepare,intel_takeover_preflight=args.intel_takeover_preflight,intel_bcs_shutdown_trial=args.intel_bcs_shutdown_trial,intel_shutdown_trial=args.intel_shutdown_trial,intel_bcs_reset_trial=args.intel_bcs_reset_trial,intel_reset_ready_trial=args.intel_reset_ready_trial,intel_completion_audit=args.intel_completion_audit,intel_reader_audit=args.intel_reader_audit,intel_hda_lease_trial=args.intel_hda_lease_trial,intel_hda_owner_trial=args.intel_hda_owner_trial,intel_hda_capture=args.intel_hda_capture,intel_blitter_trial=args.intel_blitter_trial,intel_engine_capture=args.intel_engine_capture,intel_wake_trial=args.intel_wake_trial,haswell_alias_context=args.haswell_alias_context,haswell_alias_preinit=args.haswell_alias_preinit,haswell_ecam_boot=args.haswell_ecam_boot,haswell_window=args.haswell_window,haswell_read_qualification=args.haswell_read_qualification,haswell_register_sample=args.haswell_register_sample,audio_listen=args.audio_listen, desktop_capture_write_timing=args.capture_write_timing)
        else:
            install(args.release, keep_previous=args.keep_previous)
    except (OSError, ValueError, KeyError, RuntimeError, subprocess.CalledProcessError) as error:
        parser.exit(1, f"hardware-boot: {error}\n")


if __name__ == "__main__":
    main()
