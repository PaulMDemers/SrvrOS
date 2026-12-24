#!/usr/bin/env python3
"""Exercise boot and replacement of HID, hubs and disposable FAT, exFAT and ext disks on xHCI."""
import argparse
import hashlib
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
from exfat_test_image import ExfatFixture, check_clean_image
from sysabi_smoke import connect_serial, has_fatal_exception
from usb_storage_smoke import make_iso


def partition(volume, disk, kind):
    mbr = bytearray(512)
    mbr[450] = kind
    struct.pack_into("<II", mbr, 454, 2048, volume.stat().st_size//512)
    mbr[510:] = b"\x55\xaa"
    with disk.open("wb") as target, volume.open("rb") as source:
        target.write(mbr)
        target.seek(2048*512)
        shutil.copyfileobj(source, target)


def digest(path):
    result = hashlib.sha256()
    with path.open("rb") as source:
        for chunk in iter(lambda: source.read(1024*1024), b""):
            result.update(chunk)
    return result.digest()


def expand_fat12(fat12):
    # The small stick exposes more sectors than its FAT12 BPB describes.
    with fat12.open("r+b") as stream:
        stream.seek(32)
        stream.write(struct.pack("<I", 2880))
        stream.truncate(480*1024*1024)


def tree_workspace(folder):
    work = folder/"workspace.img"
    with work.open("wb") as stream:
        stream.truncate(32*1024*1024)
    subprocess.run(["mkfs.exfat", "-L", "WORK", str(work)], check=True, stdout=subprocess.DEVNULL)
    workspace = ExfatFixture(work.read_bytes())
    uuid = f"{workspace.u32(100):08x}"
    workspace.add_directory_file("srvros-work", ".workspace", f"SRVROS-WORKSPACE-V1 {uuid}\n".encode())
    work.write_bytes(workspace.data)
    partition(work, folder/"work.img", 7)
    work = folder/"work.img"
    return uuid, work


def hub_options(devices):
    options = ["-device", "usb-hub,id=outer,bus=usb.0,port=1",
               "-device", "usb-hub,id=inner,bus=usb.0,port=1.4"]
    for name, path, port in devices:
        options.extend(["-blockdev", f"driver=file,node-name={name},filename={path}",
                        "-device", f"usb-storage,id={name}stick,bus=usb.0,port={port},drive={name}"])
    return options


def tree_devices(folder, disk, large_port):
    from test_fat import create
    fat12, fat32 = folder/"fat12.img", folder/"fat32.img"
    create(fat12, 12)
    expand_fat12(fat12)
    create(fat32, 32)
    partition(fat32, folder/"card.img", 0x0c)
    uuid, work = tree_workspace(folder)
    # QEMU models full-speed hubs. The late insertion case uses a
    # second nested port for exFAT at boot and on its return.
    devices = [("small", fat12, "1.4.2"), ("work", work, "1.3"),
               ("large", disk, large_port), ("card", folder/"card.img", "3")]
    return uuid, hub_options(devices), {path: digest(path) for _, path, _ in devices}


# Include both whole disks and partition views, with the workspace still
# active and all four removable slots occupied.
FAT16_EXT_PORTS = {"fat16": "1.4.2", "ext2": "2", "ext3": "1.4.3", "ext4": "3"}


def format_fat16_ext(image, kind):
    if kind=="fat16":
        subprocess.run(["mkfs.fat", "-C", "-F", "16", "-s", "2", image, "16384"], check=True)
    else:
        subprocess.run(["mke2fs", "-q", "-F", "-t", kind, "-b", "4096", image, "32M"], check=True)


def fat16_ext_devices(folder):
    uuid, work = tree_workspace(folder)
    devices = [("work", work, "1.3")]
    for kind, port in FAT16_EXT_PORTS.items():
        image = folder/(kind+".img")
        format_fat16_ext(image, kind)
        if kind in ("fat16", "ext4"):
            disk = folder/(kind+".disk")
            partition(image, disk, 6 if kind=="fat16" else 0x83)
            image = disk
        devices.append((kind, image, port))
    # A valid read-only layout on a write-capable USB transport.
    plain = folder/"no-journal.img"
    subprocess.run(["mke2fs", "-q", "-F", "-t", "ext4", "-O", "^has_journal",
                    "-b", "4096", plain, "32M"], check=True)
    options = hub_options(devices)
    options.extend(["-blockdev", f"driver=file,node-name=plain,filename={plain}"])
    return uuid, options, {work: digest(work), plain: digest(plain)}


def write_fat16_ext(command, wait, remove, add, boot):
    assert "workspace: ready at /work/srvros-work" in boot
    if "path=/usb4 state=" not in boot:
        wait("path=/usb4 state=", 60)
    rows = command("usbmedia")
    found = {}
    for path in re.findall(r"path=(/usb[0-9]+) state=1\b", rows):
        info = command("df "+path)
        assert "mode=rw" in info, info
        found[re.search(r"type=(\w+)", info)[1]] = path
    assert found.keys()==FAT16_EXT_PORTS.keys(), (found, rows)
    command("run /fat/bin/sh", " $ ")
    for kind, path in found.items():
        command(f"mkdir {path}/trial", " $ ")
        command(f"echo first > {path}/trial/temp.txt", " $ ")
        assert "\nfirst\n" in command(f"cat {path}/trial/temp.txt", " $ ")
        command(f"echo proof-{kind} > {path}/trial/temp.txt", " $ ")
        command(f"mv {path}/trial/temp.txt {path}/trial/proof.txt", " $ ")
    command("exit")
    for number, (kind, port) in enumerate(FAT16_EXT_PORTS.items(), 5):
        eject(command, found[kind])
        remove(kind+"stick")
        add("usb-storage", "new"+kind, port, drive=kind)
        path = f"/usb{number}"
        wait(f"path={path} state=1", 60)
        info = command("df "+path)
        assert "type="+kind+" " in info and "mode=rw" in info, info
        command("run /fat/bin/sh", " $ ")
        assert f"\nproof-{kind}\n" in command(f"cat {path}/trial/proof.txt", " $ ")
        command(f"echo reinserted > {path}/again.txt", " $ ")
        command("exit")
        eject(command, path)
        print(f"PASS {kind} automatic writes, rename, eject, reinsert and readback", flush=True)
    remove("newext4")
    add("usb-storage", "plainstick", FAT16_EXT_PORTS["ext4"], drive="plain")
    wait("path=/usb9 state=2", 60)
    info = command("df /usb9")
    assert "type=ext4 " in info and "mode=ro" in info, info
    assert "write: failed" in command("write /usb9/refused no")
    eject(command, "/usb9")
    print("PASS journal-free ext4 fallback and write refusal")
    assert "state=ready" in command("workspace status")
    assert "unmounted" in command("workspace unmount")


def verify_fat16_ext(folder, originals):
    for path, original in originals.items():
        assert digest(path)==original, path
    for kind in FAT16_EXT_PORTS:
        image = folder/(kind+".img")
        disk = folder/(kind+".disk")
        if disk.exists():
            with disk.open("rb") as source, image.open("wb") as target:
                source.seek(2048*512)
                shutil.copyfileobj(source, target)
        fat = kind=="fat16"
        subprocess.run(["fsck.fat" if fat else "e2fsck", "-n" if fat else "-fn", image], check=True)
        for path, expected in (("/trial/proof.txt", f"proof-{kind}"), ("/again.txt", "reinserted")):
            read = ["mtype", "-i", image, "::"+path] if fat else ["debugfs", "-R", "cat "+path, image]
            assert subprocess.check_output(read)==(expected+"\n").encode(), (kind, path)
    print("PASS four clean filesystems, persisted contents, unchanged workspace and journal-free disk")


def partition_devices(folder, exfat):
    """Four clean MBR volumes and a GPT with a hole and a read-only sibling."""
    import binascii
    from uuid import uuid4
    from mk_usb_image import BASIC_DATA_TYPE, gpt_entry, gpt_header
    from test_fat import create
    from usb_four_trial import prepare, PREFIX
    uuid, work = tree_workspace(folder)
    proof = prepare(folder, PREFIX//512)
    card, plain = folder/"card.img", folder/"plain.img"
    create(card, 32)
    subprocess.run(["mke2fs", "-q", "-F", "-t", "ext4", "-O", "^has_journal",
                    "-b", "4096", plain, "32M"], check=True)
    disk = folder/"gpt.img"
    entries = bytearray(128*128)
    first = 2048
    regions = []
    with disk.open("wb") as out:
        for i, image in enumerate((card, None, plain, exfat)):
            length = image.stat().st_size//512 if image else 2048
            entries[128*i:128*(i+1)] = gpt_entry(BASIC_DATA_TYPE, uuid4(), first,
                                                  first+length-1, "Test"+str(i))
            if image:
                out.seek(first*512)
                with image.open("rb") as src:
                    shutil.copyfileobj(src, out)
            regions.append((first*512, length*512))
            first += length
        last = first+32
        mbr = bytearray(512)
        mbr[450] = 0xee
        struct.pack_into("<II", mbr, 454, 1, last)
        mbr[510:] = b"\x55\xaa"
        out.seek(0)
        out.write(mbr)
        params = (128, binascii.crc32(entries), uuid4())
        out.write(gpt_header(1, last, 34, last-33, 2, *params))
        out.write(entries)
        out.seek(first*512)
        out.write(entries)
        out.write(gpt_header(last, 1, 34, last-33, first, *params))
    options = hub_options([("work", work, "1.3"), ("four", folder/"four.img", "1.4.2"),
                           ("mixed", disk, "2")])
    return uuid, options, (proof, regions, digest(work))


def check_partitions(command, wait, remove, add, boot, proof):
    def paths():
        rows = command("usbmedia")
        return dict(re.findall(r"path=(/usb[0-9]+) state=([0-9]+)", rows))

    def mounts():
        result = {}
        for path, state in paths().items():
            assert state in ("1", "2"), (path, state)
            info = command("df "+path)
            kind = re.search(r"type=(\w+)", info)[1]
            if state=="2":
                assert kind=="ext4" and "mode=ro" in info, info
                kind = "plain"
            else:
                assert "mode=rw" in info, info
            assert kind not in result, info
            result[kind] = path
        assert result.keys()==set(FAT16_EXT_PORTS)|{"plain","exfat","fat32"}, result
        return result

    assert "workspace: ready" in boot and "usb-trial:" not in boot
    if "path=/usb7 state=" not in boot:
        wait("path=/usb7 state=", 60)
    found = mounts()
    assert "mount snapshot entries=14 legacy=overflow" in command("run /sysabi --mounts")
    assert "write: failed" in command("write "+found["plain"]+"/refused no")
    name = proof[:12].decode()
    command("run /fat/bin/sh", " $ ")
    for kind, path in found.items():
        if kind!="plain":
            command(f"echo SrvrOS USB write check {kind} {name} > {path}/{name}", " $ ")
    command("exit")
    eject(command, found["ext3"])
    states = paths()
    for kind, path in found.items():
        assert states[path]==("5" if kind in FAT16_EXT_PORTS else "2" if kind=="plain" else "1"), states
    for kind in ("fat32","exfat"):
        assert f"check {kind} {name}" in command(f"cat {found[kind]}/{name}")
    remove("fourstick")
    add("usb-storage", "again", "1.4.2", drive="four")
    wait("path=/usb11 state=1", 60)
    second = mounts()
    for kind in FAT16_EXT_PORTS:
        assert second[kind]!=found[kind]
        assert "unknown USB volume" in command("eject "+found[kind])
        assert f"check {kind} {name}" in command(f"cat {second[kind]}/{name}")
    remove("again")
    assert set(paths())=={found[k] for k in ("exfat","fat32","plain")}
    eject(command, found["plain"])
    assert list(paths().values())==["5"]*3
    assert "state=ready" in command("workspace status")
    assert "unmounted" in command("workspace unmount")
    print("PASS seven simultaneous partitions, group eject, reinsertion, stale paths and surprise removal")


def verify_partitions(folder, proof, regions, workspace_hash):
    from usb_four_trial import verify
    assert digest(folder/"work.img")==workspace_hash
    verify(folder/"four.img", proof, written=True)
    name = proof[:12].decode()
    with (folder/"gpt.img").open("rb") as src:
        for kind, (offset, size) in zip(("fat32","unused","plain","exfat"), regions):
            src.seek(offset)
            image = folder/(kind+"-after.img")
            image.write_bytes(src.read(size))
            if kind=="unused":
                assert not any(image.read_bytes())
            elif kind=="plain":
                assert digest(image)==digest(folder/"plain.img")
            elif kind=="fat32":
                subprocess.run(["fsck.fat","-n",image], check=True)
                assert subprocess.check_output(["mtype","-i",image,"::"+name])==f"SrvrOS USB write check fat32 {name}\n".encode()
            else:
                print(check_clean_image(image), end="")
                assert ExfatFixture(image.read_bytes()).read(name)==f"SrvrOS USB write check exfat {name}\n".encode()
    print("PASS GPT proof files, unchanged unsupported and read-only partitions and workspace")


def eject(command, path):
    # The worker can finish just after the prompt, even in the same
    # serial packet. Match the complete response in a single receive loop.
    command("eject "+path, f"eject {path} state=5")


def check_monitor_tree(boot, command, wait):
    assert "workspace: ready" not in boot and "usb-media: inserted" not in boot
    assert "mount snapshot entries=6 legacy=ok" in command("run /sysabi --mounts")
    initial = command("usbmedia")
    if "path=/usb4 state=" not in initial:
        wait("path=/usb4 state=", 60, prefix=initial)
    rows = command("usbmedia")
    paths = re.findall(r"path=(/usb[0-9]+) state=([12])", rows)
    assert sorted(state for _, state in paths)==["1"]*4, rows
    for path, _ in paths:
        eject(command, path)
    print("PASS bare monitor discovery on demand and four ejections")


def write_tree(found, command, wait, remove, add, large_port, late):
    command("run /fat/bin/sh"," $ ")
    for kind, path in found.items():
        command(f"echo initial-content > {path}/proof.txt"," $ ")
        assert "\ninitial-content\n" in command(f"cat {path}/proof.txt"," $ ")
        command(f"echo proof-{kind} > {path}/proof.txt"," $ ")
        assert f"\nproof-{kind}\n" in command(f"cat {path}/proof.txt"," $ ")
    # Touch more sectors than the former one-file diagnostic could track.
    path = found["fat12"]
    command(f"mkdir {path}/more"," $ ")
    for i in range(5):
        command(f"cp {path}/DATA.BIN {path}/more/file{i}.bin"," $ ")
    command(f"mv {path}/more/file0.bin {path}/more/moved.bin"," $ ")
    command(f"rm {path}/more/file1.bin"," $ ")
    command("exit")
    devices = [("fat12","small","1.4.2"), ("fat32","card","3"), ("exfat","large",large_port)]
    if late:
        for kind, name, _ in devices:
            eject(command, found[kind])
            remove(name+"stick")
    for number, (kind, name, port) in enumerate(devices, 4):
        if not late:
            eject(command, found[kind])
            remove(name+"stick")
        elif kind=="exfat":
            # Operator delay before insertion, independent of the harness
            # deadline for the subsequent mount.
            time.sleep(45)
            assert "state=ready" in command("workspace status")
        add("usb-storage","new"+name,port,drive=name)
        path = f"/usb{number}"
        wait(f"path={path} state=1",60)
        assert "type="+kind+" " in command("df "+path)
        assert f"\nproof-{kind}\n" in command("cat "+path+"/proof.txt")
        command("run /fat/bin/sh"," $ ")
        command(f"echo reinserted > {path}/again.txt"," $ ")
        assert "\nreinserted\n" in command(f"cat {path}/again.txt"," $ ")
        command("exit")
        eject(command, path)
    assert "state=ready" in command("workspace status")
    assert "unmounted" in command("workspace unmount")
    print("PASS three writable spares, persistence across eject and reinsertion")


def trial_request(folder, disk, mode):
    from hardware_boot import usb_write_request
    targets = []
    for image, start, offset in ((folder/"fat12.img",0,39), (folder/"card.img",2048,67), (disk,2048,100)):
        sectors = image.stat().st_size//512
        with image.open("rb") as stream:
            stream.seek(start*512+offset)
            serial, = struct.unpack("<I",stream.read(4))
        targets.append((serial,sectors,sectors-start))
    if mode=="trial-mismatch":
        serial, size, view = targets[-1]
        targets[-1] = (serial ^ 1, size, view)
    return usb_write_request(b"SR123456.TXT",targets)


def check_trial(boot, command, wait, mode):
    success = mode in ("trial","trial-checked")
    expected = "usb-write: verified all three" if success else "usb-write: refused before mutation"
    log = boot if expected in boot else wait(expected,60,prefix=boot)
    step = {"trial":"complete", "trial-checked":"complete", "trial-mismatch":"identity", "trial-existing":"existing"}[mode]
    summary = command("usbmedia")
    assert f"usb-trial: step={step} " in summary and f"verified={3 if success else 0} inserted=3" in summary, summary
    if success:
        if mode=="trial-checked":
            assert "usb-storage: fixture barrier=unavailable" in log
            assert "usb-checked: FAT12 sector readback only, no hardware flush" in log
            assert "usb-checked: mounted " in log
        else:
            assert "usb-checked:" not in log
        for kind in ("fat12","fat32","exfat"):
            flush = int(mode!="trial-checked" or kind!="fat12")
            match = re.search(rf"usb-write: verified {kind} (/usb[0-9]+/SR123456.TXT) bytes=42 flush={flush} remount=1",log)
            assert match, log[-800:]
            assert f"SrvrOS USB write check {kind} SR123456.TXT" in command("cat "+match[1])
    else:
        assert "usb-write: start" not in log
    for path in ("/usb1","/usb2","/usb3"):
        eject(command,path)
    assert "unmounted" in command("workspace unmount")
    print("PASS", mode, expected)


def check_written_images(folder, originals, trial=False):
    work = folder/"work.img"
    assert digest(work)==originals[work]
    small = folder/"fat12.img"
    with small.open("rb") as f:
        f.seek(1440*1024)
        assert all(chunk==bytes(len(chunk)) for chunk in iter(lambda:f.read(1024*1024),b""))
    card = folder/"fat32.img"
    with (folder/"card.img").open("rb") as f, card.open("wb") as target:
        f.seek(2048*512)
        shutil.copyfileobj(f,target)
    for kind, image in (("fat12",small), ("fat32",card)):
        subprocess.run(["fsck.fat","-n",image],check=True)
        if trial:
            proof=subprocess.check_output(["mtype","-i",image,"::SR123456.TXT"])
            assert proof==f"SrvrOS USB write check {kind} SR123456.TXT\n".encode()
            continue
        assert subprocess.check_output(["mtype","-i",image,"::proof.txt"])==f"proof-{kind}\n".encode()
        assert subprocess.check_output(["mtype","-i",image,"::again.txt"])==b"reinserted\n"
    if not trial:
        expected = bytes((17*i+3)&255 for i in range(9001))
        for name in ("moved","file2","file3","file4"):
            assert subprocess.check_output(["mtype","-i",small,f"::more/{name}.bin"])==expected
        listing = subprocess.check_output(["mdir","-b","-i",small,"::more"]).splitlines()
        assert len(listing)==4, listing
    print("PASS FAT checks, FAT12 tail and workspace unchanged")


def check_tree(boot, command, wait, remove, add, mode, large_port):
    # Boot logging can interleave with the first publication. Observe
    # the worker through its actual mount results.
    assert "workspace: ready at /work/srvros-work" in boot
    if "path=/usb3 state=" not in boot:
        boot = wait("path=/usb3 state=", 60, prefix=boot)
    rows = command("usbmedia")
    paths = re.findall(r"path=(/usb[0-9]+) state=([12])", rows)
    assert len(paths)==3, rows
    assert "mount snapshot entries=10 legacy=overflow" in command("run /sysabi --mounts")
    found = {}
    for path, state in paths:
        info = command("df "+path)
        kind = re.search(r"type=(fat12|fat32|exfat) ", info)
        assert kind and state=="1" and "mode=rw" in info, info
        found[kind[1]] = path
    assert set(found)=={"fat12","fat32","exfat"}, found
    for kind in ("fat12","fat32"):
        assert "nested" in command(f"cat {found[kind]}/NEST/Long File Name.txt")
    if mode.startswith("checked-"):
        assert "usb-checked: mounted "+found["fat12"]+" " in boot
        assert "usb-write:" not in boot and "usb-trial:" not in rows
    if mode in ("writes","checked-writes","late-writes"):
        return write_tree(found, command, wait, remove, add, large_port, mode=="late-writes")
    old = found["fat12"]
    remove("smallstick")
    remove("inner")
    assert old not in command("usbmedia")
    assert "nested" in command(f"cat {found['fat32']}/NEST/Long File Name.txt")
    assert "state=ready" in command("workspace status")
    add("usb-hub","newhub","1.4")
    wait("attached=1")
    add("usb-storage","newstick","1.4.2",drive="small")
    wait("path=/usb4 state=1", 45)
    assert "nested" in command("cat /usb4/NEST/Long File Name.txt")
    assert "unknown USB volume" in command("eject "+old)
    for path in ("/usb4", found["fat32"], found["exfat"]):
        eject(command, path)
    assert "unmounted" in command("workspace unmount")
    assert "mount snapshot entries=6 legacy=ok" in command("run /sysabi --mounts")
    print("PASS boot media, workspace isolation, nested hub replacement, stale eject and clean release")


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
    parser.add_argument("--tree", nargs="?", const="workspace", choices=["workspace","monitor","writes","fat16-ext","partitions","late-writes","checked-writes","checked-unplug","trial","trial-checked","trial-mismatch","trial-existing","trial-four","trial-four-mismatch"],
                        help="boot with mixed media and nested hubs")
    parser.add_argument("--hub", action="store_true")
    parser.add_argument("--surprise", action="store_true")
    parser.add_argument("--desktop", action="store_true")
    parser.add_argument("--desktop-fs", choices=[*FAT16_EXT_PORTS, "partitions"], help="exercise Files with one volume or four partitions")
    parser.add_argument("--desktop-checked", action="store_true", help="exercise Files with the no-sync FAT12 fixture")
    parser.add_argument("--qemu", default="qemu-system-x86_64")
    args = parser.parse_args()
    if args.desktop_fs and args.desktop_checked:
        parser.error("--desktop-checked requires the FAT12 fixture")
    args.desktop |= args.desktop_checked or bool(args.desktop_fs)
    if args.tree and (args.desktop or args.hub or args.surprise):
        parser.error("run --tree alone")
    if args.cycles < (3 if args.surprise else 2) or (args.desktop and (args.hub or args.surprise)):
        parser.error("use at least two cycles, three with --surprise, or run --desktop alone")
    root = Path(__file__).resolve().parents[1]
    logs = root/"build/review/usb-hotplug"
    logs.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(prefix="usb-hotplug-") as tmp:
        folder = Path(tmp)
        if args.desktop:
            from displayd_resolution_smoke import build_iso
            kernel = root/"build/air72-usb-writes/checked-monitor.elf" if args.desktop_checked else None
            image = build_iso(str(root),str(folder),1280,800,os.environ.copy(),kernel_path=kernel)
        volume = folder/"test.exfat"
        disk = folder/"usb.img"
        if args.desktop_checked:
            with disk.open("wb") as stream:
                stream.truncate(1440*1024)
            subprocess.run(["mkfs.fat","-F","12","-s","1",disk],check=True)
            expand_fat12(disk)
        elif args.desktop_fs=="partitions":
            from usb_four_trial import prepare, PREFIX, LENGTH, MIB
            prepare(folder, PREFIX//512)
            disk = folder/"four.img"
        elif args.desktop_fs:
            format_fat16_ext(disk, args.desktop_fs)
        elif args.tree not in ("fat16-ext","trial-four","trial-four-mismatch"):
            with volume.open("wb") as f:
                f.truncate(32*1024*1024)
            # A small cluster reproduces the large spare's multi-cluster
            # allocation bitmap.
            geometry = ["-c", "512"] if args.tree else []
            subprocess.run(["mkfs.exfat", *geometry, "-L", "TEST", str(volume)],
                           check=True, stdout=subprocess.DEVNULL)
            partition(volume, disk, 7)
        if args.tree:
            large_port = "1.4.3" if args.tree=="late-writes" else "2"
            request = None
            if args.tree in ("trial-four","trial-four-mismatch"):
                from usb_four_trial import prepare, verify, PREFIX
                uuid, work = tree_workspace(folder)
                request = prepare(folder, PREFIX//512)
                disk = folder/"four.img"
                verify(disk, request, written=False)
                devices = hub_options([("work",work,"1.3"), ("four",disk,"1.4.2")])
                originals = {work: digest(work)}
                if args.tree=="trial-four-mismatch":
                    request = request[:-1] + bytes([request[-1]^1])
                    originals[disk] = digest(disk)
            elif args.tree=="partitions":
                uuid, devices, multi = partition_devices(folder, volume)
            elif args.tree=="fat16-ext":
                uuid, devices, originals = fat16_ext_devices(folder)
            else:
                uuid, devices, originals = tree_devices(folder, disk, large_port)
            options = f" srvros.workspace-volume={uuid}" if args.tree!="monitor" else ""
            if args.tree.startswith("trial") and request is None:
                if args.tree=="trial-existing":
                    small=folder/"fat12.img"
                    subprocess.run(["mcopy","-i",small,folder/"payload","::SR123456.TXT"],check=True)
                    originals[small]=digest(small)
                request = trial_request(folder,disk,args.tree)
            image = make_iso(root, folder, False, options, trial_request=request, no_sync=args.tree in ("trial-checked","checked-writes","checked-unplug"))
        elif not args.desktop:
            image = make_iso(root, folder, False)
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
        if args.tree:
            name = "tree" if args.tree=="workspace" else "tree-"+args.tree
            cmd.extend(devices)
        if args.desktop:
            name = "desktop-checked" if args.desktop_checked else "desktop"
            if args.desktop_fs:
                name += "-"+args.desktop_fs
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

                def wait(marker, timeout=15, after="", prefix=""):
                    result = prefix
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

                boot = wait("srv> ",120)
                if args.tree=="monitor":
                    check_monitor_tree(boot, command, wait)
                elif args.tree=="partitions":
                    check_partitions(command, wait, remove, add, boot, multi[0])
                elif args.tree=="fat16-ext":
                    write_fat16_ext(command, wait, remove, add, boot)
                elif args.tree in ("trial-four","trial-four-mismatch"):
                    success = args.tree=="trial-four"
                    result = "verified all four partitions" if success else "stopped step=identity format=ext4 verified=0"
                    marker = "usb-write: "+result
                    receipt = boot if marker in boot else wait(marker,90,prefix=boot)
                    assert receipt.count("usb-write: verified ")==(5 if success else 0), receipt[-900:]
                    assert "verified="+str(4 if success else 0)+" inserted=4" in command("usbmedia")
                    eject(command, "/usb1")
                    assert "unmounted" in command("workspace unmount")
                elif args.tree and args.tree.startswith("trial"):
                    check_trial(boot,command,wait,args.tree)
                elif args.tree:
                    check_tree(boot, command, wait, remove, add, args.tree, large_port)
                else:
                    assert "usb-hotplug: enabled=1" in boot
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
                    count = 4 if args.desktop_fs=="partitions" else 1
                    inserted = wait(f"desktools: usb slot={count-1} generation={count} state=1",30)
                    if args.desktop_checked:
                        assert "usb-checked: mounted /usb1 " in inserted
                    shot("inserted")
                    for index in range(count):
                        if index:
                            click(571,235)  # Next volume
                            time.sleep(.35)
                        click(308,235)
                        wait(f"files-location path=/usb{index+1} ")
                        time.sleep(.3)
                    shot("opened")
                    click(700,553)
                    wait("file-result role=files op=4 status=0")
                    shot("created")
                    click(477,235)
                    closed = wait(f"desktools: usb slot={count-1} generation={count} state=5")
                    for index in range(count):
                        assert f"usb slot={index} generation={index+1} state=5" in closed, closed
                    shot("ejected")
                    remove("stick","desktools: usb slot=0 generation=0 state=0")
                    shot("removed")
                    add("usb-storage","stick",3,drive="media")
                    wait(f"desktools: usb slot={count-1} generation={2*count} state=1",30)
                    click(308,245)
                    # mke2fs includes lost+found in addition to the new folder.
                    size = 256 if args.desktop_fs in ("ext2","ext3","ext4","partitions") else 128
                    assert f"op=3 status=0 bytes={size}" in wait(f"files-location path=/usb{2*count} ")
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
                cycles=0 if args.desktop or args.tree else args.cycles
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
        if args.tree in ("trial-four","trial-four-mismatch"):
            for path, original in originals.items():
                assert digest(path)==original, path
            if args.tree=="trial-four":
                verify(disk, request, written=True)
            print("PASS", args.tree)
            return
        if args.tree=="partitions":
            verify_partitions(folder, *multi)
            return
        if args.tree=="fat16-ext":
            verify_fat16_ext(folder, originals)
            return
        if args.tree in ("writes","late-writes","checked-writes","trial","trial-checked"):
            check_written_images(folder, originals, args.tree.startswith("trial"))
        elif args.tree:
            for path, original in originals.items():
                assert digest(path)==original, path
            print("PASS all four disposable disks unchanged")
        if args.desktop_fs=="partitions":
            with disk.open("rb") as f:
                f.seek(MIB+3*LENGTH)
                disk = folder/"last.img"
                disk.write_bytes(f.read(LENGTH))
        if args.desktop_fs and args.desktop_fs!="fat16":
            subprocess.run(["e2fsck", "-fn", disk], check=True)
            listing = subprocess.check_output(["debugfs", "-R", "ls -p /", disk])
            assert b"/New folder/" in listing, listing
            return
        if args.desktop_checked or args.desktop_fs=="fat16":
            subprocess.run(["fsck.fat","-n",disk],check=True)
            listing = subprocess.check_output(["mdir","-b","-i",disk,"::"]).splitlines()
            assert len(listing)==1 and listing[0].endswith(b"/"),listing
            return
        with disk.open("rb") as f, volume.open("wb") as target:
            f.seek(2048*512)
            shutil.copyfileobj(f,target)
        print(check_clean_image(volume),end="")


if __name__=="__main__":
    main()
