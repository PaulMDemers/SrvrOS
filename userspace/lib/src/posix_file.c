#include "signal_runtime.h"
#include <srvros/path_limits.h>
#include <srvros/process_credentials.h>
#include <srvros/vector_io.h>
#include <errno.h>
#include <fcntl.h>
#include <srvros/sys.h>
#include <stdarg.h>
#include <string.h>
#include <termios.h>
#include <time.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <sys/uio.h>
#include <unistd.h>

void __posix_event_lock(void);
void __posix_event_unlock(void);
void __posix_event_note_close(int fd);
void __posix_event_note_dup(int old_fd, int new_fd);
int __posix_event_prepare_dup(int fd);
int __posix_make_path(const char *path, char *out, size_t capacity);
int __posix_socket_close(int fd);
int __posix_socket_dup(int fd);
int __posix_socket_fcntl(int fd, int command, uint64_t flags);
int __posix_socket_is_pseudo(int fd);
void __posix_socket_note_close(int fd);
void __posix_socket_note_dup(int old_fd, int new_fd);
int __posix_socket_real_fd(int fd);
int __posix_eventfd_is_pseudo(int fd);
int __posix_eventfd_is_pseudo_safe(int fd);
ssize_t __posix_eventfd_read(int fd, void *buffer, size_t length);
ssize_t __posix_eventfd_write(int fd, const void *buffer, size_t length);
int __posix_eventfd_close(int fd);
int __posix_eventfd_fcntl(int fd, int command, uint64_t flags);
int __posix_signal_dispatch_pending(void);
int __posix_signal_dispatch_pending_restartable(void);
long srv_unix_unlink(const char *path);
int __posix_socket_pending_error(int fd);
uint64_t __posix_event_capture_identity(int fd);
uint64_t __posix_event_capture_identity_locked(int fd);
int __posix_event_identity_current(int fd, uint64_t identity);

#define POSIX_PATH_MAX SRV_PATH_MAX


static void fill_stat(struct stat *st, const struct srv_stat *info) {
    memset(st, 0, sizeof(*st));
    st->st_dev = info->struct_size >= sizeof(*info) ? info->device : 1;
    st->st_ino = (ino_t)info->inode;
    st->st_size = (off_t)info->size;
    st->st_mode = (mode_t)info->mode;
    if ((st->st_mode & S_IFMT) == 0) {
        st->st_mode = info->type == 1 ? (S_IFDIR | 0755) : (S_IFREG | 0644);
    }
    st->st_nlink = info->nlink; /* Zero is meaningful for an open, unlinked file. */
    st->st_uid = info->uid;
    st->st_gid = info->gid;
    st->st_atime = (time_t)info->atime;
    st->st_mtime = (time_t)info->mtime;
    st->st_ctime = (time_t)info->ctime;
    st->st_atim.tv_sec = st->st_atime;
    st->st_mtim.tv_sec = st->st_mtime;
    st->st_ctim.tv_sec = st->st_ctime;
    st->st_blksize = info->blksize != 0 ? info->blksize : 4096;
    st->st_blocks = info->blocks != 0 ? info->blocks : (info->size + 511) / 512;
}

int __posix_translate_open_flags(int flags, uint64_t *srv_flags) {
    if(flags&~(O_ACCMODE|O_CREAT|O_EXCL|O_TRUNC|O_APPEND|O_NONBLOCK|O_NOFOLLOW|O_DIRECTORY|O_CLOEXEC)) { errno=EINVAL;return -1; }
    int access = flags & O_ACCMODE;
    uint64_t out = 0;

    if(access==O_ACCMODE || (access==O_RDONLY && (flags&O_TRUNC))) { errno=EINVAL;return -1; }
    if(access==O_RDONLY) out|=SRV_OPEN_READ;
    else if (access == O_RDWR) {
        out |= SRV_OPEN_READ | SRV_OPEN_WRITE;
    } else {
        out |= SRV_OPEN_WRITE;
    }
    if ((flags & O_CREAT) != 0) {
        out |= SRV_OPEN_CREATE;
    }
    if ((flags & O_TRUNC) != 0) {
        out |= SRV_OPEN_TRUNC;
    }
    if ((flags & O_APPEND) != 0) {
        out |= SRV_OPEN_APPEND;
    }
    if ((flags & O_NONBLOCK) != 0) {
        out |= SRV_OPEN_NONBLOCK;
    }
    if(flags&O_NOFOLLOW) out|=SRV_OPEN_NOFOLLOW;
    if(flags&O_EXCL) out|=SRV_OPEN_EXCL;
    if(flags&O_CLOEXEC) out|=SRV_OPEN_CLOEXEC;
    if(flags&O_DIRECTORY) out|=SRV_OPEN_DIRECTORY;
    *srv_flags = out;
    return 0;
}

#ifdef SRVROS_DEVKIT_NULL_FALLBACK
/* Older boot images lack a null device. Keep this limited to the opt-in
 * developer libc. Real descriptors survive dup2, fork and exec, including
 * when the child is an unmodified command from the boot volume. */
static int devkit_open_null(int flags) {
    if ((flags & (O_CREAT | O_EXCL)) == (O_CREAT | O_EXCL)) {
        errno = EEXIST;
        return -1;
    }
    if (flags & O_DIRECTORY) {
        errno = ENOTDIR;
        return -1;
    }
    if ((flags & O_ACCMODE) == O_RDONLY) {
        int fds[2];
        if (pipe2(fds, flags & (O_CLOEXEC | O_NONBLOCK)) < 0) {
            return -1;
        }
        close(fds[1]);
        return fds[0];
    }

    /* The backing file is always new, private and unlinked before the
     * descriptor is returned. Only the disposable developer volume is
     * used. This redirect sink is bounded by normal file limits. */
    char name[] = "/devkit/.null-XXXXXX";
    int fd = mkostemp(name, flags & (O_CLOEXEC | O_NONBLOCK | O_APPEND));
    if (fd < 0) {
        return -1;
    }
    if (unlink(name) < 0) {
        int saved = errno;
        close(fd);
        errno = saved;
        return -1;
    }
    return fd;
}
#endif

