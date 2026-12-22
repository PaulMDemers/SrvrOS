"""Check ls, chmod and tr behavior used by generated configure scripts."""
import os
from pathlib import Path
import stat
import subprocess
import tempfile


ROOT = Path(__file__).resolve().parents[1]


def check(work):
    def run(*args, **kwargs):
        return subprocess.check_output(args, cwd=work, **kwargs)

    # Build the guest command sources with Linux stat, lstat, readdir,
    # chmod and umask. Only the legacy virtual listing path uses the
    # unimplemented tree calls below. It must not run on the -i, -t and -L paths.
    (work / 'srvros').symlink_to(ROOT / 'userspace/lib/include/srvros')
    (work / 'host.c').write_text('''
#include <stdlib.h>
#include <unistd.h>
#include <srvros/sys.h>
long srv_write(int fd, const void *data, size_t length) { return write(fd, data, length); }
long srv_read(int fd, void *data, size_t length) { return read(fd, data, length); }
long srv_stat(const char *path, struct srv_stat *st) { abort(); }
long srv_list(uint64_t index, char *path, size_t size, uint64_t *bytes) { abort(); }
''')
    flags = ['-std=gnu99', '-Wall', '-Werror', '-I.', '-I' + str(ROOT / 'shared/include')]
    run('cc', *flags, '-o', 'ls', ROOT / 'userspace/ls/ls.c', 'host.c')
    run('cc', *flags, '-o', 'chmod', ROOT / 'userspace/chmod/chmod.c')
    run('cc', *flags, '-o', 'tr', ROOT / 'userspace/tr/tr.c', 'host.c')

    # Autoconf uses this to remove CR from the generated substitution
    # script. Translating to '0' instead corrupts the awk expression $ 0.
    assert run('./tr', 'X', r'\015', input=b'X\n') == b'\r\n'
    assert run('./tr', 'ABC', r'\0\17\377', input=b'ABC') == b'\0\x0f\xff'
    assert run('./tr', '-d', r'\000-\037', input=b'A\0B\tC\n') == b'ABC'
    assert run('./tr', r'\r\n', r'\t', input=b'\r\n') == b'\t\t'
    assert run('./tr', 'a-c', 'A-C', input=b'abcd') == b'ABCd'

    directory = work / 'items'
    directory.mkdir()
    for name, mtime in (('old', 1), ('b', 2), ('a', 2), ('.hidden', 3)):
        path = directory / name
        path.touch()
        os.utime(path, (mtime, mtime))
    assert run('./ls', '-t', 'items') == b'a\nb\nold\n'
    assert run('./ls', '-t', 'items/old', 'items/a') == b'items/a\nitems/old\n'
    assert run('./ls', '-at', 'items').splitlines().count(b'.hidden') == 1
    link = work / 'link'
    link.symlink_to('items/old')
    assert run('./ls', '-t', 'link', 'items/a') == b'link\nitems/a\n'
    assert run('./ls', '-Lt', 'link', 'items/a') == b'items/a\nlink\n'
    (work / 'sub').symlink_to('items')
    assert sorted(run('./ls', '-L', 'sub').splitlines()) == [b'a', b'b', b'old']
    assert run('./ls', '-td', 'items') == b'items/\n'
    assert run('./ls', '-di', '.') == f'{work.stat().st_ino} ./\n'.encode()
    assert run('./ls', '-i', 'link') == f'{link.lstat().st_ino} link\n'.encode()
    assert run('./ls', '--inode', '-L', 'link') == f'{link.stat().st_ino} link\n'.encode()
    assert run('./ls', '-it', 'items').splitlines()[0] == (
        f'{(directory / "a").stat().st_ino} a'.encode())
    assert subprocess.call(['./ls', '-t', 'absent'], stderr=subprocess.DEVNULL, cwd=work) != 0

    script = work / 'configure'
    script.touch()
    run('./chmod', '640', script)
    run('./chmod', '+x', script, umask=0o027)
    assert stat.S_IMODE(script.stat().st_mode) == 0o750
    run('./chmod', '+x', script, umask=0o022)
    assert stat.S_IMODE(script.stat().st_mode) == 0o751
    assert subprocess.call(['./chmod', '+x', 'absent'], stderr=subprocess.DEVNULL, cwd=work) != 0
    print('CONFIGURE_COMMANDS_OK')


if __name__ == '__main__':
    with tempfile.TemporaryDirectory() as tmp:
        check(Path(tmp))
