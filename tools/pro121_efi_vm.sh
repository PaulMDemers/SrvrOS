#!/bin/bash
# Isolated OVMF trial, no host disks, networking or passthrough.
set -eu
cd "$(dirname "$0")/.."
zig=${ZIG:-build/tooling/zig/zig}
ovmf=${OVMF_DIR:-/usr/share/OVMF}
src=boot/pro121-handoff
out=build/pro121-efi
mkdir -p "$out"
tmp=$(mktemp -d "$out/trial.XXXXXXXX")
trap 'rm -rf "$tmp"' EXIT
for name in observer vector child launcher default; do
    "$zig" build-exe -target x86_64-uefi -O ReleaseSmall "$src/$name.zig" -femit-bin="$out/$name.efi"
done
payload="$out/srvros.elf"
cpu=()
unset PRO121_ALL_TEST PRO121_RTC_TEST PRO121_CPU_PAIR_TEST PRO121_CPU_CYCLES_TEST PRO121_CPU_WAKE_TEST PRO121_CPU_TEST PRO121_RESIDENCY_TEST PRO121_PEER_TEST
case ${1:-} in
    --cpu-all) kernel=yes; payload=build/pro121-cpu-all/vm.elf
           cpu=(-smp 4,sockets=1,cores=2,threads=2)
           export PRO121_CPU_TEST=1 PRO121_CPU_WAKE_TEST=1 PRO121_ALL_TEST=1 ;;
    --cpu-rtc) kernel=yes; payload=build/pro121-cpu-rtc/vm.elf
           cpu=(-smp 4,sockets=1,cores=2,threads=2)
           export PRO121_CPU_TEST=1 PRO121_CPU_WAKE_TEST=1 PRO121_RTC_TEST=1 ;;
    --cpu-pair) kernel=yes; payload=build/pro121-cpu-pair/vm.elf
           cpu=(-smp 4,sockets=1,cores=2,threads=2)
           export PRO121_CPU_TEST=1 PRO121_CPU_WAKE_TEST=1 PRO121_CPU_PAIR_TEST=1 ;;
    --cpu-cycles) kernel=yes; payload=build/pro121-cpu-cycles/vm.elf
           cpu=(-smp 4,sockets=1,cores=2,threads=2)
           export PRO121_CPU_TEST=1 PRO121_CPU_WAKE_TEST=1 PRO121_CPU_CYCLES_TEST=1 ;;
    --cpu-wake) kernel=yes; payload=build/pro121-cpu-wake/vm.elf
           cpu=(-smp 4,sockets=1,cores=2,threads=2)
           export PRO121_CPU_TEST=1 PRO121_CPU_WAKE_TEST=1 ;;
    --peer) kernel=yes; payload=build/pro121-peer/vm.elf
           cpu=(-smp 4,sockets=1,cores=2,threads=2)
           export PRO121_CPU_TEST=1 PRO121_PEER_TEST=1 ;;
    --residency) kernel=yes; payload=build/pro121-residency/vm.elf
           cpu=(-smp 4,sockets=1,cores=2,threads=2)
           export PRO121_CPU_TEST=1 PRO121_RESIDENCY_TEST=1 ;;
    --cpu) kernel=yes; payload=build/pro121-cpu/vm.elf
           cpu=(-smp 4,sockets=1,cores=2,threads=2)
           export PRO121_CPU_TEST=1 ;;
    --agents) kernel=yes; payload=build/pro121-agents/vm.elf ;;
    --kernel) kernel=yes ;;
    '') kernel=no ;;
    *) exit 2 ;;
esac
if [[ ${PRO121_VTD_TEST:-} == 1 ]]; then
    [[ ${1:-} == --agents && ${2:-} == relay && ${PRO121_SEPARATE_OBSERVER:-} == 1 ]]
