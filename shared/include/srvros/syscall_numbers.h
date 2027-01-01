#include <srvros/io_limits.h>
#ifndef SRVROS_SYSCALL_NUMBERS_H
#define SRVROS_SYSCALL_NUMBERS_H

#include <srvros/path_limits.h>
#include <stdint.h>

#define SYS_WRITE 1
#define SYS_EXIT 2
#define SYS_OPEN 3
#define SYS_READ 4
#define SYS_CLOSE 5
#define SYS_LIST 6
#define SYS_SPAWN 7
#define SYS_NET_LISTEN 8
#define SYS_NET_ACCEPT 9
#define SYS_FS_WRITE 10
#define SYS_CONSOLE_INFO 11
#define SYS_CONSOLE_CLEAR 12
#define SYS_CONSOLE_GOTOXY 13
#define SYS_KEY_SCAN 14
#define SYS_GFX_INFO 15
#define SYS_GFX_PUT_PIXEL 16
#define SYS_GFX_FILL_RECT 17
#define SYS_MOUSE_SCAN 18
#define SYS_SPAWN_BG 19
#define SYS_GUI_REGISTER 20
#define SYS_GUI_SEND 21
#define SYS_GUI_RECV 22
#define SYS_YIELD 23
#define SYS_SPAWN_ARGS 24
/* SYS_PROC_LIST selector: low63 bits are a PID; result>0 means one snapshot. */
#define SRV_PROC_LIST_BY_PID (1ull<<63)
#define SYS_PROC_LIST 25
#define SYS_KILL 26
#define SYS_SPAWN_BG_ARGS 27
#define SYS_STAT 28
#define SYS_FS_APPEND 29
#define SYS_SEEK 30
#define SYS_SPAWN_ARGS_REDIRECT 31
#define SYS_UNLINK 32
#define SYS_OPEN_MODE 33
#define SYS_WAIT 34
#define SYS_MKDIR 35
#define SYS_NET_DHCP 36
#define SYS_RENAME 37
#define SYS_RMDIR 38
#define SYS_NET_STATUS 39
#define SYS_NET_DNS 40
#define SYS_GETPID 41
#define SYS_TICKS 42
#define SYS_SLEEP_TICKS 43
#define SYS_FSTAT 44
#define SYS_SBRK 45
#define SYS_DUP 46
#define SYS_DUP2 47
#define SYS_PIPE 48
#define SYS_SPAWN_BG_ARGS_FDS 49
#define SYS_POLL 50
#define SYS_FCNTL 51
#define SYS_FTRUNCATE 52
#define SYS_FSYNC 53
#define SYS_EXEC 54
#define SYS_TTY_GETATTR 55
#define SYS_TTY_SETATTR 56
#define SYS_IOCTL 57
#define SYS_CHMOD 58
#define SYS_FCHMOD 59
#define SYS_STATFS 60
#define SYS_PROC_GROUP 61
#define SYS_MMAP 62
#define SYS_MUNMAP 63
#define SYS_MPROTECT 64
#define SYS_MSYNC 65
#define SYS_NET_CONNECT 66
#define SYS_NET_UDP_OPEN 67
#define SYS_NET_UDP_BIND 68
#define SYS_NET_UDP_SENDTO 69
#define SYS_NET_UDP_RECVFROM 70
#define SYS_NET_SOCKNAME 71
#define SYS_NET_PEERNAME 72
#define SYS_NET_SHUTDOWN 73
#define SYS_NET_ERROR 74
#define SYS_NET_LIST 75
#define SYS_NET_STATUS_INFO 76
#define SYS_NET_ARP_LIST 77
#define SYS_NET_PING 78
#define SYS_THREAD_CREATE 79
#define SYS_THREAD_EXIT 80
#define SYS_THREAD_JOIN 81
#define SYS_THREAD_SELF 82
#define SYS_THREAD_DETACH 83
#define SYS_THREAD_STATUS 84
#define SYS_FUTEX_WAIT 85
#define SYS_FUTEX_WAKE 86
#define SYS_SYNC 87
#define SYS_SIGNAL_CONFIG 88
#define SYS_SIGNAL_POLL 89
#define SYS_PIPE_PAIR 90
#define SYS_MEMINFO 91
#define SYS_RANDOM 92
#define SYS_UTIME 93
#define SYS_FUTIME 94
#define SYS_GETPPID 95
#define SYS_EXEPATH 96
#define SYS_NET_PEEK 97
#define SYS_PIPE_SEND_RIGHTS 98
#define SYS_PIPE_RECV_RIGHTS 99
#define SYS_UNIX_BIND 100
#define SYS_UNIX_LISTEN 101
#define SYS_UNIX_CONNECT 102
#define SYS_UNIX_ACCEPT 103
#define SYS_UNIX_UNLINK 104
#define SYS_PROC_CONTROL 105
#define SYS_SIGNAL_PENDING 106
#define SYS_SIGNAL_MASK 107
#define SYS_SIGNAL_CONSUME 108
#define SYS_GFX_BLIT_RECT 109
#define SYS_GUI_SURFACE_CREATE 110
#define SYS_GUI_SURFACE_DESTROY 111
#define SYS_GUI_SURFACE_BLIT 112
#define SYS_GUI_SURFACE_COPY 113
#define SYS_GFX_CONSOLE_MUTE 114
#define SYS_GFX_CONSOLE_MUTED 115
#define SYS_PROC_EXIT_STATUS 116
/* Report completion of this process's startup (used by system init). */
#define SYS_PROC_READY 117
#define SYS_MONOTONIC_US 118
#define SYS_GUI_KEYBOARD_MODE 119
#define SYS_GUI_KEYBOARD_READ 120
#define SYS_PTY_CREATE 121
#define SYS_REALTIME_US 122
#define SYS_FILE_CHANGE 123
#define SYS_GUI_POINTER_CONFIG 124
#define SYS_GUI_BRIGHTNESS 125
#define SYS_AUDIO_STREAM 130
#define SYS_GFX_BLIT_SCALED_RECT 131
#define SYS_SCHEDULER_STATUS 132
#define SYS_POINTER_WAIT 133
#define SYS_BATTERY_STATUS 134
#define SYS_BATTERY_CONTROL 135
#define SYS_GUI_WAIT 136
#define SYS_GUI_SERVER_WAIT 137
#define SYS_PREAD 138
#define SYS_PWRITE 139
#define SYS_THREAD_SIGNAL 140
#define SYS_USAGE 141
#define SYS_RLIMIT 142
#define SYS_FORK 143
#define SYS_PATH_CONTEXT 144
#define SYS_DIRECTORY 145
#define SYS_UMASK 146
#define SYS_MKDIR_MODE 147
#define SYS_VECTOR_IO 148
#define SYS_PIPE2 149
#define SYS_DUP3 150
#define SYS_PIPE_PAIR_FLAGS 151
#define SYS_GUI_WAIT_IO 152
#define SYS_GUI_CANCEL_WAIT 153
#define SYS_SCHED_TRACE 154
#define SYS_SOCKET_TRY_IO 155
/* Explicit whole-frame presentation; ordinary framebuffer ABI stays intact. */
#define SYS_GFX_PRESENT_BEGIN 156
#define SYS_GFX_PRESENT 157
#define SYS_GFX_PRESENT_END 158
#define SYS_GFX_MODE_COUNT 159
#define SYS_GFX_MODE_GET 160
#define SYS_GFX_MODE_SET 161
#define SYS_PIPE_MESSAGE 162
#define SYS_SESSION_SCOPE 163
#include <srvros/signal_syscall_numbers.h>
#define SYS_FILE_STREAM 168
#define SYS_FILE_VERIFY 170 /* 169 is used by the active Wi-Fi device branch. */
#define SYS_PROCESS_CREDENTIALS 171
#define SYS_NET_IPV4_TTL 172
#define SYS_NET_UDP_BROADCAST 173
#define SYS_MOUNT_SNAPSHOT 174 /* Output pointer and exact v1 or v2 byte size. */
#define SYS_PRO81_LID_TRIAL 175 /* Compositor lid poll. 0 idle, 1 resumed, 2 deferred, negative unavailable. */
#define SYS_PRO81_SDXC 176 /* Operation argument; returns the SD slot state. */
#define SYS_POWEROFF 177
#define SYS_PRO81_LID_STATE 178 /* Signed-in desktop owner. 0 open, 1 closed, negative unavailable. */
#define SYS_DISCARD_PAGES 180 /* Private anonymous mapping or heap. */
#define SYS_EVENT_CREATE 181
#define SYS_EVENT_SET 182
#define SYS_EVENT_WAIT 183
#define SYS_EVENT_CLOSE 184
#define SYS_WATCH_ADD 185
#define SYS_WATCH_REMOVE 186
#define SYS_WATCH_NEXT 187
#define SYS_INOTIFY_INIT 188
#define SYS_INOTIFY_ADD 189
#define SYS_INOTIFY_REMOVE 190
#define SYS_USER_MEMORY_AVAILABLE 191 /* User-eligible bytes, no arguments or reservation. */
#define SYS_CPU_STATS 192
#define SYS_NET_IPV6 193
#define SYS_NET_ROUTE 194
#define SYS_PROCESS_PRIORITY 195

