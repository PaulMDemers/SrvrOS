#!/usr/bin/env python3
"""Exercise the staged GRUB -> Limine -> kernel path on a disposable QEMU ESP."""
import argparse
import air_efi_trace
import sys
from contextlib import ExitStack
import shutil
import json
import binascii
import re
from pathlib import Path
import socket
import struct
import subprocess
import tempfile
import time
import uuid

import hardware_boot as boot
from intel_gt_bootstrap import AUX_TOKEN, FLUSH_TOKEN, PRIMARY_TOKEN, RANGE_TOKEN
from mk_usb_image import Fat32Builder, ESP_TYPE, gpt_entry, gpt_header
from uefi_usb_smoke import default_ovmf_path, qmp_command, send_qmp_text, send_qmp_key, has_fatal_exception


HFW_PROFILES=tuple(f"ram-usb-v{i}-hfw-" for i in range(1,9))

def verify_http5_absent_radio(log):
    """Expected VM absence retires unused owners, without a receiver handoff."""
    from wifi_http5_log import WORKLOAD_KEYS, RX_HANDOFF_KEYS
    from http_dhcp_log import PREFIX as DHCP_PREFIX, KEYS as DHCP_KEYS
    text=log.decode('utf-8') if isinstance(log,bytes) else log
    lines=text.splitlines()
    prepare='wifi-http5-prepare: prepared=1 retained=1'
    bridge='wifi-http5-bridge: version=1 prepared=1 capture_attempted=0 callback_attempted=0 quiescent=1 child_retired=1 worker_finished=1 retained=1'
    assert lines.count(prepare)==lines.count(bridge)==1
    rows=[x for x in lines if x.startswith('wifi-http5-workload: ')]
    handoff=[x for x in lines if x.startswith('wifi-http5-rx-handoff: ')]
    diagnostic=[x for x in lines if x.startswith(DHCP_PREFIX+': ')]
    family=[x for x in lines if x.startswith('wifi-http5')]
    assert len(rows)==1 and len(handoff)<=1 and len(diagnostic)==1
    assert family==[prepare,bridge]+handoff+diagnostic+rows, 'unknown, held, duplicate or reordered HTTP absence receipt'
    def exact(row,prefix,keys):
        assert row.startswith(prefix+': ')
        pairs=[x.split('=',1) for x in row[len(prefix)+2:].split()]
        assert all(len(x)==2 and re.fullmatch(r'0|[1-9][0-9]*',x[1]) for x in pairs)
        assert [x[0] for x in pairs]==keys.split()
        values={k:int(v) for k,v in pairs}
        assert all(0<=v<2**64 for v in values.values())
        assert row==prefix+': '+' '.join(k+'='+str(values[k]) for k in keys.split())
        return values
    assert exact(diagnostic[0],DHCP_PREFIX,DHCP_KEYS)==dict.fromkeys(DHCP_KEYS.split(),0), 'absent radio must not attempt DHCP'
    fields=exact(rows[0],'wifi-http5-workload',WORKLOAD_KEYS)
    required=dict(version=2,complete=0,phase=2,reason=15,prepared=1,worker_allocated=1,
        attempted=0,dhcp=0,retries=0,dns=0,route=0,handoff=0,go=0,child_status=137,
        child_observed=1,child_reaped=1,child_retired=1,tcp_empty=0,provider_drained=0,
        receiver_closed=0,worker_finished=1,quiescent=1,refs_scrubbed=1,
        test_override=0,request_bytes=4159,body_bytes=3072,body_eof=0,
        bootstrap_polls=0,worker_polls=0,worker_turns=0,supervisor_turns=0,elapsed_us=0,retained=0)
    assert fields==required
    if handoff:
        h=exact(handoff[0],'wifi-http5-rx-handoff',RX_HANDOFF_KEYS)
        assert h=={k:int(k in ('version','retained')) for k in RX_HANDOFF_KEYS.split()}

def verify_early5_absent_radio(log,*,require_logger_parked=True):
    """The early queue must remain unattempted when the VM has no adapter."""
    from wifi_early5_observation import observe
    text=log.decode('utf-8') if isinstance(log,bytes) else log
    r=observe(text)
    assert r.get('boot_requested') and r.get('owner_observation_absent') and not r['present']
    assert 'srvros.wifi-early5=1' in text and 'srvros.startup-journal=1' in text
    if 'srvros.wifi-early5-timing=' in text:
        from wifi_rx_compare5_log import observe as compare
        modes=re.findall(r'\bsrvros.wifi-early5-timing=(early|late)\b',text)
        assert modes and len(set(modes))==1
        assert type(require_logger_parked) is bool
        if require_logger_parked:
            observation=compare(text,arm=modes[0])
            assert observation['logger_parked'] and observation['owner_observation_absent']
        else:
            # Explicit workspace/logger refusal: no owner is entered. This
            # recovery fixture cannot grant matched-logging acceptance.
            rows=[l for l in text.splitlines() if l.lstrip().startswith('wifi-rx-compare5')]
            assert rows==[f'wifi-rx-compare5-log: version=1 parked=0 periodic=0 before_mac={int(modes[0]=="early")}']
    assert not any(s.startswith(('wifi-cal5','wifi-reconnect5','wifi-http5','wifi-stack5:','wifi-stream5-plan:')) for s in text.splitlines()), 'absent early radio entered an owner'

def verify_reconnect5_absent_radio(log):
    """The staged guest has no adapter; two-generation work must be unused."""
    text=log.decode('utf-8') if isinstance(log,bytes) else log
    expected='wifi-reconnect5-final: version=1 complete=0 connections=0 parent_restored=0 provider_retired=0 retained_contexts=2 backend_retired=0'
    rows=[line for line in text.splitlines() if line.startswith('wifi-reconnect5')]
    assert rows==['wifi-reconnect5-boot: net_init_deferred=1 worker_deferred=1',expected], 'unexpected/duplicate/missing reconnect refusal'
    assert not any(line.startswith(('wifi-http5','wifi-stack5:','wifi-stack5-final:','wifi-stream5-plan:')) for line in text.splitlines()), 'absent reconnect must not prepare HTTP or enter a legacy native owner'
    assert 'srvros.wifi-reconnect5=1' in text and 'srvros.wifi-http5=1' not in text


def verify_http_reconnect5_absent_radio(log,*,require_prepare=True):
    """Unused reservation or legacy closed owner; never physical acceptance.

    require_prepare retains its historical API name: late preparation requires
    an early reservation here, and must allocate no child without an adapter.
    """
    from wifi_http_reconnect5_log import BOOT
    assert type(require_prepare) is bool
    text=log.decode('utf-8') if isinstance(log,bytes) else log
    lines=text.splitlines();rows=[s for s in lines if s.startswith(('wifi-http-reconnect5','wifi-http-reservation5'))]
    final='wifi-http-reconnect5-final: version=1 complete=0 connections=0 parent_restored=0 provider_retired=0 retained_contexts=2 backend_retired=0'
    prepare='wifi-http-reconnect5-prepare: version=1 generation=1 prepared=1 retained=1'
    abort='wifi-http-reconnect5-abort: version=1 generation=1 attempted=0 quiescent=1 child_retired=1 worker_allocated=1 worker_finished=1 retained=1'
    reserve='wifi-http-reservation5: version=1 reserved=1 retained=1'
    expected=[BOOT,reserve,final] if reserve in rows else [BOOT,prepare,abort,final] if prepare in rows else [BOOT,final]
    assert rows==expected and (not require_prepare or reserve in rows or prepare in rows),'unused HTTP reconnect reservation/owners invalid'
    assert not any(s.startswith(('wifi-http5','wifi-stack5:','wifi-stack5-final:','wifi-stream5-plan:','wifi-reconnect5','wifi-dhcp-radio5','wifi-packet5','wifi-encrypted5')) for s in lines),'absent HTTP reconnect entered live/foreign owner'
    assert 'srvros.wifi-reconnect5-http=1' in text and 'srvros.startup-journal=1' in text and 'srvros.wifi-http5=1' not in text


def shared_receipt(text):
    flush = FLUSH_TOKEN in text
    aux = flush or AUX_TOKEN in text
    primary = aux or PRIMARY_TOKEN in text
    if primary or RANGE_TOKEN in text:
        from intel_gt_bootstrap import historical_view
        return historical_view(text, practical=True, memory=True, range_check=True,
                               primary=primary, aux=aux, flush=flush)
    if "srvros.intel-ring=gt-bootstrap-v1" in text or "srvros.intel-ring=gt-bootstrap-seconds-v1" in text or "srvros.intel-ring=gt-bootstrap-practical-v1" in text or "srvros.intel-ring=gt-bootstrap-memory-v1" in text or "srvros.intel-ring=gt-bootstrap-arena-v1" in text or "srvros.intel-ring=gt-bootstrap-context-v1" in text:
        from intel_gt_bootstrap import historical_view
        return historical_view(text,seconds="srvros.intel-ring=gt-bootstrap-seconds-v1" in text,practical=any(t in text for t in ("srvros.intel-ring=gt-bootstrap-practical-v1","srvros.intel-ring=gt-bootstrap-memory-v1","srvros.intel-ring=gt-bootstrap-arena-v1","srvros.intel-ring=gt-bootstrap-context-v1")),memory=any(t in text for t in ("srvros.intel-ring=gt-bootstrap-memory-v1","srvros.intel-ring=gt-bootstrap-arena-v1","srvros.intel-ring=gt-bootstrap-context-v1")),arena=any(t in text for t in ("srvros.intel-ring=gt-bootstrap-arena-v1","srvros.intel-ring=gt-bootstrap-context-v1")),context="srvros.intel-ring=gt-bootstrap-context-v1" in text)
    if 'srvros.intel-ring=vtd-drain-v1' in text:
        from intel_vtd_native import drain_shared_view
        return drain_shared_view(text)
    if 'srvros.intel-ring=source-audit-v1' in text:
        from intel_source_audit import shared_view
        return shared_view(text)
    if 'srvros.intel-ring=source-engines-v1' in text:
        from intel_source_engines import shared_view
        return shared_view(text)
    if 'srvros.intel-ring=source-requester-v1' in text:
        from intel_source_requester import shared_view
        return shared_view(text)
    if 'srvros.intel-ring=startup-transfer-v1' in text:
        from intel_startup_transfer import shared_view
        return shared_view(text)
    if 'srvros.intel-ring=startup-buffers-v1' in text:
        from intel_startup_buffers import buffers_view
        return buffers_view(text)
    return text

def make_disk(path, loader, source, release, extra_files=None, *, ubuntu_grub=None, grub_cfg=None, progress=None, efi_fault=None):
    # Same paths and filesystem UUID search as the host entry; only the UUID differs.
    size = 384 * 1024 * 1024
    first, sectors = 2048, size // 512
    last = first + sectors - 1
    backup = last + 2048
    fat = Fat32Builder(size, first)
    efi = fat.add_dir(fat.root_cluster, "EFI")
    fallback = fat.add_dir(efi, "BOOT")
    fat.add_file(fallback, "BOOTX64.EFI", loader.read_bytes())
    if ubuntu_grub is not None:
        fat.add_file(fallback, "grubx64.efi", ubuntu_grub.read_bytes())
        # The signed Ubuntu image can resolve its prefix relative to shim
        # or through its vendor directory, depending on its build.
        ubuntu = fat.add_dir(efi, "ubuntu")
        for directory in (ubuntu, fallback):
            fat.add_file(directory, "grub.cfg", grub_cfg.read_bytes())
    srvros = fat.add_dir(efi, "srvros")
    for name, data in (progress or {}).items():
        fat.add_file(srvros, name, data)
    payload = fat.add_dir(srvros, release)
    loader_dir = fat.add_dir(payload, "loader")
    for name in json.loads((source / "manifest.json").read_text())["sha256"]:
        if efi_fault == "missing-helper" and name in (boot.AIR_HANDOFF, boot.AIR_PEER):
            continue
        parent = loader_dir if name.startswith("loader/") else payload
        data = (source / name).read_bytes()
        if efi_fault in ("missing-acpi", "missing-acpi-vector") and name == boot.AIR_HANDOFF:
            if efi_fault == "missing-acpi-vector":
                data = (boot.ROOT / "build/tests/air-efi-vector.efi").read_bytes()
            protocol = uuid.UUID("ffe06bdd-6107-46a6-7bb2-5a9c7ec5275c").bytes_le
            if data.count(protocol) != 1:
                raise ValueError("Cannot uniquely substitute the fixture protocol")
            data = data.replace(protocol, uuid.UUID("aa15eb00-b616-4f0a-9b41-faffaffac0dd").bytes_le)
        fat.add_file(parent, Path(name).name, data)
    for name, data in (extra_files or {}).items():
        fat.add_file(fat.root_cluster, name, data)
    entries = bytearray(128 * 128)
    entries[:128] = gpt_entry(ESP_TYPE, uuid.uuid4(), first, last, "SrvrOS test ESP")
    crc, guid = binascii.crc32(entries) & 0xffffffff, uuid.uuid4()
    mbr = bytearray(512)
    mbr[446:462] = struct.pack("<B3sB3sII", 0, b"\x00\x02\x00", 0xee, b"\xff\xff\xff", 1, backup)
    mbr[510:512] = b"\x55\xaa"
    with path.open("wb") as stream:
        stream.truncate((backup + 1) * 512)
        stream.write(mbr)
        stream.write(gpt_header(1, backup, 34, backup - 33, 2, 128, crc, guid))
        stream.write(entries)
        stream.seek(first * 512)
        stream.write(fat.build())
        stream.seek((backup - 32) * 512)
        stream.write(entries)
        stream.seek(backup * 512)
        stream.write(gpt_header(backup, 1, 34, backup - 33, backup - 32, 128, crc, guid))


def retina_tabbed_settings(version, text):
    # Unified Home ships four Settings tabs in the unnamed VM workspace.
    # The Settings startup line can interleave with deskd's focus report.
    # Only choose click coordinates here. Still require each scale receipt.
    return (version.startswith("ram-usb-v1-retina-pro112-interactive-home-unified-desktop-")
            or "desktools: settings pages=4" in text)


def settings_refocused(text, pid):
    """A Text close can interrupt the serial focus line during its write."""
    marker = f"deskd: focused pid={pid} "
    if marker in text:
        return True
    lines = text.splitlines()
    for i, line in enumerate(lines):
        prefix, sep, detail = line.partition("app-timing: ")
        if not sep or not prefix or not marker.startswith(prefix):
            continue
        if not re.fullmatch(r"pid=\d+ role=2 window=1 stage=close-ack edge=event at_us=\d+ elapsed_us=0 lane=0", detail):
            continue
        continuation = None
        for j in range(i+1, min(len(lines), i+14)):
            if j == continuation:
                continue
            suffix = lines[j]
            # A canvas timing line can also split Text's job-detached notice.
            before, sep, timing = suffix.partition("app-timing: ")
            if (before and sep and j+1 < len(lines) and lines[j+1]
                    and before + lines[j+1] == "text-runtime: job-detached window=1"
                    and re.fullmatch(re.escape(detail.split()[0]) +
                                     r" role=2 window=1 stage=canvas-unmap edge=begin at_us=\d+ elapsed_us=0 lane=1", timing)):
                continuation = j+1
                continue
            # The canvas worker can itself interrupt the UI's dispose timing.
            # Skip a continuation only when both timing records reconstruct.
            outer, nested, inner = lines[j-1].rpartition("app-timing: ")
            if nested and outer.startswith("app-timing: "):
                owner = re.escape(detail.split()[0])
                if (re.fullmatch(owner + r" role=2 window=1 stage=canvas-unmap edge=(begin|end) at_us=\d+ elapsed_us=\d+ lane=1", inner)
                        and re.fullmatch("app-timing: " + owner + r" role=2 window=1 stage=window-dispose edge=end at_us=\d+ elapsed_us=\d+ lane=0", outer+suffix)):
                    continue
            if re.fullmatch(re.escape(marker) + r"window=1 identity=[1-9]\d*", prefix + suffix):
                return True
            if not re.fullmatch(r"(?:(?:app-timing: |text-runtime: |app-phase-sched: ).{1,512}|[0-9 ]*(?:lane|ane|ne|e)?=0)", suffix) or "deskd:" in suffix:
                break
    return False


def wait_for(log, predicate, process, seconds):
    deadline = time.monotonic() + seconds
    while time.monotonic() < deadline:
        text = log.read_text(errors="replace") if log.exists() else ""
        if predicate(text):
            return text
        if process.poll() is not None:
            raise RuntimeError(f"QEMU exited with {process.returncode}; see {log.parent}")
        time.sleep(0.2)
    raise RuntimeError(f"Timed out; see {log}")


def settings_closed(text):
    if "exited role=settings failure=0" in text:
        return True
    # The compositor can print its retirement message mid-write. Require
    # the same process to exit successfully before accepting that case.
    for match in re.finditer(r"deskd: retired pid=(\d+)\n", text):
        pid = match[1]
        if (f"deskd: child-exit pid={pid} status=0 " in text[match.end():] and
                "exited role=settings failure=0" in text[:match.start()] + text[match.end():]):
            return True
    return False


def workspace_preferences(ui, serial, process, logs, restored=False, expanded=False):
    """Use Settings beside the initial Help window; exercise the real USB writer."""
    def shortcut(keys):
        ui.call("human-monitor-command", {"command-line": "sendkey " + keys})
        time.sleep(.3)
    shortcut("meta_l-spc")
    for c in "settings new app": ui.key("spc" if c == " " else c)
    ui.key("ret")
    wait_for(serial, lambda s: "desktools: starting role=settings" in s, process, 30)
    time.sleep(1)
    # Help is slot 0; Settings is slot 1, content origin (57,132).
    pointer=[24,56]
    def click(x,y):
        ui.mouse(x-pointer[0],y-pointer[1]);pointer[:]=[x,y]
        ui.mouse(0,0,1);ui.mouse(0,0,0)
    if "settings pages=4" in serial.read_text(errors="replace"):
        click(535,164)  # Devices tab.
        if not restored:
            click(545,252)
        click(110,300)
    else:
        ui.mouse(613-24, 688-56)
        ui.mouse(0, 0, 1); ui.mouse(0, -80, 1); ui.mouse(0, 0, 0)
        shortcut("pgdn")
        pointer[:]=[613,608]
        if not restored:
            click(545,430-(94 if expanded else 0))
        click(110,478-(94 if expanded else 0))
    time.sleep(1)
    ui.call("screendump", {"filename": str(logs / ("workspace-settings-restored.ppm" if restored else "workspace-settings-saved.ppm"))})
    before=len(serial.read_text(errors="replace"))
    shortcut("ctrl-w")
    # Independent process logs can split the prefix ("desktools:"), while the
    # exit payload still identifies the exact role and successful result.
    wait_for(serial, lambda s: settings_closed(s[before:]), process, 30)


def workspace_preferences_bytes(header, acceleration):
    versions = {f"srvros-desktop-v{v}".encode(): v for v in (2, 3, 4, 8)}
    if header not in versions:
        raise ValueError("Unsupported desktop preferences version")
    version = versions[header]
    expected = header + (
        "\ntext_size=16\nutc_offset_minutes=0\nclock_flags=3\n"
        f"wallpaper=0\npointer_speed=5\npointer_acceleration={acceleration}\n"
    ).encode()
    if version >= 3:
        expected += b"disable_while_typing=0\n"
    if version >= 4:
        expected += b"tap_to_click=1\ntwo_finger_tap=1\n"
    if version == 8:
        expected += (b"theme_accent=0\nglass_level=1\ntheme_style=0\n"
                     b"display_scale=1\ndisplay_width=0\ndisplay_height=0\n"
                     b"cursor_icon=0\ncursor_scale=100\n")
    return expected


def verify_workspace(stick, volume, acceleration):
    from exfat_test_image import ExfatFixture, check_clean_image
    with stick.open("rb") as stream:
        stream.seek(2048*512);saved=stream.read(128*1024*1024)
    volume.write_bytes(saved);check_clean_image(volume)
    fixture=ExfatFixture(saved)
    actual=fixture.read("srvros-work/desktop.conf")
    expected=workspace_preferences_bytes(actual.split(b"\n", 1)[0], acceleration)
    assert actual==expected, (actual,expected)
    return fixture


def intel_stolen_vm_result(text,config_version):
    """Exact wire plus complete unsupported-device refusal, never native proof."""
    from intel_stolen_scanout import stolen_result
    if config_version.startswith('ram-usb-v16-intel-stolen-'):wire=15
    elif config_version.startswith('ram-usb-v15-intel-stolen-'):wire=14
    elif config_version.startswith('ram-usb-v14-intel-stolen-'):wire=13
    elif config_version.startswith('ram-usb-v13-intel-stolen-'):wire=12
    elif config_version.startswith('ram-usb-v12-intel-stolen-'):wire=11
    elif config_version.startswith('ram-usb-v11-intel-stolen-'):wire=10
    elif config_version.startswith('ram-usb-v10-intel-stolen-'):wire=9
    elif config_version.startswith('ram-usb-v9-intel-stolen-'):wire=8
    elif config_version.startswith('ram-usb-v8-intel-stolen-'):wire=7
    elif config_version.startswith('ram-usb-v7-intel-stolen-'):wire=6
    elif config_version.startswith('ram-usb-v6-intel-stolen-'):wire=5
    elif config_version.startswith('ram-usb-v5-intel-stolen-'):wire=4
    elif config_version.startswith('ram-usb-v4-intel-stolen-'):wire=4
    elif config_version.startswith('ram-usb-v3-intel-stolen-'):wire=3
    elif config_version.startswith('ram-usb-v2-intel-stolen-'):wire=2
    elif config_version.startswith('ram-usb-v1-intel-stolen-'):wire=1
    else:raise ValueError('not an exact stolen-census VM profile')
    if config_version.startswith(('ram-usb-v5-intel-stolen-','ram-usb-v6-intel-stolen-','ram-usb-v7-intel-stolen-','ram-usb-v8-intel-stolen-','ram-usb-v9-intel-stolen-','ram-usb-v10-intel-stolen-','ram-usb-v11-intel-stolen-','ram-usb-v12-intel-stolen-','ram-usb-v13-intel-stolen-','ram-usb-v14-intel-stolen-','ram-usb-v15-intel-stolen-','ram-usb-v16-intel-stolen-')):
        from intel_stolen_scanout import verify_stolen_preinit
        verify_stolen_preinit(shared_receipt(text))
    result=stolen_result(shared_receipt(text),native=True,required_version=wire)
    if not result or result['complete'] or any(result['summary'][k] for k in ('acquired','maps','retained')) or result['hardware_ownership']:
        raise ValueError('VM must refuse before native acquisition/mapping')
    return result


def intel_stolen_vm_progress(text,command):
    from intel_stolen_scanout import stolen_progress
    result=stolen_progress(text,command)
    if result['pending_operation']!='profile' or any(any(row[k] for k in ('held','mapped','maps','retired','phase')) for row in result['rows']):
        raise ValueError('VM progress must stop before unsupported native profile')
    return result


def intel_probe_profile(version):
    if version.startswith(boot.EDP_CONFIGS):
        return True
    return version.startswith(("ram-usb-v16-intel-stolen-","ram-usb-v15-intel-stolen-","ram-usb-v14-intel-stolen-","ram-usb-v13-intel-stolen-","ram-usb-v12-intel-stolen-","ram-usb-v11-intel-stolen-","ram-usb-v10-intel-stolen-","ram-usb-v9-intel-stolen-","ram-usb-v8-intel-stolen-","ram-usb-v7-intel-stolen-","ram-usb-v6-intel-stolen-","ram-usb-v5-intel-stolen-","ram-usb-v4-intel-stolen-","ram-usb-v3-intel-stolen-","ram-usb-v2-intel-stolen-","ram-usb-v1-intel-stolen-","ram-usb-v1-intel-gt-bootstrap-","ram-usb-v1-intel-command-ownership-","ram-usb-v1-intel-command-memory-","ram-usb-v1-intel-ggtt-invalidate-","ram-usb-v2-intel-ggtt-invalidate-","ram-usb-v3-intel-ggtt-invalidate-","ram-usb-v1-intel-vtd-drain-","ram-usb-v1-intel-source-audit-","ram-usb-v1-intel-source-engines-","ram-usb-v1-intel-source-requester-","ram-usb-v1-intel-startup-transfer-","ram-usb-v1-intel-startup-buffers-","ram-usb-v1-intel-startup-source-","ram-usb-v1-intel-nonzero-source-","ram-usb-v1-intel-nonzero-reset-","ram-usb-v1-intel-entry-requester-","ram-usb-v1-intel-ring-reset-","ram-usb-v1-intel-ring-entry-","ram-usb-v1-intel-ring-transition-","ram-usb-v1-intel-paired-shutdown-","ram-usb-v1-intel-gpu-hold-","ram-usb-v1-intel-joint-","ram-usb-v1-intel-rehold-","ram-usb-v1-intel-held-interval-","ram-usb-v1-intel-memory-","ram-usb-v1-intel-held-reset-","ram-usb-v1-intel-held-requester-","ram-usb-v1-intel-requester-","ram-usb-v1-intel-engine-prepare-","ram-usb-v1-intel-takeover-","ram-usb-v1-intel-bcs-shutdown-","ram-usb-v1-intel-shutdown-","ram-usb-v1-intel-bcs-reset-","ram-usb-v1-intel-reset-ready-","ram-usb-v1-intel-completion-","ram-usb-v1-intel-readers-","ram-usb-v1-intel-hda-lease-","ram-usb-v1-intel-hda-owner-","ram-usb-v1-intel-hda-","ram-usb-v1-intel-blitter-","ram-usb-v1-intel-engines-","ram-usb-v1-intel-wake-","ram-usb-v1-intel-gt-firmware-","ram-usb-v1-intel-gt-preflight-","ram-usb-v1-intel-handoff-","ram-usb-v1-intel-window-","ram-usb-v1-intel-cache-","ram-usb-v1-intel-dma-","ram-usb-v1-intel-display-","ram-usb-v1-intel-backing-","ram-usb-v1-intel-lifetime-","ram-usb-v2-intel-lifetime-fixture-"))


