#!/usr/bin/env bash
set -euo pipefail
dir=build/pro121-window
if [[ ${1:-} == --home-scan ]]; then dir=build/pro121-home-vm; fi
machine=q35
if [[ ${1:-} == --pat ]]; then dir=build/pro121-pat-vm; fi
if [[ ${1:-} == --held ]]; then dir=build/pro121-held-vm; fi
if [[ ${1:-} == --publish ]]; then dir=build/pro121-publish-vm; fi
if [[ ${1:-} == --select ]]; then dir=build/pro121-select-vm; fi
if [[ ${1:-} == --balance ]]; then dir=build/pro121-balance-vm; fi
if [[ ${1:-} == --paths ]]; then dir=build/pro121-paths-vm; fi
if [[ ${1:-} == --hybrid ]]; then dir=build/pro121-hybrid-vm; fi
# Bound the VM process separately for the longer 1,272-update RAM fixture.
guest_limit=120
if [[ ${1:-} == --damage ]]; then dir=build/pro121-damage-vm; guest_limit=360; fi
if [[ ${1:-} == --shapes ]]; then dir=build/pro121-shapes-vm; guest_limit=600; fi
memory=512M
pair=0
if [[ ${1:-} == --pair || ${1:-} == --pair-ipi ]]; then
    pair=1
    dir=build/pro121-pair-vm
    if [[ $1 == --pair-ipi ]]; then dir=build/pro121-pair-ipi; fi
    machine=q35,max-ram-below-4g=1G
    memory=2560M
fi
if [[ ${1:-} == --combined ]]; then dir=build/pro121-combined; fi
if [[ ${1:-} == --schedule ]]; then dir=build/pro121-schedule; fi
if [[ ${1:-} == --smp ]]; then dir=build/pro121-smp; fi
if [[ ${1:-} == --ipi ]]; then dir=build/pro121-ipi; fi
if [[ ${1:-} == --active ]]; then dir=build/pro121-active; fi
ipi=0
if [[ $dir == build/pro121-ipi || $dir == build/pro121-active || $dir == build/pro121-pair-ipi ]]; then ipi=1; fi
multi=0
if [[ $dir == build/pro121-smp || $ipi == 1 ]]; then multi=1; fi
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
/Pro window
    protocol: limine
    path: boot():/srvros.elf
CONF
mcopy -i "$disk" "$tmp/limine.conf" "$dir/srvros.elf" ::/
python3 - "$tmp/table" <<'PY'
import struct, sys
with open(sys.argv[1], 'wb') as f:
    for page in range(16383):
        f.write(struct.pack('<Q', 0x90001001 + 4096 * page))
    f.write(struct.pack('<Q', 0x90001001) * (1048576 - 16383))