/* One record per online CPU. Global load is in millionths of a runnable
 * thread. Interrupt time is currently charged to the interrupted context. */
struct srv_cpu_stats {
    uint64_t user_us, nice_us, system_us, idle_us;
    uint64_t load[3];
    uint32_t online, base_mhz;
    char model[48 + 1];
    uint8_t reserved[7];
};

#define SRV_WATCH_RECURSIVE 1u
#define SRV_WATCH_READY_FD (-3)
#define SRV_WATCH_CHANGE 1u
#define SRV_WATCH_CREATE 2u
#define SRV_WATCH_DELETE 3u
#define SRV_WATCH_FROM 4u
#define SRV_WATCH_TO 5u
#define SRV_WATCH_OVERFLOW 6u
#define SRV_WATCH_DEPTH 1024u
/* Extra producer information for Linux mask translation. */
#define SRV_WATCH_ATTRIB 7u
#define SRV_WATCH_OPEN 8u
#define SRV_WATCH_ACCESS 9u
#define SRV_WATCH_CLOSE_WRITE 10u
#define SRV_WATCH_CLOSE_READ 11u
#define SRV_WATCH_UNMOUNT 12u
#define SRV_WATCH_DIRECTORY 0x100u
struct srv_watch_event {
    uint64_t watch;
    uint32_t kind;
    uint32_t reserved;
    char name[SRV_PATH_MAX];
};

