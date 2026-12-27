"""Exercise the optional developer libc redirection adapter with Linux file calls."""
from pathlib import Path
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]
SOURCE = ROOT / 'userspace/lib/src/posix_file.c'

# Compile the actual dispatch and adapter. Model the native kernel boundary,
# using real Linux pipe2, mkostemp and unlink for the legacy path.
source = SOURCE.read_text()
source = source[source.index('int __posix_translate_open_flags('):source.index('int creat(')]
source = source.replace('int open(', 'int developer_open(')
assert source.count('"/devkit/.null-XXXXXX"') == 1
source = source.replace('"/devkit/.null-XXXXXX"', '"./.null-XXXXXX"')
program = '''
#define _GNU_SOURCE
#include <assert.h>
#include <errno.h>
#include <fcntl.h>
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>
#include <srvros/syscall_numbers.h>
#define SRVROS_DEVKIT_NULL_FALLBACK
#define POSIX_PATH_MAX SRV_PATH_MAX
static int path_error;
static long native_result;
static int __posix_signal_info_depth(void) { return 0; }
static int __posix_make_path(const char *path, char *full, size_t capacity) {
    if (path_error) { errno = path_error; return -1; }
    assert(strlen(path) < capacity);
    strcpy(full, path);
    return 0;
}
static long srv_open_mode(const char *path, uint64_t flags) {
    assert(!strcmp(path, "/dev/null") && flags == (SRV_OPEN_READ | SRV_OPEN_WRITE));
    return native_result;
}
''' + source + '''
int main(void) {
    char byte;
    native_result = 37;
    assert(developer_open("/dev/null", O_RDWR) == 37);
    native_result = -EACCES;
    assert(developer_open("/dev/null", O_RDWR) < 0 && errno == EACCES);
    native_result = -ENOENT;
    int fd = developer_open("/dev/null", O_RDWR);
    assert(fd >= 0 && close(fd) == 0);
    path_error = ENOENT;
    assert(developer_open("/dev/other", O_RDONLY) < 0 && errno == ENOENT);
    fd = developer_open("/dev/null", O_RDONLY | O_CLOEXEC | O_NONBLOCK);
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
    subprocess.run(['cc', '-std=gnu99', '-Wall', '-Werror', '-I', ROOT / 'shared/include',
                    '-o', 'test', 'null.c'],
                   cwd=work, check=True)
    assert not subprocess.check_output(['./test'], cwd=work, timeout=10)
    assert [p.name for p in work.glob('.null-*')] == ['.null-existing']
    assert (work / '.null-existing').read_text() == 'preserve'
    print('DEVKIT_NULL_OK')