int open(const char *path, int flags, ...) {
    if (__posix_signal_info_depth()) { errno=EOPNOTSUPP; return -1; }
    char full[POSIX_PATH_MAX];
    uint64_t srv_flags = 0;
    mode_t create_mode = 0666;
    if ((flags & O_CREAT) != 0) {
        va_list args;
        va_start(args, flags);
        create_mode = (mode_t)va_arg(args, int);
        va_end(args);
    }
    if (__posix_make_path(path, full, sizeof(full)) < 0) {
#ifdef SRVROS_DEVKIT_NULL_FALLBACK
        /* On older kernels even the /dev parent is absent. Never mask
         * admission, resource or device errors on a current kernel. */
        if (errno == ENOENT && path && strcmp(path, "/dev/null") == 0) {
            if (__posix_translate_open_flags(flags, &srv_flags) < 0) return -1;
            return devkit_open_null(flags);
        }
#endif
        return -1;
    }
    if (__posix_translate_open_flags(flags, &srv_flags) < 0) return -1;

    if(flags&O_CREAT) srv_flags|=SRV_OPEN_PERMISSIONS|((uint64_t)(create_mode&07777)<<SRV_OPEN_MODE_SHIFT);
    long fd = srv_open_mode(full, srv_flags);
#ifdef SRVROS_DEVKIT_NULL_FALLBACK
    if (fd == SRV_ERR_NOENT && strcmp(path, "/dev/null") == 0) return devkit_open_null(flags);
#endif
    if (fd < 0) {
        errno = fd < -1 ? (int)-fd : EIO;
        return -1;
    }
    return (int)fd;
}

int creat(const char *path, mode_t mode) {
    return open(path, O_WRONLY | O_CREAT | O_TRUNC, (int)(mode & 07777u));
}

int open64(const char *path, int flags, ...) {
    mode_t create_mode = 0666;
    if ((flags & O_CREAT) != 0) {
        va_list args;
        va_start(args, flags);
        create_mode = (mode_t)va_arg(args, int);
        va_end(args);
        return open(path, flags, create_mode);
    }
    return open(path, flags);
}

/* Check identities only when an interrupted operation could be restarted.
 * An interrupted syscall itself has made no progress. */
static int io_restart_after_signal(int fd, int native_fd) {
    uint64_t identity = __posix_event_capture_identity(fd);
    uint64_t native_identity = fd == native_fd ? identity :
        __posix_event_capture_identity(native_fd);
    int restart = __posix_signal_dispatch_pending_restartable();
    if (!restart) { errno = EINTR; return 0; }
    if (!__posix_event_identity_current(fd, identity) ||
        (fd != native_fd && !__posix_event_identity_current(native_fd, native_identity))) {
        errno = EBADF;
        return 0;
    }
    return 1;
}

static ssize_t signal_native_rw(int,void *,size_t,int,uint64_t,int *);
__attribute__((noinline)) ssize_t __posix_read_with_socket_error(int fd, void *buffer, size_t length, int *socket_error) {
    if (__posix_signal_info_depth()) { errno=EOPNOTSUPP; return -1; }
    if (__posix_signal_public_available() && !__posix_eventfd_is_pseudo_safe(fd))
        return signal_native_rw(fd,buffer,length,0,(uint64_t)(uintptr_t)__builtin_frame_address(0),socket_error);
    if (__posix_eventfd_is_pseudo(fd)) {
        return __posix_eventfd_read(fd, buffer, length);
    }
    int original_fd = fd;
    fd = __posix_socket_real_fd(fd);
    if (fd < 0) {
        errno = EBADF;
        return -1;
    }
    for (;;) {
        long result = srv_read(fd, buffer, length);
        if (result < 0) {
            if (result == SRV_ERR_AGAIN) {
                errno = EAGAIN;
                return -1;
            }
            if (result == SRV_ERR_INTR) {
                int restart = io_restart_after_signal(original_fd, fd);
                if (restart) {
                    continue;
                }
                return -1;
            }
            if (socket_error && (result == -1 || result == SRV_ERR_BADF))
                *socket_error = __posix_socket_pending_error(fd);
            if (__posix_signal_dispatch_pending() != 0) { errno = EINTR; return -1; }
            errno = result < -1 ? (int)-result : EBADF;
            return -1;
        }
        (void)__posix_signal_dispatch_pending();
        return (ssize_t)result;
    }
}

static ssize_t signal_native_rw(int fd, void *buffer, size_t length, int writing, uint64_t anchor, int *socket_error) {
    struct posix_signal_io root;
    int original=fd;
    __posix_event_lock();
    if (__posix_eventfd_is_pseudo(fd)) { __posix_event_unlock(); errno=EBADF; return -1; }
    uint64_t identity=__posix_socket_is_pseudo(fd)?__posix_event_capture_identity_locked(fd):0;
    if (__posix_socket_is_pseudo(fd) && !identity) { __posix_event_unlock(); return -1; }
    int native=__posix_socket_real_fd(fd);
    if(native<0) { __posix_event_unlock(); errno=EBADF; return -1; }
    int64_t descriptor=native;
    uint64_t number=writing?SYS_WRITE:SYS_READ;
    int status=__posix_signal_io_begin(&root,writing?SRV_SIGNAL_ROOT_WRITE:SRV_SIGNAL_ROOT_READ,
        number,0,anchor,0,&descriptor,1,0,0);
    __posix_event_unlock();
    if(status<0) { errno=-status; return -1; }
    const uint64_t args[6]={(uint64_t)native,(uint64_t)(uintptr_t)buffer,length,0,0,0};
    for (;;) {
        long result=__posix_signal_io_call(&root,number,args,root.descriptors,root.count);
        if(result==SRV_ERR_INTR && __posix_signal_dispatch_pending_restartable()) {
            if (identity && !__posix_event_identity_current(original,identity)) {
                __posix_signal_io_end(&root); errno=EBADF; return -1;
            }
            continue;
        }
        if(socket_error && (result == -1 || result == SRV_ERR_BADF))
            *socket_error=__posix_socket_pending_error(native);
        if(result!=SRV_ERR_INTR) (void)__posix_signal_dispatch_pending();
        __posix_signal_io_end(&root);
        if(result<0) { errno=result < -1 ? (int)-result : EBADF; return -1; }
        return (ssize_t)result;
    }
}

ssize_t read(int fd, void *buffer, size_t length) {
    return __posix_read_with_socket_error(fd, buffer, length, 0);
}

__attribute__((noinline)) ssize_t __posix_write_with_socket_error(int fd, const void *buffer, size_t length, int *socket_error) {
    if (__posix_signal_info_depth()) { errno=EOPNOTSUPP; return -1; }
    if (__posix_signal_public_available() && !__posix_eventfd_is_pseudo_safe(fd))
        return signal_native_rw(fd,(void *)buffer,length,1,(uint64_t)(uintptr_t)__builtin_frame_address(0),socket_error);
    if (__posix_eventfd_is_pseudo(fd)) {
        return __posix_eventfd_write(fd, buffer, length);
    }
    int original_fd = fd;
    fd = __posix_socket_real_fd(fd);
    if (fd < 0) {
        errno = EBADF;
        return -1;
    }
    for (;;) {
        long result = srv_write(fd, buffer, length);
        if (result < 0) {
            if (result == SRV_ERR_AGAIN) {
                errno = EAGAIN;
                return -1;
            }
            if (result == SRV_ERR_INTR) {
                int restart = io_restart_after_signal(original_fd, fd);
                if (restart) {
                    continue;
                }
                return -1;
            }
            if (socket_error && (result == -1 || result == SRV_ERR_BADF))
                *socket_error = __posix_socket_pending_error(fd);
            (void)__posix_signal_dispatch_pending();
            errno = result < -1 ? (int)-result : EBADF;
            return -1;
        }
        (void)__posix_signal_dispatch_pending();
        return (ssize_t)result;
    }
}