fi
disk="$tmp/disk.img"
truncate -s 64M "$disk"
mformat -i "$disk" ::
loader=::/EFI/srvros/0000000000000001/loader
mmd -i "$disk" ::/EFI ::/EFI/BOOT ::/EFI/srvros ::/EFI/srvros/0000000000000001 "$loader"
mcopy -i "$disk" "$out/launcher.efi" ::/EFI/BOOT/BOOTX64.EFI
if [[ ${1:-} == --agents ]]; then
    native=native
    vector=vector
    # The foreign probe here must return to the VM launcher. Exercise the
    # non-returning native EFI image independently under the GRUB monitor.
    if [[ ${2:-} == providers || ${2:-} == hold ]]; then native=providers; vector=providers_vector; fi
    if [[ ${2:-} == relay ]]; then native=relay; vector=relay_vector; fi
    if [[ ${2:-} == relay && ${PRO121_SEPARATE_OBSERVER:-} == 1 ]]; then native=origin; vector=origin_vector; fi
    if [[ ${2:-} == hold ]]; then payload=build/pro121-agents/hold-vm.elf; fi
    if [[ ${2:-} == relay ]]; then payload=build/pro121-agents/wake-vm.elf; fi
    if [[ ${2:-} == pci ]]; then native=pci; vector=pci_vector; fi
    images=build/pro121-agents
    if [[ ${PRO121_VTD_TEST:-} == 1 ]]; then
        images=build/pro121-vtd-pair
        native=vtd
        vector=vtd_vector
        payload=$images/vm.elf
    fi
    mcopy -i "$disk" "$images/$native.efi" ::/EFI/BOOT/NATIVE.EFI
    if [[ ${2:-} == partial ]]; then vector=partial; fi
    mcopy -i "$disk" "$images/$vector.efi" "$loader/PROBOOT.EFI"
else
    mcopy -i "$disk" "$out/observer.efi" ::/EFI/BOOT/NATIVE.EFI
    mcopy -i "$disk" "$out/vector.efi" "$loader/PROBOOT.EFI"
fi
extra=()
reset=(-no-reboot)
if [[ $kernel == yes ]]; then
    # A real GRUB environment on the disposable ESP, never the host grubenv.
    # Boot the VM launcher once. The default image only records a marker.
    reset=()
    grub-editenv "$tmp/grubenv" create
    grub-editenv "$tmp/grubenv" set next_entry=srvros-current
    cat >"$tmp/grub.cfg" <<'GRUB'
search --no-floppy --file --set=root /EFI/BOOT/trial.env
load_env -f /EFI/BOOT/trial.env next_entry
set timeout=0
set default=0
if [ -n "${next_entry}" ]; then
    set default="${next_entry}"
    set next_entry=
    if ! save_env -f /EFI/BOOT/trial.env next_entry; then
        set default=0
    fi
fi
menuentry 'Ubuntu default stand-in' {
    chainloader /EFI/BOOT/DEFAULT.EFI
}
menuentry 'SrvrOS trial' --id srvros-current {
    chainloader /EFI/BOOT/LAUNCH.EFI
}
GRUB
    if [[ ${2:-} == relay ]]; then
        # Call the same image twice. The entry-only call cannot touch the
        # model or publish a handoff. Exactly two survey traces must follow.
        sed -i '/^menuentry .*SrvrOS trial/,$d' "$tmp/grub.cfg"
        cat >>"$tmp/grub.cfg" <<'GRUB'