PY
accel=(-accel tcg -cpu max)
if [[ -r /dev/kvm && -w /dev/kvm ]]; then accel=(-accel kvm -cpu host); fi
trial() {
    local cpus=$1 expected=$2 marker=$3 status=0
    cp "$ovmf/OVMF_VARS_4M.fd" "$tmp/vars"
    cp "$tmp/table" "$tmp/ggtt"
    timeout "$guest_limit" qemu-system-x86_64 -machine "$machine" "${accel[@]}" -smp "$cpus" -m "$memory" \
        -nodefaults -device VGA -display none -nic none -no-reboot \
        -drive if=pflash,format=raw,readonly=on,file="$ovmf/OVMF_CODE_4M.fd" \
        -drive if=pflash,format=raw,file="$tmp/vars" \
        -drive if=virtio,format=raw,snapshot=on,file="$disk" \
        -object memory-backend-file,id=table,size=8M,mem-path="$tmp/ggtt",share=on \
        -device ivshmem-plain,memdev=table,addr=05.0 \
        -device isa-debug-exit,iobase=0xf4,iosize=4 \
        -serial file:"$tmp/serial" -debugcon file:"$tmp/result" || status=$?
    cat "$tmp/result"
    cmp "$tmp/table" "$tmp/ggtt"
    if [[ $status != "$expected" ]] || ! grep -Fxq "$marker" "$tmp/result"; then
        echo "unexpected VM exit $status" >&2
        tail -c 800 "$tmp/serial" >&2
        exit 1
    fi
    if [[ $pair == 1 && $marker != 'REFUSED cpu count' ]]; then
        if [[ $multi == 1 ]]; then
            grep -Fxq 'PASS CPU1 joined kernel root' "$tmp/result"
            for slot in A B; do
                grep -Eq "^OBSERVED CPU1 $slot (stale read|early eviction) before shootdown$" "$tmp/result"
            done
            if [[ $marker == *'pair and tables retained' || $marker == 'REFUSED incomplete '* ]]; then
                ! grep -Eq 'CPU1 verified reuse|PMM baseline restored|PASS 8320 refills' "$tmp/result" || exit 1
            fi
            if [[ $marker == 'REFUSED missing pair IPI,'* || $marker == 'REFUSED missing removal acknowledgement,'* ]]; then
                ! grep -Eq 'PASS CPU1 8320 invalidations|PASS 4096 read-only' "$tmp/result" || exit 1
                return
            fi
            if [[ $marker != 'REFUSED incomplete removal,'* ]]; then
                grep -Fxq 'PASS CPU1 8320 invalidations, absent reads and writes' "$tmp/result"
                grep -Fxq 'PASS CPU1 8320 fault pairs repeated after both GGTT sweeps' "$tmp/result"
            fi
            if [[ $marker == *'pair and tables retained' ]]; then
                ! grep -q 'PASS 6 pair barriers' "$tmp/result" || exit 1
                return
            fi
        fi
        grep -Fxq 'PASS shared 1 GiB leaf split, 6 high runs, 19 table frames' "$tmp/result"
        if [[ $marker == 'REFUSED incomplete '* ]]; then
            ! grep -q 'PASS 8320 refills\|PMM baseline restored' "$tmp/result" || exit 1
            if [[ $marker == 'REFUSED incomplete removal,'* ]]; then
                ! grep -q 'PASS 4096 read-only' "$tmp/result" || exit 1
                return
            fi
        fi
        grep -Fxq 'PASS 8320 absent reads and 8320 absent writes, 12 neighbors intact' "$tmp/result"
        grep -Fxq 'PASS 4096 read-only GGTT visits with both buffers absent, write and revocation faults verified' "$tmp/result"
        if [[ $marker == 'REFUSED incomplete restoration,'* ]]; then return; fi
        grep -Fxq 'PASS 8320 refills, 1 GiB leaf restored, all private and neighbor bytes verified' "$tmp/result"
        grep -Fxq 'PASS pair and split-table PMM baseline restored' "$tmp/result"
    fi
    if [[ $dir == build/pro121-active && $marker == 'REFUSED corrupt '* ]]; then
        grep -Fxq 'PASS CPU1 joined kernel root' "$tmp/result"
        ! grep -q 'PASS published request' "$tmp/result" || exit 1
        return
    fi
    if [[ $dir == build/pro121-active && $cpus == 2 ]]; then
        local rounds=2
        if [[ $marker == 'REFUSED recovery drift, replacement and root retained' ]]; then
            grep -Fxq 'PASS CPU1 4099 reads and 4099 invalidation faults, delayed guard close refused' "$tmp/result"
            ! grep -q 'PASS four writer' "$tmp/result" || exit 1
            return
        fi
        if [[ $marker == 'REFUSED missing '* || $marker == 'REFUSED stalled '* ]]; then rounds=1; fi
        [[ $(grep -Fxc 'PASS 12 allocation rounds, 12 injected failures, 5 allocation/publication IPIs, frame baseline restored' "$tmp/result") == "$rounds" ]]
        [[ $(grep -Fxc 'PASS four writer preemptions, cancellation, rollback and replacement retry' "$tmp/result") == "$rounds" ]]
        if [[ $marker == 'REFUSED stalled writer, root retained' ]]; then
            grep -Fxq 'PASS CPU1 4099 reads and 4099 invalidation faults, delayed guard close refused' "$tmp/result"
            ! grep -q 'PASS 64 competing' "$tmp/result" || exit 1
            return
        fi
        [[ $(grep -Fxc 'PASS 64 competing maps, stale retry, protection, removal and writer drain' "$tmp/result") == "$rounds" ]]
    fi
    if [[ $multi == 1 && $cpus == 2 ]]; then
        if [[ $ipi == 1 ]]; then
            grep -Fxq 'PASS published request stayed pending without IPI' "$tmp/result"
            if [[ $marker != 'REFUSED missing '* ]]; then
                if [[ $dir == build/pro121-active ]]; then
                    grep -Fxq 'PASS 4103/4102 CPU1 workloads, GPR and FX state, two post-return teardown refusals' "$tmp/result"
                    grep -Fxq 'PASS 8205 channel IPIs plus 18 writer IPIs, EOI and interrupt returns verified' "$tmp/result"
                elif [[ $pair == 1 ]]; then
                    grep -Fxq 'PASS 6 pair barriers, pre-flush and post-IRET delays, stale and duplicate replies refused' "$tmp/result"
                    grep -Fxq 'PASS CPU1 verified reuse of 8320 private, 12 neighbor and 19 table frames' "$tmp/result"
                    grep -Fxq 'PASS both CPUs restored initial high mapping state' "$tmp/result"
                    grep -Fxq 'PASS 8213 IPIs, EOI and interrupt returns before acknowledgement' "$tmp/result"
                else
                    grep -Fxq 'PASS 8205 IPIs, EOI and interrupt returns before acknowledgement' "$tmp/result"
                fi
            fi
        fi
        grep -Fxq 'PASS CPU1 4099 reads and 4099 invalidation faults, delayed guard close refused' "$tmp/result"
        if [[ $marker == 'REFUSED missing '* ]]; then
            ! grep -q 'PASS 2 remote roots' "$tmp/result" || exit 1
            return
        fi
        grep -Fxq 'PASS CPU1 flushed detached branch before reclamation' "$tmp/result"
        grep -Fxq 'PASS private and shared TLB invalidation, delayed reuse, duplicate and stale delivery refused' "$tmp/result"
        grep -Fxq 'PASS 2 remote roots, delayed invalidation and departure, teardown and frame recovery' "$tmp/result"
    fi
    if [[ $dir == build/pro121-combined && $cpus == 2 ]]; then
        grep -Fxq 'PASS CPU1 local quantum, independent queues, CPU0 tick and identity preserved' "$tmp/result"
        [[ $(grep -Fxc 'PASS 16 competing claims during pending process teardown' "$tmp/result") == 2 ]]
        [[ $(grep -Fxc 'PASS guarded CPU1 refusal with two waiters, 5 remote flushes before process frame reuse' "$tmp/result") == 2 ]]
        grep -Fxq 'PASS 10 borrowed-root preemptions, 6 commits, 4 cancellations and replacement flushes' "$tmp/result"
        grep -Fxq 'PASS 10 process removals overlapped private table construction, 67 CPU1 IPIs' "$tmp/result"
        grep -Fxq 'PASS CPU1 flushed detached APIC branch before table reuse' "$tmp/result"
        grep -Fxq 'PASS CPU1 switched back, worker stack released, frame baseline restored' "$tmp/result"
    fi
    if [[ ( $dir == build/pro121-schedule && $cpus == 1 ) || ( $dir == build/pro121-combined && $cpus == 2 ) ]]; then
        [[ $(grep -Fxc "PASS syscall_dispatch, 2 queued waiters, 4 LAPIC interrupts, user and exit preempted" "$tmp/result") == 2 ]]
        [[ $(grep -Fxc "PASS SYS_THREAD_CREATE, IDT and IRQ dispatch, 4 tick and EOI checks" "$tmp/result") == 2 ]]
        for action in exit cancellation; do
            grep -Fxq "PASS ring3 $action, blocked futex, rollback and deferred reap" "$tmp/result"
        done
        grep -Fxq "PASS pinned leaf retained through process release, drain blocked new pins and recovered frames" "$tmp/result"
        grep -Fxq "PASS scoped CR3 suspension, nested refusal, drain and cancelled stack pin recovery" "$tmp/result"
        grep -Fxq "PASS stale binding and resume generations refused before scheduler commit" "$tmp/result"
        grep -Fxq "PASS 2 process lifetimes, 10 pages, guarded retry, futex and heap cleanup" "$tmp/result"
        grep -Fxq "PASS 20 switches, 4 injected quanta, 2 kernel CR3 resumptions, 2 lifetimes, stale ID refused" "$tmp/result"
    fi
}
if [[ $dir == build/pro121-home-vm ]]; then
    trial 1 33 'PASS Pro Home 1646 phases, shared wait, retries, faults and cleanup'
    exit 0