ssize_t write(int fd, const void *buffer, size_t length) {
    return __posix_write_with_socket_error(fd, buffer, length, 0);
}

__attribute__((noinline)) ssize_t pread(int fd, void *buffer, size_t length, off_t offset) {
    if (__posix_signal_info_depth()) { errno=EOPNOTSUPP; return -1; }
    if (offset < 0) {
        errno = EINVAL;
        return -1;
    }
    if (!__posix_signal_public_available() && (__posix_socket_is_pseudo(fd) || __posix_eventfd_is_pseudo(fd))) {
        errno = ESPIPE; return -1;
    }
    long result;
    if (__posix_signal_public_available()) {
        struct posix_signal_io root;
        int64_t native_fd=fd;
        __posix_event_lock();
        if (__posix_socket_is_pseudo(fd) || __posix_eventfd_is_pseudo(fd)) {
            __posix_event_unlock(); errno=ESPIPE; return -1;
        }
        int status=__posix_signal_io_begin(&root, SRV_SIGNAL_ROOT_RAW, SYS_PREAD, 0,
            (uint64_t)(uintptr_t)__builtin_frame_address(0),0,&native_fd,1,0,0);
        __posix_event_unlock();
        if(status<0) { errno=-status; return -1; }
        const uint64_t args[6]={(uint64_t)fd,(uint64_t)(uintptr_t)buffer,length,(uint64_t)offset,0,0};
        result=__posix_signal_io_call(&root,SYS_PREAD,args,root.descriptors,root.count);
        __posix_signal_io_end(&root);
    } else
        result = srv_pread(fd,buffer,length,offset);
    if (result<0) { errno=(int)-result; return -1; }
    return (ssize_t)result;
}

ssize_t pread64(int fd, void *buffer, size_t length, off_t offset) {
    return pread(fd, buffer, length, offset);
}

__attribute__((noinline)) ssize_t pwrite(int fd, const void *buffer, size_t length, off_t offset) {
    if (__posix_signal_info_depth()) { errno=EOPNOTSUPP; return -1; }
    if (offset < 0) {
        errno = EINVAL;
        return -1;
    }
    if (!__posix_signal_public_available() && (__posix_socket_is_pseudo(fd) || __posix_eventfd_is_pseudo(fd))) {
        errno = ESPIPE; return -1;
    }
    long result;
    if (__posix_signal_public_available()) {
        struct posix_signal_io root;
        int64_t native_fd=fd;
        __posix_event_lock();
        if (__posix_socket_is_pseudo(fd) || __posix_eventfd_is_pseudo(fd)) {
            __posix_event_unlock(); errno=ESPIPE; return -1;
        }
        int status=__posix_signal_io_begin(&root, SRV_SIGNAL_ROOT_RAW, SYS_PWRITE, 0,
            (uint64_t)(uintptr_t)__builtin_frame_address(0),0,&native_fd,1,0,0);
        __posix_event_unlock();
        if(status<0) { errno=-status; return -1; }
        const uint64_t args[6]={(uint64_t)fd,(uint64_t)(uintptr_t)buffer,length,(uint64_t)offset,0,0};
        result=__posix_signal_io_call(&root,SYS_PWRITE,args,root.descriptors,root.count);
        __posix_signal_io_end(&root);
    } else
        result = srv_pwrite(fd,buffer,length,offset);
    (void)__posix_signal_dispatch_pending();
    if (result<0) { errno=(int)-result; return -1; }
    return (ssize_t)result;
}

ssize_t pwrite64(int fd, const void *buffer, size_t length, off_t offset) {
    return pwrite(fd, buffer, length, offset);
}

_Static_assert(sizeof(struct iovec)==sizeof(struct srv_iovec), "iovec ABI size");
_Static_assert(offsetof(struct iovec,iov_base)==offsetof(struct srv_iovec,base), "iovec ABI base");
_Static_assert(offsetof(struct iovec,iov_len)==offsetof(struct srv_iovec,length), "iovec ABI length");
_Static_assert(IOV_MAX==SRV_IOV_MAX, "iovec ABI count");