#define SRV_EVENT_BATCH 64
struct srv_event {
    uint64_t token;
    int32_t fd;
    uint16_t events;
    uint16_t reserved;
};
#define SYS_USB_VOLUME 179 /* Slot index, expected generation (0 to query). */
#define SRV_POWEROFF_QUERY 0
#define SRV_POWEROFF_REQUEST 1
/* SYS_POWEROFF operations reserved for the primary desktop thread.
 * A successful request queues suspend. The caller keeps servicing Home. */
#define SRV_SLEEP_QUERY 2
#define SRV_SLEEP_REQUEST 3

/* Device branch Wi-Fi call moved from163;matched image required. */
#define SYS_WIFI 169
#define SRV_DIRECTORY_READ 0
#define SRV_DIRECTORY_PATH 1
#define SRV_DIRECTORY_CHDIR 2
struct srv_dirent { uint64_t inode,type; char name[SRV_NAME_MAX + 1]; };
/* Metadata and names from the same quiescent enumeration turn. Capacity is
 * bytes for 1..16 records; fills capacity unless EOF, or returns a negative
 * error. A short count (including zero) reaches EOF for this turn; concurrent
 * directory mutations retain unspecified enumeration order. */
#define SRV_DIRECTORY_READ_INFO_LEGACY 3
#define SRV_DIRECTORY_READ_INFO 4
#define SRV_DIRECTORY_BATCH_MAX 16
struct srv_dirent_info { struct srv_dirent entry; uint64_t size,modified,device; };
#define SRV_PATH_GETCWD 0
#define SRV_PATH_CHDIR 1
#define SRV_PATH_RESOLVE 2
#define SRV_PATH_RESOLVE_DIRECTORY 3
#define SRV_PATH_LSTAT 4     /* Versioned stat output, final link preserved. */
#define SRV_PATH_SYMLINK 6   /* Input link pathname, third argument target string. */
#define SRV_PATH_HARDLINK 7  /* Existing name, new name. */
#define SRV_PATH_LUTIME 9    /* Third argument points to two uint64_t timestamps. */
#define SRV_PATH_REALPATH 8  /* Canonical absolute path of an existing entry. */
#define SRV_PATH_READLINK 5  /* Raw target bytes, truncated to capacity. */
#define SYS_AUDIO 126
#define SYS_DEVICE_LIST 127
#define SYS_THERMAL_STATUS 128
#define SYS_SMC_STATUS 129

