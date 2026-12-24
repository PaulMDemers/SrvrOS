"""Ensure the simulation stays separate from the normal Broadwell validator."""
from pathlib import Path
import shlex
import subprocess
import sys
import tempfile

root = Path(__file__).resolve().parents[1]
cc = shlex.split(sys.argv[1] if len(sys.argv)>1 else 'cc')
flags = cc + ['-std=c11','-Wall','-Werror','-Ikernel/include','-Ishared/include',
              '-Ibuild/limine-protocol/include']
model = '-DSRVROS_PRO121_DESKTOP_MODEL'
# Probe the real input validator in its own translation unit. Check both the
# positive and negative case so a malformed fixture cannot mask a widened gate.
probe = r"""
#include "kernel/diagnostics/intel_bdw_primary_flip.c"
#include <assert.h>
int main(void) {
    int owner,provider,lifetime,from,to;
    struct bdw_flip_source s={.object=&s,.binding={
        .owner=&owner,.provider=&provider,.lifetime=&lifetime,
        .from_mapping=&from,.to_mapping=&to,.root=4096,.epoch=1,.sequence=1,
        .admitted_at=1,.ggtt_address_bytes=1ull<<32,.to_gpu=0x20000000,
        .mapped_bytes=4128*4096,.vendor=0x8086,.device=0x162b,
        .source_size=0x09ff063f,.control=0x98000400,.stride=10240}};
#ifdef SRVROS_PRO121_DESKTOP_MODEL
    assert(valid(&s));
    s.binding.mapped_bytes=4160*4096;
    assert(!valid(&s));
    s.binding.from_gpu=0x22000000;
    assert(valid(&s));
    s.binding.mapped_bytes=4128*4096;
    assert(!valid(&s));
    s.binding.mapped_bytes=4160*4096;
    s.binding.device=0x1626;
    assert(!valid(&s));
#else
    assert(!valid(&s));
    s.binding.device=0x1626;
    s.binding.source_size=(1439u<<16)|899;
    s.binding.stride=6144;
    assert(valid(&s));
#endif
}
"""
with tempfile.TemporaryDirectory() as temp:
    exe = Path(temp)/'profile'
    for args in ([],[model]):
        subprocess.run(flags+args+['-x','c','-','-o',exe],input=probe,text=True,cwd=root,check=True)
        subprocess.run([exe],check=True)
    for src in ['kernel/diagnostics/intel_bdw_primary_flip.c','tools/test_intel_bdw_desktop.c']:
        result = subprocess.run(flags+[model,'-ffreestanding','-fsyntax-only',src],
                                cwd=root,capture_output=True,text=True)
        if not result.returncode or 'Pro rotation is restricted' not in result.stderr:
            raise SystemExit(f'Expected host-only refusal for {src}: {result.stderr}')
        if src.startswith('tools/') and 'Pro graphics memory is restricted' not in result.stderr:
            raise SystemExit(f'Expected host-only memory adapter refusal: {result.stderr}')
        if src.startswith('tools/') and 'Pro pair ownership is restricted' not in result.stderr:
            raise SystemExit(f'Expected host-only pair provider refusal: {result.stderr}')
        if src.startswith('tools/') and 'Pro display evidence is restricted' not in result.stderr:
            raise SystemExit(f'Expected host-only device evidence refusal: {result.stderr}')
    for options in ([], ['-DSRVROS_AIR71_SCANOUT']):
        shared = subprocess.check_output(flags+options+['-ffreestanding', '-E', '-P', '-x', 'c',
                                         'kernel/src/drivers/intel_bdw_desktop.inc'], cwd=root, text=True)
        if 'desk_model_drained' in shared or 'desk_model_release' in shared:
            raise SystemExit('Host reader completion leaked into the native desktop')
    for src in ['kernel/diagnostics/intel_bdw_tlb.c','kernel/diagnostics/intel_ggtt_invalidate.c']:
        for excluded in ['-ffreestanding','-DSRVROS_AIR71_SCANOUT']:
            result = subprocess.run(flags+[model,excluded,'-fsyntax-only',src],
                                    cwd=root,capture_output=True,text=True)
            if not result.returncode or 'Pro invalidation is restricted' not in result.stderr:
                raise SystemExit(f'Expected invalidation refusal for {src}: {result.stderr}')
        normal = subprocess.check_output(flags+['-ffreestanding','-E',src],cwd=root,text=True)
        if '0x162b' in normal or '0x1626' not in normal:
            raise SystemExit(f'Unexpected native invalidation profile in {src}')
    ggtt = 'kernel/diagnostics/intel_bdw_ggtt.c'
    for excluded in ['-ffreestanding','-DSRVROS_AIR71_SCANOUT']:
        result = subprocess.run(flags+[model,excluded,'-fsyntax-only',ggtt],
                                cwd=root,capture_output=True,text=True)
        if not result.returncode or 'Pro high physical addressing is restricted' not in result.stderr:
            raise SystemExit(f'Expected high-address refusal for {excluded}: {result.stderr}')
    normal = subprocess.check_output(flags+['-ffreestanding','-E',ggtt],cwd=root,text=True)
    if 'intel_bdw_model_pro121_' in normal:
        raise SystemExit('High-address model visible to the freestanding driver')
print('PASS normal Pro refusal, simulated extent checks, high-address and freestanding exclusion')
