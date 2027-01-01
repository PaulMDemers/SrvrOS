#ifndef SRVROS_USER_SYS_H
#define SRVROS_USER_SYS_H

#include <stddef.h>
#include <stdint.h>
#include <srvros/device_abi.h>
#include <srvros/wifi_abi.h>
long srv_wifi_snapshot(uint64_t owner,struct srv_wifi_snapshot *);
long srv_wifi_select(const struct srv_wifi_select *);
long srv_wifi_join(const struct srv_wifi_join *);
long srv_wifi_join_save(const struct srv_wifi_join *);
long srv_wifi_rescan(const struct srv_wifi_select *);
long srv_wifi_forget(const struct srv_wifi_select *);
long srv_wifi_connect(const struct srv_wifi_select *);
long srv_wifi_disconnect(const struct srv_wifi_select *);
#include <srvros/thermal_abi.h>
#include <srvros/smc_abi.h>
#include <srvros/scheduler_abi.h>
#include <srvros/battery_abi.h>
#include <srvros/battery_control_abi.h>
long srv_battery_control(unsigned operation,uint64_t expected_epoch,struct srv_battery_control *out);
long srv_battery_status(struct srv_battery_status *out);

#include <srvros/syscall_numbers.h>
#include <srvros/session_scope.h>
#include <srvros/file_stream.h>
#include <srvros/file_verify.h>
#include <srvros/mount_snapshot.h>
long srv_file_verify(const struct srv_file_verify_request *request);
long srv_file_stream(const struct srv_file_stream_request *request);
long srv_session_scope(unsigned operation,uint64_t token,void *payload);
long srv_poweroff(unsigned operation);

#define SRV_STDIN 0
#define SRV_STDOUT 1
#define SRV_STDERR 2
#define SRV_EXEC_GROUP_SELF UINT64_MAX

struct srv_process_info {
    uint64_t abi_version;
    uint64_t struct_size;
    uint64_t pid;
    char name[64];
    char state[24];
    uint64_t parent_pid;
    uint64_t user_mapped_bytes; /* Private mapped user pages; excludes kernel and shared surfaces. */
};

struct srv_stat {
    uint64_t abi_version;
    uint64_t struct_size;
    uint64_t size;
    uint64_t type;
    uint64_t inode;
    uint64_t mode;
    uint64_t nlink;
    uint64_t uid;
    uint64_t gid;
    uint64_t atime;
    uint64_t mtime;
    uint64_t ctime;
    uint64_t blksize;
    uint64_t blocks;
    uint64_t device; /* Runtime mount ID. Compare together with inode. */
};

struct srv_fsinfo {
    uint64_t abi_version;
    uint64_t struct_size;
    uint64_t block_size;
    uint64_t blocks;
    uint64_t blocks_free;
    uint64_t blocks_available;
    uint64_t files;
    uint64_t files_free;
    char filesystem[16];
    char mountpoint[160];
};

struct srv_pollfd {
    int32_t fd;
    int16_t events;
    int16_t revents;
};

struct srv_spawn_file_action;

struct srv_exec_request {
    const char *path;
    char *const *argv;
    char *const *envp;
    uint64_t flags;
    int64_t stdin_fd;
    int64_t stdout_fd;
    int64_t stderr_fd;
    uint64_t process_group;
    uint64_t foreground;
    const struct srv_spawn_file_action *file_actions;
    uint64_t file_action_count;
    uint64_t signal_mask;
    uint64_t signal_default;
};

struct srv_spawn_file_action {
    uint32_t type;
    int32_t reserved;
    int64_t fd;
    int64_t new_fd;
    const char *path;
    uint64_t open_flags;
};

long srv_scheduler_status(struct srv_scheduler_status *out);
long srv_sched_trace(unsigned operation,struct srv_sched_trace *out);
long srv_smc_status(struct srv_smc_status *out);
long srv_thermal_status(struct srv_thermal_status *out);
long srv_device_list(unsigned kind,uint64_t index,struct srv_device_info *info);
long srv_syscall0(long number);
long srv_syscall1(long number, long arg0);
long srv_syscall2(long number, long arg0, long arg1);
long srv_syscall3(long number, long arg0, long arg1, long arg2);
long srv_syscall4(long number, long arg0, long arg1, long arg2, long arg3);
long srv_syscall5(long number, long arg0, long arg1, long arg2, long arg3, long arg4);
long srv_syscall6(long number, long arg0, long arg1, long arg2, long arg3, long arg4, long arg5);

