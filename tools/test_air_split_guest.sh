#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
d=$(mktemp -d)
trap 'rm -rf "$d"' EXIT
cat >"$d/link.ld" <<'LD'
ENTRY(_start)
SECTIONS {
 . = 0x100000;
 .text : { *(.boot) *(.text*) }
 .rodata : { *(.rodata*) }
 . = ALIGN(4096);
 .data : { *(.data*) }
 .bss : { *(.bss*) }
 /DISCARD/ : { *(.eh_frame*) *(.comment*) }
}
LD
gcc -ffreestanding -fno-stack-protector -fno-pie -no-pie -nostdlib -mno-red-zone -mgeneral-regs-only \
    -O2 -ffunction-sections -fdata-sections -I kernel/include -I build/limine-protocol/include \
    -Wl,--build-id=none,--gc-sections,-T,"$d/link.ld" tools/test_air_split_guest.S tools/test_air_split_guest.c -o "$d/kernel"
objcopy -O elf32-i386 "$d/kernel" "$d/guest"
accel=tcg
cpu=max,phys-bits=39
if [[ ${1:-} == --kvm ]]; then accel=kvm; cpu=host; fi
status=0
timeout 25 qemu-system-x86_64 -machine q35,accel="$accel" -m 2432 -cpu "$cpu" -smp 1 \
    -nodefaults -display none -no-reboot -device isa-debug-exit,iobase=0xf4,iosize=4 -kernel "$d/guest" || status=$?
if [[ $status != 101 ]]; then echo "split guest failed ($status)" >&2; exit 1; fi
echo 'PASS Q35 warmed 512 translations, three page faults, 509 neighbors, rollback and success'