menuentry 'SrvrOS trial' --id srvros-current {
    if chainloader /EFI/srvros/0000000000000001/loader/PROBOOT.EFI pro121-entry; then
        if boot; then
            echo 'GOP TRACE C - EFI entry confirmed'
            chainloader /EFI/srvros/0000000000000001/loader/PROBOOT.EFI pro121-survey
            boot
        fi
    fi
    halt
}
GRUB
    fi
    grub-script-check "$tmp/grub.cfg"
    grub-mkstandalone -O x86_64-efi --locales= --fonts= --modules='fat chain search search_fs_file normal loadenv' \
        -o "$tmp/GRUB.EFI" "boot/grub/grub.cfg=$tmp/grub.cfg"
    mcopy -o -i "$disk" "$tmp/GRUB.EFI" ::/EFI/BOOT/BOOTX64.EFI
    mcopy -i "$disk" "$tmp/grubenv" ::/EFI/BOOT/trial.env
    mcopy -i "$disk" "$out/launcher.efi" ::/EFI/BOOT/LAUNCH.EFI
    mcopy -i "$disk" "$out/default.efi" ::/EFI/BOOT/DEFAULT.EFI
    python3 tools/pro121_efi_disk.py create "$tmp"
    extra=(-device VGA -device qemu-xhci,id=xhci -drive "if=none,id=stick,format=raw,file=$tmp/usb"
           -device usb-storage,drive=stick,bus=xhci.0)
    if [[ ${1:-} == --agents ]]; then
        if [[ ${2:-} == relay ]]; then
            # Disposable SATA media on the Q35 AHCI controller, separate from USB and the boot disk.
            truncate -s 32M "$tmp/sata"
            python3 - "$tmp/sata" <<'PARTITION'
import struct, sys
# A single 31 MiB FAT partition, without boot code.
with open(sys.argv[1], 'r+b') as f:
    f.seek(446)
    f.write(struct.pack('<B3sB3sII', 0, bytes(3), 6, bytes(3), 2048, 63488))
    f.seek(510)
    f.write(bytes.fromhex('55aa'))
PARTITION
            mformat -i "$tmp/sata@@1048576" -T 63488 ::
            extra+=(-drive "if=none,id=media,format=raw,snapshot=on,file=$tmp/sata" -device ide-hd,drive=media,bus=ide.0)
        fi
        extra[1]=VGA,addr=02.0
        extra+=(-device intel-hda,addr=03.0 -device ich9-intel-hda,addr=1b.0)
    fi
    cat >"$tmp/limine.conf" <<'CONF'
timeout: 0
serial: yes
/Pro EFI import
    protocol: limine
    path: boot():/EFI/srvros/0000000000000001/srvros.elf
    cmdline: srvros.storage=ram srvros.pro121-efi=synthetic srvros.workspace-volume=8adf57e0 srvros.pro121-return=once srvros.desktop-release=0000000000000001
CONF
    if [[ ${PRO121_VTD_TEST:-} == 1 ]]; then
        sed -i 's/srvros.pro121-efi=synthetic /srvros.pro121-efi=synthetic srvros.pro121-vtd=compare /' "$tmp/limine.conf"
    fi
    if [[ ${PRO121_CPU_TEST:-} == 1 ]]; then
        sed -i 's/srvros.pro121-efi=synthetic /srvros.pro121-efi=synthetic srvros.pro121-park=once /' "$tmp/limine.conf"
    fi
    if [[ ${1:-} == --residency ]]; then
        sed -i 's/srvros.pro121-park=once /srvros.pro121-park=once srvros.pro121-residency=read-only /' "$tmp/limine.conf"
    fi
    if [[ ${PRO121_CPU_WAKE_TEST:-} == 1 ]]; then
        profile=once
        if [[ $1 == --cpu-all ]]; then profile=all4; fi
        if [[ $1 == --cpu-rtc ]]; then profile=rtc; fi
        if [[ $1 == --cpu-pair ]]; then profile=pair32; fi
        if [[ $1 == --cpu-cycles ]]; then profile=cycles32; fi
        sed -i "s/srvros.pro121-park=once /srvros.pro121-park=once srvros.pro121-cpu-wake=$profile /" "$tmp/limine.conf"
    fi
    if [[ ${1:-} == --peer ]]; then
        sed -i 's/srvros.pro121-park=once /srvros.pro121-park=once srvros.pro121-peer=c3 /' "$tmp/limine.conf"
    fi
    mcopy -i "$disk" build/limine-binary/BOOTX64.EFI "$loader/BOOTX64.EFI"
    mcopy -i "$disk" "$tmp/limine.conf" "$loader/limine.conf"
    mcopy -i "$disk" "$payload" ::/EFI/srvros/0000000000000001/srvros.elf