size_t srv_strlen(const char *text);
long srv_write(int fd, const void *buffer, size_t length);
long srv_read(int fd, void *buffer, size_t length);
long srv_pread(int fd, void *buffer, size_t length, int64_t offset);
long srv_pwrite(int fd, const void *buffer, size_t length, int64_t offset);
long srv_open(const char *path);
long srv_open_mode(const char *path, uint64_t flags);
long srv_close(int fd);
long srv_dup(int fd);
long srv_dup2(int old_fd, int new_fd);
long srv_pipe(int fds[2]);
long srv_pipe_pair(int fds[2]);
long srv_pipe_pair_flags(int fds[2],uint64_t flags);
/* Returns master, slave descriptors for an isolated terminal session. */
long srv_pty_create(int fds[2]);
long srv_pipe_send_rights(int fd, const int *fds, size_t count);
long srv_pipe_recv_rights(int fd, int *fds, size_t capacity, uint64_t *flags_out);
long srv_pipe_recvmsg_message(int fd, const struct srv_pipe_message_layout *layout, struct srv_pipe_message *message);
long srv_pipe_sendmsg_message(int fd, const struct srv_pipe_message_layout *layout, const struct srv_pipe_message *message);
long srv_unix_bind(const char *path);
long srv_unix_listen(int fd, size_t backlog);
long srv_unix_connect(const char *path);
long srv_unix_accept(int fd);
long srv_unix_unlink(const char *path);
/* Per-image queues. A zero mask removes the native descriptor.
 * Negative results are SRV_ERR_* values. Timeout is in milliseconds. */
long srv_event_create(void);
long srv_event_set(long queue, int fd, unsigned events, uint64_t token);
long srv_event_wait(long queue, struct srv_event *events, size_t capacity, int64_t timeout_ms);
long srv_event_close(long queue);
/* Add returns a positive ID. SRV_WATCH_READY_FD stays readable until
 * drained. Next returns 1 for a record, 0 if empty or a negative error.
 * Queue-wide overflow has watch ID zero. Rescan after overflow. */
long srv_watch_add(long queue, const char *path, unsigned flags);
long srv_watch_remove(long queue, long watch);
long srv_watch_next(long queue, struct srv_watch_event *out);
long srv_poll(struct srv_pollfd *fds, size_t nfds, int64_t timeout_ms);
long srv_fcntl(int fd, int command, uint64_t flags);
/* Capacity only; refusal leaves ordinary writes available and unchanged. */
long srv_file_reserve_append_ram(int fd,uint64_t capacity);
long srv_ftruncate(int fd, uint64_t length);
long srv_fsync(int fd);
long srv_sync(void);
long srv_tty_getattr(int fd, struct srv_termios *termios);
long srv_tty_setattr(int fd, int actions, const struct srv_termios *termios);
long srv_ioctl(int fd, uint64_t request, void *argument);
long srv_seek(int fd, int64_t offset, uint64_t whence);
long srv_fstat(int fd, struct srv_stat *info);
long srv_chmod(const char *path, uint64_t mode);
long srv_fchmod(int fd, uint64_t mode);
long srv_sbrk(int64_t increment, uint64_t *previous_out);
long srv_mmap(void *address, size_t length, int protection, int flags, int fd, int64_t offset);
long srv_munmap(void *address, size_t length);
long srv_discard_pages(void *address, size_t length);
long srv_mprotect(void *address, size_t length, int protection);
long srv_msync(void *address, size_t length, int flags);
/* Whole-file replacement, copied before filesystem mutation; no preliminary
 * truncation. Returns bytes or -1. Sync separately for the durability boundary. */
