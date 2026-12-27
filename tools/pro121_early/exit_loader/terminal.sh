set -euo pipefail
p=$(realpath "${1:?supply an output directory}")
a=boot/pro121-handoff
z=build/tooling/zig/zig
mkdir -p "$p/images"
for mode in native clean failed; do
  args=()
  root=agent_exit
  if [ "$mode" != native ];then args=(-DTERMINAL_OVMF);root=agent_exit_vector;fi
  if [ "$mode" = failed ];then args+=(-DTERMINAL_BAD_KEY);fi
  "$z" build-exe -target x86_64-uefi -O ReleaseSmall -I kernel/include -I shared/include "${args[@]}" "$a/cpu_terminal.c" kernel/src/x86_cache.c --dep peer_root -Mroot="$a/$root.zig" -I kernel/include -Mpeer_root=boot/air-handoff/peer_root.zig -femit-bin="$p/images/$mode.inner"
  "$z" build-exe -target x86_64-uefi -O ReleaseSmall --dep payload -Mroot="$a/agent_origin.zig" -Mpayload="$p/images/$mode.inner" -femit-bin="$p/images/$mode.efi"
done
sha256sum "$p"/images/*
