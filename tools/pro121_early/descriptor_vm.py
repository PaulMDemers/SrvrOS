"""Build terminal observers and exercise only synthetic vectors in disposable Q35."""
import argparse
import hashlib
import os
from pathlib import Path
import shutil
import struct
import subprocess as sp
import tempfile
import time


SOURCE = Path("boot/pro121-handoff")
MODEL = Path("tools/pro121_early/vtd_map.zig")
ZIG = os.environ.get("ZIG", "build/tooling/zig/zig")
LIMINE = Path("build/limine-binary/BOOTX64.EFI")
FOLDER = "/EFI/srvros/0000000000000001/loader"
STOP = b"GRUB STOPPED - photograph result and restart manually"
GRUB = f"""serial --unit=0 --speed=115200
terminal_output serial
search --no-floppy --file --set=root {FOLDER}/PROBOOT.EFI
if chainloader {FOLDER}/PROBOOT.EFI pro121-entry; then
    if boot; then
        echo 'Entry confirmed'
        if chainloader {FOLDER}/PROBOOT.EFI pro121-survey; then
            echo 'Beginning survey'
            boot
        fi
    fi
fi
echo '{STOP.decode()}'
while true; do
    sleep 30
done
"""
EXPECTED = {
    "none": b"PRO STOP MAP 0000000000000001 x2 IR=1048576B EIME=0"
            b"R 1/1 n=1 T=0400 A=0000000000000008 D=0000000000000000"
            b"I 256/256 n=2 T=0400 A=0000000000000008 D=0000000000000000"
            b"No grant. Loader stopped.",
    "map_change": b"PRO STOP 09m  VT-d maps / descriptor comparison / DescriptorDrift",
}


def run(*args):
    sp.run(args, check=True, timeout=240)


def check_scratch(inner):
    """Require a private, writable, non-executable virtual extent with no file data."""
    data = inner.read_bytes()
    pe = struct.unpack_from("<I", data, 60)[0]
    if data[pe:pe+6] != b"PE\0\0\x64\x86":
        raise RuntimeError("expected an x64 EFI image")
    count, optional = struct.unpack_from("<H12xH", data, pe + 6)
    limit = struct.unpack_from("<I", data, pe + 24 + 56)[0]
    start = pe + 24 + optional
    sections = [struct.unpack_from("<8sIIII12xI", data, start + i * 40) for i in range(count)]
    scratch, = [row for row in sections if row[0] == b".vtbuf\0\0"]
    _, size, base, raw, offset, flags = scratch
    if (size != 2236520 or base == 0 or base % 4096 or base + size > limit or
            raw or offset or flags != 0xc0000080):
        raise RuntimeError("unexpected descriptor scratch section")
    for row in sections:
        if row != scratch and row[2] < base + size and row[2] + max(row[1], row[3]) > base:
            raise RuntimeError("overlapping descriptor scratch")
    print(inner.name, "scratch bytes", size, "file bytes", raw, flush=True)


def compile_images(tmp):
    run(ZIG, "test", "-O", "ReleaseSmall", "--dep", "vtd_map",
        f"-Mroot={SOURCE}/descriptor_test.zig", f"-Mvtd_map={MODEL}")
    build = [ZIG, "build-exe", "-target", "x86_64-uefi", "-O", "ReleaseSmall"]
    for name in ["native", *EXPECTED]:
        inner = tmp / f"{name}.inner"
        image = tmp / f"{name}.efi"
        deps = ["--dep", "peer_root", "--dep", "vtd_map"]
        modules = ["-I", "kernel/include", "-Mpeer_root=boot/air-handoff/peer_root.zig",
                   f"-Mvtd_map={MODEL}"]
        entry = "agent_descriptors"
        if name != "native":
            entry += "_vector"
            profile = tmp / f"{name}.zig"
            profile.write_text(f'pub const scenario = "{name}";\n')
            deps.extend(["--dep", "profile"])
            modules.append(f"-Mprofile={profile}")
        # Use the same optimized fixture on both accelerators. TCG also
        # runs both complete 8 MiB graphics surveys before the map hook.
        flags = build if name == "native" else [*build[:-1], "ReleaseFast"]
        run(*flags, *deps, f"-Mroot={SOURCE}/{entry}.zig", *modules, f"-femit-bin={inner}")
        check_scratch(inner)
        run(*build, "--dep", "payload", f"-Mroot={SOURCE}/agent_origin.zig",
            f"-Mpayload={inner}", f"-femit-bin={image}")
        print(name, "compile only" if name == "native" else "fixture",
              hashlib.sha256(image.read_bytes()).hexdigest(), flush=True)