__attribute__((noinline)) static ssize_t vector_io(int fd,const struct iovec *iov,int count,unsigned operation,off_t offset) {
    if (__posix_signal_info_depth()) { errno=EOPNOTSUPP; return -1; }
    if(count<0 || count>IOV_MAX || (operation>=SRV_VECTOR_PREAD && offset<0)) {
        errno=EINVAL;return -1;
    }
    /* eventfd is a libc-owned extension, not a kernel descriptor. Do not
     * dereference unvalidated vectors here to emulate a kernel operation. */
    if (!__posix_signal_public_available()) {
        if(__posix_eventfd_is_pseudo(fd)) { errno=EOPNOTSUPP;return -1; }
        if(operation>=SRV_VECTOR_PREAD && __posix_socket_is_pseudo(fd)) { errno=ESPIPE;return -1; }
    }
    int original_fd=fd;
    if (__posix_signal_public_available()) {
        struct posix_signal_io root;
        __posix_event_lock();
        if (__posix_eventfd_is_pseudo(fd)) { __posix_event_unlock(); errno=EOPNOTSUPP; return -1; }
        if (operation>=SRV_VECTOR_PREAD && __posix_socket_is_pseudo(fd)) { __posix_event_unlock(); errno=ESPIPE; return -1; }
        uint64_t identity=__posix_socket_is_pseudo(fd)?__posix_event_capture_identity_locked(fd):0;
        if (__posix_socket_is_pseudo(fd) && !identity) { __posix_event_unlock(); return -1; }
        fd=__posix_socket_real_fd(fd);
        if(fd<0) { __posix_event_unlock(); errno=EBADF; return -1; }
        int64_t descriptor=fd;
        uint64_t kind=operation==SRV_VECTOR_READ?SRV_SIGNAL_ROOT_READ:
            operation==SRV_VECTOR_WRITE?SRV_SIGNAL_ROOT_WRITE:SRV_SIGNAL_ROOT_RAW;
        int status=__posix_signal_io_begin(&root,kind,SYS_VECTOR_IO,operation,
            (uint64_t)(uintptr_t)__builtin_frame_address(0),0,&descriptor,1,0,0);
        __posix_event_unlock();
        if(status<0) { errno=-status; return -1; }
        const uint64_t args[6]={(uint64_t)fd,(uint64_t)(uintptr_t)iov,(uint64_t)count,operation,(uint64_t)offset,0};
        for (;;) {
            long result=__posix_signal_io_call(&root,SYS_VECTOR_IO,args,root.descriptors,root.count);
            if(result==SRV_ERR_INTR && operation<SRV_VECTOR_PREAD && __posix_signal_dispatch_pending_restartable()) {
                if (identity && !__posix_event_identity_current(original_fd,identity)) {
                    __posix_signal_io_end(&root); errno=EBADF; return -1;
                }
                continue;
            }
            if(result!=SRV_ERR_INTR) (void)__posix_signal_dispatch_pending();
            __posix_signal_io_end(&root);
            if(result<0) { errno=result < -1?(int)-result:EBADF; return -1; }
            return (ssize_t)result;
        }
    }
    fd=__posix_socket_real_fd(fd);
    if(fd<0) { errno=EBADF;return -1; }
    for(;;) {
        long result=srv_syscall5(SYS_VECTOR_IO,fd,(long)iov,count,operation,offset);
        if(result==SRV_ERR_INTR) {
            if(io_restart_after_signal(original_fd,fd)) continue;
            return -1;
        }
        (void)__posix_signal_dispatch_pending();
        if(result<0) { errno=result < -1?(int)-result:EBADF;return -1; }
        return (ssize_t)result;
    }
}
ssize_t readv(int fd,const struct iovec *iov,int count) {
    return vector_io(fd,iov,count,SRV_VECTOR_READ,0);
}
ssize_t writev(int fd,const struct iovec *iov,int count) {
    return vector_io(fd,iov,count,SRV_VECTOR_WRITE,0);
}
ssize_t preadv(int fd,const struct iovec *iov,int count,off_t offset) {
    return vector_io(fd,iov,count,SRV_VECTOR_PREAD,offset);
}
ssize_t pwritev(int fd,const struct iovec *iov,int count,off_t offset) {
    return vector_io(fd,iov,count,SRV_VECTOR_PWRITE,offset);
}

int close(int fd) {
    if (__posix_signal_info_depth()) { errno=EOPNOTSUPP; return -1; }
    if (__posix_eventfd_is_pseudo(fd)) {
        return __posix_eventfd_close(fd);
    }
    __posix_event_lock();
    if (__posix_socket_is_pseudo(fd)) {
        int result = __posix_socket_close(fd);
        if (result == 0) __posix_event_note_close(fd);
        __posix_event_unlock();
        return result;
    }
    long result=srv_close(fd);
    if (result != SRV_ERR_BADF) __posix_event_note_close(fd);
    __posix_socket_note_close(fd); /* The number is retired even on a flush error. */
    __posix_event_unlock();
    if(result<0) { errno=result==-1?EIO:(int)-result;return -1; }
    return 0;
}

int fsync(int fd) {
    long result=srv_fsync(fd);
    if(result<0) { errno=result==-1?EIO:(int)-result;return -1; }
    return 0;
}

int fdatasync(int fd) {
    return fsync(fd);
}

void sync(void) {
    (void)srv_sync();
}

static int dup_locked(int fd) {
    if (!__posix_event_prepare_dup(fd)) return -1;
    if (__posix_socket_is_pseudo(fd)) {
        int result = __posix_socket_dup(fd);
        if (result >= 0) __posix_event_note_dup(fd, result);
        return result;
    }
    long result = srv_dup(fd);
    if (result < 0) {
        errno = result==-1?EBADF:(int)-result;
        return -1;
    }
    __posix_event_note_dup(fd, (int)result);
    __posix_socket_note_dup(fd, (int)result);
    return (int)result;
}
int dup(int fd) {
    if (__posix_signal_info_depth()) { errno=EOPNOTSUPP; return -1; }
    __posix_event_lock();
    int result = dup_locked(fd);
    __posix_event_unlock();
    return result;
}


static int dup2_locked(int old_fd, int new_fd) {
    if (__posix_socket_is_pseudo(old_fd) || __posix_eventfd_is_pseudo(old_fd) ||
        __posix_socket_is_pseudo(new_fd) || __posix_eventfd_is_pseudo(new_fd)) {
        errno=EOPNOTSUPP; return -1;
    }
    if (!__posix_event_prepare_dup(old_fd)) return -1;
    long result = srv_dup2(old_fd, new_fd);
    if (result < 0) {
        errno = result==-1?EBADF:(int)-result;
        return -1;
    }
    __posix_event_note_dup(old_fd, new_fd);
    __posix_socket_note_dup(old_fd, new_fd);
    return (int)result;
}
int dup2(int old_fd, int new_fd) {
    if (__posix_signal_info_depth()) { errno=EOPNOTSUPP; return -1; }
    if (old_fd == new_fd) {
        if (fcntl(old_fd, F_GETFD) < 0) return -1;
        return new_fd;
    }
    __posix_event_lock();
    int result = dup2_locked(old_fd, new_fd);
    __posix_event_unlock();
    return result;
}


static int dup3_locked(int old_fd, int new_fd, int flags) {
    if (old_fd == new_fd || (flags & ~O_CLOEXEC) != 0) {
        errno = EINVAL;
        return -1;
    }
    if(__posix_socket_is_pseudo(old_fd) || __posix_eventfd_is_pseudo(old_fd) ||
       __posix_socket_is_pseudo(new_fd) || __posix_eventfd_is_pseudo(new_fd)) {
        errno=EOPNOTSUPP;return -1;
    }
    if (!__posix_event_prepare_dup(old_fd)) return -1;
    long result=srv_syscall3(SYS_DUP3,old_fd,new_fd,(flags&O_CLOEXEC)?SRV_FD_CLOEXEC:0);
    if(result<0) { errno=result==-1?EBADF:(int)-result;return -1; }
    __posix_event_note_dup(old_fd,(int)result);
    __posix_socket_note_dup(old_fd,(int)result);
    return (int)result;
}
int dup3(int old_fd, int new_fd, int flags) {
    if (__posix_signal_info_depth()) { errno=EOPNOTSUPP; return -1; }
    __posix_event_lock();
    int result = dup3_locked(old_fd, new_fd, flags);
    __posix_event_unlock();
    return result;
}