long srv_fs_replace(const char *path, const void *buffer, size_t length);
long srv_fs_write(const char *path, const void *buffer, size_t length);
long srv_fs_append(const char *path, const void *buffer, size_t length);
long srv_stat(const char *path, struct srv_stat *info);
long srv_statfs(const char *path, struct srv_fsinfo *info);
long srv_usb_volume(unsigned index, unsigned eject_generation);
long srv_get_mount_snapshot(struct srv_mount_snapshot *snapshot);
long srv_sdxc_control(unsigned operation);
long srv_unlink(const char *path);
long srv_mkdir(const char *path);
long srv_rmdir(const char *path);
long srv_rename(const char *old_path, const char *new_path);
long srv_file_change(const struct srv_file_change *request);
long srv_list(uint64_t index, char *path_buffer, size_t path_capacity, uint64_t *size_out);
long srv_spawn(const char *path);
long srv_spawn_args(const char *path, const char *args);
long srv_spawn_args_redirect(const char *path, const char *args, const char *stdout_path, int append);
long srv_spawn_bg(const char *path);
long srv_spawn_bg_args(const char *path, const char *args);
long srv_spawn_bg_args_fds(const char *path, const char *args, int stdin_fd, int stdout_fd);
long srv_exec(const struct srv_exec_request *request);
long srv_execve(const char *path, char *const argv[], char *const envp[]);
long srv_proc_list(uint64_t index, struct srv_process_info *info);
long srv_proc_exit_status(uint64_t pid, uint64_t *status_out);
long srv_kill(int64_t pid);
long srv_kill_signal(int64_t pid, uint64_t signal);
long srv_signal_config(uint64_t signal, uint64_t action);
long srv_signal_poll(uint64_t *signal_out);
long srv_signal_pending(uint64_t *mask_out);
long srv_signal_mask(uint64_t how, uint64_t set, uint64_t *oldset_out);
long srv_signal_consume(uint64_t mask, uint64_t *signal_out);
long srv_meminfo(struct srv_meminfo *info);
/* Free bytes above the user-page floor. A negative result means unavailable. */
long srv_user_memory_available(void);
long srv_random(void *buffer, size_t length, uint64_t flags);
long srv_utime(const char *path, uint64_t atime, uint64_t mtime);
long srv_futime(int fd, uint64_t atime, uint64_t mtime);
long srv_proc_group(uint64_t pid, uint64_t group, int foreground);
long srv_proc_control(uint64_t operation, uint64_t pid, uint64_t value);
long srv_wait(uint64_t pid, uint64_t *status_out, uint64_t flags);
long srv_net_dhcp(void);
long srv_net_status(void);
long srv_net_dns(const char *name, uint32_t *ip_out);
long srv_net_list(uint64_t index, struct srv_net_info *info);
long srv_net_status_info(struct srv_net_status_info *info);
long srv_net_arp_list(uint64_t index, struct srv_arp_info *info);
long srv_net_ping(uint32_t remote_ip, uint16_t sequence, uint64_t timeout_ticks, uint64_t *elapsed_ticks_out);
long srv_net_listen(uint16_t port);
long srv_net_connect(uint32_t remote_ip, uint16_t remote_port, uint64_t flags);
/* Matched kernel/SDK finite backend opt-ins, not end-to-end nonblocking calls:
 * normal ISR/I/O admission still applies. connect_try negotiates TCP_TRY v1
 * before CACHE_ONLY; old kernels return NOTSUP without a legacy connect.
 * Returns a native FD in SYN_SENT (not a POSIX pseudo socket); route cache must
 * already exist, and FD status flags are unchanged. Use net_error and explicit
 * finite sends; ordinary read/write/connect APIs retain their wait semantics.
 * respond_try copies at most TCP_TRY_COPY_MAX bytes and admits <=one segment,
 * returning positive partial admission, AGAIN before output for no credit, or
 * an error (no retry permission after transport refusal). Original transaction
 * deadlines, real process/timer service and protocol/DMA retirement are caller
 * responsibilities. Neither wrapper creates an isolated process/service scope. */
long srv_net_connect_try(uint32_t remote_ip, uint16_t remote_port);
long srv_net_respond_try(int fd, const void *buffer, size_t length);
long srv_net_accept(int listener_fd, char *buffer, size_t capacity, uint64_t *length_out);
long srv_socket_try_io(int fd, uint64_t operation, void *buffer, size_t length, struct srv_socket_peer *peer);
long srv_net_udp_open(void);
long srv_net_udp_bind(int fd, uint16_t port);
long srv_net_udp_sendto(int fd, uint32_t remote_ip, uint16_t remote_port, const void *buffer, size_t length);
long srv_net_udp_recvfrom(int fd, void *buffer, size_t capacity, uint32_t *remote_ip_out, uint16_t *remote_port_out);
long srv_net_sockname(int fd, uint32_t *ip_out, uint16_t *port_out);
long srv_net_peername(int fd, uint32_t *ip_out, uint16_t *port_out);
long srv_net_shutdown(int fd, int how);
long srv_net_error(int fd);
long srv_net_peek(int fd, void *buffer, size_t capacity);
long srv_getpid(void);
long srv_getppid(void);
long srv_directory(uint64_t operation,int fd,void *out,size_t capacity);
long srv_path_context(uint64_t operation,const char *path,char *out,size_t capacity);
long srv_exepath(char *buffer, size_t capacity);
long srv_ticks(void);
long srv_monotonic_us(void);
long srv_realtime_us(void);
long srv_sleep_ticks(uint64_t ticks);
/* Wait for queued pointer input or one tick; 1 ready, 0 timeout, negative error. */
long srv_pointer_wait(void);
long srv_thread_create(uint64_t entry, uint64_t arg, uint64_t stack_top, uint64_t flags);
/* Workers never return. The initial thread waits for all workers, then returns
 * zero solely for the libc exit(0) cleanup handoff; callers must terminate. */
long srv_thread_exit(uint64_t value);
long srv_thread_join(uint64_t tid, uint64_t *value_out);
long srv_thread_self(void);
long srv_thread_detach(uint64_t tid);
long srv_thread_status(uint64_t tid);
long srv_thread_signal(uint64_t tid,uint64_t signal);
long srv_rlimit(uint64_t resource,const struct srv_rlimit *set,struct srv_rlimit *out);
long srv_cpu_stats(uint64_t index,struct srv_cpu_stats *out);
long srv_usage(int64_t who,struct srv_usage *out);
long srv_futex_wait(uint32_t *address, uint32_t expected, uint64_t timeout_ticks);
long srv_futex_wake(uint32_t *address, uint64_t max_count);
void srv_puts(const char *text);
void srv_exit(int status);
void srv_yield(void);

#endif
