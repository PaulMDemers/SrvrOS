#!/usr/bin/env bash
# Run at the repository root. Optional argument is a local paired trial archive.
set -euo pipefail
ulimit -c 0
dir=tools/pro121_early
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
flags=(-O2 -std=c11 -Wall -Wextra -Werror -Ikernel/include -Ishared/include -Ibuild/limine-protocol/include)
if [[ ${SANITIZE:-0} == 1 ]]; then
    flags+=(-O1 -g -fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer)
fi
"${HOST_CC:-cc}" "${flags[@]}" "$dir/ssd_context_fixture.c" kernel/diagnostics/intel_peer_dma_tables.c -o "$tmp/emit"
for shape in ssd peer identity; do
    "$tmp/emit" "$shape" > "$tmp/$shape"
done
"${HOST_CC:-cc}" "${flags[@]}" "$dir/ssd_context_pmm.c" -o "$tmp/pmm"
for shape in ssd peer identity; do
    for mode in held reclaimable metadata gap; do
        "$tmp/pmm" "$mode" < "$tmp/$shape"
    done
done
echo "PASS 12 simulated PMM boots, root and interrupt metadata collisions detected" >&2
for page in {1..10}; do
    "$tmp/pmm" child-reclaimable "$page" < "$tmp/peer"
    "$tmp/pmm" child-usable "$page" < "$tmp/peer"
done
echo "PASS 20 PMM boots, ten single-child reclaimable and usable pairs" >&2
python3 -IB "$dir/test_ssd_context.py" "$tmp"
python3 -IB "$dir/reserve/test_hold.py" "$tmp"
python3 -IB "$dir/ssd_context.py" "$tmp" "$@"