#define SRV_USAGE_SELF 0
#define SRV_USAGE_CHILDREN -1
#define SRV_USAGE_THREAD 1
struct srv_rlimit { uint64_t current, maximum; };
#define SRV_RLIMIT_FSIZE 1
#define SRV_RLIMIT_STACK 3
#define SRV_RLIMIT_CORE 4

struct srv_usage {
    uint64_t user_us, system_us, peak_mapped_bytes, resolution_us;
};

#define SRV_ABI_VERSION 1

struct srv_abi_header {
    uint64_t abi_version;
    uint64_t struct_size;
};

/* Guarded namespace changes used by file managers. A successful copy creates a
 * new destination from the supplied bounded snapshot; it never replaces one. */
#define SRV_FILE_RENAME 1
#define SRV_FILE_DELETE 2
#define SRV_FILE_COPY 3
/* Guarded source snapshot, copied inside the filesystem syscall gate. */
#define SRV_FILE_DUPLICATE 4
/* Publish one file under the namespace gate. Both identity fields zero
 * require an absent name. A replacement requires a complete snapshot. */
#define SRV_FILE_PUBLISH 5
/* Guarded regular-file unlink retains open descriptors, like SYS_UNLINK.
 * SRV_FILE_DELETE continues to reject open files and directories. */
#define SRV_FILE_UNLINK 6
#define SRV_FILE_DUPLICATE_MAX (16u * 1024u * 1024u)
#define SRV_FILE_CHANGED -2
#define SRV_FILE_EXISTS -3
#define SRV_FILE_BUSY -4
#define SRV_FILE_INVALID -5
#define SRV_FILE_LIMIT -6
struct srv_file_change {
    uint64_t abi_version,struct_size,operation;
    uint64_t expected_inode,expected_size,expected_mtime,expected_type;
    const char *path,*destination;
    const void *data;
    uint64_t length,expected_device;
};

#define SRV_TIME_NOW (UINT64_MAX-1)
#define SRV_TIME_OMIT UINT64_MAX

#define SRV_OPEN_READ 0x01
#define SRV_OPEN_WRITE 0x02
#define SRV_OPEN_CREATE 0x04
#define SRV_OPEN_TRUNC 0x08
#define SRV_OPEN_APPEND 0x10
#define SRV_OPEN_NONBLOCK 0x20
#define SRV_OPEN_EXCL 0x40
#define SRV_OPEN_CLOEXEC 0x80
#define SRV_OPEN_DIRECTORY 0x100
#define SRV_OPEN_PERMISSIONS 0x200
#define SRV_OPEN_NOFOLLOW 0x400
#define SRV_OPEN_MODE_SHIFT 16
#define SRV_OPEN_MODE_MASK (07777ull << SRV_OPEN_MODE_SHIFT)

#define SRV_SPAWN_FILE_ACTION_DUP2 1
#define SRV_SPAWN_FILE_ACTION_CLOSE 2
#define SRV_SPAWN_FILE_ACTION_OPEN 3
#define SRV_SPAWN_FILE_ACTION_MAX 32

#define SRV_F_GETFD 1
#define SRV_F_SETFD 2
#define SRV_F_GETFL 3
#define SRV_F_SETFL 4
#define SRV_F_GETLK 5
#define SRV_F_SETLK 6
#define SRV_F_SETLKW 7
#define SRV_F_DUPFD 8
#define SRV_F_DUPFD_CLOEXEC 9
/* Gated capacity-only opt-in for a fresh exclusive empty write description.
 * Does not change visible length/offset/dirty state. Old kernels refuse this
 * command; callers may retain ordinary writes on any reservation failure. */
#define SRV_F_RESERVE_APPEND_RAM 10
#define SRV_FD_NONBLOCK 0x01
#define SRV_FD_CLOEXEC 0x02
#define SRV_FD_READ 0x04
#define SRV_FD_WRITE 0x08
#define SRV_FD_APPEND 0x10
/* Duplex pair creation and read-only endpoint status. */
#define SRV_FD_SEQPACKET 0x20

