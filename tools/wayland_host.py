"""Build the real bridge with the Linux desktop fixture in a private directory."""
from pathlib import Path
import subprocess

ROOT = Path(__file__).resolve().parents[1]
WAYLAND = ROOT / 'build/wayland'


def build_bridge(work):
    server = ['gcc', '-D_GNU_SOURCE', '-Wall', '-Werror', f'-I{WAYLAND}/include',
              '-idirafter', ROOT / 'shared/include', '-idirafter', ROOT / 'userspace/lib/include',
              '-idirafter', ROOT / 'build/sysroot/srvros/include']
    subprocess.run([*server, ROOT / 'tools/test_document_dialog.c', '-o', work / 'dialog'], check=True)
    subprocess.run([work / 'dialog'], check=True, timeout=5)
    outputs = ROOT / 'userspace/wayland/outputs.c'
    subprocess.run([*server, outputs, ROOT / 'tools/test_wayland_outputs.c', '-l:libwayland-server.so.0',
                    '-l:libwayland-client.so.0', '-o', work / 'outputs'], check=True)
    subprocess.run([work / 'outputs'], check=True, timeout=5)
    clipboard = [ROOT / 'userspace/wayland/clipboard.c', ROOT / 'userspace/wayland/drag.c', ROOT / 'userspace/lib/src/desk_clipboard.c',
                 ROOT / 'userspace/deskd/clipboard.c']
    subprocess.run([*server, *clipboard, ROOT / 'tools/test_wayland_clipboard.c',
                    '-l:libwayland-server.so.0', '-l:libwayland-client.so.0',
                    '-o', work / 'clipboard'], check=True)
    for args in ([], ['--v1']):
        subprocess.run([work / 'clipboard', *args], check=True, timeout=5)
    subprocess.run([*server, outputs, ROOT / 'userspace/wayland/bridge.c', ROOT / 'userspace/wayland/runtime.c',
                    ROOT / 'tools/test_wayland_desktop.c', *clipboard,
                    *(WAYLAND / 'protocol' / f'{ext}.c' for ext in ('xdg', 'cursor', 'tablet')),
                    '-l:libwayland-server.so.0', '-o', work / 'bridge'], check=True)