def make_disk(tmp):
    menu = tmp / "grub.cfg"
    menu.write_text(GRUB)
    boot = tmp / "boot.efi"
    run("grub-mkstandalone", "-O", "x86_64-efi", "--locales=", "--fonts=",
        "-o", boot, f"boot/grub/grub.cfg={menu}")
    esp = tmp / "esp"
    with esp.open("xb") as file:
        file.truncate(64 << 20)
    run("mformat", "-i", esp, "::")
    run("mmd", "-i", esp, "::/EFI", "::/EFI/BOOT", "::/EFI/srvros",
        "::/EFI/srvros/0000000000000001", "::" + FOLDER)
    run("mcopy", "-i", esp, boot, "::/EFI/BOOT/BOOTX64.EFI")
    run("mcopy", "-i", esp, LIMINE, "::" + FOLDER + "/BOOTX64.EFI")
    # Partitioned, synthetic SATA disk for the existing media-client fixture.
    sata = tmp / "sata"
    with sata.open("xb") as file:
        file.truncate(32 << 20)
        file.seek(446)
        file.write(struct.pack("<B3sB3sII", 0, bytes(3), 6, bytes(3), 2048, 63488))
        file.seek(510)
        file.write(b"\x55\xaa")
    run("mformat", "-i", str(sata) + "@@1048576", "-T", "63488", "::")


def guest(tmp, accel, name):
    esp = tmp / "esp"
    run("mcopy", "-o", "-i", esp, tmp / f"{name}.efi", "::" + FOLDER + "/PROBOOT.EFI")
    serial = tmp / f"{accel}-{name}.serial"
    trace = serial.with_suffix(".debug")
    variables = tmp / "vars"
    shutil.copyfile("/usr/share/OVMF/OVMF_VARS_4M.fd", variables)
    cmd = ["qemu-system-x86_64", "-machine", "q35", "-accel", accel,
           "-cpu", "host" if accel == "kvm" else "max", "-m", "512", "-no-reboot",
           "-no-user-config", "-nodefaults", "-device", "VGA", "-nic", "none",
           "-display", "none", "-monitor", "none", "-serial", f"file:{serial}",
           "-debugcon", f"file:{trace}",
           "-drive", "if=pflash,format=raw,readonly=on,file=/usr/share/OVMF/OVMF_CODE_4M.fd",
           "-drive", f"if=pflash,format=raw,file={variables}",
           "-drive", f"if=virtio,format=raw,snapshot=on,file={esp}",
           "-drive", f"if=none,id=media,format=raw,snapshot=on,file={tmp}/sata",
           "-device", "ide-hd,drive=media,bus=ide.0"]
    print("Starting", accel, name, flush=True)
    with sp.Popen(cmd) as vm:
        try:
            end = time.monotonic() + (360 if accel == "tcg" else 90)
            while vm.poll() is None and time.monotonic() < end:
                if serial.exists() and STOP in serial.read_bytes():
                    break
                time.sleep(0.2)
            else:
                raise RuntimeError("missing terminal hold", serial.read_bytes()[-600:], trace.read_bytes()[:200])
            time.sleep(0.5)
            raw = serial.read_bytes()
            flat = raw.replace(b"\r", b"").replace(b"\n", b"")
            if (flat.count(b"PRO STOP ") != 1 or flat.count(EXPECTED[name]) != 1 or
                    not flat.endswith(STOP) or b"Entry confirmedBeginning survey" not in flat or
                    any(x in flat for x in (b"Limine", b"123000", b"45600")) or
                    trace.read_bytes() != b"survey\nsurvey\nOVMF maps verified\n"):
                raise RuntimeError("unexpected terminal response", raw[-650:], trace.read_bytes()[:200])
            time.sleep(12)
            if vm.poll() is not None or raw != serial.read_bytes() or trace.read_bytes() != b"survey\nsurvey\nOVMF maps verified\n":
                raise RuntimeError("terminal did not hold")
            print("PASS", accel, name, EXPECTED[name].decode(), "held 12s", flush=True)
        finally:
            if vm.poll() is None:
                vm.terminate()
                try:
                    vm.wait(timeout=5)
                except sp.TimeoutExpired:
                    vm.kill()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--accel", choices=["tcg", "kvm"], nargs="+", default=["tcg"])
    args = parser.parse_args()
    if hashlib.sha256(LIMINE.read_bytes()).hexdigest() != "333f7a69379b1f47e019be215885cdc078b9edd6e9255cbe2f706d6c5ec0ef06":
        raise RuntimeError("expected the loader used for the paired Pro trial")
    with tempfile.TemporaryDirectory() as directory:
        tmp = Path(directory)
        compile_images(tmp)
        make_disk(tmp)
        for accel in args.accel:
            for scenario in EXPECTED:
                guest(tmp, accel, scenario)


if __name__ == "__main__":
    main()