/* SYS_NET_CONNECT only, not a descriptor status flag. Requires NONBLOCK.
 * Old kernels may ignore unknown connect flags: negotiate TCP_TRY first. */
#define SRV_NET_CONNECT_CACHE_ONLY 0x100ull

#define SRV_F_RDLCK 1
#define SRV_F_WRLCK 2
#define SRV_F_UNLCK 3

struct srv_flock {
    int16_t type;
    int16_t whence;
    int32_t reserved;
    int64_t start;
    int64_t len;
    int64_t pid;
};

#define SRV_NCCS 32

#define SRV_TTY_IFLAG_ICRNL 0x00000001u
#define SRV_TTY_OFLAG_OPOST 0x00000001u
#define SRV_TTY_OFLAG_ONLCR 0x00000002u

#define SRV_TTY_LFLAG_ECHO 0x00000001u
#define SRV_TTY_LFLAG_ICANON 0x00000002u
#define SRV_TTY_LFLAG_ISIG 0x00000004u

#define SRV_TTY_VEOF 0
#define SRV_TTY_VEOL 1
#define SRV_TTY_VERASE 2
#define SRV_TTY_VINTR 3
#define SRV_TTY_VKILL 4
#define SRV_TTY_VTIME 5
#define SRV_TTY_VMIN 6
#define SRV_TTY_VSUSP 7
#define SRV_TTY_VQUIT 8
#define SRV_TTY_LFLAG_TOSTOP 0x08u
#define SRV_TTY_LFLAG_NOFLSH 0x10u

#define SRV_TCSANOW 0
#define SRV_TCSADRAIN 1
#define SRV_TCSAFLUSH 2

struct srv_termios {
    uint32_t iflag;
    uint32_t oflag;
    uint32_t cflag;
    uint32_t lflag;
    uint8_t cc[SRV_NCCS];
};

#define SRV_TIOCGPGRP 0x540Fu
#define SRV_TIOCSPGRP 0x5410u
#define SRV_TIOCGWINSZ 0x5413u
#define SRV_FIONREAD 0x541Bu
#define SRV_TIOCSWINSZ 0x5414u

#define SRV_PROC_GET_PGROUP 1
#define SRV_PROC_SET_PGROUP 2
#define SRV_PROC_GET_SESSION 3
#define SRV_PROC_SET_SESSION 4
#define SRV_PROC_GET_FOREGROUND_PGROUP 5
#define SRV_PROC_SET_FOREGROUND_PGROUP 6
/* Read-only probe. Argument 2 points to an absolute directory pathname. */
#define SRV_PROC_EXEC_TREE_BUSY 7

struct srv_winsize {
    uint16_t row;
    uint16_t col;
    uint16_t xpixel;
    uint16_t ypixel;
};

#define SRV_ERR_PERM -1
#define SRV_ERR_NOTSUP -95
#define SRV_ERR_NOENT -2
#define SRV_ERR_SRCH -3
#define SRV_ERR_INTR -4
#define SRV_ERR_IO -5
#define SRV_ERR_PIPE -32
#define SRV_ERR_2BIG -7
#define SRV_ERR_NOEXEC -8
#define SRV_ERR_ACCES -13
#define SRV_ERR_NOTDIR -20
#define SRV_ERR_BUSY -16
#define SRV_ERR_NOTEMPTY -39
#define SRV_ERR_XDEV -18
#define SRV_ERR_LOOP -40
#define SRV_ERR_MLINK -31
#define SRV_ERR_NAMETOOLONG -36
#define SRV_ERR_RANGE -34
#define SRV_ERR_NOLCK -37
#define SRV_ERR_BADF -9
#define SRV_ERR_AGAIN -11
#define SRV_ERR_NOMEM -12
#define SRV_ERR_FAULT -14
#define SRV_ERR_EXIST -17
#define SRV_ERR_ISDIR -21
#define SRV_ERR_INVAL -22
#define SRV_ERR_NFILE -23
#define SRV_ERR_MFILE -24
#define SRV_ERR_NOTTY -25
#define SRV_ERR_FBIG -27
#define SRV_ERR_NOSPC -28
#define SRV_ERR_SPIPE -29
#define SRV_ERR_OVERFLOW -75
#define SRV_ERR_MSGSIZE -90
#define SRV_ERR_ADDRINUSE -98

