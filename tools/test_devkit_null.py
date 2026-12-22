"""Exercise the optional developer libc redirection adapter with Linux file calls."""
from pathlib import Path
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]
SOURCE = ROOT / 'userspace/lib/src/posix_file.c'

# Build the actual adapter with a private scratch volume and the host's
# pipe2, mkostemp and unlink. No native /dev/null is opened in this test.
source = SOURCE.read_text().split('#ifdef SRVROS_DEVKIT_NULL_FALLBACK\n', 1)[1].split('#endif', 1)[0]
assert source.count('"/devkit/.null-XXXXXX"') == 1
source = source.replace('"/devkit/.null-XXXXXX"', '"./.null-XXXXXX"')
program = '''
#define _GNU_SOURCE
#include <assert.h>
#include <errno.h>
#include <fcntl.h>
#include <stdlib.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>
''' + source + '''
int main(void) {
    char byte;
    int fd = devkit_open_null(O_RDONLY | O_CLOEXEC | O_NONBLOCK);
    assert(fd >= 0 && (fcntl(fd, F_GETFD) & FD_CLOEXEC));
    assert(read(fd, &byte, 1) == 0);
    close(fd);
    assert(devkit_open_null(O_RDONLY | O_DIRECTORY) < 0 && errno == ENOTDIR);
    assert(devkit_open_null(O_WRONLY | O_CREAT | O_EXCL) < 0 && errno == EEXIST);

    fd = devkit_open_null(O_WRONLY | O_TRUNC | O_CREAT | O_CLOEXEC);
    assert(fd >= 0 && (fcntl(fd, F_GETFD) & FD_CLOEXEC));
    struct stat st;
    assert(fstat(fd, &st) == 0 && st.st_nlink == 0 && !(st.st_mode & 077));
    pid_t pid = fork();
    assert(pid >= 0);
    if (!pid) {
        assert(dup2(fd, STDOUT_FILENO) == STDOUT_FILENO);
        execl("/bin/echo", "echo", "discard", NULL);
        _exit(127);
    }
    close(fd);
    int status;
    assert(waitpid(pid, &status, 0) == pid);
    assert(WIFEXITED(status) && WEXITSTATUS(status) == 0);
}
'''

with tempfile.TemporaryDirectory() as tmp:
    work = Path(tmp)
    (work / 'null.c').write_text(program)
    (work / '.null-existing').write_text('preserve')
    subprocess.run(['cc', '-std=gnu99', '-Wall', '-Werror', '-o', 'test', 'null.c'],
                   cwd=work, check=True)
    assert not subprocess.check_output(['./test'], cwd=work, timeout=10)
    assert [p.name for p in work.glob('.null-*')] == ['.null-existing']
    assert (work / '.null-existing').read_text() == 'preserve'
    print('DEVKIT_NULL_OK')
