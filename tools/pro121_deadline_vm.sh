#!/usr/bin/env bash
set -euo pipefail
dir=build/pro121-deadline
check=tools/pro121_deadline_result.py
if [[ ${1:-} == --early ]]; then dir=build/pro121-early; check=tools/pro121_early_result.py; fi
if [[ ${1:-} == --second ]]; then dir=build/pro121-second; check=tools/pro121_second_result.py; fi
if [[ ${1:-} == --recovery ]]; then dir=build/pro121-recovery; check=tools/pro121_recovery_result.py; fi
if [[ ${1:-} == --frame-stream ]]; then dir=build/pro121-frame-stream; check=tools/pro121_frame_stream_result.py; fi
machine=q35
trace=()
if [[ ${1:-} == --transit || ${1:-} == --vectors ]]; then
    dir=build/pro121-transit
    check=tools/pro121_transit_result.py
    if [[ $1 == --vectors ]]; then dir=build/pro121-vectors; check=tools/pro121_vectors_result.py; fi
    machine=q35,kernel-irqchip=split
    trace=(-trace enable=ioapic_set_irq -trace enable=hpet_ram_write -trace file="$dir/on.trace")
fi
tmp=$(mktemp -d "$dir/trial.XXXXXXXX")
trap 'rm -rf -- "$tmp"' EXIT
ovmf=${OVMF_DIR:-/usr/share/OVMF}
disk=$tmp/guest.img
truncate -s 64M "$disk"
mformat -i "$disk" ::
mmd -i "$disk" ::/EFI ::/EFI/BOOT
mcopy -i "$disk" build/limine-binary/BOOTX64.EFI ::/EFI/BOOT/BOOTX64.EFI
cat >"$tmp/limine.conf" <<'CONF'
timeout: 0
serial: yes
/Pro VM deadlines
    protocol: limine
    path: boot():/srvros.elf
CONF
mcopy -i "$disk" "$tmp/limine.conf" "$dir/srvros.elf" ::/
trial() {
    local mode=$1 expected=$2 status=0
    cp "$ovmf/OVMF_VARS_4M.fd" "$tmp/vars"
    timeout 60 qemu-system-x86_64 "${trace[@]}" -machine "$machine,hpet=$mode" -accel kvm -cpu host -smp 1 -m 512M \
        -nodefaults -device VGA -display none -nic none -no-reboot \
        -drive if=pflash,format=raw,readonly=on,file="$ovmf/OVMF_CODE_4M.fd" \
        -drive if=pflash,format=raw,file="$tmp/vars" \
        -drive if=virtio,format=raw,snapshot=on,file="$disk" \
        -device isa-debug-exit,iobase=0xf4,iosize=4 \
        -serial file:"$dir/$mode.serial" -debugcon file:"$dir/$mode.result" || status=$?
    if [[ $status != "$expected" ]]; then
        tail -c 800 "$dir/$mode.serial" >&2
        tail -4 "$dir/$mode.result" >&2
        exit 1
    fi
}
trial on 3
python3 "$check" "$dir/on.result"
trace=()
trial off 7
grep -Fx 'REFUSED absent HPET' "$dir/off.result"
