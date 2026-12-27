#!/usr/bin/env bash
# Run from the repository root. Disposable host and KVM test only.
set -euo pipefail
d=$(mktemp -d build/pro121-cpumap.XXXXXXXX)
mkdir "$d/images"
echo "$d"
cc -std=c11 -O2 -Wall -Wextra -Werror -fsanitize=undefined,address -I kernel/include boot/pro121-handoff/cpu_mapping_test.c kernel/src/x86_cache.c -o "$d/test-mapping"
"$d/test-mapping"
cc -std=c11 -O2 -Wall -Wextra -Werror -fsanitize=undefined,address -I kernel/include boot/pro121-handoff/cpu_alias_test.c kernel/src/x86_cache.c -o "$d/test-alias"
"$d/test-alias"
z=build/tooling/zig/zig
a=boot/pro121-handoff
$z build-exe -target x86_64-uefi -O ReleaseSmall -I kernel/include "$a/cpu_mapping_vm.c" kernel/src/x86_cache.c -Mroot="$a/cpu_mapping_vm.zig" -femit-bin="$d/images/post.efi"
t=$(mktemp -d "$d/post-XXXXXXXX")
echo "$t"
truncate -s 32M "$t/esp"
mformat -i "$t/esp" ::
mmd -i "$t/esp" ::EFI ::EFI/BOOT
mcopy -i "$t/esp" "$d/images/post.efi" ::EFI/BOOT/BOOTX64.EFI
cp /usr/share/OVMF/OVMF_VARS_4M.fd "$t/vars"
status=0
timeout 45 qemu-system-x86_64 -no-reboot -accel kvm -cpu host -machine q35 -m 512 -nodefaults -device VGA -display none -nic none -debugcon "file:$t/changes" -serial "file:$t/serial" -device isa-debug-exit,iobase=0xf4,iosize=4 -drive if=pflash,format=raw,readonly=on,file=/usr/share/OVMF/OVMF_CODE_4M.fd -drive if=pflash,format=raw,file="$t/vars" -drive if=virtio,file="$t/esp",format=raw || status=$?
echo "result $status"
python3 - "$status" "$t/changes" <<'PYEOF'
from pathlib import Path
import sys
status = int(sys.argv[1])
values = [int(s, 16) for s in Path(sys.argv[2]).read_text().split()]
count, before, after, changed_target, ha, hb = values[-6:]
assert before == after and before and not changed_target
assert len(values) == 4 * count + 6 and count <= 128
assert (status, count != 0, ha != hb) in [(67,False,False),(19,True,True)]
pages = set()
for i in range(count):
    table, slot, a, b = values[4*i:4*i+4]
    page = a & 0xffffffffff000
    assert table % 4096 == 0 and slot < 512 and a & 1
    assert page < (512 << 20) and (a ^ b) & ~0x60 in (2, 1 << 63, (1 << 63) | 2)
    assert page not in pages
    pages.add(page)
if count:
    print("Full continuity REFUSED",count,"permission changes",hex(min(pages)),hex(max(pages)))
print("PASS KVM post-exit remeasurement, same remapper mapping summary. No grant.")
PYEOF