int pipe2(int fds[2],int flags) {
    if(flags&~(O_CLOEXEC|O_NONBLOCK)) { errno=EINVAL;return -1; }
    uint64_t native=0;
    if(flags&O_CLOEXEC) native|=SRV_FD_CLOEXEC;
    if(flags&O_NONBLOCK) native|=SRV_FD_NONBLOCK;
    long result=srv_syscall2(SYS_PIPE2,(long)fds,(long)native);
    if(result<0) { errno=(int)-result;return -1; }
    return 0;
}
int pipe(int fds[2]) { return pipe2(fds,0); }

static int fcntl_dupfd_locked(int fd,int minimum,int cloexec) {
    if(minimum<0 || minimum>=sysconf(_SC_OPEN_MAX)) { errno=EINVAL;return -1; }
    if(__posix_socket_is_pseudo(fd) || __posix_eventfd_is_pseudo(fd)) {
        errno=EOPNOTSUPP;return -1;
    }
    if (!__posix_event_prepare_dup(fd)) return -1;
    long result=srv_fcntl(fd,cloexec?SRV_F_DUPFD_CLOEXEC:SRV_F_DUPFD,(uint64_t)minimum);
    if(result<0) { errno=result==-1?EBADF:(int)-result;return -1; }
    __posix_event_note_dup(fd,(int)result);
    __posix_socket_note_dup(fd,(int)result);
    return (int)result;
}
static int fcntl_dupfd(int fd,int minimum,int cloexec) {
    __posix_event_lock();
    int result = fcntl_dupfd_locked(fd, minimum, cloexec);
    __posix_event_unlock();
    return result;
}


__attribute__((noinline)) static int signal_setlkw(int fd,const struct srv_flock *input) {
    struct srv_flock lock=*input;
    struct posix_signal_io root;
    __posix_event_lock();
    uint64_t identity=__posix_event_capture_identity_locked(fd);
    if(!identity) { __posix_event_unlock(); return -1; }
    int64_t descriptor=fd;
    int status=__posix_signal_io_begin(&root,SRV_SIGNAL_ROOT_RAW,SYS_FCNTL,0,
        (uint64_t)(uintptr_t)__builtin_frame_address(0),0,&descriptor,1,0,0);
    __posix_event_unlock();
    if(status<0) {errno=-status;return -1;}
    const uint64_t args[6]={(uint64_t)fd,SRV_F_SETLKW,(uint64_t)(uintptr_t)&lock,0,0,0};
    for (;;) {
        long result=__posix_signal_io_call(&root,SYS_FCNTL,args,root.descriptors,root.count);
        if(result==SRV_ERR_INTR && __posix_signal_dispatch_pending_restartable()) {
            if(!__posix_event_identity_current(fd,identity)) {
                __posix_signal_io_end(&root);errno=EBADF;return -1;
            }
            continue;
        }
        if(result<0 && result!=SRV_ERR_INTR && result!=SRV_ERR_AGAIN && __posix_signal_dispatch_pending())
            result=SRV_ERR_INTR;
        __posix_signal_io_end(&root);
        if(result<0) {errno=result < -1?(int)-result:EBADF;return -1;}
        return 0;
    }
}

int fcntl(int fd, int command, ...) {
    if (__posix_signal_info_depth()) { errno=EOPNOTSUPP; return -1; }
    if (command == F_DUPFD || command == F_DUPFD_CLOEXEC) {
        va_list args;
        va_start(args, command);
        int minimum = va_arg(args, int);
        va_end(args);
        return fcntl_dupfd(fd, minimum, command == F_DUPFD_CLOEXEC);
    }
    if (command == F_GETFD) {
        if (__posix_eventfd_is_pseudo(fd)) {
            long flags = __posix_eventfd_fcntl(fd, SRV_F_GETFD, 0);
            if (flags < 0) {
                return -1;
            }
            return (flags & SRV_FD_CLOEXEC) != 0 ? FD_CLOEXEC : 0;
        }
        if (__posix_socket_is_pseudo(fd)) {
            long socket_flags = __posix_socket_fcntl(fd, SRV_F_GETFD, 0);
            if (socket_flags < 0) {
                return -1;
            }
            return (socket_flags & SRV_FD_CLOEXEC) != 0 ? FD_CLOEXEC : 0;
        }
        long flags = srv_fcntl(fd, SRV_F_GETFD, 0);
        if (flags < 0) {
            errno = EBADF;
            return -1;
        }
        return (flags & SRV_FD_CLOEXEC) != 0 ? FD_CLOEXEC : 0;
    }
    if (command == F_SETFD) {
        va_list args;
        va_start(args, command);
        int flags = va_arg(args, int);
        va_end(args);
        uint64_t srv_flags = (flags & FD_CLOEXEC) != 0 ? SRV_FD_CLOEXEC : 0;
        if (__posix_eventfd_is_pseudo(fd)) {
            return __posix_eventfd_fcntl(fd, SRV_F_SETFD, srv_flags);
        }
        if (__posix_socket_is_pseudo(fd)) {
            return __posix_socket_fcntl(fd, SRV_F_SETFD, srv_flags);
        }
        if (srv_fcntl(fd, SRV_F_SETFD, srv_flags) < 0) {
            errno = EBADF;
            return -1;
        }
        return 0;
    }
    if (command == F_GETFL) {
        if (__posix_eventfd_is_pseudo(fd)) {
            long flags = __posix_eventfd_fcntl(fd, SRV_F_GETFL, 0);
            if (flags < 0) {
                return -1;
            }
            return O_RDWR | ((flags & SRV_FD_NONBLOCK) != 0 ? O_NONBLOCK : 0);
        }
        if (__posix_socket_is_pseudo(fd)) {
            long socket_flags = __posix_socket_fcntl(fd, SRV_F_GETFL, 0);
            if (socket_flags < 0) {
                return -1;
            }
            return (socket_flags & SRV_FD_NONBLOCK) != 0 ? O_NONBLOCK : 0;
        }
        long flags = srv_fcntl(fd, SRV_F_GETFL, 0);
        if (flags < 0) {
            errno = EBADF;
            return -1;
        }
        int access=(flags&SRV_FD_WRITE)?((flags&SRV_FD_READ)?O_RDWR:O_WRONLY):O_RDONLY;
        return access|((flags&SRV_FD_NONBLOCK)?O_NONBLOCK:0)|((flags&SRV_FD_APPEND)?O_APPEND:0);
    }
    if (command == F_SETFL) {
        va_list args;
        va_start(args, command);
        int flags = va_arg(args, int);
        va_end(args);
        uint64_t srv_flags = ((flags & O_NONBLOCK)?SRV_FD_NONBLOCK:0)|((flags & O_APPEND)?SRV_FD_APPEND:0);
        if (__posix_eventfd_is_pseudo(fd)) {
            return __posix_eventfd_fcntl(fd, SRV_F_SETFL, srv_flags);
        }
        if (__posix_socket_is_pseudo(fd)) {
            return __posix_socket_fcntl(fd, SRV_F_SETFL, srv_flags);
        }
        if (srv_fcntl(fd, SRV_F_SETFL, srv_flags) < 0) {
            errno = EBADF;
            return -1;
        }
        return 0;
    }
    if (command == F_GETLK || command == F_SETLK || command == F_SETLKW) {
        va_list args;
        va_start(args, command);
        struct flock *lock = va_arg(args, struct flock *);
        va_end(args);
        if (lock == 0) {
            errno = EINVAL;
            return -1;
        }
        if (lock->l_type != F_RDLCK && lock->l_type != F_WRLCK && lock->l_type != F_UNLCK) {
            errno = EINVAL;
            return -1;
        }

        struct srv_flock srv_lock;
        srv_lock.type = lock->l_type == F_RDLCK ? SRV_F_RDLCK :
            lock->l_type == F_WRLCK ? SRV_F_WRLCK : SRV_F_UNLCK;
        srv_lock.whence = (int16_t)lock->l_whence;
        srv_lock.reserved = 0;
        srv_lock.start = (int64_t)lock->l_start;
        srv_lock.len = (int64_t)lock->l_len;
        srv_lock.pid = (int64_t)lock->l_pid;

        int srv_command = command == F_GETLK ? SRV_F_GETLK :
            command == F_SETLK ? SRV_F_SETLK : SRV_F_SETLKW;
        if (command==F_SETLKW && __posix_signal_public_available()) return signal_setlkw(fd,&srv_lock);
        for (;;) {
            long result = srv_fcntl(fd, srv_command, (uint64_t)&srv_lock);
            if (result < 0) {
                if (result == SRV_ERR_AGAIN) {
                    errno = EAGAIN;
                    return -1;
                }
                if (result == SRV_ERR_INTR) {
                    if (io_restart_after_signal(fd, fd)) {
                        continue;
                    }
                    return -1;
                }
                if (__posix_signal_dispatch_pending() != 0) {
                    errno = EINTR;
                    return -1;
                }
                errno = result < -1 ? (int)-result : EBADF;
                return -1;
            }
            break;
        }

        if (command == F_GETLK) {
            lock->l_type = srv_lock.type == SRV_F_RDLCK ? F_RDLCK :
                srv_lock.type == SRV_F_WRLCK ? F_WRLCK : F_UNLCK;
            lock->l_whence = (short)srv_lock.whence;
            lock->l_start = (off_t)srv_lock.start;
            lock->l_len = (off_t)srv_lock.len;
            lock->l_pid = (pid_t)srv_lock.pid;
        }
        return 0;
    }
    errno = ENOSYS;
    return -1;
}