#define SRV_RIGHTS_MAX 4
#define SRV_PIPE_MESSAGE_SEND 0u
#define SRV_PIPE_MESSAGE_RECV 1u
#define SRV_PIPE_MESSAGE_MAX SRV_PIPE_BUF
#define SRV_PIPE_MESSAGE_AUX_MAX 256
#define SRV_PIPE_MSG_DONTWAIT 0x01u
#define SRV_PIPE_MSG_CLOEXEC 0x02u
#define SRV_PIPE_MSG_CTRUNC 0x04u
#define SRV_PIPE_MSG_PEEK 0x08u
#define SRV_PIPE_MSG_NOSIGNAL 0x10u
#define SRV_PIPE_MSG_TRUNC 0x20u

struct srv_pipe_message {
    int32_t fds[SRV_RIGHTS_MAX];
    uint32_t count;
    uint32_t flags;
};

struct srv_iovec;
/* Vectored transfer layout, never retained in a pipe queue. Control and
 * header ranges are validated on receive and ignored on send. */
struct srv_pipe_message_layout {
    const struct srv_iovec *iov;
    uint64_t iov_count;
    void *control;
    uint64_t control_length;
    void *header;
    uint64_t header_length;
};
#define SRV_MSG_CTRUNC 0x08

#define SRV_UNIX_PATH_MAX 108

#define SRV_NETERR_NONE 0
#define SRV_NETERR_RESET 104
#define SRV_NETERR_TIMEDOUT 110
#define SRV_NETERR_REFUSED 111
#define SRV_NETERR_INPROGRESS 115

#define SRV_NET_KIND_TCP_LISTENER 1
#define SRV_NET_KIND_TCP_CONNECTION 2
#define SRV_NET_KIND_UDP_SOCKET 3

#define SRV_NET_FLAG_PENDING 0x01
#define SRV_NET_FLAG_ACCEPTED 0x02
#define SRV_NET_FLAG_OUTBOUND 0x04
#define SRV_NET_FLAG_PEER_CLOSED 0x08
#define SRV_NET_FLAG_READ_CLOSED 0x10
#define SRV_NET_FLAG_WRITE_CLOSED 0x20
#define SRV_NET_FLAG_FIN_PENDING 0x40
#define SRV_NET_FLAG_RESET 0x80

#define SRV_NET_ABI_VERSION 1
#define SRV_NET_UDP_PAYLOAD_MAX 1472
#define SRV_IPV4_TTL_DEFAULT 64

/* SYS_NET_IPV4_TTL operands after the operation. Unused operands are zero.
 * GET returns the effective TTL. SET uses 0 to restore the default.
 * CONNECT and LISTEN take a nonzero TTL for the initial TCP packets. */
#define SRV_NET_TTL_PROBE 0u    /* No operands. Returns the default TTL. */
#define SRV_NET_TTL_GET 1u      /* fd */
#define SRV_NET_TTL_SET 2u      /* fd, ttl */
#define SRV_NET_TTL_CONNECT 3u  /* IPv4 address, port, nonblocking flag, ttl */
#define SRV_NET_TTL_LISTEN 4u   /* port, ttl */
#define SRV_NET_TTL_LISTEN_NEW 6u /* independent socket: port, ttl, loopback */
#define SRV_NET_TTL_LOOPBACK 5u /* listen on 127.0.0.1, port, ttl (0 for default) */

/* SYS_NET_UDP_BROADCAST takes an operation, native UDP fd, and value. */
#define SRV_NET_BROADCAST_GET 0u /* Pass value 0. Returns the enabled bit. */
#define SRV_NET_BROADCAST_SET 1u /* Pass 0 or 1. Returns 0 on success. */

struct srv_net_abi_header {
    uint64_t abi_version;
    uint64_t struct_size;
};

struct srv_net_info {
    uint64_t abi_version;
    uint64_t struct_size;
    uint64_t kind;
    uint64_t id;
    uint64_t pid;
    uint64_t state;
    uint64_t rx_queued;
    uint64_t rx_capacity;
    uint64_t tx_outstanding;
    uint64_t tx_available;
    uint64_t close_deadline;
    uint64_t last_activity_tick;
    uint32_t local_ip;
    uint32_t remote_ip;
    uint16_t local_port;
    uint16_t remote_port;
    uint16_t peer_window;
    uint16_t error;
    uint8_t flags;
    uint8_t reserved[7];
    char state_name[24];
};

