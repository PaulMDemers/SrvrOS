#!/usr/bin/env python3
"""Exercise the staged GRUB -> Limine -> kernel path on a disposable QEMU ESP."""
import argparse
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
from mk_usb_image import Fat32Builder, ESP_TYPE, gpt_entry, gpt_header
from uefi_usb_smoke import default_ovmf_path, qmp_command, send_qmp_text, send_qmp_key, has_fatal_exception


HFW_PROFILES=tuple(f"ram-usb-v{i}-hfw-" for i in range(1,11))

def verify_dense_efi_inventory(observation):
    from hardware_haswell_efi import GOP, PCI_IO, CAPACITY, EG2_PRIVATE, COREEG2_FILE, DRIVER_BINDING, PANEL_WORDS, PANEL_BASELINE

    def guid(value):
        return f"{value:08x}-7654-3210-8000-010203040506"

    shared = [PCI_IO, GOP, EG2_PRIVATE, DRIVER_BINDING, *(guid(index) for index in range(4, 26))]
    expected_protocols = {handle: shared + [guid(0x100 + 2 * handle), guid(0x101 + 2 * handle)]
                          for handle in range(1, 25)}
    expected_opens = [dict(protocol=protocol, agent=agent, controller=controller,
                          attributes=attributes, count=count)
                      for protocol in shared[:16] for agent, controller, attributes, count in
                      ((3, 2, 8, 1), (4, 1, 16, 0x100), (5, 1, 48, 0xffffffff), (6, 2, 8, 7))]
    assert observation["status"] == "observed" and observation["firmware_exclusion"] == "unverified"
    assert observation["aperture"] == 0xa0000000 and observation["protocols"] == expected_protocols
    assert observation["opens"] == expected_opens
    assert observation["modes"] == {2: dict(base=0xa0000000, size=0x420000, stride=1408, console=True)}
    assert observation["images"] == {3: guid(0x1003), 4: COREEG2_FILE}
    assert observation["coreeg2"] == dict(status="observed", handoff="unverified", agent=4,
                                         code_type=3, data_type=4, binding_version=0x10, image_size=0x9000,
                                         supported_rva=0x1000, start_rva=0x1100, stop_rva=0x1200)
    assert observation["panel"] == dict(status="observed", samples=[dict(zip(PANEL_WORDS, PANEL_BASELINE))] * 2)
    assert observation["exit_modules"] == dict(status="observed", images={
        "SaInitDxe": "matched", "PchInitDxe": "metadata-mismatch",
        "SmmControl": "ambiguous", "SmmBaseRuntime": "not-seen",
    })
    assert 3800 <= observation["encoded_bytes"] <= CAPACITY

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


def make_disk(path, loader, source, release, extra_files=None):
    # Same paths and filesystem UUID search as the host entry; only the UUID differs.
    size = 384 * 1024 * 1024
    first, sectors = 2048, size // 512
    last = first + sectors - 1
    backup = last + 2048
    fat = Fat32Builder(size, first)
    efi = fat.add_dir(fat.root_cluster, "EFI")
    fallback = fat.add_dir(efi, "BOOT")
    fat.add_file(fallback, "BOOTX64.EFI", loader.read_bytes())
    srvros = fat.add_dir(efi, "srvros")
    payload = fat.add_dir(srvros, release)
    loader_dir = fat.add_dir(payload, "loader")
    for name in boot.payload_files(json.loads((source / "manifest.json").read_text()).get("config_version")):
        parent = loader_dir if name.startswith("loader/") else payload
        fat.add_file(parent, Path(name).name, (source / name).read_bytes())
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
    # Shorten its window, then scroll to the trackpad controls.
    ui.mouse(613-24, 688-56)
    ui.mouse(0, 0, 1); ui.mouse(0, -80, 1); ui.mouse(0, 0, 0)
    shortcut("pgdn")
    pointer=[613,608]
    def click(x,y):
        ui.mouse(x-pointer[0],y-pointer[1]);pointer[:]=[x,y]
        ui.mouse(0,0,1);ui.mouse(0,0,0)
    if not restored:
        click(545,430-(94 if expanded else 0))  # Speed 5; the initial default is 3.
    click(110,478-(94 if expanded else 0))  # First boot disables acceleration; second re-enables it.
    time.sleep(1)
    ui.call("screendump", {"filename": str(logs / ("workspace-settings-restored.ppm" if restored else "workspace-settings-saved.ppm"))})
    before=len(serial.read_text(errors="replace"))
    shortcut("ctrl-w")
    # Independent process logs can split the prefix ("desktools:"), while the
    # exit payload still identifies the exact role and successful result.
    wait_for(serial, lambda s: "exited role=settings failure=0" in s[before:], process, 30)