int fcntl64(int fd, int command, ...) {
    va_list args;
    va_start(args, command);
    int result;
    if (command == F_DUPFD || command == F_DUPFD_CLOEXEC ||
        command == F_SETFD || command == F_SETFL) {
        int value = va_arg(args, int);
        result = fcntl(fd, command, value);
    } else if (command == F_GETLK || command == F_SETLK || command == F_SETLKW) {
        struct flock *lock = va_arg(args, struct flock *);
        result = fcntl(fd, command, lock);
    } else {
        result = fcntl(fd, command);
    }
    va_end(args);
    return result;
}

off_t lseek(int fd, off_t offset, int whence) {
    if(__posix_socket_is_pseudo(fd) || __posix_eventfd_is_pseudo(fd)) { errno=ESPIPE;return -1; }
    long result = srv_seek(fd, (int64_t)offset, (uint64_t)whence);
    if (result < 0) {
        errno = result==-1?EIO:(int)-result;
        return -1;
    }
    return (off_t)result;
}

off_t lseek64(int fd, off_t offset, int whence) {
    return lseek(fd, offset, whence);
}

int stat(const char *path, struct stat *st) {
    char full[POSIX_PATH_MAX];
    struct srv_stat info;
    if(!st) { errno=EFAULT;return -1; }
    if(__posix_make_path(path,full,sizeof(full))<0) return -1;
    long result=srv_stat(full,&info);
    if(result<0) {
        errno=result==-1?EIO:(int)-result;
        return -1;
    }
    fill_stat(st, &info);
    return 0;
}

int lstat(const char *path, struct stat *st) {
    if(!path || !st) { errno=EFAULT;return -1; }
    struct srv_stat info={.abi_version=SRV_ABI_VERSION,.struct_size=sizeof(info)};
    long result=srv_path_context(SRV_PATH_LSTAT,path,(char *)&info,sizeof(info));
    if(result<0) { errno=(int)-result;return -1; }
    fill_stat(st,&info);
    return 0;
}

int stat64(const char *path, struct stat *st) {
    return stat(path, st);
}

int lstat64(const char *path, struct stat *st) {
    return lstat(path, st);
}

int fstat(int fd, struct stat *st) {
    struct srv_stat info;
    if (st == 0) {
        errno = EINVAL;
        return -1;
    }
    fd = __posix_socket_real_fd(fd);
    if (fd < 0) {
        errno = EBADF;
        return -1;
    }
    if (srv_fstat(fd, &info) < 0) {
        errno = EBADF;
        return -1;
    }
    fill_stat(st, &info);
    return 0;
}

int fstat64(int fd, struct stat *st) {
    return fstat(fd, st);
}

struct srvros_statfs64 {
    long f_type;
    long f_bsize;
    unsigned long f_blocks;
    unsigned long f_bfree;
    unsigned long f_bavail;
    unsigned long f_files;
    unsigned long f_ffree;
    unsigned long f_fsid;
    long f_namelen;
    long f_frsize;
    long f_flags;
    long f_spare[4];
};

static int fill_statfs64(const char *path, struct srvros_statfs64 *buf) {
    char full[POSIX_PATH_MAX];
    struct srv_fsinfo info;
    if(!buf) { errno=EFAULT;return -1; }
    if(__posix_make_path(path,full,sizeof(full))<0) return -1;
    long result=srv_statfs(full,&info);
    if(result<0) {
        errno=result==-1?EIO:(int)-result;
        return -1;
    }
    memset(buf, 0, sizeof(*buf));
    buf->f_type = 0x53525652;
    buf->f_bsize = (long)info.block_size;
    buf->f_frsize = (long)info.block_size;
    buf->f_blocks = (unsigned long)info.blocks;
    buf->f_bfree = (unsigned long)info.blocks_free;
    buf->f_bavail = (unsigned long)info.blocks_available;
    buf->f_files = (unsigned long)info.files;
    buf->f_ffree = (unsigned long)info.files_free;
    buf->f_namelen = 255;
    return 0;
}

