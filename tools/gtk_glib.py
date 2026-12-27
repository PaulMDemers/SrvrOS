#!/usr/bin/env python3
"""Build a static SrvrOS GLib development prefix and optionally exercise it in Q35."""

import argparse
import json
from pathlib import Path
import shlex
import shutil
import subprocess
import sys

import browser_glib_iconv as glib

ROOT = glib.ROOT
OUT = ROOT / 'build/glib'
CC = ROOT / 'ports/srvros/webkit/cc'
sys.path.insert(0, str(ROOT / 'ports/srvros/wayland'))
from build import archives

TARGETS = ('glib/libglib-2.0.a', 'gobject/libgobject-2.0.a', 'gmodule/libgmodule-2.0.a',
           'gio/libgio-2.0.a', f'subprojects/{glib.PROXY_INTL}/libintl.a')
PROVIDERS = ('iconv', 'pcre2', 'libffi', 'zlib', 'proxy-intl')


def stage(work):
    # Install only the selected libraries and their public headers. Meson's full
    # install would require target tools, introspection and unrelated libraries.
    prefix = work / 'prefix'
    obj = work / 'glib-build'
    installed = json.loads((obj / 'meson-info/intro-installed.json').read_text())
    libraries = {Path(t).name for t in TARGETS}
    for source, dest in installed.items():
        rel = Path(dest).relative_to('/usr/local')
        if 'girepository' in rel.parts or rel.name.startswith(('girepository-', 'gthread-')):
            continue
        if not (rel.suffix in ('.h', '.pc') or rel.name in libraries):
            continue
        path = prefix / rel
        path.parent.mkdir(parents=True, exist_ok=True)
        shutil.copyfile(source, path)

    licenses = prefix / 'share/licenses'
    licenses.mkdir(parents=True)
    shutil.copyfile(work / glib.GLIB / 'COPYING', licenses / glib.GLIB)
    for name in PROVIDERS:
        provider = work / f'target-{name}'
        shutil.copytree(provider / 'share', licenses / name)
        # Use the proxy library configured and built by GLib itself.
        if name != 'proxy-intl':
            for kind in ('include', 'lib'):
                shutil.copytree(provider / kind, prefix / kind, dirs_exist_ok=True)
    for pc in (prefix / 'lib/pkgconfig').glob('*.pc'):
        lines = pc.read_text().splitlines()
        old = next(line.removeprefix('prefix=') for line in lines if line.startswith('prefix='))
        pc.write_text(''.join('prefix=${pcfiledir}/../..\n' if line.startswith('prefix=')
                              else line.replace(old + '/', '${prefix}/') + '\n' for line in lines))
    return prefix


def link(prefix, work, probe, package, *defines):
    env = glib.build_env()
    env['PKG_CONFIG_LIBDIR'] = str(prefix / 'lib/pkgconfig')

    def flags(option):
        output = subprocess.check_output(['pkg-config', '--static', option, package],
                                         env=env, text=True, timeout=15)
        return shlex.split(output)

    source = ROOT / f'tools/test_glib_linked_{probe}_guest.c'
    obj = work / f'{probe}.o'
    elf = work / f'{probe}.elf'
    subprocess.run([CC, '-std=gnu11', '-Wall', '-Wextra', '-Werror', *flags('--cflags'),
                    *defines, '-c', source, '-o', obj], env=env, check=True, timeout=60)
    subprocess.run([CC, obj, *flags('--libs'), '-o', elf], env=env, check=True, timeout=60)
    return elf


def test(prefix, work):
    child = link(prefix, work, 'child_watch', 'glib-2.0')
    gobject = link(prefix, work, 'gobject', 'gobject-2.0')
    files = link(prefix, work, 'files', 'gio-2.0')
    mounts = link(prefix, work, 'mounts', 'gio-unix-2.0', '-DGIO_MOUNTS_EXPECT_EXFAT=1')
    subprocess.run([sys.executable, ROOT / 'tools/glib_platform_guest.py',
                    '--linked-child-watch', child, '--linked-gobject', gobject, '--gio-files', files,
                    '--gio-mounts', mounts, '--gio-mounts-exfat'], cwd=ROOT, env=glib.build_env(), check=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--fetch', action='store_true', help='download missing pinned archives')
    parser.add_argument('--test', action='store_true', help='run the linked guest probes before publishing')
    parser.add_argument('--jobs', type=int, default=3)
    args = parser.parse_args()
    if args.jobs < 1:
        parser.error('--jobs must be positive')
    for tool in ('meson', 'ninja', 'pkg-config'):
        if not shutil.which(tool):
            parser.error(f'{tool} is required')
    if (OUT / 'prefix').exists() and not (OUT / 'prefix').is_symlink():
        parser.error(f"refusing to replace {OUT / 'prefix'}")
    work = glib.new_run()
    sources = archives(args.fetch, glib.PINS, OUT / 'archives')
    config = argparse.Namespace(meson=Path(shutil.which('meson')),
                                iconv_archive=sources[glib.ICONV], glib_archive=sources[glib.GLIB],
                                pcre2_archive=sources[glib.PCRE2], libffi_archive=sources[glib.LIBFFI],
                                zlib_archive=sources[glib.ZLIB], proxy_intl_archive=sources[glib.PROXY_INTL])
    if glib.configure(config, work):
        raise SystemExit(f"GLib setup failed, see {work / 'glib-configure.log'}")
    subprocess.run(['ninja', '-C', work / 'glib-build', '-j', str(args.jobs), *TARGETS],
                   env=glib.build_env(), check=True, timeout=1200)
    prefix = stage(work)
    if args.test:
        test(prefix, work)
    hashes = {str(p.relative_to(prefix)): glib.digest(p)
              for p in sorted(prefix.rglob('*')) if p.is_file()}
    (work / 'prefix.json').write_text(json.dumps({
        'files_sha256': hashes, 'guest_tested': args.test,
        'builder_sha256': glib.digest(Path(__file__)),
    }, indent=2) + '\n')
    current = work / 'current'
    current.symlink_to(prefix)
    current.replace(OUT / 'prefix')
    print(f"SrvrOS GLib prefix: {OUT / 'prefix'} -> {prefix}")


if __name__ == '__main__':
    main()