def verify_workspace(stick, volume, acceleration):
    from exfat_test_image import ExfatFixture, check_clean_image
    with stick.open("rb") as stream:
        stream.seek(2048*512);saved=stream.read(128*1024*1024)
    volume.write_bytes(saved);check_clean_image(volume)
    fixture=ExfatFixture(saved)
    expected=("srvros-desktop-v2\ntext_size=16\nutc_offset_minutes=0\nclock_flags=3\n"
              f"wallpaper=0\npointer_speed=5\npointer_acceleration={acceleration}\n").encode()
    actual=fixture.read("srvros-work/desktop.conf")
    if actual.startswith((b"srvros-desktop-v3\n",b"srvros-desktop-v4\n")):
        expected=expected.replace(b"srvros-desktop-v2",b"srvros-desktop-v3")+b"disable_while_typing=0\n"
    if actual.startswith(b"srvros-desktop-v4\n"):
        expected=expected.replace(b"srvros-desktop-v3",b"srvros-desktop-v4")+b"tap_to_click=1\ntwo_finger_tap=1\n"
    assert actual==expected, (actual,expected)
    return fixture


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--ap-c3-sim",action="store_true",help="VM-only coordination rehearsal; no C3 or residency MSRs")
    parser.add_argument("--ap-cpus",type=int,choices=(1,2,4,6),default=4)
    parser.add_argument("--ap-inject",choices=("missing","fault","c3-missing","c3-early","c3-fault"))
    parser.add_argument("--boot-wait", type=float, default=180)
    parser.add_argument("--qemu", default="qemu-system-x86_64")
    parser.add_argument("--desktop-check", action="store_true")
    parser.add_argument("--retina-fractional", action="store_true", help="Rehearse fractional scaling on the Retina fixed framebuffer")
    parser.add_argument("--retina-missing-workspace", action="store_true", help="Rehearse Retina trial return without the USB workspace")
    parser.add_argument("--desktop-no-headroom", action="store_true", help="Verify safe desktop refusal at the exFAT file-slot limit")
    parser.add_argument("--audio-check", action="store_true", help="Add HDA to the exact staged desktop and validate a captured test tone and bundled WAV playback")
    parser.add_argument("--audio-codec-timer", choices=("on","off"), default="off", help="QEMU codec timing; callback mode avoids host-load capture drops")
    parser.add_argument("--workspace-table", choices=("mbr", "gpt"), default="mbr")
    parser.add_argument("--keyboard-timeout", action="store_true", help="send no keys and verify the guided trial deadline")
    parser.add_argument("--keyboard-fail", action="store_true", help="inject wrong keys before correct keys in the guided typing rehearsal")
    parser.add_argument("--probe-check", action="store_true")
    parser.add_argument("--probe-missing-workspace", action="store_true")
    efi_fixtures = parser.add_mutually_exclusive_group()
    efi_fixtures.add_argument("--haswell-efi-failure-fixture", action="store_true",
                              help="Exercise the EFI service failure receipt on the disposable ESP")
    efi_fixtures.add_argument("--haswell-efi-dense-fixture", action="store_true",
                              help="Exercise a dense compact EFI inventory on the disposable ESP")
    parser.add_argument("--probe-network", action="store_true", help="Attach ECM to v26 idle capture and require bounded network-worker activity")
    parser.add_argument("--console-check", action="store_true")
    parser.add_argument("--kernel-check", action="store_true")
    parser.add_argument("--responsiveness-check", action="store_true")
    parser.add_argument("--ovmf", default=default_ovmf_path())
    args = parser.parse_args()
    logs = boot.ROOT / "build/review"
    logs.mkdir(parents=True, exist_ok=True)
    (logs/"hardware-grub-result.json").unlink(missing_ok=True)
    (logs/"hardware-grub-pcm.json").unlink(missing_ok=True)
    release = (boot.STAGE / "latest").read_text().strip()
    source = boot.STAGE / release
    manifest=boot.verify(source)
    desktop=boot.DESKTOP_RE.fullmatch(manifest.get("config_version", ""))
    if bool(desktop) != args.desktop_check:
        parser.error("Native desktop stages require --desktop-check; other stages cannot use it")
    retina_desktop = bool(desktop and manifest["config_version"].startswith("ram-usb-v1-retina-"))
    retina_screenshot = retina_desktop and manifest["config_version"].startswith("ram-usb-v1-retina-shot-")
    if args.retina_fractional and (not retina_desktop or args.retina_missing_workspace or retina_screenshot):
        parser.error("--retina-fractional requires the Retina desktop trial with a workspace")
    if args.retina_missing_workspace and (not retina_desktop or args.desktop_no_headroom):
        parser.error("--retina-missing-workspace requires the Retina desktop trial")
    if retina_desktop:
        assert "srvros.desktop-scale=" not in (source / "limine.conf").read_text()
    if manifest.get("config_version", "").startswith(("ram-usb-v54-","ram-usb-v55-","ram-usb-v70-","ram-usb-v71-")):
        parser.error("Ordinary battery sessions use battery_home_desktop_smoke.py --boot-session --case profile-refusal --stage " + release + (" --air61 --services" if manifest["config_version"].startswith("ram-usb-v71-") else " --services" if manifest["config_version"].startswith("ram-usb-v55-") else " --air61" if manifest["config_version"].startswith("ram-usb-v70-") else ""))
    basic_desktop=bool(desktop and manifest["config_version"].startswith("ram-usb-v53-"))
    if args.desktop_no_headroom and (not desktop or basic_desktop or retina_desktop or args.audio_check):
        parser.error("--desktop-no-headroom requires an ordinary desktop stage without audio checking")
    session_run="0123456789abcdef"
    probe=boot.LAPTOP_PROBE_RE.fullmatch(manifest.get("config_version", ""))
    if bool(probe) != args.probe_check or (args.probe_missing_workspace and not probe):
        parser.error("Automatic laptop probe stages require --probe-check")
    if args.audio_check and (not desktop or not manifest["config_version"].startswith(("ram-usb-v21-", "ram-usb-v22-", "ram-usb-v58-", "ram-usb-v59-", "ram-usb-v31-", "ram-usb-v36-", "ram-usb-v37-", "ram-usb-v57-"))):
        parser.error("--audio-check requires an audio-enabled desktop stage")
    keyboard_capture=bool(probe and manifest["config_version"].startswith(("ram-usb-v27-","ram-usb-v28-")))
    if args.keyboard_fail and args.keyboard_timeout: parser.error("choose wrong input or timeout")
    keyboard_retry=bool(probe and manifest["config_version"].startswith("ram-usb-v28-"))
    keyboard_negative=args.keyboard_timeout or (args.keyboard_fail and not keyboard_retry)
    if keyboard_negative and not keyboard_capture: parser.error("--keyboard-fail requires keyboard capture")
    wifi_firmware=bool(probe and manifest["config_version"].startswith(("ram-usb-wifi-fw-v1-","ram-usb-wifi-fw-v2-","ram-usb-wifi-fw-v3-","ram-usb-wifi-fw-v4-","ram-usb-wifi-fw-v5-","ram-usb-wifi-fw-v6-","ram-usb-wifi-fw-v7-","ram-usb-wifi-fw-v8-","ram-usb-wifi-fw-v9-","ram-usb-wifi-fw-v10-","ram-usb-wifi-fw-v11-","ram-usb-wifi-fw-v12-","ram-usb-wifi-fw-v13-","ram-usb-wifi-fw-v14-","ram-usb-wifi-fw-v15-","ram-usb-wifi-fw-v16-","ram-usb-wifi-fw-v17-","ram-usb-wifi-fw-v18-","ram-usb-wifi-fw-v19-","ram-usb-wifi-fw-v20-","ram-usb-wifi-fw-v21-","ram-usb-wifi-fw-v22-","ram-usb-wifi-fw-v23-","ram-usb-wifi-fw-v24-","ram-usb-wifi-fw-v25-","ram-usb-wifi-fw-v26-","ram-usb-wifi-fw-v27-","ram-usb-wifi-fw-v28-","ram-usb-wifi-fw-v29-","ram-usb-wifi-fw-v30-","ram-usb-wifi-fw-v31-","ram-usb-wifi-fw-v32-","ram-usb-wifi-fw-v33-","ram-usb-wifi-fw-v34-","ram-usb-wifi-fw-v35-","ram-usb-wifi-fw-v36-","ram-usb-wifi-fw-v37-","ram-usb-wifi-fw-v38-","ram-usb-wifi-fw-v39-","ram-usb-wifi-fw-v40-","ram-usb-wifi-fw-v41-","ram-usb-wifi-fw-v42-","ram-usb-wifi-fw-v43-","ram-usb-wifi-fw-v44-","ram-usb-wifi-fw-v45-","ram-usb-wifi-fw-v46-","ram-usb-wifi-fw-v47-","ram-usb-wifi-fw-v48-","ram-usb-wifi-fw-v49-","ram-usb-wifi-fw-v50-","ram-usb-wifi-fw-v51-","ram-usb-wifi-fw-v52-","ram-usb-wifi-fw-v53-","ram-usb-wifi-fw-v54-","ram-usb-wifi-fw-v55-","ram-usb-wifi-fw-v56-","ram-usb-wifi-fw-v57-","ram-usb-wifi-fw-v58-","ram-usb-wifi-fw-v59-","ram-usb-wifi-fw-v60-","ram-usb-wifi-fw-v61-","ram-usb-wifi-fw-v62-","ram-usb-wifi-fw-v63-","ram-usb-wifi-fw-v64-","ram-usb-wifi-fw-v65-","ram-usb-wifi-fw-v66-","ram-usb-wifi-fw-v67-", "ram-usb-wifi-fw-v68-", "ram-usb-wifi-fw-v69-", "ram-usb-wifi-fw-v70-", "ram-usb-wifi-fw-v71-","ram-usb-wifi-fw-v72-","ram-usb-wifi-fw-v73-","ram-usb-wifi-fw-v74-","ram-usb-wifi-fw-v75-","ram-usb-wifi-fw-v76-","ram-usb-wifi-fw-v77-","ram-usb-wifi-fw-v78-","ram-usb-wifi-fw-v79-","ram-usb-wifi-fw-v80-","ram-usb-wifi-fw-v81-","ram-usb-wifi-fw-v82-","ram-usb-wifi-fw-v83-","ram-usb-wifi-fw-v84-","ram-usb-wifi-fw-v85-","ram-usb-wifi-fw-v86-","ram-usb-wifi-fw-v87-","ram-usb-wifi-fw-v88-","ram-usb-wifi-fw-v89-","ram-usb-wifi-fw-v90-","ram-usb-wifi-fw-v91-","ram-usb-wifi-fw-v92-","ram-usb-wifi-fw-v93-","ram-usb-wifi-fw-v94-","ram-usb-wifi-fw-v95-","ram-usb-wifi-fw-v96-","ram-usb-wifi-fw-v97-","ram-usb-wifi-fw-v98-","ram-usb-wifi-fw-v99-","ram-usb-wifi-fw-v100-","ram-usb-wifi-fw-v101-","ram-usb-wifi-fw-v102-","ram-usb-wifi-fw-v116-","ram-usb-wifi-fw-v117-","ram-usb-wifi-fw-v118-","ram-usb-wifi-fw-v119-","ram-usb-wifi-fw-v120-","ram-usb-wifi-fw-v121-","ram-usb-wifi-fw-v122-","ram-usb-wifi-fw-v123-","ram-usb-wifi-fw-v124-","ram-usb-wifi-fw-v125-","ram-usb-wifi-fw-v126-","ram-usb-wifi-fw-v127-","ram-usb-wifi-fw-v128-","ram-usb-wifi-fw-v129-","ram-usb-wifi-fw-v130-","ram-usb-wifi-fw-v131-","ram-usb-wifi-fw-v132-","ram-usb-wifi-fw-v133-","ram-usb-wifi-fw-v134-","ram-usb-wifi-fw-v135-","ram-usb-wifi-fw-v136-","ram-usb-wifi-fw-v137-","ram-usb-wifi-fw-v138-","ram-usb-wifi-fw-v139-","ram-usb-wifi-fw-v140-","ram-usb-wifi-fw-v142-","ram-usb-wifi-fw-v143-","ram-usb-wifi-fw-v147-","ram-usb-wifi-fw-v148-","ram-usb-wifi-fw-v149-")))
    wifi_ui_capture=bool(probe and manifest["config_version"].startswith(("ram-usb-wifi-fw-v103-","ram-usb-wifi-fw-v104-","ram-usb-wifi-fw-v105-","ram-usb-wifi-fw-v106-","ram-usb-wifi-fw-v107-")))
    wifi_5ghz_prereq=bool(probe and manifest["config_version"].startswith(("ram-usb-wifi-fw-v108-","ram-usb-wifi-fw-v109-","ram-usb-wifi-fw-v110-","ram-usb-wifi-fw-v111-","ram-usb-wifi-fw-v112-","ram-usb-wifi-fw-v113-","ram-usb-wifi-fw-v114-","ram-usb-wifi-fw-v115-","ram-usb-wifi-fw-v116-","ram-usb-wifi-fw-v117-","ram-usb-wifi-fw-v118-","ram-usb-wifi-fw-v119-","ram-usb-wifi-fw-v120-","ram-usb-wifi-fw-v121-","ram-usb-wifi-fw-v122-","ram-usb-wifi-fw-v123-","ram-usb-wifi-fw-v124-","ram-usb-wifi-fw-v125-","ram-usb-wifi-fw-v126-","ram-usb-wifi-fw-v127-","ram-usb-wifi-fw-v128-","ram-usb-wifi-fw-v129-","ram-usb-wifi-fw-v130-","ram-usb-wifi-fw-v131-","ram-usb-wifi-fw-v132-","ram-usb-wifi-fw-v133-","ram-usb-wifi-fw-v134-","ram-usb-wifi-fw-v135-","ram-usb-wifi-fw-v136-","ram-usb-wifi-fw-v137-","ram-usb-wifi-fw-v138-","ram-usb-wifi-fw-v139-","ram-usb-wifi-fw-v140-","ram-usb-wifi-fw-v142-","ram-usb-wifi-fw-v143-","ram-usb-wifi-fw-v147-","ram-usb-wifi-fw-v148-","ram-usb-wifi-fw-v149-","ram-usb-wifi-fw-v150-","ram-usb-wifi-fw-v151-","ram-usb-wifi-fw-v152-","ram-usb-wifi-fw-v153-","ram-usb-wifi-fw-v154-","ram-usb-wifi-fw-v155-","ram-usb-wifi-fw-v144-","ram-usb-wifi-fw-v145-","ram-usb-wifi-fw-v146-")))
    wifi_firmware=wifi_firmware or wifi_ui_capture or wifi_5ghz_prereq
    wifi_calibration=bool(probe and "srvros.capture=wifi-calibration" in (source/"limine.conf").read_text())
    wifi_capture=wifi_firmware or wifi_calibration or bool(probe and manifest["config_version"].startswith("ram-usb-v39-"))
    wifi_nop5=bool(probe and manifest["config_version"].startswith("ram-usb-wifi-fw-v134-"))
    wifi_stream5=bool(probe and manifest["config_version"].startswith(("ram-usb-wifi-fw-v135-","ram-usb-wifi-fw-v136-","ram-usb-wifi-fw-v137-","ram-usb-wifi-fw-v138-","ram-usb-wifi-fw-v139-","ram-usb-wifi-fw-v140-","ram-usb-wifi-fw-v142-","ram-usb-wifi-fw-v143-","ram-usb-wifi-fw-v147-","ram-usb-wifi-fw-v148-","ram-usb-wifi-fw-v149-","ram-usb-wifi-fw-v150-","ram-usb-wifi-fw-v151-","ram-usb-wifi-fw-v152-","ram-usb-wifi-fw-v153-","ram-usb-wifi-fw-v154-","ram-usb-wifi-fw-v155-")))
    wifi_stream5_dhcp=bool(probe and manifest["config_version"].startswith("ram-usb-wifi-fw-v136-"))
    wifi_stack5=bool(probe and manifest["config_version"].startswith(("ram-usb-wifi-fw-v137-","ram-usb-wifi-fw-v138-","ram-usb-wifi-fw-v139-","ram-usb-wifi-fw-v140-","ram-usb-wifi-fw-v142-","ram-usb-wifi-fw-v143-","ram-usb-wifi-fw-v147-","ram-usb-wifi-fw-v148-","ram-usb-wifi-fw-v149-","ram-usb-wifi-fw-v150-","ram-usb-wifi-fw-v151-","ram-usb-wifi-fw-v152-","ram-usb-wifi-fw-v153-","ram-usb-wifi-fw-v154-","ram-usb-wifi-fw-v155-")))
    wifi_early5=bool(probe and manifest["config_version"].startswith(("ram-usb-wifi-fw-v144-","ram-usb-wifi-fw-v145-","ram-usb-wifi-fw-v146-")))
    wifi_http_reconnect5=bool(probe and manifest["config_version"].startswith(("ram-usb-wifi-fw-v143-","ram-usb-wifi-fw-v147-","ram-usb-wifi-fw-v148-","ram-usb-wifi-fw-v149-")))
    wifi_http5=bool(probe and manifest["config_version"].startswith("ram-usb-wifi-fw-v139-"))
    wifi_reconnect5=bool(probe and manifest["config_version"].startswith(("ram-usb-wifi-fw-v140-","ram-usb-wifi-fw-v142-","ram-usb-wifi-fw-v143-","ram-usb-wifi-fw-v147-","ram-usb-wifi-fw-v148-","ram-usb-wifi-fw-v149-")))
    wifi_desktop_owner=bool(probe and manifest["config_version"].startswith(("ram-usb-wifi-fw-v150-","ram-usb-wifi-fw-v151-","ram-usb-wifi-fw-v152-","ram-usb-wifi-fw-v153-","ram-usb-wifi-fw-v154-","ram-usb-wifi-fw-v155-")))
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
        assert ("srvros.wifi-desktop-reconnect=1" in tokens)==manifest["config_version"].startswith("ram-usb-wifi-fw-v152-")
        assert ("srvros.wifi-desktop-reattach=1" in tokens)==manifest["config_version"].startswith(("ram-usb-wifi-fw-v153-","ram-usb-wifi-fw-v154-"))
        assert ("srvros.wifi-desktop-replug=1" in tokens)==manifest["config_version"].startswith("ram-usb-wifi-fw-v154-")
        assert ("srvros.wifi-desktop-active-remove=1" in tokens)==manifest["config_version"].startswith("ram-usb-wifi-fw-v155-")
        assert ("srvros.wifi-cal5-cleanup=1" in tokens)==manifest["config_version"].startswith(("ram-usb-wifi-fw-v138-","ram-usb-wifi-fw-v139-","ram-usb-wifi-fw-v140-","ram-usb-wifi-fw-v142-","ram-usb-wifi-fw-v143-","ram-usb-wifi-fw-v147-","ram-usb-wifi-fw-v148-","ram-usb-wifi-fw-v149-","ram-usb-wifi-fw-v150-","ram-usb-wifi-fw-v151-","ram-usb-wifi-fw-v152-","ram-usb-wifi-fw-v153-","ram-usb-wifi-fw-v154-","ram-usb-wifi-fw-v155-"))
        assert ("srvros.wifi-http5=1" in tokens)==manifest["config_version"].startswith("ram-usb-wifi-fw-v139-")
        assert ("srvros.wifi-reconnect5=1" in tokens)==wifi_reconnect5
        assert ("srvros.wifi-reconnect5-http=1" in tokens)==wifi_http_reconnect5
        assert ("srvros.wifi-cal5-prime=1" in tokens)==manifest["config_version"].startswith(("ram-usb-wifi-fw-v147-","ram-usb-wifi-fw-v148-","ram-usb-wifi-fw-v149-","ram-usb-wifi-fw-v151-","ram-usb-wifi-fw-v152-","ram-usb-wifi-fw-v153-","ram-usb-wifi-fw-v154-","ram-usb-wifi-fw-v155-"))
        assert ("srvros.wifi-survey5=1" in tokens)==manifest["config_version"].startswith(("ram-usb-wifi-fw-v148-","ram-usb-wifi-fw-v149-","ram-usb-wifi-fw-v151-","ram-usb-wifi-fw-v152-","ram-usb-wifi-fw-v153-","ram-usb-wifi-fw-v154-","ram-usb-wifi-fw-v155-"))
        assert ("srvros.wifi-first-auth5=1" in tokens)==manifest["config_version"].startswith(("ram-usb-wifi-fw-v149-","ram-usb-wifi-fw-v151-","ram-usb-wifi-fw-v152-","ram-usb-wifi-fw-v153-","ram-usb-wifi-fw-v154-","ram-usb-wifi-fw-v155-"))
        assert not tokens.intersection({"srvros.wifi-wpa5=1","srvros.wifi-data5=1","srvros.wifi-provider5=1","srvros.wifi-reuse5=1","srvros.wifi-nop5=1"})
    if wifi_nop5:
        config=(source/"limine.conf").read_text()
        assert "srvros.wifi-nop5=1" in config and "srvros.wifi-tx5-owner=1" in config
        assert not any(t in config for t in ("srvros.wifi-join5=1","srvros.wifi-eapol5=1","srvros.wifi-wpa5=1","srvros.wifi-data5=1","srvros.wifi-provider5=1","srvros.wifi-reuse5=1"))

    hfw_capture=bool(probe and manifest["config_version"].startswith(HFW_PROFILES))
    hsw_vblank = bool(probe and manifest["config_version"].startswith(boot.HSW_VBLANK_PROFILES))
    hsw_copy = hsw_vblank and manifest["config_version"].startswith(boot.HSW_VBLANK_COPY_PROFILES)
    hsw_attended = hsw_vblank and manifest["config_version"].startswith(boot.HSW_VBLANK_ATTENDED_PROFILES)
    hsw_present = hsw_attended or (hsw_vblank and manifest["config_version"].startswith(boot.HSW_VBLANK_PRESENT_PROFILE))
    if hsw_attended and manifest["config_version"].startswith(boot.HSW_VBLANK_ATTENDED_POINTER_PROFILE):
        # A foreign-platform refusal never reaches the native trackpad producer.
        trackpad_receipt = (b"hsw-present-trackpad: found=%u ready=%u pointer=%u gestures=%u "
                            b"contacts=%u motion=%u scroll=%u buttons=%u errors=%u overflow=%u\n\0")
        if trackpad_receipt not in (source / "srvros.elf").read_bytes():
            parser.error("The staged kernel lacks the attended trackpad button-edge receipt. Rebuild it before staging.")
    hsw_capture=hsw_vblank or bool(probe and manifest["config_version"].startswith(("ram-usb-v1-hsw-","ram-usb-v2-hsw-","ram-usb-v3-hsw-","ram-usb-v4-hsw-","ram-usb-v5-hsw-","ram-usb-v6-hsw-","ram-usb-v7-hsw-","ram-usb-v8-hsw-","ram-usb-v9-hsw-","ram-usb-v10-hsw-","ram-usb-v11-hsw-","ram-usb-v12-hsw-","ram-usb-v13-hsw-","ram-usb-v14-hsw-","ram-usb-v15-hsw-","ram-usb-v16-hsw-","ram-usb-v17-hsw-","ram-usb-v18-hsw-","ram-usb-v19-hsw-",*boot.HSW_EFI_PROFILES)))
    ap_capture=bool(probe and manifest["config_version"].startswith("ram-usb-v1-ap-owner-"))
    coord_capture=bool(probe and manifest["config_version"].startswith(("ram-usb-v1-ap-c3-","ram-usb-v1-ap-package-","ram-usb-v1-ap-platform-")))
    if args.ap_c3_sim and not coord_capture: parser.error("C3 simulation requires coordinated diagnostic stage")
    if args.ap_inject and not (ap_capture or (coord_capture and args.ap_c3_sim)): parser.error("AP injection requires AP diagnostic/simulation")
    if args.ap_inject and args.ap_inject.startswith("c3-") and not args.ap_c3_sim: parser.error("C3 injections require simulation")
    cpu_load_capture=bool(probe and manifest["config_version"].startswith(("ram-usb-v35-","ram-usb-v1-mwait-","ram-usb-v1-ap-c3-","ram-usb-v1-ap-package-","ram-usb-v1-ap-platform-")))
    audio_listen=bool(probe and manifest["config_version"].startswith("ram-usb-v1-audio-listen-"))
    idle_capture=bool(probe and manifest["config_version"].startswith("ram-usb-v23-laptop-probe-"))
    posix_capture=bool(probe and manifest["config_version"].startswith("ram-usb-v1-posix-"))
    storage_only_capture=bool(probe and manifest["config_version"].startswith(("ram-usb-v1-storage-only-","ram-usb-v2-storage-only-","ram-usb-v3-storage-only-")))
    storage_wait_capture=bool(probe and manifest["config_version"].startswith("ram-usb-v1-storage-wait-"))
    desktop_idle_capture=bool(probe and manifest["config_version"].startswith(("ram-usb-v25-laptop-probe-","ram-usb-v26-laptop-probe-")))
    battery_preflight=bool(probe and manifest["config_version"].startswith("ram-usb-v60-"))
    power_telemetry=bool(probe and manifest["config_version"].startswith(("ram-usb-v26-laptop-probe-","ram-usb-v35-","ram-usb-v1-mwait-")))
    if args.probe_network and not (desktop_idle_capture and power_telemetry):
        parser.error("--probe-network requires the v26 desktop idle/power stage")
    auto_return=manifest["config_version"].endswith("-auto-return")
    battery_home_work=bool(probe and manifest["config_version"].startswith("ram-usb-v69-"))
    battery_home_transitions=bool(probe and manifest["config_version"].startswith(("ram-usb-v52-","ram-usb-v68-")))
    battery_home_desktop=bool(probe and manifest["config_version"].startswith(("ram-usb-v51-","ram-usb-v67-")))
    battery_home_session=bool(probe and manifest["config_version"].startswith(("ram-usb-v49-","ram-usb-v66-")))
    battery_home=bool(probe and manifest["config_version"].startswith(("ram-usb-v48-","ram-usb-v65-")))
    battery_smbus_transitions=bool(probe and manifest["config_version"].startswith("ram-usb-v63-"))
    battery_smbus_files=bool(probe and manifest["config_version"].startswith(("ram-usb-v47-","ram-usb-v64-")))
    battery_smbus=bool(probe and manifest["config_version"].startswith(("ram-usb-v46-","ram-usb-v62-")))
    battery_query=bool(probe and manifest["config_version"].startswith("ram-usb-v45-"))
    battery_controls=bool(probe and not wifi_calibration and manifest["config_version"].startswith("ram-usb-v44-"))
    battery_app_files=bool(probe and "srvros.capture=battery-app-files" in (source/"limine.conf").read_text())
    battery_load=bool(probe and manifest["config_version"].startswith("ram-usb-v42-"))
    battery_text=bool(probe and manifest["config_version"].startswith("ram-usb-v41-"))
    battery_desktop=bool(probe and manifest["config_version"].startswith("ram-usb-v40-"))
    battery_service=bool(probe and manifest["config_version"].startswith(("ram-usb-v33-","ram-usb-v34-","ram-usb-v36-","ram-usb-v38-")))
    battery_transitions=bool(probe and manifest["config_version"].startswith("ram-usb-v32-"))
    battery_capture=bool(probe and not wifi_calibration and manifest["config_version"].startswith(("ram-usb-v31-","ram-usb-v32-","ram-usb-v33-","ram-usb-v34-","ram-usb-v36-","ram-usb-v38-","ram-usb-v40-","ram-usb-v41-","ram-usb-v42-","ram-usb-v43-","ram-usb-v44-","ram-usb-v45-","ram-usb-v46-","ram-usb-v47-","ram-usb-v48-","ram-usb-v49-","ram-usb-v51-","ram-usb-v52-","ram-usb-v61-","ram-usb-v62-","ram-usb-v63-","ram-usb-v64-","ram-usb-v65-","ram-usb-v66-","ram-usb-v67-","ram-usb-v68-","ram-usb-v69-")))
    battery_filesystem=battery_smbus_files or battery_app_files or battery_load or bool(probe and manifest["config_version"].startswith("ram-usb-v38-"))
    battery_usb_write=bool(probe and manifest["config_version"].startswith("ram-usb-v36-"))
    battery_marker="battery-smbus-transitions-capture" if battery_smbus_transitions else "battery-home-work-capture" if battery_home_work else "battery-home-transitions-capture" if battery_home_transitions else "battery-home-desktop-capture" if battery_home_desktop else "battery-home-session-capture" if battery_home_session else "battery-home-capture" if battery_home else "battery-smbus-files-capture" if battery_smbus_files else "battery-smbus-capture" if battery_smbus else "battery-query-capture" if battery_query else "battery-controls-capture" if battery_controls else "battery-app-files-capture" if battery_app_files else "battery-load-capture" if battery_load else "battery-text-capture" if battery_text else "battery-desktop-capture" if battery_desktop else "battery-service-capture" if battery_service else "battery-transition-capture" if battery_transitions else "battery-capture"
    aml_capture=bool(probe and manifest["config_version"].startswith("ram-usb-v24-laptop-probe-"))
    scaled_desktop=retina_desktop or bool(desktop and manifest["config_version"].startswith(("ram-usb-v29-","ram-usb-v30-","ram-usb-v31-", "ram-usb-v36-", "ram-usb-v37-")))
    workspace=desktop or probe
    hsw_efi = boot.HSW_EFI_FILE in manifest["sha256"]
    efi_failure = args.haswell_efi_failure_fixture
    efi_dense = args.haswell_efi_dense_fixture
    if (efi_failure or efi_dense) and (not hsw_efi or not manifest["config_version"].startswith(boot.HSW_EFI_PROFILE)):
        parser.error("EFI fixtures require the current Haswell EFI trial profile")
    if hsw_efi:
        from hardware_haswell_efi import decode, seed, ESP_NAME
        efi_version = 6 if hsw_vblank else next(version for version, prefix in enumerate(boot.HSW_EFI_PROFILES, 1)
                           if manifest["config_version"].startswith(prefix))
        efi_nonce = "8b7a6258ce133ed54ea6b081fca8c759"
        efi_case = "failure" if efi_failure else "dense" if efi_dense else "no-usb" if args.probe_missing_workspace else "usb"
        efi_path = logs / f"haswell-efi-{efi_case}.bin"
        efi_path.unlink(missing_ok=True)

        def verify_efi_inventory(disk):
            subprocess.run(["mcopy", "-i", str(disk) + "@@1048576",
                            "::/" + ESP_NAME, str(efi_path)], check=True)
            observation = decode(efi_path.read_bytes(), release, efi_nonce, version=efi_version)
            if efi_failure:
                assert (observation["status"], observation["phase"], observation["error_code"],
                        observation["efi_status"]) == ("unavailable", "pci-handles", 1, 0x8000000000000007), observation
                assert observation["firmware_exclusion"] == "unverified", observation
                print("Haswell EFI inventory: unavailable receipt verified for LocateHandleBuffer EFI_DEVICE_ERROR")
            elif efi_dense:
                verify_dense_efi_inventory(observation)
                print(f"Haswell EFI inventory: dense fixture verified in {observation['encoded_bytes']} bytes")
            else:
                assert observation["status"] == "absent", observation
                print("Haswell EFI inventory: foreign platform receipt verified")

    serial = logs / "hardware-grub-serial.log"
    serial.unlink(missing_ok=True)
    with tempfile.TemporaryDirectory(prefix="srvros-grub-") as tmp:
        temp = Path(tmp)
        cfg = temp / "grub.cfg"
        cfg.write_text("serial --unit=0 --speed=115200\nterminal_output console serial\n"
                       "echo SRVROS_GRUB_CHAINLOAD_TEST\nset default=srvros-current\n" +
                       boot.grub_config("5352-5652", release,
                                        haswell_efi_releases=(release,) if hsw_efi else ()))
        subprocess.run(["grub-script-check", str(cfg)], check=True)
        loader = temp / "BOOTX64.EFI"
        subprocess.run(["grub-mkstandalone", "-O", "x86_64-efi", "--locales=", "--fonts=",
                        "--modules=part_gpt fat chain search search_fs_uuid normal serial terminal",
                        "-o", str(loader), f"boot/grub/grub.cfg={cfg}"], check=True)
        disk = temp / "esp.img"
        vm_source=source
        if efi_failure or efi_dense:
            vm_source = temp / "efi-fixture-payload"
            shutil.copytree(source, vm_source)
            helper = "HSWFW-FAIL.EFI" if efi_failure else "HSWFW-DENSE.EFI"
            shutil.copyfile(boot.ROOT / "build/tests" / helper, vm_source / boot.HSW_EFI_FILE)
        if args.ap_inject or args.ap_c3_sim:
            vm_source=temp/"injected-payload"
            shutil.copytree(source,vm_source)
            for name in ("limine.conf","loader/limine.conf"):
                p=vm_source/name;marker="srvros.ap=c3-test" if coord_capture else "srvros.capture=ap-ownership"
                extra=(" srvros.ap-protocol=simulate" if args.ap_c3_sim else "")+(f" srvros.ap-inject={args.ap_inject}" if args.ap_inject else "")
                p.write_text(p.read_text().replace(marker,marker+extra))
        make_disk(disk, loader, vm_source, release, {ESP_NAME: seed(release, efi_nonce, version=efi_version)} if hsw_efi else None)
        qmp_path = temp / "qmp.sock"
        command = [args.qemu, "-M", "q35", "-m", "2G",
                   "-drive", f"if=pflash,format=raw,readonly=on,file={args.ovmf}",
                   "-drive", f"format=raw,file={disk}",
                   "-device", "qemu-xhci,id=xhci", "-device", "usb-kbd,bus=xhci.0",
                   "-serial", f"file:{serial}", "-qmp", f"unix:{qmp_path},server=on,wait=off",
                   "-monitor", "none", "-display", "none", "-no-reboot"]
        if hfw_capture or hsw_capture or ap_capture or coord_capture: command += ["-smp",str(args.ap_cpus)]
        if scaled_desktop:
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
        with (logs / "hardware-grub-qemu.log").open("wb") as errors:
            process = subprocess.Popen(command, stdout=errors, stderr=errors)
            try:
                work = boot.AIR61_WORK_RE.fullmatch(manifest["config_version"])
                if work or boot.AIR61_SSD_RE.fullmatch(manifest["config_version"]):
                    marker = ("air61-scratch: REFUSED platform or invalid profile" if work else
                              "air61-ssd: REFUSED platform or invalid profile; restart manually")
                    text = wait_for(serial, lambda s: marker in s, process, args.boot_wait)
                    assert "SRVROS_GRUB_CHAINLOAD_TEST" in text and not has_fatal_exception(text)
                    assert not any(s in text for s in ("ahci: abar=", "air61-ssd-sample:", "air61-ssd-controller:",
                                                       "air61-ssd-gpt:", "air61-ssd-partition:", "air61-ssd-discovery:",
                                                       "air61-ssd-port:", "air61-ssd-reset:", "workspace: ready", "init: started",
                                                       "exfat: mounted"))
                    result = dict(status="PASS", release=release,
                                  manifest_sha256=boot.digest(source/"manifest.json"),
                                  foreign_platform_refused=True, native_acceptance=False)
                    (logs/"hardware-grub-result.json").write_text(json.dumps(result, indent=2)+"\n")
                    print(f"Air6,1 SSD probe: PASS ({release}); foreign platform refused before AHCI or mounts")
                    return
                if args.retina_missing_workspace:
                    marker = "retina-trial: saved=0 USB unmounted=yes; returning to Ubuntu"
                    text = wait_for(serial, lambda s: marker in s, process, args.boot_wait)
                    assert "retina-trial: workspace unavailable; desktop skipped" in text
                    assert "deskd: ready" not in text and process.wait(timeout=30) == 0
                    result = dict(status="PASS", release=release, manifest_sha256=boot.digest(source/"manifest.json"),
                                  retina_missing_workspace=True, returned=True)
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
                    if args.probe_missing_workspace and manifest["config_version"].startswith(("ram-usb-wifi-fw-v142-","ram-usb-wifi-fw-v143-","ram-usb-wifi-fw-v147-","ram-usb-wifi-fw-v148-","ram-usb-wifi-fw-v149-")):
                        text=wait_for(serial,lambda s:"neither persistent destination admitted" in s,process,args.boot_wait)
                        assert process.poll() is None and "wifi-firmware: slot=" not in text
                        assert "laptop-capture: returning to Ubuntu" not in text
                        print(f"laptop-probe-smoke: PASS ({release}); expected dual-destination refusal hold")
                        return
                    if args.probe_missing_workspace:
                        text=wait_for(serial,lambda s:("laptop-capture: returning to Ubuntu" if auto_return else "laptop-capture: HALTED") in s,process,args.boot_wait)
                        if auto_return:
                            assert process.wait(timeout=30)==0
                        else:
                            time.sleep(2)
                            assert process.poll() is None and "laptop-capture: returning" not in text
                        assert "laptop-capture: saved=NO unmounted=NO" in text
                        if hsw_vblank:
                            assert "hsw-vblank:" not in text and "hsw-vblank-progress:" not in text
                            assert "hsw-present:" not in text and "hsw-present-progress:" not in text
                            assert "hsw-copy:" not in text and "hsw-copy-progress:" not in text
                        if manifest['config_version'].startswith('ram-usb-v15-hsw-'):
                            assert 'hsw-ownership-progress:' not in text and 'hsw-requester-hold:' not in text
                        if manifest['config_version'].startswith(('ram-usb-v16-hsw-', 'ram-usb-v17-hsw-', 'ram-usb-v18-hsw-', 'ram-usb-v19-hsw-', *boot.HSW_EFI_PROFILES)):
                            assert 'hsw-forcewake-progress:' not in text and 'hsw-reset-free-audit:' not in text
                        if manifest['config_version'].startswith(('ram-usb-v17-hsw-', 'ram-usb-v18-hsw-', 'ram-usb-v19-hsw-', *boot.HSW_EFI_PROFILES)):
                            assert 'hsw-engine-hold:' not in text
                        if manifest['config_version'].startswith(('ram-usb-v18-hsw-', 'ram-usb-v19-hsw-', *boot.HSW_EFI_PROFILES)):
                            assert 'hsw-blitter-provider:' not in text
                        if manifest['config_version'].startswith(('ram-usb-v19-hsw-', *boot.HSW_EFI_PROFILES)):
                            assert 'hsw-completion-page:' not in text
                        if wifi_firmware and not auto_return:
                            assert "wifi-held: logging=0" in text
                            assert "Hold the power button until off" in text
                        if hsw_efi:
                            verify_efi_inventory(disk)
                        print(f"laptop-probe-smoke: PASS ({release}); missing workspace " + ("returns without starting probe" if auto_return else "halts without reboot"))
                        return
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
                        assert "laptop-capture: completed=NO" in text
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
                    elif not (audio_listen or storage_only_capture or idle_capture or aml_capture or desktop_idle_capture or battery_capture or cpu_load_capture or wifi_capture or posix_capture or ap_capture or hsw_capture or hfw_capture): assert "laptop-probe: unsupported chipset; no register access" in text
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
                        if not (audio_listen or storage_only_capture or idle_capture or aml_capture or desktop_idle_capture or battery_capture or cpu_load_capture or wifi_capture or posix_capture or ap_capture or hsw_capture or hfw_capture):
                            assert (b"battery-preflight: REFUSED identity/resources; no register access" if battery_preflight else b"laptop-probe: unsupported chipset") in contents
                            assert b"USB INPUT DIAGNOSTIC" in contents
                            assert b"xhci: vendor=" in contents
                            assert b"input-usb: dev slot=" in contents
                            assert b"Expected internal keyboard: 05ac:0291" not in contents
                        (logs/("laptop-capture-"+filename)).write_bytes(contents)
                    assert b"laptop-capture: diagnostics collected" in stored.read(folder+"/exit.log")
                    if wifi_capture:
                        exit_log=stored.read(folder+"/exit.log")
                        if wifi_5ghz_prereq:
                            assert b"wifi-5ghz-prereq-progress:" in exit_log
                            assert b"wifi-5ghz-prereq: status=" not in exit_log and b"deskd:" not in exit_log
                            assert (b"tail_limit=4194304" if manifest["config_version"].startswith(("ram-usb-wifi-fw-v138-","ram-usb-wifi-fw-v139-","ram-usb-wifi-fw-v140-","ram-usb-wifi-fw-v142-","ram-usb-wifi-fw-v143-","ram-usb-wifi-fw-v147-","ram-usb-wifi-fw-v148-","ram-usb-wifi-fw-v149-","ram-usb-wifi-fw-v150-","ram-usb-wifi-fw-v151-","ram-usb-wifi-fw-v152-","ram-usb-wifi-fw-v153-","ram-usb-wifi-fw-v154-","ram-usb-wifi-fw-v155-","ram-usb-wifi-fw-v144-","ram-usb-wifi-fw-v145-","ram-usb-wifi-fw-v146-")) else b"tail_limit=2097152" if manifest["config_version"].startswith(("ram-usb-wifi-fw-v116-","ram-usb-wifi-fw-v117-","ram-usb-wifi-fw-v118-","ram-usb-wifi-fw-v119-","ram-usb-wifi-fw-v120-","ram-usb-wifi-fw-v121-","ram-usb-wifi-fw-v122-","ram-usb-wifi-fw-v123-","ram-usb-wifi-fw-v124-","ram-usb-wifi-fw-v125-","ram-usb-wifi-fw-v126-","ram-usb-wifi-fw-v127-","ram-usb-wifi-fw-v128-","ram-usb-wifi-fw-v129-","ram-usb-wifi-fw-v130-","ram-usb-wifi-fw-v131-","ram-usb-wifi-fw-v132-","ram-usb-wifi-fw-v133-","ram-usb-wifi-fw-v134-","ram-usb-wifi-fw-v135-","ram-usb-wifi-fw-v136-","ram-usb-wifi-fw-v137-","ram-usb-wifi-fw-v138-")) else b"tail_limit=1048576") in exit_log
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
                        exit_log=stored.read(folder+"/exit.log").decode()
                        result=firmware_result(exit_log)
                        assert result and result['status']=='REFUSED' and result['source_status']==2
                        assert 'laptop-capture: completed=NO' in exit_log
                        if manifest['config_version'].startswith(HFW_PROFILES[1:]):
                            from hardware_haswell_cache import cache_result
                            if manifest['config_version'].startswith(HFW_PROFILES[3:]):
                                from hardware_haswell_alias import alias_preinit_result
                                assert alias_preinit_result(exit_log)['status']=='REFUSED'
                                if manifest['config_version'].startswith(('ram-usb-v9-hfw-', 'ram-usb-v10-hfw-')):
                                    assert 'init: started pid=' not in text
                                else:
                                    assert text.index('hsw-alias-progress: capturing before')<text.index('init: started pid=')<text.index('hsw-alias:')
                            if manifest['config_version'].startswith(HFW_PROFILES[4:]):
                                from hardware_haswell_ecam import ecam_result
                                ecam_log=stored.read(folder+'/ecam.log').decode()
                                result=ecam_result(ecam_log,exit_log,folder.split('/')[-1])
                                assert result and result['status']=='REFUSED' and not result['source_completed']
                                assert text.index('ecam-boot-progress:')<text.index('pci:')<text.index('hsw-alias-progress:')
                                (logs/'laptop-capture-ecam.log').write_text(ecam_log)
                                if manifest['config_version'].startswith(('ram-usb-v8-hfw-', 'ram-usb-v9-hfw-', 'ram-usb-v10-hfw-')):
                                    from hardware_air61_register_sample import sample_result
                                    read_log=stored.read(folder+'/window.log').decode()
                                    w=sample_result(read_log,ecam_log,exit_log,folder.split('/')[-1],
                                                    drain_state=manifest['config_version'].startswith('ram-usb-v10-hfw-'))
                                    assert w and w['status']=='REFUSED' and not w['source_completed'] and w['target_reads']==0
                                    if manifest['config_version'].startswith(('ram-usb-v9-hfw-', 'ram-usb-v10-hfw-')):
                                        from hardware_haswell_live_vtd import live_result
                                        live = live_result(read_log, ecam_log, exit_log, folder.split('/')[-1], release)
                                        assert live and live['status']=='REFUSED' and not live['requesters'] and not live['gt']
                                        assert 'hsw-candidate-progress:' not in text
                                    else:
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
                    if hsw_vblank:
                        from hardware_haswell_vblank import copy_result, present_result, vblank_result
                        exit_log = stored.read(folder+"/exit.log").decode()
                        assert "init: startup complete" in text and "init: startup failed" not in text
                        if hsw_present:
                            assert present_result(exit_log, attended=hsw_attended) == {"status": "REFUSED"}
                            assert "hsw-present-progress:" not in text and "hsw-present-kernel:" not in exit_log
                        elif hsw_copy:
                            assert copy_result(exit_log) == {"status": "REFUSED"}
                            version = next(i for i, prefix in enumerate(boot.HSW_VBLANK_COPY_PROFILES, 1)
                                           if manifest["config_version"].startswith(prefix))
                            assert f"hsw-copy: v={version} state=refused " in exit_log
                            assert "hsw-copy-overlap:" not in exit_log and "hsw-copy-limit:" not in exit_log
                            assert "hsw-copy-progress:" not in text and "hsw-copy-burst:" not in text
                        else:
                            assert vblank_result(exit_log) == {"status": "REFUSED"}
                            timing_version = 2 if manifest["config_version"].startswith(boot.HSW_VBLANK_PROFILE) else 1
                            assert f"hsw-vblank: v={timing_version} state=refused " in exit_log
                        assert "hsw-vblank-progress:" not in text and "deskd: display" not in text
                        assert "laptop-capture: completed=NO" in exit_log
                    if hsw_capture and not hsw_vblank:
                        exit_log=stored.read(folder+"/exit.log").decode()
                        from hardware_haswell_backing import backing_result
                        result=backing_result(exit_log)
                        assert result and result['status']=='REFUSED' and result['source_status']==2
                        if manifest['config_version'].startswith('ram-usb-v2-hsw-'):assert result['source_version']==2
                        if manifest['config_version'].startswith(('ram-usb-v3-hsw-', 'ram-usb-v4-hsw-', 'ram-usb-v5-hsw-', 'ram-usb-v6-hsw-', 'ram-usb-v7-hsw-', 'ram-usb-v8-hsw-', 'ram-usb-v9-hsw-', 'ram-usb-v10-hsw-', 'ram-usb-v11-hsw-', 'ram-usb-v12-hsw-', 'ram-usb-v13-hsw-', 'ram-usb-v14-hsw-', 'ram-usb-v15-hsw-', 'ram-usb-v16-hsw-', 'ram-usb-v17-hsw-', 'ram-usb-v18-hsw-', 'ram-usb-v19-hsw-', *boot.HSW_EFI_PROFILES)):
                            assert result['source_version']==3
                        if manifest['config_version'].startswith(('ram-usb-v4-hsw-', 'ram-usb-v5-hsw-', 'ram-usb-v6-hsw-')):
                            from hardware_haswell_candidate import candidate_result
                            candidate = candidate_result(exit_log, boot_slot=manifest['config_version'].startswith('ram-usb-v6-hsw-'))
                            assert candidate and candidate['status']=='REFUSED' and not candidate['mapped']
                            assert 'hsw-candidate-progress:' not in text and 'init: started' not in text
                        if manifest['config_version'].startswith('ram-usb-v5-hsw-'):
                            from hardware_haswell_access import access_result
                            access = access_result(exit_log)
                            assert access and access['status']=='REFUSED' and not access['fbc_maps']
                            assert 'hsw-firmware-progress:' not in text
                        if manifest['config_version'].startswith('ram-usb-v7-hsw-'):
                            from hardware_haswell_survey import survey_result
                            survey = survey_result(exit_log)
                            assert survey and survey['status']=='REFUSED'
                            assert all(not p['reads'] and not p['maps'] for p in survey['passes'])
                            assert 'hsw-survey-progress:' not in text and 'init: started' not in text
                        if manifest['config_version'].startswith('ram-usb-v8-hsw-'):
                            from hardware_haswell_sweep import sweep_result
                            survey = sweep_result(exit_log)
                            assert survey and survey['status']=='REFUSED' and not survey['batches']
                            assert 'hsw-sweep-progress:' not in text and 'init: started' not in text
                        if manifest['config_version'].startswith(('ram-usb-v9-hsw-', 'ram-usb-v15-hsw-')):
                            from hardware_haswell_ownership import ownership_result
                            ownership = ownership_result(exit_log)
                            assert ownership and ownership['status']=='UNAVAILABLE'
                            assert all(not p['reads'] and not p['maps'] for p in ownership['passes'])
                            assert 'hsw-ownership-progress:' not in text and 'init: started' not in text
                            if manifest['config_version'].startswith('ram-usb-v15-hsw-'):
                                hold = ownership['software_hold']
                                assert hold['state'] == 'unavailable' and not hold['refusals']
                                assert hold['firmware_handoff'] == 'unavailable' and not hold['protected_reads']
                        if manifest['config_version'].startswith('ram-usb-v10-hsw-'):
                            from hardware_haswell_engine_prereqs import engine_prereqs_result
                            prereqs = engine_prereqs_result(exit_log)
                            assert prereqs and prereqs['status']=='UNAVAILABLE'
                            assert not prereqs['rows'] and not prereqs['maps']
                            assert 'hsw-engine-prereqs-progress:' not in text and 'init: started' not in text
                        if manifest['config_version'].startswith(('ram-usb-v11-hsw-', 'ram-usb-v12-hsw-', 'ram-usb-v13-hsw-', 'ram-usb-v14-hsw-', 'ram-usb-v16-hsw-', 'ram-usb-v17-hsw-', 'ram-usb-v18-hsw-', 'ram-usb-v19-hsw-', *boot.HSW_EFI_PROFILES)):
                            from hardware_haswell_forcewake import forcewake_result
                            wake = forcewake_result(exit_log)
                            assert wake and wake['status'] == 'UNAVAILABLE'
                            assert not wake['maps'] and not wake['stores']
                            if manifest['config_version'].startswith(('ram-usb-v12-hsw-', 'ram-usb-v13-hsw-', 'ram-usb-v14-hsw-', 'ram-usb-v16-hsw-', 'ram-usb-v17-hsw-', 'ram-usb-v18-hsw-', 'ram-usb-v19-hsw-', *boot.HSW_EFI_PROFILES)):
                                drain = wake['engine_drain']
                                assert not drain['samples'] and not drain['maps'] and not drain['reads']
                                if 'timing' in drain:
                                    assert not drain['timing']['entered'] and drain['timing']['stop'] == 'none'
                            if manifest['config_version'].startswith(('ram-usb-v13-hsw-', 'ram-usb-v14-hsw-', 'ram-usb-v16-hsw-', 'ram-usb-v17-hsw-', 'ram-usb-v18-hsw-', 'ram-usb-v19-hsw-', *boot.HSW_EFI_PROFILES)):
                                assert 'timing' in drain
                                audit = wake['exclusion_audit']
                                assert not audit['samples'] and audit['pch_smi_route'] == 'unavailable'
                            if manifest['config_version'].startswith(('ram-usb-v14-hsw-', 'ram-usb-v16-hsw-', 'ram-usb-v17-hsw-', 'ram-usb-v18-hsw-', 'ram-usb-v19-hsw-', *boot.HSW_EFI_PROFILES)):
                                handoff = wake['handoff_audit']
                                assert not handoff['samples'] and handoff['firmware_handoff'] == 'unavailable'
                            if manifest['config_version'].startswith(('ram-usb-v16-hsw-', 'ram-usb-v17-hsw-', 'ram-usb-v18-hsw-', 'ram-usb-v19-hsw-', *boot.HSW_EFI_PROFILES)):
                                reset_free = wake['reset_free_audit']
                                assert not reset_free['samples'] and not reset_free['instpm_reads']
                                assert not reset_free['ring_stop_stores'] and not reset_free['flush_stores'] and not reset_free['reset_stores']
                            if manifest['config_version'].startswith(('ram-usb-v17-hsw-', 'ram-usb-v18-hsw-', 'ram-usb-v19-hsw-', *boot.HSW_EFI_PROFILES)):
                                hold = wake['engine_hold']
                                assert hold['state'] == 'unavailable' and hold['reason'] == 'baseline'
                                assert not hold['attempted'] and not hold['completion_us']
                            if manifest['config_version'].startswith(('ram-usb-v18-hsw-', 'ram-usb-v19-hsw-', *boot.HSW_EFI_PROFILES)):
                                provider = wake['blitter_provider']
                                assert not provider['samples'] and not provider['reads'] and not provider['mapped']
                            if manifest['config_version'].startswith(('ram-usb-v19-hsw-', *boot.HSW_EFI_PROFILES)):
                                page = wake['completion_page']
                                assert page['state'] == 'unavailable' and page['reason'] == 'baseline'
                                assert not page['zero_attempts'] and not page['pte_attempts'] and not page['pga_attempts']
                            assert 'hsw-forcewake-progress:' not in text and 'init: started' not in text
                        assert 'hsw-backing-progress: exact Air6,1' in exit_log
                        assert 'laptop-capture: completed=NO' in exit_log
                    if ap_capture:
                        from hardware_ap_owner import ap_owner_result
                        exit_log=stored.read(folder+"/exit.log").decode()
                        result=ap_owner_result(exit_log)
                        if args.ap_cpus in (1,6):
                            assert result is None and "ap-owner: v=1 admitted=0 reason=identity-topology" in exit_log
                        elif args.ap_inject:
                            assert result is None and "ap-owner: completed=NO" in exit_log
                            assert ("state=3 fault=1" if args.ap_inject=="fault" else "rounds=0") in exit_log
                        else: assert result and result['mode']=='vm' and result['cpus']==args.ap_cpus
                    if battery_preflight:
                        exit_log=stored.read(folder+"/exit.log").decode()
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
                        exit_log=stored.read(folder+"/exit.log").decode()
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
                    if audio_listen:
                        exit_log=stored.read(folder+"/exit.log").decode()
                        proof=re.search(r"audio-listen: result=PASS plays=5 seconds=30 volume=25 bytes=5760000 underruns=0 elapsed_us=(\d+) stopped=yes quiet=yes",exit_log)
                        assert proof and 30000000<=int(proof[1])<35000000
                        assert len(re.findall(r"playwav: complete bytes=1152000 underruns=0",text))==5
                        assert "laptop-capture: completed=yes" in exit_log
                        assert "srvros.battery=on" not in text and "srvros.aml=probe" not in text
                        (logs/'audio-listen-result.json').write_text(json.dumps(dict(status='PASS',elapsed_us=int(proof[1]),plays=5,volume=25,bytes=5760000,underruns=0,native_acceptance=False),indent=2)+'\n')
                    if posix_capture:
                        from posix_capture_result import capture_result
                        proof=capture_result(stored.read(folder+"/exit.log").decode())
                        assert proof is not None, 'Incomplete POSIX capture'
                        (logs/'posix-capture-result.json').write_text(json.dumps(proof,indent=2)+'\n')
                        assert 'srvros.aml' not in text and 'srvros.battery=on' not in text
                    if storage_only_capture:
                        from storage_only_result import capture_result,payload
                        comparison=capture_result(stored.read(folder+"/exit.log").decode())
                        assert comparison is not None, 'Incomplete storage-only comparison'
                        if manifest['config_version'].startswith(('ram-usb-v2-storage-only-','ram-usb-v3-storage-only-')):
                            assert comparison['version']==(3 if manifest['config_version'].startswith('ram-usb-v3-storage-only-') else 2) and comparison['roles'] and 'srvros.storage-roles=on' in text
                        assert stored.read(comparison['path'].removeprefix('/work/'))==payload(12)
                        assert 'srvros.battery=on' not in text and 'srvros.aml=probe' not in text
                        (logs/'storage-only-result.json').write_text(json.dumps(comparison,indent=2)+'\n')
                    if storage_wait_capture:
                        from storage_wait_result import capture_result,PAYLOAD
                        comparison=capture_result(stored.read(folder+"/exit.log").decode())
                        assert comparison is not None, 'Incomplete storage wait comparison'
                        assert stored.read(comparison['path'].removeprefix('/work/'))==PAYLOAD
                        (logs/'storage-wait-result.json').write_text(json.dumps(comparison,indent=2)+'\n')
                    if desktop_idle_capture or posix_capture:
                        exit_log=stored.read(folder+"/exit.log").decode()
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
                    if hsw_efi:
                        verify_efi_inventory(disk)
                    (logs/"hardware-grub-result.json").write_text(json.dumps({
                        "status":"PASS","release":release,"manifest_sha256":boot.digest(source/"manifest.json"),
                        "battery_home_work":battery_home_work,"battery_home_transitions":battery_home_transitions,"battery_home_desktop":battery_home_desktop,"battery_home_session":battery_home_session,"battery_home":battery_home,"battery_smbus_files":battery_smbus_files,"battery_smbus":battery_smbus,"battery_smbus_transitions":battery_smbus_transitions,"battery_query":battery_query,"battery_controls":battery_controls,"battery_app_files":battery_app_files,"battery_load":battery_load,"battery_text":battery_text,"battery_desktop":battery_desktop,"battery_capture":battery_capture,"battery_transitions":battery_transitions,"battery_service":battery_service,"battery_filesystem":battery_filesystem,"return_on_failure":auto_return,"battery_outcome":"expected platform refusal" if battery_capture else "not requested",
                        "haswell_firmware_capture":hfw_capture,"haswell_backing_capture":hsw_capture and not hsw_vblank,"haswell_vblank":hsw_vblank,"haswell_efi_inventory":hsw_efi,"haswell_efi_failure_fixture":efi_failure,"haswell_efi_dense_fixture":efi_dense,"ap_c3_sim":args.ap_c3_sim,"coord_capture":coord_capture,"ap_capture":ap_capture,"ap_cpus":args.ap_cpus if (hfw_capture or hsw_capture or ap_capture or coord_capture) else None,"ap_inject":args.ap_inject,"probe":True,"audio_listen":audio_listen,"posix_capture":posix_capture,"probe_network":args.probe_network,"storage_only_capture":storage_only_capture,"storage_wait_capture":storage_wait_capture,"wifi_capture":wifi_capture,"wifi_nop5":wifi_nop5,"wifi_stream5":wifi_stream5,"wifi_stream5_dhcp":wifi_stream5_dhcp,"wifi_http5":wifi_http5,"wifi_reconnect5":wifi_reconnect5,"wifi_early5":wifi_early5,"wifi_calibration":wifi_calibration,"wifi_firmware":wifi_firmware,"wifi_outcome":"expected absent radio" if wifi_capture else "not requested","battery_preflight":battery_preflight,"preflight_outcome":"expected identity refusal" if battery_preflight else "not requested","cpu_load_capture":cpu_load_capture,"load_result":"refused in VM" if cpu_load_capture else "not requested","power_telemetry":power_telemetry,"power_measurement":"unavailable in VM" if power_telemetry else "not requested","desktop_idle_capture":desktop_idle_capture,"idle_capture":idle_capture,"aml_capture":aml_capture,"saved":True,"unmounted":True,
                        "keyboard_capture":keyboard_capture,"keyboard_expected_failure":keyboard_negative,"workspace_table":args.workspace_table,"physical_acceptance":"pending"},indent=2)+"\n")
                    (logs/"laptop-capture.exfat").write_bytes(volume.read_bytes())
                    print(f"laptop-probe-smoke: PASS ({release}); diagnostics saved, offline file bytes verified, clean exFAT; " + (("native battery refused in VM and returned" if auto_return else "native battery refused in VM and halted") if battery_capture else "held Wi-Fi failure" if wifi_firmware and not auto_return else "automatic reset"))
                    return
                if args.desktop_check:
                    from desktop_foundation_smoke import QMP
                    guide = "deskhelp: page=retina-trial" if retina_desktop else "deskhelp: page=laptop-trial"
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
                                offset = 1912-(h-45-108)
                                x = {"scale": 208, "apply": 64, "keep": 64, "revert": 160}[name]
                                y = 72 if name == "scale" else 112
                                click(sx+1+x, 52+44+64+1610+y+16-offset)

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
                            wait_for(serial,lambda s:f"deskd: zoom pid={settings_pid} maximized=1" in s,process,20)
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
                        text = wait_for(serial,lambda s:"desktools: starting role=text" in s,process,30)
                        if args.retina_fractional:
                            opened_text = text.index("desktools: starting role=text")
                            wait_for(serial,lambda s:"deskd: commit pid=" in s[opened_text:],process,30)
                        payload = "Retina fractional Aa09" if args.retina_fractional else "Retina 2x Aa09" if retina_desktop else "Pro scaled desktop USB test."
                        filename = "retina-fractional-proof.txt" if args.retina_fractional else "retina-scaling-proof.txt" if retina_desktop else "Untitled.txt"
                        time.sleep(1);type_text(payload)
                        if retina_desktop:
                            shortcut("ctrl-l");type_text("/work/srvros-work/" + filename)
                        shortcut("ctrl-s")
                        wait_for(serial,lambda s:"picker ready mode=2" in s,process,30);ui.key("ret")
                        wait_for(serial,lambda s:"file-result role=text op=2 status=0" in s,process,60)
                        if retina_desktop:
                            shortcut("ctrl-o")
                            wait_for(serial,lambda s:"picker ready mode=1" in s,process,30)
                            shortcut("tab");type_text(filename);ui.key("ret")
                            wait_for(serial,lambda s:"file-result role=text op=1 status=0" in s,process,30)
                        shortcut("meta_l-shift-3")
                        text=wait_for(serial,lambda s:"deskd: screenshot saved status=0 path=/work/" in s,process,60)
                        shot=re.search(r"deskd: screenshot saved status=0 path=(/work/[^\s]+)",text)[1]
                        if args.retina_fractional:
                            offset = len(text)
                            shortcut("ctrl-w")
                            wait_for(serial,lambda s:"exited role=text failure=0" in s[offset:],process,30)
                            wait_for(serial,lambda s:f"deskd: focused pid={settings_pid} " in s[offset:],process,20)
                            try:
                                select_scale(175,2,"keep")
                            except RuntimeError:
                                ui.call("screendump", {"filename": str(logs/"retina-restore-failure.ppm")})
                                raise
                        for keys in ("f10","end","ret"): shortcut(keys)
                        if retina_desktop:
                            marker = "retina-trial: saved=1 USB unmounted=yes; returning to Ubuntu"
                            text = wait_for(serial, lambda s: marker in s, process, 60)
                            assert process.wait(timeout=30) == 0
                        else:
                            text=wait_for(serial,lambda s:"desktop-trial: desktop returned=yes USB unmounted=yes" in s and s.endswith("srv> "),process,60)
                        with stick.open("rb") as stream:
                            stream.seek(2048*512);volume.write_bytes(stream.read(128*1024*1024))
                        check_clean_image(volume);stored=ExfatFixture(volume.read_bytes())
                        assert stored.read("srvros-work/" + filename)==payload.encode()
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
                        if args.audio_check:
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
                            "retina_fractional":args.retina_fractional,
                            "automatic_return":retina_desktop,"physical_acceptance":"pending"},indent=2)+"\n")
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