fi
if [[ $dir == build/pro121-pat-vm ]]; then
    recipe=$(PYTHONPATH=tools python3 -c "import hardware_boot as b; print(b.limine_config('0123456789abcdef',b.PRO121_PAT_VERSION).split('cmdline: ')[1].splitlines()[0])")
    for cut in 0016 0017 0416 0717 0816 1017 1116 1317 1416 1617; do
        cp "$tmp/limine.conf" "$tmp/cut.conf"
        printf '    cmdline: %s %s\n' "$cut" "$recipe" >>"$tmp/cut.conf"
        mcopy -o -i "$disk" "$tmp/cut.conf" ::/limine.conf
        echo "PAT adapter case $cut"
        if [[ $cut == 00* ]]; then
            trial 1 33 'PASS 8 read-only PAT loads, wake cleanup verified'
        else
            trial 1 37 'REFUSED PAT observation, wake cleanup verified'
        fi
    done
    exit 0
fi
if [[ $dir == build/pro121-shapes-vm || $dir == build/pro121-damage-vm || $dir == build/pro121-select-vm || $dir == build/pro121-balance-vm || $dir == build/pro121-paths-vm || $dir == build/pro121-hybrid-vm ]]; then
    cuts=(0 1 2 3 4 5 6 7 8 9)
    if [[ $dir == build/pro121-paths-vm ]]; then cuts+=(a b); fi
    if [[ $dir == build/pro121-hybrid-vm || $dir == build/pro121-damage-vm || $dir == build/pro121-shapes-vm ]]; then cuts+=(a b c); fi
    for cut in "${cuts[@]}"; do
        sed "/path:/a\    cmdline: $cut" "$tmp/limine.conf" >"$tmp/cut.conf"
        mcopy -o -i "$disk" "$tmp/cut.conf" ::/limine.conf
        echo "selective case $cut"
        if [[ $cut == 0 && $dir == build/pro121-shapes-vm ]]; then
            trial 1 33 'PASS 2234 reversed and matched updates, six returns'
        elif [[ $cut == 0 && $dir == build/pro121-damage-vm ]]; then
            trial 1 33 'PASS 1272 damage updates, two policies, six returns'
        elif [[ $cut == 0 && $dir == build/pro121-hybrid-vm ]]; then
            trial 1 33 'PASS 378 paired updates, six hybrid transitions, six returns'
        elif [[ $cut == 0 && $dir == build/pro121-paths-vm ]]; then
            trial 1 33 'PASS 378 complete updates, both slots, six returns'
        elif [[ $cut == 0 && $dir == build/pro121-balance-vm ]]; then
            trial 1 33 'PASS 378 alternating updates, both slots, six returns'
        elif [[ $cut == 0 ]]; then
            trial 1 33 'PASS selective and tile flushes, both slots, six returns'
        else
            trial 1 37 'REFUSED selective publication, both buffers retained'
        fi
    done
    exit 0