int statfs64(const char *path, void *buf) {
    return fill_statfs64(path, (struct srvros_statfs64 *)buf);
}

int fstatfs64(int fd, void *buf) {
    struct stat st;
    if (fstat(fd, &st) < 0) {
        return -1;
    }
    return fill_statfs64("/", (struct srvros_statfs64 *)buf);
}

int statvfs(const char *path, struct statvfs *buf) {
    char full[POSIX_PATH_MAX];
    struct srv_fsinfo info;
    if(!buf) { errno=EFAULT;return -1; }
    if(__posix_make_path(path,full,sizeof(full))<0) return -1;
    long result=srv_statfs(full,&info);
    if(result<0) {
        errno=result==-1?EIO:(int)-result;
        return -1;
    }
    memset(buf, 0, sizeof(*buf));
    buf->f_bsize = info.block_size;
    buf->f_frsize = info.block_size;
    buf->f_blocks = info.blocks;
    buf->f_bfree = info.blocks_free;
    buf->f_bavail = info.blocks_available;
    buf->f_files = info.files;
    buf->f_ffree = info.files_free;
    buf->f_favail = info.files_free;
    buf->f_namemax = 255;
    return 0;
}

int access(const char *path, int mode) {
    if ((mode & ~(R_OK | W_OK | X_OK)) != 0) {
        errno = EINVAL;
        return -1;
    }
    char full[POSIX_PATH_MAX];
    if (__posix_make_path(path,full,sizeof(full))<0)return -1;
    long result=srv_syscall3(SYS_PROCESS_CREDENTIALS,SRV_PROCESS_CREDENTIALS_ACCESS,(long)full,mode);
    if(result<0) {
        errno=(int)-result;
        return -1;
    }
    return 0;
}

int isatty(int fd) {
    struct termios termios;
    int saved_errno = errno;
    if (tcgetattr(fd, &termios) == 0) {
        errno = saved_errno;
        return 1;
    }
    if(fcntl(fd,F_GETFD)<0) errno=EBADF;
    else errno=ENOTTY;
    return 0;
}

int ftruncate(int fd, off_t length) {
    if (length < 0) {
        errno = EINVAL;
        return -1;
    }
    long result=srv_ftruncate(fd,(uint64_t)length);
    (void)__posix_signal_dispatch_pending();
    if (result < 0) {
        errno = result < -1 ? (int)-result : EBADF;
        return -1;
    }
    return 0;
}

int ftruncate64(int fd, off_t length) {
    return ftruncate(fd, length);
}

int truncate(const char *path, off_t length) {
    if (length < 0) {
        errno = EINVAL;
        return -1;
    }
    int fd = open(path, O_RDWR);
    if (fd < 0) {
        return -1;
    }
    int result = ftruncate(fd, length);
    int saved_errno = errno;
    if (close(fd) < 0 && result == 0) {
        return -1;
    }
    errno = saved_errno;
    return result;
}

int chmod(const char *path, mode_t mode) {
    char full[POSIX_PATH_MAX];
    if (__posix_make_path(path, full, sizeof(full)) < 0) {
        return -1;
    }
    long result=srv_chmod(full,mode);
    if(result<0) {
        errno=result==-1?EIO:(int)-result;
        return -1;
    }
    return 0;
}

int fchmod(int fd, mode_t mode) {
    if (srv_fchmod(fd, mode) < 0) {
        errno = EBADF;
        return -1;
    }
    return 0;
}

mode_t umask(mode_t mask) {
    return (mode_t)srv_syscall1(SYS_UMASK,mask&0777);
}

int unlink(const char *path) {
    char full[POSIX_PATH_MAX];
    if (__posix_make_path(path, full, sizeof(full)) < 0) {
        return -1;
    }
    long result=srv_unlink(full);
    if (result < 0) {
        if (srv_unix_unlink(full) == 0) {
            return 0;
        }
        errno = result < -1 ? (int)-result : EIO;
        return -1;
    }
    return 0;
}

int link(const char *old_path, const char *new_path) {
    if(!old_path || !new_path) { errno=EFAULT;return -1; }
    long result=srv_path_context(SRV_PATH_HARDLINK,old_path,(char *)new_path,0);
    if(result<0) { errno=(int)-result;return -1; }
    return 0;
}

int symlink(const char *target, const char *link_path) {
    if(!target || !link_path) { errno=EFAULT;return -1; }
    long result=srv_path_context(SRV_PATH_SYMLINK,link_path,(char *)target,0);
    if(result==SRV_ERR_NOTSUP) { errno=ENOSYS;return -1; }
    if(result<0) { errno=(int)-result;return -1; }
    return 0;
}

int chown(const char *path, uid_t owner, gid_t group) {
    char full[POSIX_PATH_MAX];
    if(__posix_make_path(path,full,sizeof(full))<0)return -1;
    long result=srv_syscall4(SYS_PROCESS_CREDENTIALS,SRV_PROCESS_CREDENTIALS_CHOWN,(long)full,
        owner==(uid_t)-1?-1L:(long)owner,group==(gid_t)-1?-1L:(long)group);
    if(result<0) {
        errno=(int)-result;
        return -1;
    }
    return 0;
}

int lchown(const char *path, uid_t owner, gid_t group) {
    return chown(path, owner, group);
}

int fchown(int fd, uid_t owner, gid_t group) {
    if(geteuid()!=0) { errno=EPERM;return -1; }
    struct stat st;
    if (fstat(fd, &st) < 0) {
        return -1;
    }
    if ((owner != (uid_t)-1 && owner != st.st_uid) || (group != (gid_t)-1 && group != st.st_gid)) {
        errno = ENOTSUP;
        return -1;
    }
    return 0;
}

int mkostemp(char *template_path, int flags) {
    size_t length;
    size_t suffix;
    if ((flags & ~(O_CLOEXEC | O_NONBLOCK | O_APPEND)) != 0) {
        errno = EINVAL;
        return -1;
    }
    if (template_path == 0) {
        errno = EINVAL;
        return -1;
    }
    length = strlen(template_path);
    if (length < 6) {
        errno = EINVAL;
        return -1;
    }
    suffix = length - 6;
    for (size_t i = suffix; i < length; i++) {
        if (template_path[i] != 'X') {
            errno = EINVAL;
            return -1;
        }
    }
    for (uint64_t attempt = 0; attempt < 10000; attempt++) {
        uint64_t value = ((uint64_t)getpid() * 1103515245u + attempt * 2654435761u) % 1000000u;
        for (size_t digit = 0; digit < 6; digit++) {
            template_path[suffix + 5 - digit] = (char)('0' + (value % 10));
            value /= 10;
        }
        int fd = open(template_path, O_RDWR | O_CREAT | O_EXCL | flags, 0600);
        if (fd >= 0) {
            (void)fchmod(fd, 0600);
            return fd;
        }
        if(errno!=EEXIST) return -1;
    }
    errno = EEXIST;
    return -1;
}

