#!/usr/bin/env bash
# From the SrvrOS root. Host tests and standalone images only. No staging.
set -euo pipefail
umask 077
zig=${ZIG:-build/tooling/zig/zig}
src=boot/pro121-handoff
out=$(mktemp -d build/pro121-policy.XXXXXXXX)
echo "Policy images in $out"
peer=(-I kernel/include -Mpeer_root=boot/air-handoff/peer_root.zig)
"$zig" test -O ReleaseSmall --dep peer_root -Mroot="$src/pci_policy.zig" "${peer[@]}"
efi=(build-exe -target x86_64-uefi)
"$zig" "${efi[@]}" -O ReleaseSmall --dep peer_root -Mroot="$src/agent_policy.zig" \
    "${peer[@]}" -femit-bin="$out/native.inner"
for mode in native clean drift; do
    if [[ $mode != native ]]; then
        drift=false
        if [[ $mode == drift ]]; then drift=true; fi
        echo "pub const drift = $drift;" >"$out/$mode.zig"
        "$zig" "${efi[@]}" -O ReleaseFast --dep peer_root --dep profile \
            -Mroot="$src/agent_policy_vector.zig" "${peer[@]}" \
            -Mprofile="$out/$mode.zig" -femit-bin="$out/$mode.inner"
    fi
    "$zig" "${efi[@]}" -O ReleaseSmall --dep payload -Mroot="$src/agent_origin.zig" \
        -Mpayload="$out/$mode.inner" -femit-bin="$out/$mode.efi"
done
sha256sum "$out"/*.efi