#define SRV_NET_LINK_KNOWN 1u
#define SRV_NET_LINK_UP 2u
#define SRV_NET_LINK_FULL_DUPLEX 4u
#define SRV_NET_LINK_DUPLEX_KNOWN 8u
/* Active stack policy in srv_net_status_info, independent of carrier.
 * Session-owned connections must retire all sockets before disconnect. */
#define SRV_NET_LINK_CLIENT_ONLY 16u
#define SRV_NET_ADAPTER_MAX 4
#define SRV_NET_ADAPTER_ACTIVE 1u
/* Boot-local IDs, not persistent device identities. Link is cached by drivers. */
struct srv_net_adapter_info {
    uint32_t id;
    uint32_t flags;
    uint64_t link_flags;
    uint64_t link_speed_mbps;
    uint8_t mac[6];
    uint8_t reserved[2];
    char driver[32];
};
struct srv_net_status_info {
    uint64_t abi_version;
    uint64_t struct_size;
    uint64_t initialized;
    uint64_t worker_started;
    uint64_t dhcp_configured;
    uint64_t listener_count;
    uint64_t tcp_connection_count;
    uint64_t udp_socket_count;
    uint64_t pending_count;
    uint64_t tcp_connection_capacity;
    uint64_t tcp_time_wait_count;
    uint64_t tcp_table_full_drops;
    uint64_t tcp_time_wait_reaped;
    uint64_t tcp_close_timeout_ticks;
    uint64_t tcp_time_wait_ticks;
    uint64_t rx_frames;
    uint64_t tx_frames;
    uint64_t arp_packets;
    uint64_t ipv4_packets;
    uint64_t icmp_packets;
    uint64_t tcp_packets;
    uint64_t udp_packets;
    uint64_t http_requests;
    uint64_t accepted_requests;
    uint64_t completed_requests;
    uint64_t rx_worker_polls;
    uint64_t rx_worker_empty_polls;
    uint64_t rx_worker_packets;
    uint64_t rx_irq_wakeups;
    uint64_t rx_recovery_wakeups;
    uint64_t rx_signal_generation;
    uint32_t local_ip;
    uint32_t router_ip;
    uint32_t dns_ip;
    uint32_t arp_ip;
    uint8_t local_mac[6];
    uint8_t arp_mac[6];
    uint8_t arp_valid;
    uint8_t reserved[3];
    /* Appended v1 extension: a configured IPv4 address is not proof of link. */
    uint64_t link_flags;
    uint64_t link_speed_mbps; /* Zero when unavailable/down. */
    /* Size-negotiated extension. Only ACTIVE owns the IP/socket state above. */
    uint64_t adapter_count;
    struct srv_net_adapter_info adapters[SRV_NET_ADAPTER_MAX];
};

struct srv_arp_info {
    uint64_t abi_version;
    uint64_t struct_size;
    uint32_t ip;
    uint8_t mac[6];
    uint8_t reserved[2];
    uint64_t updated_tick;
};

struct srv_meminfo {
    uint64_t abi_version;
    uint64_t struct_size;
    uint64_t total_bytes;
    uint64_t free_bytes;
    uint64_t used_bytes;
    uint64_t page_size;
};

#define SRV_WAIT_NOHANG 0x01
#define SRV_WAIT_POSIX 0x02
#define SRV_WAIT_CONTINUED 0x08
#define SRV_WAIT_UNTRACED 0x04

#define SRV_SIGNAL_HUP 1
#define SRV_SIGNAL_WINCH 28
#define SRV_SIGNAL_INT 2
#define SRV_SIGNAL_QUIT 3
#define SRV_SIGNAL_ILL 4
#define SRV_SIGNAL_FPE 8
#define SRV_SIGNAL_ABRT 6
#define SRV_SIGNAL_KILL 9
#define SRV_SIGNAL_USR1 10
#define SRV_SIGNAL_SEGV 11
#define SRV_SIGNAL_USR2 12
#define SRV_SIGNAL_PIPE 13
#define SRV_SIGNAL_ALRM 14
#define SRV_SIGNAL_TERM 15
#define SRV_SIGNAL_CHLD 17
#define SRV_SIGNAL_CONT 18
#define SRV_SIGNAL_STOP 19
#define SRV_SIGNAL_TSTP 20
#define SRV_SIGNAL_TTIN 21
#define SRV_SIGNAL_TTOU 22
#define SRV_SIGNAL_XFSZ 25
#define SRV_SIGNAL_PROF 27

