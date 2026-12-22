#!/bin/bash
# Isolated OVMF trial, no host disks, networking or passthrough.
set -eu
cd "$(dirname "$0")/.."
zig=${ZIG:-build/tooling/zig/zig}
ovmf=${OVMF_DIR:-/usr/share/OVMF}
src=boot/pro121-handoff
out=build/pro121-efi
if [[ ${1:-} == --mapping ]]; then out=build/pro121-map; fi
if [[ ${1:-} == --first ]]; then out=build/pro121-first; fi
readers=no
psr=no
if [[ ${1:-} == --psr-source ]]; then
    psr=yes
    readers=reader-irq
    out=build/pro121-psr-source
    set -- --mapping
fi
if [[ ${1:-} == --readers || ${1:-} == --reader-irq || ${1:-} == --routing ]]; then
    readers=${1#--}
    out=build/pro121-$readers
    set -- --mapping
fi
stream=no
compare=no
linear=no
if [[ ${1:-} == --linear ]]; then
    linear=yes
    stream=yes
    out=build/pro121-linear
    set -- --first
fi
if [[ ${1:-} == --compare ]]; then
    compare=yes
    stream=yes
    out=build/pro121-compare
    set -- --first
fi
if [[ ${1:-} == --stream ]]; then
    stream=yes
    out=build/pro121-stream
    set -- --first
fi
mkdir -p "$out"
tmp=$(mktemp -d "$out/trial.XXXXXXXX")
trap 'rm -rf "$tmp"' EXIT
for name in observer vector child launcher default; do
    source_name=$name
    if [[ ( ${1:-} == --mapping || ${1:-} == --first ) && ( $name == observer || $name == vector ) ]]; then source_name=mapping_$name; fi
    "$zig" build-exe -target x86_64-uefi -O ReleaseSmall "$src/$source_name.zig" -femit-bin="$out/$name.efi"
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
    --kernel|--mapping|--first) kernel=yes ;;
    '') kernel=no ;;
    *) exit 2 ;;
esac
disk="$tmp/disk.img"
truncate -s 64M "$disk"
mformat -i "$disk" ::
loader=::/EFI/srvros/0000000000000001/loader
mmd -i "$disk" ::/EFI ::/EFI/BOOT ::/EFI/srvros ::/EFI/srvros/0000000000000001 "$loader"
mcopy -i "$disk" "$out/launcher.efi" ::/EFI/BOOT/BOOTX64.EFI
mcopy -i "$disk" "$out/observer.efi" ::/EFI/BOOT/NATIVE.EFI
mcopy -i "$disk" "$out/vector.efi" "$loader/PROBOOT.EFI"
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
    cat >"$tmp/limine.conf" <<'CONF'
timeout: 0
serial: yes
/Pro EFI import
    protocol: limine
    path: boot():/EFI/srvros/0000000000000001/srvros.elf
    cmdline: srvros.storage=ram srvros.pro121-efi=synthetic srvros.workspace-volume=8adf57e0 srvros.pro121-return=once srvros.desktop-release=0000000000000001
CONF
    if [[ ${1:-} == --mapping && ${PRO121_VM_MODE_CHANGE:-} == 1 ]]; then
        # Only the throwaway VM config. The EFI observer never sets a mode.
        sed -i '/^    protocol: limine/a\    resolution: 1024x768' "$tmp/limine.conf"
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
    printf 'started\nforeign refused\n'
    if [[ ${1:-} == --mapping || ${1:-} == --first ]]; then printf 'survey\n'; fi
    printf 'survey\nsurvey\n'
    if [[ $kernel == yes ]]; then
        printf 'SrvrOS importer\nrecord matched\n'
        if [[ ${1:-} == --first ]]; then printf 'prewake table rejects=10 hardware=0\n'; fi
        if [[ $psr == yes ]]; then
            printf 'PSR inherited refused=4 writes=0\nPSR reservation active=1 recovery=1 stale=blocked hardware=0\nPSR port refusal and retry=5 hardware=0\nPSR RAM clean=1 events=21 faults=6 grants=0\n'
        fi
        if [[ $linear == yes ]]; then printf 'linear accepted=1 unchanged=1 grouped=0 rejects=5 hardware=0\n'; fi
        if [[ $compare == yes ]]; then printf 'classifiers accepted=2 unchanged=1 rejects=7 hardware=0\n'; fi
        if [[ $stream == yes ]]; then printf 'stream walks=6 points=5 enabled-empty=1 released=1 private_frames=0 hardware=0\n'; fi
        if [[ ${1:-} == --mapping || ${1:-} == --first ]]; then printf 'mapping rejects=5\n'; fi
        printf 'PRO121 kernel import synthetic=1 rejects=9 grants=0\nUSB receipt saved and unmounted\ndefault boot reached\n'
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
    if [[ ${1:-} == --mapping || ${1:-} == --first ]]; then
        cp "$tmp"/{boot,session-a,exit}.log "$tmp/first" "$out/"
        if [[ $readers != no ]]; then python3 tools/pro121_reader_report.py "$out" "$readers"; fi
        python3 tools/pro121_mapping_report.py "$out" --fixture
        PRO121_VM_DIRECTORY="$out" python3 tools/test_pro121_mapping_report.py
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
    run_guest 0
    printf 'SrvrOS importer\nPRO121 kernel import missing record refused grants=0\nUSB receipt saved and unmounted\n' | cmp - "$tmp/result"
    python3 tools/pro121_efi_disk.py refusal "$tmp"
    # No verified USB, no automatic reset. The debug exit is VM-only.
    extra=(-device VGA -device qemu-xhci,id=xhci)
    run_guest 33
    printf 'SrvrOS importer\nPRO121 kernel import missing record refused grants=0\nsave refused\n' | cmp - "$tmp/result"
fi
