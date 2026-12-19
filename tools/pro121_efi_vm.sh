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
for name in observer vector child launcher; do
    "$zig" build-exe -target x86_64-uefi -O ReleaseSmall "$src/$name.zig" -femit-bin="$out/$name.efi"
done
disk="$tmp/disk.img"
truncate -s 32M "$disk"
mformat -i "$disk" ::
loader=::/EFI/srvros/0000000000000001/loader
mmd -i "$disk" ::/EFI ::/EFI/BOOT ::/EFI/srvros ::/EFI/srvros/0000000000000001 "$loader"
mcopy -i "$disk" "$out/launcher.efi" ::/EFI/BOOT/BOOTX64.EFI
mcopy -i "$disk" "$out/observer.efi" ::/EFI/BOOT/NATIVE.EFI
mcopy -i "$disk" "$out/vector.efi" "$loader/PROBOOT.EFI"
mcopy -i "$disk" "$out/child.efi" "$loader/BOOTX64.EFI"
cp "$ovmf/OVMF_VARS_4M.fd" "$tmp/vars"
accel=(-accel tcg)
if [[ -r /dev/kvm && -w /dev/kvm ]]; then
    accel=(-accel kvm -cpu host)
fi
status=0
timeout 360 qemu-system-x86_64 -serial file:"$tmp/serial" -machine q35 "${accel[@]}" -m 256M -nodefaults -display none -nic none -no-reboot \
    -drive if=pflash,format=raw,readonly=on,file="$ovmf/OVMF_CODE_4M.fd" \
    -drive if=pflash,format=raw,file="$tmp/vars" \
    -drive if=virtio,format=raw,snapshot=on,file="$disk" \
    -device isa-debug-exit,iobase=0xf4,iosize=4 -debugcon file:"$tmp/result" || status=$?
cat "$tmp/result"
if test "$status" != 33; then tail -c 2400 "$tmp/serial"; fi
test "$status" = 33
{
    printf 'started\nforeign refused\n'
    printf 'survey\nsurvey\n'
    printf 'child\nexit\nsurvey\nPRO121 EFI exit verified synthetic=1 grants=0\n'
} | cmp - "$tmp/result"
