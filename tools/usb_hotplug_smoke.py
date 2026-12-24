#!/usr/bin/env python3
"""Insert and replace HID and disposable exFAT disks on a running xHCI bus."""
import argparse
from pathlib import Path
import os
import re
import shutil
import socket
import struct
import subprocess
import tempfile
import time

from desktop_foundation_smoke import QMP
from exfat_test_image import check_clean_image
from sysabi_smoke import connect_serial, has_fatal_exception
from usb_storage_smoke import make_iso


def release_disk(qmp, drive, timeout=5):
    # The guest can observe removal before QEMU drops the USB backend's
    # reference. Require deletion before reopening the file on the next cycle.
    deadline = time.monotonic() + timeout
    busy = {"class": "GenericError", "desc": f"Node {drive} is in use"}
    while True:
        try:
            qmp.call("blockdev-del", {"node-name": drive})
            return
        except RuntimeError as error:
            if error.args != (busy,) or time.monotonic() >= deadline:
                raise
            time.sleep(.05)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--cycles", type=int, default=3)
    parser.add_argument("--hub", action="store_true")
    parser.add_argument("--surprise", action="store_true")
    parser.add_argument("--desktop", action="store_true")
    parser.add_argument("--qemu", default="qemu-system-x86_64")
    args = parser.parse_args()
    if args.cycles < (3 if args.surprise else 2) or (args.desktop and (args.hub or args.surprise)):
        parser.error("use at least two cycles, three with --surprise, or run --desktop alone")
    root = Path(__file__).resolve().parents[1]
    logs = root/"build/review/usb-hotplug"
    logs.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(prefix="usb-hotplug-") as tmp:
        folder = Path(tmp)
        if args.desktop:
            from displayd_resolution_smoke import build_iso
            image = build_iso(str(root),str(folder),1280,800,os.environ.copy())
        else:
            image = make_iso(root, folder, False)
        volume = folder/"test.exfat"
        with volume.open("wb") as f:
            f.truncate(32*1024*1024)
        subprocess.run(["mkfs.exfat", "-L", "TEST", str(volume)], check=True, stdout=subprocess.DEVNULL)
        disk = folder/"usb.img"
        mbr = bytearray(512)
        mbr[450] = 7
        struct.pack_into("<II", mbr, 454, 2048, volume.stat().st_size//512)
        mbr[510:] = b"\x55\xaa"
        with disk.open("wb") as f:
            f.write(mbr)
            f.seek(2048*512)
            f.write(volume.read_bytes())
        with socket.socket() as reserve:
            reserve.bind(("127.0.0.1", 0))
            port = reserve.getsockname()[1]
        cmd = [args.qemu, "-M", "q35", "-m", "768M", "-cdrom", str(image), "-boot", "d",
               "-serial", f"tcp:127.0.0.1:{port},server=on,wait=off",
               "-qmp", f"unix:{folder}/qmp,server=on,wait=off",
               "-device", "qemu-xhci,id=usb", "-display", "none", "-monitor", "none", "-no-reboot"]
        if os.access("/dev/kvm", os.R_OK | os.W_OK):
            cmd.extend(["-accel","kvm","-cpu","host"])
        if args.hub:
            cmd.extend(["-device","usb-hub,id=hub,bus=usb.0,port=1"])
        name = "hub" if args.hub else "root"
        if args.desktop:
            name = "desktop"
            shutil.copyfile(root/"build/srvros.exfat",folder/"system.img")
            cmd.extend(["-drive",f"if=none,id=disk,file={folder/'system.img'},format=raw",
                        "-device","ich9-ahci,id=ahci","-device","ide-hd,drive=disk,bus=ahci.0",
                        "-device","usb-kbd,id=keyboard,bus=usb.0,port=1"])
        with (logs/(name+".log")).open("wb") as log, (logs/(name+"-qemu.log")).open("wb") as errors:
            proc = subprocess.Popen(cmd, stdout=errors, stderr=errors)
            qmp = serial = None
            try:
                serial = connect_serial(port, 15)
                serial.settimeout(.1)
                qmp = QMP(folder/"qmp")

                def wait(marker, timeout=15, after=""):
                    result = ""
                    until = time.monotonic()+timeout
                    while time.monotonic()<until:
                        try:
                            data = serial.recv(65536)
                        except socket.timeout:
                            continue
                        if not data:
                            break
                        log.write(data)
                        log.flush()
                        result += data.decode(errors="replace").replace("\r","")
                        if has_fatal_exception(result):
                            break
                        if after in result and marker in result[result.index(after)+len(after):]:
                            return result
                    raise AssertionError((marker,result[-900:]))

                def command(line,prompt="srv> "):
                    serial.sendall((line+"\n").encode())
                    return wait(prompt,after=line+"\n")

                def add(driver, ident, n, **opts):
                    qmp.call("device_add",dict(driver=driver,id=ident,bus="usb.0",
                                               port=("1." if args.hub else "")+str(n),**opts))

                def remove(ident,marker="usb-hotplug: removed"):
                    qmp.call("device_del",{"id":ident})
                    wait(marker)

                def wheel(direction):
                    for down in (True,False):
                        qmp.call("input-send-event",{"events":[{"type":"btn","data":{
                            "button":"wheel-"+direction,"down":down}}]})
                        time.sleep(.1)

                def interrupt_transfer(drive,line,counter):
                    def progress():
                        nodes=qmp.call("query-blockstats")
                        return next(n["stats"][counter] for n in nodes
                                    if n.get("node-name")==drive or "stick" in n.get("qdev",""))
                    before=progress()
                    serial.sendall((line+"\n").encode())
                    deadline=time.monotonic()+15
                    while (amount:=progress()-before)<65536:
                        if time.monotonic()>deadline:
                            raise AssertionError((amount,wait(" $ ",1)[-300:]))
                    qmp.call("device_del",{"id":"stick"})
                    assert amount<1048576,amount
                    reply=wait(" $ ",40)
                    assert "status 1" in reply,reply[-400:]
                    if "usb-hotplug: removed" not in reply:
                        wait("usb-hotplug: removed")
                    print(f"PASS surprise unplug during {counter} after {amount} bytes",flush=True)

                assert "usb-hotplug: enabled=1" in wait("srv> ",120)
                if args.desktop:
                    pointer=[24,56]
                    def click(x,y):
                        qmp.mouse(x-pointer[0],y-pointer[1])
                        pointer[:]=[x,y]
                        qmp.mouse(0,0,1)
                        qmp.mouse(0,0,0)

                    def shot(stage):
                        time.sleep(.45)
                        qmp.call("screendump",{"filename":str(logs/f"{stage}.png"),"format":"png"})

                    serial.sendall(b"run /fat/bin/deskd --apps-trace\n")
                    wait("desktools: starting role=text",45)
                    time.sleep(1)
                    click(390,750)
                    wait("desktools: starting role=files",25)
                    time.sleep(2)
                    shot("before")
                    qmp.call("blockdev-add",{"driver":"raw","node-name":"media",
                        "file":{"driver":"file","filename":str(disk)}})
                    add("usb-storage","stick",3,drive="media")
                    wait("desktools: usb slot=0 generation=1 state=1",30)
                    shot("inserted")
                    click(308,235)
                    wait("files-location path=/usb1 ")
                    shot("opened")
                    click(700,553)
                    wait("file-result role=files op=4 status=0")
                    shot("created")
                    click(477,235)
                    wait("desktools: usb slot=0 generation=1 state=5")
                    shot("ejected")
                    remove("stick","desktools: usb slot=0 generation=0 state=0")
                    shot("removed")
                    add("usb-storage","stick",3,drive="media")
                    wait("desktools: usb slot=0 generation=2 state=1",30)
                    click(308,245)
                    assert "op=3 status=0 bytes=128" in wait("files-location path=/usb2 ")
                    shot("reopened")
                    qmp.call("device_del",{"id":"stick"})
                    wait("files-location path=/fat/home ",after="desktools: usb slot=0 generation=0 state=0")
                    shot("unplugged")
                    print("PASS Files insertion, mkdir, eject, reinsert and fallback after unplug",flush=True)

                    # Exercise the complete USB -> desktop -> application path.
                    def shortcut(key):
                        qmp.call("human-monitor-command",{"command-line":"sendkey "+key})
                        time.sleep(.3)

                    shortcut("f1")
                    # The app's initial page log can interleave with the window
                    # manager's geometry dump. Wait for the first presentation.
                    wait("size=760x540",after="desktop-bundle: launched id=srvros.help")
                    shortcut("ctrl-l")
                    wait("deskhelp: topics opened")
                    for key in "keyboard":
                        qmp.key(key)
                    qmp.key("ret")
                    wait("deskhelp: page=keyboard")
                    qmp.mouse(400-pointer[0],330-pointer[1])
                    shot("wheel-before")
                    for cycle in (1,2):
                        add("usb-mouse","mouse",2)
                        wait("attached=1")
                        time.sleep(.3)
                        for direction,offset in (("down",48),("down",96),("up",48),("up",0)):
                            wheel(direction)
                            wait(f"deskhelp: scroll={offset}\n")
                            if offset==96:
                                shot(f"wheel-down-{cycle}")
                        shot(f"wheel-return-{cycle}")
                        remove("mouse")
                        print(f"PASS USB wheel {cycle} Help scrolled 0 -> 48 -> 96 -> 48 -> 0",flush=True)
                cycles=0 if args.desktop else args.cycles
                for cycle in range(1,cycles+1):
                    add("usb-kbd","keyboard",1)
                    wait("attached=1")
                    add("usb-mouse","mouse",2)
                    wait("attached=1")
                    qmp.key("x")
                    qmp.key("ret")
                    assert "unknown command: x" in wait("\nsrv> ")
                    for axis, delta in (("x",32), ("y",-32), ("x",-32), ("y",32)):
                        qmp.call("input-send-event",{"events":[{"type":"rel","data":{"axis":axis,"value":delta}}]})
                        time.sleep(.1)
                    wheel("down")
                    wheel("up")
                    wait("width=8 up=1 down=1")
                    status=command("xhci")
                    assert re.search(r"keyboard=1 .*reports=[1-9]",status),status[-550:]
                    assert re.search(r"mouse=1 .*mouse_reports=[1-9]",status),status[-550:]
                    drive=f"media{cycle}"
                    qmp.call("blockdev-add",{"driver":"raw","node-name":drive,
                        "file":{"driver":"file","filename":str(disk)}})
                    add("usb-storage","stick",3,drive=drive)
                    path=f"/usb{cycle}"
                    wait(f"path={path} state=1",60)
                    command("run /fat/bin/sh"," $ ")
                    if args.surprise and cycle==1:
                        command(f"dd if=/dev/zero of={path}/large.bin bs=4096 count=256"," $ ")
                        assert "1048576 bytes" in command(f"stat {path}/large.bin"," $ ")
                    if cycle==1:
                        command(f"echo srvr-write-ok > {path}/proof.txt"," $ ")
                    assert "\nsrvr-write-ok\n" in command(f"cat {path}/proof.txt"," $ ")
                    if args.surprise and cycle==2:
                        interrupt_transfer(drive,f"wc -c {path}/large.bin","rd_bytes")
                        command("exit")
                    else:
                        command("exit")
                        if cycle%2:
                            serial.sendall(f"eject {path}\n".encode())
                            wait(f"eject {path} state=5")
                        remove("stick")
                    release_disk(qmp, drive)
                    remove("mouse","width=8 directions=15")
                    remove("keyboard",f"keyboards={cycle} mice_xy={cycle}")
                    status=command("xhci")
                    assert "hid_keyboards=0 hid_mice=0" in status and "mismatches=0" in status
                    assert "usb-media:" not in command("usbmedia")
                    print(f"PASS {name} cycle {cycle} keyboard, mouse, storage and retirement",flush=True)
                if args.surprise:
                    # Isolate the interrupted write from the clean persistence proof.
                    cut=folder/"interrupted.img"
                    shutil.copyfile(disk,cut)
                    qmp.call("blockdev-add",{"driver":"raw","node-name":"cut",
                        "file":{"driver":"file","filename":str(cut)}})
                    add("usb-storage","stick",3,drive="cut")
                    path=f"/usb{args.cycles+1}"
                    wait(f"path={path} state=1",60)
                    command("run /fat/bin/sh"," $ ")
                    interrupt_transfer("cut",f"dd if=/dev/zero of={path}/cut.bin bs=4096 count=256","wr_bytes")
                    command("exit")
                    add("usb-storage","stick",3,drive="cut")
                    path=f"/usb{args.cycles+2}"
                    wait(f"path={path} state=2",60)
                    serial.sendall(f"eject {path}\n".encode())
                    wait(f"eject {path} state=5")
                    remove("stick")
                    print("PASS dirty volume held read-only and ejected")

                    # The Air has one free port. Reuse it across device classes.
                    blank=folder/"unformatted.img"
                    with blank.open("wb") as stream:
                        stream.truncate(1024*1024)
                    qmp.call("blockdev-add",{"driver":"raw","node-name":"blank",
                        "file":{"driver":"file","filename":str(blank)}})
                    add("usb-storage","stick",1,drive="blank")
                    wait(f"path=/usb{args.cycles+3} state=7")
                    remove("stick")
                    assert not any(blank.read_bytes())
                    add("usb-kbd","keys",1)
                    wait("attached=1")
                    qmp.key("x")
                    qmp.key("ret")
                    wait("unknown command: x")
                    remove("keys")
                    add("usb-mouse","pointer",1)
                    wait("attached=1")
                    time.sleep(.3)
                    qmp.call("input-send-event",{"events":[{"type":"rel","data":{"axis":"x","value":32}}]})
                    time.sleep(.2)
                    assert re.search(r"mouse=1 .*mouse_reports=[1-9]",command("xhci"))
                    remove("pointer")
                    print("PASS unformatted disk unchanged and same-port keyboard/mouse swap")
            finally:
                proc.terminate()
                try:
                    proc.wait(timeout=5)
                except subprocess.TimeoutExpired:
                    proc.kill()
                    proc.wait()
                if serial:
                    serial.close()
                if qmp:
                    qmp.stream.close()
                    qmp.sock.close()
        with disk.open("rb") as f:
            f.seek(2048*512)
            volume.write_bytes(f.read())
        print(check_clean_image(volume),end="")


if __name__=="__main__":
    main()