fi
if [[ $dir == build/pro121-publish-vm ]]; then
    for cut in 0 1 2 3 4 5 6 7 8 9; do
        sed "/path:/a\    cmdline: $cut" "$tmp/limine.conf" >"$tmp/cut.conf"
        mcopy -o -i "$disk" "$tmp/cut.conf" ::/limine.conf
        echo "publication case $cut"
        if [[ $cut == 0 ]]; then
            trial 1 33 'PASS two CPU patterns, simulated consumer, 8320 shadow restores, six returns'
        else
            trial 1 37 'REFUSED publication, both buffers retained'
        fi
    done
    exit 0
fi
if [[ $dir == build/pro121-held-vm ]]; then
    for cut in 0 1 2 3 4 5 6 7 8 9; do
        sed "/path:/a\    cmdline: $cut" "$tmp/limine.conf" >"$tmp/cut.conf"
        mcopy -o -i "$disk" "$tmp/cut.conf" ::/limine.conf
        echo "held survey case $cut"
        if [[ $cut == 0 ]]; then
            trial 1 33 'PASS five held points, three cache samples, 8320 shadow restores, six returns'
        else
            trial 1 37 'REFUSED incomplete reader evidence, both buffers retained'
        fi
    done
    exit 0
fi
cpus=1
refuse=2
if [[ $multi == 1 || $dir == build/pro121-combined ]]; then cpus=2; refuse=1; fi
trial "$cpus" 33 'PASS 2x2048 pages, 4099 revocations, cleanup, grants=0'
trial "$refuse" 37 'REFUSED cpu count'
if [[ $pair == 1 ]]; then
    for action in removal restoration; do
        cut=1
        if [[ $action == restoration ]]; then cut=2; fi
        sed "/path:/a\    cmdline: $cut" "$tmp/limine.conf" >"$tmp/cut.conf"
        mcopy -o -i "$disk" "$tmp/cut.conf" ::/limine.conf
        trial "$cpus" 37 "REFUSED incomplete $action, pair retained"
    done
    if [[ $multi == 1 ]]; then
        cut=3
        for action in 'missing pair IPI' 'missing merge acknowledgement' 'stale merge generation' 'missing removal acknowledgement'; do
            sed "/path:/a\    cmdline: $cut" "$tmp/limine.conf" >"$tmp/cut.conf"
            mcopy -o -i "$disk" "$tmp/cut.conf" ::/limine.conf
            trial 2 37 "REFUSED $action, pair and tables retained"
            cut=$((cut+1))
        done
    fi
    mcopy -o -i "$disk" "$tmp/limine.conf" ::/limine.conf