#define SRV_SIGNAL_QUERY 3
#define SRV_SIGNAL_DEFAULT 0
#define SRV_SIGNAL_CATCH 1
#define SRV_SIGNAL_IGNORE 2

#define SRV_SIGNAL_BLOCK 0
#define SRV_SIGNAL_UNBLOCK 1
#define SRV_SIGNAL_SETMASK 2

#define SRV_EXEC_BACKGROUND 0x01
#define SRV_EXEC_REPLACE 0x02
#define SRV_EXEC_SET_SIGNAL_DEFAULT 0x04
#define SRV_EXEC_SET_SIGNAL_MASK 0x08
#define SRV_EXEC_INHERIT_FILES 0x10
#define SRV_EXEC_SETSID 0x20

#define SRV_THREAD_DETACHED 0x01

#define SRV_PROT_NONE 0x00
#define SRV_PROT_READ 0x01
#define SRV_PROT_WRITE 0x02
#define SRV_PROT_EXEC 0x04

#define SRV_MAP_SHARED 0x01
#define SRV_MAP_PRIVATE 0x02
#define SRV_MAP_FIXED 0x10
#define SRV_MAP_ANONYMOUS 0x20

#define SRV_MS_ASYNC 0x01
#define SRV_MS_SYNC 0x02
#define SRV_MS_INVALIDATE 0x04

struct srv_gfx_blit_rect {
    uint64_t abi_version;
    uint64_t struct_size;
    uint64_t x;
    uint64_t y;
    uint64_t width;
    uint64_t height;
    uint64_t stride;
    const uint32_t *pixels;
};

/* Destination x/y are physical pixels; source dimensions/stride are logical.
 * Only integer scales 1 and 2 are supported. Existing blit ABI is unchanged. */
struct srv_gfx_blit_scaled_rect {
    struct srv_gfx_blit_rect source;
    uint64_t scale;
};

struct srv_gui_surface_create {
    uint64_t abi_version;
    uint64_t struct_size;
    uint64_t width;
    uint64_t height;
    uint64_t flags;
    uint64_t surface_id;
};

struct srv_gui_surface_rect {
    uint64_t abi_version;
    uint64_t struct_size;
    uint64_t surface_id;
    uint64_t x;
    uint64_t y;
    uint64_t width;
    uint64_t height;
    uint64_t stride;
    uint32_t *pixels;
};

#define SRV_POLLIN 0x0001
#define SRV_POLLOUT 0x0004
#define SRV_POLLERR 0x0008
#define SRV_POLLHUP 0x0010
#define SRV_POLLNVAL 0x0020



/* Per-call nonblocking socket/pipe I/O; never changes descriptor status flags. */
#define SRV_SOCKET_RECV 1
#define SRV_SOCKET_SEND 2
#define SRV_SOCKET_PEEK 3
#define SRV_SOCKET_UDP_RECV 4
#define SRV_SOCKET_UDP_SEND 5
/* Explicit finite backend, leaving generic SEND and ordinary APIs unchanged.
 * At most this prefix is mapped/copied to a fixed owned snapshot; actual
 * admission may be shorter (MSS/window/history). peer must be NULL.
 * Sentinel fd UINT64_MAX with NULL buffer, zero length and NULL peer is a
 * side-effect-free version query, returning SRV_SOCKET_TCP_TRY_ABI_VERSION.
 * Any other sentinel operands are invalid. Old kernels refuse operation6;
 * callers must negotiate before using CACHE_ONLY on SYS_NET_CONNECT. */
#define SRV_SOCKET_TCP_SEND_TRY 6
#define SRV_SOCKET_TCP_TRY_ABI_VERSION 1
#define SRV_SOCKET_TCP_TRY_COPY_MAX 1536u
struct srv_socket_peer { uint32_t ip; uint16_t port; uint16_t reserved; };

#endif
