"""Prepare editable sources for the Q35 guest. No objects or generated machine code."""
from pathlib import Path
import re
import shutil
import sys

here = Path(__file__).resolve().parent
out = Path('build/native-kernel/src')
if out.exists():
    shutil.rmtree(out)
out.mkdir(parents=True)
(out/'obj').mkdir()


def expand_macros(text):
    # Expand the three simple GAS macros that generate IRQ/ISR stubs.
    def expand(match):
        args = match[1].replace(',', ' ').split()
        result = body
        for key, value in zip(fields, args, strict=True):
            result = result.replace('\\' + key, value)
        return result

    for name, params, body in re.findall(r'^\.macro (\w+) (.*?)\n(.*?)^\.endm', text, re.M | re.S):
        fields = params.split()
        text = re.sub('^' + name + r' (.*)$', expand, text, flags=re.M)
    return re.sub(r'^\.macro .*?^\.endm', '', text, flags=re.M | re.S)


def init_device(match):
    # Avoid allocating >100 KiB per device on a kernel stack. These
    # initializers contain only scalar fields without embedded commas.
    dest, fields = match.groups()
    lines = [f'memset({dest}, 0, sizeof(*{dest}));']
    for item in fields.strip().rstrip(',').split(','):
        name, value = item.strip().split('=', 1)
        if not re.fullmatch(r'\.\w+', name.strip()):
            raise ValueError(item)
        lines.append(f'{dest}->{name.strip()[1:]} = {value.strip()};')
    return '\n'.join(lines)


def adapt(path, text):
    if path.name.startswith('xhci'):
        text = re.sub(r'\*(\w+)\s*=\s*\(struct xhci_device\)\s*\{([^}]+)\};', init_device, text)
        text = text.replace('xhci = (struct xhci_state) { .stage = "find-controller", .handoff = "not-attempted" };',
                            'memset(&xhci,0,sizeof xhci); xhci.stage="find-controller"; xhci.handoff="not-attempted";')

    if path.name == 'isr.S':
        text = expand_macros(text)
    if path.suffix == '.S':
        text = text.replace('iretq', '.byte 0x48,0xcf').replace('lretq', '.byte 0x48,0xcb')
        text = re.sub(r'fx(save|rstor)64', r'.byte 0x48\n    fx\1', text)
        return '#define __ASSEMBLER__ 1\n' + text
    if path.name in ('fpu.c', 'fpu_selftest.c'):
        text = re.sub(r'__asm__ volatile \("fx(save|rstor)64 .*?"r"\((\w+)\) : "memory"\);', r'k_fx\1(\2);', text)
        text = text.replace('__asm__ volatile ("ldmxcsr %0" : : "m"(mxcsr) : "memory");', 'k_ldmxcsr(&mxcsr);')
    if path.name == 'wpa2_nonce.c':
        text = re.sub(r'__asm__ volatile\("rdrand [^\n]*?"cc"\);', 'ok=k_rdrand(v);', text)
    if path.name == 'vmm_reserved_guard.inc':
        text = text.replace('const struct vmm_alias_span spans[]={first,second};',
                            'struct vmm_alias_span spans[2]; spans[0]=first; spans[1]=second;')
    if path.name == 'syscall.c':
        text = re.sub(r'__asm__ volatile \(\s*"rdrand .*?\(ok\)\);', 'ok = k_rdrand(value);', text, flags=re.S)
    if path.name == 'fat_write.inc':
        text = text.replace('struct entry old=*e;', 'struct entry old; memcpy(&old,e,sizeof old);')
    if path.name == 'pro81_sdxc.c':
        text = text.replace('static const uint64_t window = 0xffffc001f9000000ull;', '#define window 0xffffc001f9000000ull')
    if path.name == 'scheduler.c':
        text = text.replace('volatile("monitor"::', 'volatile(".byte 0x0f,0x01,0xc8"::')
        text = text.replace('volatile("mwait"::', 'volatile(".byte 0x0f,0x01,0xc9"::')
    if path.name == 'main.c':
        text = text.replace('console_write("srvros: boot complete', 'console_write("srvros: native TinyCC kernel\\n");\n        console_write("srvros: boot complete')
    if path.suffix == '.c':
        text = '#include "kcompat.h"\n' + text
    return text


inputs = [Path(p) for p in sys.argv[1:] if Path(p).name not in (
    's3_wake.S', 's3_fixture.c',
    # The Air wake handlers depend on the omitted S3 fixture and private AML probe.
    'air72_events.c', 'air72_policy.c',
    # Unreferenced Broadwell experiments discarded by the regular --gc-sections.
    'intel_bdw_blitter.c', 'intel_bdw_blitter_image.c', 'intel_bdw_command_traffic.c')]
# Compile the largest translation unit first to expose memory limits early.
inputs.sort(key=lambda p: p.name != 'xhci.c')
headers = [p for root in ('kernel', 'shared/include', 'ports/upstream/uacpi/include', 'ports/srvros/uacpi')
           for p in Path(root).rglob('*') if p.suffix in ('.h', '.inc')]
for path in inputs + headers:
    dest = out / path
    dest.parent.mkdir(parents=True, exist_ok=True)
    dest.write_text(adapt(path, path.read_text()))
shutil.copyfile('build/limine-protocol/include/limine.h', out/'limine.h')
for name in ('kcompat.h', 'no_s3.c', 'abi.S'):
    shutil.copyfile(here/name, out/name)
va = Path('build/ports/tinycc/tcc-0.9.27/lib/va_list.c').read_text()
(out/'va_list.c').write_text(va.replace('        abort();', '        __asm__ volatile("ud2");'))
inputs += [Path('no_s3.c'), Path('abi.S'), Path('va_list.c')]
(out/'sources').write_text(''.join(str(p)+'\n' for p in inputs))
for name in ('kbuild.c', 'elf64link.h', 'Makefile'):
    shutil.copyfile(here/name, out/name)
shutil.copyfile('build/ports/tinycc/tcc-0.9.27/elf.h', out/'kelf.h')
shutil.copyfile('build/limine-protocol/LICENSE', out/'LICENSE-limine-protocol')
shutil.copyfile('ports/upstream/uacpi/LICENSE', out/'ports/upstream/uacpi/LICENSE')
