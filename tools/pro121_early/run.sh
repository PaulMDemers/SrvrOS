#!/usr/bin/env bash
# From the SrvrOS root. No checkout changes and no unpinned network inputs.
set -euo pipefail
ulimit -c 0
echo "5521ef5c489d93c52158dd02bdfa466de769dc265173859b282ece4752933bc3  tools/fixtures/bcm43602-pro121-pci.tsv" | sha256sum -c -
broker=3acbd2133cc6bc5371a99a0adcc339c4141f23ef
desktop=38aeff887f480e76757f465a9f322dea9545fb2a
for rev in "$broker" "$desktop"; do
    if ! git cat-file -e "$rev^{commit}" 2>/dev/null; then
        echo "Missing $rev. Fetch the #681 and #672 commits with git fetch origin $broker $desktop" >&2
        exit 1
    fi
done
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
a=$tmp/broker
b=$tmp/desktop
mkdir "$a" "$b"
sources=(kernel/include kernel/src kernel/diagnostics shared/include)
git archive "$broker" "${sources[@]}" tools/pci_claim_fixture.h tools/dma_fixture.h | tar -x -C "$a"
git archive "$desktop" "${sources[@]}" "tools/pro121_*.h" tools/test_root_scope.inc tools/test_intel_bdw_desktop.c | tar -x -C "$b"
for header in display_access intel_bdw_bcs_port scanout_handoff; do
    cmp "$a/kernel/include/srvros/$header.h" "$b/kernel/include/srvros/$header.h"
done
flags=(-std=c11 -O2 -Wall -Wextra -Werror -ffunction-sections -fdata-sections
       -Ibuild/limine-protocol/include)
if [[ ${SANITIZE:-0} == 1 ]]; then
    flags+=(-g -O1 -fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer)
fi
"${HOST_CC:-cc}" "${flags[@]}" -DSRVROS_PRO121_DESKTOP_MODEL -Ikernel/include \
    tools/pro121_early/test_exposure.c kernel/src/drivers/intel_ggtt_window.c -o "$tmp/exposure"
"$tmp/exposure"
compile() {
    local tree=$1 src=$2 flag=$3
    "${HOST_CC:-cc}" "${flags[@]}" "-D$flag" -I"$tree/tools" -I"$tree/kernel/include" \
        -I"$tree/shared/include" -c "$src" -o "$tmp/$(basename "$src" .c).o"
}
for src in tools/pro121_early/test.c "$a/kernel/src/dma.c" "$a"/kernel/src/drivers/{intel_completion_audit,intel_gt_access}.c; do
    compile "$a" "$src" SRVROS_DMA_HOST_TEST
done
for src in tools/pro121_early/display.c kernel/src/drivers/intel_ggtt_window.c "$b"/kernel/src/{display_access,scanout_space,x86_cache}.c \
    "$b"/kernel/diagnostics/{intel_bdw_bcs_port,intel_bdw_primary_flip,intel_bdw_ggtt,intel_bdw_tlb,intel_ggtt_invalidate}.c; do
    compile "$b" "$src" SRVROS_PRO121_DESKTOP_MODEL
done
"${HOST_CC:-cc}" "${flags[@]}" "$tmp"/*.o -Wl,--gc-sections -o "$tmp/early"
python3 -IB tools/pro121_early/test_protection.py
python3 -IB tools/pro121_early/test_loader_boundary.py
bash tools/pro121_early/ssd_context.sh
python3 -IB tools/pro121_early/replay.py > "$tmp/input"
"$tmp/early" --handback < "$tmp/input"
"$tmp/early" < "$tmp/input"