else
    mcopy -i "$disk" "$out/child.efi" "$loader/BOOTX64.EFI"
fi
accel=(-accel tcg)
if [[ -r /dev/kvm && -w /dev/kvm ]]; then
    accel=(-accel kvm -cpu host)
fi
run_guest() {
    local status=0 expected=$1
    rm -f "$tmp/result" "$tmp/serial"
    cp "$ovmf/OVMF_VARS_4M.fd" "$tmp/vars"
    timeout 360 qemu-system-x86_64 -serial file:"$tmp/serial" -machine q35 "${cpu[@]}" "${accel[@]}" -m 512M -nodefaults "${extra[@]}" -display none -nic none "${reset[@]}" \
        -drive if=pflash,format=raw,readonly=on,file="$ovmf/OVMF_CODE_4M.fd" \
        -drive if=pflash,format=raw,file="$tmp/vars" \
        -drive if=virtio,format=raw,snapshot=on,file="$disk" \
        -device isa-debug-exit,iobase=0xf4,iosize=4 -debugcon file:"$tmp/result" || status=$?
    cat "$tmp/result"
    if test "$status" != "$expected"; then tail -c 2400 "$tmp/serial"; fi
    test "$status" = "$expected"
}
run_guest 33
{
    if [[ ${2:-} != relay ]]; then printf 'started\nforeign refused\n'; fi
    if [[ ${2:-} == relay && ${PRO121_SEPARATE_OBSERVER:-} == 1 ]]; then printf 'Distinct firmware observer verified\n'; fi
    if [[ ${2:-} == relay ]]; then printf 'GOP passive lookup preserved and fixture released\nDevicePath triple open preserved, released and removal detected\n'; fi
    printf 'survey\nsurvey\n'
    if [[ $kernel == yes ]]; then
        printf 'SrvrOS importer\nrecord matched\nPRO121 kernel import synthetic=1 rejects=9 grants=0\nUSB receipt saved and unmounted\ndefault boot reached\n'
    else
        printf 'child\nexit\nsurvey\nPRO121 EFI exit verified synthetic=1 grants=0\n'
    fi
} | cmp - "$tmp/result"

if [[ $kernel == yes ]]; then
    if [[ ${PRO121_CPU_WAKE_TEST:-} == 1 ]]; then
        cp "$tmp/serial" "build/pro121-${1#--}/${tmp##*/}.serial"
        grep -aE '^pro121-(cpu-wake:|cpu-wake-row:|cpu-wake-pair:|rtc:|all:|all-row:|cpu:|ap:)' "$tmp/serial" || true
    fi
    if [[ ${1:-} == --peer ]]; then
        cp "$tmp/serial" "build/pro121-peer/${tmp##*/}.serial"
        grep -aE '^pro121-(c3:|c3-peer:|cpu:|ap:)' "$tmp/serial" || true
    fi
    python3 tools/pro121_efi_disk.py verify "$tmp"
    if [[ ${1:-} == --agents ]]; then
        dest=build/pro121-agents
        requirement=--require-routes
        if [[ $vector == relay_vector || $vector == origin_vector || $vector == vtd_vector ]]; then
            if [[ $vector == origin_vector ]]; then dest=$dest/origin; else dest=$dest/relay; fi
            if [[ $vector == vtd_vector ]]; then dest=build/pro121-vtd-pair/results; fi
            requirement=--require-providers
            test "$(grep -aFc 'GOP TRACE C - EFI entry confirmed' "$tmp/serial")" = 1
            if grep -aq 'PRO STEP' "$tmp/serial"; then exit 1; fi
            echo 'PASS entry confirmed by GRUB without EFI progress output'
        elif [[ $vector == providers_vector ]]; then
            dest=$dest/providers
            requirement=--require-providers
            # The real producer must stop at PCI on foreign hardware.
            # The synthetic path must then announce both outputs in order.
            python3 - "$tmp/serial" <<'STEPS'