fi
# Valid address and alias count, different flags in the very last PTE.
printf '\003' | dd of="$tmp/table" bs=1 seek=8388600 conv=notrunc status=none
trial "$cpus" 37 'REFUSED digest after cleanup'

if [[ $multi == 1 && $pair == 0 ]]; then
    printf '\001' | dd of="$tmp/table" bs=1 seek=8388600 conv=notrunc status=none
    if [[ $dir == build/pro121-active ]]; then
        sed '/path:/a\    cmdline: writer-drift' "$tmp/limine.conf" >"$tmp/drift.conf"
        mcopy -o -i "$disk" "$tmp/drift.conf" ::/limine.conf
        trial 2 37 'REFUSED recovery drift, replacement and root retained'
        sed '/path:/a\    cmdline: lost-writer' "$tmp/limine.conf" >"$tmp/stalled.conf"
        mcopy -o -i "$disk" "$tmp/stalled.conf" ::/limine.conf
        trial 2 37 'REFUSED stalled writer, root retained'
        for reg in R10 XMM15; do
            profile=bad-r10
            if [[ $reg == XMM15 ]]; then profile=bad-xmm; fi
            sed "/path:/a\    cmdline: $profile" "$tmp/limine.conf" >"$tmp/bad.conf"
            mcopy -o -i "$disk" "$tmp/bad.conf" ::/limine.conf
            trial 2 37 "REFUSED corrupt $reg before acknowledgement"
        done
    fi
    if [[ $ipi == 1 ]]; then
        sed '/path:/a\    cmdline: lost-ipi' "$tmp/limine.conf" >"$tmp/drop.conf"
        mcopy -o -i "$disk" "$tmp/drop.conf" ::/limine.conf
        trial 2 37 'REFUSED missing invalidation IPI, root retained'
    fi
    printf '    cmdline: lost-ack\n' >>"$tmp/limine.conf"
    mcopy -o -i "$disk" "$tmp/limine.conf" ::/
    trial 2 37 'REFUSED missing departure ack, root retained'
fi
