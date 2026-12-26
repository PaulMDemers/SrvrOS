#!/usr/bin/env bash
# Run from the repository root. No hardware devices or installed boot payloads.
set -euo pipefail
ulimit -c 0
zig=${ZIG:-build/tooling/zig/zig}
src=tools/pro121_early
boot=boot/pro121-handoff
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
case "${1:-abi}" in
descriptors)
    expected='PASS EFI maps=2 root=NVS interrupt=conventional pages=256 gap=1 drift=rejected'
    "$zig" test "$src/vtd_map_test.zig" -O ReleaseSafe
    "$zig" build-exe -target x86_64-uefi -O ReleaseSmall "$src/vtd_map_sim.zig" -femit-bin="$tmp/mock.efi"
    ;;
integrated)
    expected='PASS legacy integration good=6 word_faults=330 identity_faults=71 platform_and_cleanup=22 controls=4'
    "$zig" test "$boot/legacy_integration_sim.zig" -O ReleaseSmall
    "$zig" build-exe -target x86_64-uefi -O ReleaseSmall "$boot/legacy_integration_sim.zig" -femit-bin="$tmp/mock.efi"
    ;;
abi)
    expected='PASS legacy CPU IO mock good=4 faults=330 missing=1 discovery=24 other_calls=0'
    flags=(-std=c11 -O2 -Wall -Wextra -Werror -c "$src/legacy_mock.c")
    modules=(--dep discovery --dep sampler -Mroot="$src/legacy_sim.zig"
             -Mdiscovery="$boot/cpu_io_discovery.zig" -Msampler="$boot/prelimine.zig")
    "$zig" test "$boot/cpu_io_discovery.zig"
    "$zig" test "$boot/prelimine.zig"
    "${HOST_CC:-cc}" "${flags[@]}" -o "$tmp/mock.o"
    "$zig" test "$tmp/mock.o" "${modules[@]}"

    # A separate C compiler/target exercises the same test in an EFI application.
    "$zig" cc -target x86_64-windows-gnu -ffreestanding -fno-stack-protector \
        "${flags[@]}" -o "$tmp/mock.obj"
    "$zig" build-exe -target x86_64-uefi -O ReleaseSmall "$tmp/mock.obj" \
        "${modules[@]}" -femit-bin="$tmp/mock.efi"
    ;;
*) echo 'Usage: legacy_sim.sh [abi|integrated|descriptors]' >&2; exit 1 ;;
esac
code=${OVMF_CODE:-/usr/share/OVMF/OVMF_CODE_4M.fd}
cp "${OVMF_VARS:-/usr/share/OVMF/OVMF_VARS_4M.fd}" "$tmp/vars"
disk="$tmp/fixture.img"
truncate -s 32M "$disk"
mformat -i "$disk" ::
mmd -i "$disk" ::EFI ::EFI/BOOT
mcopy -i "$disk" "$tmp/mock.efi" ::EFI/BOOT/BOOTX64.EFI
accel=tcg
if [[ -r /dev/kvm && -w /dev/kvm ]]; then accel=kvm; fi
accel=${ACCEL:-$accel}
case "$accel" in
    kvm) cpu=host ;;
    tcg) cpu=max ;;
    *) echo 'Use ACCEL=kvm or ACCEL=tcg' >&2; exit 1 ;;
esac
echo "Disposable Q35, accelerator $accel"
rc=0
timeout 90 qemu-system-x86_64 -machine q35 -accel "$accel" -cpu "$cpu" -m 512 \
    -no-user-config -nodefaults -no-reboot -nic none -monitor none -display none \
    -serial "file:$tmp/serial" -debugcon "file:$tmp/debug" \
    -device isa-debug-exit,iobase=0xf4,iosize=4 \
    -drive "if=pflash,format=raw,readonly=on,file=$code" \
    -drive "if=pflash,format=raw,file=$tmp/vars" \
    -drive "if=virtio,format=raw,snapshot=on,file=$disk" || rc=$?
cat "$tmp/debug"
if [[ "$rc" != 33 ]] || ! cmp -s "$tmp/debug" <(echo "$expected"); then
    tail -c 1024 "$tmp/serial" >&2
    echo "Unexpected QEMU result $rc" >&2
    exit 1
fi