int mkstemp(char *template_path) {
    return mkostemp(template_path, 0);
}

int mkstemp64(char *template_path) {
    return mkstemp(template_path);
}

char *mkdtemp(char *template_path) {
    if (template_path == 0) {
        errno = EINVAL;
        return 0;
    }
    size_t length = strlen(template_path);
    if (length < 6) {
        errno = EINVAL;
        return 0;
    }
    size_t suffix = length - 6;
    for (size_t i = suffix; i < length; i++) {
        if (template_path[i] != 'X') {
            errno = EINVAL;
            return 0;
        }
    }
    for (uint64_t attempt = 0; attempt < 10000; attempt++) {
        uint64_t value = ((uint64_t)getpid() * 1103515245u + attempt * 2654435761u) % 1000000u;
        for (size_t digit = 0; digit < 6; digit++) {
            template_path[suffix + 5 - digit] = (char)('0' + (value % 10));
            value /= 10;
        }
        if (mkdir(template_path, 0700) == 0) {
            return template_path;
        }
        if(errno!=EEXIST) return NULL;
    }
    errno = EEXIST;
    return 0;
}

int mkdir(const char *path, mode_t mode) {
    char full[POSIX_PATH_MAX];
    long result=srv_path_context(SRV_PATH_RESOLVE_DIRECTORY,path,full,sizeof(full));
    if(result<0) { errno=result==SRV_ERR_RANGE?ENAMETOOLONG:(int)-result;return -1; }
    result=srv_syscall2(SYS_MKDIR_MODE,(long)full,mode&07777);
    if(result<0) { errno=result<-1?(int)-result:EIO;return -1; }
    return 0;
}

int rmdir(const char *path) {
    char full[POSIX_PATH_MAX];
    if (__posix_make_path(path, full, sizeof(full)) < 0) {
        return -1;
    }
    long result=srv_rmdir(full);
    if (result < 0) {
        errno = result < -1 ? (int)-result:EIO;
        return -1;
    }
    return 0;
}

int rename(const char *old_path, const char *new_path) {
    char old_full[POSIX_PATH_MAX];
    char new_full[POSIX_PATH_MAX];
    if (__posix_make_path(old_path, old_full, sizeof(old_full)) < 0 ||
        __posix_make_path(new_path, new_full, sizeof(new_full)) < 0) {
        return -1;
    }
    long result=srv_rename(old_full,new_full);
    if (result < 0) {
        errno = result < -1 ? (int)-result:EIO;
        return -1;
    }
    return 0;
}

static int convert_file_times(const struct timespec times[2],uint64_t values[2]) {
    for(unsigned i=0;i<2;i++) {
        if(!times || times[i].tv_nsec==UTIME_NOW) values[i]=SRV_TIME_NOW;
        else if(times[i].tv_nsec==UTIME_OMIT) values[i]=SRV_TIME_OMIT;
        else {
            if(times[i].tv_nsec<0 || times[i].tv_nsec>=1000000000) { errno=EINVAL;return -1; }
            if(times[i].tv_sec<0) { errno=EOVERFLOW;return -1; }
            /* The persistent metadata clock has one-second resolution. */
            values[i]=(uint64_t)times[i].tv_sec;
        }
    }
    return 0;
}
int futimens(int fd,const struct timespec times[2]) {
    uint64_t values[2];if(convert_file_times(times,values)<0) return -1;
    long result=srv_futime(fd,values[0],values[1]);
    if(result<0) { errno=result < -1 ? (int)-result:EBADF;return -1; }
    return 0;
}
int __posix_at_path(int fd,const char *path,char *out,size_t capacity);
int utimensat(int fd,const char *path,const struct timespec times[2],int flags) {
    if(flags&~AT_SYMLINK_NOFOLLOW) { errno=EINVAL;return -1; }
    uint64_t values[2];if(convert_file_times(times,values)<0) return -1;
    char full[POSIX_PATH_MAX];
    if(__posix_at_path(fd,path,full,sizeof(full))<0) return -1;
    long result=(flags&AT_SYMLINK_NOFOLLOW)
        ? srv_path_context(SRV_PATH_LUTIME,full,(char *)values,sizeof(values))
        : srv_utime(full,values[0],values[1]);
    if(result<0) { errno=result < -1 ? (int)-result:ENOENT;return -1; }
    return 0;
}

int posix_fadvise64(int fd, off_t offset, off_t length, int advice) {
    (void)offset;
    (void)length;
    (void)advice;
    struct stat st;
    return fstat(fd, &st) == 0 ? 0 : errno;
}

pid_t getpid(void) {
    return (pid_t)srv_getpid();
}

pid_t getppid(void) {
    return (pid_t)srv_getppid();
}

pid_t getpgrp(void) {
    long result = srv_proc_control(SRV_PROC_GET_PGROUP, 0, 0);
    if (result <= 0) {
        errno = ESRCH;
        return -1;
    }
    return (pid_t)result;
}

int setpgid(pid_t pid, pid_t pgid) {
    if (pid < 0 || pgid < 0) {
        errno = EINVAL;
        return -1;
    }
    long result = srv_proc_control(SRV_PROC_SET_PGROUP, (uint64_t)pid, (uint64_t)pgid);
    if (result < 0) {
        errno = ESRCH;
        return -1;
    }
    return 0;
}

pid_t getsid(pid_t pid) {
    if (pid < 0) {
        errno = EINVAL;
        return -1;
    }
    long result = srv_proc_control(SRV_PROC_GET_SESSION, (uint64_t)pid, 0);
    if (result <= 0) {
        errno = ESRCH;
        return -1;
    }
    return (pid_t)result;
}

pid_t setsid(void) {
    long result = srv_proc_control(SRV_PROC_SET_SESSION, 0, 0);
    if (result <= 0) {
        errno = EPERM;
        return -1;
    }
    return (pid_t)result;
}

void _exit(int status) {
    srv_exit(status);
    for (;;) {
    }
}

void *sbrk(intptr_t increment) {
    uint64_t previous = 0;
    if (srv_sbrk((int64_t)increment, &previous) < 0) {
        errno = ENOMEM;
        return (void *)-1;
    }
    return (void *)(uintptr_t)previous;
}

int brk(void *address) {
    uint64_t current = 0;
    if (srv_sbrk(0, &current) < 0) {
        errno = ENOMEM;
        return -1;
    }
    intptr_t delta = (intptr_t)((uintptr_t)address - current);
    return sbrk(delta) == (void *)-1 ? -1 : 0;
}