import re, sys
from pathlib import Path
raw = Path(sys.argv[1]).read_bytes()
seen = re.findall(rb'PRO STEP (\S+)|Pro EFI stopped - ([^\r\n]+)', raw)
steps = [(step or reason).decode('ascii') for step, reason in seen]
want = ['01', 'PCI inventory / ForeignDevice',
        '01', '02', '03.1', '03.2', '04', '05', '06', '07', '08', '09']
if steps != want:
    raise SystemExit(f'Unexpected provider progress {steps!r}')
print('PASS provider progress', *steps)
STEPS
        elif [[ $vector == pci_vector ]]; then
            dest=$dest/pci
            requirement=--require-pci-only
        elif [[ $vector == partial ]]; then
            dest=$dest/partial
            requirement=--require-path-refusal
        fi
        mkdir -p "$dest"
        cp "$tmp"/{boot,session-a,exit}.log "$dest/"
        for snapshot in boot session-a exit; do
            python3 tools/pro121_efi_agents.py "$tmp/$snapshot.log" --vm "$requirement" >"$tmp/$snapshot.json"
            cmp "$tmp/boot.json" "$tmp/$snapshot.json"
        done
        if [[ $vector == relay_vector || $vector == origin_vector || $vector == vtd_vector ]]; then
            python3 - "$tmp/exit.json" <<'MEDIA'
import json, sys
with open(sys.argv[1]) as f:
    routes = json.load(f)['routes']
m, o = routes['media'], routes['media_opens']
if not (m['media'] == 2 and m['descendants'] == 1 and m['scanned'] > 2 and
        m['fs'] == 1 and m['disk'] and o['block'] and o['drivers'] and not m['paired']):
    raise SystemExit(f'Wrong SATA path or clients: {m}, {o}')
print('PASS disposable SATA disk and partition distinguished from USB and boot media')
MEDIA
        fi
        cat "$tmp/exit.json"
    fi
    if [[ ${1:-} == --residency ]]; then
        cp "$tmp"/{boot,session-a,exit}.log build/pro121-residency/
    fi
    if [[ ${PRO121_CPU_WAKE_TEST:-} == 1 ]]; then
        cp "$tmp"/{boot,session-a,exit}.log "build/pro121-${1#--}/"
    fi
    if [[ ${1:-} == --peer ]]; then
        cp "$tmp"/{boot,session-a,exit}.log build/pro121-peer/
    fi
    reset=(-no-reboot)
    # Control boot with fresh variables and the identical kernel, skipping the
    # synthetic EFI producer. The normal loader must leave the record absent.
    mcopy -o -i "$disk" build/limine-binary/BOOTX64.EFI ::/EFI/BOOT/BOOTX64.EFI
    mcopy -i "$disk" "$tmp/limine.conf" ::/EFI/BOOT/limine.conf
    if [[ ${2:-} == hold || ${2:-} == relay ]]; then
        # A missing handoff can be recorded, but must not trigger a reboot.
        run_guest 33
        printf 'SrvrOS importer\nPRO121 kernel import missing record refused grants=0\nsave refused\n' | cmp - "$tmp/result"
    else
        run_guest 0
        printf 'SrvrOS importer\nPRO121 kernel import missing record refused grants=0\nUSB receipt saved and unmounted\n' | cmp - "$tmp/result"
    fi
    python3 tools/pro121_efi_disk.py refusal "$tmp"
    # No verified USB, no automatic reset. The debug exit is VM-only.
    extra=(-device VGA -device qemu-xhci,id=xhci)
    run_guest 33
    printf 'SrvrOS importer\nPRO121 kernel import missing record refused grants=0\nsave refused\n' | cmp - "$tmp/result"
fi