def intel_probe_cpu_args(version):
    # Keep the existing cache-observation CPU fixture selection independent of
    # native GPU admission; ordinary/battery VMs retain their default CPU.
    if version.startswith(boot.EDP_CONFIGS):
        return ['-cpu', 'Broadwell']
    return ['-cpu','Broadwell'] if version.startswith(('ram-usb-v16-intel-stolen-','ram-usb-v15-intel-stolen-','ram-usb-v14-intel-stolen-','ram-usb-v13-intel-stolen-','ram-usb-v12-intel-stolen-','ram-usb-v11-intel-stolen-','ram-usb-v10-intel-stolen-','ram-usb-v9-intel-stolen-','ram-usb-v7-intel-stolen-','ram-usb-v8-intel-stolen-','ram-usb-v6-intel-stolen-','ram-usb-v5-intel-stolen-','ram-usb-v4-intel-stolen-','ram-usb-v3-intel-stolen-','ram-usb-v2-intel-stolen-','ram-usb-v1-intel-stolen-','ram-usb-v1-intel-gt-bootstrap-','ram-usb-v1-intel-command-ownership-','ram-usb-v1-intel-command-memory-', 'ram-usb-v1-intel-ggtt-invalidate-', 'ram-usb-v2-intel-ggtt-invalidate-', 'ram-usb-v3-intel-ggtt-invalidate-', 'ram-usb-v1-intel-vtd-drain-', 'ram-usb-v1-intel-source-audit-', 'ram-usb-v1-intel-source-engines-', 'ram-usb-v1-intel-source-requester-', 'ram-usb-v1-intel-startup-transfer-', 'ram-usb-v1-intel-startup-buffers-', 'ram-usb-v1-intel-startup-source-', 'ram-usb-v1-intel-nonzero-source-', 'ram-usb-v1-intel-nonzero-reset-', 'ram-usb-v1-intel-entry-requester-', 'ram-usb-v1-intel-ring-reset-', 'ram-usb-v1-intel-ring-entry-', 'ram-usb-v1-intel-ring-transition-', 'ram-usb-v1-intel-paired-shutdown-', 'ram-usb-v1-intel-gpu-hold-', 'ram-usb-v1-intel-joint-', 'ram-usb-v1-intel-rehold-', 'ram-usb-v1-intel-held-interval-', 'ram-usb-v1-intel-memory-', 'ram-usb-v1-intel-held-reset-', 'ram-usb-v1-intel-held-requester-', 'ram-usb-v1-intel-requester-', 'ram-usb-v1-intel-engine-prepare-', 'ram-usb-v1-intel-takeover-', 'ram-usb-v1-intel-bcs-shutdown-', 'ram-usb-v1-intel-shutdown-', 'ram-usb-v1-intel-bcs-reset-', 'ram-usb-v1-intel-reset-ready-', 'ram-usb-v1-intel-completion-', 'ram-usb-v1-intel-readers-', 'ram-usb-v1-intel-hda-lease-', 'ram-usb-v1-intel-hda-owner-', 'ram-usb-v1-intel-hda-', 'ram-usb-v1-intel-blitter-', 'ram-usb-v1-intel-engines-', 'ram-usb-v1-intel-wake-', 'ram-usb-v1-intel-gt-firmware-', 'ram-usb-v1-intel-gt-preflight-', 'ram-usb-v1-intel-handoff-', 'ram-usb-v1-intel-window-', 'ram-usb-v1-intel-cache-')) else []


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--ap-c3-sim",action="store_true",help="VM-only coordination rehearsal; no C3 or residency MSRs")
    parser.add_argument("--ap-cpus",type=int,choices=(1,2,4,6),default=4)
    parser.add_argument("--ap-inject",choices=("rtc-missing","missing","fault","c3-missing","c3-early","c3-fault"))
    parser.add_argument("--efi-probe-fault", choices=("missing-helper", "missing-acpi", "missing-acpi-vector"), help="exercise boot handoff variants only in the disposable VM image")
    parser.add_argument("--ubuntu-efi", type=Path, help="boot this Ubuntu shimx64.efi and grubx64.efi pair in OVMF")
    parser.add_argument("--boot-wait", type=float, default=180)
    parser.add_argument("--release", help="verify this exact staged release; do not read or change latest")
    parser.add_argument("--output-dir", type=Path, help="empty directory for this VM's evidence (default build/review)")
    parser.add_argument("--qemu", default="qemu-system-x86_64")
    parser.add_argument("--desktop-check", action="store_true")
    parser.add_argument("--retina-fractional", action="store_true", help="Rehearse fractional scaling on the Retina fixed framebuffer")
    parser.add_argument("--retina-missing-workspace", "--sound-missing-workspace", action="store_true", help="Rehearse attended Retina or Sound trial return without the USB workspace")
    parser.add_argument("--desktop-no-headroom", action="store_true", help="Verify safe desktop refusal at the exFAT file-slot limit")
    parser.add_argument("--audio-check", action="store_true", help="Add HDA to the exact staged desktop and validate a captured test tone and bundled WAV playback")
    parser.add_argument("--sound-bar-check", action="store_true", help="Exercise top-bar volume and mute on the scaled analog audio desktop")
    parser.add_argument("--audio-codec-timer", choices=("on","off"), default="off", help="QEMU codec timing; callback mode avoids host-load capture drops")
    parser.add_argument("--workspace-table", choices=("mbr", "gpt"), default="mbr")
    parser.add_argument("--keyboard-timeout", action="store_true", help="send no keys and verify the guided trial deadline")
    parser.add_argument("--keyboard-fail", action="store_true", help="inject wrong keys before correct keys in the guided typing rehearsal")
    parser.add_argument("--probe-check", action="store_true")
    parser.add_argument("--air61-sustained-drag", action="store_true",
                        help="Exercise Home logging across a long drag and idle period")
    parser.add_argument("--probe-missing-workspace", action="store_true")
    parser.add_argument("--probe-no-framebuffer", action="store_true",
                        help="Remove QEMU's display adapter and verify the Intel capture's serial and USB recovery path")
    parser.add_argument("--probe-network", action="store_true", help="Attach ECM to v26 idle capture and require bounded network-worker activity")
    parser.add_argument("--console-check", action="store_true")
    ehci_modes = parser.add_mutually_exclusive_group()
    ehci_modes.add_argument("--ehci-probe", action="store_true", help="Probe two EHCI controllers without USB input or DMA schedules")
    ehci_modes.add_argument("--ehci-enumerate", action="store_true", help="Enumerate high-speed devices using the EHCI control schedule")
    ehci_modes.add_argument("--ehci-hub", action="store_true", help="Enumerate a synthetic high-speed hub over USB redirection")
    ehci_modes.add_argument("--ehci-split", action="store_true", help="Rehearse split-mode boot with high-speed devices")
    parser.add_argument("--kernel-check", action="store_true")
    parser.add_argument("--responsiveness-check", action="store_true")
    parser.add_argument("--ovmf", default=default_ovmf_path())
    args = parser.parse_args()
    logs = args.output_dir.resolve() if args.output_dir is not None else boot.ROOT / "build/review"
    if args.output_dir is not None and logs.exists() and any(logs.iterdir()):
        parser.error("--output-dir must be empty; preserve previous VM evidence")
    logs.mkdir(parents=True, exist_ok=True)
    ehci_hub = args.ehci_hub or args.ehci_split
    ehci_enumerate = args.ehci_enumerate or ehci_hub
    ehci_mode = "enumerate" if ehci_enumerate else "probe" if args.ehci_probe else None
    if args.ehci_split:
        ehci_mode = "split"
    log_prefix = "hardware-grub"
    if ehci_mode:
        log_prefix += "-ehci"
        if ehci_enumerate:
            log_prefix += f"-{'hub' if args.ehci_hub else ehci_mode}"
    if ehci_mode:
        (logs / f"{log_prefix}-result.json").unlink(missing_ok=True)
    else:
        (logs/"hardware-grub-result.json").unlink(missing_ok=True)
        (logs/"hardware-grub-pcm.json").unlink(missing_ok=True)
    release = args.release if args.release is not None else (boot.STAGE / "latest").read_text().strip()
    if not boot.RELEASE_RE.fullmatch(release):
        parser.error("Invalid staged release")
    source = boot.STAGE / release
    manifest=boot.verify(source, release)
    if ehci_mode and (manifest["config_version"] != boot.CONFIG_VERSION or
            args.console_check or args.kernel_check or args.responsiveness_check):
        parser.error("EHCI rehearsals require a plain console stage without keyboard checks")
    desktop=boot.DESKTOP_RE.fullmatch(manifest.get("config_version", ""))
    if bool(desktop) != args.desktop_check:
        parser.error("Native desktop stages require --desktop-check; other stages cannot use it")
    pro_home = manifest["config_version"].startswith("ram-usb-v1-pro121-home-")
    if pro_home and args.desktop_no_headroom:
        parser.error("Pro Home requires a writable workspace for the monitor rehearsal")
    retina_desktop = bool(desktop and manifest["config_version"].startswith("ram-usb-v1-retina-"))
    sound_trial = bool(desktop and manifest["config_version"].startswith("ram-usb-v1-sound-"))
    desktop_auto_return = retina_desktop or sound_trial
    retina_screenshot = retina_desktop and manifest["config_version"].startswith("ram-usb-v1-retina-shot-")
    if args.retina_fractional and (not retina_desktop or args.retina_missing_workspace or retina_screenshot):
        parser.error("--retina-fractional requires the Retina desktop trial with a workspace")
    if args.retina_missing_workspace and (not desktop_auto_return or args.desktop_no_headroom):
        parser.error("Missing-workspace rehearsal requires the Retina or Sound desktop trial")
    if retina_desktop:
        assert "srvros.desktop-scale=" not in (source / "limine.conf").read_text()
    if manifest.get("config_version", "").startswith(("ram-usb-v54-","ram-usb-v55-","ram-usb-v70-","ram-usb-v71-")):
        parser.error("Ordinary battery sessions use battery_home_desktop_smoke.py --boot-session --case profile-refusal --stage " + release + (" --air61 --services" if manifest["config_version"].startswith("ram-usb-v71-") else " --services" if manifest["config_version"].startswith("ram-usb-v55-") else " --air61" if manifest["config_version"].startswith("ram-usb-v70-") else ""))
    basic_desktop=bool(desktop and manifest["config_version"].startswith("ram-usb-v53-"))
    if args.desktop_no_headroom and (not desktop or basic_desktop or desktop_auto_return or args.audio_check):
        parser.error("--desktop-no-headroom requires an ordinary desktop stage without audio checking")
    session_run="0123456789abcdef"
    air61_session = boot.AIR61_HOME_RE.fullmatch(manifest.get("config_version", ""))
    if args.air61_sustained_drag and (not air61_session or args.probe_missing_workspace):
        parser.error("--air61-sustained-drag requires Air6,1 Home with its workspace")
    probe=air61_session or boot.LAPTOP_PROBE_RE.fullmatch(manifest.get("config_version", ""))
    if bool(probe) != args.probe_check or (args.probe_missing_workspace and not probe):
        parser.error("Automatic laptop probe stages require --probe-check")
    if args.audio_check and (not desktop or not (sound_trial or manifest["config_version"].startswith(("ram-usb-v21-", "ram-usb-v22-", "ram-usb-v58-", "ram-usb-v59-", "ram-usb-v31-", "ram-usb-v36-", "ram-usb-v37-", "ram-usb-v57-")))):
        parser.error("--audio-check requires an audio-enabled desktop stage")
    if args.sound_bar_check and (not args.audio_check or not (sound_trial or manifest["config_version"].startswith("ram-usb-v31-"))):
        parser.error("--sound-bar-check requires the scaled analog audio stage")
    if sound_trial and not (args.retina_missing_workspace or args.sound_bar_check):
        parser.error("The Sound trial requires --audio-check --sound-bar-check or --sound-missing-workspace")
    keyboard_capture=bool(probe and manifest["config_version"].startswith(("ram-usb-v27-","ram-usb-v28-")))
    if args.keyboard_fail and args.keyboard_timeout: parser.error("choose wrong input or timeout")
    keyboard_retry=bool(probe and manifest["config_version"].startswith("ram-usb-v28-"))
    keyboard_negative=args.keyboard_timeout or (args.keyboard_fail and not keyboard_retry)
    if keyboard_negative and not keyboard_capture: parser.error("--keyboard-fail requires keyboard capture")
    wifi_firmware=bool(probe and manifest["config_version"].startswith(("ram-usb-wifi-fw-v1-","ram-usb-wifi-fw-v2-","ram-usb-wifi-fw-v3-","ram-usb-wifi-fw-v4-","ram-usb-wifi-fw-v5-","ram-usb-wifi-fw-v6-","ram-usb-wifi-fw-v7-","ram-usb-wifi-fw-v8-","ram-usb-wifi-fw-v9-","ram-usb-wifi-fw-v10-","ram-usb-wifi-fw-v11-","ram-usb-wifi-fw-v12-","ram-usb-wifi-fw-v13-","ram-usb-wifi-fw-v14-","ram-usb-wifi-fw-v15-","ram-usb-wifi-fw-v16-","ram-usb-wifi-fw-v17-","ram-usb-wifi-fw-v18-","ram-usb-wifi-fw-v19-","ram-usb-wifi-fw-v20-","ram-usb-wifi-fw-v21-","ram-usb-wifi-fw-v22-","ram-usb-wifi-fw-v23-","ram-usb-wifi-fw-v24-","ram-usb-wifi-fw-v25-","ram-usb-wifi-fw-v26-","ram-usb-wifi-fw-v27-","ram-usb-wifi-fw-v28-","ram-usb-wifi-fw-v29-","ram-usb-wifi-fw-v30-","ram-usb-wifi-fw-v31-","ram-usb-wifi-fw-v32-","ram-usb-wifi-fw-v33-","ram-usb-wifi-fw-v34-","ram-usb-wifi-fw-v35-","ram-usb-wifi-fw-v36-","ram-usb-wifi-fw-v37-","ram-usb-wifi-fw-v38-","ram-usb-wifi-fw-v39-","ram-usb-wifi-fw-v40-","ram-usb-wifi-fw-v41-","ram-usb-wifi-fw-v42-","ram-usb-wifi-fw-v43-","ram-usb-wifi-fw-v44-","ram-usb-wifi-fw-v45-","ram-usb-wifi-fw-v46-","ram-usb-wifi-fw-v47-","ram-usb-wifi-fw-v48-","ram-usb-wifi-fw-v49-","ram-usb-wifi-fw-v50-","ram-usb-wifi-fw-v51-","ram-usb-wifi-fw-v52-","ram-usb-wifi-fw-v53-","ram-usb-wifi-fw-v54-","ram-usb-wifi-fw-v55-","ram-usb-wifi-fw-v56-","ram-usb-wifi-fw-v57-","ram-usb-wifi-fw-v58-","ram-usb-wifi-fw-v59-","ram-usb-wifi-fw-v60-","ram-usb-wifi-fw-v61-","ram-usb-wifi-fw-v62-","ram-usb-wifi-fw-v63-","ram-usb-wifi-fw-v64-","ram-usb-wifi-fw-v65-","ram-usb-wifi-fw-v66-","ram-usb-wifi-fw-v67-", "ram-usb-wifi-fw-v68-", "ram-usb-wifi-fw-v69-", "ram-usb-wifi-fw-v70-", "ram-usb-wifi-fw-v71-","ram-usb-wifi-fw-v72-","ram-usb-wifi-fw-v73-","ram-usb-wifi-fw-v74-","ram-usb-wifi-fw-v75-","ram-usb-wifi-fw-v76-","ram-usb-wifi-fw-v77-","ram-usb-wifi-fw-v78-","ram-usb-wifi-fw-v79-","ram-usb-wifi-fw-v80-","ram-usb-wifi-fw-v81-","ram-usb-wifi-fw-v82-","ram-usb-wifi-fw-v83-","ram-usb-wifi-fw-v84-","ram-usb-wifi-fw-v85-","ram-usb-wifi-fw-v86-","ram-usb-wifi-fw-v87-","ram-usb-wifi-fw-v88-","ram-usb-wifi-fw-v89-","ram-usb-wifi-fw-v90-","ram-usb-wifi-fw-v91-","ram-usb-wifi-fw-v92-","ram-usb-wifi-fw-v93-","ram-usb-wifi-fw-v94-","ram-usb-wifi-fw-v95-","ram-usb-wifi-fw-v96-","ram-usb-wifi-fw-v97-","ram-usb-wifi-fw-v98-","ram-usb-wifi-fw-v99-","ram-usb-wifi-fw-v100-","ram-usb-wifi-fw-v101-","ram-usb-wifi-fw-v102-","ram-usb-wifi-fw-v116-","ram-usb-wifi-fw-v117-","ram-usb-wifi-fw-v118-","ram-usb-wifi-fw-v119-","ram-usb-wifi-fw-v120-","ram-usb-wifi-fw-v121-","ram-usb-wifi-fw-v122-","ram-usb-wifi-fw-v123-","ram-usb-wifi-fw-v124-","ram-usb-wifi-fw-v125-","ram-usb-wifi-fw-v126-","ram-usb-wifi-fw-v127-","ram-usb-wifi-fw-v128-","ram-usb-wifi-fw-v129-","ram-usb-wifi-fw-v130-","ram-usb-wifi-fw-v131-","ram-usb-wifi-fw-v132-","ram-usb-wifi-fw-v133-","ram-usb-wifi-fw-v134-","ram-usb-wifi-fw-v135-","ram-usb-wifi-fw-v136-","ram-usb-wifi-fw-v137-","ram-usb-wifi-fw-v138-","ram-usb-wifi-fw-v139-","ram-usb-wifi-fw-v140-","ram-usb-wifi-fw-v142-","ram-usb-wifi-fw-v143-","ram-usb-wifi-fw-v147-","ram-usb-wifi-fw-v148-","ram-usb-wifi-fw-v149-")))
    wifi_ui_capture=bool(probe and manifest["config_version"].startswith(("ram-usb-wifi-fw-v103-","ram-usb-wifi-fw-v104-","ram-usb-wifi-fw-v105-","ram-usb-wifi-fw-v106-","ram-usb-wifi-fw-v107-")))
    wifi_5ghz_prereq=bool(probe and manifest["config_version"].startswith(("ram-usb-wifi-fw-v108-","ram-usb-wifi-fw-v109-","ram-usb-wifi-fw-v110-","ram-usb-wifi-fw-v111-","ram-usb-wifi-fw-v112-","ram-usb-wifi-fw-v113-","ram-usb-wifi-fw-v114-","ram-usb-wifi-fw-v115-","ram-usb-wifi-fw-v116-","ram-usb-wifi-fw-v117-","ram-usb-wifi-fw-v118-","ram-usb-wifi-fw-v119-","ram-usb-wifi-fw-v120-","ram-usb-wifi-fw-v121-","ram-usb-wifi-fw-v122-","ram-usb-wifi-fw-v123-","ram-usb-wifi-fw-v124-","ram-usb-wifi-fw-v125-","ram-usb-wifi-fw-v126-","ram-usb-wifi-fw-v127-","ram-usb-wifi-fw-v128-","ram-usb-wifi-fw-v129-","ram-usb-wifi-fw-v130-","ram-usb-wifi-fw-v131-","ram-usb-wifi-fw-v132-","ram-usb-wifi-fw-v133-","ram-usb-wifi-fw-v134-","ram-usb-wifi-fw-v135-","ram-usb-wifi-fw-v136-","ram-usb-wifi-fw-v137-","ram-usb-wifi-fw-v138-","ram-usb-wifi-fw-v139-","ram-usb-wifi-fw-v140-","ram-usb-wifi-fw-v142-","ram-usb-wifi-fw-v143-","ram-usb-wifi-fw-v147-","ram-usb-wifi-fw-v148-","ram-usb-wifi-fw-v149-","ram-usb-wifi-fw-v150-","ram-usb-wifi-fw-v151-","ram-usb-wifi-fw-v152-","ram-usb-wifi-fw-v153-","ram-usb-wifi-fw-v154-","ram-usb-wifi-fw-v155-","ram-usb-wifi-fw-v156-","ram-usb-wifi-fw-v144-","ram-usb-wifi-fw-v145-","ram-usb-wifi-fw-v146-")))
    wifi_firmware=wifi_firmware or wifi_ui_capture or wifi_5ghz_prereq
    wifi_calibration=bool(probe and "srvros.capture=wifi-calibration" in (source/"limine.conf").read_text())
    rtl8822bu = manifest["config_version"].startswith("ram-usb-rtl8822bu-")
    rtl8188cu = manifest["config_version"].startswith(("ram-usb-rtl8188cu-v1-","ram-usb-rtl8188cu-v2-","ram-usb-rtl8188cu-v3-","ram-usb-rtl8188cu-v4-","ram-usb-rtl8188cu-v5-","ram-usb-rtl8188cu-v6-"))
    wifi_capture=wifi_firmware or wifi_calibration or bool(probe and manifest["config_version"].startswith("ram-usb-v39-"))
    wifi_nop5=bool(probe and manifest["config_version"].startswith("ram-usb-wifi-fw-v134-"))
    wifi_stream5=bool(probe and manifest["config_version"].startswith(("ram-usb-wifi-fw-v135-","ram-usb-wifi-fw-v136-","ram-usb-wifi-fw-v137-","ram-usb-wifi-fw-v138-","ram-usb-wifi-fw-v139-","ram-usb-wifi-fw-v140-","ram-usb-wifi-fw-v142-","ram-usb-wifi-fw-v143-","ram-usb-wifi-fw-v147-","ram-usb-wifi-fw-v148-","ram-usb-wifi-fw-v149-","ram-usb-wifi-fw-v150-","ram-usb-wifi-fw-v151-","ram-usb-wifi-fw-v152-","ram-usb-wifi-fw-v153-","ram-usb-wifi-fw-v154-","ram-usb-wifi-fw-v155-","ram-usb-wifi-fw-v156-")))
    wifi_stream5_dhcp=bool(probe and manifest["config_version"].startswith("ram-usb-wifi-fw-v136-"))
    wifi_stack5=bool(probe and manifest["config_version"].startswith(("ram-usb-wifi-fw-v137-","ram-usb-wifi-fw-v138-","ram-usb-wifi-fw-v139-","ram-usb-wifi-fw-v140-","ram-usb-wifi-fw-v142-","ram-usb-wifi-fw-v143-","ram-usb-wifi-fw-v147-","ram-usb-wifi-fw-v148-","ram-usb-wifi-fw-v149-","ram-usb-wifi-fw-v150-","ram-usb-wifi-fw-v151-","ram-usb-wifi-fw-v152-","ram-usb-wifi-fw-v153-","ram-usb-wifi-fw-v154-","ram-usb-wifi-fw-v155-","ram-usb-wifi-fw-v156-")))
    wifi_early5=bool(probe and manifest["config_version"].startswith(("ram-usb-wifi-fw-v144-","ram-usb-wifi-fw-v145-","ram-usb-wifi-fw-v146-")))
    wifi_http_reconnect5=bool(probe and manifest["config_version"].startswith(("ram-usb-wifi-fw-v143-","ram-usb-wifi-fw-v147-","ram-usb-wifi-fw-v148-","ram-usb-wifi-fw-v149-")))
    wifi_http5=bool(probe and manifest["config_version"].startswith("ram-usb-wifi-fw-v139-"))
    wifi_reconnect5=bool(probe and manifest["config_version"].startswith(("ram-usb-wifi-fw-v140-","ram-usb-wifi-fw-v142-","ram-usb-wifi-fw-v143-","ram-usb-wifi-fw-v147-","ram-usb-wifi-fw-v148-","ram-usb-wifi-fw-v149-")))
    wifi_desktop_owner=bool(probe and manifest["config_version"].startswith(("ram-usb-wifi-fw-v150-","ram-usb-wifi-fw-v151-","ram-usb-wifi-fw-v152-","ram-usb-wifi-fw-v153-","ram-usb-wifi-fw-v154-","ram-usb-wifi-fw-v155-","ram-usb-wifi-fw-v156-")))
    if wifi_stream5:
        config=(source/"limine.conf").read_text()
        commands=[line.split(":",1)[1].split() for line in config.splitlines() if line.strip().startswith("cmdline:")]
        assert len(commands)==1
        tokens=set(commands[0])
        if wifi_stack5:assert len(commands[0])==len(tokens),"duplicate stack5 token"
        assert {"srvros.wifi-stream5=1","srvros.wifi-eapol5=1"}<=tokens
        assert ("srvros.wifi-stream5-dhcp=1" in tokens)==wifi_stream5_dhcp
        assert ("srvros.wifi-stack5=1" in tokens)==wifi_stack5
        assert ("srvros.wifi-desktop-owner=1" in tokens)==wifi_desktop_owner
        if wifi_desktop_owner:assert "srvros.trackpad=gestures" in tokens
        assert ("srvros.wifi-desktop-reconnect=1" in tokens)==manifest["config_version"].startswith(("ram-usb-wifi-fw-v152-","ram-usb-wifi-fw-v156-"))
        assert ("srvros.wifi-desktop-auto-http=1" in tokens)==manifest["config_version"].startswith("ram-usb-wifi-fw-v156-")
        assert ("srvros.wifi-desktop-reattach=1" in tokens)==manifest["config_version"].startswith(("ram-usb-wifi-fw-v153-","ram-usb-wifi-fw-v154-"))
        assert ("srvros.wifi-desktop-replug=1" in tokens)==manifest["config_version"].startswith("ram-usb-wifi-fw-v154-")
        assert ("srvros.wifi-desktop-active-remove=1" in tokens)==manifest["config_version"].startswith("ram-usb-wifi-fw-v155-")
        assert ("srvros.wifi-cal5-cleanup=1" in tokens)==manifest["config_version"].startswith(("ram-usb-wifi-fw-v138-","ram-usb-wifi-fw-v139-","ram-usb-wifi-fw-v140-","ram-usb-wifi-fw-v142-","ram-usb-wifi-fw-v143-","ram-usb-wifi-fw-v147-","ram-usb-wifi-fw-v148-","ram-usb-wifi-fw-v149-","ram-usb-wifi-fw-v150-","ram-usb-wifi-fw-v151-","ram-usb-wifi-fw-v152-","ram-usb-wifi-fw-v153-","ram-usb-wifi-fw-v154-","ram-usb-wifi-fw-v155-","ram-usb-wifi-fw-v156-"))
        assert ("srvros.wifi-http5=1" in tokens)==manifest["config_version"].startswith("ram-usb-wifi-fw-v139-")
        assert ("srvros.wifi-reconnect5=1" in tokens)==wifi_reconnect5
        assert ("srvros.wifi-reconnect5-http=1" in tokens)==wifi_http_reconnect5
        assert ("srvros.wifi-cal5-prime=1" in tokens)==manifest["config_version"].startswith(("ram-usb-wifi-fw-v147-","ram-usb-wifi-fw-v148-","ram-usb-wifi-fw-v149-","ram-usb-wifi-fw-v151-","ram-usb-wifi-fw-v152-","ram-usb-wifi-fw-v153-","ram-usb-wifi-fw-v154-","ram-usb-wifi-fw-v155-","ram-usb-wifi-fw-v156-"))
        assert ("srvros.wifi-survey5=1" in tokens)==manifest["config_version"].startswith(("ram-usb-wifi-fw-v148-","ram-usb-wifi-fw-v149-","ram-usb-wifi-fw-v151-","ram-usb-wifi-fw-v152-","ram-usb-wifi-fw-v153-","ram-usb-wifi-fw-v154-","ram-usb-wifi-fw-v155-","ram-usb-wifi-fw-v156-"))
        assert ("srvros.wifi-first-auth5=1" in tokens)==manifest["config_version"].startswith(("ram-usb-wifi-fw-v149-","ram-usb-wifi-fw-v151-","ram-usb-wifi-fw-v152-","ram-usb-wifi-fw-v153-","ram-usb-wifi-fw-v154-","ram-usb-wifi-fw-v155-","ram-usb-wifi-fw-v156-"))
        assert not tokens.intersection({"srvros.wifi-wpa5=1","srvros.wifi-data5=1","srvros.wifi-provider5=1","srvros.wifi-reuse5=1","srvros.wifi-nop5=1"})
    if wifi_nop5:
        config=(source/"limine.conf").read_text()
        assert "srvros.wifi-nop5=1" in config and "srvros.wifi-tx5-owner=1" in config
        assert not any(t in config for t in ("srvros.wifi-join5=1","srvros.wifi-eapol5=1","srvros.wifi-wpa5=1","srvros.wifi-data5=1","srvros.wifi-provider5=1","srvros.wifi-reuse5=1"))

    hfw_capture=bool(probe and manifest["config_version"].startswith(HFW_PROFILES))
    hsw_capture=bool(air61_session) or bool(probe and manifest["config_version"].startswith(("ram-usb-v1-hsw-","ram-usb-v2-hsw-","ram-usb-v3-hsw-","ram-usb-v4-hsw-","ram-usb-v5-hsw-","ram-usb-v6-hsw-","ram-usb-v7-hsw-","ram-usb-v8-hsw-","ram-usb-v9-hsw-","ram-usb-v10-hsw-","ram-usb-v11-hsw-","ram-usb-v12-hsw-","ram-usb-v13-hsw-","ram-usb-v14-hsw-","ram-usb-v15-hsw-","ram-usb-v16-hsw-","ram-usb-v17-hsw-","ram-usb-v18-hsw-","ram-usb-v19-hsw-","ram-usb-v20-hsw-","ram-usb-v21-hsw-")))
    ap_single=bool(probe and manifest["config_version"].startswith("ram-usb-v1-ap-single-"))
    ap_cycles=bool(probe and manifest["config_version"].startswith("ram-usb-v1-ap-cycles-"))
    ap_allidle=bool(probe and manifest["config_version"].startswith("ram-usb-v1-ap-allidle-"))
    ap_timer=ap_allidle or ap_cycles or ap_single or bool(probe and manifest["config_version"].startswith("ram-usb-v1-ap-timer-"))
    air72_peer=manifest.get("config_version")==boot.AIR72_PEER
    ap_capture=ap_timer or bool(probe and manifest["config_version"].startswith("ram-usb-v1-ap-owner-"))
    coord_capture=bool(probe and manifest["config_version"].startswith(("ram-usb-v1-ap-c3-","ram-usb-v1-ap-package-","ram-usb-v1-ap-platform-")))
    if args.ap_c3_sim and not coord_capture: parser.error("C3 simulation requires coordinated diagnostic stage")
    if args.ap_inject=="rtc-missing" and not (ap_allidle and args.ap_cpus==4):
        parser.error("RTC injection requires the four-processor RTC diagnostic")
    if args.ap_inject and not (ap_capture or (coord_capture and args.ap_c3_sim)): parser.error("AP injection requires AP diagnostic/simulation")
    if args.ap_inject and args.ap_inject.startswith("c3-") and not (args.ap_c3_sim or air72_peer): parser.error("C3 injections require simulation")
    cpu_load_capture=bool(probe and manifest["config_version"].startswith(("ram-usb-v35-","ram-usb-v1-mwait-","ram-usb-v1-ap-c3-","ram-usb-v1-ap-package-","ram-usb-v1-ap-platform-")))
    audio_listen=bool(probe and manifest["config_version"].startswith("ram-usb-v1-audio-listen-"))
    idle_capture=bool(probe and manifest["config_version"].startswith("ram-usb-v23-"))
    intel_display_capture=bool(probe and intel_probe_profile(manifest["config_version"]))
    peer_preflight=manifest["config_version"].startswith(boot.EDP_CONFIGS[-1] + "peer-preflight-")
    peer_identity=manifest["config_version"].startswith(boot.EDP_CONFIGS[-1] + "peer-identity-")
    peer_scanout=manifest["config_version"].startswith(boot.EDP_CONFIGS[-1] + "peer-scanout-")
    peer_bars_drain=manifest["config_version"].startswith(boot.EDP_CONFIGS[-1] + "peer-bars-drain-")
    peer_close_io=manifest["config_version"].startswith(boot.EDP_CONFIGS[-1] + "peer-io-decode-")
    peer_frame=manifest["config_version"].startswith(boot.EDP_CONFIGS[-1] + "peer-frame-")
    peer_fresh_range=manifest["config_version"].startswith(boot.EDP_CONFIGS[-1] + "peer-fresh-range-")
    peer_color=manifest["config_version"].startswith(boot.EDP_CONFIGS[-1] + "peer-color-")
    peer_order=manifest["config_version"].startswith(boot.EDP_CONFIGS[-1] + "peer-order-")
    peer_mask=manifest["config_version"].startswith(boot.EDP_CONFIGS[-1] + "peer-mask-")
    peer_signals=manifest["config_version"].startswith(boot.EDP_CONFIGS[-1] + "peer-signals-")
    peer_trace=manifest["config_version"].startswith(boot.EDP_CONFIGS[-1] + "peer-trace-")
    peer_watch=manifest["config_version"].startswith(boot.EDP_CONFIGS[-1] + "peer-watch-")
    peer_owner=manifest["config_version"].startswith(boot.EDP_CONFIGS[-1] + "peer-owner-")
    peer_bar=manifest["config_version"].startswith(boot.EDP_CONFIGS[-1] + "peer-bar-")
    peer_plan=manifest["config_version"].startswith(boot.EDP_CONFIGS[-1] + "peer-plan-")
    peer_shadow=manifest["config_version"].startswith(boot.EDP_CONFIGS[-1] + "peer-shadow-")
    peer_route=manifest["config_version"].startswith(boot.EDP_CONFIGS[-1] + "peer-route-")
    peer_retire=manifest["config_version"].startswith(boot.EDP_CONFIGS[-1] + "peer-retire-")
    peer_isolate=manifest["config_version"].startswith(boot.EDP_CONFIGS[-1] + "peer-isolate-")
    peer_split=manifest["config_version"].startswith(boot.EDP_CONFIGS[-1] + "peer-split-")
    peer_mailbox=manifest["config_version"].startswith(boot.EDP_CONFIGS[-1] + "peer-mailbox-")
    peer_proxy=manifest["config_version"].startswith(boot.EDP_CONFIGS[-1] + "peer-proxy-")
    peer_surface=manifest["config_version"].startswith(boot.EDP_CONFIGS[-1] + "peer-surface-")
    peer_fenced=manifest["config_version"].startswith(boot.EDP_CONFIGS[-1] + "peer-fenced-drain-")
    peer_upper_drain=manifest["config_version"].startswith(boot.EDP_CONFIGS[-1] + "peer-upper-drain-")
    peer_graphics=peer_bars_drain or manifest["config_version"].startswith(boot.EDP_CONFIGS[-1] + "peer-gfx-drain-")
    peer_rc6=manifest["config_version"].startswith(boot.EDP_CONFIGS[-1] + "peer-rc6-")
    peer_display_bars=peer_bars_drain or manifest["config_version"].startswith(boot.EDP_CONFIGS[-1] + "peer-display-bars-")
    peer_modes = dict(preflight=peer_preflight, identity_live=peer_identity, scanout=peer_scanout,
                      graphics=peer_graphics, rc6=peer_rc6, display_bars=peer_display_bars, close_io=peer_close_io,
                      fresh_range=peer_fresh_range, upper_drain=peer_upper_drain, private_frame=peer_frame,
                      fenced_drain=peer_fenced, surface=peer_surface, proxy=peer_proxy, mailbox=peer_mailbox, split=peer_split, isolate=peer_isolate, retire=peer_retire, route=peer_route, shadow=peer_shadow, plan=peer_plan, bar=peer_bar, owner=peer_owner, watch=peer_watch, trace=peer_trace, signals=peer_signals, mask=peer_mask, order=peer_order, color=peer_color)
    peer_trial = any(peer_modes.values()) or manifest["config_version"].startswith(boot.EDP_CONFIGS[-1] + "peer-dma-")
    if args.probe_no_framebuffer and not intel_display_capture:
        parser.error("--probe-no-framebuffer requires an Intel display capture stage")
    posix_capture=bool(probe and manifest["config_version"].startswith("ram-usb-v1-posix-"))
    storage_only_capture=bool(probe and manifest["config_version"].startswith(("ram-usb-v1-storage-only-","ram-usb-v2-storage-only-","ram-usb-v3-storage-only-")))
    storage_wait_capture=bool(probe and manifest["config_version"].startswith("ram-usb-v1-storage-wait-"))
    desktop_idle_capture=bool(probe and manifest["config_version"].startswith(("ram-usb-v25-","ram-usb-v26-")))
    battery_preflight=bool(probe and manifest["config_version"].startswith(("ram-usb-v60-", "ram-usb-v1-air71-power-")))
    power_telemetry=bool(probe and manifest["config_version"].startswith(("ram-usb-v26-","ram-usb-v35-","ram-usb-v1-mwait-")))
    if args.probe_network and not (desktop_idle_capture and power_telemetry):
        parser.error("--probe-network requires the v26 desktop idle/power stage")
    auto_return=bool(air61_session) or manifest["config_version"].endswith("-auto-return")
    battery_home_work=bool(probe and manifest["config_version"].startswith("ram-usb-v69-"))
    battery_home_transitions=bool(probe and manifest["config_version"].startswith(("ram-usb-v1-air71-home-ac-","ram-usb-v52-","ram-usb-v68-")))
    battery_home_desktop=bool(probe and manifest["config_version"].startswith(("ram-usb-v1-air71-monitor-","ram-usb-v51-","ram-usb-v67-")))
    battery_home_session=bool(probe and manifest["config_version"].startswith(("ram-usb-v49-","ram-usb-v66-")))
    battery_home=bool(probe and manifest["config_version"].startswith(("ram-usb-v48-","ram-usb-v65-")))
    battery_smbus_transitions=bool(probe and manifest["config_version"].startswith(("ram-usb-v1-air71-ac-","ram-usb-v63-")))
    battery_smbus_files=bool(probe and manifest["config_version"].startswith(("ram-usb-v47-","ram-usb-v64-")))
    battery_smbus=bool(probe and manifest["config_version"].startswith(("ram-usb-v1-air71-smbus-","ram-usb-v46-","ram-usb-v62-")))
    battery_query=bool(probe and manifest["config_version"].startswith("ram-usb-v45-"))
    battery_controls=bool(probe and not wifi_calibration and manifest["config_version"].startswith("ram-usb-v44-"))
    battery_app_files=bool(probe and "srvros.capture=battery-app-files" in (source/"limine.conf").read_text())
    battery_load=bool(probe and manifest["config_version"].startswith("ram-usb-v42-"))
    battery_text=bool(probe and manifest["config_version"].startswith("ram-usb-v41-"))
    battery_desktop=bool(probe and manifest["config_version"].startswith("ram-usb-v40-"))
    battery_service=bool(probe and manifest["config_version"].startswith(("ram-usb-v33-","ram-usb-v34-","ram-usb-v36-","ram-usb-v38-")))
    battery_transitions=bool(probe and manifest["config_version"].startswith("ram-usb-v32-"))
    battery_capture=bool(probe and not wifi_calibration and manifest["config_version"].startswith(("ram-usb-v1-air71-home-ac-","ram-usb-v1-air71-monitor-","ram-usb-v1-air71-ac-","ram-usb-v1-air71-smbus-","ram-usb-v1-air71-battery-","ram-usb-v31-","ram-usb-v32-","ram-usb-v33-","ram-usb-v34-","ram-usb-v36-","ram-usb-v38-","ram-usb-v40-","ram-usb-v41-","ram-usb-v42-","ram-usb-v43-","ram-usb-v44-","ram-usb-v45-","ram-usb-v46-","ram-usb-v47-","ram-usb-v48-","ram-usb-v49-","ram-usb-v51-","ram-usb-v52-","ram-usb-v61-","ram-usb-v62-","ram-usb-v63-","ram-usb-v64-","ram-usb-v65-","ram-usb-v66-","ram-usb-v67-","ram-usb-v68-","ram-usb-v69-")))
    battery_filesystem=battery_smbus_files or battery_app_files or battery_load or bool(probe and manifest["config_version"].startswith("ram-usb-v38-"))
    battery_usb_write=bool(probe and manifest["config_version"].startswith("ram-usb-v36-"))
    battery_marker="battery-smbus-transitions-capture" if battery_smbus_transitions else "battery-home-work-capture" if battery_home_work else "battery-home-transitions-capture" if battery_home_transitions else "battery-home-desktop-capture" if battery_home_desktop else "battery-home-session-capture" if battery_home_session else "battery-home-capture" if battery_home else "battery-smbus-files-capture" if battery_smbus_files else "battery-smbus-capture" if battery_smbus else "battery-query-capture" if battery_query else "battery-controls-capture" if battery_controls else "battery-app-files-capture" if battery_app_files else "battery-load-capture" if battery_load else "battery-text-capture" if battery_text else "battery-desktop-capture" if battery_desktop else "battery-service-capture" if battery_service else "battery-transition-capture" if battery_transitions else "battery-capture"
    aml_capture=bool(probe and manifest["config_version"].startswith("ram-usb-v24-"))
    scaled_desktop=desktop_auto_return or bool(desktop and manifest["config_version"].startswith(("ram-usb-v29-","ram-usb-v30-","ram-usb-v31-", "ram-usb-v36-", "ram-usb-v37-")))
    workspace=desktop or probe
    serial = logs / f"{log_prefix}-serial.log"
    serial.unlink(missing_ok=True)
    with tempfile.TemporaryDirectory(prefix="srvros-grub-") as tmp, ExitStack() as fixtures:
        temp = Path(tmp)
        progress = air_efi_trace.seed(release) if manifest.get("efi_trace_version") == 1 else {}
        if args.efi_probe_fault and not (progress and args.probe_check and args.probe_missing_workspace):
            parser.error("--efi-probe-fault requires a traced Air missing-workspace probe")
        cfg = temp / "grub.cfg"
        cfg.write_text("serial --unit=0 --speed=115200\nterminal_output console serial\n"
                       "echo SRVROS_GRUB_CHAINLOAD_TEST\nset default=srvros-current\n" +
                       boot.grub_config("5352-5652", release,
                           handoff_releases=(release,) if boot.AIR_HANDOFF in manifest["sha256"] else (),
                           trace_releases=(release,) if progress else (),
                           pro112_releases=(release,) if boot.PRO112_EFI in manifest["sha256"] else (),
                           air_peer_releases=(release,) if boot.AIR_PEER in manifest["sha256"] else ()))
        subprocess.run(["grub-script-check", str(cfg)], check=True)
        loader = temp / "BOOTX64.EFI"
        ubuntu_grub = None
        if args.ubuntu_efi:
            loader = args.ubuntu_efi / "shimx64.efi"
            ubuntu_grub = args.ubuntu_efi / "grubx64.efi"
            (logs / "ubuntu-efi.json").write_text(json.dumps(
                {p.name: boot.digest(p) for p in (loader, ubuntu_grub)}, indent=2) + "\n")
        else:
            subprocess.run(["grub-mkstandalone", "-O", "x86_64-efi", "--locales=", "--fonts=",
                            "--modules=part_gpt fat chain search search_fs_uuid normal serial terminal",
                            "-o", str(loader), f"boot/grub/grub.cfg={cfg}"], check=True)
        disk = temp / "esp.img"
        vm_source=source
        if args.ap_inject or args.ap_c3_sim:
            vm_source=temp/"injected-payload"
            shutil.copytree(source,vm_source)
            for name in ("limine.conf","loader/limine.conf"):
                p=vm_source/name;marker="srvros.ap=c3-test" if coord_capture else "srvros.capture=ap-ownership"
                extra=(" srvros.ap-protocol=simulate" if args.ap_c3_sim else "")+(f" srvros.ap-inject={args.ap_inject}" if args.ap_inject else "")
                p.write_text(p.read_text().replace(marker,marker+extra))
        if ehci_mode:
            vm_source = temp / "ehci-payload"
            shutil.copytree(source, vm_source)
            for name in ("limine.conf", "loader/limine.conf"):
                config = vm_source / name
                text = config.read_text()
                marker = "    cmdline: srvros.storage=ram\n"
                assert text.count(marker) == 1
                config.write_text(text.replace(marker, f"    cmdline: srvros.storage=ram srvros.ehci={ehci_mode}\n"))
        make_disk(disk, loader, vm_source, release, ubuntu_grub=ubuntu_grub, grub_cfg=cfg, progress=progress, efi_fault=args.efi_probe_fault)
        qmp_path = temp / "qmp.sock"
        machine = "q35,usb=off,i8042=off" if ehci_mode else "q35"
        command = [args.qemu, "-M", machine, "-m", "2G",
                   "-drive", f"if=pflash,format=raw,readonly=on,file={args.ovmf}",
                   "-drive", f"format=raw,file={disk}",
                   "-serial", f"file:{serial}", "-qmp", f"unix:{qmp_path},server=on,wait=off",
                   "-monitor", "none", "-display", "none", "-no-reboot"]
        # Explicit cache-only CPU observation in TCG; absent Intel GPU still
        # refuses native address binding and aggregate display acceptance.
        command += intel_probe_cpu_args(manifest["config_version"])
        if args.probe_no_framebuffer:
            command += ["-vga", "none"]
        if ehci_mode:
            command += ["-device", "ich9-usb-ehci1,id=ehci1", "-device", "ich9-usb-ehci2,id=ehci2", "-nic", "none"]
            if ehci_hub:
                from ehci_hub_fixture import HubFixture

                endpoint = temp / "ehci-hub.sock"
                hub = fixtures.enter_context(HubFixture(endpoint))
                command += ["-chardev", f"socket,id=hub,path={endpoint}",
                            "-device", "usb-redir,bus=ehci1.0,port=1,chardev=hub",
                            "-device", "usb-tablet,usb_version=2,bus=ehci1.0,port=2"]
            elif ehci_enumerate:
                command += ["-device", "usb-tablet,usb_version=2,bus=ehci1.0,port=1",
                            "-device", "usb-tablet,usb_version=2,bus=ehci1.0,port=2"]
        else:
            command += ["-device", "qemu-xhci,id=xhci", "-device", "usb-kbd,bus=xhci.0"]
        if hfw_capture or hsw_capture or ap_capture or coord_capture: command += ["-smp",str(args.ap_cpus)]
        if pro_home:
            command += ["-vga", "none", "-device", "VGA,vgamem_mb=64,xres=2560,yres=1600",
                        "-smbios", "type=1,manufacturer=Apple Inc.,product=MacBookPro12,,1"]
        elif scaled_desktop:
            command += ["-vga","none","-device","VGA,vgamem_mb=64,xres=2880,yres=1800"]
        if retina_desktop:
            command += ["-smbios", "type=1,manufacturer=Apple Inc.,product=MacBookPro11,,2"]
        network_desktop=bool(desktop and manifest["config_version"].startswith("ram-usb-v37-"))
        device_checks=bool(desktop and manifest["config_version"].startswith("ram-usb-v58-"))
        if network_desktop or device_checks or args.probe_network:
            command += ["-nic","none","-netdev","user,id=ecm","-device","usb-net,netdev=ecm,bus=xhci.0,id=usbnet"]
        if args.audio_check or audio_listen or storage_only_capture:
            command += ["-device","ich9-intel-hda","-device",f"hda-duplex,audiodev=capture,use-timer={args.audio_codec_timer}","-trace","enable=hda_audio_overrun",
                "-audiodev",f"wav,id=capture,path={logs/'hardware-grub-tone.wav'},out.frequency=48000"]
        if workspace and not (args.probe_missing_workspace or args.retina_missing_workspace):
            from exfat_test_image import ExfatFixture, check_clean_image
            volume=temp/"workspace.exfat";stick=temp/"workspace.img"
            with volume.open("wb") as stream: stream.truncate(128*1024*1024)
            subprocess.run(["/usr/sbin/mkfs.exfat","-c","128K",str(volume)],check=True,stdout=subprocess.DEVNULL)
            subprocess.run(["/usr/sbin/tune.exfat","-I","0x"+workspace[1],str(volume)],check=True,stdout=subprocess.DEVNULL)
            fixture=ExfatFixture(volume.read_bytes())
            files={".workspace":f"SRVROS-WORKSPACE-V1 {workspace[1]}\n".encode()}
            if retina_screenshot:
                files["desktop.conf"] = (b"srvros-desktop-v7\ntext_size=16\nutc_offset_minutes=0\nclock_flags=3\n"
                    b"wallpaper=0\npointer_speed=3\npointer_acceleration=1\ndisable_while_typing=0\n"
                    b"tap_to_click=1\ntwo_finger_tap=1\ntheme_accent=0\nglass_level=1\ntheme_style=0\n"
                    b"display_scale=1\ndisplay_width=2880\ndisplay_height=1800\n")
            if battery_filesystem:
                from battery_filesystem_image import create
                inner=temp/'inner.exfat';create(inner)
                files['battery-fs.img']=inner.read_bytes()
            if basic_desktop:
                from desktop_session_workload import files as session_files
                files.update(session_files(session_run))
                from desktop_session_workload import refusal_files
                files.update(refusal_files(session_run, session_run))
                files.update({"collision-a.txt":b"saved alpha\n", "collision-b.txt":b"saved beta\n"})
                # Positive desktop media has valid distinct persisted identities.
                # Invalid duplicate IDs are refused/read-only by import fixtures.
                metadata="SRVROSMETA1\n"+"".join(f"/work/srvros-work/{name}\t{50000+i}\t33188\t1\t0\t0\t100\t200\t300\n" for i,name in enumerate(("collision-a.txt","collision-b.txt")))
                fixture.add_directory_files(".srvros",{"meta":metadata.encode()})
            if args.desktop_no_headroom:
                from hardware_log_archive import limits
                files.update({f"fill{i:04d}":b"" for i in range(limits()[0]-3)})
                fixture.add_directory_files(".srvros",{"meta":b"SRVROSMETA1\n"})
            fixture.add_directory_files("srvros-work",files)
            volume.write_bytes(fixture.data);check_clean_image(volume)
            mbr=bytearray(512);mbr[450]=7
            struct.pack_into("<II",mbr,454,2048,len(fixture.data)//512);mbr[510:]=b"\x55\xaa"
            if args.workspace_table == "gpt":
                last = 2048 + len(fixture.data)//512 - 1
                backup = last + 33
                entries = bytearray(128*128)
                entries[:128] = gpt_entry(uuid.UUID("ebd0a0a2-b9e5-4433-87c0-68b6b72699c7"),
                    uuid.uuid4(), 2048, last, "Workspace")
                crc, guid = binascii.crc32(entries) & 0xffffffff, uuid.uuid4()
                mbr[450] = 0xee
                # Match the saturated protective length captured on the Pro USB.
                struct.pack_into("<II", mbr, 454, 1, 0xffffffff)
                with stick.open("wb") as stream:
                    stream.write(mbr)
                    stream.write(gpt_header(1, backup, 34, last, 2, 128, crc, guid))
                    stream.write(entries)
                    stream.seek(2048*512);stream.write(fixture.data)
                    stream.write(entries)
                    stream.write(gpt_header(backup, 1, 34, last, backup-32, 128, crc, guid))
            else:
                with stick.open("wb") as stream: stream.write(mbr);stream.seek(2048*512);stream.write(fixture.data)
            command += ["-drive",f"if=none,id=stick,format=raw,file={stick}","-device","usb-storage,drive=stick,bus=xhci.0"]
        with (logs / f"{log_prefix}-qemu.log").open("wb") as errors:
            process = subprocess.Popen(command, stdout=errors, stderr=errors)
            try:
                if ehci_mode:
                    text = wait_for(serial, lambda s: s.endswith("srv> "), process, args.boot_wait)
                    assert f"cmdline: srvros.storage=ram srvros.ehci={ehci_mode}" in text
                    assert "storage: RAM-only mode; AHCI disabled" in text and not has_fatal_exception(text)
                    assert "xhci: no controller" in text
                    assert "input: ps2_keyboard=no ps2_mouse=no usb_keyboards=0 usb_mice=0 usb_devices=0" in text
                    rows = [line for line in text.splitlines() if line.startswith("ehci: bus=")]
                    assert len(rows) == 2, rows
                    controllers = set()
                    for row in rows:
                        match = re.fullmatch(
                            r"ehci: bus=(\d+) dev=(\d+) fn=(\d+) vendor=0x0*8086 device=0x0*(293a|293c) "
                            r"version=0x0*100 ports=[1-9]\d? handoff=(?:no-legacy|os-owned) "
                            r"result=reset-halted was_running=[01] mapping=released", row)
                        assert match, row
                        controllers.add(match[4])
                    assert controllers == {"293a", "293c"}
                    result = dict(status="PASS", release=release, manifest_sha256=boot.digest(source / "manifest.json"),
                                  boot_option=f"srvros.ehci={ehci_mode}", controllers=rows)
                    if ehci_enumerate:
                        devices = [line for line in text.splitlines() if line.startswith("ehci: device ")]
                        assert len(devices) == 2, devices
                        for address, line in enumerate(devices, 1):
                            identity = (r"vendor=0x0*424 product=0x0*2513 class=0x0*9" if ehci_hub and address == 1
                                        else r"vendor=0x0*627 product=0x0*1 class=0x0+")
                            assert re.fullmatch(
                                rf"ehci: device address={address} parent=0 port={address} {identity} configuration=1", line), line
                        summaries = [line for line in text.splitlines() if line.startswith("ehci: enumeration ")]
                        hubs = int(ehci_hub)
                        assert sorted(summaries) == [
                            "ehci: enumeration complete=1 devices=0 hubs=0 deferred=0 dma=released",
                            f"ehci: enumeration complete=1 devices=2 hubs={hubs} deferred=0 dma=released"], summaries
                        result.update(devices=devices, enumeration=summaries)
                    if ehci_hub:
                        assert "ehci: hub address=1 ports=3" in text
                        assert hub.powered == hub.status_ports == {1, 2, 3} and hub.hub_descriptors == 1
                        result.update(synthetic_hub="USB redirection", hub_ports=sorted(hub.status_ports))
                    if args.ehci_split:
                        split_summaries = [line for line in text.splitlines() if line.startswith("ehci: split devices=")]
                        assert split_summaries == ["ehci: split devices=0"] * 2, split_summaries
                        result.update(split_devices=0, coverage="high-speed regression under split opt-in")
                    (logs / f"{log_prefix}-result.json").write_text(json.dumps(result, indent=2) + "\n")
                    test_mode = "hub" if args.ehci_hub else ehci_mode
                    print(f"ehci-{test_mode}-smoke: PASS ({release}); {len(rows)} controllers")
                    print(f"Serial log: {serial}")
                    return
                work = boot.AIR61_WORK_RE.fullmatch(manifest["config_version"])
                air62 = boot.AIR62_SSD_RE.fullmatch(manifest["config_version"])
                if air62 or work or boot.AIR61_SSD_RE.fullmatch(manifest["config_version"]):
                    marker = ("air61-scratch: REFUSED platform or invalid profile" if work else
                              "air62-ssd: REFUSED platform or invalid profile; restart manually" if air62 else
                              "air61-ssd: REFUSED platform or invalid profile; restart manually")
                    text = wait_for(serial, lambda s: marker in s, process, args.boot_wait)
                    assert "SRVROS_GRUB_CHAINLOAD_TEST" in text and not has_fatal_exception(text)
                    assert not any(s in text for s in ("ahci: abar=", "air62-ssd-sample:", "air62-ssd-controller:",
                                                       "air62-ssd-mounted:", "air62-ssd-vfs:", "air62-ssd-mount:", "air62-ssd-file:", "air62-ssd-ext4:",
                                                       "air62-ssd-parent:", "air62-ssd-map:",
                                                       "air62-ssd-regular:", "air62-ssd-files:", "air62-ssd-file-io:",
                                                       "air62-ssd-directory:", "air62-ssd-walk:", "air61-ssd-sample:", "air61-ssd-controller:",
                                                       "air61-ssd-gpt:", "air61-ssd-partition:", "air61-ssd-discovery:",
                                                       "air61-ssd-port:", "air61-ssd-reset:", "workspace: ready", "init: started",
                                                       "exfat: mounted"))
                    result = dict(status="PASS", release=release,
                                  manifest_sha256=boot.digest(source/"manifest.json"),
                                  foreign_platform_refused=True, native_acceptance=False)
                    (logs/"hardware-grub-result.json").write_text(json.dumps(result, indent=2)+"\n")
                    print(f"Air6 SSD probe: PASS ({release}); foreign platform refused before AHCI or mounts")
                    return
                apps_trial = "-pro112-apps-" in manifest["config_version"]
                interactive = "-pro112-interactive-" in manifest["config_version"]
                pro112_home = "-pro112-interactive-home-" in manifest["config_version"]
                if (interactive or apps_trial or manifest["config_version"].startswith("ram-usb-v1-retina-pro112-live-")) and not (pro112_home and args.retina_missing_workspace):
                    marker = "pro112-desktop-ready:" if interactive else "pro112-apps-ready:" if apps_trial else "air61-drag-ready:"
                    startup = wait_for(serial, lambda s: marker in s, process, args.boot_wait)
                    with socket.socket(socket.AF_UNIX, socket.SOCK_STREAM) as qmp:
                        qmp.settimeout(5)
                        qmp.connect(str(qmp_path))
                        qmp.recv(4096)
                        qmp_command(qmp, {"execute":"qmp_capabilities"})
                        def drag_event(kind, **data):
                            qmp_command(qmp, {"execute":"input-send-event", "arguments":{
                                "events":[{"type":kind,"data":data}]}})
                            time.sleep(0.05)
                        if apps_trial or interactive:
                            rect = re.search(marker+r".* text=\d+ x=(\d+) y=(\d+)", startup)
                            assert rect
                            x, y = map(int, rect.groups())
                            for axis, distance in (("x", x+160-24), ("y", y+18-56)):
                                while distance:
                                    step = max(-64, min(64, distance))
                                    drag_event("rel", axis=axis, value=step)
                                    distance -= step
                        drag_event("btn", button="left", down=True)
                        for delta in [9]*12 + [-9]*12:
                            drag_event("rel", axis="x", value=delta)
                        drag_event("btn", button="left", down=False)
                        if interactive:
                            def desktop_key(key):
                                qmp_command(qmp, {"execute":"human-monitor-command",
                                                  "arguments":{"command-line":"sendkey "+key}})
                                time.sleep(.3)
                            if pro112_home:
                                assert "pro112-home-apps: v=1" in startup
                                for key in ("h","o","m","e","ctrl-s"):
                                    desktop_key(key)
                                wait_for(serial, lambda s: "picker ready mode=2" in s, process, 30)
                                desktop_key("ret")
                                wait_for(serial, lambda s: "file-result role=text op=2 status=0" in s, process, 30)
                            desktop_key("meta_l-spc")
                            for key in ("h","e","l","p","ret"):
                                desktop_key(key)
                            wait_for(serial, lambda s: "deskhelp: page=" in s, process, 20)
                            if pro112_home or "pro112-ordinary: v=1" in startup:
                                wait_for(serial, lambda s: "pro112-draw: app=help " in s, process, 20)
                                desktop_key("pgdn")
                                wait_for(serial, lambda s: "deskhelp: scroll=" in s, process, 20)
                                desktop_key("home")
                            for key in ("alt-tab","alt-tab","f10","end","ret"):
                                desktop_key(key)
                        elif apps_trial:
                            # Switch to Help and back without relying on window overlap.
                            for _ in range(2):
                                qmp_command(qmp, {"execute":"human-monitor-command",
                                                  "arguments":{"command-line":"sendkey alt-tab"}})
                                time.sleep(.6)
                if args.retina_missing_workspace:
                    marker = "retina-trial: saved=0 USB unmounted=yes; returning to Ubuntu"
                    text = wait_for(serial, lambda s: marker in s, process, args.boot_wait)
                    assert "retina-trial: workspace unavailable; desktop skipped" in text
                    if pro112_home:
                        from pro112_broker import verify_home
                        verify_home(text,missing=True)
                    elif manifest["config_version"].startswith(("ram-usb-v1-retina-pro112-broker-", "ram-usb-v1-retina-pro112-present-", "ram-usb-v1-retina-pro112-live-", "ram-usb-v1-retina-pro112-forced-", "ram-usb-v1-retina-pro112-apps-", "ram-usb-v1-retina-pro112-interactive-")):
                        # One off-screen deskd must finish before workspace discovery.
                        # The normal desktop must still be skipped without the USB.
                        from pro112_broker import verify
                        verify(text, vm=True, interactive="-pro112-interactive-" in manifest["config_version"], apps="-pro112-apps-" in manifest["config_version"], forced="-pro112-forced-" in manifest["config_version"], live="-pro112-live-" in manifest["config_version"], queued="-pro112-present-" in manifest["config_version"])
                        assert text.count("deskd: ready")==1 and text.count("run: entering pid=")>=1
                        if interactive:
                            assert text.index("pro112-desktop:") < text.index("pro112-tree:") < text.index("init: started")
                        elif apps_trial:
                            assert text.index("pro112-apps:") < text.index("pro112-tree:") < text.index("init: started")
                        elif "-pro112-forced-" in manifest["config_version"]:
                            assert (text.index("deskd: ready") < text.index("run: pid=1 exited status=137") <
                                    text.index("init: started") < text.index("retina-trial: workspace unavailable"))
                        else:
                            assert (text.index("deskd: ready") < text.index("pro112-drag:" if "-pro112-live-" in manifest["config_version"] else "pro112-client:") <
                                    text.index("deskd: exited frames=180 ") < text.index("init: started") <
                                    text.index("retina-trial: workspace unavailable"))
                    else:
                        assert "deskd: ready" not in text
                    assert process.wait(timeout=30) == 0
                    result = dict(status="PASS", release=release, manifest_sha256=boot.digest(source/"manifest.json"),
                                  retina_missing_workspace=retina_desktop, sound_missing_workspace=sound_trial, returned=True)
                    (logs/"hardware-grub-result.json").write_text(json.dumps(result, indent=2)+"\n")
                    print(f"retina-desktop-smoke: PASS ({release}); absent workspace returns without opening the desktop")
                    return
                if retina_screenshot:
                    import io
                    from PIL import Image

                    marker = "retina-trial: saved=1 USB unmounted=yes; returning to Ubuntu"
                    text = wait_for(serial, lambda s: marker in s, process, args.boot_wait)
                    assert process.wait(timeout=30) == 0 and not has_fatal_exception(text)
                    with stick.open("rb") as stream:
                        stream.seek(2048*512)
                        volume.write_bytes(stream.read(128*1024*1024))
                    check_clean_image(volume)
                    stored = ExfatFixture(volume.read_bytes())
                    folder = re.search(r"workspace-log: directory=(/work/[^ ]+)",text)[1].removeprefix("/work/")
                    assert release.encode() in stored.read(folder+"/boot.log")
                    exit_log = stored.read(folder+"/exit.log").decode()
                    assert "retina-screenshot: result=PASS scale=175 completed=1" in exit_log
                    assert "physical=2880x1800 logical=1646x1029 scale=175 restore=0" in exit_log
                    assert "retina-trial: desktop returned=1" in exit_log
                    shot, = re.findall(r"deskd: screenshot saved status=0 path=/work/([^\s]+)",exit_log)
                    bitmap = stored.read(shot)
                    with Image.open(io.BytesIO(bitmap)) as image:
                        assert image.format=="BMP" and image.size==(1646,1029)
                        image.load()
                        assert any(lo<hi for lo,hi in image.convert("RGB").getextrema())
                    assert stored.read("srvros-work/desktop.conf") == files["desktop.conf"]
                    (logs/"retina-screenshot.bmp").write_bytes(bitmap)
                    (logs/"retina-screenshot-exit.log").write_text(exit_log)
                    result = dict(status="PASS", release=release, manifest_sha256=boot.digest(source/"manifest.json"),
                                  retina_screenshot=True, scale=175, width=1646, height=1029,
                                  preferences_unchanged=True, saved=True, unmounted=True, automatic_return=True)
                    (logs/"hardware-grub-result.json").write_text(json.dumps(result,indent=2)+"\n")
                    print(f"retina-screenshot-smoke: PASS ({release}); BMP decoded and saved 1x preferences preserved")
                    return
                if args.desktop_no_headroom:
                    text=wait_for(serial,lambda s:"desktop-trial: NOT STARTED" in s and "srv> " in s,process,args.boot_wait)
                    assert "workspace-log: REFUSED insufficient file/directory slots" in text
                    assert "desktop-trial: USB unmounted=yes" in text
                    assert "/fat/bin/deskd" not in text
                    with stick.open("rb") as stream:
                        stream.seek(2048*512);saved=stream.read(len(fixture.data))
                    volume.write_bytes(saved);check_clean_image(volume)
                    final=ExfatFixture(saved)
                    entries=dict(final.entries(final.read("srvros-work")))
                    assert set(entries)==set(files), set(entries)-set(files)
                    for name,payload in files.items():
                        entry=entries[name]
                        first=struct.unpack_from('<I',entry,52)[0]
                        size=struct.unpack_from('<Q',entry,56)[0]
                        assert final.chain(first,size,bool(entry[33]&2))==payload
                    result=dict(status="PASS",release=release,manifest_sha256=boot.digest(source/"manifest.json"),
                                desktop_no_headroom=True,workspace_table=args.workspace_table)
                    (logs/"hardware-grub-result.json").write_text(json.dumps(result,indent=2)+"\n")
                    print(f"hardware-grub-smoke: PASS ({release}); capacity refusal, no session created, clean unmount")
                    return
                if args.probe_check:
                    if args.probe_no_framebuffer:
                        text = wait_for(serial, lambda s: re.search(r"(?m)^framebuffer:[^\n]*\n", s),
                                        process, args.boot_wait)
                        if "framebuffer: unavailable" not in text.splitlines():
                            raise RuntimeError("Expected SrvrOS to boot without a framebuffer")
                    if args.probe_missing_workspace and manifest["config_version"].startswith(("ram-usb-wifi-fw-v142-","ram-usb-wifi-fw-v143-","ram-usb-wifi-fw-v147-","ram-usb-wifi-fw-v148-","ram-usb-wifi-fw-v149-")):
                        text=wait_for(serial,lambda s:"neither persistent destination admitted" in s,process,args.boot_wait)
                        assert process.poll() is None and "wifi-firmware: slot=" not in text
                        assert "laptop-capture: returning to Ubuntu" not in text
                        print(f"laptop-probe-smoke: PASS ({release}); expected dual-destination refusal hold")
                        return
                    if args.probe_missing_workspace:
                        expect_return=auto_return and not intel_display_capture
                        text=wait_for(serial,lambda s:("laptop-capture: returning to Ubuntu" if expect_return else "laptop-capture: HALTED") in s,process,args.boot_wait)
                        if expect_return:
                            assert process.wait(timeout=30)==0
                        else:
                            time.sleep(2)
                            assert process.poll() is None and "laptop-capture: returning" not in text
                        assert "laptop-capture: saved=NO unmounted=NO" in text
                        if peer_trial:
                            from intel_edp_peer_dma import result
                            assert "intel-peer-boot: checkpoint unavailable; automatic return withheld" in text
                            peer_result = result(text, native=False, **peer_modes)
                            assert not peer_result['diagnostic_complete']
                            if boot.AIR_PEER in manifest['sha256']:
                                assert peer_result['peer_boot']['efi_preparation'] == dict(v=1, root=0, digest=0, matched=0, authority=0)
                            assert "intel-edp-window:" not in text
                        elif manifest["config_version"].startswith(boot.EDP_CONFIGS):
                            assert "intel-edp-baseline: checkpoint unavailable; no trial" in text
                            assert "intel-edp-window:" not in text
                        if args.probe_no_framebuffer:
                            result = dict(status="PASS", release=release, manifest_sha256=boot.digest(source/"manifest.json"),
                                          framebuffer_unavailable=True, workspace_table=args.workspace_table,
                                          saved=False, unmounted=False, halted_without_reset=True)
                            (logs/"hardware-grub-result.json").write_text(json.dumps(result, indent=2) + "\n")
                        if wifi_firmware and not auto_return:
                            assert "wifi-held: logging=0" in text
                            assert "Hold the power button until off" in text
                        print(f"laptop-probe-smoke: PASS ({release}); missing workspace " + ("returns without starting probe" if expect_return else "halts without reboot"))
                        return
                    if air61_session and not args.air61_sustained_drag:
                        wait_for(serial, lambda s: "deskd: gfx-present begin" in s, process, args.boot_wait)
                        # Exercise an idle interval past both old desktop and wake deadlines.
                        time.sleep(30)
                        assert "deskd: gfx-present end" not in serial.read_text(errors="replace")
                        with socket.socket(socket.AF_UNIX, socket.SOCK_STREAM) as qmp:
                            qmp.settimeout(5)
                            qmp.connect(str(qmp_path))
                            qmp.recv(4096)
                            qmp_command(qmp, {"execute":"qmp_capabilities"})
                            qmp_command(qmp, {"execute":"human-monitor-command",
                                             "arguments":{"command-line":"sendkey ctrl-alt-esc"}})
                    if args.air61_sustained_drag or manifest["config_version"].startswith(("ram-usb-v19-hsw-","ram-usb-v20-hsw-","ram-usb-v21-hsw-")):
                        home_trial=manifest["config_version"].startswith("ram-usb-v21-hsw-")
                        marker="air61-home-ready:" if home_trial else "air61-drag-ready:"
                        if args.air61_sustained_drag:
                            marker="stage=first-publish edge=event"
                        startup=wait_for(serial, lambda s: marker in s, process, args.boot_wait)
                        with socket.socket(socket.AF_UNIX, socket.SOCK_STREAM) as qmp:
                            qmp.settimeout(5)
                            qmp.connect(str(qmp_path))
                            qmp.recv(4096)
                            qmp_command(qmp, {"execute":"qmp_capabilities"})
                            def pointer_event(kind, **data):
                                qmp_command(qmp, {"execute":"input-send-event", "arguments":{
                                    "events":[{"type":kind,"data":data}]}})
                                time.sleep(0.05)
                            if args.air61_sustained_drag:
                                # Fresh workspace, default Text title bar. Verify actual motion from deskd below.
                                time.sleep(.5)
                                for axis, distance in (("x", 80), ("x", 76), ("y", 26)):
                                    pointer_event("rel",axis=axis,value=distance)
                            if home_trial:
                                rect=re.search(r"air61-home-ready: x=(\d+) y=(\d+) width=(\d+)",startup)
                                assert rect
                                x,y,width=map(int,rect.groups())
                                for axis,distance in (("x",x+width//2-24),("y",y+18-56)):
                                    while distance:
                                        step=max(-80,min(80,distance))
                                        pointer_event("rel",axis=axis,value=step)
                                        distance-=step
                            pointer_event("btn", button="left", down=True)
                            cycles = 16 if args.air61_sustained_drag else 8 if home_trial else 1
                            for step, delta in enumerate(([9]*12 + [-9]*12)*cycles):
                                # Exercise the retained slow-frame prefix before it fills.
                                if (args.air61_sustained_drag and step == 24 and
                                        manifest["config_version"].startswith(("ram-usb-v5-air61-home-", "ram-usb-v6-air61-home-", "ram-usb-v7-air61-home-"))):
                                    time.sleep(0.5)
                                # Hold still beyond Home's quiet interval while a save
                                # is due. Resuming must remain in the same drag range.
                                if (args.air61_sustained_drag and step == 288 and
                                        manifest["config_version"].startswith(("ram-usb-v2-air61-home-", "ram-usb-v3-air61-home-", "ram-usb-v4-air61-home-", "ram-usb-v5-air61-home-", "ram-usb-v6-air61-home-", "ram-usb-v7-air61-home-"))):
                                    time.sleep(1.5)
                                pointer_event("rel", axis="x", value=delta)
                            pointer_event("btn", button="left", down=False)
                            if args.air61_sustained_drag:
                                time.sleep(12)
                                qmp_command(qmp, {"execute":"human-monitor-command",
                                                 "arguments":{"command-line":"sendkey ctrl-alt-esc"}})
                    if keyboard_capture:
                        wait_for(serial, lambda s: "keyboard-test: step=1 " in s, process, args.boot_wait)
                        with socket.socket(socket.AF_UNIX, socket.SOCK_STREAM) as qmp:
                            qmp.settimeout(5);qmp.connect(str(qmp_path));qmp.recv(4096)
                            qmp_command(qmp, {"execute":"qmp_capabilities"})
                            qmp_command(qmp, {"execute":"screendump", "arguments":{"filename":str(logs/"keyboard-instructions.ppm")}})
                            keys=[("a",False),("a",True),("a",False),("a",False),("backspace",False),
                                  ("ret",False),("up",False),("down",False),("left",False),("right",False)]
                            if args.keyboard_fail and not keyboard_retry: send_qmp_key(qmp,"b")
                            elif not args.keyboard_timeout:
                                for i,(key,shift) in enumerate(keys,1):
                                    wait_for(serial,lambda s: f"keyboard-test: step={i} " in s,process,40)
                                    if args.keyboard_fail and keyboard_retry:
                                        send_qmp_key(qmp,"b");time.sleep(.2)
                                        wait_for(serial,lambda s:f"keyboard-test: retry step={i} " in s,process,10)
                                    time.sleep(.2) # Release the previous HID report before the next step.
                                    if i in (3,4):
                                        send_qmp_key(qmp,"caps_lock");time.sleep(.2)
                                    send_qmp_key(qmp,key,shift)
                    if battery_capture:
                        text=wait_for(serial,lambda s:("laptop-capture: returning to Ubuntu" if auto_return else "laptop-capture: HALTED") in s,process,args.boot_wait)
                        assert "battery: REFUSED platform/resource ownership preflight" in text
                        assert battery_marker+": returned=yes clean=NO" in text
                        assert "laptop-capture: saved=yes unmounted=yes" in text
                        assert ("laptop-capture: completed=yes" if ("srvros.intel-lifetime=fixture" in text or "srvros.intel-memory=fixture" in text) else "laptop-capture: completed=NO") in text
                        assert "battery-native: REFUSED check=pci-gpu" in text
                        assert "battery: phase=" not in text
                        if battery_home_work or battery_home_desktop or battery_home_transitions:
                            assert "battery-workspace-controls: complete=NO" in text
                            assert "battery-home-desktop: logger_retired=yes final_deferred=yes" in text
                            assert text.index("battery-workspace-hold: released") < text.index("workspace: unmounted; USB writes disabled")
                            assert text.count("workspace: ready at") == 1
                        elif battery_home or battery_home_session:
                            assert "laptop-capture: battery Home mounted=yes logging-paused=yes fault-reset=disabled" in text
                            assert ("battery-workspace-controls: complete=NO" if battery_home_session else "battery-home: outcome=unavailable") in text
                            assert text.index("battery-workspace-hold: released") < text.index("workspace: unmounted; USB writes disabled")
                            assert text.count("workspace: ready at") == 1
                        elif auto_return:
                            assert "laptop-capture: battery media parked=yes fault-reset=armed" in text
                            assert text.index("workspace: unmounted; USB writes disabled") < text.index("battery: REFUSED")
                            assert text.count("workspace: ready at") == 2
                        else:
                            assert "laptop-capture: returning" not in text
                            from desktop_foundation_smoke import QMP
                            ui=QMP(qmp_path);ui.call("quit");process.wait(timeout=10)
                    elif wifi_firmware and not auto_return:
                        text=wait_for(serial,lambda s:"laptop-capture: HALTED" in s,process,args.boot_wait)
                        assert "laptop-capture: saved=yes unmounted=yes" in text
                        assert "wifi-held: logging=1" in text
                        assert "Hold the power button until off" in text
                        assert "laptop-capture: returning" not in text and process.poll() is None
                        from desktop_foundation_smoke import QMP
                        ui=QMP(qmp_path);ui.call("quit");process.wait(timeout=10)
                    else:
                        text=wait_for(serial,lambda s:"laptop-capture: returning to Ubuntu" in s,process,args.boot_wait)
                        assert "laptop-capture: saved=yes unmounted=yes" in text
                    if battery_preflight: assert "battery-preflight: REFUSED identity/resources; no register access" in text
                    elif not (audio_listen or storage_only_capture or idle_capture or aml_capture or desktop_idle_capture or battery_capture or cpu_load_capture or wifi_capture or rtl8188cu or rtl8822bu or posix_capture or ap_capture or intel_display_capture or hsw_capture or hfw_capture): assert "laptop-probe: unsupported chipset; no register access" in text
                    if intel_display_capture:
                        assert "intel-display-observe: boot result=identity-refused" in text
                        assert "ordinary Intel initializer skipped; no capture PCI writes" in text
                        assert "intel-gfx: intel-" not in text and "laptop-probe: read-only" not in text
                        assert ("laptop-capture: completed=yes" if ("srvros.intel-lifetime=fixture" in text or "srvros.intel-memory=fixture" in text) else "laptop-capture: completed=NO") in text
                    if keyboard_retry and args.keyboard_fail: assert "keyboard-test: retries=10" in text
                    if keyboard_retry and args.keyboard_timeout: assert "keyboard-test: timeout step=1 limit_seconds=90" in text
                    if keyboard_capture:
                        assert ("keyboard-test: result=FAIL passed=0" if keyboard_negative else "keyboard-test: result=PASS passed=10") in text
                    if args.workspace_table == "gpt":
                        assert "block: registered GPT partition usb0p1" in text
                    if idle_capture:
                        measured=re.search(r"idle-capture: elapsed_us=(\d+) sampled_ticks=(\d+) idle_ticks=(\d+).*completed=yes",text)
                        assert measured and int(measured[1])>=59000000
                        assert 0<int(measured[3])<=int(measured[2])
                        assert "srvros.aml=probe" not in text
                    if desktop_idle_capture or posix_capture:
                        from hardware_desktop import desktop_idle_sample
                        assert desktop_idle_sample(text) is not None
                        assert "srvros.aml=probe" not in text and "deskd: exited" in text
                    assert not has_fatal_exception(text)
                    assert process.wait(timeout=30)==0 # -no-reboot exits only after guest reset.
                    with stick.open("rb") as stream:
                        stream.seek(2048*512);volume.write_bytes(stream.read(128*1024*1024))
                    check_clean_image(volume);stored=ExfatFixture(volume.read_bytes())
                    folder=re.search(r"workspace-log: directory=(/work/[^ ]+) ",text)[1].removeprefix("/work/")
                    for filename in ("boot.log","exit.log"):
                        contents=stored.read(folder+"/"+filename)
                        assert release.encode() in contents
                        if keyboard_capture and filename=="exit.log":
                            assert (b"keyboard-test: result=FAIL passed=0" if keyboard_negative else b"keyboard-test: result=PASS passed=10") in contents
                        if not (audio_listen or storage_only_capture or idle_capture or aml_capture or desktop_idle_capture or battery_capture or cpu_load_capture or wifi_capture or rtl8188cu or rtl8822bu or posix_capture or ap_capture or intel_display_capture or hsw_capture or hfw_capture):
                            assert (b"battery-preflight: REFUSED identity/resources; no register access" if battery_preflight else b"laptop-probe: unsupported chipset") in contents
                            assert b"USB INPUT DIAGNOSTIC" in contents
                            assert b"xhci: vendor=" in contents
                            assert b"input-usb: dev slot=" in contents
                            assert b"Expected internal keyboard: 05ac:0291" not in contents
                        (logs/("laptop-capture-"+filename)).write_bytes(contents)
                    exit_log=stored.read(folder+"/exit.log")
                    assert b"laptop-capture: diagnostics collected" in exit_log
                    if rtl8822bu:
                        assert b"rtl8822bu-probe: result=absent register_writes=0 firmware=0 rf=0" in exit_log
                        assert b"rtl8822bu-identity:" not in exit_log
                        if manifest["config_version"].startswith(("ram-usb-rtl8822bu-v2-", "ram-usb-rtl8822bu-v3-", "ram-usb-rtl8822bu-v4-", "ram-usb-rtl8822bu-v5-")):
                            assert b"rtl8822bu-firmware: result=identity bytes=0 packets=0" in exit_log
                            assert b"rtl8822bu-firmware-progress:" not in exit_log
                        if manifest["config_version"].startswith(("ram-usb-rtl8822bu-v3-", "ram-usb-rtl8822bu-v4-", "ram-usb-rtl8822bu-v5-")):
                            assert b"rtl8822bu-board: result=not-run" in exit_log
                            assert b"rtl8822bu-board-entry:" not in exit_log
                        if manifest["config_version"].startswith(("ram-usb-rtl8822bu-v4-", "ram-usb-rtl8822bu-v5-")):
                            assert b"rtl8822bu-phy: result=not-run writes=0" in exit_log
                        if manifest["config_version"].startswith("ram-usb-rtl8822bu-v5-"):
                            assert b"rtl8822bu-passive: result=not-run" in exit_log
                        if manifest["config_version"].startswith(("ram-usb-rtl8822bu-v6-", "ram-usb-rtl8822bu-v7-", "ram-usb-rtl8822bu-v8-", "ram-usb-rtl8822bu-v9-", "ram-usb-rtl8822bu-v10-")):
                            assert b"rtl8822bu-station-skipped: reason=journal-unavailable" in exit_log
                            assert b"rtl8822bu-firmware: result=" not in exit_log
                            assert b"rtl8822bu-station-tx:" not in exit_log
                            assert b"rtl8822bu-wpa2: result=credential" not in exit_log
                        if manifest["config_version"].startswith(("ram-usb-rtl8822bu-v7-", "ram-usb-rtl8822bu-v8-", "ram-usb-rtl8822bu-v9-", "ram-usb-rtl8822bu-v10-")):
                            assert b"rtl8822bu-desktop-final: connections=0 disconnects=0 return_safe=1 complete=0" in exit_log
                        assert b"laptop-capture: completed=NO" in exit_log
                    if rtl8188cu:
                        assert b"rtl8188cu-probe: result=absent register_writes=0 firmware=0 rf=0" in exit_log
                        assert b"laptop-capture: completed=NO" in exit_log
                        assert b"wifi-firmware: slot=" not in exit_log and b"rtl8188cu-identity:" not in exit_log
                        if manifest["config_version"].startswith(("ram-usb-rtl8188cu-v2-","ram-usb-rtl8188cu-v3-","ram-usb-rtl8188cu-v4-","ram-usb-rtl8188cu-v5-")):
                            assert b"rtl8188cu-firmware: result=identity bytes=0" in exit_log
                            assert b"rtl8188cu-firmware-progress:" not in exit_log
                        if manifest["config_version"].startswith(("ram-usb-rtl8188cu-v4-","ram-usb-rtl8188cu-v5-")):
                            assert b"rtl8188cu-wpa2: phase=admission" in exit_log
                            assert b"auth_tx=0 auth=0 assoc_tx=0 assoc=0" in exit_log
                        if manifest["config_version"].startswith("ram-usb-rtl8188cu-v5-"):
                            assert b"rtl8188cu-ip: opened=0 tx=0 completed=0" in exit_log
                        if manifest["config_version"].startswith(("ram-usb-rtl8188cu-v3-","ram-usb-rtl8188cu-v4-","ram-usb-rtl8188cu-v5-")):
                            assert b"rtl8188cu-passive: result=admission writes=0" in exit_log
                        if manifest["config_version"].startswith("ram-usb-rtl8188cu-v6-"):
                            assert b"rtl8188cu-desktop-final: connections=0 disconnects=0 return_safe=1 complete=0" in exit_log
                            assert b"rtl8188cu-firmware-progress:" not in exit_log
                    if wifi_capture:
                        if wifi_5ghz_prereq:
                            assert b"wifi-5ghz-prereq-progress:" in exit_log
                            assert b"wifi-5ghz-prereq: status=" not in exit_log and b"deskd:" not in exit_log
                            assert (b"tail_limit=4194304" if manifest["config_version"].startswith(("ram-usb-wifi-fw-v138-","ram-usb-wifi-fw-v139-","ram-usb-wifi-fw-v140-","ram-usb-wifi-fw-v142-","ram-usb-wifi-fw-v143-","ram-usb-wifi-fw-v147-","ram-usb-wifi-fw-v148-","ram-usb-wifi-fw-v149-","ram-usb-wifi-fw-v150-","ram-usb-wifi-fw-v151-","ram-usb-wifi-fw-v152-","ram-usb-wifi-fw-v153-","ram-usb-wifi-fw-v154-","ram-usb-wifi-fw-v155-","ram-usb-wifi-fw-v156-","ram-usb-wifi-fw-v144-","ram-usb-wifi-fw-v145-","ram-usb-wifi-fw-v146-")) else b"tail_limit=2097152" if manifest["config_version"].startswith(("ram-usb-wifi-fw-v116-","ram-usb-wifi-fw-v117-","ram-usb-wifi-fw-v118-","ram-usb-wifi-fw-v119-","ram-usb-wifi-fw-v120-","ram-usb-wifi-fw-v121-","ram-usb-wifi-fw-v122-","ram-usb-wifi-fw-v123-","ram-usb-wifi-fw-v124-","ram-usb-wifi-fw-v125-","ram-usb-wifi-fw-v126-","ram-usb-wifi-fw-v127-","ram-usb-wifi-fw-v128-","ram-usb-wifi-fw-v129-","ram-usb-wifi-fw-v130-","ram-usb-wifi-fw-v131-","ram-usb-wifi-fw-v132-","ram-usb-wifi-fw-v133-","ram-usb-wifi-fw-v134-","ram-usb-wifi-fw-v135-","ram-usb-wifi-fw-v136-","ram-usb-wifi-fw-v137-","ram-usb-wifi-fw-v138-")) else b"tail_limit=1048576") in exit_log
                        if wifi_ui_capture:
                            if manifest["config_version"].startswith("ram-usb-wifi-fw-v107-"):
                                assert b"wifi-channel-diagnosis: completed=NO" in exit_log and b"desktop_opened=0 network_data_out=0" in exit_log
                                assert b"wifi-ui-capture:" not in exit_log and b"deskd:" not in exit_log
                            else:assert b"wifi-ui-capture: admitted=0" in exit_log
                            assert b"wifi-ui-capture: opening Help" not in exit_log
                        if wifi_http5:verify_http5_absent_radio(exit_log)
                        if wifi_early5:verify_early5_absent_radio(exit_log)
                        if wifi_http_reconnect5:verify_http_reconnect5_absent_radio(exit_log)
                        elif wifi_reconnect5:verify_reconnect5_absent_radio(exit_log)
                        if wifi_firmware:
                            expected=(b"wifi-desktop5-capture: complete=0 launched=0" if wifi_desktop_owner
                                      else b"wifi-firmware-capture: completed=NO")
                            assert expected in exit_log
                            assert b"wifi-firmware: slot=" not in exit_log
                        if wifi_calibration:
                            assert b"wifi-calibration-capture: completed=NO" in exit_log
                            assert b"wifi-calibration-data:" not in exit_log
                        assert b"wifi-capture: identity=unavailable; connectivity NOT_TESTED" in exit_log
                        assert b"laptop-capture: completed=NO" in exit_log
                        assert b"srvros.usb-wifi=probe" in exit_log
                        assert b"srvros.aml=probe" not in exit_log
                    if hfw_capture:
                        from hardware_haswell_firmware import firmware_result
                        exit_log=shared_receipt(stored.read(folder+"/exit.log").decode())
                        result=firmware_result(shared_receipt(exit_log))
                        assert result and result['status']=='REFUSED' and result['source_status']==2
                        assert 'laptop-capture: completed=NO' in exit_log
                        if manifest['config_version'].startswith(HFW_PROFILES[1:]):
                            from hardware_haswell_cache import cache_result
                            if manifest['config_version'].startswith(('ram-usb-v4-hfw-','ram-usb-v5-hfw-','ram-usb-v6-hfw-','ram-usb-v7-hfw-','ram-usb-v8-hfw-')):
                                from hardware_haswell_alias import alias_preinit_result
                                assert alias_preinit_result(exit_log)['status']=='REFUSED'
                                assert text.index('hsw-alias-progress: capturing before')<text.index('init: started pid=')<text.index('hsw-alias:')
                            if manifest['config_version'].startswith(('ram-usb-v5-hfw-','ram-usb-v6-hfw-','ram-usb-v7-hfw-','ram-usb-v8-hfw-')):
                                from hardware_haswell_ecam import ecam_result
                                ecam_log=stored.read(folder+'/ecam.log').decode()
                                result=ecam_result(ecam_log,exit_log,folder.split('/')[-1])
                                assert result and result['status']=='REFUSED' and not result['source_completed']
                                assert text.index('ecam-boot-progress:')<text.index('pci:')<text.index('hsw-alias-progress:')
                                (logs/'laptop-capture-ecam.log').write_text(ecam_log)
                                if manifest['config_version'].startswith('ram-usb-v8-hfw-'):
                                    from hardware_air61_register_sample import sample_result
                                    read_log=stored.read(folder+'/window.log').decode()
                                    w=sample_result(read_log,ecam_log,exit_log,folder.split('/')[-1])
                                    assert w and w['status']=='REFUSED' and not w['source_completed'] and w['target_reads']==0
                                    assert text.index('hsw-alias-progress:')<text.index('init: started pid=')
                                    (logs/'laptop-capture-sample.log').write_text(read_log)
                                if manifest['config_version'].startswith('ram-usb-v7-hfw-'):
                                    from hardware_air61_read_qualification import read_result
                                    read_log=stored.read(folder+'/window.log').decode()
                                    w=read_result(read_log,ecam_log,exit_log,folder.split('/')[-1])
                                    assert w and w['status']=='REFUSED' and not w['source_completed']
                                    assert text.index('hsw-alias-progress:')<text.index('init: started pid=')
                                    (logs/'laptop-capture-read.log').write_text(read_log)
                                if manifest['config_version'].startswith('ram-usb-v6-hfw-'):
                                    from hardware_air61_window import window_result
                                    window_log=stored.read(folder+'/window.log').decode()
                                    w=window_result(window_log,ecam_log,exit_log,folder.split('/')[-1])
                                    assert w and w['status']=='REFUSED' and not w['source_completed']
                                    (logs/'laptop-capture-window.log').write_text(window_log)
                            if manifest['config_version'].startswith('ram-usb-v3-hfw-'):
                                from hardware_haswell_alias import alias_result
                                assert alias_result(exit_log)['status']=='REFUSED'
                            cache=cache_result(exit_log)
                            assert cache and cache['status']=='REFUSED' and cache['source_status']==2
                            assert 'hsw-cache-progress: read-only Air6,1 CPU/cache and page-table RAM' in exit_log
                        else:
                            assert 'hsw-firmware-progress: exact Air6,1' in exit_log
                    if hsw_capture:
                        exit_log=shared_receipt(stored.read(folder+"/exit.log").decode())
                        from hardware_haswell_backing import backing_result
                        result=backing_result(shared_receipt(exit_log))
                        assert result and result['status']=='REFUSED' and result['source_status']==2
                        if air61_session:
                            assert "srvros.desktop=session" in exit_log
                            assert "deskd: gfx-present end" in exit_log
                            assert "air61-home:" not in exit_log
                            if manifest["config_version"].startswith(("ram-usb-v6-air61-home-", "ram-usb-v7-air61-home-")):
                                wifi = "profiles" if manifest["config_version"].startswith("ram-usb-v7-") else "home"
                                assert "srvros.air61-wifi=" + wifi in exit_log
                                assert "air-bcm4360:" not in exit_log and "Input is hidden." not in exit_log
                            if manifest["config_version"].startswith(("ram-usb-v2-air61-home-", "ram-usb-v3-air61-home-", "ram-usb-v4-air61-home-", "ram-usb-v5-air61-home-", "ram-usb-v6-air61-home-", "ram-usb-v7-air61-home-")):
                                trial = manifest["config_version"].startswith("ram-usb-v3-air61-home-")
                                assert ("srvros.hsw-wake=home-idle-trial" in exit_log) == trial
                                adaptive = manifest["config_version"].startswith("ram-usb-v4-air61-home-")
                                assert ("srvros.hsw-wake=home-adaptive-trial" in exit_log) == adaptive
                                ordinary = manifest["config_version"].startswith(("ram-usb-v5-air61-home-", "ram-usb-v6-air61-home-", "ram-usb-v7-air61-home-"))
                                assert ("srvros.hsw-wake=home-adaptive " in exit_log) == ordinary
                                assert ("srvros.hsw-wake=kernel-bit-once" in exit_log) == (not trial and not adaptive and not ordinary)
                                assert "hsw-home-adaptive:" not in exit_log
                                assert "hsw-adaptive:" not in exit_log
                                assert "hsw-home-idle:" not in exit_log
                                assert "srvros.air61-services=home" in exit_log
                                assert "battery-monitor: auto_start=1 native=explicit-session" in exit_log
                                assert "battery-workspace-controls: complete=yes" in exit_log
                                assert "revoked=yes retired=yes mounted=yes native=explicit" in exit_log
                                assert "air61-services: completed=1" in exit_log
                                assert "air61-services: pwm_lease=" not in exit_log
                            if args.air61_sustained_drag:
                                intervals = [(int(a), int(b)) for a,b in re.findall(
                                    r"^desktop-drag-range: .* first_us=(\d+) last_us=(\d+)$", exit_log, re.M)]
                                saves = [(int(a), int(b)) for a,b in re.findall(
                                    r"^workspace-cost: version=3 name=session-[ab].log start_us=(\d+) end_us=(\d+)", exit_log, re.M)]
                                assert len(intervals)==1 and intervals[0][1]-intervals[0][0]>15000000, intervals
                                assert len(saves)>=2 and saves[0][0]>=intervals[0][1]+300000, saves
                                assert saves[1][0]-saves[0][0]>9500000, saves
                                stats=re.search(r"workspace-home: deferred_checks=(\d+) periodic_attempts=(\d+)",exit_log)
                                assert stats and int(stats[1])>40 and int(stats[2])==len(saves)
                                assert "forced=1" not in exit_log
                                if manifest["config_version"].startswith(("ram-usb-v5-air61-home-", "ram-usb-v6-air61-home-", "ram-usb-v7-air61-home-")):
                                    from air61_frames import check_vm
                                    report = check_vm(exit_log)
                                    (logs / "air61-slow-frames.json").write_text(json.dumps(report, indent=2)+"\n")
                            assert re.search(r"air61-fixture: prepared=1 frames=[1-9]\d* exited=1 clean=1", exit_log)
                            assert re.search(r"air61-system-end: services=\d+ retired=1", exit_log)
                        if manifest['config_version'].startswith('ram-usb-v2-hsw-'):assert result['source_version']==2
                        if manifest['config_version'].startswith(('ram-usb-v3-hsw-','ram-usb-v4-hsw-','ram-usb-v5-hsw-','ram-usb-v6-hsw-','ram-usb-v7-hsw-','ram-usb-v8-hsw-','ram-usb-v9-hsw-','ram-usb-v10-hsw-','ram-usb-v11-hsw-','ram-usb-v12-hsw-','ram-usb-v13-hsw-','ram-usb-v14-hsw-','ram-usb-v15-hsw-','ram-usb-v16-hsw-','ram-usb-v17-hsw-','ram-usb-v18-hsw-','ram-usb-v19-hsw-','ram-usb-v20-hsw-','ram-usb-v21-hsw-')):assert result['source_version']==3
                        if manifest['config_version'].startswith(('ram-usb-v18-hsw-','ram-usb-v19-hsw-','ram-usb-v20-hsw-','ram-usb-v21-hsw-')):
                            assert 'init: deferred=air61-desktop' in exit_log and 'init: started pid=' not in exit_log
                            assert 'air61-client: preinit=1 sole_root=1' in exit_log.splitlines()
                            if manifest["config_version"].startswith("ram-usb-v21-hsw-"):
                                from hardware_haswell_backing import desktop_home_observation
                                observed=desktop_home_observation(exit_log)
                                frames=observed["frames"]
                                assert any(observed["retries"]) and not observed["save_overlaps_drag"]
                                assert f'air61-fixture: prepared=1 frames={frames} exited=1 clean=1' in exit_log.splitlines()
                            else:
                                frames = 900 if manifest['config_version'].startswith('ram-usb-v20-hsw-') else 180
                                assert f'air61-fixture: prepared=1 frames={frames} exited=1 clean=1' in exit_log.splitlines()
                                from hardware_haswell_backing import desktop_window_observation
                                drag = manifest['config_version'].startswith(('ram-usb-v19-hsw-','ram-usb-v20-hsw-'))
                                desktop_window_observation(exit_log, drag=drag)
                                if frames == 900:
                                    from hardware_haswell_backing import desktop_service_observation
                                    desktop_service_observation(exit_log)
                                assert f'deskd: exited frames={frames} ' in exit_log
                            assert exit_log.index('deskd: gfx-present begin') < exit_log.index('deskd: gfx-present end')
                            assert 'srvros.hsw-bind=two-private srvros.hsw-flip=desktop-and-return' in exit_log
                            assert 'hsw-desktop:' not in exit_log and 'hsw-flip:' not in exit_log and 'hsw-bind:' not in exit_log
                        if manifest['config_version'].startswith('ram-usb-v17-hsw-'):
                            assert 'srvros.hsw-bind=two-private srvros.hsw-flip=motion-and-return' in exit_log
                            assert 'hsw-motion:' not in exit_log and 'hsw-flip:' not in exit_log and 'hsw-bind:' not in exit_log
                        if manifest['config_version'].startswith('ram-usb-v16-hsw-'):
                            assert 'srvros.hsw-flip=pattern-and-return' in exit_log and 'hsw-flip:' not in exit_log
                        if manifest['config_version'].startswith(('ram-usb-v15-hsw-','ram-usb-v16-hsw-')):
                            assert 'srvros.hsw-bind=rehearse-one' in exit_log and 'hsw-bind:' not in exit_log
                        if manifest['config_version'].startswith(('ram-usb-v14-hsw-','ram-usb-v15-hsw-','ram-usb-v16-hsw-','ram-usb-v17-hsw-','ram-usb-v18-hsw-','ram-usb-v19-hsw-','ram-usb-v20-hsw-','ram-usb-v21-hsw-')):
                            assert 'srvros.hsw-bcs=disable-idle-once' in exit_log and 'hsw-park' not in exit_log
                        if manifest['config_version'].startswith(('ram-usb-v13-hsw-','ram-usb-v14-hsw-','ram-usb-v15-hsw-','ram-usb-v16-hsw-','ram-usb-v17-hsw-','ram-usb-v18-hsw-','ram-usb-v19-hsw-','ram-usb-v20-hsw-','ram-usb-v21-hsw-')):
                            if manifest['config_version'].startswith('ram-usb-v16-hsw-stationary-'):
                                three = manifest['config_version'].startswith('ram-usb-v16-hsw-stationary-three-')
                                assert ('srvros.hsw-wake=stationary-three' in exit_log) == three
                                assert ('srvros.hsw-wake=stationary-cycle' in exit_log) != three
                                assert 'hsw-stationary:' not in exit_log and 'srvros.hsw-wake=kernel-bit-once' not in exit_log
                            else:
                                assert 'srvros.hsw-wake=kernel-bit-once' in exit_log
                            assert not any(line.startswith(('hsw-power','hsw-engine','hsw-arb')) for line in exit_log.splitlines())
                        if manifest['config_version'].startswith(('ram-usb-v12-hsw-','ram-usb-v13-hsw-','ram-usb-v14-hsw-','ram-usb-v15-hsw-','ram-usb-v16-hsw-','ram-usb-v17-hsw-','ram-usb-v18-hsw-','ram-usb-v19-hsw-','ram-usb-v20-hsw-','ram-usb-v21-hsw-')):
                            assert 'srvros.hsw-opregion=observe' in exit_log and 'hsw-opregion:' not in exit_log
                        if manifest['config_version'].startswith(('ram-usb-v11-hsw-','ram-usb-v12-hsw-','ram-usb-v13-hsw-','ram-usb-v14-hsw-','ram-usb-v15-hsw-','ram-usb-v16-hsw-','ram-usb-v17-hsw-','ram-usb-v18-hsw-','ram-usb-v19-hsw-','ram-usb-v20-hsw-','ram-usb-v21-hsw-')):
                            assert 'srvros.hsw-gt=observe' in exit_log and 'hsw-gt:' not in exit_log
                        if manifest['config_version'].startswith(('ram-usb-v10-hsw-','ram-usb-v11-hsw-','ram-usb-v12-hsw-','ram-usb-v13-hsw-','ram-usb-v14-hsw-','ram-usb-v15-hsw-','ram-usb-v16-hsw-','ram-usb-v17-hsw-','ram-usb-v18-hsw-','ram-usb-v19-hsw-','ram-usb-v20-hsw-','ram-usb-v21-hsw-')):
                            assert 'srvros.hsw-flush=cpu-only' in exit_log
                            assert 'hsw-flush:' not in exit_log and 'hsw-timing:' not in exit_log
                        if manifest['config_version'].startswith(('ram-usb-v9-hsw-','ram-usb-v10-hsw-','ram-usb-v11-hsw-','ram-usb-v12-hsw-','ram-usb-v13-hsw-','ram-usb-v14-hsw-','ram-usb-v15-hsw-','ram-usb-v16-hsw-','ram-usb-v17-hsw-','ram-usb-v18-hsw-','ram-usb-v19-hsw-','ram-usb-v20-hsw-','ram-usb-v21-hsw-')):
                            assert 'srvros.hsw-copy=cpu-only' in exit_log and 'hsw-copy:' not in exit_log
                        if manifest['config_version'].startswith(('ram-usb-v8-hsw-','ram-usb-v9-hsw-','ram-usb-v10-hsw-','ram-usb-v11-hsw-','ram-usb-v12-hsw-','ram-usb-v13-hsw-','ram-usb-v14-hsw-','ram-usb-v15-hsw-','ram-usb-v16-hsw-','ram-usb-v17-hsw-','ram-usb-v18-hsw-','ram-usb-v19-hsw-','ram-usb-v20-hsw-','ram-usb-v21-hsw-')):
                            assert 'srvros.hsw-ram=observe' in exit_log
                            assert not any(line.startswith(('hsw-ram:', 'hsw-free:')) for line in exit_log.splitlines())
                        if manifest['config_version'].startswith(('ram-usb-v7-hsw-','ram-usb-v8-hsw-','ram-usb-v9-hsw-','ram-usb-v10-hsw-','ram-usb-v11-hsw-','ram-usb-v12-hsw-','ram-usb-v13-hsw-','ram-usb-v14-hsw-','ram-usb-v15-hsw-','ram-usb-v16-hsw-','ram-usb-v17-hsw-','ram-usb-v18-hsw-','ram-usb-v19-hsw-','ram-usb-v20-hsw-','ram-usb-v21-hsw-')):
                            assert 'srvros.hsw-physical=observe' in exit_log
                            assert not any(line.startswith(('hsw-physical:', 'hsw-span:')) for line in exit_log.splitlines())
                        if manifest['config_version'].startswith(('ram-usb-v6-hsw-','ram-usb-v7-hsw-','ram-usb-v8-hsw-','ram-usb-v9-hsw-','ram-usb-v10-hsw-','ram-usb-v11-hsw-','ram-usb-v12-hsw-','ram-usb-v13-hsw-','ram-usb-v14-hsw-','ram-usb-v15-hsw-','ram-usb-v16-hsw-','ram-usb-v17-hsw-','ram-usb-v18-hsw-','ram-usb-v19-hsw-','ram-usb-v20-hsw-','ram-usb-v21-hsw-')):
                            assert 'srvros.hsw-route=observe' in exit_log and 'hsw-route' not in exit_log.replace('srvros.hsw-route=observe','')
                        if manifest['config_version'].startswith(('ram-usb-v5-hsw-','ram-usb-v6-hsw-','ram-usb-v7-hsw-','ram-usb-v8-hsw-','ram-usb-v9-hsw-','ram-usb-v10-hsw-','ram-usb-v11-hsw-','ram-usb-v12-hsw-','ram-usb-v13-hsw-','ram-usb-v14-hsw-','ram-usb-v15-hsw-','ram-usb-v16-hsw-','ram-usb-v17-hsw-','ram-usb-v18-hsw-','ram-usb-v19-hsw-','ram-usb-v20-hsw-','ram-usb-v21-hsw-')):
                            assert 'srvros.hsw-table=observe' in exit_log and 'hsw-table' not in exit_log.replace('srvros.hsw-table=observe','')
                        if manifest['config_version'].startswith(('ram-usb-v4-hsw-','ram-usb-v5-hsw-','ram-usb-v6-hsw-','ram-usb-v7-hsw-','ram-usb-v8-hsw-','ram-usb-v9-hsw-','ram-usb-v10-hsw-','ram-usb-v11-hsw-','ram-usb-v12-hsw-','ram-usb-v13-hsw-','ram-usb-v14-hsw-','ram-usb-v15-hsw-','ram-usb-v16-hsw-','ram-usb-v17-hsw-','ram-usb-v18-hsw-','ram-usb-v19-hsw-','ram-usb-v20-hsw-','ram-usb-v21-hsw-')):
                            assert 'srvros.hsw-slots=observe' in exit_log
                            assert 'hsw-backing-progress: system/board mismatch' in exit_log
                            assert result['maps']==0 and not result['retained'] and 'hsw-slots:' not in exit_log
                        assert 'hsw-backing-progress: exact Air6,1' in exit_log
                        assert 'laptop-capture: completed=NO' in exit_log
                    if ap_capture:
                        from hardware_ap_owner import ap_owner_result
                        exit_log=shared_receipt(stored.read(folder+"/exit.log").decode())
                        result=ap_owner_result(exit_log)
                        if ap_timer:
                            from hardware_ap_owner import air71_timer_result
                            if args.ap_inject=="rtc-missing":
                                assert "ap-step: 61 " in exit_log and "ap-step: 62 " not in exit_log
                                assert "ap-rtc: mode=vm-poll edges=0 gap=0 post=0 restored=1 rounds=0 fault=0" in exit_log
                                assert "ap-idle:" not in exit_log and "laptop-capture: completed=NO" in exit_log
                                assert "delivered=33 irqs=33 restored=1 pass=0" in exit_log
                            elif args.ap_inject or args.ap_cpus!=4:
                                assert "ap-timer:" not in exit_log and "laptop-capture: completed=NO" in exit_log
                            else:
                                assert air71_timer_result(exit_log,vm=True,single=ap_single,cycles=ap_cycles,allidle=ap_allidle) and "laptop-capture: completed=yes" in exit_log
                                assert air71_timer_result(exit_log,single=ap_single,cycles=ap_cycles,allidle=ap_allidle) is None
                        if air72_peer:
                            from hardware_ap_c3 import air72_peer_result
                            peer_result=air72_peer_result(exit_log, vm=True)
                            assert air72_peer_result(exit_log) is None
                            if args.ap_cpus!=4 or args.ap_inject:
                                assert peer_result is None and "laptop-capture: completed=NO" in exit_log
                            else:
                                assert peer_result and peer_result["secondary_core_c3_bp"] is None
                        if args.ap_cpus in (1,6) or (air72_peer and args.ap_cpus!=4):
                            assert result is None and "ap-owner: v=1 admitted=0 reason=identity-topology" in exit_log
                        elif air72_peer and args.ap_inject and args.ap_inject.startswith("c3-"):
                            assert "ap-c3: v=1 mode=vm-simulation" in exit_log
                            assert "completed=NO retained=yes" in exit_log
                            retired=re.findall(r"^ap-owner-cpu: .* rounds=32 .* state=(\d+) fault=(\d+) waits=",exit_log,re.M)
                            expected=[("2","0")]*2+[("3","1") if args.ap_inject=="c3-fault" else ("2","0")]
                            assert sorted(retired)==expected
                        elif args.ap_inject and args.ap_inject!="rtc-missing":
                            assert result is None and "ap-owner: completed=NO" in exit_log
                            assert ("state=3 fault=1" if args.ap_inject=="fault" else "rounds=0") in exit_log
                        else: assert result and result['mode']=='vm' and result['cpus']==args.ap_cpus
                    if battery_preflight:
                        exit_log=shared_receipt(stored.read(folder+"/exit.log").decode())
                        from hardware_desktop import battery_preflight_result
                        assert battery_preflight_result(exit_log) is None
                        assert "battery-preflight: complete" not in exit_log
                        assert "aml-probe:" not in exit_log and "battery-native:" not in exit_log
                    if battery_capture:
                        exit_log=stored.read(folder+"/exit.log")
                        assert (battery_marker+": returned=yes clean=NO").encode() in exit_log
                        assert b"battery: REFUSED platform/resource ownership preflight" in exit_log
                    if battery_filesystem:
                        exit_log=stored.read(folder+"/exit.log")
                        assert b"workspace-image: revoked clean=yes" in exit_log
                        assert stored.read('srvros-work/battery-fs.img')==inner.read_bytes()
                        assert b"battery-filesystem: PASS" not in exit_log
                    if battery_usb_write:
                        exit_log=stored.read(folder+"/exit.log")
                        assert b"workspace-scratch: revoked clean=yes" in exit_log
                        prepared=re.search(rb"workspace-scratch: prepared path=(/work/srvros-work/battery-io-[0-9a-f]{16}\.bin) raw_offset=\d+ bytes=4096; unmounted=yes aliases=revoked",exit_log)
                        assert prepared and len(stored.read(prepared[1].decode().removeprefix("/work/")))==4096
                        assert b"battery-usb-write: PASS" not in exit_log
                    if cpu_load_capture:
                        exit_log=shared_receipt(stored.read(folder+"/exit.log").decode())
                        assert "cpu-load: completed=NO reason=thermal-unavailable-or-stale" in exit_log
                        assert "cpu-load: completed=yes" not in exit_log and "cpu-load: phase=load" not in exit_log
                        assert "cpu-load-capture: returned=yes" in exit_log
                        assert "srvros.aml" not in exit_log
                        from hardware_desktop import device_summaries
                        power=device_summaries(exit_log)["power"]
                        assert power["power_state"]==1 and power["samples"]==0 and power["flags"]==0
                        from hardware_cpu_load import load_result
                        assert load_result(exit_log)["completed"] is False
                        if manifest["config_version"].startswith(("ram-usb-v1-mwait-","ram-usb-v1-ap-c3-","ram-usb-v1-ap-package-","ram-usb-v1-ap-platform-")):
                            from hardware_cpu_load import mwait_result
                            assert mwait_result(exit_log)=={'status':'refused','fallback':'hlt'}
                            assert ('srvros.idle=mwait-c3-test' if manifest['config_version'].startswith(('ram-usb-v1-mwait-c3-','ram-usb-v1-ap-c3-','ram-usb-v1-ap-package-','ram-usb-v1-ap-platform-')) else 'srvros.idle=mwait-wakeup-test') in exit_log
                    if coord_capture:
                        from hardware_ap_c3 import ap_c3_result
                        result=ap_c3_result(exit_log)
                        if args.ap_c3_sim and args.ap_cpus==4 and not args.ap_inject:
                            assert result and result['mode']=='vm-simulation'
                            if manifest['config_version'].startswith(('ram-usb-v1-ap-package-','ram-usb-v1-ap-platform-')):
                                assert 'ap-package: v=1 unavailable=vm policy_writes=0' in exit_log
                                assert 'ap-package-round:' not in exit_log and 'ap-package-pci:' not in exit_log
                            if manifest['config_version'].startswith('ram-usb-v1-ap-platform-'):
                                assert 'ap-platform: v=1 unavailable=vm policy_writes=0' in exit_log
                                assert 'ap-platform-ltr:' not in exit_log and 'ap-platform-gfx:' not in exit_log
                        elif args.ap_c3_sim and args.ap_cpus==4:
                            assert result is None
                            if args.ap_inject.startswith('c3-'):
                                # A startup timeout must not pass a later injected fault.
                                faults={'c3-missing':(3,), 'c3-early':(4,7), 'c3-fault':(4,7)}
                                summary=re.findall(r'^ap-c3: v=1 mode=vm-simulation epoch=1 rounds=0 fault=(\d+) config=0 limit_us=20000 completed=NO retained=yes$',exit_log,re.M)
                                assert len(summary)==1 and int(summary[0]) in faults[args.ap_inject]
                                peers=re.findall(r'^ap-owner-cpu: .* rounds=32 .* state=(\d+) fault=(\d+) waits=\d+$',exit_log,re.M)
                                assert len(peers)==3
                                assert sorted(peers)==([('2','0'),('2','0'),('3','1')] if args.ap_inject=='c3-fault' else [('2','0')]*3)
                            else:
                                assert 'ap-c3: v=1 mode=vm-simulation' in exit_log and 'completed=NO' in exit_log
                        else:
                            assert result is None and ('ap-c3: v=1 admitted=0' in exit_log or 'ap-owner: v=1 admitted=0' in exit_log)
                    if aml_capture:
                        exit_log=stored.read(folder+"/exit.log")
                        assert b"aml-capture: returned=yes clean=yes" in exit_log
                        assert re.search(rb"aml-probe: completed .*errors=0 denied=0 .*heap_remaining=0",exit_log)
                    if idle_capture:
                        exit_log=stored.read(folder+"/exit.log")
                        assert b"idle-capture: elapsed_us=" in exit_log and b"completed=yes" in exit_log
                        assert exit_log.count(b"workspace-scheduler:")>=5
                        for filename in ("session-a.log","session-b.log"):
                            contents=stored.read(folder+"/"+filename)
                            assert b"workspace-scheduler:" in contents
                            (logs/("laptop-capture-"+filename)).write_bytes(contents)
                    if intel_display_capture:
                        from intel_display_capture import capture_result
                        proof=capture_result(shared_receipt(stored.read(folder+"/exit.log").decode()))
                        assert proof and proof['status']=='identity-refused' and not proof['observation_complete']
                        assert not proof['scanout_ownership'] and not proof['rows']['observe'][0]['maps']
                        (logs/'intel-display-result.json').write_text(json.dumps(proof,indent=2)+"\n")
                        if peer_trial:
                            from intel_edp_peer_dma import checkpoint, result
                            pre = stored.read(folder+"/session-a.log").decode()
                            terminal = stored.read(folder+"/exit.log").decode()
                            assert checkpoint(pre, terminal, native=False, **peer_modes)
                            edp = result(terminal, native=False, **peer_modes)
                            assert edp['version'] == manifest['peer_dma_boot_version']
                            if boot.AIR_PEER in manifest['sha256']:
                                assert edp['peer_boot']['efi_preparation'] == dict(v=1, root=0, digest=0, matched=0, authority=0)
                            (logs/'intel-edp-peer-dma-result.json').write_text(json.dumps(edp, indent=2)+"\n")
                        elif manifest["config_version"].startswith(boot.EDP_CONFIGS[-1] + "flip-"):
                            from intel_edp_alias_flip import checkpoint, result
                            pre = stored.read(folder+"/session-a.log").decode()
                            terminal = stored.read(folder+"/exit.log").decode()
                            assert checkpoint(pre, terminal, native=False)
                            edp = result(terminal, native=False)
                            assert edp['version'] == manifest.get('alias_flip_version', 1)
                            (logs/'intel-edp-alias-flip-result.json').write_text(json.dumps(edp, indent=2)+"\n")
                        elif manifest["config_version"].startswith(boot.EDP_CONFIGS):
                            from intel_edp_baseline import checkpoint, result
                            pre = stored.read(folder+"/session-a.log").decode()
                            terminal = stored.read(folder+"/exit.log").decode()
                            cycle = manifest["config_version"].startswith(boot.EDP_CONFIGS[1:-1])
                            flr = manifest["config_version"].startswith(boot.EDP_CONFIGS[2:-1])
                            dark_well = manifest["config_version"].startswith(boot.EDP_CONFIGS[3])
                            pci_hold = manifest["config_version"].startswith(boot.EDP_CONFIGS[4])
                            dark_pwm = manifest["config_version"].startswith(boot.EDP_CONFIGS[5])
                            dark_pps = manifest["config_version"].startswith(boot.EDP_CONFIGS[6])
                            handoff = manifest["config_version"].startswith(boot.EDP_CONFIGS[-1])
                            drain = manifest["config_version"].startswith(boot.EDP_CONFIGS[-1] + "drain-")
                            trial = dict(cycle=cycle, flr=flr, dark_well=dark_well, pci_hold=pci_hold,
                                         dark_pwm=dark_pwm, dark_pps=dark_pps, handoff=handoff, drain=drain)
                            assert checkpoint(pre, terminal, native=False, **trial)
                            edp = result(terminal, native=False, **trial)
                            assert not edp["complete"] and not edp["retained"]
                            if handoff:
                                expected = manifest.get("span_handoff_version", 1)
                                assert edp["span_handoff"]["raw"]["v"] == expected
                            (logs/'intel-edp-baseline-result.json').write_text(json.dumps(edp,indent=2)+"\n")
                        if 'srvros.intel-memory=' in text:
                            from intel_memory import memory_result,verify_memory_checkpoint
                            memory=memory_result(shared_receipt(stored.read(folder+"/exit.log").decode()))
                            fixture='srvros.intel-memory=fixture' in text
                            assert memory and memory['kind']==('fixture' if fixture else 'native')
                            assert memory['complete']==fixture and not memory['hardware_ownership']
                            pre=stored.read(folder+'/session-a.log').decode()
                            assert verify_memory_checkpoint(pre,shared_receipt(stored.read(folder+'/exit.log').decode()))
                            (logs/'intel-memory-preflight.log').write_text(pre)
                            (logs/'intel-memory-result.json').write_text(json.dumps(memory,indent=2)+"\n")
                        if 'srvros.intel-lifetime=' in text:
                            from intel_scanout_lifetime import lifetime_result
                            lifetime=lifetime_result(shared_receipt(stored.read(folder+"/exit.log").decode()))
                            fixture='srvros.intel-lifetime=fixture' in text
                            assert lifetime and lifetime['kind']==('fixture' if fixture else 'native')
                            assert lifetime['complete']==fixture and lifetime['summary']['admitted']==int(fixture)
                            assert not lifetime['hardware_ownership'] and not lifetime['physical_tearfree']
                            (logs/'intel-lifetime-result.json').write_text(json.dumps(lifetime,indent=2)+"\n")
                            if fixture and manifest["config_version"].startswith("ram-usb-v2-intel-lifetime-fixture-"):
                                from scanout_publish_model import model_result
                                publication=model_result(shared_receipt(stored.read(folder+"/exit.log").decode()))
                                assert publication and publication['complete'] and not publication['dma_authority']
                                (logs/'scanout-publish-model-result.json').write_text(json.dumps(publication,indent=2)+"\n")
                        if 'srvros.intel-completion=read-only' in text:
                            from intel_completion_audit import completion_result
                            completion=completion_result(shared_receipt(stored.read(folder+"/exit.log").decode()))
                            assert completion and not completion['observation_complete'] and not completion['rows'] and not completion['contexts']
                            (logs/'intel-completion-result.json').write_text(json.dumps(completion,indent=2)+"\n")
                        if 'srvros.intel-bcs-reset=blitter-only' in text:
                            from intel_bcs_reset import bcs_result
                            result=bcs_result(shared_receipt(stored.read(folder+"/exit.log").decode()))
                            assert result and not result['complete'] and not result['summary']['attempts'] and not result['summary']['reset_attempts']
                            (logs/'intel-bcs-reset-result.json').write_text(json.dumps(result,indent=2)+"\n")
                        if 'srvros.intel-reset-ready=request-cancel' in text:
                            from intel_reset_ready import reset_ready_result
                            ready=reset_ready_result(shared_receipt(stored.read(folder+"/exit.log").decode()))
                            assert ready and not ready['complete'] and not ready['rows'] and not ready['controls'] and not ready['summary']['attempts']
                            (logs/'intel-reset-ready-result.json').write_text(json.dumps(ready,indent=2)+"\n")
                        if 'srvros.intel-readers=read-only' in text:
                            from intel_pinned_readers import reader_result
                            readers=reader_result(shared_receipt(stored.read(folder+"/exit.log").decode()))
                            assert readers and not readers['complete'] and not readers['summary']['maps'] and not readers['configs'] and not readers['planes']
                            (logs/'intel-pinned-readers-result.json').write_text(json.dumps(readers,indent=2)+"\n")
                        if 'srvros.intel-hda=lease-trial' in text:
                            from intel_hda_lease import lease_result
                            lease=lease_result(shared_receipt(stored.read(folder+"/exit.log").decode()))
                            assert lease and not lease['complete'] and not lease['summary']['attempts'] and not lease['phases']
                            assert all(lease['summary'][k] for k in ('compiled','policy','recipe','efi64','loader'))
                            assert not lease['lifetime']['checks'] and not lease['lifetime']['pin']
                            (logs/'intel-hda-lease-result.json').write_text(json.dumps(lease,indent=2)+"\n")
                        if 'srvros.intel-hda=owner-trial' in text:
                            from intel_hda_owner import owner_result
                            owner=owner_result(shared_receipt(stored.read(folder+"/exit.log").decode()))
                            assert owner and not owner['complete'] and not owner['summary']['attempts'] and not owner['phases']
                            assert all(owner['summary'][k] for k in ('compiled','policy','recipe','efi64','loader'))
                            (logs/'intel-hda-owner-result.json').write_text(json.dumps(owner,indent=2)+"\n")
                        if 'srvros.intel-hda=read-only' in text:
                            from intel_display_hda import hda_result
                            hda=hda_result(shared_receipt(stored.read(folder+"/exit.log").decode()))
                            assert hda and not hda['complete'] and not hda['summary']['maps'] and not hda['summary']['reads']
                            assert hda['summary']['compiled'] and hda['summary']['recipe'] and hda['summary']['efi64'] and hda['summary']['loader']
                            (logs/'intel-hda-result.json').write_text(json.dumps(hda,indent=2)+"\n")
                        if 'srvros.intel-wake=trial' in text:
                            from intel_gt_wake import native_wake_result,verify_wake_checkpoint
                            wake=native_wake_result(shared_receipt(stored.read(folder+"/exit.log").decode()))
                            if "srvros.intel-ring=vtd-drain-v1" in text:wake["summary"]["v"]=36
                            elif "srvros.intel-ring=source-audit-v1" in text:wake["summary"]["v"]=35
                            elif "srvros.intel-ring=source-engines-v1" in text:wake["summary"]["v"]=34
                            elif "srvros.intel-ring=source-requester-v1" in text:wake["summary"]["v"]=33
                            elif "srvros.intel-ring=startup-transfer-v1" in text:wake["summary"]["v"]=32
                            elif "srvros.intel-ring=startup-buffers-v1" in text:wake["summary"]["v"]=31
                            if 'srvros.intel-bcs-reset=held-blitter-only' in text:
                                from intel_engine_held_reset import held_reset_result
                                reset=held_reset_result(shared_receipt(stored.read(folder+"/exit.log").decode()))
                                assert reset and not reset['complete'] and not reset['summary']['attempts']
                                (logs/'intel-held-reset-result.json').write_text(json.dumps(reset,indent=2)+"\n")
                            if 'srvros.intel-ring=reset-v1' in text and 'srvros.intel-gpu-requester=hold' in text:
                                from intel_entry_requester import requester_result,verify_requester_checkpoint
                                final=shared_receipt(stored.read(folder+'/exit.log').decode())
                                proof=requester_result(final)
                                assert proof and not proof['complete'] and not proof['entry_reset']['entry']['summary']['borrowed'] and not proof['requester']['summary']['attempts']
                                assert verify_requester_checkpoint(stored.read(folder+'/session-a.log').decode(),final)
                                (logs/'intel-entry-requester-result.json').write_text(json.dumps(proof,indent=2)+'\n')
                            if 'srvros.intel-ring=reset-v1' in text and 'srvros.intel-gpu-requester=hold' not in text:
                                from intel_ring_reset import reset_result,verify_reset_checkpoint
                                final=shared_receipt(stored.read(folder+'/exit.log').decode())
                                ring=reset_result(final)
                                assert ring and not ring['complete'] and not ring['entry']['summary']['borrowed'] and not ring['entry']['summary']['store_calls'] and not ring['summary']['eligible']
                                assert verify_reset_checkpoint(stored.read(folder+'/session-a.log').decode(),final)
                                (logs/'intel-ring-reset-result.json').write_text(json.dumps(ring,indent=2)+'\n')
                            if 'srvros.intel-ring=vtd-drain-v1' in text:
                                from intel_vtd_native import drain_result,verify_drain_checkpoint
                                final=stored.read(folder+'/exit.log').decode()
                                proof=drain_result(final)
                                assert proof and not proof['complete'] and not proof['summary']['attempts'] and not proof['summary']['maps']
                                assert verify_drain_checkpoint(stored.read(folder+'/session-a.log').decode(),final)
                                (logs/'intel-vtd-drain-result.json').write_text(json.dumps(proof,indent=2)+'\n')
                            elif 'srvros.intel-ring=source-audit-v1' in text:
                                from intel_source_audit import audit_result,verify_audit_checkpoint
                                final=stored.read(folder+'/exit.log').decode()
                                proof=audit_result(final)
                                assert proof and not proof['complete'] and not proof['engines']['requester']['transfer']['buffers']['summary']['allocated']
                                assert not proof['summary']['pci_reads'] and not proof['summary']['plane_reads'] and not proof['summary']['cache_checks']
                                assert verify_audit_checkpoint(stored.read(folder+'/session-a.log').decode(),final)
                                (logs/'intel-source-audit-result.json').write_text(json.dumps(proof,indent=2)+'\n')
                            elif 'srvros.intel-ring=source-engines-v1' in text:
                                from intel_source_engines import engines_result,verify_engines_checkpoint
                                final=stored.read(folder+'/exit.log').decode()
                                proof=engines_result(final)
                                assert proof and not proof['complete'] and not proof['requester']['transfer']['buffers']['summary']['allocated']
                                assert not proof['summary']['attempts'] and not proof['summary']['native_reads']
                                assert verify_engines_checkpoint(stored.read(folder+'/session-a.log').decode(),final)
                                (logs/'intel-source-engines-result.json').write_text(json.dumps(proof,indent=2)+'\n')
                            elif 'srvros.intel-ring=source-requester-v1' in text:
                                from intel_source_requester import requester_result,verify_requester_checkpoint
                                final=stored.read(folder+'/exit.log').decode()
                                proof=requester_result(final)
                                assert proof and not proof['complete'] and not proof['transfer']['buffers']['summary']['allocated']
                                assert not proof['summary']['attempts'] and not proof['summary']['native_reads']
                                assert verify_requester_checkpoint(stored.read(folder+'/session-a.log').decode(),final)
                                (logs/'intel-source-requester-result.json').write_text(json.dumps(proof,indent=2)+'\n')
                            elif 'srvros.intel-ring=startup-transfer-v1' in text:
                                from intel_startup_transfer import transfer_result,verify_transfer_checkpoint
                                final=stored.read(folder+'/exit.log').decode()
                                proof=transfer_result(final)
                                assert proof and not proof['complete'] and not proof['buffers']['summary']['allocated']
                                assert verify_transfer_checkpoint(stored.read(folder+'/session-a.log').decode(),final)
                                (logs/'intel-startup-transfer-result.json').write_text(json.dumps(proof,indent=2)+'\n')
                            elif 'srvros.intel-ring=startup-buffers-v1' in text:
                                from intel_startup_buffers import buffers_result,verify_buffers_checkpoint
                                final=stored.read(folder+'/exit.log').decode()
                                proof=buffers_result(final)
                                assert proof and not proof['complete'] and not proof['summary']['allocated']
                                assert verify_buffers_checkpoint(stored.read(folder+'/session-a.log').decode(),final)
                                (logs/'intel-startup-buffers-result.json').write_text(json.dumps(proof,indent=2)+'\n')
                            if 'srvros.intel-ring=startup-source-v1' in text:
                                from intel_startup_source import startup_result,verify_startup_checkpoint
                                final=shared_receipt(stored.read(folder+'/exit.log').decode())
                                proof=startup_result(final)
                                assert proof and not proof['complete'] and not proof['summary']['count']
                                assert verify_startup_checkpoint(stored.read(folder+'/session-a.log').decode(),final)
                                (logs/'intel-startup-source-result.json').write_text(json.dumps(proof,indent=2)+'\n')
                            if 'srvros.intel-ring=nonzero-source-v1' in text:
                                from intel_nonzero_source import source_result,verify_source_checkpoint
                                final=shared_receipt(stored.read(folder+'/exit.log').decode())
                                proof=source_result(final)
                                assert proof and not proof['complete'] and not proof['summary']['count']
                                assert verify_source_checkpoint(stored.read(folder+'/session-a.log').decode(),final)
                                (logs/'intel-nonzero-source-result.json').write_text(json.dumps(proof,indent=2)+'\n')
                            if 'srvros.intel-ring=nonzero-reset-v1' in text:
                                from intel_nonzero_reset import nonzero_result,verify_nonzero_checkpoint
                                final=shared_receipt(stored.read(folder+'/exit.log').decode())
                                proof=nonzero_result(final)
                                assert proof and not proof['complete'] and not proof['entry']['summary']['borrowed'] and not proof['summary']['eligible'] and not proof['summary']['controls'] and not proof['summary']['resets']
                                assert verify_nonzero_checkpoint(stored.read(folder+'/session-a.log').decode(),final)
                                (logs/'intel-nonzero-reset-result.json').write_text(json.dumps(proof,indent=2)+'\n')
                            if FLUSH_TOKEN in text or AUX_TOKEN in text or PRIMARY_TOKEN in text or RANGE_TOKEN in text or 'srvros.intel-ring=gt-bootstrap-v1' in text or 'srvros.intel-ring=gt-bootstrap-seconds-v1' in text or 'srvros.intel-ring=gt-bootstrap-practical-v1' in text or 'srvros.intel-ring=gt-bootstrap-memory-v1' in text or 'srvros.intel-ring=gt-bootstrap-arena-v1' in text or 'srvros.intel-ring=gt-bootstrap-context-v1' in text:
                                from intel_gt_bootstrap import bootstrap_result,verify_bootstrap_checkpoint
                                final=stored.read(folder+'/exit.log').decode()
                                proof=bootstrap_result(final)
                                assert proof and not proof['complete'] and not proof['summary']['issued'] and not proof['summary']['commands'] and not proof['reset']['writes']
                                assert verify_bootstrap_checkpoint(stored.read(folder+'/session-a.log').decode(),final)
                                flush = FLUSH_TOKEN in text
                                aux = flush or AUX_TOKEN in text
                                primary = aux or PRIMARY_TOKEN in text
                                if primary or RANGE_TOKEN in text:
                                    assert proof['version']==(12 if flush else 11 if aux else 10 if primary else 9) and proof['diagnostic_range']
                                    observed=proof['range']
                                    assert not any(observed['summary'][k] for k in ('complete','maps','retired','live','reads','phase'))
                                    assert observed['vectors']==[[],[]]
                                if primary:
                                    assert proof['diagnostic_primary']
                                    assert proof['primary']['vectors']==[]
                                    assert not any(value for key,value in proof['primary']['summary'].items() if key!='v')
                                if aux:
                                    assert proof['diagnostic_aux']
                                    assert not any(value for key,value in proof['aux']['summary'].items() if key!='v')
                                    assert not any(value for row in proof['aux']['packets'] for key,value in row.items() if key not in ('v','n'))
                                if flush:
                                    assert proof['diagnostic_flush'] and not proof['flush']['samples']
                                    park_version = manifest.get('software_park_version')
                                    if park_version in (10, 11, 12, 13, 14, 15):
                                        park = proof['flush']['park']
                                        assert park['summary']['v'] == park_version and not park['complete'] and not park['frames']
                                        if park_version in (13, 14, 15):
                                            assert not park['upper']['complete'] and not park['upper']['points']
                                            assert not park['upper']['summary']['mapped']
                                            if park_version in (14, 15):
                                                assert not park['dma']['bracketed'] and not park['dma']['summary']['mapped']
                                                assert park['dma']['summary']['v'] == manifest.get('park_dma_version', 1)
                                                assert park['dma']['refusal'] is None
                                            if park_version == 15:
                                                assert not park['edge']['begin'] and not park['edge']['words']
                                        else:
                                            assert not any(value for key, value in park['rc1e'].items() if key != 'v')
                                    if manifest.get('pipe_writer_version') == 1:
                                        writer = proof['flush']['pipe_writer']
                                        assert not writer['complete'] and not writer['frames']
                                        assert not any(value for key, value in writer['summary'].items() if key != 'v')
                                    backing_guard_version = manifest.get('scanout_backing_guard_version')
                                    if backing_guard_version in (1, 2):
                                        guard = proof['range']['scanout_backing_guard']
                                        assert guard['v'] == backing_guard_version
                                        assert not any(value for key, value in guard.items() if key != 'v')
                                    if manifest.get('boot_surface_owner_version') in (1, 2):
                                        assert 'boot_surface_owner' not in proof['flush']
                                    if manifest.get('peer_stop_version') == 1:
                                        assert 'peer_stop' not in proof['flush']
                                    if manifest.get('gt_arbiter_version') == 1:
                                        assert 'arbiter' not in proof['flush']
                                    if proof['range'].get('command_slots',{}).get('v')==2:
                                        boot_owner=proof['range']['efi_handoff']['summary']
                                        assert (boot_owner['table'],boot_owner['backing'],boot_owner['state'],boot_owner['grants'])==(1,1,0,0)
                                    if manifest.get('peer_dma_version') in (1, 2):
                                        assert [(p['v'], p['state']) for p in proof['range']['peer_dma']] == [(1, 0), (1, 0)]
                                    if manifest.get('peer_dma_version') == 2:
                                        protection=proof['range']['peer_protection']
                                        assert [(p['v'],p['phase']) for p in protection] == [(1,0),(1,1)]
                                        assert not any(value for p in protection for key,value in p.items() if key not in ('v','phase'))
                                    assert not any(value for key,value in proof['flush']['summary'].items() if key!='v')
                                    assert not any(value for row in proof['flush']['partial'] for key,value in row.items() if key not in ('v','n'))
                                    smi = proof['flush'].get('smi_guard')
                                    if smi is not None:
                                        assert not any(value for key,value in smi.items() if key!='v')
                                    if 'gam' in proof['flush']:
                                        assert proof['flush']['gam'] == []
                                (logs/'intel-gt-bootstrap-result.json').write_text(json.dumps(proof,indent=2)+'\n')
                            if 'srvros.intel-ring=entry-v1' in text:
                                from intel_ring_entry import entry_result,verify_entry_checkpoint
                                final=shared_receipt(stored.read(folder+'/exit.log').decode())
                                ring=entry_result(final)
                                assert ring and not ring['complete'] and not ring['summary']['borrowed'] and not ring['summary']['store_calls']
                                assert verify_entry_checkpoint(stored.read(folder+'/session-a.log').decode(),final)
                                (logs/'intel-ring-entry-result.json').write_text(json.dumps(ring,indent=2)+'\n')
                            if 'srvros.intel-ring=handoff-v1' in text:
                                from intel_ring_transition import ring_result,verify_ring_checkpoint
                                final=shared_receipt(stored.read(folder+'/exit.log').decode())
                                ring=ring_result(final)
                                assert ring and not ring['complete'] and not ring['summary']['borrowed'] and not ring['summary']['store_calls']
                                assert verify_ring_checkpoint(stored.read(folder+'/session-a.log').decode(),final)
                                (logs/'intel-ring-result.json').write_text(json.dumps(ring,indent=2)+'\n')
                            if 'srvros.intel-gpu-requester=hold' in text and 'srvros.intel-ring=reset-v1' not in text:
                                from intel_gpu_hold import gpu_hold_result
                                gpu=gpu_hold_result(shared_receipt(stored.read(folder+'/exit.log').decode()))
                                assert gpu and not gpu['complete'] and not gpu['summary']['attempts'] and not gpu['summary']['issued']
                                (logs/'intel-gpu-hold-result.json').write_text(json.dumps(gpu,indent=2)+'\n')
                            if 'srvros.intel-joint=hda-claim' in text:
                                from intel_joint import joint_result
                                joint=joint_result(shared_receipt(stored.read(folder+'/exit.log').decode()))
                                assert joint and not joint['complete'] and not joint['summary']['hda_attempts'] and not joint['summary']['root_maps']
                                (logs/'intel-joint-result.json').write_text(json.dumps(joint,indent=2)+'\n')
                            if 'srvros.intel-rehold=request-cancel' in text:
                                from intel_engine_rehold import rehold_result
                                rehold=rehold_result(shared_receipt(stored.read(folder+"/exit.log").decode()))
                                assert rehold and not rehold['complete'] and not rehold['summary']['attempts']
                                (logs/'intel-rehold-result.json').write_text(json.dumps(rehold,indent=2)+"\n")
                            if 'srvros.intel-interval=read-only' in text:
                                from intel_held_interval import interval_result
                                interval=interval_result(shared_receipt(stored.read(folder+"/exit.log").decode()))
                                assert interval and not interval['complete'] and not interval['summary']['attempts']
                                (logs/'intel-held-interval-result.json').write_text(json.dumps(interval,indent=2)+"\n")
                            if 'srvros.intel-held-requester=read-only' in text:
                                from intel_held_requester import held_result
                                held=held_result(shared_receipt(stored.read(folder+"/exit.log").decode()))
                                assert held and not held['complete'] and not held['summary']['attempts']
                                (logs/'intel-held-requester-result.json').write_text(json.dumps(held,indent=2)+"\n")
                            if 'srvros.intel-requester=read-only' in text:
                                from intel_requester import requester_result
                                req=requester_result(shared_receipt(stored.read(folder+"/exit.log").decode()))
                                assert req and not req['complete'] and not req['summary']['attempts']
                                (logs/'intel-requester-result.json').write_text(json.dumps(req,indent=2)+"\n")
                            if 'srvros.intel-engines-prepare=request-cancel' in text:
                                from intel_engine_prepare import prepare_result
                                prep=prepare_result(shared_receipt(stored.read(folder+"/exit.log").decode()))
                                assert prep and not prep['complete'] and not prep['summary']['attempts']
                                (logs/'intel-prepare-result.json').write_text(json.dumps(prep,indent=2)+"\n")
                            if 'srvros.intel-takeover=preflight' in text:
                                from intel_takeover import takeover_result
                                take=takeover_result(shared_receipt(stored.read(folder+"/exit.log").decode()))
                                assert take and not take['observation_complete'] and not take['summary']['attempts']
                                (logs/'intel-takeover-result.json').write_text(json.dumps(take,indent=2)+"\n")
                            if 'srvros.intel-admission=disabled-bcs-v1' in text:
                                from intel_entry_admission import entry_result,verify_entry_checkpoint
                                final=shared_receipt(stored.read(folder+"/exit.log").decode())
                                entry=entry_result(final)
                                assert entry and not entry['complete'] and not entry['summary']['borrowed']
                                verify_entry_checkpoint(stored.read(folder+"/session-a.log").decode(),final)
                                (logs/'intel-entry-result.json').write_text(json.dumps(entry,indent=2)+"\n")
                            if 'srvros.intel-hda-bcs=joint-owner-v1' in text:
                                from intel_hda_shutdown import paired_result,verify_paired_checkpoint
                                final=shared_receipt(stored.read(folder+"/exit.log").decode())
                                paired=paired_result(final)
                                assert paired and not paired['complete'] and not paired['blitter']['summary']['attempts']
                                verify_paired_checkpoint(stored.read(folder+"/session-a.log").decode(),final)
                                (logs/'intel-hda-bcs-result.json').write_text(json.dumps(paired,indent=2)+"\n")
                            if 'srvros.intel-shutdown=qualify' in text and 'srvros.intel-hda-bcs=joint-owner-v1' not in text:
                                from intel_shutdown import shutdown_result
                                shutdown=shutdown_result(shared_receipt(stored.read(folder+"/exit.log").decode()))
                                assert shutdown and not shutdown['complete'] and not shutdown['summary']['borrowed']
                                (logs/'intel-shutdown-result.json').write_text(json.dumps(shutdown,indent=2)+"\n")
                            if 'srvros.intel-blitter=retire' in text:
                                from intel_blitter import blitter_result
                                blitter=blitter_result(shared_receipt(stored.read(folder+"/exit.log").decode()))
                                assert blitter and not blitter['complete'] and not blitter['summary']['attempts']
                                (logs/'intel-blitter-result.json').write_text(json.dumps(blitter,indent=2)+"\n")
                            if 'srvros.intel-engines=read-only' in text and 'srvros.intel-completion=read-only' not in text:
                                from intel_engine_census import engine_result
                                engines=engine_result(shared_receipt(stored.read(folder+"/exit.log").decode()))
                                assert engines and not engines['observation_complete'] and not engines['summary']['reads']
                                (logs/'intel-engine-result.json').write_text(json.dumps(engines,indent=2)+"\n")
                            pre=stored.read(folder+"/session-a.log").decode()
                            assert 'intel-firmware-summary:' in pre
                            verify_wake_checkpoint(pre,shared_receipt(stored.read(folder+"/exit.log").decode()))
                            (logs/'intel-wake-preflight.log').write_text(pre)
                            assert wake and wake['summary']['compiled'] and not wake['native_wake_complete']
                            assert not wake['summary']['maps'] and not wake['summary']['attempts']
                            (logs/'intel-wake-result.json').write_text(json.dumps(wake,indent=2)+"\n")
                        if 'srvros.intel-firmware=read-only' in text:
                            from intel_gt_firmware import native_firmware_result
                            fw=native_firmware_result(shared_receipt(stored.read(folder+"/exit.log").decode()))
                            assert fw and not fw['native_observation_complete'] and not fw['summary']['maps']
                            assert not fw['hardware_ownership'] and not fw['forcewake_permission']
                            (logs/'intel-firmware-result.json').write_text(json.dumps(fw,indent=2)+"\n")
                        if 'srvros.intel-gt-preflight=read-only' in text:
                            from intel_gt_preflight import native_gt_result
                            gt=native_gt_result(shared_receipt(stored.read(folder+"/exit.log").decode()))
                            assert gt and not gt['native_observation_complete'] and not gt['summary']['maps']
                            assert not gt['hardware_ownership'] and not gt['forcewake_permission']
                            (logs/'intel-gt-result.json').write_text(json.dumps(gt,indent=2)+"\n")
                        if 'srvros.intel-handoff=qualify' in text:
                            from intel_handoff import native_handoff_result
                            handoff=native_handoff_result(shared_receipt(stored.read(folder+"/exit.log").decode()))
                            assert handoff and not handoff['qualification_complete'] and not handoff['summary']['acquired']
                            assert not handoff['hardware_ownership'] and not handoff['managed_range']
                            (logs/'intel-handoff-result.json').write_text(json.dumps(handoff,indent=2)+"\n")
                        if 'srvros.intel-stolen=read-only' in text:
                            stolen=intel_stolen_vm_result(stored.read(folder+"/exit.log").decode(),manifest['config_version'])
                            (logs/'intel-stolen-result.json').write_text(json.dumps(stolen,indent=2)+"\n")
                            if manifest.get('stolen_progress_version') is not None:
                                if manifest['stolen_progress_version']!=1:raise ValueError('unknown staged progress contract')
                                final=stored.read(folder+'/exit.log').decode()
                                command=next(line.split('laptop-capture: boot options=',1)[1] for line in final.splitlines() if line.startswith('laptop-capture: boot options='))
                                progress=intel_stolen_vm_progress(stored.read(folder+'/stolen-progress.log').decode(),command)
                                (logs/'intel-stolen-progress.json').write_text(json.dumps(progress,indent=2)+'\n')
                        if manifest.get('park_timing_file_version') == 1:
                            from intel_gt_park import TIMING_FILE, verify_timing_file
                            timing=stored.read(folder+'/'+TIMING_FILE)
                            verify_timing_file(timing, stored.read(folder+'/exit.log'))
                            (logs/TIMING_FILE).write_bytes(timing)

                        if 'srvros.intel-window=read-only' in text:
                            from intel_ggtt_window import native_window_result
                            window=native_window_result(shared_receipt(stored.read(folder+"/exit.log").decode()))
                            assert window and not window['readout_complete'] and window['summary']['status']==0
                            assert not window['summary']['window_maps'] and not window['summary']['retained'] and not window['hardware_ownership']
                            (logs/'intel-window-result.json').write_text(json.dumps(window,indent=2)+"\n")
                        if 'srvros.intel-cache=read-only' in text:
                            from intel_cache import native_cache_result
                            cache=native_cache_result(shared_receipt(stored.read(folder+"/exit.log").decode()))
                            assert cache and cache['cpu_observation_complete'] and not cache['native_observation_complete']
                            assert cache['summary']['native_pages']==0 and not cache['hardware_ownership']
                            (logs/'intel-cache-result.json').write_text(json.dumps(cache,indent=2)+"\n")
                        if 'srvros.intel-dma=read-only' in text:
                            from intel_dma_observe import dma_result
                            dma=dma_result(shared_receipt(stored.read(folder+"/exit.log").decode()))
                            assert dma and not dma['observation_complete'] and dma['summary']['status']==0 and dma['summary']['maps']==0
                            assert not dma['dma_authority'] and not dma['hardware_ownership']
                            (logs/'intel-dma-result.json').write_text(json.dumps(dma,indent=2)+"\n")
                        if 'srvros.intel-backing=read-only' in text:
                            from intel_display_backing import backing_result
                            backing=backing_result(shared_receipt(stored.read(folder+"/exit.log").decode()))
                            assert backing and backing['status']==2 and not backing['observation_complete']
                            assert not backing['scanout_ownership'] and not backing['summary']['maps']
                            (logs/'intel-backing-result.json').write_text(json.dumps(backing,indent=2)+"\n")
                    if audio_listen:
                        exit_log=shared_receipt(stored.read(folder+"/exit.log").decode())
                        proof=re.search(r"audio-listen: result=PASS plays=5 seconds=30 volume=25 bytes=5760000 underruns=0 elapsed_us=(\d+) stopped=yes quiet=yes",exit_log)
                        assert proof and 30000000<=int(proof[1])<35000000
                        assert len(re.findall(r"playwav: complete bytes=1152000 underruns=0",text))==5
                        assert "laptop-capture: completed=yes" in exit_log
                        assert "srvros.battery=on" not in text and "srvros.aml=probe" not in text
                        (logs/'audio-listen-result.json').write_text(json.dumps(dict(status='PASS',elapsed_us=int(proof[1]),plays=5,volume=25,bytes=5760000,underruns=0,native_acceptance=False),indent=2)+'\n')
                    if posix_capture:
                        from posix_capture_result import capture_result
                        proof=capture_result(shared_receipt(stored.read(folder+"/exit.log").decode()))
                        assert proof is not None, 'Incomplete POSIX capture'
                        (logs/'posix-capture-result.json').write_text(json.dumps(proof,indent=2)+'\n')
                        assert 'srvros.aml' not in text and 'srvros.battery=on' not in text
                    if storage_only_capture:
                        from storage_only_result import capture_result,payload
                        comparison=capture_result(shared_receipt(stored.read(folder+"/exit.log").decode()))
                        assert comparison is not None, 'Incomplete storage-only comparison'
                        if manifest['config_version'].startswith(('ram-usb-v2-storage-only-','ram-usb-v3-storage-only-')):
                            assert comparison['version']==(3 if manifest['config_version'].startswith('ram-usb-v3-storage-only-') else 2) and comparison['roles'] and 'srvros.storage-roles=on' in text
                        assert stored.read(comparison['path'].removeprefix('/work/'))==payload(12)
                        assert 'srvros.battery=on' not in text and 'srvros.aml=probe' not in text
                        (logs/'storage-only-result.json').write_text(json.dumps(comparison,indent=2)+'\n')
                    if storage_wait_capture:
                        from storage_wait_result import capture_result,PAYLOAD
                        comparison=capture_result(shared_receipt(stored.read(folder+"/exit.log").decode()))
                        assert comparison is not None, 'Incomplete storage wait comparison'
                        assert stored.read(comparison['path'].removeprefix('/work/'))==PAYLOAD
                        (logs/'storage-wait-result.json').write_text(json.dumps(comparison,indent=2)+'\n')
                    if desktop_idle_capture or posix_capture:
                        exit_log=shared_receipt(stored.read(folder+"/exit.log").decode())
                        assert desktop_idle_sample(exit_log) is not None
                        if power_telemetry:
                            from hardware_desktop import power_idle_sample,device_summaries
                            power=device_summaries(exit_log)["power"]
                            assert power["power_state"]==1 and power["samples"]==0 and power["flags"]==0
                            assert "srvros.power=read-only" in exit_log
                            assert "desktop-idle-window: start_us=" in exit_log
                            assert power_idle_sample(exit_log) is None # Refused VM is never a power measurement.
                            if 'worker-snapshot:' in exit_log:
                                from hardware_desktop import desktop_worker_sample
                                workers=desktop_worker_sample(exit_log)
                                assert workers is not None, 'Incomplete worker attribution'
                                if args.probe_network:
                                    assert 'net: provider=usb-ecm' in exit_log
                                    worker=next(w for w in workers['workers'] if w['name']=='net-poll')
                                    assert workers['covered_us']>=20000000
                                    assert worker['switches']*1e6/workers['covered_us']<10, 'Network worker remains busy'
                                (logs/'desktop-workers.json').write_text(json.dumps(workers,indent=2)+'\n')
                        capture=re.findall(r"deskd: screenshot saved status=0 path=(/work/[^\s]+)",exit_log)
                        assert len(capture)==1
                        image=stored.read(capture[0].removeprefix("/work/"))
                        assert image[:2]==b"BM" and len(image)>54
                        import io
                        from PIL import Image
                        decoded=Image.open(io.BytesIO(image));decoded.load()
                        assert decoded.width>=640 and decoded.height>=480
                        (logs/"desktop-idle.bmp").write_bytes(image)
                    (logs/"hardware-grub-result.json").write_text(json.dumps({
                        "status":"PASS","release":release,"manifest_sha256":boot.digest(source/"manifest.json"),
                        "battery_home_work":battery_home_work,"battery_home_transitions":battery_home_transitions,"battery_home_desktop":battery_home_desktop,"battery_home_session":battery_home_session,"battery_home":battery_home,"battery_smbus_files":battery_smbus_files,"battery_smbus":battery_smbus,"battery_smbus_transitions":battery_smbus_transitions,"battery_query":battery_query,"battery_controls":battery_controls,"battery_app_files":battery_app_files,"battery_load":battery_load,"battery_text":battery_text,"battery_desktop":battery_desktop,"battery_capture":battery_capture,"battery_transitions":battery_transitions,"battery_service":battery_service,"battery_filesystem":battery_filesystem,"return_on_failure":auto_return,"battery_outcome":"expected platform refusal" if battery_capture else "not requested",
                        "haswell_firmware_capture":hfw_capture,"haswell_backing_capture":hsw_capture,"ap_c3_sim":args.ap_c3_sim,"coord_capture":coord_capture,"ap_capture":ap_capture,"ap_cpus":args.ap_cpus if (hfw_capture or hsw_capture or ap_capture or coord_capture) else None,"ap_inject":args.ap_inject,"probe":True,"audio_listen":audio_listen,"intel_display_capture":intel_display_capture,"posix_capture":posix_capture,"probe_network":args.probe_network,"storage_only_capture":storage_only_capture,"storage_wait_capture":storage_wait_capture,"battery_preflight":battery_preflight,"preflight_outcome":"expected identity refusal" if battery_preflight else "not requested","cpu_load_capture":cpu_load_capture,"load_result":"refused in VM" if cpu_load_capture else "not requested","power_telemetry":power_telemetry,"power_measurement":"unavailable in VM" if power_telemetry else "not requested","desktop_idle_capture":desktop_idle_capture,"idle_capture":idle_capture,"aml_capture":aml_capture,"saved":True,"unmounted":True,
                        "keyboard_capture":keyboard_capture,"keyboard_expected_failure":keyboard_negative,"workspace_table":args.workspace_table,"physical_acceptance":"pending",
                        **({"framebuffer_unavailable": True} if args.probe_no_framebuffer else {})},indent=2)+"\n")
                    from workflow.artifacts import copy_sparse_image
                    copy_sparse_image(volume, logs/"laptop-capture.exfat")
                    print(f"laptop-probe-smoke: PASS ({release}); diagnostics saved, offline file bytes verified, clean exFAT; " + (("native battery refused in VM and returned" if auto_return else "native battery refused in VM and halted") if battery_capture else "held Wi-Fi failure" if wifi_firmware and not auto_return else "automatic reset"))
                    return
                if args.desktop_check:
                    from desktop_foundation_smoke import QMP
                    if pro_home:
                        text = wait_for(serial, lambda s: s.endswith("srv> "), process, args.boot_wait)
                        assert "pro121-home: refused identity or DMA fence" in text
                        assert "pro121-home: USB unmounted" in text and "/fat/bin/deskd" not in text
                        ui = QMP(qmp_path)
                        def enter(line):
                            for c in line:
                                ui.key("spc" if c == " " else c)
                            ui.key("ret")
                        def send(keys):
                            ui.call("human-monitor-command", {"command-line": "sendkey " + keys})
                            time.sleep(.4)
                        # Q35 has no Pro providers. Exercise the same Home command
                        # explicitly, without bypassing any of their hardware gates.
                        enter("workspace mount " + workspace[1])
                        wait_for(serial, lambda s: s.count("workspace: ready at /work/") == 2 and
                                 s.endswith("srv> "), process, 30)
                        enter("desktop home")
                        wait_for(serial, lambda s: "desktools: starting role=text" in s and
                                 "deskd: opened pid=" in s, process, 60)
                        time.sleep(1)
                        assert "deskd: display physical=2560x1600 logical=1280x800 scale=2" in serial.read_text(errors="replace")
                        for c in "unifiedhome":
                            ui.key(c)
                            time.sleep(.2)
                        send("ctrl-s")
                        wait_for(serial, lambda s: "picker ready mode=2" in s, process, 30)
                        ui.key("ret")
                        wait_for(serial, lambda s: "file-result role=text op=2 status=0" in s, process, 60)
                        send("ctrl-alt-esc")
                        wait_for(serial, lambda s: "desktop-home: returned complete=yes" in s and
                                 s.endswith("srv> "), process, 60)
                        enter("workspace unmount")
                        text = wait_for(serial, lambda s: s.count("workspace: unmounted; USB writes disabled") == 2 and
                                        s.endswith("srv> "), process, 30)
                        assert not has_fatal_exception(text) and "desktop-home: log save failed" not in text
                        assert not any(tag in text for tag in ("pro121-home-scan:", "pro121-cache:",
                            "pro121-scan-check:", "deskd: Pro Home scanline hints"))
                        with stick.open("rb") as stream:
                            stream.seek(2048*512)
                            volume.write_bytes(stream.read(len(fixture.data)))
                        check_clean_image(volume)
                        stored = ExfatFixture(volume.read_bytes())
                        assert stored.read("srvros-work/Untitled.txt") == b"unifiedhome"
                        assert stored.read("srvros-work/.workspace") == files[".workspace"]
                        result = dict(status="PASS", release=release, manifest_sha256=boot.digest(source/"manifest.json"),
                                      workspace_table=args.workspace_table, pro121_refused=True,
                                      monitor_home=True, saved=True, unmounted=True)
                        (logs/"hardware-grub-result.json").write_text(json.dumps(result, indent=2)+"\n")
                        print(f"Pro Home VM PASS ({release}) foreign profile refused, monitor Home saved Text and unmounted")
                        return
                    guide = "deskhelp: page=" + ("sound-trial" if sound_trial else "retina-trial" if retina_desktop else "laptop-trial")
                    wait_for(serial,lambda s:("deskterm: ready" if network_desktop else guide) in s and "deskd: opened" in s,process,args.boot_wait)
                    ui=QMP(qmp_path)
                    def shortcut(keys):
                        ui.call("human-monitor-command",{"command-line":"sendkey "+keys});time.sleep(.3)
                    def type_text(value):
                        keys={" ":"spc","/":"slash",".":"dot","-":"minus"}
                        for c in value:
                            ui.key({">":"dot","$":"4","?":"slash",";":"semicolon"}.get(c,keys.get(c,c.lower())),c.isupper() or c in ">$?")
                            if args.retina_fractional:
                                # TCG redraws the full Text window after each key at Retina sizes.
                                time.sleep(.25)
                    if network_desktop:
                        # Each saved phase is displayed by cat before its next gate.
                        def phase_cats(count):
                            wait_for(serial,lambda s:s.count('/fat/bin/cat entry=')>=count,process,90)
                            time.sleep(2)
                        phase_cats(1)
                        ui.call('screendump',{'filename':str(logs/'network-auto-unplug.ppm')})
                        initial_sleeps=serial.read_text(errors='replace').count('/fat/bin/sleep entry=')
                        ui.call('set_link',{'name':'usbnet','up':False});ui.key('ret')
                        phase_cats(2)
                        ui.call('screendump',{'filename':str(logs/'network-auto-reconnect.ppm')})
                        assert serial.read_text(errors='replace').count('/fat/bin/sleep entry=')==initial_sleeps+1
                        ui.call('set_link',{'name':'usbnet','up':True});ui.key('ret')
                        wait_for(serial,lambda s:'deskterm: shell exited status=0' in s,process,90)
                        ui.call('screendump',{'filename':str(logs/'network-auto-complete.ppm')})
                        shortcut('meta_l-w')
                        shortcut('meta_l-spc');type_text('Help new app');ui.key('ret')
                        wait_for(serial,lambda s:'deskhelp: starting' in s,process,30)
                    if scaled_desktop:
                        text=serial.read_text(errors="replace")
                        assert "physical=2880x1800 logical=1440x900 scale=2" in text
                        time.sleep(1)
                        if args.sound_bar_check:
                            def sound_key(item, volume):
                                offset=len(serial.read_text(errors="replace"))
                                # Sound controls is just above Save screenshot in
                                # the SrvrOS menu. The popup starts on Volume down.
                                for keys in ("f10","end","up","up","ret",*item,"ret"):
                                    shortcut(keys)
                                marker=f"deskd: bar volume={volume} result=0"
                                wait_for(serial,lambda s:marker in s[offset:],process,10)
                            sound_key((),15)
                            sound_key(("down",),25)
                            sound_key(("down","down"),0)
                            sound_key(("down",),25)
                        if sound_trial:
                            shortcut("meta_l-spc");type_text("Terminal new app");ui.key("ret")
                            wait_for(serial,lambda s:"deskterm: ready shell=" in s,process,30)
                            time.sleep(1)
                            type_text("playwav /fat/share/examples/stereo.wav; exit $?");ui.key("ret")
                            wait_for(serial,lambda s:"deskterm: shell exited status=0" in s,process,30)
                        ui.call("screendump",{"filename":str(logs/"native-scaled-checklist.ppm")})
                        if args.retina_fractional:
                            logical = (1440, 900)
                            scales = (1, 125, 150, 175, 2)
                            pointer = [24, 56]

                            def click(x, y):
                                ui.mouse(x-pointer[0], y-pointer[1])
                                pointer[:] = [x, y]
                                ui.mouse(0, 0, 1)
                                ui.mouse(0, 0, 0)

                            def display_button(name):
                                w = min(logical[0]-16, 1442)
                                h = min(logical[1]-132, 945)
                                sx = (logical[0]-w)//2
                                content, section = (970, 752) if tabbed_settings else (2076, 1774)
                                offset = max(0, content-(h-45-108))
                                x = {"scale": 208, "apply": 64, "keep": 64, "revert": 160}[name]
                                y = 72 if name == "scale" else 112
                                click(sx+1+x, 52+44+64+section+y+16-offset)

                            def scroll_bottom():
                                for _ in range(5):
                                    shortcut("pgdn")

                            def select_scale(current, selected, outcome):
                                nonlocal logical
                                scroll_bottom()
                                offset = len(serial.read_text(errors="replace"))
                                for _ in range((scales.index(selected)-scales.index(current)) % len(scales)):
                                    display_button("scale")
                                display_button("apply")
                                percent = selected if selected > 2 else selected*100
                                logical = tuple((size*100+percent-1)//percent for size in (2880,1800))
                                marker = f"physical=2880x1800 logical={logical[0]}x{logical[1]} scale={selected} restore=0"
                                observed = wait_for(serial,lambda s:marker in s[offset:],process,35)
                                if outcome != "timeout":
                                    offset += observed[offset:].index(marker) + len(marker)
                                    wait_for(serial,lambda s:f"deskd: commit pid={settings_pid} " in s[offset:],process,12)
                                    scroll_bottom()
                                    display_button(outcome)
                                if outcome == "keep":
                                    wait_for(serial,lambda s:f"display-kept scale={selected} resolution=2880x1800" in s[offset:],process,18)
                                else:
                                    wait_for(serial,lambda s:"deskd: display-reverted" in s[offset:],process,25)
                                    logical = (1440,900)

                            shortcut("meta_l-spc");type_text("Settings new app");ui.key("ret")
                            def settings_geometry(s):
                                return "desktools: starting role=settings" in s and len(re.findall(r"deskd: geometry pid=",s))>=2
                            text = wait_for(serial,settings_geometry,process,30)
                            settings_pid = int(re.findall(r"deskd: geometry pid=(\d+)",text)[-1])
                            shortcut("meta_l-alt-down")
                            resized=wait_for(serial,lambda s:f"deskd: zoom pid={settings_pid} maximized=1" in s,process,20)
                            tabbed_settings=retina_tabbed_settings(manifest["config_version"], resized)
                            if tabbed_settings:
                                w=min(logical[0]-16,1442)
                                click((logical[0]-w)//2+17+(w-34)*7//8,128)
                            select_scale(2,125,"revert")
                            select_scale(2,150,"timeout")
                            select_scale(2,175,"keep")
                        if manifest["config_version"].startswith(("ram-usb-v36-","ram-usb-v37-")):
                            shortcut("meta_l-spc");type_text("System new app");ui.key("ret")
                            wait_for(serial,lambda s:"desktools: system-ready" in s,process,30)
                        if network_desktop:
                            shortcut("meta_l-spc");type_text("Terminal new app");ui.key("ret")
                            wait_for(serial,lambda s:"deskterm: starting" in s,process,30)
                            time.sleep(2);type_text("dhcp");ui.key("ret")
                            wait_for(serial,lambda s:"net: dhcp ipv4=10.0.2.15" in s,process,30)
                            type_text("ping 10.0.2.2 > /work/srvros-work/network-ping.txt");ui.key("ret")
                            time.sleep(5);type_text("exit");ui.key("ret")
                            wait_for(serial,lambda s:"deskterm: shell exited" in s,process,30)
                            shortcut("meta_l-w")
                            wait_for(serial,lambda s:"deskterm: exited failure=0" in s,process,30)
                        shortcut("meta_l-spc");type_text("Text new app");ui.key("ret")
                        text = wait_for(serial,lambda s:"desktools: starting role=text" in s.split("init: started")[-1],process,30)
                        if args.retina_fractional:
                            opened_text = text.rindex("desktools: starting role=text")
                            wait_for(serial,lambda s:"deskd: commit pid=" in s[opened_text:],process,30)
                        payload = "Retina fractional Aa09" if args.retina_fractional else "Retina 2x Aa09" if retina_desktop else "Pro scaled desktop USB test."
                        filename = "retina-fractional-proof.txt" if args.retina_fractional else "retina-scaling-proof.txt" if retina_desktop else "Untitled.txt"
                        time.sleep(1);type_text(payload)
                        if retina_desktop:
                            shortcut("ctrl-l");type_text("/work/srvros-work/" + filename)
                        shortcut("ctrl-s")
                        wait_for(serial,lambda s:"picker ready mode=2" in s.split("init: started")[-1],process,30);ui.key("ret")
                        wait_for(serial,lambda s:"file-result role=text op=2 status=0" in s.split("init: started")[-1],process,60)
                        if retina_desktop:
                            shortcut("ctrl-o")
                            wait_for(serial,lambda s:"picker ready mode=1" in s,process,30)
                            shortcut("tab");type_text(filename);ui.key("ret")
                            wait_for(serial,lambda s:"file-result role=text op=1 status=0" in s.split("init: started")[-1],process,30)
                        shortcut("meta_l-shift-3")
                        text=wait_for(serial,lambda s:"deskd: screenshot saved status=0 path=/work/" in s,process,60)
                        shot=re.search(r"deskd: screenshot saved status=0 path=(/work/[^\s]+)",text)[1]
                        if args.retina_fractional:
                            offset = len(text)
                            shortcut("ctrl-w")
                            wait_for(serial,lambda s:"exited role=text failure=0" in s[offset:],process,30)
                            wait_for(serial,lambda s:settings_refocused(s[offset:], settings_pid),process,20)
                            try:
                                select_scale(175,2,"keep")
                            except RuntimeError:
                                ui.call("screendump", {"filename": str(logs/"retina-restore-failure.ppm")})
                                raise
                        for keys in ("f10","end","ret"): shortcut(keys)
                        if desktop_auto_return:
                            marker = "retina-trial: saved=1 USB unmounted=yes; returning to Ubuntu"
                            text = wait_for(serial, lambda s: marker in s, process, 60)
                            assert process.wait(timeout=30) == 0
                        else:
                            text=wait_for(serial,lambda s:"desktop-trial: desktop returned=yes USB unmounted=yes" in s and s.endswith("srv> "),process,60)
                        with stick.open("rb") as stream:
                            stream.seek(2048*512);volume.write_bytes(stream.read(128*1024*1024))
                        check_clean_image(volume);stored=ExfatFixture(volume.read_bytes())
                        assert stored.read("srvros-work/" + filename)==payload.encode()
                        if pro112_home:
                            assert stored.read("srvros-work/Untitled.txt")==b"home"
                        if network_desktop: assert b"sent=4 received=4 lost=0" in stored.read("srvros-work/network-ping.txt")
                        if network_desktop:
                            assert stored.read('srvros-work/network-trial.txt')==b'started\ncompleted\n'
                            assert b'disconnected-dhcp-status=1' in stored.read('srvros-work/network-down.txt')
                            for phase in ('before','after'):
                                report=stored.read('srvros-work/network-'+phase+'.txt')
                                assert b'dhcp-status=0' in report and b'Network check complete' in report
                                (logs/('network-auto-'+phase+'.txt')).write_bytes(report)

                        bitmap=stored.read(shot.removeprefix("/work/"))
                        expected_dimensions = (1646,1029) if args.retina_fractional else (1440,900)
                        assert bitmap[:2]==b"BM" and struct.unpack_from("<II",bitmap,18)==expected_dimensions
                        folder=re.search(r"workspace-log: directory=(/work/[^ ]+)",text)[1].removeprefix("/work/")
                        for name in ("boot.log","exit.log"):
                            data=stored.read(folder+"/"+name)
                            if name == "boot.log" or not args.retina_fractional:
                                assert release.encode() in data
                            (logs/("scaled-desktop-"+name)).write_bytes(data)
                        assert b"deskd: exited" in stored.read(folder+"/exit.log")
                        if sound_trial:
                            exit_log=stored.read(folder+"/exit.log")
                            for receipt in (guide.encode(), b"deskterm: shell exited status=0",
                                            b"deskd: bar volume=15 result=0", b"deskd: bar volume=0 result=0",
                                            b"deskd: bar volume=25 result=0", b"retina-trial: desktop returned=1",
                                            b"tail_limit=524288\n"):
                                assert receipt in exit_log, receipt
                            assert re.search(rb"workspace-devices: pcm_state=4 owner=0 handle=[1-9][0-9]* submitted=1152000 position=[0-9]+ queued=0 underruns=0 ",exit_log)
                            from array import array
                            import wave
                            with wave.open(str(logs/"hardware-grub-tone.wav"),"rb") as recording:
                                assert recording.getnchannels() == 2 and recording.getsampwidth() == 2
                                assert recording.getframerate() == 48000 and recording.getnframes() >= 5*48000
                                samples=array("h",recording.readframes(recording.getnframes()))
                            assert max(samples[::2]) > 100 and max(samples[1::2]) > 100
                        if retina_desktop:
                            exit_log = stored.read(folder+"/exit.log")
                            if not args.retina_fractional:
                                assert b"deskhelp: page=retina-trial" in exit_log
                                assert b"physical=2880x1800 logical=1440x900 scale=2" in exit_log
                            for receipt in (b"file-result role=text op=1 status=0", b"retina-desktop: startup_scale=2 final_scale=2",
                                            b"retina-trial: desktop returned=1"):
                                assert receipt in exit_log, receipt
                        if args.retina_fractional:
                            assert b"retina-scales: applied=30 kept=24 reverted=2 timed_out=4" in exit_log
                            assert b"display_scale=2\n" in stored.read("srvros-work/desktop.conf")
                        assert not has_fatal_exception(text)
                        tone_result=None
                        if args.audio_check and not sound_trial:
                            assert b"audio: state=2" in stored.read(folder+"/exit.log")
                            offset=len(text)
                            type_text("audio test");ui.key("ret")
                            wait_for(serial,lambda s:"audio: request queued" in s[offset:],process,20)
                            time.sleep(1.5)
                            type_text("audio");ui.key("ret")
                            wait_for(serial,lambda s:"tests_started=1 tests_completed=1" in s[offset:] and s.endswith("srv> "),process,20)
                            ui.call("quit");process.wait(timeout=10)
                            from audio_smoke import analyze_tones
                            tone_result=analyze_tones(logs/"hardware-grub-tone.wav",1)
                        (logs/"hardware-grub-result.json").write_text(json.dumps({"status":"PASS","release":release,
                            "manifest_sha256":boot.digest(source/"manifest.json"),"desktop":True,"scale":2,"usb_network":network_desktop,"audio":args.audio_check,"tone":tone_result,
                            "workspace_table":args.workspace_table,"saved":True,"unmounted":True,"retina_desktop":retina_desktop,
                            "retina_fractional":args.retina_fractional,"sound_bar":args.sound_bar_check,
                            "sound_trial":sound_trial,"stereo_wav":sound_trial,
                            "automatic_return":desktop_auto_return,"physical_acceptance":"pending"},indent=2)+"\n")
                        print(f"scaled-desktop-smoke: PASS ({release}); 2880x1800 at2x, saved Text/screenshot/logs, clean USB unmount")
                        return
                    time.sleep(.5)
                    ui.call("screendump",{"filename":str(logs/"native-hardware-checklist.ppm")})
                    workspace_preferences(ui,serial,process,logs,expanded=manifest.get("config_version", "").startswith(("ram-usb-v20-", "ram-usb-v21-", "ram-usb-v22-", "ram-usb-v58-", "ram-usb-v59-", "ram-usb-v53-", "ram-usb-v56-", "ram-usb-v57-")))
                    if basic_desktop:
                        shortcut("meta_l-spc");type_text("terminal new app");ui.key("ret")
                        wait_for(serial,lambda s:"deskterm: ready shell=" in s,process,30)
                        time.sleep(.7)
                        type_text(f"sh /work/srvros-work/session-{session_run}.sh; exit $?");ui.key("ret")
                        workload_started=time.monotonic()
                    before=len(serial.read_text(errors="replace"))
                    shortcut("meta_l-spc");type_text("Text new app");ui.key("ret")
                    wait_for(serial,lambda s:("window=2" if basic_desktop else "window=1") in s[before:] and "desktools: starting role=text" in s[before:],process,30)
                    time.sleep(.7);type_text("Laptop trial AaZz09 saved on USB.")
                    shortcut("ctrl-s")
                    wait_for(serial,lambda s:"picker ready mode=2" in s,process,30);ui.key("ret")
                    wait_for(serial,lambda s:"file-result role=text op=2 status=0" in s,process,60)
                    if basic_desktop:
                        before=len(serial.read_text(errors="replace"));shortcut("ctrl-o")
                        wait_for(serial,lambda s:"picker ready mode=1" in s[before:],process,30)
                        before=len(serial.read_text(errors="replace"));shortcut("alt-up")
                        wait_for(serial,lambda s:"picker ready mode=1" in s[before:],process,30)
                        before=len(serial.read_text(errors="replace"));type_text("srvros-work");ui.key("ret")
                        wait_for(serial,lambda s:"picker ready mode=1" in s[before:],process,30)
                        before=len(serial.read_text(errors="replace"));type_text("untitled");ui.key("ret")
                        wait_for(serial,lambda s:"file-result role=text op=1 status=0" in s[before:],process,30)
                    shortcut("meta_l-spc");type_text("terminal new app");ui.key("ret")
                    wait_for(serial,lambda s:"deskterm: ready shell=" in s,process,30)
                    if basic_desktop:
                        time.sleep(.7);type_text(f"sh /work/srvros-work/session-{session_run}.sh; echo $? > replay-active.txt");ui.key("ret")
                    for command_text in ("pwd > terminal-home.txt", "pwd >> terminal-home.txt",
                                         "pwd > /missing-pwd-dir/out", "echo $? > terminal-pwd-status.txt"):
                        time.sleep(.5);type_text(command_text);ui.key("ret")
                    if device_checks:
                        type_text("sh -c dhcp > device-dhcp.txt");ui.key("ret")
                        wait_for(serial,lambda s:"net: dhcp ipv4=10.0.2.15" in s,process,30)
                    time.sleep(.5)
                    ui.call("screendump",{"filename":str(logs/"workspace-terminal.ppm")})
                    type_text("exit");ui.key("ret")
                    wait_for(serial,lambda s:"deskterm: shell exited status=0" in s,process,30)
                    shortcut("meta_l-w")
                    wait_for(serial,lambda s:"deskterm: exited failure=0" in s,process,30)
                    shortcut("meta_l-shift-3")
                    shot_log=wait_for(serial,lambda s:"deskd: screenshot saved status=0 path=" in s,process,90)
                    shot_path=re.search(r"deskd: screenshot saved status=0 path=(/work/srvros-work/Screenshots/[^\r\n]+)",shot_log)[1]
                    wait_for(serial,lambda s:"workspace-log: snapshot=session-" in s,process,30)
                    if basic_desktop:
                        # The foreground workload keeps its Terminal alive while Text saves,
                        # the second Terminal writes, and screenshot capture runs independently.
                        assert time.monotonic()-workload_started < 120, "Input did not overlap the paced workload"
                        wait_for(serial,lambda s:s.count("deskterm: shell exited status=0") == 2,process,240)
                    shortcut("f10");shortcut("end");shortcut("ret")
                    wait_for(serial,lambda s:"desktop-trial: desktop returned=yes USB unmounted=yes" in s and s.endswith("srv> "),process,60)
                    stored=verify_workspace(stick,volume,0)
                    (logs/"workspace-first.exfat").write_bytes(volume.read_bytes())
                    assert stored.read("srvros-work/Untitled.txt")==b"Laptop trial AaZz09 saved on USB."
                    assert stored.read("srvros-work/terminal-home.txt")==b"/work/srvros-work\n"*2
                    assert stored.read("srvros-work/terminal-pwd-status.txt")==b"1\n"
                    if device_checks:
                        assert b"dhcp: 10.0.2.15" in stored.read("srvros-work/device-dhcp.txt")
                        assert "net: provider=usb-ecm" in serial.read_text(errors="replace")
                    shot_bytes=stored.read(shot_path.removeprefix("/work/"))
                    assert shot_bytes[:2]==b"BM" and len(shot_bytes)==54+1280*800*4
                    assert struct.unpack_from("<II",shot_bytes,18)==(1280,800)
                    first_session=re.search(r"workspace-log: directory=(/work/[^ ]+) ",serial.read_text(errors="replace"))[1]
                    if basic_desktop:
                        from desktop_session_workload import verify as verify_session
                        session_proof=verify_session(lambda name:stored.read("srvros-work/"+name),session_run)
                        assert stored.read("srvros-work/replay-active.txt")==b"1\n"
                        metadata=stored.read(".srvros/meta").decode().splitlines()[1:]
                        ids=[int(row.split("\t")[1]) for row in metadata if row]
                        assert all(ids) and len(ids)==len(set(ids)), "Persisted file IDs collide"
                        assert stored.read("srvros-work/collision-a.txt")==b"saved alpha\n"
                        assert stored.read("srvros-work/collision-b.txt")==b"saved beta\n"
                        session_proof.update(picker_reopen=True,home_reentry=True,unique_ids=True,active_replay_refused=True)
                        boot_log=stored.read(first_session.removeprefix("/work/")+"/boot.log")
                        assert b"laptop-probe:" not in boot_log and b"aml-probe:" not in boot_log
                    else:
                        assert b"laptop-probe: unsupported chipset" in stored.read(first_session.removeprefix("/work/")+"/boot.log")
                    assert b"deskd: exited" in stored.read(first_session.removeprefix("/work/")+"/exit.log")
                    if args.audio_check:
                        assert b"workspace-devices: audio_state=2" in stored.read(first_session.removeprefix("/work/")+"/exit.log")
                    if manifest.get("config_version", "").startswith("ram-usb-v59-"):
                        boot_log=stored.read(first_session.removeprefix("/work/")+"/boot.log").decode()
                        assert "smc: state=1" in boot_log and "thermal: state=1" in boot_log
                        assert "aml-probe:" not in boot_log
                    if manifest.get("config_version", "").startswith(("ram-usb-v21-", "ram-usb-v22-", "ram-usb-v58-")):
                        boot_log=stored.read(first_session.removeprefix("/work/")+"/boot.log").decode()
                        assert "smc: state=1" in boot_log and "thermal: state=1" in boot_log
                        if manifest["config_version"].startswith("ram-usb-v21-"):
                            assert re.search(r"aml-probe: completed .*errors=0 denied=0 .*heap_remaining=0",boot_log)
                        else:
                            assert "aml-probe:" not in boot_log
                    ui.stream.close();ui.sock.close()
                text = wait_for(serial, lambda s: s.endswith("srv> "), process, args.boot_wait)
                for marker in ("SRVROS_GRUB_CHAINLOAD_TEST", "srvros: entering kernel",
                               "lpss-spi: disabled (experimental transport)",
                               "storage: RAM-only mode; AHCI disabled",
                               "exfat: mounted /fat from initramfs-exfat"):
                    if marker not in text:
                        raise RuntimeError(f"Missing boot marker: {marker}")
                with socket.socket(socket.AF_UNIX, socket.SOCK_STREAM) as qmp:
                    qmp.settimeout(5)
                    qmp.connect(str(qmp_path))
                    qmp.recv(4096)
                    qmp_command(qmp, {"execute": "qmp_capabilities"})
                    send_qmp_text(qmp, "echo grub-usb-ok\n", 0.08)
                    text = wait_for(serial, lambda s: "\ngrub-usb-ok\n" in s, process, 20)
                    if args.audio_check:
                        assert "audio: state=2" in text and "tests_started=0 tests_completed=0" in text
                        offset=len(text)
                        send_qmp_text(qmp,"audio test\n",0.08)
                        wait_for(serial,lambda s:"audio: request queued" in s[offset:],process,20)
                        time.sleep(1.5)
                        send_qmp_text(qmp,"audio\n",0.08)
                        text=wait_for(serial,lambda s:"tests_started=1 tests_completed=1" in s[offset:] and s.endswith("srv> "),process,20)
                        offset=len(text)
                        send_qmp_text(qmp,"run /fat/bin/playwav /fat/share/examples/stereo.wav\n",0.08)
                        text=wait_for(serial,lambda s:"playwav: complete bytes=1152000 underruns=0" in s[offset:] and s.endswith("srv> "),process,30)
                        send_qmp_text(qmp,"audio\n",0.08)
                        text=wait_for(serial,lambda s:"audio-pcm: state=4 owner=0" in s[offset:] and s.endswith("srv> "),process,20)
                    if args.kernel_check:
                        send_qmp_text(qmp, "fpustress\n", 0.08)
                        text = wait_for(serial, lambda s: "fpustress: PASS" in s and s.endswith("srv> "), process, 30)
                        probe = re.search(r"fpustress: PASS iterations=128 traps=256 failures=0 ticks=(\d+) preemptions=(\d+)", text)
                        if probe is None or int(probe[1]) < 128 or int(probe[2]) == 0:
                            raise RuntimeError("Kernel trap probe lacked timer/preemption coverage")
                        send_qmp_text(qmp, "fsck /fat\n", 0.08)
                        text = wait_for(serial, lambda s: "errors=0 ok" in s and s.endswith("srv> "), process, 60)
                        send_qmp_text(qmp, "block\n", 0.08)
                        text = wait_for(serial, lambda s: "block: cache entries=" in s and s.endswith("srv> "), process, 20)
                        cache = re.search(r"block: cache entries=.* service_windows=(\d+)", text)
                        if cache is None or int(cache[1]) == 0:
                            raise RuntimeError("RAM filesystem did not offer cache service windows")
                    if args.console_check:
                        if "calibrated=yes target=100Hz" not in text or "init: readiness=ready" not in text:
                            raise RuntimeError("Timer calibration or init readiness missing")
                        send_qmp_text(qmp, "echo aAzZ []{}~!\n", 0.08)
                        text = wait_for(serial, lambda s: "\naAzZ []{}~!\n" in s, process, 20)
                        send_qmp_text(qmp, "echo ", 0.08)
                        send_qmp_key(qmp, "caps_lock")
                        time.sleep(0.1)
                        send_qmp_text(qmp, "aA", 0.08)
                        send_qmp_key(qmp, "caps_lock")
                        time.sleep(0.1)
                        send_qmp_text(qmp, "\n", 0.08)
                        text = wait_for(serial, lambda s: "\nAa\n" in s, process, 20)
                        send_qmp_text(qmp, "echo ", 0.08)
                        for down in (True, False):
                            qmp_command(qmp, {"execute": "input-send-event", "arguments": {
                                "events": [{"type": "key", "data": {"down": down,
                                    "key": {"type": "qcode", "data": "a"}}}]}})
                            time.sleep(0.7 if down else 0.1)
                        send_qmp_text(qmp, "\n", 0.08)
                        text = wait_for(serial, lambda s: re.search(r"\na{2,}\n", s) is not None,
                                        process, 20)
                        send_qmp_text(qmp, "renderbench\n", 0.08)
                        text = wait_for(serial, lambda s: "serial=off complete=yes" in s and
                                        s.endswith("srv> "), process, 45)
                        time.sleep(0.2)  # Allow the deferred prompt to reach the framebuffer.
                        qmp_command(qmp, {"execute": "screendump", "arguments": {
                            "filename": str(logs / "console-performance.ppm")}})

                    if args.responsiveness_check:
                        send_qmp_text(qmp, "latency reset\n", 0.08)
                        wait_for(serial, lambda s: "latency: reset active=yes" in s and s.endswith("srv> "), process, 20)
                        send_qmp_text(qmp, "renderstress\n", 0.08)
                        wait_for(serial, lambda s: "renderstress: running" in s, process, 20)
                        send_qmp_text(qmp, "aAzZ123", 0.08)
                        text = wait_for(serial, lambda s: "renderstress: input=" in s and s.endswith("srv> "), process, 30)
                        if "renderstress: input=aAzZ123\n" not in text:
                            raise RuntimeError("USB input lost or changed during output stress")
                        result = re.search(r"renderstress: lines=(\d+) us=(\d+) ticks=(\d+) keys=7 dropped=0 complete=yes stopped=no", text)
                        if result is None or int(result[1]) < 32 or int(result[3]) < 2:
                            raise RuntimeError("Sustained output did not complete with timer/input progress")
                        send_qmp_text(qmp, "latency off\n", 0.08)
                        text = wait_for(serial, lambda s: "latency: usb-poll-gap" in s and s.endswith("srv> "), process, 20)
                        for name in ("console", "timer-gap", "usb-poll-gap"):
                            sample = re.search(r"latency: " + name + r" count=(\d+) max_us=(\d+)", text)
                            if sample is None or int(sample[1]) == 0:
                                raise RuntimeError(f"Missing latency samples: {name}")
                        time.sleep(0.2)
                        qmp_command(qmp, {"execute": "screendump", "arguments": {
                            "filename": str(logs / "console-latency.ppm")}})

                        # Escape must cancel a second run and leave the monitor usable.
                        offset = len(text)
                        send_qmp_text(qmp, "renderstress\n", 0.08)
                        wait_for(serial, lambda s: "renderstress: running" in s[offset:], process, 20)
                        send_qmp_key(qmp, "esc")
                        text = wait_for(serial, lambda s: "stopped=yes" in s[offset:] and s.endswith("srv> "), process, 20)

                        # Exercise the user syscall output path and USB Ctrl-C signal
                        # delivery while serial mirroring and framebuffer output run.
                        send_qmp_text(qmp, "run /fat/bin/sh\n", 0.08)
                        wait_for(serial, lambda s: s.endswith(" $ "), process, 20)
                        send_qmp_text(qmp, "yes latency-output\n", 0.08)
                        wait_for(serial, lambda s: s.count("\nlatency-output\n") >= 10, process, 20)
                        for down in (True, False):
                            qmp_command(qmp, {"execute": "input-send-event", "arguments": {"events": [
                                {"type": "key", "data": {"down": down, "key": {"type": "qcode", "data": key}}}
                                for key in ("ctrl", "c")]}})
                            time.sleep(0.1)
                        wait_for(serial, lambda s: s.endswith(" $ "), process, 20)
                        send_qmp_text(qmp, "echo survived-output\n", 0.08)
                        wait_for(serial, lambda s: "\nsurvived-output\n" in s and s.endswith(" $ "), process, 20)
                        send_qmp_text(qmp, "exit\n", 0.08)
                        text = wait_for(serial, lambda s: s.endswith("srv> "), process, 20)

                if has_fatal_exception(text):
                    raise RuntimeError("Fatal kernel exception in chainload test")
            finally:
                process.terminate()
                try:
                    process.wait(timeout=5)
                except subprocess.TimeoutExpired:
                    process.kill()
                    process.wait()
                if progress and sys.exc_info()[0] is None:
                    blobs = [subprocess.check_output(["mtype", "-i", f"{disk}@@1048576", f"::/EFI/srvros/{name}"])
                             for name in (air_efi_trace.GRUB, air_efi_trace.PROBE)]
                    peer = boot.AIR_PEER in manifest["sha256"]
                    expected = air_efi_trace.decode(progress[air_efi_trace.GRUB], progress[air_efi_trace.PROBE],
                                                    release, peer=peer)
                    trace = air_efi_trace.decode(*blobs, release, expected["nonce"], peer=peer)
                    (logs/"efi-progress.json").write_text(json.dumps(trace, indent=2)+"\n")
                    grub_state, checkpoints, kernel = "returned", dict.fromkeys(air_efi_trace.STAGES, 0), "ready"
                    if args.efi_probe_fault == "missing-helper":
                        grub_state, checkpoints, kernel = "load-failed", {}, "absent"
                    elif peer:
                        grub_state = "start-failed"
                        checkpoints = dict(entered=True, stage="display", outcome="MissingDisplayBranch")
                    elif args.efi_probe_fault in ("missing-acpi", "missing-acpi-vector") and manifest.get("efi_config_handoff")==1:
                        checkpoints["locate"] = 0x800000000000000e
                        output = serial.read_text(errors="replace")
                        if "intel-efi-transport: via=uefi verified_pages=19" not in output:
                            raise ValueError("Missing configuration-table or reserved-page proof")
                        if args.efi_probe_fault == "missing-acpi-vector":
                            checkpoints["capture"] = (2 << 32) | 6
                            expected_words = [(11744+i, 0x15a000001+i*0x31000) for i in range(7)]
                            actual_words = [(int(slot), int(word, 16)) for slot,word in re.findall(
                                r"^intel-efi-imported-slot: slot=(\d+) word=(0x[0-9a-f]+)\s*$", output, re.M)]
                            if actual_words != expected_words:
                                raise ValueError(f"Seven-slot configuration handoff mismatch: {actual_words}")
                            if manifest.get("efi_plane_layout"):
                                from intel_gt_range import efi_plane_layout
                                layout = efi_plane_layout(output)
                                if layout != dict(v=1, source=0x059f0383, stride=6144, offset=0, matched=0):
                                    raise ValueError(f"Unexpected EFI plane layout record: {layout}")
                            if manifest.get("efi_scanout_span"):
                                from intel_gt_range import efi_scanout_span
                                span = efi_scanout_span(output)
                                if span != dict(v=1, first=0x8c001001, pages=1484):
                                    raise ValueError(f"Unexpected EFI scanout span: {span}")
                    elif args.efi_probe_fault == "missing-acpi":
                        grub_state, kernel = "start-failed", "absent"
                        checkpoints = dict(entered=0, capture=0, locate=0x800000000000000e)
                    if manifest.get("efi_eg2_clients"):
                        wanted = (dict(state="observed", entries=1, drivers=1, core_drivers=0, children=0, exclusive=0)
                                  if args.efi_probe_fault == "missing-acpi-vector" else None)
                        if wanted and manifest.get("efi_eg2_panel"):
                            wanted.update(entries=3, children=2)
                        if trace.get("eg2_clients") != wanted:
                            raise ValueError(f"Unexpected EFI protocol clients: {trace.get('eg2_clients')}")
                    if manifest.get("efi_eg2_panel"):
                        panel = trace.get("eg2_panel")
                        if args.efi_probe_fault == "missing-acpi-vector":
                            if (not panel or panel.get("state") != "observed" or panel["active_mask"] not in (1, 2)
                                    or panel["active_mask"] != panel["gop_mask"] or not panel["path_hash"]):
                                raise ValueError(f"Missing unique EFI panel child: {panel}")
                        elif panel is not None:
                            raise ValueError(f"Unexpected EFI panel on unmatched hardware: {panel}")
                    if manifest.get("efi_gop_routes"):
                        routes = trace.get("gop_routes")
                        if args.efi_probe_fault == "missing-acpi-vector":
                            matched = "child" + str(panel["active_mask"].bit_length() - 1)
                            if not routes or not any(
                                    any(row["relation"] == "exact" for row in others[matched])
                                    and routes["paths"][gop]["handle"] == routes["paths"][matched]["handle"]
                                    and others["ConOut"]
                                    for gop, others in routes["comparisons"].items()):
                                raise ValueError("Missing same-boot GOP, child and console paths")
                        elif routes is not None:
                            raise ValueError("Unexpected GOP route capture on unmatched hardware")
                    if manifest.get("efi_display_branch") and args.efi_probe_fault == "missing-acpi-vector":
                        output = serial.read_text(errors="replace")
                        branch = air_efi_trace.verify_branch(routes, blobs[1], output)
                        if not branch:
                            raise ValueError("VM did not preserve its selected display branch")
                        if manifest.get("efi_protocol_inventory"):
                            from intel_gt_range import efi_protocol_inventory
                            inventory = efi_protocol_inventory(output)
                            gop = "9042a9de-23dc-4a38-96fb-7aded080516a"
                            if (not inventory or inventory["branch"] != branch
                                    or not all(gop in (inventory["handles"][name] or []) for name in ("gop", "child"))
                                    or inventory["handles"]["pci_driver"] or inventory["handles"]["eg2_driver"]):
                                raise ValueError("Missing exact same-handle EFI protocol inventory")
                        if manifest.get("efi_bcs_marker"):
                            from intel_gt_range import EFI_BCS_OBSERVED, efi_bcs_markers
                            markers = efi_bcs_markers(output)
                            if markers != [dict(v=1, branch=branch, pte=0x8feef001, expected=0x12345678,
                                                first=0x12345678, second=0x12345678, timeouts=0, status=EFI_BCS_OBSERVED)]:
                                raise ValueError("Missing same-branch EFI blitter marker fixture")
                    if trace["grub"] != grub_state or trace["probe"] != checkpoints:
                        raise ValueError("Unexpected EFI progress on OVMF: " + str(trace))
                    marker = (r"^intel-peer-efi-preparation: v=1 root=0x0+ digest=0x0+ matched=0 authority=0\s*$"
                              if peer else rf"^intel-efi-import: status={kernel} ")
                    if not re.search(marker, serial.read_text(errors="replace"), re.M):
                        raise ValueError("Missing kernel import checkpoint")
            if args.audio_check:
                import wave
                from array import array
                captured=logs/"hardware-grub-tone.wav"
                first_capture=logs/"hardware-grub-tone-first.wav"
                first_capture.write_bytes(captured.read_bytes())
                with wave.open(str(first_capture),"rb") as wav:
                    assert wav.getnchannels()==2 and wav.getsampwidth()==2
                    rate=wav.getframerate();samples=array("h",wav.readframes(wav.getnframes()))
                # The first 650 ms contain the half-second test and a quiet tail.
                assert rate==48000
                tone=samples[:int(rate*.65)*2]
                left=tone[::2];assert left==tone[1::2]
                active=[i for i,v in enumerate(left) if abs(v)>20]
                assert active and .45<(active[-1]-active[0])/rate<.6
                assert max(abs(v) for v in left)==1200 and all(v==0 for v in left[-rate//10:])
                from audio_fixture import verify_channel_capture
                pcm_result=verify_channel_capture(samples,rate,start_frame=int(rate*.65))
                (logs/"hardware-grub-pcm.json").write_text(json.dumps(pcm_result,indent=2)+"\n")
            if args.desktop_check:
                # A new VM has a fresh RAM root. Only the USB workspace survives.
                first_serial=logs/"hardware-grub-first-serial.log"
                first_serial.write_bytes(serial.read_bytes());serial.unlink()
                qmp_path.unlink(missing_ok=True)
                process=subprocess.Popen(command,stdout=errors,stderr=errors)
                try:
                    wait_for(serial,lambda s:"deskhelp: page=laptop-trial" in s and "deskd: opened" in s,process,args.boot_wait)
                    ui=QMP(qmp_path)
                    workspace_preferences(ui,serial,process,logs,restored=True,expanded=manifest.get("config_version", "").startswith(("ram-usb-v20-", "ram-usb-v21-", "ram-usb-v22-", "ram-usb-v58-", "ram-usb-v59-", "ram-usb-v53-", "ram-usb-v56-", "ram-usb-v57-")))
                    if basic_desktop:
                        ui.call("human-monitor-command",{"command-line":"sendkey meta_l-spc"});time.sleep(.3)
                        type_text("terminal new app");ui.key("ret")
                        wait_for(serial,lambda s:"deskterm: ready shell=" in s,process,30)
                        time.sleep(.7)
                        type_text(f"sh /work/srvros-work/refusal-{session_run}.sh; echo $? > replay-complete.txt; exit");ui.key("ret")
                        wait_for(serial,lambda s:"deskterm: shell exited status=0" in s,process,30)
                    for keys in ("f10","end","ret"):
                        ui.call("human-monitor-command",{"command-line":"sendkey "+keys});time.sleep(.3)
                    text=wait_for(serial,lambda s:"desktop-trial: desktop returned=yes USB unmounted=yes" in s and s.endswith("srv> "),process,60)
                    assert not has_fatal_exception(text)
                    stored=verify_workspace(stick,volume,1)
                    assert stored.read("srvros-work/Untitled.txt")==b"Laptop trial AaZz09 saved on USB."
                    assert stored.read(shot_path.removeprefix("/work/"))==shot_bytes
                    if basic_desktop:
                        verify_session(lambda name:stored.read("srvros-work/"+name),session_run)
                        assert stored.read("srvros-work/replay-complete.txt")==b"0\n"
                        from desktop_session_workload import verify_refusal
                        session_proof["refusal_receipt"]=verify_refusal(lambda name:stored.read("srvros-work/"+name),session_run,session_run)
                        session_proof["completed_replay_refused"]=True
                    second_session=re.search(r"workspace-log: directory=(/work/[^ ]+) ",text)[1]
                    assert second_session!=first_session
                    from hardware_desktop import collect, FILES
                    recovered=temp/"recovered-usb"
                    (recovered/"srvros-work").mkdir(parents=True)
                    (recovered/"srvros-work/.workspace").write_bytes(stored.read("srvros-work/.workspace"))
                    for folder in (first_session,second_session):
                        relative=folder.removeprefix("/work/")
                        assert b"deskd: exited" in stored.read(relative+"/exit.log")
                        target=recovered/relative;target.mkdir(parents=True)
                        for filename in FILES:
                            try: contents=stored.read(relative+"/"+filename)
                            except StopIteration: continue
                            (target/filename).write_bytes(contents)
                    destination,report=collect(recovered,desktop[1],logs/"desktop-collections")
                    assert len(report["sessions"])==2
                    assert all(item["exit_snapshot_present"] and item["desktop_exit_seen"] and not item["attention"] for item in report["sessions"])
                    if manifest.get("config_version", "").startswith(("ram-usb-v21-", "ram-usb-v22-", "ram-usb-v58-", "ram-usb-v59-")):
                        for session in report["sessions"]:
                            devices=session["devices"]
                            assert set(devices)=={"audio","thermal","smc","pcm"}
                            assert all(value["monotonic_us"]>0 for value in devices.values())
                            assert devices["thermal"]["thermal_state"]==1 and devices["smc"]["smc_state"]==1
                            if args.audio_check: assert devices["audio"]["audio_state"]==2
                    print(f"desktop diagnostics: two sessions collected and verified: {destination}")
                    (logs/"workspace-final.exfat").write_bytes(volume.read_bytes())
                    ui.stream.close();ui.sock.close()
                finally:
                    process.terminate()
                    try: process.wait(timeout=5)
                    except subprocess.TimeoutExpired: process.kill();process.wait()
    (logs/"hardware-grub-result.json").write_text(json.dumps({
        "status":"PASS","release":release,"manifest_sha256":boot.digest(source/"manifest.json"),
        "desktop":args.desktop_check,"device_checks":device_checks,"desktop_session_workload":session_proof if basic_desktop else None,"audio":args.audio_check,
        "audio_codec_timer":args.audio_codec_timer if args.audio_check else None,
        "console":args.console_check,"kernel":args.kernel_check,
        "workspace_table":args.workspace_table,"responsiveness":args.responsiveness_check,"physical_acceptance":"manual-pending"
    },indent=2)+"\n")
    print(f"hardware-boot-smoke: PASS ({release}); GRUB chainload, RAM filesystem, USB input" + (", case/Caps/repeat/renderbench" if args.console_check else ""))
    if args.kernel_check:
        print("kernel: PASS (nested register preservation, timer/preemption, RAM fsck, cache service windows)")
    if args.responsiveness_check:
        print("responsiveness: PASS (USB input under output load, timer progress, latency samples, Escape, userspace Ctrl-C)")
    if args.desktop_check:
        print("Native desktop trial: checklist, USB keyboard editing, verified GUI save, default USB documents/screenshots, durable session logs, preferences across fresh VM boot and two clean unmounts passed.")
    if args.audio_check: print("Staged audio: PASS HDA initialization, saved device status, 500 ms tone, six-second channel WAV, zero underruns and silent tails")
    print(f"Serial log: {serial}")


if __name__ == "__main__":
    main()
