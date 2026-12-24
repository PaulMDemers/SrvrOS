#!/usr/bin/env bash
# Single-vCPU synthetic Home test. Guest storage is disposable.
set -euo pipefail
dir=build/pro121-home-vm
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
/Pro Home scanline fixture
    protocol: limine
    path: boot():/srvros.elf
CONF
mcopy -i "$disk" "$tmp/limine.conf" "$dir/srvros.elf" ::/
accel=(-accel tcg -cpu max)
if [[ -r /dev/kvm && -w /dev/kvm ]]; then accel=(-accel kvm -cpu host); fi
cp "$ovmf/OVMF_VARS_4M.fd" "$tmp/vars"
status=0
timeout 120 qemu-system-x86_64 -machine q35 "${accel[@]}" -smp 1 -m 512M \
    -nodefaults -device VGA -display none -nic none -no-reboot \
    -drive if=pflash,format=raw,readonly=on,file="$ovmf/OVMF_CODE_4M.fd" \
    -drive if=pflash,format=raw,file="$tmp/vars" \
    -drive if=virtio,format=raw,snapshot=on,file="$disk" \
    -device isa-debug-exit,iobase=0xf4,iosize=4 \
    -serial file:"$tmp/serial" -debugcon file:"$tmp/result" || status=$?
cat "$tmp/result"
if [[ $status != 33 ]] || ! grep -Fxq 'PASS Pro Home 1646 phases, shared wait, retries, faults and cleanup' "$tmp/result"; then
    echo "unexpected VM exit $status" >&2
    tail -c 800 "$tmp/serial" >&2
    exit 1
fi
