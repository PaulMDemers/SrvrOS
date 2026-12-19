.SUFFIXES:

# Avoid empty wildcard archives when first-party submodules are absent.
ifneq ($(filter-out clean distclean check-host check-docs test-portable-profiles,$(or $(MAKECMDGOALS),all)),)
MODULE_MARKERS := userspace/widgets/include/srvros/desk_widgets.h userspace/apps/desktools/main.c ports/README.md
ifneq ($(words $(wildcard $(MODULE_MARKERS))),$(words $(MODULE_MARKERS)))
$(error Missing SrvrOS modules; run git submodule update --init --recursive)
endif
endif

ARCH := x86_64
KERNEL := build/kernel/srvros.elf
IMAGE := build/srvros-$(ARCH).iso
USB_IMAGE := build/srvros-usb.img
ISO_ROOT := build/iso_root
INITRAMFS_ROOT := build/initramfs_root
INITRAMFS := build/initramfs.tar
USER_INIT := build/userspace/init.elf
USER_HELLO := build/userspace/hello.elf
USER_CAT := build/userspace/cat.elf
USER_MORE := build/userspace/more.elf
USER_SH := build/userspace/sh.elf
USER_LS := build/userspace/ls.elf
USER_ECHO := build/userspace/echo.elf
USER_WRITE := build/userspace/write.elf
USER_WC := build/userspace/wc.elf
USER_CLEAR := build/userspace/clear.elf
USER_PS := build/userspace/ps.elf
USER_KILL := build/userspace/kill.elf
USER_WHICH := build/userspace/which.elf
USER_ENV := build/userspace/env.elf
USER_PWD := build/userspace/pwd.elf
USER_TRUE := build/userspace/true.elf
USER_FALSE := build/userspace/false.elf
USER_SLEEP := build/userspace/sleep.elf
USER_DATE := build/userspace/date.elf
USER_TOUCH := build/userspace/touch.elf
USER_MKTEMP := build/userspace/mktemp.elf
USER_BASENAME := build/userspace/basename.elf
USER_DIRNAME := build/userspace/dirname.elf
USER_GREP := build/userspace/grep.elf
USER_GGREP := build/userspace/ggrep.elf
USER_SHA256SUM := build/userspace/sha256sum.elf
USER_FILE_MAGIC := build/userspace/file-magic.elf
USER_GSORT := build/userspace/gsort.elf
USER_GSED := build/userspace/gsed.elf
USER_HEAD := build/userspace/head.elf
USER_TAIL := build/userspace/tail.elf
USER_TEE := build/userspace/tee.elf
USER_UNAME := build/userspace/uname.elf
USER_HOSTNAME := build/userspace/hostname.elf
USER_UPTIME := build/userspace/uptime.elf
USER_FIND := build/userspace/find.elf
USER_DU := build/userspace/du.elf
USER_DF := build/userspace/df.elf
USER_SORT := build/userspace/sort.elf
USER_UNIQ := build/userspace/uniq.elf
USER_CUT := build/userspace/cut.elf
USER_XARGS := build/userspace/xargs.elf
USER_SEQ := build/userspace/seq.elf
USER_REALPATH := build/userspace/realpath.elf
USER_ID := build/userspace/id.elf
USER_WHOAMI := build/userspace/whoami.elf
USER_READLINK := build/userspace/readlink.elf
USER_CMP := build/userspace/cmp.elf
USER_YES := build/userspace/yes.elf
USER_INSTALL := build/userspace/install.elf
USER_DIFF := build/userspace/diff.elf
USER_TAR := build/userspace/tar.elf
USER_GZIP := build/userspace/gzip.elf
USER_MINIZIP := build/userspace/minizip.elf
USER_MINIUNZ := build/userspace/miniunz.elf
USER_PATCH := build/userspace/patch.elf
USER_MAKE := build/userspace/make.elf
USER_BYACC := build/userspace/byacc.elf
USER_SED := build/userspace/sed.elf
USER_EXPR := build/userspace/expr.elf
USER_PRINTF := build/userspace/printf.elf
USER_TR := build/userspace/tr.elf
USER_DD := build/userspace/dd.elf
USER_ED := build/userspace/ed.elf
USER_POSIXUTILS := build/userspace/posixutils.elf
USER_STAT := build/userspace/stat.elf
USER_CHMOD := build/userspace/chmod.elf
USER_CP := build/userspace/cp.elf
USER_RM := build/userspace/rm.elf
USER_MKDIR := build/userspace/mkdir.elf
USER_MV := build/userspace/mv.elf
USER_TAP := build/userspace/tap.elf
USER_SVSCAN := build/userspace/svscan.elf
USER_WEBD := build/userspace/webd.elf
USER_PLAYWAV := build/userspace/playwav.elf
USER_HTTPGET := build/userspace/httpget.elf
USER_UDPDNS := build/userspace/udpdns.elf
USER_UDPECHO := build/userspace/udpecho.elf
USER_NETSTAT := build/userspace/netstat.elf
USER_IFCONFIG := build/userspace/ifconfig.elf
USER_ROUTE := build/userspace/route.elf
USER_ARP := build/userspace/arp.elf
USER_PING := build/userspace/ping.elf
USER_HOST := build/userspace/host.elf
USER_NETCHECK := build/userspace/netcheck.elf
USER_NETABI := build/userspace/netabi.elf
USER_TCPSTRESS := build/userspace/tcpstress.elf
USER_TCPPROBE := build/userspace/tcpprobe.elf
USER_SYSABI := build/userspace/sysabi.elf
USER_SPIN := build/userspace/spin.elf
USER_FPDEMO := build/userspace/fpdemo.elf
USER_UI := build/userspace/ui.elf
USER_DESKTOP := build/userspace/desktop.elf
USER_DISPLAYD := build/userspace/displayd.elf
USER_DESKSTUDY := build/userspace/deskstudy.elf
USER_DESKD := build/userspace/deskd.elf
USER_DESKCLIENT := build/userspace/deskclient.elf
USER_DESKIO := build/userspace/deskio.elf
USER_DESKTOOLS := build/userspace/desktools.elf
USER_DESKTERM := build/userspace/deskterm.elf
USER_CLOCKPROBE := build/userspace/clockprobe.elf
USER_LIFETIMEPROBE := build/userspace/lifetimeprobe.elf
USER_SCOPEPROBE := build/userspace/scopeprobe.elf
USER_LOCAL_SIGNIN := build/userspace/local-signin.elf
USER_LOCAL_ENROLL := build/userspace/local-enroll.elf
USER_LOCAL_SESSION := build/userspace/local-session.elf
USER_PTYPROBE := build/userspace/ptyprobe.elf
USER_DESKSKETCH := build/userspace/desksketch.elf
USER_SRVAPP := build/userspace/srvapp.elf
USER_SRVPKG := build/userspace/srvpkg.elf
USER_SHOTWORKER := build/userspace/shotworker.elf
USER_DESKFS := build/userspace/deskfs.elf
USER_IMAGEWORKER := build/userspace/imageworker.elf
USER_DESKFIND := build/userspace/deskfind.elf
USER_FINDFSWORKER := build/userspace/deskfind-worker.elf
USER_DESKNET := build/userspace/desknet.elf
USER_DESKCLOCK := build/userspace/deskclock.elf
USER_DESKPROFILES := build/userspace/deskprofiles.elf
USER_DESKHELP := build/userspace/deskhelp.elf
USER_DESKVIEW := build/userspace/deskview.elf
USER_GUI := build/userspace/gui.elf
USER_SURFACEDEMO := build/userspace/surfacedemo.elf
USER_GUI2DEMO := build/userspace/gui2demo.elf
USER_GUIFAIL := build/userspace/guifail.elf
USER_CALC := build/userspace/calc.elf
USER_NOTES := build/userspace/notes.elf
USER_TEXTEDIT := build/userspace/textedit.elf
USER_PAINT := build/userspace/paint.elf
USER_FILEMAN := build/userspace/fileman.elf
USER_POSIXDEMO := build/userspace/posixdemo.elf
USER_THREADSTRESS := build/userspace/threadstress.elf
USER_EXECDEMO := build/userspace/execdemo.elf
USER_FDPROBE := build/userspace/fdprobe.elf
USER_LOCKPROBE := build/userspace/lockprobe.elf
USER_TTYDEMO := build/userspace/ttydemo.elf
USER_PROFILE := build/userspace/profile.elf
USER_JSONDEMO := build/userspace/jsondemo.elf
USER_INIDEMO := build/userspace/inidemo.elf
USER_LINEDEMO := build/userspace/linedemo.elf
USER_SQLITEDEMO := build/userspace/sqlitedemo.elf
USER_SQLITE3 := build/userspace/sqlite3.elf
USER_JQ := build/userspace/jq.elf
USER_BC := build/userspace/bc.elf
USER_LESS := build/userspace/less.elf
USER_XZ := build/userspace/xz.elf
USER_ZLIBDEMO := build/userspace/zlibdemo.elf
USER_LUA := build/userspace/lua.elf
USER_AWK := build/userspace/awk.elf
USER_UVDEMO := build/userspace/uvdemo.elf
USER_LIBUVDEMO := build/userspace/libuvdemo.elf
USER_NODEPROBE := build/userspace/nodeprobe.elf
USER_LIBCPROBE := build/userspace/libcprobe.elf
USER_TLSPROBE := build/userspace/tlsprobe.elf
USER_CXXPROBE := build/userspace/cxxprobe.elf
USER_CXXSTLPROBE := build/userspace/cxxstlprobe.elf
NODE_RUNTIME_ELF := build/node-srvros-link-probe/node-srvros.elf
NODE_RUNTIME_STRIPPED := build/node-srvros-runtime/node-srvros-stripped.elf
NODE_RUNTIME_EXFAT := build/node-srvros-runtime/srvros-node.exfat
EXFAT_IMAGE := build/srvros.exfat
SECOND_EXFAT_IMAGE := build/srvros-secondary.exfat

LIMINE_DIR := build/limine-binary
LIMINE_PROTOCOL_DIR := build/limine-protocol
# Pin both halves of the boot interface; do not silently follow moving branches.
LIMINE_COMMIT := 5be26a73d7b7b4d4477d18be94e1d16e615adf56
LIMINE_PROTOCOL_COMMIT := 3a0526b700e356f0eac1b71a77697b3fd1c707a3
HOST_EXE :=
ifneq ($(filter Windows_NT,$(OS)),)
HOST_EXE := .exe
endif
LIMINE_TOOL := $(LIMINE_DIR)/limine$(HOST_EXE)

ZIG_VERSION := 0.15.2
ZIG_DIR := build/tooling/zig
ZIG := $(ZIG_DIR)/zig$(HOST_EXE)
CC := $(ZIG) cc
CXX := $(ZIG) c++
AR := $(ZIG) ar
LD := $(ZIG) ld.lld
QEMU := qemu-system-x86_64
SMOKE_BOOT_WAIT ?= 180
QEMU_A1466 := build/tooling/qemu-a1466-src/build/qemu-system-x86_64$(HOST_EXE)
A1466_SSDT := build/a1466-input.aml
PYTHON ?= python3
HOST_CC ?= cc
HOST_AR ?= ar
HOST_NM ?= nm

CFLAGS := \
	-target x86_64-freestanding-none \
	-std=gnu11 \
	-ffreestanding \
	-fno-stack-protector \
	-fno-stack-check \
	-fno-lto \
	-fno-PIC \
	-ffunction-sections \
	-fdata-sections \
	-m64 \
	-march=x86_64 \
	-mabi=sysv \
	-mno-80387 \
	-mno-mmx \
	-mno-red-zone \
	-mcmodel=kernel \
	-Wall \
	-Wextra \
	-Werror \
	-g \
	-O2 \
	-I shared/include \
	-I kernel/include \
	-I $(LIMINE_PROTOCOL_DIR)/include \
	-MMD \
	-MP

LDFLAGS := \
	-m elf_x86_64 \
	-nostdlib \
	-static \
	-z max-page-size=0x1000 \
	--gc-sections \
	-T kernel/linker.ld

USER_CFLAGS := \
	-target x86_64-freestanding-none \
	-std=gnu11 \
	-ffreestanding \
	-fno-stack-protector \
	-fno-stack-check \
	-fno-lto \
	-fno-PIC \
	-ffunction-sections \
	-fdata-sections \
	-m64 \
	-march=x86_64 \
	-mabi=sysv \
	-mno-80387 \
	-mno-mmx \
	-mno-red-zone \
	-Wall \
	-Wextra \
	-Werror \
	-g \
	-O2 \
	-I shared/include \
	-I userspace/lib/include \
	-MMD \
	-MP

USER_CXXFLAGS := \
	-target x86_64-freestanding-none \
	-std=gnu++20 \
	-ffreestanding \
	-fno-exceptions \
	-fno-rtti \
	-fno-stack-protector \
	-fno-stack-check \
	-fno-lto \
	-fno-PIC \
	-ffunction-sections \
	-fdata-sections \
	-m64 \
	-march=x86_64 \
	-mabi=sysv \
	-mno-80387 \
	-mno-mmx \
	-mno-red-zone \
	-Wall \
	-Wextra \
	-Werror \
	-g \
	-O2 \
	-I shared/include \
	-I userspace/lib/include \
	-MMD \
	-MP

USER_STL_CXXFLAGS := \
	-target x86_64-freestanding-none \
	-std=gnu++20 \
	-ffreestanding \
	-fno-exceptions \
	-fno-rtti \
	-fno-stack-protector \
	-fno-stack-check \
	-fno-lto \
	-fno-PIC \
	-ffunction-sections \
	-fdata-sections \
	-m64 \
	-march=x86_64 \
	-mabi=sysv \
	-mno-80387 \
	-mno-mmx \
	-mno-red-zone \
	-Wall \
	-Wextra \
	-Werror \
	-g \
	-O2 \
	-MMD \
	-MP \
	-nostdinc++ \
	-fno-strict-aliasing \
	-Wno-unused-parameter \
	-Wno-deprecated-declarations \
	-Wno-invalid-offsetof \
	-include ports/srvros/node/srvros-node-probe-shims.h \
	-D_LIBCPP_HAS_NO_THREADS \
	-D_LIBCPP_HAS_MONOTONIC_CLOCK=1 \
	-D_LIBCPP_HAS_CLOCK_GETTIME=1 \
	-D_LIBCPP_HAS_WIDE_CHARACTERS=1 \
	-D_LIBCPP_HAS_LOCALIZATION=1 \
	-D_LIBCPP_HAS_FILESYSTEM=1 \
	-D_LIBCPP_PROVIDES_DEFAULT_RUNE_TABLE=1 \
	-D_LIBCPP_HARDENING_MODE_DEFAULT=_LIBCPP_HARDENING_MODE_NONE \
	-DPATH_MAX=1024 \
	-DHOST_NAME_MAX=63 \
	-I $(ZIG_DIR)/lib/libcxx/include \
	-I $(ZIG_DIR)/lib/libcxx/src/include \
	-I $(ZIG_DIR)/lib/libcxxabi/include \
	-I $(ZIG_DIR)/lib/include \
	-isystem shared/include \
	-isystem userspace/lib/include

USER_LDFLAGS := \
	-m elf_x86_64 \
	-nostdlib \
	-static \
	-z max-page-size=0x1000 \
	--gc-sections \
	-T userspace/linker.ld

USER_APP_LDFLAGS := \
	-m elf_x86_64 \
	-nostdlib \
	-static \
	-z max-page-size=0x1000 \
	--gc-sections \
	-T userspace/app.ld

USER_CRT0_OBJ := build/userspace/lib/crt0.S.o
USER_LIB_A := build/userspace/lib/libsrvros.a
USER_SYSROOT := build/sysroot/srvros
USER_SYSROOT_HEADERS := $(shell find shared/include userspace/lib/include -type f 2>/dev/null | LC_ALL=C sort)
FS_CORE := kernel/src/fs/filesystem.c kernel/src/fs/registry.c kernel/src/fs/fat.c kernel/src/fs/ext2.c
# Host recipes compile the registry and its built-in drivers together.
FS_HEADERS := kernel/src/fs/ext4_browse.inc kernel/src/fs/ext4_fc_ops.inc kernel/src/fs/ext4_fast_commit.inc kernel/src/fs/ext_orphans.inc kernel/src/fs/ext_dx.inc kernel/src/fs/iso9660.inc kernel/src/fs/read_stream.inc kernel/src/fs/ext4_write.inc kernel/src/fs/ext4_read.inc kernel/src/fs/ext3_jbd.inc kernel/src/fs/ext2_journal.inc kernel/src/fs/ext2_write.inc kernel/src/fs/fat_scratch.inc kernel/src/fs/fat_journal.inc kernel/src/fs/fat_write.inc kernel/src/fs/fat_names.inc kernel/src/fs/fat_fold.inc kernel/src/fs/fat_fold_data.inc
KERNEL_HEADERS := kernel/src/fs/guard.h $(shell find shared/include kernel/include -type f 2>/dev/null | LC_ALL=C sort) $(wildcard kernel/src/process_private_*.inc kernel/src/launch_gate_trace.inc)

KERNEL_C := $(shell find kernel/src -type f -name '*.c' 2>/dev/null | LC_ALL=C sort)
KERNEL_C += kernel/diagnostics/package_audit_core.c
KERNEL_S := $(shell find kernel/src -type f -name '*.S' 2>/dev/null | LC_ALL=C sort)
UACPI_KERNEL_SRC := $(wildcard ports/upstream/uacpi/source/*.c) ports/srvros/uacpi/kernel/probe.c ports/srvros/uacpi/kernel/pro81_sleep_aml.c \
    ports/srvros/uacpi/runtime/work_queue.c ports/srvros/uacpi/runtime/work_worker.c \
    ports/srvros/uacpi/runtime/work_worker_test.c ports/srvros/uacpi/runtime/sci_test.c
UACPI_KERNEL_OBJ := $(UACPI_KERNEL_SRC:%.c=build/kernel/%.c.o)
KERNEL_OBJ := $(KERNEL_C:%.c=build/%.c.o) $(KERNEL_S:%.S=build/%.S.o) $(UACPI_KERNEL_OBJ)
KERNEL_DEP := $(KERNEL_C:%.c=build/%.c.d) $(KERNEL_S:%.S=build/%.S.d) $(UACPI_KERNEL_OBJ:.o=.d)

USER_INIT_C := $(shell find userspace/init -type f -name '*.c' 2>/dev/null | LC_ALL=C sort)
USER_INIT_S := $(shell find userspace/init -type f -name '*.S' 2>/dev/null | LC_ALL=C sort)
USER_INIT_OBJ := $(USER_INIT_C:%.c=build/%.c.o) $(USER_INIT_S:%.S=build/%.S.o)
USER_INIT_DEP := $(USER_INIT_C:%.c=build/%.c.d) $(USER_INIT_S:%.S=build/%.S.d)

USER_HELLO_C := $(shell find userspace/hello -type f -name '*.c' 2>/dev/null | LC_ALL=C sort)
USER_HELLO_S := $(shell find userspace/hello -type f -name '*.S' 2>/dev/null | LC_ALL=C sort)
USER_HELLO_OBJ := $(USER_HELLO_C:%.c=build/%.c.o) $(USER_HELLO_S:%.S=build/%.S.o)
USER_HELLO_DEP := $(USER_HELLO_C:%.c=build/%.c.d) $(USER_HELLO_S:%.S=build/%.S.d)

USER_CAT_C := $(shell find userspace/cat -type f -name '*.c' 2>/dev/null | LC_ALL=C sort)
USER_CAT_S := $(shell find userspace/cat -type f -name '*.S' 2>/dev/null | LC_ALL=C sort)
USER_CAT_OBJ := $(USER_CAT_C:%.c=build/%.c.o) $(USER_CAT_S:%.S=build/%.S.o)
USER_CAT_DEP := $(USER_CAT_C:%.c=build/%.c.d) $(USER_CAT_S:%.S=build/%.S.d)

USER_MORE_C := $(shell find userspace/more -type f -name '*.c' 2>/dev/null | LC_ALL=C sort)
USER_MORE_S := $(shell find userspace/more -type f -name '*.S' 2>/dev/null | LC_ALL=C sort)
USER_MORE_OBJ := $(USER_MORE_C:%.c=build/%.c.o) $(USER_MORE_S:%.S=build/%.S.o)
USER_MORE_DEP := $(USER_MORE_C:%.c=build/%.c.d) $(USER_MORE_S:%.S=build/%.S.d)

USER_SH_C := $(shell find userspace/sh -type f -name '*.c' 2>/dev/null | LC_ALL=C sort)
USER_SH_S := $(shell find userspace/sh -type f -name '*.S' 2>/dev/null | LC_ALL=C sort)
USER_SH_OBJ := $(USER_SH_C:%.c=build/%.c.o) $(USER_SH_S:%.S=build/%.S.o)
USER_SH_DEP := $(USER_SH_C:%.c=build/%.c.d) $(USER_SH_S:%.S=build/%.S.d)

USER_LS_C := $(shell find userspace/ls -type f -name '*.c' 2>/dev/null | LC_ALL=C sort)
USER_LS_S := $(shell find userspace/ls -type f -name '*.S' 2>/dev/null | LC_ALL=C sort)
USER_LS_OBJ := $(USER_LS_C:%.c=build/%.c.o) $(USER_LS_S:%.S=build/%.S.o)
USER_LS_DEP := $(USER_LS_C:%.c=build/%.c.d) $(USER_LS_S:%.S=build/%.S.d)

USER_ECHO_C := $(shell find userspace/echo -type f -name '*.c' 2>/dev/null | LC_ALL=C sort)
USER_ECHO_S := $(shell find userspace/echo -type f -name '*.S' 2>/dev/null | LC_ALL=C sort)
USER_ECHO_OBJ := $(USER_ECHO_C:%.c=build/%.c.o) $(USER_ECHO_S:%.S=build/%.S.o)
USER_ECHO_DEP := $(USER_ECHO_C:%.c=build/%.c.d) $(USER_ECHO_S:%.S=build/%.S.d)

USER_WRITE_C := $(shell find userspace/write -type f -name '*.c' 2>/dev/null | LC_ALL=C sort)
USER_WRITE_S := $(shell find userspace/write -type f -name '*.S' 2>/dev/null | LC_ALL=C sort)
USER_WRITE_OBJ := $(USER_WRITE_C:%.c=build/%.c.o) $(USER_WRITE_S:%.S=build/%.S.o)
USER_WRITE_DEP := $(USER_WRITE_C:%.c=build/%.c.d) $(USER_WRITE_S:%.S=build/%.S.d)

USER_WC_C := $(shell find userspace/wc -type f -name '*.c' 2>/dev/null | LC_ALL=C sort)
USER_WC_S := $(shell find userspace/wc -type f -name '*.S' 2>/dev/null | LC_ALL=C sort)
USER_WC_OBJ := $(USER_WC_C:%.c=build/%.c.o) $(USER_WC_S:%.S=build/%.S.o)
USER_WC_DEP := $(USER_WC_C:%.c=build/%.c.d) $(USER_WC_S:%.S=build/%.S.d)

USER_CLEAR_C := $(shell find userspace/clear -type f -name '*.c' 2>/dev/null | LC_ALL=C sort)
USER_CLEAR_S := $(shell find userspace/clear -type f -name '*.S' 2>/dev/null | LC_ALL=C sort)
USER_CLEAR_OBJ := $(USER_CLEAR_C:%.c=build/%.c.o) $(USER_CLEAR_S:%.S=build/%.S.o)
USER_CLEAR_DEP := $(USER_CLEAR_C:%.c=build/%.c.d) $(USER_CLEAR_S:%.S=build/%.S.d)

USER_PS_C := $(shell find userspace/ps -type f -name '*.c' 2>/dev/null | LC_ALL=C sort)
USER_PS_S := $(shell find userspace/ps -type f -name '*.S' 2>/dev/null | LC_ALL=C sort)
USER_PS_OBJ := $(USER_PS_C:%.c=build/%.c.o) $(USER_PS_S:%.S=build/%.S.o)
USER_PS_DEP := $(USER_PS_C:%.c=build/%.c.d) $(USER_PS_S:%.S=build/%.S.d)

USER_KILL_C := $(shell find userspace/kill -type f -name '*.c' 2>/dev/null | LC_ALL=C sort)
USER_KILL_S := $(shell find userspace/kill -type f -name '*.S' 2>/dev/null | LC_ALL=C sort)
USER_KILL_OBJ := $(USER_KILL_C:%.c=build/%.c.o) $(USER_KILL_S:%.S=build/%.S.o)
USER_KILL_DEP := $(USER_KILL_C:%.c=build/%.c.d) $(USER_KILL_S:%.S=build/%.S.d)

USER_WHICH_C := $(shell find userspace/which -type f -name '*.c' 2>/dev/null | LC_ALL=C sort)
USER_WHICH_S := $(shell find userspace/which -type f -name '*.S' 2>/dev/null | LC_ALL=C sort)
USER_WHICH_OBJ := $(USER_WHICH_C:%.c=build/%.c.o) $(USER_WHICH_S:%.S=build/%.S.o)
USER_WHICH_DEP := $(USER_WHICH_C:%.c=build/%.c.d) $(USER_WHICH_S:%.S=build/%.S.d)

USER_ENV_C := $(shell find userspace/env -type f -name '*.c' 2>/dev/null | LC_ALL=C sort)
USER_ENV_S := $(shell find userspace/env -type f -name '*.S' 2>/dev/null | LC_ALL=C sort)
USER_ENV_OBJ := $(USER_ENV_C:%.c=build/%.c.o) $(USER_ENV_S:%.S=build/%.S.o)
USER_ENV_DEP := $(USER_ENV_C:%.c=build/%.c.d) $(USER_ENV_S:%.S=build/%.S.d)

USER_PWD_C := $(shell find userspace/pwd -type f -name '*.c' 2>/dev/null | LC_ALL=C sort)
USER_PWD_S := $(shell find userspace/pwd -type f -name '*.S' 2>/dev/null | LC_ALL=C sort)
USER_PWD_OBJ := $(USER_PWD_C:%.c=build/%.c.o) $(USER_PWD_S:%.S=build/%.S.o)
USER_PWD_DEP := $(USER_PWD_C:%.c=build/%.c.d) $(USER_PWD_S:%.S=build/%.S.d)

USER_TRUE_C := $(shell find userspace/true -type f -name '*.c' 2>/dev/null | LC_ALL=C sort)
USER_TRUE_S := $(shell find userspace/true -type f -name '*.S' 2>/dev/null | LC_ALL=C sort)
USER_TRUE_OBJ := $(USER_TRUE_C:%.c=build/%.c.o) $(USER_TRUE_S:%.S=build/%.S.o)
USER_TRUE_DEP := $(USER_TRUE_C:%.c=build/%.c.d) $(USER_TRUE_S:%.S=build/%.S.d)

USER_FALSE_C := $(shell find userspace/false -type f -name '*.c' 2>/dev/null | LC_ALL=C sort)
USER_FALSE_S := $(shell find userspace/false -type f -name '*.S' 2>/dev/null | LC_ALL=C sort)
USER_FALSE_OBJ := $(USER_FALSE_C:%.c=build/%.c.o) $(USER_FALSE_S:%.S=build/%.S.o)
USER_FALSE_DEP := $(USER_FALSE_C:%.c=build/%.c.d) $(USER_FALSE_S:%.S=build/%.S.d)

USER_SLEEP_C := $(shell find userspace/sleep -type f -name '*.c' 2>/dev/null | LC_ALL=C sort)
USER_SLEEP_S := $(shell find userspace/sleep -type f -name '*.S' 2>/dev/null | LC_ALL=C sort)
USER_SLEEP_OBJ := $(USER_SLEEP_C:%.c=build/%.c.o) $(USER_SLEEP_S:%.S=build/%.S.o)
USER_SLEEP_DEP := $(USER_SLEEP_C:%.c=build/%.c.d) $(USER_SLEEP_S:%.S=build/%.S.d)

USER_DATE_C := $(shell find userspace/date -type f -name '*.c' 2>/dev/null | LC_ALL=C sort)
USER_DATE_S := $(shell find userspace/date -type f -name '*.S' 2>/dev/null | LC_ALL=C sort)
USER_DATE_OBJ := $(USER_DATE_C:%.c=build/%.c.o) $(USER_DATE_S:%.S=build/%.S.o)
USER_DATE_DEP := $(USER_DATE_C:%.c=build/%.c.d) $(USER_DATE_S:%.S=build/%.S.d)

USER_TOUCH_C := $(shell find userspace/touch -type f -name '*.c' 2>/dev/null | LC_ALL=C sort)
USER_TOUCH_S := $(shell find userspace/touch -type f -name '*.S' 2>/dev/null | LC_ALL=C sort)
USER_TOUCH_OBJ := $(USER_TOUCH_C:%.c=build/%.c.o) $(USER_TOUCH_S:%.S=build/%.S.o)
USER_TOUCH_DEP := $(USER_TOUCH_C:%.c=build/%.c.d) $(USER_TOUCH_S:%.S=build/%.S.d)

USER_MKTEMP_C := $(shell find userspace/mktemp -type f -name '*.c' 2>/dev/null | LC_ALL=C sort)
USER_MKTEMP_S := $(shell find userspace/mktemp -type f -name '*.S' 2>/dev/null | LC_ALL=C sort)
USER_MKTEMP_OBJ := $(USER_MKTEMP_C:%.c=build/%.c.o) $(USER_MKTEMP_S:%.S=build/%.S.o)
USER_MKTEMP_DEP := $(USER_MKTEMP_C:%.c=build/%.c.d) $(USER_MKTEMP_S:%.S=build/%.S.d)

USER_BASENAME_C := $(shell find userspace/basename -type f -name '*.c' 2>/dev/null | LC_ALL=C sort)
USER_BASENAME_S := $(shell find userspace/basename -type f -name '*.S' 2>/dev/null | LC_ALL=C sort)
USER_BASENAME_OBJ := $(USER_BASENAME_C:%.c=build/%.c.o) $(USER_BASENAME_S:%.S=build/%.S.o)
USER_BASENAME_DEP := $(USER_BASENAME_C:%.c=build/%.c.d) $(USER_BASENAME_S:%.S=build/%.S.d)

USER_DIRNAME_C := $(shell find userspace/dirname -type f -name '*.c' 2>/dev/null | LC_ALL=C sort)
USER_DIRNAME_S := $(shell find userspace/dirname -type f -name '*.S' 2>/dev/null | LC_ALL=C sort)
USER_DIRNAME_OBJ := $(USER_DIRNAME_C:%.c=build/%.c.o) $(USER_DIRNAME_S:%.S=build/%.S.o)
USER_DIRNAME_DEP := $(USER_DIRNAME_C:%.c=build/%.c.d) $(USER_DIRNAME_S:%.S=build/%.S.d)

USER_GREP_C := $(shell find userspace/grep -type f -name '*.c' 2>/dev/null | LC_ALL=C sort)
USER_GREP_S := $(shell find userspace/grep -type f -name '*.S' 2>/dev/null | LC_ALL=C sort)
USER_GREP_OBJ := $(USER_GREP_C:%.c=build/%.c.o) $(USER_GREP_S:%.S=build/%.S.o)
USER_GREP_DEP := $(USER_GREP_C:%.c=build/%.c.d) $(USER_GREP_S:%.S=build/%.S.d)

USER_HEAD_C := $(shell find userspace/head -type f -name '*.c' 2>/dev/null | LC_ALL=C sort)
USER_HEAD_S := $(shell find userspace/head -type f -name '*.S' 2>/dev/null | LC_ALL=C sort)
USER_HEAD_OBJ := $(USER_HEAD_C:%.c=build/%.c.o) $(USER_HEAD_S:%.S=build/%.S.o)
USER_HEAD_DEP := $(USER_HEAD_C:%.c=build/%.c.d) $(USER_HEAD_S:%.S=build/%.S.d)

USER_TAIL_C := $(shell find userspace/tail -type f -name '*.c' 2>/dev/null | LC_ALL=C sort)
USER_TAIL_S := $(shell find userspace/tail -type f -name '*.S' 2>/dev/null | LC_ALL=C sort)
USER_TAIL_OBJ := $(USER_TAIL_C:%.c=build/%.c.o) $(USER_TAIL_S:%.S=build/%.S.o)
USER_TAIL_DEP := $(USER_TAIL_C:%.c=build/%.c.d) $(USER_TAIL_S:%.S=build/%.S.d)

USER_TEE_C := $(shell find userspace/tee -type f -name '*.c' 2>/dev/null | LC_ALL=C sort)
USER_TEE_S := $(shell find userspace/tee -type f -name '*.S' 2>/dev/null | LC_ALL=C sort)
USER_TEE_OBJ := $(USER_TEE_C:%.c=build/%.c.o) $(USER_TEE_S:%.S=build/%.S.o)
USER_TEE_DEP := $(USER_TEE_C:%.c=build/%.c.d) $(USER_TEE_S:%.S=build/%.S.d)

USER_UNAME_C := $(shell find userspace/uname -type f -name '*.c' 2>/dev/null | LC_ALL=C sort)
USER_UNAME_S := $(shell find userspace/uname -type f -name '*.S' 2>/dev/null | LC_ALL=C sort)
USER_UNAME_OBJ := $(USER_UNAME_C:%.c=build/%.c.o) $(USER_UNAME_S:%.S=build/%.S.o)
USER_UNAME_DEP := $(USER_UNAME_C:%.c=build/%.c.d) $(USER_UNAME_S:%.S=build/%.S.d)

USER_HOSTNAME_C := $(shell find userspace/hostname -type f -name '*.c' 2>/dev/null | LC_ALL=C sort)
USER_HOSTNAME_S := $(shell find userspace/hostname -type f -name '*.S' 2>/dev/null | LC_ALL=C sort)
USER_HOSTNAME_OBJ := $(USER_HOSTNAME_C:%.c=build/%.c.o) $(USER_HOSTNAME_S:%.S=build/%.S.o)
USER_HOSTNAME_DEP := $(USER_HOSTNAME_C:%.c=build/%.c.d) $(USER_HOSTNAME_S:%.S=build/%.S.d)

USER_UPTIME_C := $(shell find userspace/uptime -type f -name '*.c' 2>/dev/null | LC_ALL=C sort)
USER_UPTIME_S := $(shell find userspace/uptime -type f -name '*.S' 2>/dev/null | LC_ALL=C sort)
USER_UPTIME_OBJ := $(USER_UPTIME_C:%.c=build/%.c.o) $(USER_UPTIME_S:%.S=build/%.S.o)
USER_UPTIME_DEP := $(USER_UPTIME_C:%.c=build/%.c.d) $(USER_UPTIME_S:%.S=build/%.S.d)

USER_FIND_C := $(shell find userspace/find -type f -name '*.c' 2>/dev/null | LC_ALL=C sort)
USER_FIND_S := $(shell find userspace/find -type f -name '*.S' 2>/dev/null | LC_ALL=C sort)
USER_FIND_OBJ := $(USER_FIND_C:%.c=build/%.c.o) $(USER_FIND_S:%.S=build/%.S.o)
USER_FIND_DEP := $(USER_FIND_C:%.c=build/%.c.d) $(USER_FIND_S:%.S=build/%.S.d)

USER_DU_C := $(shell find userspace/du -type f -name '*.c' 2>/dev/null | LC_ALL=C sort)
USER_DU_S := $(shell find userspace/du -type f -name '*.S' 2>/dev/null | LC_ALL=C sort)
USER_DU_OBJ := $(USER_DU_C:%.c=build/%.c.o) $(USER_DU_S:%.S=build/%.S.o)
USER_DU_DEP := $(USER_DU_C:%.c=build/%.c.d) $(USER_DU_S:%.S=build/%.S.d)

USER_DF_C := $(shell find userspace/df -type f -name '*.c' 2>/dev/null | LC_ALL=C sort)
USER_DF_S := $(shell find userspace/df -type f -name '*.S' 2>/dev/null | LC_ALL=C sort)
USER_DF_OBJ := $(USER_DF_C:%.c=build/%.c.o) $(USER_DF_S:%.S=build/%.S.o)
USER_DF_DEP := $(USER_DF_C:%.c=build/%.c.d) $(USER_DF_S:%.S=build/%.S.d)

USER_SORT_C := $(shell find userspace/sort -type f -name '*.c' 2>/dev/null | LC_ALL=C sort)
USER_SORT_S := $(shell find userspace/sort -type f -name '*.S' 2>/dev/null | LC_ALL=C sort)
USER_SORT_OBJ := $(USER_SORT_C:%.c=build/%.c.o) $(USER_SORT_S:%.S=build/%.S.o)
USER_SORT_DEP := $(USER_SORT_C:%.c=build/%.c.d) $(USER_SORT_S:%.S=build/%.S.d)

USER_UNIQ_C := $(shell find userspace/uniq -type f -name '*.c' 2>/dev/null | LC_ALL=C sort)
USER_UNIQ_S := $(shell find userspace/uniq -type f -name '*.S' 2>/dev/null | LC_ALL=C sort)
USER_UNIQ_OBJ := $(USER_UNIQ_C:%.c=build/%.c.o) $(USER_UNIQ_S:%.S=build/%.S.o)
USER_UNIQ_DEP := $(USER_UNIQ_C:%.c=build/%.c.d) $(USER_UNIQ_S:%.S=build/%.S.d)

USER_CUT_C := $(shell find userspace/cut -type f -name '*.c' 2>/dev/null | LC_ALL=C sort)
USER_CUT_S := $(shell find userspace/cut -type f -name '*.S' 2>/dev/null | LC_ALL=C sort)
USER_CUT_OBJ := $(USER_CUT_C:%.c=build/%.c.o) $(USER_CUT_S:%.S=build/%.S.o)
USER_CUT_DEP := $(USER_CUT_C:%.c=build/%.c.d) $(USER_CUT_S:%.S=build/%.S.d)

USER_XARGS_C := $(shell find userspace/xargs -type f -name '*.c' 2>/dev/null | LC_ALL=C sort)
USER_XARGS_S := $(shell find userspace/xargs -type f -name '*.S' 2>/dev/null | LC_ALL=C sort)
USER_XARGS_OBJ := $(USER_XARGS_C:%.c=build/%.c.o) $(USER_XARGS_S:%.S=build/%.S.o)
USER_XARGS_DEP := $(USER_XARGS_C:%.c=build/%.c.d) $(USER_XARGS_S:%.S=build/%.S.d)

USER_SEQ_C := $(shell find userspace/seq -type f -name '*.c' 2>/dev/null | LC_ALL=C sort)
USER_SEQ_S := $(shell find userspace/seq -type f -name '*.S' 2>/dev/null | LC_ALL=C sort)
USER_SEQ_OBJ := $(USER_SEQ_C:%.c=build/%.c.o) $(USER_SEQ_S:%.S=build/%.S.o)
USER_SEQ_DEP := $(USER_SEQ_C:%.c=build/%.c.d) $(USER_SEQ_S:%.S=build/%.S.d)

USER_REALPATH_C := $(shell find userspace/realpath -type f -name '*.c' 2>/dev/null | LC_ALL=C sort)
USER_REALPATH_S := $(shell find userspace/realpath -type f -name '*.S' 2>/dev/null | LC_ALL=C sort)
USER_REALPATH_OBJ := $(USER_REALPATH_C:%.c=build/%.c.o) $(USER_REALPATH_S:%.S=build/%.S.o)
USER_REALPATH_DEP := $(USER_REALPATH_C:%.c=build/%.c.d) $(USER_REALPATH_S:%.S=build/%.S.d)

USER_ID_C := $(shell find userspace/id -type f -name '*.c' 2>/dev/null | LC_ALL=C sort)
USER_ID_S := $(shell find userspace/id -type f -name '*.S' 2>/dev/null | LC_ALL=C sort)
USER_ID_OBJ := $(USER_ID_C:%.c=build/%.c.o) $(USER_ID_S:%.S=build/%.S.o)
USER_ID_DEP := $(USER_ID_C:%.c=build/%.c.d) $(USER_ID_S:%.S=build/%.S.d)

USER_WHOAMI_C := $(shell find userspace/whoami -type f -name '*.c' 2>/dev/null | LC_ALL=C sort)
USER_WHOAMI_S := $(shell find userspace/whoami -type f -name '*.S' 2>/dev/null | LC_ALL=C sort)
USER_WHOAMI_OBJ := $(USER_WHOAMI_C:%.c=build/%.c.o) $(USER_WHOAMI_S:%.S=build/%.S.o)
USER_WHOAMI_DEP := $(USER_WHOAMI_C:%.c=build/%.c.d) $(USER_WHOAMI_S:%.S=build/%.S.d)

USER_READLINK_C := $(shell find userspace/readlink -type f -name '*.c' 2>/dev/null | LC_ALL=C sort)
USER_READLINK_S := $(shell find userspace/readlink -type f -name '*.S' 2>/dev/null | LC_ALL=C sort)
USER_READLINK_OBJ := $(USER_READLINK_C:%.c=build/%.c.o) $(USER_READLINK_S:%.S=build/%.S.o)
USER_READLINK_DEP := $(USER_READLINK_C:%.c=build/%.c.d) $(USER_READLINK_S:%.S=build/%.S.d)

USER_CMP_C := $(shell find userspace/cmp -type f -name '*.c' 2>/dev/null | LC_ALL=C sort)
USER_CMP_S := $(shell find userspace/cmp -type f -name '*.S' 2>/dev/null | LC_ALL=C sort)
USER_CMP_OBJ := $(USER_CMP_C:%.c=build/%.c.o) $(USER_CMP_S:%.S=build/%.S.o)
USER_CMP_DEP := $(USER_CMP_C:%.c=build/%.c.d) $(USER_CMP_S:%.S=build/%.S.d)

USER_YES_C := $(shell find userspace/yes -type f -name '*.c' 2>/dev/null | LC_ALL=C sort)
USER_YES_S := $(shell find userspace/yes -type f -name '*.S' 2>/dev/null | LC_ALL=C sort)
USER_YES_OBJ := $(USER_YES_C:%.c=build/%.c.o) $(USER_YES_S:%.S=build/%.S.o)
USER_YES_DEP := $(USER_YES_C:%.c=build/%.c.d) $(USER_YES_S:%.S=build/%.S.d)

USER_INSTALL_C := $(shell find userspace/install -type f -name '*.c' 2>/dev/null | LC_ALL=C sort)
USER_INSTALL_S := $(shell find userspace/install -type f -name '*.S' 2>/dev/null | LC_ALL=C sort)
USER_INSTALL_OBJ := $(USER_INSTALL_C:%.c=build/%.c.o) $(USER_INSTALL_S:%.S=build/%.S.o)
USER_INSTALL_DEP := $(USER_INSTALL_C:%.c=build/%.c.d) $(USER_INSTALL_S:%.S=build/%.S.d)

USER_DIFF_C := $(shell find userspace/diff -type f -name '*.c' 2>/dev/null | LC_ALL=C sort)
USER_DIFF_S := $(shell find userspace/diff -type f -name '*.S' 2>/dev/null | LC_ALL=C sort)
USER_DIFF_OBJ := $(USER_DIFF_C:%.c=build/%.c.o) $(USER_DIFF_S:%.S=build/%.S.o)
USER_DIFF_DEP := $(USER_DIFF_C:%.c=build/%.c.d) $(USER_DIFF_S:%.S=build/%.S.d)

USER_TAR_C := $(shell find userspace/tar -type f -name '*.c' 2>/dev/null | LC_ALL=C sort)
USER_TAR_S := $(shell find userspace/tar -type f -name '*.S' 2>/dev/null | LC_ALL=C sort)
USER_TAR_OBJ := $(USER_TAR_C:%.c=build/%.c.o) $(USER_TAR_S:%.S=build/%.S.o)
USER_TAR_DEP := $(USER_TAR_C:%.c=build/%.c.d) $(USER_TAR_S:%.S=build/%.S.d)

USER_GZIP_C := $(shell find userspace/gzip -type f -name '*.c' 2>/dev/null | LC_ALL=C sort)
USER_GZIP_S := $(shell find userspace/gzip -type f -name '*.S' 2>/dev/null | LC_ALL=C sort)
USER_GZIP_OBJ := $(USER_GZIP_C:%.c=build/%.c.o) $(USER_GZIP_S:%.S=build/%.S.o)
USER_GZIP_DEP := $(USER_GZIP_C:%.c=build/%.c.d) $(USER_GZIP_S:%.S=build/%.S.d)

USER_PATCH_C := $(shell find userspace/patch -type f -name '*.c' 2>/dev/null | LC_ALL=C sort)
USER_PATCH_S := $(shell find userspace/patch -type f -name '*.S' 2>/dev/null | LC_ALL=C sort)
USER_PATCH_OBJ := $(USER_PATCH_C:%.c=build/%.c.o) $(USER_PATCH_S:%.S=build/%.S.o)
USER_PATCH_DEP := $(USER_PATCH_C:%.c=build/%.c.d) $(USER_PATCH_S:%.S=build/%.S.d)

USER_MAKE_C := $(shell find userspace/make -type f -name '*.c' 2>/dev/null | LC_ALL=C sort)
USER_MAKE_S := $(shell find userspace/make -type f -name '*.S' 2>/dev/null | LC_ALL=C sort)
USER_MAKE_OBJ := $(USER_MAKE_C:%.c=build/%.c.o) $(USER_MAKE_S:%.S=build/%.S.o)
USER_MAKE_DEP := $(USER_MAKE_C:%.c=build/%.c.d) $(USER_MAKE_S:%.S=build/%.S.d)

USER_SED_C := $(shell find userspace/sed -type f -name '*.c' 2>/dev/null | LC_ALL=C sort)
USER_SED_S := $(shell find userspace/sed -type f -name '*.S' 2>/dev/null | LC_ALL=C sort)
USER_SED_OBJ := $(USER_SED_C:%.c=build/%.c.o) $(USER_SED_S:%.S=build/%.S.o)
USER_SED_DEP := $(USER_SED_C:%.c=build/%.c.d) $(USER_SED_S:%.S=build/%.S.d)

USER_EXPR_C := $(shell find userspace/expr -type f -name '*.c' 2>/dev/null | LC_ALL=C sort)
USER_EXPR_S := $(shell find userspace/expr -type f -name '*.S' 2>/dev/null | LC_ALL=C sort)
USER_EXPR_OBJ := $(USER_EXPR_C:%.c=build/%.c.o) $(USER_EXPR_S:%.S=build/%.S.o)
USER_EXPR_DEP := $(USER_EXPR_C:%.c=build/%.c.d) $(USER_EXPR_S:%.S=build/%.S.d)

USER_PRINTF_C := $(shell find userspace/printf -type f -name '*.c' 2>/dev/null | LC_ALL=C sort)
USER_PRINTF_S := $(shell find userspace/printf -type f -name '*.S' 2>/dev/null | LC_ALL=C sort)
USER_PRINTF_OBJ := $(USER_PRINTF_C:%.c=build/%.c.o) $(USER_PRINTF_S:%.S=build/%.S.o)
USER_PRINTF_DEP := $(USER_PRINTF_C:%.c=build/%.c.d) $(USER_PRINTF_S:%.S=build/%.S.d)

USER_TR_C := $(shell find userspace/tr -type f -name '*.c' 2>/dev/null | LC_ALL=C sort)
USER_TR_S := $(shell find userspace/tr -type f -name '*.S' 2>/dev/null | LC_ALL=C sort)
USER_TR_OBJ := $(USER_TR_C:%.c=build/%.c.o) $(USER_TR_S:%.S=build/%.S.o)
USER_TR_DEP := $(USER_TR_C:%.c=build/%.c.d) $(USER_TR_S:%.S=build/%.S.d)

USER_DD_C := $(shell find userspace/dd -type f -name '*.c' 2>/dev/null | LC_ALL=C sort)
USER_DD_S := $(shell find userspace/dd -type f -name '*.S' 2>/dev/null | LC_ALL=C sort)
USER_DD_OBJ := $(USER_DD_C:%.c=build/%.c.o) $(USER_DD_S:%.S=build/%.S.o)
USER_DD_DEP := $(USER_DD_C:%.c=build/%.c.d) $(USER_DD_S:%.S=build/%.S.d)

USER_ED_C := $(shell find userspace/ed -type f -name '*.c' 2>/dev/null | LC_ALL=C sort)
USER_ED_S := $(shell find userspace/ed -type f -name '*.S' 2>/dev/null | LC_ALL=C sort)
USER_ED_OBJ := $(USER_ED_C:%.c=build/%.c.o) $(USER_ED_S:%.S=build/%.S.o)
USER_ED_DEP := $(USER_ED_C:%.c=build/%.c.d) $(USER_ED_S:%.S=build/%.S.d)

USER_POSIXUTILS_C := $(shell find userspace/posixutils -type f -name '*.c' 2>/dev/null | LC_ALL=C sort)
USER_POSIXUTILS_S := $(shell find userspace/posixutils -type f -name '*.S' 2>/dev/null | LC_ALL=C sort)
USER_POSIXUTILS_OBJ := $(USER_POSIXUTILS_C:%.c=build/%.c.o) $(USER_POSIXUTILS_S:%.S=build/%.S.o)
USER_POSIXUTILS_DEP := $(USER_POSIXUTILS_C:%.c=build/%.c.d) $(USER_POSIXUTILS_S:%.S=build/%.S.d)

USER_STAT_C := $(shell find userspace/stat -type f -name '*.c' 2>/dev/null | LC_ALL=C sort)
USER_STAT_S := $(shell find userspace/stat -type f -name '*.S' 2>/dev/null | LC_ALL=C sort)
USER_STAT_OBJ := $(USER_STAT_C:%.c=build/%.c.o) $(USER_STAT_S:%.S=build/%.S.o)
USER_STAT_DEP := $(USER_STAT_C:%.c=build/%.c.d) $(USER_STAT_S:%.S=build/%.S.d)

USER_CHMOD_C := $(shell find userspace/chmod -type f -name '*.c' 2>/dev/null | LC_ALL=C sort)
USER_CHMOD_S := $(shell find userspace/chmod -type f -name '*.S' 2>/dev/null | LC_ALL=C sort)
USER_CHMOD_OBJ := $(USER_CHMOD_C:%.c=build/%.c.o) $(USER_CHMOD_S:%.S=build/%.S.o)
USER_CHMOD_DEP := $(USER_CHMOD_C:%.c=build/%.c.d) $(USER_CHMOD_S:%.S=build/%.S.d)

USER_CP_C := $(shell find userspace/cp -type f -name '*.c' 2>/dev/null | LC_ALL=C sort)
USER_CP_S := $(shell find userspace/cp -type f -name '*.S' 2>/dev/null | LC_ALL=C sort)
USER_CP_OBJ := $(USER_CP_C:%.c=build/%.c.o) $(USER_CP_S:%.S=build/%.S.o)
USER_CP_DEP := $(USER_CP_C:%.c=build/%.c.d) $(USER_CP_S:%.S=build/%.S.d)

USER_RM_C := $(shell find userspace/rm -type f -name '*.c' 2>/dev/null | LC_ALL=C sort)
USER_RM_S := $(shell find userspace/rm -type f -name '*.S' 2>/dev/null | LC_ALL=C sort)
USER_RM_OBJ := $(USER_RM_C:%.c=build/%.c.o) $(USER_RM_S:%.S=build/%.S.o)
USER_RM_DEP := $(USER_RM_C:%.c=build/%.c.d) $(USER_RM_S:%.S=build/%.S.d)

USER_MKDIR_C := $(shell find userspace/mkdir -type f -name '*.c' 2>/dev/null | LC_ALL=C sort)
USER_MKDIR_S := $(shell find userspace/mkdir -type f -name '*.S' 2>/dev/null | LC_ALL=C sort)
USER_MKDIR_OBJ := $(USER_MKDIR_C:%.c=build/%.c.o) $(USER_MKDIR_S:%.S=build/%.S.o)
USER_MKDIR_DEP := $(USER_MKDIR_C:%.c=build/%.c.d) $(USER_MKDIR_S:%.S=build/%.S.d)

USER_MV_C := $(shell find userspace/mv -type f -name '*.c' 2>/dev/null | LC_ALL=C sort)
USER_MV_S := $(shell find userspace/mv -type f -name '*.S' 2>/dev/null | LC_ALL=C sort)
USER_MV_OBJ := $(USER_MV_C:%.c=build/%.c.o) $(USER_MV_S:%.S=build/%.S.o)
USER_MV_DEP := $(USER_MV_C:%.c=build/%.c.d) $(USER_MV_S:%.S=build/%.S.d)

USER_TAP_C := $(shell find userspace/tap -type f -name '*.c' 2>/dev/null | LC_ALL=C sort)
USER_TAP_S := $(shell find userspace/tap -type f -name '*.S' 2>/dev/null | LC_ALL=C sort)
USER_TAP_OBJ := $(USER_TAP_C:%.c=build/%.c.o) $(USER_TAP_S:%.S=build/%.S.o)
USER_TAP_DEP := $(USER_TAP_C:%.c=build/%.c.d) $(USER_TAP_S:%.S=build/%.S.d)

USER_SVSCAN_C := $(shell find userspace/svscan -type f -name '*.c' 2>/dev/null | LC_ALL=C sort)
USER_SVSCAN_S := $(shell find userspace/svscan -type f -name '*.S' 2>/dev/null | LC_ALL=C sort)
USER_SVSCAN_OBJ := $(USER_SVSCAN_C:%.c=build/%.c.o) $(USER_SVSCAN_S:%.S=build/%.S.o)
USER_SVSCAN_DEP := $(USER_SVSCAN_C:%.c=build/%.c.d) $(USER_SVSCAN_S:%.S=build/%.S.d)

USER_WEBD_C := $(shell find userspace/webd -type f -name '*.c' 2>/dev/null | LC_ALL=C sort)
USER_WEBD_S := $(shell find userspace/webd -type f -name '*.S' 2>/dev/null | LC_ALL=C sort)
USER_WEBD_OBJ := $(USER_WEBD_C:%.c=build/%.c.o) $(USER_WEBD_S:%.S=build/%.S.o)
USER_WEBD_DEP := $(USER_WEBD_C:%.c=build/%.c.d) $(USER_WEBD_S:%.S=build/%.S.d)

USER_HTTPGET_C := $(shell find userspace/httpget -type f -name '*.c' 2>/dev/null | LC_ALL=C sort) userspace/wifihttpprobe/http_exact.c
USER_HTTPGET_S := $(shell find userspace/httpget -type f -name '*.S' 2>/dev/null | LC_ALL=C sort)
USER_HTTPGET_OBJ := $(USER_HTTPGET_C:%.c=build/%.c.o) $(USER_HTTPGET_S:%.S=build/%.S.o)
USER_HTTPGET_DEP := $(USER_HTTPGET_C:%.c=build/%.c.d) $(USER_HTTPGET_S:%.S=build/%.S.d)

USER_UDPDNS_C := $(shell find userspace/udpdns -type f -name '*.c' 2>/dev/null | LC_ALL=C sort)
USER_UDPDNS_S := $(shell find userspace/udpdns -type f -name '*.S' 2>/dev/null | LC_ALL=C sort)
USER_UDPDNS_OBJ := $(USER_UDPDNS_C:%.c=build/%.c.o) $(USER_UDPDNS_S:%.S=build/%.S.o)
USER_UDPDNS_DEP := $(USER_UDPDNS_C:%.c=build/%.c.d) $(USER_UDPDNS_S:%.S=build/%.S.d)

USER_UDPECHO_C := $(shell find userspace/udpecho -type f -name '*.c' 2>/dev/null | LC_ALL=C sort)
USER_UDPECHO_S := $(shell find userspace/udpecho -type f -name '*.S' 2>/dev/null | LC_ALL=C sort)
USER_UDPECHO_OBJ := $(USER_UDPECHO_C:%.c=build/%.c.o) $(USER_UDPECHO_S:%.S=build/%.S.o)
USER_UDPECHO_DEP := $(USER_UDPECHO_C:%.c=build/%.c.d) $(USER_UDPECHO_S:%.S=build/%.S.d)

USER_NETSTAT_C := $(shell find userspace/netstat -type f -name '*.c' 2>/dev/null | LC_ALL=C sort)
USER_NETSTAT_S := $(shell find userspace/netstat -type f -name '*.S' 2>/dev/null | LC_ALL=C sort)
USER_NETSTAT_OBJ := $(USER_NETSTAT_C:%.c=build/%.c.o) $(USER_NETSTAT_S:%.S=build/%.S.o)
USER_NETSTAT_DEP := $(USER_NETSTAT_C:%.c=build/%.c.d) $(USER_NETSTAT_S:%.S=build/%.S.d)

USER_IFCONFIG_C := $(shell find userspace/ifconfig -type f -name '*.c' 2>/dev/null | LC_ALL=C sort)
USER_IFCONFIG_S := $(shell find userspace/ifconfig -type f -name '*.S' 2>/dev/null | LC_ALL=C sort)
USER_IFCONFIG_OBJ := $(USER_IFCONFIG_C:%.c=build/%.c.o) $(USER_IFCONFIG_S:%.S=build/%.S.o)
USER_IFCONFIG_DEP := $(USER_IFCONFIG_C:%.c=build/%.c.d) $(USER_IFCONFIG_S:%.S=build/%.S.d)

USER_ROUTE_C := $(shell find userspace/route -type f -name '*.c' 2>/dev/null | LC_ALL=C sort)
USER_ROUTE_S := $(shell find userspace/route -type f -name '*.S' 2>/dev/null | LC_ALL=C sort)
USER_ROUTE_OBJ := $(USER_ROUTE_C:%.c=build/%.c.o) $(USER_ROUTE_S:%.S=build/%.S.o)
USER_ROUTE_DEP := $(USER_ROUTE_C:%.c=build/%.c.d) $(USER_ROUTE_S:%.S=build/%.S.d)

USER_ARP_C := $(shell find userspace/arp -type f -name '*.c' 2>/dev/null | LC_ALL=C sort)
USER_ARP_S := $(shell find userspace/arp -type f -name '*.S' 2>/dev/null | LC_ALL=C sort)
USER_ARP_OBJ := $(USER_ARP_C:%.c=build/%.c.o) $(USER_ARP_S:%.S=build/%.S.o)
USER_ARP_DEP := $(USER_ARP_C:%.c=build/%.c.d) $(USER_ARP_S:%.S=build/%.S.d)

USER_PING_C := $(shell find userspace/ping -type f -name '*.c' 2>/dev/null | LC_ALL=C sort)
USER_PING_S := $(shell find userspace/ping -type f -name '*.S' 2>/dev/null | LC_ALL=C sort)
USER_PING_OBJ := $(USER_PING_C:%.c=build/%.c.o) $(USER_PING_S:%.S=build/%.S.o)
USER_PING_DEP := $(USER_PING_C:%.c=build/%.c.d) $(USER_PING_S:%.S=build/%.S.d)

USER_HOST_C := $(shell find userspace/host -type f -name '*.c' 2>/dev/null | LC_ALL=C sort)
USER_HOST_S := $(shell find userspace/host -type f -name '*.S' 2>/dev/null | LC_ALL=C sort)
USER_HOST_OBJ := $(USER_HOST_C:%.c=build/%.c.o) $(USER_HOST_S:%.S=build/%.S.o)
USER_HOST_DEP := $(USER_HOST_C:%.c=build/%.c.d) $(USER_HOST_S:%.S=build/%.S.d)

USER_NETCHECK_C := $(shell find userspace/netcheck -type f -name '*.c' 2>/dev/null | LC_ALL=C sort)
USER_NETCHECK_S := $(shell find userspace/netcheck -type f -name '*.S' 2>/dev/null | LC_ALL=C sort)
USER_NETCHECK_OBJ := $(USER_NETCHECK_C:%.c=build/%.c.o) $(USER_NETCHECK_S:%.S=build/%.S.o)
USER_NETCHECK_DEP := $(USER_NETCHECK_C:%.c=build/%.c.d) $(USER_NETCHECK_S:%.S=build/%.S.d)

USER_NETABI_C := $(shell find userspace/netabi -type f -name '*.c' 2>/dev/null | LC_ALL=C sort)
USER_NETABI_S := $(shell find userspace/netabi -type f -name '*.S' 2>/dev/null | LC_ALL=C sort)
USER_NETABI_OBJ := $(USER_NETABI_C:%.c=build/%.c.o) $(USER_NETABI_S:%.S=build/%.S.o)
USER_NETABI_DEP := $(USER_NETABI_C:%.c=build/%.c.d) $(USER_NETABI_S:%.S=build/%.S.d)

USER_TCPSTRESS_C := $(shell find userspace/tcpstress -type f -name '*.c' 2>/dev/null | LC_ALL=C sort)
USER_TCPSTRESS_S := $(shell find userspace/tcpstress -type f -name '*.S' 2>/dev/null | LC_ALL=C sort)
USER_TCPSTRESS_OBJ := $(USER_TCPSTRESS_C:%.c=build/%.c.o) $(USER_TCPSTRESS_S:%.S=build/%.S.o)
USER_TCPSTRESS_DEP := $(USER_TCPSTRESS_C:%.c=build/%.c.d) $(USER_TCPSTRESS_S:%.S=build/%.S.d)

USER_TCPPROBE_C := $(shell find userspace/tcpprobe -type f -name '*.c' 2>/dev/null | LC_ALL=C sort)
USER_TCPPROBE_S := $(shell find userspace/tcpprobe -type f -name '*.S' 2>/dev/null | LC_ALL=C sort)
USER_TCPPROBE_OBJ := $(USER_TCPPROBE_C:%.c=build/%.c.o) $(USER_TCPPROBE_S:%.S=build/%.S.o)
USER_TCPPROBE_DEP := $(USER_TCPPROBE_C:%.c=build/%.c.d) $(USER_TCPPROBE_S:%.S=build/%.S.d)

USER_SYSABI_C := $(shell find userspace/sysabi -type f -name '*.c' 2>/dev/null | LC_ALL=C sort)
USER_SYSABI_S := $(shell find userspace/sysabi -type f -name '*.S' 2>/dev/null | LC_ALL=C sort)
USER_SYSABI_OBJ := $(USER_SYSABI_C:%.c=build/%.c.o) $(USER_SYSABI_S:%.S=build/%.S.o)
USER_SYSABI_DEP := $(USER_SYSABI_C:%.c=build/%.c.d) $(USER_SYSABI_S:%.S=build/%.S.d)

USER_SPIN_C := $(shell find userspace/spin -type f -name '*.c' 2>/dev/null | LC_ALL=C sort)
USER_SPIN_S := $(shell find userspace/spin -type f -name '*.S' 2>/dev/null | LC_ALL=C sort)
USER_SPIN_OBJ := $(USER_SPIN_C:%.c=build/%.c.o) $(USER_SPIN_S:%.S=build/%.S.o)
USER_SPIN_DEP := $(USER_SPIN_C:%.c=build/%.c.d) $(USER_SPIN_S:%.S=build/%.S.d)

USER_FPDEMO_C := $(shell find userspace/fpdemo -type f -name '*.c' 2>/dev/null | LC_ALL=C sort)
USER_FPDEMO_S := $(shell find userspace/fpdemo -type f -name '*.S' 2>/dev/null | LC_ALL=C sort)
USER_FPDEMO_OBJ := $(USER_FPDEMO_C:%.c=build/%.c.o) $(USER_FPDEMO_S:%.S=build/%.S.o)
USER_FPDEMO_DEP := $(USER_FPDEMO_C:%.c=build/%.c.d) $(USER_FPDEMO_S:%.S=build/%.S.d)

USER_UI_C := $(shell find userspace/ui -type f -name '*.c' 2>/dev/null | LC_ALL=C sort)
USER_UI_S := $(shell find userspace/ui -type f -name '*.S' 2>/dev/null | LC_ALL=C sort)
USER_UI_OBJ := $(USER_UI_C:%.c=build/%.c.o) $(USER_UI_S:%.S=build/%.S.o)
USER_UI_DEP := $(USER_UI_C:%.c=build/%.c.d) $(USER_UI_S:%.S=build/%.S.d)

USER_DESKTOP_C := $(shell find userspace/desktop -type f -name '*.c' 2>/dev/null | LC_ALL=C sort)
USER_DESKTOP_S := $(shell find userspace/desktop -type f -name '*.S' 2>/dev/null | LC_ALL=C sort)
USER_DESKTOP_OBJ := $(USER_DESKTOP_C:%.c=build/%.c.o) $(USER_DESKTOP_S:%.S=build/%.S.o)
USER_DESKTOP_DEP := $(USER_DESKTOP_C:%.c=build/%.c.d) $(USER_DESKTOP_S:%.S=build/%.S.d)

USER_DISPLAYD_C := $(shell find userspace/displayd -type f -name '*.c' 2>/dev/null | LC_ALL=C sort)
USER_DISPLAYD_S := $(shell find userspace/displayd -type f -name '*.S' 2>/dev/null | LC_ALL=C sort)
USER_DISPLAYD_OBJ := $(USER_DISPLAYD_C:%.c=build/%.c.o) $(USER_DISPLAYD_S:%.S=build/%.S.o)
USER_DISPLAYD_DEP := $(USER_DISPLAYD_C:%.c=build/%.c.d) $(USER_DISPLAYD_S:%.S=build/%.S.d)

USER_GUI_C := $(shell find userspace/gui -type f -name '*.c' 2>/dev/null | LC_ALL=C sort)
USER_GUI_S := $(shell find userspace/gui -type f -name '*.S' 2>/dev/null | LC_ALL=C sort)
USER_GUI_OBJ := $(USER_GUI_C:%.c=build/%.c.o) $(USER_GUI_S:%.S=build/%.S.o)
USER_GUI_DEP := $(USER_GUI_C:%.c=build/%.c.d) $(USER_GUI_S:%.S=build/%.S.d)

USER_SURFACEDEMO_C := $(shell find userspace/surfacedemo -type f -name '*.c' 2>/dev/null | LC_ALL=C sort)
USER_SURFACEDEMO_S := $(shell find userspace/surfacedemo -type f -name '*.S' 2>/dev/null | LC_ALL=C sort)
USER_SURFACEDEMO_OBJ := $(USER_SURFACEDEMO_C:%.c=build/%.c.o) $(USER_SURFACEDEMO_S:%.S=build/%.S.o)
USER_SURFACEDEMO_DEP := $(USER_SURFACEDEMO_C:%.c=build/%.c.d) $(USER_SURFACEDEMO_S:%.S=build/%.S.d)

USER_GUI2DEMO_C := $(shell find userspace/gui2demo -type f -name '*.c' 2>/dev/null | LC_ALL=C sort)
USER_GUI2DEMO_S := $(shell find userspace/gui2demo -type f -name '*.S' 2>/dev/null | LC_ALL=C sort)
USER_GUI2DEMO_OBJ := $(USER_GUI2DEMO_C:%.c=build/%.c.o) $(USER_GUI2DEMO_S:%.S=build/%.S.o)
USER_GUI2DEMO_DEP := $(USER_GUI2DEMO_C:%.c=build/%.c.d) $(USER_GUI2DEMO_S:%.S=build/%.S.d)

USER_GUIFAIL_C := $(shell find userspace/guifail -type f -name '*.c' 2>/dev/null | LC_ALL=C sort)
USER_GUIFAIL_S := $(shell find userspace/guifail -type f -name '*.S' 2>/dev/null | LC_ALL=C sort)
USER_GUIFAIL_OBJ := $(USER_GUIFAIL_C:%.c=build/%.c.o) $(USER_GUIFAIL_S:%.S=build/%.S.o)
USER_GUIFAIL_DEP := $(USER_GUIFAIL_C:%.c=build/%.c.d) $(USER_GUIFAIL_S:%.S=build/%.S.d)

USER_CALC_C := $(shell find userspace/calc -type f -name '*.c' 2>/dev/null | LC_ALL=C sort)
USER_CALC_S := $(shell find userspace/calc -type f -name '*.S' 2>/dev/null | LC_ALL=C sort)
USER_CALC_OBJ := $(USER_CALC_C:%.c=build/%.c.o) $(USER_CALC_S:%.S=build/%.S.o)
USER_CALC_DEP := $(USER_CALC_C:%.c=build/%.c.d) $(USER_CALC_S:%.S=build/%.S.d)

USER_NOTES_C := $(shell find userspace/notes -type f -name '*.c' 2>/dev/null | LC_ALL=C sort)
USER_NOTES_S := $(shell find userspace/notes -type f -name '*.S' 2>/dev/null | LC_ALL=C sort)
USER_NOTES_OBJ := $(USER_NOTES_C:%.c=build/%.c.o) $(USER_NOTES_S:%.S=build/%.S.o)
USER_NOTES_DEP := $(USER_NOTES_C:%.c=build/%.c.d) $(USER_NOTES_S:%.S=build/%.S.d)

USER_TEXTEDIT_C := $(shell find userspace/textedit -type f -name '*.c' 2>/dev/null | LC_ALL=C sort)
USER_TEXTEDIT_S := $(shell find userspace/textedit -type f -name '*.S' 2>/dev/null | LC_ALL=C sort)
USER_TEXTEDIT_OBJ := $(USER_TEXTEDIT_C:%.c=build/%.c.o) $(USER_TEXTEDIT_S:%.S=build/%.S.o)
USER_TEXTEDIT_DEP := $(USER_TEXTEDIT_C:%.c=build/%.c.d) $(USER_TEXTEDIT_S:%.S=build/%.S.d)

USER_PAINT_C := $(shell find userspace/paint -type f -name '*.c' 2>/dev/null | LC_ALL=C sort)
USER_PAINT_S := $(shell find userspace/paint -type f -name '*.S' 2>/dev/null | LC_ALL=C sort)
USER_PAINT_OBJ := $(USER_PAINT_C:%.c=build/%.c.o) $(USER_PAINT_S:%.S=build/%.S.o)
USER_PAINT_DEP := $(USER_PAINT_C:%.c=build/%.c.d) $(USER_PAINT_S:%.S=build/%.S.d)

USER_FILEMAN_C := $(shell find userspace/fileman -type f -name '*.c' 2>/dev/null | LC_ALL=C sort)
USER_FILEMAN_S := $(shell find userspace/fileman -type f -name '*.S' 2>/dev/null | LC_ALL=C sort)
USER_FILEMAN_OBJ := $(USER_FILEMAN_C:%.c=build/%.c.o) $(USER_FILEMAN_S:%.S=build/%.S.o)
USER_FILEMAN_DEP := $(USER_FILEMAN_C:%.c=build/%.c.d) $(USER_FILEMAN_S:%.S=build/%.S.d)

USER_POSIXDEMO_C := $(shell find userspace/posixdemo -type f -name '*.c' 2>/dev/null | LC_ALL=C sort)
USER_POSIXDEMO_S := $(shell find userspace/posixdemo -type f -name '*.S' 2>/dev/null | LC_ALL=C sort)
USER_POSIXDEMO_OBJ := $(USER_POSIXDEMO_C:%.c=build/%.c.o) $(USER_POSIXDEMO_S:%.S=build/%.S.o)
USER_POSIXDEMO_DEP := $(USER_POSIXDEMO_C:%.c=build/%.c.d) $(USER_POSIXDEMO_S:%.S=build/%.S.d)

USER_THREADSTRESS_C := $(shell find userspace/threadstress -type f -name '*.c' 2>/dev/null | LC_ALL=C sort)
USER_THREADSTRESS_S := $(shell find userspace/threadstress -type f -name '*.S' 2>/dev/null | LC_ALL=C sort)
USER_THREADSTRESS_OBJ := $(USER_THREADSTRESS_C:%.c=build/%.c.o) $(USER_THREADSTRESS_S:%.S=build/%.S.o)
USER_THREADSTRESS_DEP := $(USER_THREADSTRESS_C:%.c=build/%.c.d) $(USER_THREADSTRESS_S:%.S=build/%.S.d)

USER_EXECDEMO_C := $(shell find userspace/execdemo -type f -name '*.c' 2>/dev/null | LC_ALL=C sort)
USER_EXECDEMO_S := $(shell find userspace/execdemo -type f -name '*.S' 2>/dev/null | LC_ALL=C sort)
USER_EXECDEMO_OBJ := $(USER_EXECDEMO_C:%.c=build/%.c.o) $(USER_EXECDEMO_S:%.S=build/%.S.o)
USER_EXECDEMO_DEP := $(USER_EXECDEMO_C:%.c=build/%.c.d) $(USER_EXECDEMO_S:%.S=build/%.S.d)

USER_FDPROBE_C := $(shell find userspace/fdprobe -type f -name '*.c' 2>/dev/null | LC_ALL=C sort)
USER_FDPROBE_S := $(shell find userspace/fdprobe -type f -name '*.S' 2>/dev/null | LC_ALL=C sort)
USER_FDPROBE_OBJ := $(USER_FDPROBE_C:%.c=build/%.c.o) $(USER_FDPROBE_S:%.S=build/%.S.o)
USER_FDPROBE_DEP := $(USER_FDPROBE_C:%.c=build/%.c.d) $(USER_FDPROBE_S:%.S=build/%.S.d)

USER_LOCKPROBE_C := $(shell find userspace/lockprobe -type f -name '*.c' 2>/dev/null | LC_ALL=C sort)
USER_LOCKPROBE_S := $(shell find userspace/lockprobe -type f -name '*.S' 2>/dev/null | LC_ALL=C sort)
USER_LOCKPROBE_OBJ := $(USER_LOCKPROBE_C:%.c=build/%.c.o) $(USER_LOCKPROBE_S:%.S=build/%.S.o)
USER_LOCKPROBE_DEP := $(USER_LOCKPROBE_C:%.c=build/%.c.d) $(USER_LOCKPROBE_S:%.S=build/%.S.d)

USER_TTYDEMO_C := $(shell find userspace/ttydemo -type f -name '*.c' 2>/dev/null | LC_ALL=C sort)
USER_TTYDEMO_S := $(shell find userspace/ttydemo -type f -name '*.S' 2>/dev/null | LC_ALL=C sort)
USER_TTYDEMO_OBJ := $(USER_TTYDEMO_C:%.c=build/%.c.o) $(USER_TTYDEMO_S:%.S=build/%.S.o)
USER_TTYDEMO_DEP := $(USER_TTYDEMO_C:%.c=build/%.c.d) $(USER_TTYDEMO_S:%.S=build/%.S.d)

USER_PROFILE_C := $(wildcard userspace/profile/*.c)
USER_PROFILE_OBJ := $(USER_PROFILE_C:%.c=build/%.c.o)
USER_PROFILE_DEP := $(USER_PROFILE_C:%.c=build/%.c.d)
USER_JSONDEMO_C := $(shell find userspace/jsondemo -type f -name '*.c' 2>/dev/null | LC_ALL=C sort)
USER_JSONDEMO_S := $(shell find userspace/jsondemo -type f -name '*.S' 2>/dev/null | LC_ALL=C sort)
USER_JSONDEMO_OBJ := $(USER_JSONDEMO_C:%.c=build/%.c.o) $(USER_JSONDEMO_S:%.S=build/%.S.o)
USER_JSONDEMO_DEP := $(USER_JSONDEMO_C:%.c=build/%.c.d) $(USER_JSONDEMO_S:%.S=build/%.S.d)

USER_INIDEMO_C := $(shell find userspace/inidemo -type f -name '*.c' 2>/dev/null | LC_ALL=C sort)
USER_INIDEMO_S := $(shell find userspace/inidemo -type f -name '*.S' 2>/dev/null | LC_ALL=C sort)
USER_INIDEMO_OBJ := $(USER_INIDEMO_C:%.c=build/%.c.o) $(USER_INIDEMO_S:%.S=build/%.S.o)
USER_INIDEMO_DEP := $(USER_INIDEMO_C:%.c=build/%.c.d) $(USER_INIDEMO_S:%.S=build/%.S.d)

USER_LINEDEMO_C := $(shell find userspace/linedemo -type f -name '*.c' 2>/dev/null | LC_ALL=C sort)
USER_LINEDEMO_S := $(shell find userspace/linedemo -type f -name '*.S' 2>/dev/null | LC_ALL=C sort)
USER_LINEDEMO_OBJ := $(USER_LINEDEMO_C:%.c=build/%.c.o) $(USER_LINEDEMO_S:%.S=build/%.S.o)
USER_LINEDEMO_DEP := $(USER_LINEDEMO_C:%.c=build/%.c.d) $(USER_LINEDEMO_S:%.S=build/%.S.d)

USER_SQLITEDEMO_C := $(shell find userspace/sqlitedemo -type f -name '*.c' 2>/dev/null | LC_ALL=C sort)
USER_SQLITEDEMO_S := $(shell find userspace/sqlitedemo -type f -name '*.S' 2>/dev/null | LC_ALL=C sort)
USER_SQLITEDEMO_OBJ := $(USER_SQLITEDEMO_C:%.c=build/%.c.o) $(USER_SQLITEDEMO_S:%.S=build/%.S.o)
USER_SQLITEDEMO_DEP := $(USER_SQLITEDEMO_C:%.c=build/%.c.d) $(USER_SQLITEDEMO_S:%.S=build/%.S.d)

USER_ZLIBDEMO_C := $(shell find userspace/zlibdemo -type f -name '*.c' 2>/dev/null | LC_ALL=C sort)
USER_ZLIBDEMO_S := $(shell find userspace/zlibdemo -type f -name '*.S' 2>/dev/null | LC_ALL=C sort)
USER_ZLIBDEMO_OBJ := $(USER_ZLIBDEMO_C:%.c=build/%.c.o) $(USER_ZLIBDEMO_S:%.S=build/%.S.o)
USER_ZLIBDEMO_DEP := $(USER_ZLIBDEMO_C:%.c=build/%.c.d) $(USER_ZLIBDEMO_S:%.S=build/%.S.d)

USER_LUA_C := $(shell find userspace/lua -type f -name '*.c' 2>/dev/null | LC_ALL=C sort)
USER_LUA_S := $(shell find userspace/lua -type f -name '*.S' 2>/dev/null | LC_ALL=C sort)
USER_LUA_OBJ := $(USER_LUA_C:%.c=build/%.c.o) $(USER_LUA_S:%.S=build/%.S.o)
USER_LUA_DEP := $(USER_LUA_C:%.c=build/%.c.d) $(USER_LUA_S:%.S=build/%.S.d)

USER_UVDEMO_C := $(shell find userspace/uvdemo -type f -name '*.c' 2>/dev/null | LC_ALL=C sort)
USER_UVDEMO_S := $(shell find userspace/uvdemo -type f -name '*.S' 2>/dev/null | LC_ALL=C sort)
USER_UVDEMO_OBJ := $(USER_UVDEMO_C:%.c=build/%.c.o) $(USER_UVDEMO_S:%.S=build/%.S.o)
USER_UVDEMO_DEP := $(USER_UVDEMO_C:%.c=build/%.c.d) $(USER_UVDEMO_S:%.S=build/%.S.d)

USER_LIBUVDEMO_C := $(shell find userspace/libuvdemo -type f -name '*.c' 2>/dev/null | LC_ALL=C sort)
USER_LIBUVDEMO_S := $(shell find userspace/libuvdemo -type f -name '*.S' 2>/dev/null | LC_ALL=C sort)
USER_LIBUVDEMO_OBJ := $(USER_LIBUVDEMO_C:%.c=build/%.c.o) $(USER_LIBUVDEMO_S:%.S=build/%.S.o)
USER_LIBUVDEMO_DEP := $(USER_LIBUVDEMO_C:%.c=build/%.c.d) $(USER_LIBUVDEMO_S:%.S=build/%.S.d)

USER_NODEPROBE_C := $(shell find userspace/nodeprobe -type f -name '*.c' 2>/dev/null | LC_ALL=C sort)
USER_NODEPROBE_S := $(shell find userspace/nodeprobe -type f -name '*.S' 2>/dev/null | LC_ALL=C sort)
USER_NODEPROBE_OBJ := $(USER_NODEPROBE_C:%.c=build/%.c.o) $(USER_NODEPROBE_S:%.S=build/%.S.o)
USER_NODEPROBE_DEP := $(USER_NODEPROBE_C:%.c=build/%.c.d) $(USER_NODEPROBE_S:%.S=build/%.S.d)
USER_LIBCPROBE_C := $(shell find userspace/libcprobe -type f -name '*.c' 2>/dev/null | LC_ALL=C sort)
USER_LIBCPROBE_S := $(shell find userspace/libcprobe -type f -name '*.S' 2>/dev/null | LC_ALL=C sort)
USER_LIBCPROBE_OBJ := $(USER_LIBCPROBE_C:%.c=build/%.c.o) $(USER_LIBCPROBE_S:%.S=build/%.S.o)
USER_LIBCPROBE_DEP := $(USER_LIBCPROBE_C:%.c=build/%.c.d) $(USER_LIBCPROBE_S:%.S=build/%.S.d)

USER_TLSPROBE_C := $(shell find userspace/tlsprobe -type f -name '*.c' 2>/dev/null | LC_ALL=C sort)
USER_TLSPROBE_S := $(shell find userspace/tlsprobe -type f -name '*.S' 2>/dev/null | LC_ALL=C sort)
USER_TLSPROBE_OBJ := $(USER_TLSPROBE_C:%.c=build/%.c.o) $(USER_TLSPROBE_S:%.S=build/%.S.o)
USER_TLSPROBE_DEP := $(USER_TLSPROBE_C:%.c=build/%.c.d) $(USER_TLSPROBE_S:%.S=build/%.S.d)
USER_CXXPROBE_CC := $(shell find userspace/cxxprobe -type f -name '*.cc' 2>/dev/null | LC_ALL=C sort)
USER_CXXPROBE_OBJ := $(USER_CXXPROBE_CC:%.cc=build/%.cc.o)
USER_CXXPROBE_DEP := $(USER_CXXPROBE_CC:%.cc=build/%.cc.d)
USER_CXXSTLPROBE_CC := $(shell find userspace/cxxstlprobe -type f -name '*.cc' 2>/dev/null | LC_ALL=C sort)
USER_CXXSTLPROBE_OBJ := $(USER_CXXSTLPROBE_CC:%.cc=build/%.cc.o)
USER_CXXSTLPROBE_DEP := $(USER_CXXSTLPROBE_CC:%.cc=build/%.cc.d)

USER_LIB_C := $(shell find userspace/lib/src -type f -name '*.c' 2>/dev/null | LC_ALL=C sort)
USER_LIB_CC := $(shell find userspace/lib/src -type f -name '*.cc' 2>/dev/null | LC_ALL=C sort)
USER_LIB_S := $(shell find userspace/lib/src -type f -name '*.S' 2>/dev/null | LC_ALL=C sort)
USER_LIB_OBJ := $(USER_LIB_C:%.c=build/%.c.o) $(USER_LIB_CC:%.cc=build/%.cc.o) $(USER_LIB_S:%.S=build/%.S.o)
USER_LIB_DEP := $(USER_LIB_C:%.c=build/%.c.d) $(USER_LIB_CC:%.cc=build/%.cc.d) $(USER_LIB_S:%.S=build/%.S.d)

ZLIB_C := \
	ports/upstream/zlib/adler32.c \
	ports/upstream/zlib/compress.c \
	ports/upstream/zlib/crc32.c \
	ports/upstream/zlib/deflate.c \
	ports/upstream/zlib/infback.c \
	ports/upstream/zlib/inffast.c \
	ports/upstream/zlib/inflate.c \
	ports/upstream/zlib/inftrees.c \
	ports/upstream/zlib/trees.c \
	ports/upstream/zlib/uncompr.c \
	ports/upstream/zlib/zutil.c
ZLIB_OBJ := $(ZLIB_C:%.c=build/%.c.o)
ZLIB_DEP := $(ZLIB_C:%.c=build/%.c.d)

MINIZIP_C := \
	ports/upstream/zlib/contrib/minizip/ioapi.c \
	ports/upstream/zlib/contrib/minizip/zip.c
MINIZIP_PROGRAM_DIR := build/ports/srvros/minizip
MINIZIP_PATCHED_C := $(MINIZIP_PROGRAM_DIR)/minizip.c
MINIZIP_OBJ := $(MINIZIP_C:%.c=build/%.c.o) $(MINIZIP_PATCHED_C:.c=.c.o)
MINIZIP_DEP := $(MINIZIP_OBJ:.o=.d)

MINIUNZ_PATCHED_C := $(addprefix $(MINIZIP_PROGRAM_DIR)/,miniunz.c unzip.c)
MINIUNZ_OBJ := build/ports/upstream/zlib/contrib/minizip/ioapi.c.o $(MINIUNZ_PATCHED_C:.c=.c.o)
MINIUNZ_DEP := $(MINIUNZ_OBJ:.o=.d)

CJSON_C := ports/upstream/cjson/cJSON.c
CJSON_OBJ := $(CJSON_C:%.c=build/%.c.o)
CJSON_DEP := $(CJSON_C:%.c=build/%.c.d)

INI_C := ports/upstream/inih/ini.c
INI_OBJ := $(INI_C:%.c=build/%.c.o)
INI_DEP := $(INI_C:%.c=build/%.c.d)

LINENOISE_C := ports/srvros/linenoise.c
LINENOISE_OBJ := $(LINENOISE_C:%.c=build/%.c.o)
LINENOISE_DEP := $(LINENOISE_C:%.c=build/%.c.d)

UV_SRVROS_C := ports/srvros/uv.c
UV_SRVROS_OBJ := $(UV_SRVROS_C:%.c=build/%.c.o)
UV_SRVROS_DEP := $(UV_SRVROS_C:%.c=build/%.c.d)
UV_UPSTREAM_CORE_C := ports/upstream/libuv/src/version.c
UV_UPSTREAM_CORE_OBJ := $(UV_UPSTREAM_CORE_C:%.c=build/%.c.o)
UV_UPSTREAM_CORE_DEP := $(UV_UPSTREAM_CORE_C:%.c=build/%.c.d)

SQLITE_C := ports/upstream/sqlite/sqlite3.c
SQLITE_OBJ := $(SQLITE_C:%.c=build/%.c.o)
SQLITE_DEP := $(SQLITE_C:%.c=build/%.c.d)

BYACC_C := \
	ports/upstream/byacc/closure.c \
	ports/upstream/byacc/error.c \
	ports/upstream/byacc/graph.c \
	ports/upstream/byacc/lalr.c \
	ports/upstream/byacc/lr0.c \
	ports/upstream/byacc/mkpar.c \
	ports/upstream/byacc/mstring.c \
	ports/upstream/byacc/output.c \
	ports/upstream/byacc/reader.c \
	ports/upstream/byacc/symtab.c \
	ports/upstream/byacc/verbose.c \
	ports/upstream/byacc/warshall.c \
	ports/upstream/byacc/yaccpar.c
BYACC_MAIN := build/ports/srvros/byacc/main.c
BYACC_OBJ := $(BYACC_C:%.c=build/%.c.o) $(BYACC_MAIN:.c=.c.o)
BYACC_DEP := $(BYACC_OBJ:.o=.d)

LUA_SRVROS_DIR := build/ports/lua-srvros
LUA_PREPARED := $(LUA_SRVROS_DIR)/.prepared
LUA_CORE_NAMES := \
	lapi.c \
	lauxlib.c \
	lbaselib.c \
	lcode.c \
	lcorolib.c \
	lctype.c \
	ldblib.c \
	ldebug.c \
	ldo.c \
	ldump.c \
	lfunc.c \
	lgc.c \
	liolib.c \
	llex.c \
	loadlib.c \
	lmathlib.c \
	lmem.c \
	lobject.c \
	loslib.c \
	lopcodes.c \
	lparser.c \
	lstate.c \
	lstring.c \
	lstrlib.c \
	ltable.c \
	ltablib.c \
	ltm.c \
	lundump.c \
	lutf8lib.c \
	lvm.c \
	lzio.c
LUA_CORE_C := $(addprefix $(LUA_SRVROS_DIR)/,$(LUA_CORE_NAMES))
LUA_CORE_OBJ := $(LUA_CORE_C:%.c=%.c.o)
LUA_CORE_DEP := $(LUA_CORE_C:%.c=%.c.d)

.PHONY: all
all: $(IMAGE)

.PHONY: check-host smoke
check-host:
	$(PYTHON) tools/check_host.py

# Sequential: each harness uses a disposable disk and its own QEMU instance.
smoke: $(IMAGE) $(USB_IMAGE) test-core
	$(PYTHON) -m unittest discover -s tools -p test_cli_harness.py
	$(PYTHON) tools/sysabi_smoke.py --qemu $(QEMU) --boot-wait $(SMOKE_BOOT_WAIT)
	$(PYTHON) tools/cli_smoke.py --qemu $(QEMU) --boot-wait $(SMOKE_BOOT_WAIT)
	$(PYTHON) tools/shell_edit_smoke.py --qemu $(QEMU) --boot-wait $(SMOKE_BOOT_WAIT) --send-delay 0.003
	$(PYTHON) tools/uefi_usb_smoke.py --qemu $(QEMU) --boot-wait $(SMOKE_BOOT_WAIT) --usb-type-text "echo usb-input-ok" --usb-type-expect "usb-input-ok"
	$(PYTHON) tools/displayd_smoke.py --qemu $(QEMU) --boot-wait $(SMOKE_BOOT_WAIT)

$(LIMINE_DIR)/.ready:
	mkdir -p build
	rm -rf $(LIMINE_DIR)
	git clone --depth=1 --branch=v11.x-binary https://github.com/limine-bootloader/limine.git $(LIMINE_DIR)
	git -C $(LIMINE_DIR) fetch --depth=1 origin $(LIMINE_COMMIT)
	git -C $(LIMINE_DIR) checkout --detach $(LIMINE_COMMIT)
ifeq ($(HOST_EXE),)
	$(MAKE) -C $(LIMINE_DIR) CC=$(HOST_CC)
endif
	touch $@

$(LIMINE_PROTOCOL_DIR)/.ready:
	mkdir -p build
	rm -rf $(LIMINE_PROTOCOL_DIR)
	git clone --depth=1 https://github.com/limine-bootloader/limine-protocol.git $(LIMINE_PROTOCOL_DIR)
	git -C $(LIMINE_PROTOCOL_DIR) fetch --depth=1 origin $(LIMINE_PROTOCOL_COMMIT)
	git -C $(LIMINE_PROTOCOL_DIR) checkout --detach $(LIMINE_PROTOCOL_COMMIT)
	touch $@

$(ZIG):
	$(PYTHON) tools/bootstrap_zig.py --version $(ZIG_VERSION) --output $(ZIG_DIR)

$(KERNEL): $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready $(KERNEL_OBJ) kernel/linker.ld
	mkdir -p $(dir $@)
	$(LD) $(LDFLAGS) --wrap=uacpi_notify_all $(KERNEL_OBJ) -o $@

# v35 wake attribution uses a separate kernel without the Limine MP request.
AIR71_WAKE_SRC := arch/x86_64/lapic.c arch/x86_64/pit.c main.c acpi.c scheduler.c arch/x86_64/idt.c arch/x86_64/syscall.c net.c drivers/power.c drivers/xhci.c
AIR71_WAKE_OBJ := $(addprefix build/air71-cpu-wake/,$(addsuffix .o,$(AIR71_WAKE_SRC)))
build/air71-cpu-wake/%.c.o: kernel/src/%.c kernel/src/air71_cpu_wake.h $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -DSRVROS_AIR71_CPU_WAKE -c $< -o $@
-include $(AIR71_WAKE_OBJ:.o=.d)
build/air71-cpu-wake/srvros.elf: $(filter-out $(addprefix build/kernel/src/,$(addsuffix .o,$(AIR71_WAKE_SRC))),$(KERNEL_OBJ)) $(AIR71_WAKE_OBJ) kernel/linker.ld
	$(LD) $(LDFLAGS) --wrap=uacpi_notify_all $(filter %.o,$^) -o $@

.PHONY: test-pro112-broker
test-pro112-broker: test-display-present build/tests/pro112-broker$(HOST_EXE)
	build/tests/pro112-broker$(HOST_EXE)
build/tests/pro112-broker$(HOST_EXE): tools/test_pro112_broker.c kernel/diagnostics/pro112_broker_tiles.h kernel/diagnostics/pro112_wake_recipe.h
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror $< -o $@

# Pre-init userspace display lease with RAM surfaces only.
build/pro112-broker/main.o: kernel/src/main.c kernel/diagnostics/pro112_broker.inc kernel/diagnostics/pro112_broker_tiles.h kernel/diagnostics/pro112_wake_recipe.h $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -DSRVROS_PRO112_BROKER -c $< -o $@
-include build/pro112-broker/main.d
build/pro112-broker/srvros.elf: build/pro112-broker/main.o $(filter-out build/kernel/src/main.c.o,$(KERNEL_OBJ)) kernel/linker.ld
	$(LD) $(LDFLAGS) --wrap=uacpi_notify_all $(filter %.o,$^) -o $@

# Private Pro11,2 kernel with read-only GPU observation. Ordinary images never link this probe.
build/pro112-display/fw-core.o: kernel/diagnostics/haswell_firmware_core.c kernel/diagnostics/haswell_observer_profile.h
build/pro112-display/fw-adapter.o: kernel/diagnostics/haswell_firmware_adapter.c kernel/diagnostics/haswell_observer_profile.h
build/pro112-display/fw-adapter.o: CFLAGS += -DSRVROS_PRO112_CACHE
build/pro112-display/fw-adapter.o: kernel/diagnostics/haswell_cache_context.inc
build/pro112-display/cache-walk.o: kernel/diagnostics/haswell_cache_walk.c
PRO112_OBJ := build/pro112-display/cache-walk.o build/pro112-display/fw-core.o build/pro112-display/fw-adapter.o build/pro112-display/shadow.o build/pro112-display/main.o build/pro112-display/display.o build/pro112-display/pmm.o build/pro112-display/workspace_log.o
build/pro112-display/workspace_log.o: kernel/src/workspace_log.c
build/pro112-display/shadow.o: kernel/diagnostics/pro112_shadow.c
build/pro112-display/pmm.o: kernel/src/memory/pmm.c kernel/diagnostics/pro112_reserve.inc kernel/diagnostics/pro112_pattern.inc
build/pro112-display/main.o: kernel/src/main.c
build/pro112-display/display.o: kernel/diagnostics/pro112_display.c kernel/diagnostics/pro112_ggtt.inc
$(PRO112_OBJ): $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -DSRVROS_PRO112_DISPLAY -c $(filter %.c,$^) -o $@
-include $(PRO112_OBJ:.o=.d)
build/pro112-display/srvros.elf: $(PRO112_OBJ) $(filter-out build/kernel/src/main.c.o build/kernel/src/memory/pmm.c.o build/kernel/src/workspace_log.c.o,$(KERNEL_OBJ)) kernel/linker.ld
	$(LD) $(LDFLAGS) --wrap=uacpi_notify_all $(filter %.o,$^) -o $@

# Only this Retina ELF requests Limine MP information and the early ECAM mapper.
PRO112_ECAM_OBJ := $(addprefix build/pro112-ecam/,main.o workspace_log.o requests.o pci.o vmm.o gate.o report.o)
build/pro112-ecam/main.o: kernel/src/main.c
build/pro112-ecam/workspace_log.o: kernel/src/workspace_log.c
build/pro112-ecam/requests.o: kernel/src/limine_requests.c
build/pro112-ecam/pci.o: kernel/src/arch/x86_64/pci.c
build/pro112-ecam/vmm.o: kernel/src/memory/vmm.c kernel/src/memory/ecam_boot.inc
build/pro112-ecam/gate.o: kernel/diagnostics/haswell_ecam_boot.c kernel/diagnostics/haswell_observer_profile.h
build/pro112-ecam/report.o: kernel/diagnostics/haswell_ecam_report.c
$(PRO112_ECAM_OBJ): $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -DSRVROS_ECAM_BOOT -DSRVROS_PRO112_DISPLAY -DSRVROS_PRO112_ECAM -c $(filter %.c,$^) -o $@
-include $(PRO112_ECAM_OBJ:.o=.d)
PRO112_ECAM_BASE := $(filter-out build/kernel/src/arch/x86_64/pci.c.o build/kernel/src/memory/vmm.c.o build/kernel/src/main.c.o build/kernel/src/limine_requests.c.o build/kernel/src/memory/pmm.c.o build/kernel/src/workspace_log.c.o,$(KERNEL_OBJ))
build/pro112-ecam/srvros.elf: $(PRO112_ECAM_OBJ) $(filter-out build/pro112-display/main.o build/pro112-display/workspace_log.o,$(PRO112_OBJ)) $(PRO112_ECAM_BASE) kernel/linker.ld
	$(LD) $(LDFLAGS) --wrap=uacpi_notify_all $(filter %.o,$^) -o $@

# Isolate the pre-display RAM census from both earlier Pro images.
PRO112_ALIAS_OBJ := build/pro112-alias/main.o build/pro112-alias/fw-adapter.o build/pro112-alias/alias-core.o
build/pro112-alias/main.o: kernel/src/main.c
build/pro112-alias/fw-adapter.o: kernel/diagnostics/haswell_firmware_adapter.c kernel/diagnostics/haswell_cache_context.inc kernel/diagnostics/haswell_alias_adapter.inc kernel/diagnostics/haswell_observer_profile.h
build/pro112-alias/alias-core.o: kernel/diagnostics/haswell_alias_core.c
$(PRO112_ALIAS_OBJ): $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -DSRVROS_ECAM_BOOT -DSRVROS_PRO112_DISPLAY -DSRVROS_PRO112_ECAM -DSRVROS_PRO112_CACHE -DSRVROS_PRO112_ALIAS -c $(filter %.c,$^) -o $@
-include $(PRO112_ALIAS_OBJ:.o=.d)
build/pro112-alias/srvros.elf: $(PRO112_ALIAS_OBJ) $(filter-out build/pro112-ecam/main.o,$(PRO112_ECAM_OBJ)) $(filter-out build/pro112-display/main.o build/pro112-display/workspace_log.o build/pro112-display/fw-adapter.o,$(PRO112_OBJ)) $(PRO112_ECAM_BASE) kernel/linker.ld
	$(LD) $(LDFLAGS) --wrap=uacpi_notify_all $(filter %.o,$^) -o $@

.PHONY: test-pro112-alias
test-core: test-pro112-alias
build/tests/pro112-alias-core$(HOST_EXE): tools/test_haswell_alias_core.c kernel/diagnostics/haswell_alias_core.c $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(HOST_CC) -DSRVROS_PRO112_ALIAS -std=c11 -O2 -Wall -Wextra -Werror -I kernel/include $(filter %.c,$^) -o $@
test-pro112-alias: build/tests/pro112-alias$(HOST_EXE) build/tests/pro112-alias-core$(HOST_EXE)
	build/tests/pro112-alias-core$(HOST_EXE)
	$(PYTHON) -m unittest discover -s tools -p test_pro112_alias.py
build/tests/pro112-alias$(HOST_EXE): tools/test_haswell_cache_adapter.c kernel/diagnostics/haswell_firmware_adapter.c kernel/diagnostics/haswell_cache_walk.c kernel/diagnostics/haswell_firmware_core.c kernel/src/x86_cache.c kernel/diagnostics/haswell_cache_context.inc $(KERNEL_HEADERS) $(LIMINE_PROTOCOL_DIR)/.ready kernel/diagnostics/haswell_observer_profile.h kernel/diagnostics/haswell_alias_adapter.inc kernel/diagnostics/haswell_alias_core.c
	@mkdir -p $(@D)
	$(HOST_CC) -DSRVROS_HCC_HOST_TEST -DSRVROS_HAC_HOST_TEST -DSRVROS_PRO112_CACHE -DSRVROS_PRO112_DISPLAY -DSRVROS_PRO112_ALIAS -std=c11 -O2 -Wall -Wextra -Werror -I kernel/include -I $(LIMINE_PROTOCOL_DIR)/include $(filter %.c,$^) -o $@

# Private lifetime-only test. Never link the register sampler.
PRO112_WINDOW_FLAGS := -DSRVROS_PRO112_DISPLAY -DSRVROS_PRO112_ECAM -DSRVROS_PRO112_ALIAS -DSRVROS_PRO112_WINDOW
PRO112_WINDOW_OBJ := $(addprefix build/pro112-window/,main.o workspace_log.o vmm.o window-gate.o window-report.o)
build/pro112-window/main.o: kernel/src/main.c
build/pro112-window/workspace_log.o: kernel/src/workspace_log.c
build/pro112-window/vmm.o: kernel/src/memory/vmm.c kernel/src/memory/ecam_boot.inc kernel/src/memory/air61_window.inc
build/pro112-window/vmm.o: CFLAGS += -DSRVROS_AIR61_WINDOW
build/pro112-window/window-gate.o: kernel/diagnostics/air61_window_gate.c kernel/diagnostics/haswell_ecam_boot.c kernel/diagnostics/haswell_observer_profile.h
build/pro112-window/window-report.o: kernel/diagnostics/air61_window_report.c
$(PRO112_WINDOW_OBJ): $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(PRO112_WINDOW_FLAGS) -DSRVROS_ECAM_BOOT -c $(firstword $(filter %.c,$^)) -o $@
-include $(PRO112_WINDOW_OBJ:.o=.d)
build/pro112-window/srvros.elf: $(PRO112_WINDOW_OBJ) $(filter-out %/main.o %/workspace_log.o %/vmm.o build/pro112-display/fw-adapter.o,$(PRO112_ALIAS_OBJ) $(PRO112_ECAM_OBJ) $(PRO112_OBJ)) $(PRO112_ECAM_BASE) kernel/linker.ld
	$(LD) $(LDFLAGS) --wrap=uacpi_notify_all $(filter %.o,$^) -o $@

.PHONY: test-pro112-window
test-core: test-pro112-window
test-pro112-window: build/tests/pro112-window$(HOST_EXE)
	$(PYTHON) -m unittest discover -s tools -p test_pro112_window.py
build/tests/pro112-window$(HOST_EXE): tools/test_air61_window_combined.c tools/test_ecam_profile.c tools/test_ecam_boot_gate.c tools/test_ecam_boot.c kernel/diagnostics/air61_window_gate.c kernel/diagnostics/air61_window_report.c kernel/diagnostics/haswell_ecam_boot.c kernel/src/memory/air61_window.inc kernel/diagnostics/haswell_ecam_report.c kernel/src/memory/vmm.c kernel/src/memory/ecam_boot.inc kernel/diagnostics/haswell_alias_core.c kernel/diagnostics/haswell_firmware_core.c kernel/src/x86_cache.c $(KERNEL_HEADERS) $(LIMINE_PROTOCOL_DIR)/.ready kernel/diagnostics/haswell_observer_profile.h
	@mkdir -p $(@D)
	$(HOST_CC) $(PRO112_WINDOW_FLAGS) -DSRVROS_ECAM_GATE_HOST_TEST -std=c11 -O2 -Wall -Wextra -Werror -ffunction-sections -fdata-sections -I shared/include -I kernel/include -I $(LIMINE_PROTOCOL_DIR)/include $< kernel/diagnostics/air61_window_gate.c kernel/diagnostics/air61_window_report.c kernel/diagnostics/haswell_alias_core.c kernel/diagnostics/haswell_firmware_core.c kernel/src/x86_cache.c -Wl,--gc-sections -o $@

# Keep one-shot admission and clients separate from the ordinary Pro backend.
PRO81_BASE := $(filter-out build/kernel/src/main.c.o build/kernel/src/drivers/pro81_display_probe.c.o,$(KERNEL_OBJ))
PRO81_DIRS := build/pro81-own build/pro81-flip build/pro81-wake build/pro81-ring build/pro81-present build/pro81-motion build/pro81-desktop
PRO81_MAIN := $(addsuffix /main.o,$(PRO81_DIRS))
PRO81_PROBE := $(addsuffix /probe.o,$(PRO81_DIRS))
PRO81_MODE = $(strip $(foreach mode,own:1 flip:2 wake:3 ring:4 present:5 motion:6 desktop:7 normal:7,\
	$(if $(findstring pro81-$(firstword $(subst :, ,$(mode))),$@),$(lastword $(subst :, ,$(mode))))))
$(PRO81_MAIN): kernel/src/main.c
$(PRO81_PROBE): kernel/src/drivers/pro81_display_probe.c
$(PRO81_MAIN) $(PRO81_PROBE): $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -DSRVROS_PRO81_PRIVATE=$(PRO81_MODE) -c $(filter %.c,$^) -o $@
-include $(PRO81_MAIN:.o=.d) $(PRO81_PROBE:.o=.d)
build/pro81-%/srvros.elf: build/pro81-%/main.o build/pro81-%/probe.o $(PRO81_BASE) kernel/linker.ld
	$(LD) $(LDFLAGS) --wrap=uacpi_notify_all $(filter %.o,$^) -o $@

# Early-boot paths and trap-state helpers/diagnostics must not use compiler
# SSE: it may run before CR4.OSFXSR or clobber registers before they are saved.
build/kernel/src/arch/x86_64/fpu.c.o build/kernel/src/arch/x86_64/fpu_selftest.c.o build/kernel/src/arch/x86_64/signal_context.c.o build/kernel/src/arch/x86_64/signal_state.c.o build/kernel/src/console.c.o build/kernel/src/display_access.c.o build/kernel/src/memory/mem.c.o build/kernel/src/latency.c.o: build/%.c.o: %.c $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready $(KERNEL_HEADERS)
	mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -mno-sse -mno-sse2 -c $< -o $@

build/%.c.o: %.c $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready $(KERNEL_HEADERS)
	mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -c $< -o $@

build/%.S.o: %.S $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready $(KERNEL_HEADERS)
	mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -c $< -o $@

$(USER_INIT): $(ZIG) $(USER_CRT0_OBJ) $(USER_INIT_OBJ) $(USER_LIB_OBJ) userspace/linker.ld
	mkdir -p $(dir $@)
	$(LD) $(USER_LDFLAGS) $(USER_CRT0_OBJ) $(USER_INIT_OBJ) $(USER_LIB_OBJ) -o $@

$(USER_LIB_A): $(ZIG) $(USER_LIB_OBJ)
	mkdir -p $(dir $@)
	rm -f $@
	$(AR) rcs $@ $(USER_LIB_OBJ)

.PHONY: srvros-sysroot
srvros-sysroot: $(USER_SYSROOT)/.ready

.PHONY: libc-audit
libc-audit: $(USER_LIB_A)
	$(PYTHON) tools/libc_symbol_audit.py --archive $(USER_LIB_A) --fail-missing

.PHONY: node-unresolved-audit
node-unresolved-audit:
	$(PYTHON) tools/node_unresolved_audit.py --show 0

$(USER_SYSROOT)/.ready: $(ZIG) $(USER_CRT0_OBJ) $(USER_LIB_A) userspace/app.ld $(USER_SYSROOT_HEADERS) userspace/widgets/include/srvros/desk_render.h
	rm -rf $(USER_SYSROOT)
	mkdir -p $(USER_SYSROOT)/include $(USER_SYSROOT)/lib
	cp -R shared/include/* $(USER_SYSROOT)/include/
	cp -R userspace/lib/include/* $(USER_SYSROOT)/include/
	cp userspace/widgets/include/srvros/desk_render.h $(USER_SYSROOT)/include/srvros/desk_render.h
	cp userspace/app.ld $(USER_SYSROOT)/lib/app.ld
	cp $(USER_CRT0_OBJ) $(USER_SYSROOT)/lib/crt0.o
	cp $(USER_LIB_A) $(USER_SYSROOT)/lib/libsrvros.a
	printf '%s\n' 'x86_64-freestanding-none' > $(USER_SYSROOT)/TARGET
	touch $@

$(USER_HELLO): $(ZIG) $(USER_CRT0_OBJ) $(USER_HELLO_OBJ) $(USER_LIB_OBJ) userspace/app.ld
	mkdir -p $(dir $@)
	$(LD) $(USER_APP_LDFLAGS) $(USER_CRT0_OBJ) $(USER_HELLO_OBJ) $(USER_LIB_OBJ) -o $@

$(USER_CAT): $(ZIG) $(USER_CRT0_OBJ) $(USER_CAT_OBJ) $(USER_LIB_OBJ) userspace/app.ld
	mkdir -p $(dir $@)
	$(LD) $(USER_APP_LDFLAGS) $(USER_CRT0_OBJ) $(USER_CAT_OBJ) $(USER_LIB_OBJ) -o $@

$(USER_MORE): $(ZIG) $(USER_CRT0_OBJ) $(USER_MORE_OBJ) $(USER_LIB_OBJ) userspace/app.ld
	mkdir -p $(dir $@)
	$(LD) $(USER_APP_LDFLAGS) $(USER_CRT0_OBJ) $(USER_MORE_OBJ) $(USER_LIB_OBJ) -o $@

$(USER_SH): $(ZIG) $(USER_CRT0_OBJ) $(USER_SH_OBJ) $(LINENOISE_OBJ) $(USER_LIB_OBJ) userspace/app.ld
	mkdir -p $(dir $@)
	$(LD) $(USER_APP_LDFLAGS) $(USER_CRT0_OBJ) $(USER_SH_OBJ) $(LINENOISE_OBJ) $(USER_LIB_OBJ) -o $@

$(USER_LS): $(ZIG) $(USER_CRT0_OBJ) $(USER_LS_OBJ) $(USER_LIB_OBJ) userspace/app.ld
	mkdir -p $(dir $@)
	$(LD) $(USER_APP_LDFLAGS) $(USER_CRT0_OBJ) $(USER_LS_OBJ) $(USER_LIB_OBJ) -o $@

$(USER_ECHO): $(ZIG) $(USER_CRT0_OBJ) $(USER_ECHO_OBJ) $(USER_LIB_OBJ) userspace/app.ld
	mkdir -p $(dir $@)
	$(LD) $(USER_APP_LDFLAGS) $(USER_CRT0_OBJ) $(USER_ECHO_OBJ) $(USER_LIB_OBJ) -o $@

$(USER_WRITE): $(ZIG) $(USER_CRT0_OBJ) $(USER_WRITE_OBJ) $(USER_LIB_OBJ) userspace/app.ld
	mkdir -p $(dir $@)
	$(LD) $(USER_APP_LDFLAGS) $(USER_CRT0_OBJ) $(USER_WRITE_OBJ) $(USER_LIB_OBJ) -o $@

$(USER_WC): $(ZIG) $(USER_CRT0_OBJ) $(USER_WC_OBJ) $(USER_LIB_OBJ) userspace/app.ld
	mkdir -p $(dir $@)
	$(LD) $(USER_APP_LDFLAGS) $(USER_CRT0_OBJ) $(USER_WC_OBJ) $(USER_LIB_OBJ) -o $@

$(USER_CLEAR): $(ZIG) $(USER_CRT0_OBJ) $(USER_CLEAR_OBJ) $(USER_LIB_OBJ) userspace/app.ld
	mkdir -p $(dir $@)
	$(LD) $(USER_APP_LDFLAGS) $(USER_CRT0_OBJ) $(USER_CLEAR_OBJ) $(USER_LIB_OBJ) -o $@

$(USER_PS): $(ZIG) $(USER_CRT0_OBJ) $(USER_PS_OBJ) $(USER_LIB_OBJ) userspace/app.ld
	mkdir -p $(dir $@)
	$(LD) $(USER_APP_LDFLAGS) $(USER_CRT0_OBJ) $(USER_PS_OBJ) $(USER_LIB_OBJ) -o $@

$(USER_KILL): $(ZIG) $(USER_CRT0_OBJ) $(USER_KILL_OBJ) $(USER_LIB_OBJ) userspace/app.ld
	mkdir -p $(dir $@)
	$(LD) $(USER_APP_LDFLAGS) $(USER_CRT0_OBJ) $(USER_KILL_OBJ) $(USER_LIB_OBJ) -o $@

$(USER_WHICH): $(ZIG) $(USER_CRT0_OBJ) $(USER_WHICH_OBJ) $(USER_LIB_OBJ) userspace/app.ld
	mkdir -p $(dir $@)
	$(LD) $(USER_APP_LDFLAGS) $(USER_CRT0_OBJ) $(USER_WHICH_OBJ) $(USER_LIB_OBJ) -o $@

$(USER_ENV): $(ZIG) $(USER_CRT0_OBJ) $(USER_ENV_OBJ) $(USER_LIB_OBJ) userspace/app.ld
	mkdir -p $(dir $@)
	$(LD) $(USER_APP_LDFLAGS) $(USER_CRT0_OBJ) $(USER_ENV_OBJ) $(USER_LIB_OBJ) -o $@

$(USER_PWD): $(ZIG) $(USER_CRT0_OBJ) $(USER_PWD_OBJ) $(USER_LIB_OBJ) userspace/app.ld
	mkdir -p $(dir $@)
	$(LD) $(USER_APP_LDFLAGS) $(USER_CRT0_OBJ) $(USER_PWD_OBJ) $(USER_LIB_OBJ) -o $@

$(USER_TRUE): $(ZIG) $(USER_CRT0_OBJ) $(USER_TRUE_OBJ) $(USER_LIB_OBJ) userspace/app.ld
	mkdir -p $(dir $@)
	$(LD) $(USER_APP_LDFLAGS) $(USER_CRT0_OBJ) $(USER_TRUE_OBJ) $(USER_LIB_OBJ) -o $@

$(USER_FALSE): $(ZIG) $(USER_CRT0_OBJ) $(USER_FALSE_OBJ) $(USER_LIB_OBJ) userspace/app.ld
	mkdir -p $(dir $@)
	$(LD) $(USER_APP_LDFLAGS) $(USER_CRT0_OBJ) $(USER_FALSE_OBJ) $(USER_LIB_OBJ) -o $@

$(USER_SLEEP): $(ZIG) $(USER_CRT0_OBJ) $(USER_SLEEP_OBJ) $(USER_LIB_OBJ) userspace/app.ld
	mkdir -p $(dir $@)
	$(LD) $(USER_APP_LDFLAGS) $(USER_CRT0_OBJ) $(USER_SLEEP_OBJ) $(USER_LIB_OBJ) -o $@

$(USER_DATE): $(ZIG) $(USER_CRT0_OBJ) $(USER_DATE_OBJ) $(USER_LIB_OBJ) userspace/app.ld
	mkdir -p $(dir $@)
	$(LD) $(USER_APP_LDFLAGS) $(USER_CRT0_OBJ) $(USER_DATE_OBJ) $(USER_LIB_OBJ) -o $@

$(USER_TOUCH): $(ZIG) $(USER_CRT0_OBJ) $(USER_TOUCH_OBJ) $(USER_LIB_OBJ) userspace/app.ld
	mkdir -p $(dir $@)
	$(LD) $(USER_APP_LDFLAGS) $(USER_CRT0_OBJ) $(USER_TOUCH_OBJ) $(USER_LIB_OBJ) -o $@

$(USER_MKTEMP): $(ZIG) $(USER_CRT0_OBJ) $(USER_MKTEMP_OBJ) $(USER_LIB_OBJ) userspace/app.ld
	mkdir -p $(dir $@)
	$(LD) $(USER_APP_LDFLAGS) $(USER_CRT0_OBJ) $(USER_MKTEMP_OBJ) $(USER_LIB_OBJ) -o $@

$(USER_BASENAME): $(ZIG) $(USER_CRT0_OBJ) $(USER_BASENAME_OBJ) $(USER_LIB_OBJ) userspace/app.ld
	mkdir -p $(dir $@)
	$(LD) $(USER_APP_LDFLAGS) $(USER_CRT0_OBJ) $(USER_BASENAME_OBJ) $(USER_LIB_OBJ) -o $@

$(USER_DIRNAME): $(ZIG) $(USER_CRT0_OBJ) $(USER_DIRNAME_OBJ) $(USER_LIB_OBJ) userspace/app.ld
	mkdir -p $(dir $@)
	$(LD) $(USER_APP_LDFLAGS) $(USER_CRT0_OBJ) $(USER_DIRNAME_OBJ) $(USER_LIB_OBJ) -o $@

$(USER_GREP): $(ZIG) $(USER_CRT0_OBJ) $(USER_GREP_OBJ) $(USER_LIB_OBJ) userspace/app.ld
	mkdir -p $(dir $@)
	$(LD) $(USER_APP_LDFLAGS) $(USER_CRT0_OBJ) $(USER_GREP_OBJ) $(USER_LIB_OBJ) -o $@

$(USER_HEAD): $(ZIG) $(USER_CRT0_OBJ) $(USER_HEAD_OBJ) $(USER_LIB_OBJ) userspace/app.ld
	mkdir -p $(dir $@)
	$(LD) $(USER_APP_LDFLAGS) $(USER_CRT0_OBJ) $(USER_HEAD_OBJ) $(USER_LIB_OBJ) -o $@

$(USER_TAIL): $(ZIG) $(USER_CRT0_OBJ) $(USER_TAIL_OBJ) $(USER_LIB_OBJ) userspace/app.ld
	mkdir -p $(dir $@)
	$(LD) $(USER_APP_LDFLAGS) $(USER_CRT0_OBJ) $(USER_TAIL_OBJ) $(USER_LIB_OBJ) -o $@

$(USER_TEE): $(ZIG) $(USER_CRT0_OBJ) $(USER_TEE_OBJ) $(USER_LIB_OBJ) userspace/app.ld
	mkdir -p $(dir $@)
	$(LD) $(USER_APP_LDFLAGS) $(USER_CRT0_OBJ) $(USER_TEE_OBJ) $(USER_LIB_OBJ) -o $@

$(USER_UNAME): $(ZIG) $(USER_CRT0_OBJ) $(USER_UNAME_OBJ) $(USER_LIB_OBJ) userspace/app.ld
	mkdir -p $(dir $@)
	$(LD) $(USER_APP_LDFLAGS) $(USER_CRT0_OBJ) $(USER_UNAME_OBJ) $(USER_LIB_OBJ) -o $@

$(USER_HOSTNAME): $(ZIG) $(USER_CRT0_OBJ) $(USER_HOSTNAME_OBJ) $(USER_LIB_OBJ) userspace/app.ld
	mkdir -p $(dir $@)
	$(LD) $(USER_APP_LDFLAGS) $(USER_CRT0_OBJ) $(USER_HOSTNAME_OBJ) $(USER_LIB_OBJ) -o $@

$(USER_UPTIME): $(ZIG) $(USER_CRT0_OBJ) $(USER_UPTIME_OBJ) $(USER_LIB_OBJ) userspace/app.ld
	mkdir -p $(dir $@)
	$(LD) $(USER_APP_LDFLAGS) $(USER_CRT0_OBJ) $(USER_UPTIME_OBJ) $(USER_LIB_OBJ) -o $@

$(USER_FIND): $(ZIG) $(USER_CRT0_OBJ) $(USER_FIND_OBJ) $(USER_LIB_OBJ) userspace/app.ld
	mkdir -p $(dir $@)
	$(LD) $(USER_APP_LDFLAGS) $(USER_CRT0_OBJ) $(USER_FIND_OBJ) $(USER_LIB_OBJ) -o $@

$(USER_DU): $(ZIG) $(USER_CRT0_OBJ) $(USER_DU_OBJ) $(USER_LIB_OBJ) userspace/app.ld
	mkdir -p $(dir $@)
	$(LD) $(USER_APP_LDFLAGS) $(USER_CRT0_OBJ) $(USER_DU_OBJ) $(USER_LIB_OBJ) -o $@

$(USER_DF): $(ZIG) $(USER_CRT0_OBJ) $(USER_DF_OBJ) $(USER_LIB_OBJ) userspace/app.ld
	mkdir -p $(dir $@)
	$(LD) $(USER_APP_LDFLAGS) $(USER_CRT0_OBJ) $(USER_DF_OBJ) $(USER_LIB_OBJ) -o $@

$(USER_SORT): $(ZIG) $(USER_CRT0_OBJ) $(USER_SORT_OBJ) $(USER_LIB_OBJ) userspace/app.ld
	mkdir -p $(dir $@)
	$(LD) $(USER_APP_LDFLAGS) $(USER_CRT0_OBJ) $(USER_SORT_OBJ) $(USER_LIB_OBJ) -o $@

$(USER_UNIQ): $(ZIG) $(USER_CRT0_OBJ) $(USER_UNIQ_OBJ) $(USER_LIB_OBJ) userspace/app.ld
	mkdir -p $(dir $@)
	$(LD) $(USER_APP_LDFLAGS) $(USER_CRT0_OBJ) $(USER_UNIQ_OBJ) $(USER_LIB_OBJ) -o $@

$(USER_CUT): $(ZIG) $(USER_CRT0_OBJ) $(USER_CUT_OBJ) $(USER_LIB_OBJ) userspace/app.ld
	mkdir -p $(dir $@)
	$(LD) $(USER_APP_LDFLAGS) $(USER_CRT0_OBJ) $(USER_CUT_OBJ) $(USER_LIB_OBJ) -o $@

$(USER_XARGS): $(ZIG) $(USER_CRT0_OBJ) $(USER_XARGS_OBJ) $(USER_LIB_OBJ) userspace/app.ld
	mkdir -p $(dir $@)
	$(LD) $(USER_APP_LDFLAGS) $(USER_CRT0_OBJ) $(USER_XARGS_OBJ) $(USER_LIB_OBJ) -o $@

$(USER_SEQ): $(ZIG) $(USER_CRT0_OBJ) $(USER_SEQ_OBJ) $(USER_LIB_OBJ) userspace/app.ld
	mkdir -p $(dir $@)
	$(LD) $(USER_APP_LDFLAGS) $(USER_CRT0_OBJ) $(USER_SEQ_OBJ) $(USER_LIB_OBJ) -o $@

$(USER_REALPATH): $(ZIG) $(USER_CRT0_OBJ) $(USER_REALPATH_OBJ) $(USER_LIB_OBJ) userspace/app.ld
	mkdir -p $(dir $@)
	$(LD) $(USER_APP_LDFLAGS) $(USER_CRT0_OBJ) $(USER_REALPATH_OBJ) $(USER_LIB_OBJ) -o $@

$(USER_ID): $(ZIG) $(USER_CRT0_OBJ) $(USER_ID_OBJ) $(USER_LIB_OBJ) userspace/app.ld
	mkdir -p $(dir $@)
	$(LD) $(USER_APP_LDFLAGS) $(USER_CRT0_OBJ) $(USER_ID_OBJ) $(USER_LIB_OBJ) -o $@

$(USER_WHOAMI): $(ZIG) $(USER_CRT0_OBJ) $(USER_WHOAMI_OBJ) $(USER_LIB_OBJ) userspace/app.ld
	mkdir -p $(dir $@)
	$(LD) $(USER_APP_LDFLAGS) $(USER_CRT0_OBJ) $(USER_WHOAMI_OBJ) $(USER_LIB_OBJ) -o $@

$(USER_READLINK): $(ZIG) $(USER_CRT0_OBJ) $(USER_READLINK_OBJ) $(USER_LIB_OBJ) userspace/app.ld
	mkdir -p $(dir $@)
	$(LD) $(USER_APP_LDFLAGS) $(USER_CRT0_OBJ) $(USER_READLINK_OBJ) $(USER_LIB_OBJ) -o $@

$(USER_CMP): $(ZIG) $(USER_CRT0_OBJ) $(USER_CMP_OBJ) $(USER_LIB_OBJ) userspace/app.ld
	mkdir -p $(dir $@)
	$(LD) $(USER_APP_LDFLAGS) $(USER_CRT0_OBJ) $(USER_CMP_OBJ) $(USER_LIB_OBJ) -o $@

$(USER_YES): $(ZIG) $(USER_CRT0_OBJ) $(USER_YES_OBJ) $(USER_LIB_OBJ) userspace/app.ld
	mkdir -p $(dir $@)
	$(LD) $(USER_APP_LDFLAGS) $(USER_CRT0_OBJ) $(USER_YES_OBJ) $(USER_LIB_OBJ) -o $@

$(USER_INSTALL): $(ZIG) $(USER_CRT0_OBJ) $(USER_INSTALL_OBJ) $(USER_LIB_OBJ) userspace/app.ld
	mkdir -p $(dir $@)
	$(LD) $(USER_APP_LDFLAGS) $(USER_CRT0_OBJ) $(USER_INSTALL_OBJ) $(USER_LIB_OBJ) -o $@

# GNU diff recipe is supplied by ports/srvros/diffutils/build.mk.

$(USER_TAR): $(ZIG) $(USER_CRT0_OBJ) $(USER_TAR_OBJ) $(USER_LIB_OBJ) userspace/app.ld
	mkdir -p $(dir $@)
	$(LD) $(USER_APP_LDFLAGS) $(USER_CRT0_OBJ) $(USER_TAR_OBJ) $(USER_LIB_OBJ) -o $@

$(USER_GZIP): $(ZIG) $(USER_CRT0_OBJ) $(USER_GZIP_OBJ) $(ZLIB_OBJ) $(USER_LIB_OBJ) userspace/app.ld
	mkdir -p $(dir $@)
	$(LD) $(USER_APP_LDFLAGS) $(USER_CRT0_OBJ) $(USER_GZIP_OBJ) $(ZLIB_OBJ) $(USER_LIB_OBJ) -o $@

# Genuine GNU Patch recipe is supplied by ports/srvros/patch/build.mk.

$(USER_MAKE): $(ZIG) $(USER_CRT0_OBJ) $(USER_MAKE_OBJ) $(USER_LIB_OBJ) userspace/app.ld
	mkdir -p $(dir $@)
	$(LD) $(USER_APP_LDFLAGS) $(USER_CRT0_OBJ) $(USER_MAKE_OBJ) $(USER_LIB_OBJ) -o $@

$(USER_BYACC): $(ZIG) $(USER_CRT0_OBJ) $(BYACC_OBJ) $(USER_LIB_OBJ) userspace/app.ld
	mkdir -p $(dir $@)
	$(LD) $(USER_APP_LDFLAGS) $(USER_CRT0_OBJ) $(BYACC_OBJ) $(USER_LIB_OBJ) -o $@

$(USER_SED): $(ZIG) $(USER_CRT0_OBJ) $(USER_SED_OBJ) $(USER_LIB_OBJ) userspace/app.ld
	mkdir -p $(dir $@)
	$(LD) $(USER_APP_LDFLAGS) $(USER_CRT0_OBJ) $(USER_SED_OBJ) $(USER_LIB_OBJ) -o $@

$(USER_EXPR): $(ZIG) $(USER_CRT0_OBJ) $(USER_EXPR_OBJ) $(USER_LIB_OBJ) userspace/app.ld
	mkdir -p $(dir $@)
	$(LD) $(USER_APP_LDFLAGS) $(USER_CRT0_OBJ) $(USER_EXPR_OBJ) $(USER_LIB_OBJ) -o $@

$(USER_PRINTF): $(ZIG) $(USER_CRT0_OBJ) $(USER_PRINTF_OBJ) $(USER_LIB_OBJ) userspace/app.ld
	mkdir -p $(dir $@)
	$(LD) $(USER_APP_LDFLAGS) $(USER_CRT0_OBJ) $(USER_PRINTF_OBJ) $(USER_LIB_OBJ) -o $@

$(USER_TR): $(ZIG) $(USER_CRT0_OBJ) $(USER_TR_OBJ) $(USER_LIB_OBJ) userspace/app.ld
	mkdir -p $(dir $@)
	$(LD) $(USER_APP_LDFLAGS) $(USER_CRT0_OBJ) $(USER_TR_OBJ) $(USER_LIB_OBJ) -o $@

$(USER_DD): $(ZIG) $(USER_CRT0_OBJ) $(USER_DD_OBJ) $(USER_LIB_OBJ) userspace/app.ld
	mkdir -p $(dir $@)
	$(LD) $(USER_APP_LDFLAGS) $(USER_CRT0_OBJ) $(USER_DD_OBJ) $(USER_LIB_OBJ) -o $@

$(USER_ED): $(ZIG) $(USER_CRT0_OBJ) $(USER_ED_OBJ) $(USER_LIB_OBJ) userspace/app.ld
	mkdir -p $(dir $@)
	$(LD) $(USER_APP_LDFLAGS) $(USER_CRT0_OBJ) $(USER_ED_OBJ) $(USER_LIB_OBJ) -o $@

$(USER_POSIXUTILS): $(ZIG) $(USER_CRT0_OBJ) $(USER_POSIXUTILS_OBJ) $(USER_LIB_OBJ) userspace/app.ld
	mkdir -p $(dir $@)
	$(LD) $(USER_APP_LDFLAGS) $(USER_CRT0_OBJ) $(USER_POSIXUTILS_OBJ) $(USER_LIB_OBJ) -o $@

$(USER_STAT): $(ZIG) $(USER_CRT0_OBJ) $(USER_STAT_OBJ) $(USER_LIB_OBJ) userspace/app.ld
	mkdir -p $(dir $@)
	$(LD) $(USER_APP_LDFLAGS) $(USER_CRT0_OBJ) $(USER_STAT_OBJ) $(USER_LIB_OBJ) -o $@

$(USER_CHMOD): $(ZIG) $(USER_CRT0_OBJ) $(USER_CHMOD_OBJ) $(USER_LIB_OBJ) userspace/app.ld
	mkdir -p $(dir $@)
	$(LD) $(USER_APP_LDFLAGS) $(USER_CRT0_OBJ) $(USER_CHMOD_OBJ) $(USER_LIB_OBJ) -o $@

$(USER_CP): $(ZIG) $(USER_CRT0_OBJ) $(USER_CP_OBJ) $(USER_LIB_OBJ) userspace/app.ld
	mkdir -p $(dir $@)
	$(LD) $(USER_APP_LDFLAGS) $(USER_CRT0_OBJ) $(USER_CP_OBJ) $(USER_LIB_OBJ) -o $@

$(USER_RM): $(ZIG) $(USER_CRT0_OBJ) $(USER_RM_OBJ) $(USER_LIB_OBJ) userspace/app.ld
	mkdir -p $(dir $@)
	$(LD) $(USER_APP_LDFLAGS) $(USER_CRT0_OBJ) $(USER_RM_OBJ) $(USER_LIB_OBJ) -o $@

$(USER_MKDIR): $(ZIG) $(USER_CRT0_OBJ) $(USER_MKDIR_OBJ) $(USER_LIB_OBJ) userspace/app.ld
	mkdir -p $(dir $@)
	$(LD) $(USER_APP_LDFLAGS) $(USER_CRT0_OBJ) $(USER_MKDIR_OBJ) $(USER_LIB_OBJ) -o $@

$(USER_MV): $(ZIG) $(USER_CRT0_OBJ) $(USER_MV_OBJ) $(USER_LIB_OBJ) userspace/app.ld
	mkdir -p $(dir $@)
	$(LD) $(USER_APP_LDFLAGS) $(USER_CRT0_OBJ) $(USER_MV_OBJ) $(USER_LIB_OBJ) -o $@

$(USER_TAP): $(ZIG) $(USER_CRT0_OBJ) $(USER_TAP_OBJ) $(USER_LIB_OBJ) userspace/app.ld
	mkdir -p $(dir $@)
	$(LD) $(USER_APP_LDFLAGS) $(USER_CRT0_OBJ) $(USER_TAP_OBJ) $(USER_LIB_OBJ) -o $@

$(USER_SVSCAN): $(ZIG) $(USER_CRT0_OBJ) $(USER_SVSCAN_OBJ) $(USER_LIB_OBJ) userspace/app.ld
	mkdir -p $(dir $@)
	$(LD) $(USER_APP_LDFLAGS) $(USER_CRT0_OBJ) $(USER_SVSCAN_OBJ) $(USER_LIB_OBJ) -o $@

$(USER_WEBD): $(ZIG) $(USER_CRT0_OBJ) $(USER_WEBD_OBJ) $(USER_LIB_OBJ) userspace/app.ld
	mkdir -p $(dir $@)
	$(LD) $(USER_APP_LDFLAGS) $(USER_CRT0_OBJ) $(USER_WEBD_OBJ) $(USER_LIB_OBJ) -o $@

$(USER_HTTPGET): $(ZIG) $(USER_CRT0_OBJ) $(USER_HTTPGET_OBJ) $(USER_LIB_OBJ) userspace/app.ld
	mkdir -p $(dir $@)
	$(LD) $(USER_APP_LDFLAGS) $(USER_CRT0_OBJ) $(USER_HTTPGET_OBJ) $(USER_LIB_OBJ) -o $@

$(USER_UDPDNS): $(ZIG) $(USER_CRT0_OBJ) $(USER_UDPDNS_OBJ) $(USER_LIB_OBJ) userspace/app.ld
	mkdir -p $(dir $@)
	$(LD) $(USER_APP_LDFLAGS) $(USER_CRT0_OBJ) $(USER_UDPDNS_OBJ) $(USER_LIB_OBJ) -o $@

$(USER_UDPECHO): $(ZIG) $(USER_CRT0_OBJ) $(USER_UDPECHO_OBJ) $(USER_LIB_OBJ) userspace/app.ld
	mkdir -p $(dir $@)
	$(LD) $(USER_APP_LDFLAGS) $(USER_CRT0_OBJ) $(USER_UDPECHO_OBJ) $(USER_LIB_OBJ) -o $@

$(USER_NETSTAT): $(ZIG) $(USER_CRT0_OBJ) $(USER_NETSTAT_OBJ) $(USER_LIB_OBJ) userspace/app.ld
	mkdir -p $(dir $@)
	$(LD) $(USER_APP_LDFLAGS) $(USER_CRT0_OBJ) $(USER_NETSTAT_OBJ) $(USER_LIB_OBJ) -o $@

$(USER_IFCONFIG): $(ZIG) $(USER_CRT0_OBJ) $(USER_IFCONFIG_OBJ) $(USER_LIB_OBJ) userspace/app.ld
	mkdir -p $(dir $@)
	$(LD) $(USER_APP_LDFLAGS) $(USER_CRT0_OBJ) $(USER_IFCONFIG_OBJ) $(USER_LIB_OBJ) -o $@

$(USER_ROUTE): $(ZIG) $(USER_CRT0_OBJ) $(USER_ROUTE_OBJ) $(USER_LIB_OBJ) userspace/app.ld
	mkdir -p $(dir $@)
	$(LD) $(USER_APP_LDFLAGS) $(USER_CRT0_OBJ) $(USER_ROUTE_OBJ) $(USER_LIB_OBJ) -o $@

$(USER_ARP): $(ZIG) $(USER_CRT0_OBJ) $(USER_ARP_OBJ) $(USER_LIB_OBJ) userspace/app.ld
	mkdir -p $(dir $@)
	$(LD) $(USER_APP_LDFLAGS) $(USER_CRT0_OBJ) $(USER_ARP_OBJ) $(USER_LIB_OBJ) -o $@

$(USER_PING): $(ZIG) $(USER_CRT0_OBJ) $(USER_PING_OBJ) $(USER_LIB_OBJ) userspace/app.ld
	mkdir -p $(dir $@)
	$(LD) $(USER_APP_LDFLAGS) $(USER_CRT0_OBJ) $(USER_PING_OBJ) $(USER_LIB_OBJ) -o $@

$(USER_HOST): $(ZIG) $(USER_CRT0_OBJ) $(USER_HOST_OBJ) $(USER_LIB_OBJ) userspace/app.ld
	mkdir -p $(dir $@)
	$(LD) $(USER_APP_LDFLAGS) $(USER_CRT0_OBJ) $(USER_HOST_OBJ) $(USER_LIB_OBJ) -o $@

$(USER_NETCHECK): $(ZIG) $(USER_CRT0_OBJ) $(USER_NETCHECK_OBJ) $(USER_LIB_OBJ) userspace/app.ld
	mkdir -p $(dir $@)
	$(LD) $(USER_APP_LDFLAGS) $(USER_CRT0_OBJ) $(USER_NETCHECK_OBJ) $(USER_LIB_OBJ) -o $@

$(USER_NETABI): $(ZIG) $(USER_CRT0_OBJ) $(USER_NETABI_OBJ) $(USER_LIB_OBJ) userspace/app.ld
	mkdir -p $(dir $@)
	$(LD) $(USER_APP_LDFLAGS) $(USER_CRT0_OBJ) $(USER_NETABI_OBJ) $(USER_LIB_OBJ) -o $@

$(USER_TCPSTRESS): $(ZIG) $(USER_CRT0_OBJ) $(USER_TCPSTRESS_OBJ) $(USER_LIB_OBJ) userspace/app.ld
	mkdir -p $(dir $@)
	$(LD) $(USER_APP_LDFLAGS) $(USER_CRT0_OBJ) $(USER_TCPSTRESS_OBJ) $(USER_LIB_OBJ) -o $@

$(USER_TCPPROBE): $(ZIG) $(USER_CRT0_OBJ) $(USER_TCPPROBE_OBJ) $(USER_LIB_OBJ) userspace/app.ld
	mkdir -p $(dir $@)
	$(LD) $(USER_APP_LDFLAGS) $(USER_CRT0_OBJ) $(USER_TCPPROBE_OBJ) $(USER_LIB_OBJ) -o $@

$(USER_SYSABI): $(ZIG) $(USER_CRT0_OBJ) $(USER_SYSABI_OBJ) $(USER_LIB_OBJ) userspace/app.ld
	mkdir -p $(dir $@)
	$(LD) $(USER_APP_LDFLAGS) $(USER_CRT0_OBJ) $(USER_SYSABI_OBJ) $(USER_LIB_OBJ) -o $@

$(USER_SPIN): $(ZIG) $(USER_CRT0_OBJ) $(USER_SPIN_OBJ) $(USER_LIB_OBJ) userspace/app.ld
	mkdir -p $(dir $@)
	$(LD) $(USER_APP_LDFLAGS) $(USER_CRT0_OBJ) $(USER_SPIN_OBJ) $(USER_LIB_OBJ) -o $@

$(USER_FPDEMO): $(ZIG) $(USER_CRT0_OBJ) $(USER_FPDEMO_OBJ) $(USER_LIB_OBJ) userspace/app.ld
	mkdir -p $(dir $@)
	$(LD) $(USER_APP_LDFLAGS) $(USER_CRT0_OBJ) $(USER_FPDEMO_OBJ) $(USER_LIB_OBJ) -o $@

$(USER_UI): $(ZIG) $(USER_CRT0_OBJ) $(USER_UI_OBJ) $(USER_LIB_OBJ) userspace/app.ld
	mkdir -p $(dir $@)
	$(LD) $(USER_APP_LDFLAGS) $(USER_CRT0_OBJ) $(USER_UI_OBJ) $(USER_LIB_OBJ) -o $@

$(USER_DESKTOP): $(ZIG) $(USER_CRT0_OBJ) $(USER_DESKTOP_OBJ) $(USER_LIB_OBJ) userspace/app.ld
	mkdir -p $(dir $@)
	$(LD) $(USER_APP_LDFLAGS) $(USER_CRT0_OBJ) $(USER_DESKTOP_OBJ) $(USER_LIB_OBJ) -o $@

$(USER_DISPLAYD): $(ZIG) $(USER_CRT0_OBJ) $(USER_DISPLAYD_OBJ) $(USER_LIB_OBJ) userspace/app.ld
	mkdir -p $(dir $@)
	$(LD) $(USER_APP_LDFLAGS) $(USER_CRT0_OBJ) $(USER_DISPLAYD_OBJ) $(USER_LIB_OBJ) -o $@

$(USER_GUI): $(ZIG) $(USER_CRT0_OBJ) $(USER_GUI_OBJ) $(USER_LIB_OBJ) userspace/app.ld
	mkdir -p $(dir $@)
	$(LD) $(USER_APP_LDFLAGS) $(USER_CRT0_OBJ) $(USER_GUI_OBJ) $(USER_LIB_OBJ) -o $@

$(USER_SURFACEDEMO): $(ZIG) $(USER_CRT0_OBJ) $(USER_SURFACEDEMO_OBJ) $(USER_LIB_OBJ) userspace/app.ld
	mkdir -p $(dir $@)
	$(LD) $(USER_APP_LDFLAGS) $(USER_CRT0_OBJ) $(USER_SURFACEDEMO_OBJ) $(USER_LIB_OBJ) -o $@

$(USER_GUI2DEMO): $(ZIG) $(USER_CRT0_OBJ) $(USER_GUI2DEMO_OBJ) $(USER_LIB_OBJ) userspace/app.ld
	mkdir -p $(dir $@)
	$(LD) $(USER_APP_LDFLAGS) $(USER_CRT0_OBJ) $(USER_GUI2DEMO_OBJ) $(USER_LIB_OBJ) -o $@

$(USER_GUIFAIL): $(ZIG) $(USER_CRT0_OBJ) $(USER_GUIFAIL_OBJ) $(USER_LIB_OBJ) userspace/app.ld
	mkdir -p $(dir $@)
	$(LD) $(USER_APP_LDFLAGS) $(USER_CRT0_OBJ) $(USER_GUIFAIL_OBJ) $(USER_LIB_OBJ) -o $@

$(USER_CALC): $(ZIG) $(USER_CRT0_OBJ) $(USER_CALC_OBJ) $(USER_LIB_OBJ) userspace/app.ld
	mkdir -p $(dir $@)
	$(LD) $(USER_APP_LDFLAGS) $(USER_CRT0_OBJ) $(USER_CALC_OBJ) $(USER_LIB_OBJ) -o $@

$(USER_NOTES): $(ZIG) $(USER_CRT0_OBJ) $(USER_NOTES_OBJ) $(USER_LIB_OBJ) userspace/app.ld
	mkdir -p $(dir $@)
	$(LD) $(USER_APP_LDFLAGS) $(USER_CRT0_OBJ) $(USER_NOTES_OBJ) $(USER_LIB_OBJ) -o $@

$(USER_TEXTEDIT): $(ZIG) $(USER_CRT0_OBJ) $(USER_TEXTEDIT_OBJ) $(USER_LIB_OBJ) userspace/app.ld
	mkdir -p $(dir $@)
	$(LD) $(USER_APP_LDFLAGS) $(USER_CRT0_OBJ) $(USER_TEXTEDIT_OBJ) $(USER_LIB_OBJ) -o $@

$(USER_PAINT): $(ZIG) $(USER_CRT0_OBJ) $(USER_PAINT_OBJ) $(USER_LIB_OBJ) userspace/app.ld
	mkdir -p $(dir $@)
	$(LD) $(USER_APP_LDFLAGS) $(USER_CRT0_OBJ) $(USER_PAINT_OBJ) $(USER_LIB_OBJ) -o $@

$(USER_FILEMAN): $(ZIG) $(USER_CRT0_OBJ) $(USER_FILEMAN_OBJ) $(USER_LIB_OBJ) userspace/app.ld
	mkdir -p $(dir $@)
	$(LD) $(USER_APP_LDFLAGS) $(USER_CRT0_OBJ) $(USER_FILEMAN_OBJ) $(USER_LIB_OBJ) -o $@

$(USER_POSIXDEMO): $(ZIG) $(USER_CRT0_OBJ) $(USER_POSIXDEMO_OBJ) $(USER_LIB_OBJ) userspace/app.ld
	mkdir -p $(dir $@)
	$(LD) $(USER_APP_LDFLAGS) $(USER_CRT0_OBJ) $(USER_POSIXDEMO_OBJ) $(USER_LIB_OBJ) -o $@

$(USER_THREADSTRESS): $(ZIG) $(USER_CRT0_OBJ) $(USER_THREADSTRESS_OBJ) $(USER_LIB_OBJ) userspace/app.ld
	mkdir -p $(dir $@)
	$(LD) $(USER_APP_LDFLAGS) $(USER_CRT0_OBJ) $(USER_THREADSTRESS_OBJ) $(USER_LIB_OBJ) -o $@

$(USER_EXECDEMO): $(ZIG) $(USER_CRT0_OBJ) $(USER_EXECDEMO_OBJ) $(USER_LIB_OBJ) userspace/app.ld
	mkdir -p $(dir $@)
	$(LD) $(USER_APP_LDFLAGS) $(USER_CRT0_OBJ) $(USER_EXECDEMO_OBJ) $(USER_LIB_OBJ) -o $@

$(USER_FDPROBE): $(ZIG) $(USER_CRT0_OBJ) $(USER_FDPROBE_OBJ) $(USER_LIB_OBJ) userspace/app.ld
	mkdir -p $(dir $@)
	$(LD) $(USER_APP_LDFLAGS) $(USER_CRT0_OBJ) $(USER_FDPROBE_OBJ) $(USER_LIB_OBJ) -o $@

$(USER_LOCKPROBE): $(ZIG) $(USER_CRT0_OBJ) $(USER_LOCKPROBE_OBJ) $(USER_LIB_OBJ) userspace/app.ld
	mkdir -p $(dir $@)
	$(LD) $(USER_APP_LDFLAGS) $(USER_CRT0_OBJ) $(USER_LOCKPROBE_OBJ) $(USER_LIB_OBJ) -o $@

$(USER_TTYDEMO): $(ZIG) $(USER_CRT0_OBJ) $(USER_TTYDEMO_OBJ) $(USER_LIB_OBJ) userspace/app.ld
	mkdir -p $(dir $@)
	$(LD) $(USER_APP_LDFLAGS) $(USER_CRT0_OBJ) $(USER_TTYDEMO_OBJ) $(USER_LIB_OBJ) -o $@

$(USER_PROFILE): $(ZIG) $(USER_CRT0_OBJ) $(USER_PROFILE_OBJ) $(CJSON_OBJ) $(USER_LIB_OBJ) userspace/app.ld
	mkdir -p $(dir $@)
	$(LD) $(USER_APP_LDFLAGS) $(USER_CRT0_OBJ) $(USER_PROFILE_OBJ) $(CJSON_OBJ) $(USER_LIB_OBJ) -o $@
build/userspace/profile/%.c.o: userspace/profile/%.c $(ZIG)
	mkdir -p $(dir $@)
	$(CC) $(USER_CFLAGS) -I ports/upstream/cjson -c $< -o $@

$(USER_JSONDEMO): $(ZIG) $(USER_CRT0_OBJ) $(USER_JSONDEMO_OBJ) $(CJSON_OBJ) $(USER_LIB_OBJ) userspace/app.ld
	mkdir -p $(dir $@)
	$(LD) $(USER_APP_LDFLAGS) $(USER_CRT0_OBJ) $(USER_JSONDEMO_OBJ) $(CJSON_OBJ) $(USER_LIB_OBJ) -o $@

$(USER_INIDEMO): $(ZIG) $(USER_CRT0_OBJ) $(USER_INIDEMO_OBJ) $(INI_OBJ) $(USER_LIB_OBJ) userspace/app.ld
	mkdir -p $(dir $@)
	$(LD) $(USER_APP_LDFLAGS) $(USER_CRT0_OBJ) $(USER_INIDEMO_OBJ) $(INI_OBJ) $(USER_LIB_OBJ) -o $@

$(USER_LINEDEMO): $(ZIG) $(USER_CRT0_OBJ) $(USER_LINEDEMO_OBJ) $(LINENOISE_OBJ) $(USER_LIB_OBJ) userspace/app.ld
	mkdir -p $(dir $@)
	$(LD) $(USER_APP_LDFLAGS) $(USER_CRT0_OBJ) $(USER_LINEDEMO_OBJ) $(LINENOISE_OBJ) $(USER_LIB_OBJ) -o $@

$(USER_SQLITEDEMO): $(ZIG) $(USER_CRT0_OBJ) $(USER_SQLITEDEMO_OBJ) $(SQLITE_OBJ) $(USER_LIB_OBJ) userspace/app.ld
	mkdir -p $(dir $@)
	$(LD) $(USER_APP_LDFLAGS) $(USER_CRT0_OBJ) $(USER_SQLITEDEMO_OBJ) $(SQLITE_OBJ) $(USER_LIB_OBJ) -o $@

$(USER_ZLIBDEMO): $(ZIG) $(USER_CRT0_OBJ) $(USER_ZLIBDEMO_OBJ) $(ZLIB_OBJ) $(USER_LIB_OBJ) userspace/app.ld
	mkdir -p $(dir $@)
	$(LD) $(USER_APP_LDFLAGS) $(USER_CRT0_OBJ) $(USER_ZLIBDEMO_OBJ) $(ZLIB_OBJ) $(USER_LIB_OBJ) -o $@

$(USER_MINIZIP): $(ZIG) $(USER_CRT0_OBJ) $(MINIZIP_OBJ) $(ZLIB_OBJ) $(USER_LIB_OBJ) userspace/app.ld
	mkdir -p $(dir $@)
	$(LD) $(USER_APP_LDFLAGS) $(USER_CRT0_OBJ) $(MINIZIP_OBJ) $(ZLIB_OBJ) $(USER_LIB_OBJ) -o $@

$(USER_MINIUNZ): $(ZIG) $(USER_CRT0_OBJ) $(MINIUNZ_OBJ) $(ZLIB_OBJ) $(USER_LIB_OBJ) userspace/app.ld
	mkdir -p $(dir $@)
	$(LD) $(USER_APP_LDFLAGS) $(USER_CRT0_OBJ) $(MINIUNZ_OBJ) $(ZLIB_OBJ) $(USER_LIB_OBJ) -o $@

$(USER_LUA): $(ZIG) $(USER_CRT0_OBJ) $(USER_LUA_OBJ) $(LUA_CORE_OBJ) $(LINENOISE_OBJ) $(USER_LIB_OBJ) userspace/app.ld
	mkdir -p $(dir $@)
	$(LD) $(USER_APP_LDFLAGS) $(USER_CRT0_OBJ) $(USER_LUA_OBJ) $(LUA_CORE_OBJ) $(LINENOISE_OBJ) $(USER_LIB_OBJ) -o $@

$(USER_UVDEMO): $(ZIG) $(USER_CRT0_OBJ) $(USER_UVDEMO_OBJ) $(UV_SRVROS_OBJ) $(UV_UPSTREAM_CORE_OBJ) $(USER_LIB_OBJ) userspace/app.ld
	mkdir -p $(dir $@)
	$(LD) $(USER_APP_LDFLAGS) $(USER_CRT0_OBJ) $(USER_UVDEMO_OBJ) $(UV_SRVROS_OBJ) $(UV_UPSTREAM_CORE_OBJ) $(USER_LIB_OBJ) -o $@

$(USER_LIBUVDEMO): $(ZIG) $(USER_CRT0_OBJ) $(USER_LIBUVDEMO_OBJ) $(UV_SRVROS_OBJ) $(UV_UPSTREAM_CORE_OBJ) $(USER_LIB_OBJ) userspace/app.ld
	mkdir -p $(dir $@)
	$(LD) $(USER_APP_LDFLAGS) $(USER_CRT0_OBJ) $(USER_LIBUVDEMO_OBJ) $(UV_SRVROS_OBJ) $(UV_UPSTREAM_CORE_OBJ) $(USER_LIB_OBJ) -o $@

$(USER_NODEPROBE): $(ZIG) $(USER_CRT0_OBJ) $(USER_NODEPROBE_OBJ) $(UV_SRVROS_OBJ) $(UV_UPSTREAM_CORE_OBJ) $(USER_LIB_OBJ) userspace/app.ld
	mkdir -p $(dir $@)
	$(LD) $(USER_APP_LDFLAGS) $(USER_CRT0_OBJ) $(USER_NODEPROBE_OBJ) $(UV_SRVROS_OBJ) $(UV_UPSTREAM_CORE_OBJ) $(USER_LIB_OBJ) -o $@

$(USER_LIBCPROBE): $(ZIG) $(USER_CRT0_OBJ) $(USER_LIBCPROBE_OBJ) $(USER_LIB_OBJ) userspace/app.ld
	mkdir -p $(dir $@)
	$(LD) $(USER_APP_LDFLAGS) $(USER_CRT0_OBJ) $(USER_LIBCPROBE_OBJ) $(USER_LIB_OBJ) -o $@

$(USER_TLSPROBE): $(ZIG) $(USER_CRT0_OBJ) $(USER_TLSPROBE_OBJ) $(USER_LIB_OBJ) userspace/app.ld
	mkdir -p $(dir $@)
	$(LD) $(USER_APP_LDFLAGS) $(USER_CRT0_OBJ) $(USER_TLSPROBE_OBJ) $(USER_LIB_OBJ) -o $@

$(USER_CXXPROBE): $(ZIG) $(USER_CRT0_OBJ) $(USER_CXXPROBE_OBJ) $(USER_LIB_OBJ) userspace/app.ld
	mkdir -p $(dir $@)
	$(LD) $(USER_APP_LDFLAGS) $(USER_CRT0_OBJ) $(USER_CXXPROBE_OBJ) $(USER_LIB_OBJ) -o $@

$(USER_CXXSTLPROBE): $(ZIG) $(USER_CRT0_OBJ) $(USER_CXXSTLPROBE_OBJ) $(USER_LIB_OBJ) userspace/app.ld
	mkdir -p $(dir $@)
	$(LD) $(USER_APP_LDFLAGS) $(USER_CRT0_OBJ) $(USER_CXXSTLPROBE_OBJ) $(USER_LIB_OBJ) -o $@

build/userspace/%.c.o: userspace/%.c $(ZIG) $(USER_SYSROOT_HEADERS) userspace/widgets/include/srvros/desk_render.h
	mkdir -p $(dir $@)
	$(CC) $(USER_CFLAGS) -c $< -o $@

build/userspace/cxxstlprobe/%.cc.o: userspace/cxxstlprobe/%.cc $(ZIG) $(USER_SYSROOT_HEADERS) userspace/widgets/include/srvros/desk_render.h
	mkdir -p $(dir $@)
	$(CXX) $(USER_STL_CXXFLAGS) -c $< -o $@

build/userspace/%.cc.o: userspace/%.cc $(ZIG) $(USER_SYSROOT_HEADERS) userspace/widgets/include/srvros/desk_render.h
	mkdir -p $(dir $@)
	$(CXX) $(USER_CXXFLAGS) -c $< -o $@

build/userspace/lib/src/%.cc.o: userspace/lib/src/%.cc $(ZIG) $(USER_SYSROOT_HEADERS) userspace/widgets/include/srvros/desk_render.h
	mkdir -p $(dir $@)
	$(CXX) $(USER_CXXFLAGS) -c $< -o $@

build/userspace/lua/%.c.o: userspace/lua/%.c $(ZIG) $(LUA_PREPARED) $(USER_SYSROOT_HEADERS) userspace/widgets/include/srvros/desk_render.h
	mkdir -p $(dir $@)
	$(CC) $(USER_CFLAGS) -I $(LUA_SRVROS_DIR) -I ports/upstream/linenoise -c $< -o $@

build/userspace/zlibdemo/%.c.o: userspace/zlibdemo/%.c $(ZIG) $(USER_SYSROOT_HEADERS) userspace/widgets/include/srvros/desk_render.h
	mkdir -p $(dir $@)
	$(CC) $(USER_CFLAGS) -I ports/upstream/zlib -c $< -o $@

build/userspace/gzip/%.c.o: userspace/gzip/%.c $(ZIG) $(USER_SYSROOT_HEADERS) userspace/widgets/include/srvros/desk_render.h
	mkdir -p $(dir $@)
	$(CC) $(USER_CFLAGS) -I ports/upstream/zlib -c $< -o $@

build/userspace/jsondemo/%.c.o: userspace/jsondemo/%.c $(ZIG) $(USER_SYSROOT_HEADERS) userspace/widgets/include/srvros/desk_render.h
	mkdir -p $(dir $@)
	$(CC) $(USER_CFLAGS) -I ports/upstream/cjson -c $< -o $@

build/userspace/inidemo/%.c.o: userspace/inidemo/%.c $(ZIG) $(USER_SYSROOT_HEADERS) userspace/widgets/include/srvros/desk_render.h
	mkdir -p $(dir $@)
	$(CC) $(USER_CFLAGS) -I ports/upstream/inih -c $< -o $@

build/userspace/linedemo/%.c.o: userspace/linedemo/%.c $(ZIG) $(USER_SYSROOT_HEADERS) userspace/widgets/include/srvros/desk_render.h
	mkdir -p $(dir $@)
	$(CC) $(USER_CFLAGS) -I ports/upstream/linenoise -c $< -o $@

build/userspace/sqlitedemo/%.c.o: userspace/sqlitedemo/%.c $(ZIG) $(USER_SYSROOT_HEADERS) userspace/widgets/include/srvros/desk_render.h
	mkdir -p $(dir $@)
	$(CC) $(USER_CFLAGS) -I ports/upstream/sqlite -c $< -o $@

build/userspace/uvdemo/%.c.o: userspace/uvdemo/%.c $(ZIG) ports/srvros/uv.h $(USER_SYSROOT_HEADERS) userspace/widgets/include/srvros/desk_render.h
	mkdir -p $(dir $@)
	$(CC) $(USER_CFLAGS) -I ports/srvros -c $< -o $@

build/userspace/libuvdemo/%.c.o: userspace/libuvdemo/%.c $(ZIG) ports/srvros/uv.h $(USER_SYSROOT_HEADERS) userspace/widgets/include/srvros/desk_render.h
	mkdir -p $(dir $@)
	$(CC) $(USER_CFLAGS) -I ports/srvros -c $< -o $@

build/userspace/nodeprobe/%.c.o: userspace/nodeprobe/%.c $(ZIG) ports/srvros/uv.h $(USER_SYSROOT_HEADERS) userspace/widgets/include/srvros/desk_render.h
	mkdir -p $(dir $@)
	$(CC) $(USER_CFLAGS) -I ports/srvros -c $< -o $@

build/userspace/sh/%.c.o: userspace/sh/%.c $(ZIG) $(USER_SYSROOT_HEADERS) userspace/widgets/include/srvros/desk_render.h
	mkdir -p $(dir $@)
	$(CC) $(USER_CFLAGS) -I ports/upstream/linenoise -c $< -o $@

build/userspace/%.S.o: userspace/%.S $(ZIG) $(USER_SYSROOT_HEADERS) userspace/widgets/include/srvros/desk_render.h
	mkdir -p $(dir $@)
	$(CC) $(USER_CFLAGS) -c $< -o $@

build/ports/upstream/zlib/%.c.o: ports/upstream/zlib/%.c $(ZIG)
	mkdir -p $(dir $@)
	$(CC) $(USER_CFLAGS) -I ports/upstream/zlib -Wno-error -c $< -o $@

build/ports/upstream/zlib/contrib/minizip/%.c.o: ports/upstream/zlib/contrib/minizip/%.c $(ZIG)
	mkdir -p $(dir $@)
	$(CC) $(USER_CFLAGS) -I ports/upstream/zlib -I ports/upstream/zlib/contrib/minizip -DMINIZIP_FOPEN_NO_64 -DZ_BUFSIZE=16384 -Wno-error -Wno-unused-parameter -Wno-sign-compare -c $< -o $@

$(MINIZIP_PATCHED_C) $(MINIUNZ_PATCHED_C): $(MINIZIP_PROGRAM_DIR)/%.c: ports/upstream/zlib/contrib/minizip/%.c tools/prepare_minizip_port.py
	mkdir -p $(dir $@)
	$(PYTHON) tools/prepare_minizip_port.py $< $@

$(MINIZIP_PATCHED_C:.c=.c.o) $(MINIUNZ_PATCHED_C:.c=.c.o): $(MINIZIP_PROGRAM_DIR)/%.c.o: $(MINIZIP_PROGRAM_DIR)/%.c $(ZIG)
	mkdir -p $(dir $@)
	$(CC) $(USER_CFLAGS) -I ports/upstream/zlib -I ports/upstream/zlib/contrib/minizip -DMINIZIP_FOPEN_NO_64 -DZ_BUFSIZE=16384 -Wno-error -Wno-unused-parameter -Wno-sign-compare -c $< -o $@

build/ports/upstream/cjson/%.c.o: ports/upstream/cjson/%.c $(ZIG)
	mkdir -p $(dir $@)
	$(CC) $(USER_CFLAGS) -I ports/upstream/cjson -Wno-error -c $< -o $@

build/ports/upstream/inih/%.c.o: ports/upstream/inih/%.c $(ZIG)
	mkdir -p $(dir $@)
	$(CC) $(USER_CFLAGS) -I ports/upstream/inih -Wno-error -c $< -o $@

build/ports/srvros/%.c.o: ports/srvros/%.c $(ZIG)
	mkdir -p $(dir $@)
	$(CC) $(USER_CFLAGS) -I ports/upstream/linenoise -c $< -o $@

build/ports/upstream/libuv/src/version.c.o: ports/upstream/libuv/src/version.c $(ZIG) ports/srvros/uv.h
	mkdir -p $(dir $@)
	$(CC) $(USER_CFLAGS) -I ports/srvros -I ports/upstream/libuv/include -c $< -o $@

build/ports/upstream/sqlite/%.c.o: ports/upstream/sqlite/%.c $(ZIG)
	mkdir -p $(dir $@)
	$(CC) $(USER_CFLAGS) -I ports/upstream/sqlite -DSQLITE_OS_OTHER=1 -DSQLITE_THREADSAFE=0 -DSQLITE_OMIT_LOAD_EXTENSION -DSQLITE_DEFAULT_MEMSTATUS=0 -DSQLITE_OMIT_SHARED_CACHE -DSQLITE_OMIT_LOCALTIME -Wno-error -Wno-unused-parameter -Wno-sign-compare -c $< -o $@

build/ports/upstream/byacc/%.c.o: ports/upstream/byacc/%.c $(ZIG) ports/srvros/byacc_config.h
	mkdir -p $(dir $@)
	$(CC) $(USER_CFLAGS) -I ports/upstream/byacc -include ports/srvros/byacc_config.h -Wno-error -c $< -o $@

$(BYACC_MAIN): ports/upstream/byacc/main.c tools/prepare_byacc_port.py
	mkdir -p $(dir $@)
	$(PYTHON) tools/prepare_byacc_port.py $< $@

$(BYACC_MAIN:.c=.c.o): $(BYACC_MAIN) $(ZIG) ports/srvros/byacc_config.h
	mkdir -p $(dir $@)
	$(CC) $(USER_CFLAGS) -I ports/upstream/byacc -include ports/srvros/byacc_config.h -Wno-error -c $< -o $@

$(LUA_PREPARED): tools/prepare_lua_port.py $(shell find ports/upstream/lua -maxdepth 1 -type f 2>/dev/null | LC_ALL=C sort)
	mkdir -p $(LUA_SRVROS_DIR)
	$(PYTHON) tools/prepare_lua_port.py ports/upstream/lua $(LUA_SRVROS_DIR)

# The stamp is written after the generated sources. It must not make each
# source look perpetually out of date. Objects still depend on it normally.
$(LUA_CORE_C): | $(LUA_PREPARED)
	@test -f $@ || { echo "Missing $@; remove $(LUA_PREPARED) and rerun make to regenerate Lua." >&2; exit 1; }

$(LUA_SRVROS_DIR)/%.c.o: $(LUA_SRVROS_DIR)/%.c $(ZIG) $(LUA_PREPARED) ports/srvros/lua_config.h
	mkdir -p $(dir $@)
	$(CC) $(USER_CFLAGS) -I $(LUA_SRVROS_DIR) -include ports/srvros/lua_config.h -DNDEBUG -Dl_signalT=int -Wno-error -Wno-unused-parameter -Wno-unused-function -Wno-missing-braces -c $< -o $@

$(USER_SRVAPP): $(ZIG) $(USER_CRT0_OBJ) build/userspace/srvapp/srvapp.c.o $(USER_LIB_OBJ) userspace/app.ld
	$(LD) $(USER_APP_LDFLAGS) $(USER_CRT0_OBJ) build/userspace/srvapp/srvapp.c.o $(USER_LIB_OBJ) -o $@
-include build/userspace/srvapp/srvapp.c.d

APP_BUNDLE_SRC := userspace/lib/src/app_bundle.c
APP_BUNDLE_HEADER := userspace/lib/include/srvros/app_bundle.h
APP_STORE_SRC := userspace/lib/src/app_store.c
APP_STORE_HEADER := userspace/lib/include/srvros/app_store.h
build/tools/srvapp-host$(HOST_EXE): userspace/srvapp/srvapp.c $(APP_BUNDLE_SRC) $(APP_BUNDLE_HEADER) $(APP_STORE_SRC) $(APP_STORE_HEADER)
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -DSRVAPP_HOST -D_XOPEN_SOURCE=700 -O2 -Wall -Wextra -Werror -idirafter userspace/lib/include -I shared/include $(filter %.c,$^) -o $@

.PHONY: test-app-bundle
test-app-bundle: build/tools/srvapp-host$(HOST_EXE)
	$(PYTHON) tools/test_app_bundle.py $<
test-desktop: test-app-bundle

.PHONY: test-srvpkg
SRVPKG_CORE := userspace/srvpkg/main.c userspace/srvpkg/archive.c userspace/srvpkg/manifest.c \
	userspace/srvpkg/vendor/monocypher-ed25519.c
SRVPKG_CRYPTO := kernel/src/sha256.c userspace/localauth/vendor/monocypher.c
SRVPKG_HOST_ZLIB := $(addprefix ports/upstream/zlib/,$(addsuffix .c,adler32 crc32 inffast inflate inftrees zutil))
SRVPKG_HEADERS := userspace/srvpkg/package.h userspace/srvpkg/vendor/monocypher-ed25519.h \
	$(APP_BUNDLE_HEADER) $(APP_STORE_HEADER) kernel/include/srvros/sha256.h \
	userspace/localauth/vendor/monocypher.h
build/tools/srvpkg-host$(HOST_EXE): $(SRVPKG_CORE) $(SRVPKG_CRYPTO) $(APP_STORE_SRC) $(APP_BUNDLE_SRC) $(SRVPKG_HEADERS) $(SRVPKG_HOST_ZLIB) $(wildcard ports/upstream/zlib/*.h)
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -DSRVPKG_HOST -D_XOPEN_SOURCE=700 -O2 -Wall -Wextra -Werror \
		-idirafter userspace/lib/include -I shared/include -I kernel/include -I userspace/localauth/vendor \
		-I ports/upstream/zlib $(filter %.c,$^) -o $@

test-srvpkg: build/tools/srvapp-host$(HOST_EXE) build/tools/srvpkg-host$(HOST_EXE)
	SRVPKG_NATIVE=$(word 2,$^) $(PYTHON) tools/test_srvpkg.py

# $(1) bundle basename, $(2) entry ELF, $(3) entry filename, $(4) manifest source.
define release_app_bundle
DESKTOP_BUNDLES += build/app-bundles/$(1).app
DESKTOP_BUNDLE_STAMPS += build/app-bundles/$(1).valid

build/app-bundles/$(1).app/Contents/bin/$(3): $(2) tools/pack_runtime_elf.py
	@mkdir -p $$(@D)
	cp $$< $$@
	$$(PYTHON) tools/pack_runtime_elf.py $$(@D)

build/app-bundles/$(1).app/Contents/manifest.json: $(4)
	@mkdir -p $$(@D)
	cp $$< $$@

build/app-bundles/$(1).valid: build/app-bundles/$(1).app/Contents/bin/$(3) build/app-bundles/$(1).app/Contents/manifest.json
endef

$(eval $(call release_app_bundle,Files,$(USER_DESKTOOLS),files,userspace/apps/desktools/bundle/Files.json))
$(eval $(call release_app_bundle,Text,$(USER_DESKTOOLS),text,userspace/apps/desktools/bundle/manifest.json))
$(eval $(call release_app_bundle,Calculator,$(USER_DESKTOOLS),calculator,userspace/apps/desktools/bundle/Calculator.json))
$(eval $(call release_app_bundle,System,$(USER_DESKTOOLS),system,userspace/apps/desktools/bundle/System.json))
$(eval $(call release_app_bundle,Settings,$(USER_DESKTOOLS),settings,userspace/apps/desktools/bundle/Settings.json))
$(eval $(call release_app_bundle,Terminal,$(USER_DESKTERM),terminal,userspace/apps/deskterm/bundle/manifest.json))
$(eval $(call release_app_bundle,Preview,$(USER_DESKVIEW),preview,userspace/apps/deskview/bundle/manifest.json))
$(eval $(call release_app_bundle,Help,$(USER_DESKHELP),help,userspace/apps/deskhelp/bundle/manifest.json))
$(eval $(call release_app_bundle,Clock,$(USER_DESKCLOCK),clock,userspace/apps/deskclock/bundle/manifest.json))
$(eval $(call release_app_bundle,Sketch,$(USER_DESKSKETCH),sketch,userspace/apps/desksketch/bundle/manifest.json))
$(eval $(call release_app_bundle,Network,$(USER_DESKNET),network,userspace/apps/desknet/bundle/manifest.json))
$(eval $(call release_app_bundle,Find,$(USER_DESKFIND),find,userspace/apps/deskfind/bundle/manifest.json))
$(eval $(call release_app_bundle,Profiles,$(USER_DESKPROFILES),profiles,userspace/apps/deskprofiles/bundle/manifest.json))
$(eval $(call release_app_bundle,Packages,$(USER_SRVPKG),packages,userspace/srvpkg/bundle/manifest.json))

build/app-bundles/Sketch.app/Contents/resources/welcome.txt: userspace/apps/desksketch/bundle/welcome.txt
	@mkdir -p $(@D)
	cp $< $@

build/app-bundles/Sketch.valid: build/app-bundles/Sketch.app/Contents/resources/welcome.txt

ifeq ($(HOST_EXE),)
$(DESKTOP_BUNDLE_STAMPS): build/tools/srvapp-host
endif
$(DESKTOP_BUNDLE_STAMPS): build/app-bundles/%.valid:
ifeq ($(HOST_EXE),)
	build/tools/srvapp-host inspect build/app-bundles/$*.app
endif
	touch $@

$(EXFAT_IMAGE): $(wildcard assets/wallpapers/*.png assets/wallpapers/daylight/*.png) $(USER_SRVAPP) $(USER_SRVPKG) $(DESKTOP_BUNDLE_STAMPS) $(USER_LOCAL_SIGNIN) $(USER_LOCAL_ENROLL) $(USER_LOCAL_SESSION) $(USER_SCOPEPROBE) $(USER_DESKPROFILES) $(USER_PROFILE) $(USER_LIFETIMEPROBE) userspace/examples/tap-diagnostics.sh userspace/examples/tap-checks.sh userspace/examples/trackpad-checks.sh userspace/examples/device-checks.sh userspace/examples/network-trial.sh tools/audio_fixture.py $(USER_DESKFIND) $(USER_FINDFSWORKER) $(USER_DESKNET) $(USER_DESKSKETCH) $(USER_SHOTWORKER) $(USER_DESKCLOCK) $(USER_DESKHELP) $(USER_DESKVIEW) $(USER_IMAGEWORKER) tools/pack_runtime_elf.py $(USER_CLOCKPROBE) $(USER_DESKTERM) $(USER_PTYPROBE) $(USER_DESKTOOLS) $(USER_DESKFS) $(USER_DESKIO) $(USER_DESKD) $(USER_DESKCLIENT) $(USER_DESKSTUDY) tools/mk_exfat_image.py $(USER_HELLO) $(USER_CAT) $(USER_MORE) $(USER_SH) $(USER_LS) $(USER_ECHO) $(USER_WRITE) $(USER_WC) $(USER_CLEAR) $(USER_PS) $(USER_KILL) $(USER_WHICH) $(USER_ENV) $(USER_PWD) $(USER_TRUE) $(USER_FALSE) $(USER_SLEEP) $(USER_DATE) $(USER_TOUCH) $(USER_MKTEMP) $(USER_BASENAME) $(USER_DIRNAME) $(USER_GREP) $(USER_GGREP) $(USER_SHA256SUM) $(USER_FILE_MAGIC) $(USER_GSORT) $(USER_GSED) $(USER_HEAD) $(USER_TAIL) $(USER_TEE) $(USER_UNAME) $(USER_HOSTNAME) $(USER_UPTIME) $(USER_FIND) $(USER_DU) $(USER_DF) $(USER_SORT) $(USER_UNIQ) $(USER_CUT) $(USER_XARGS) $(USER_SEQ) $(USER_REALPATH) $(USER_ID) $(USER_WHOAMI) $(USER_READLINK) $(USER_CMP) $(USER_YES) $(USER_INSTALL) $(USER_DIFF) $(USER_TAR) $(USER_GZIP) $(USER_MINIZIP) $(USER_MINIUNZ) $(USER_PATCH) $(USER_MAKE) $(USER_BYACC) $(USER_SED) $(USER_EXPR) $(USER_PRINTF) $(USER_TR) $(USER_DD) $(USER_ED) $(USER_POSIXUTILS) $(USER_STAT) $(USER_CHMOD) $(USER_CP) $(USER_RM) $(USER_MKDIR) $(USER_MV) $(USER_TAP) $(USER_SVSCAN) $(USER_WEBD) $(USER_HTTPGET) $(USER_UDPDNS) $(USER_UDPECHO) $(USER_NETSTAT) $(USER_IFCONFIG) $(USER_ROUTE) $(USER_ARP) $(USER_PING) $(USER_HOST) $(USER_NETCHECK) $(USER_NETABI) $(USER_TCPSTRESS) $(USER_TCPPROBE) $(USER_SYSABI) $(USER_SPIN) $(USER_FPDEMO) $(USER_UI) $(USER_DESKTOP) $(USER_DISPLAYD) $(USER_GUI) $(USER_SURFACEDEMO) $(USER_GUI2DEMO) $(USER_GUIFAIL) $(USER_CALC) $(USER_NOTES) $(USER_TEXTEDIT) $(USER_PAINT) $(USER_FILEMAN) $(USER_POSIXDEMO) $(USER_THREADSTRESS) $(USER_EXECDEMO) $(USER_FDPROBE) $(USER_LOCKPROBE) $(USER_TTYDEMO) $(USER_JSONDEMO) $(USER_INIDEMO) $(USER_LINEDEMO) $(USER_SQLITEDEMO) $(USER_SQLITE3) $(USER_JQ) $(USER_BC) $(USER_LESS) $(USER_XZ) $(USER_ZLIBDEMO) $(USER_LUA) $(USER_AWK) $(USER_UVDEMO) $(USER_LIBUVDEMO) $(USER_NODEPROBE) $(USER_LIBCPROBE) $(USER_TLSPROBE) $(USER_CXXPROBE) $(USER_CXXSTLPROBE) $(USER_PLAYWAV)
	mkdir -p $(dir $@)
	$(PYTHON) tools/mk_exfat_image.py $@ --wallpapers=assets/wallpapers $(addprefix --bundle=,$(DESKTOP_BUNDLES)) srvapp=$(USER_SRVAPP) srvpkg=$(USER_SRVPKG) local-signin=$(USER_LOCAL_SIGNIN) local-enroll=$(USER_LOCAL_ENROLL) local-session=$(USER_LOCAL_SESSION) deskprofiles=$(USER_DESKPROFILES) salvage=$(USER_SALVAGE) profile=$(USER_PROFILE) hello=$(USER_HELLO) cat=$(USER_CAT) more=$(USER_MORE) sh=$(USER_SH) ls=$(USER_LS) echo=$(USER_ECHO) write=$(USER_WRITE) wc=$(USER_WC) clear=$(USER_CLEAR) ps=$(USER_PS) kill=$(USER_KILL) which=$(USER_WHICH) env=$(USER_ENV) pwd=$(USER_PWD) true=$(USER_TRUE) false=$(USER_FALSE) sleep=$(USER_SLEEP) date=$(USER_DATE) touch=$(USER_TOUCH) mktemp=$(USER_MKTEMP) basename=$(USER_BASENAME) dirname=$(USER_DIRNAME) grep=$(USER_GREP) ggrep=$(USER_GGREP) sha256sum=$(USER_SHA256SUM) file-magic=$(USER_FILE_MAGIC) gsort=$(USER_GSORT) gsed=$(USER_GSED) head=$(USER_HEAD) tail=$(USER_TAIL) tee=$(USER_TEE) uname=$(USER_UNAME) hostname=$(USER_HOSTNAME) uptime=$(USER_UPTIME) find=$(USER_FIND) du=$(USER_DU) df=$(USER_DF) sort=$(USER_SORT) uniq=$(USER_UNIQ) cut=$(USER_CUT) xargs=$(USER_XARGS) seq=$(USER_SEQ) realpath=$(USER_REALPATH) id=$(USER_ID) whoami=$(USER_WHOAMI) readlink=$(USER_READLINK) cmp=$(USER_CMP) yes=$(USER_YES) install=$(USER_INSTALL) diff=$(USER_DIFF) tar=$(USER_TAR) gzip=$(USER_GZIP) gunzip=$(USER_GZIP) minizip=$(USER_MINIZIP) miniunz=$(USER_MINIUNZ) patch=$(USER_PATCH) make=$(USER_MAKE) byacc=$(USER_BYACC) sed=$(USER_SED) expr=$(USER_EXPR) printf=$(USER_PRINTF) tr=$(USER_TR) dd=$(USER_DD) ed=$(USER_ED) ln=$(USER_POSIXUTILS) sync=$(USER_POSIXUTILS) test=$(USER_POSIXUTILS) '[=$(USER_POSIXUTILS)' cksum=$(USER_POSIXUTILS) sum=$(USER_POSIXUTILS) comm=$(USER_POSIXUTILS) paste=$(USER_POSIXUTILS) join=$(USER_POSIXUTILS) split=$(USER_POSIXUTILS) od=$(USER_POSIXUTILS) hexdump=$(USER_POSIXUTILS) strings=$(USER_POSIXUTILS) file=$(USER_POSIXUTILS) tty=$(USER_POSIXUTILS) stty=$(USER_POSIXUTILS) time=$(USER_POSIXUTILS) timeout=$(USER_POSIXUTILS) nohup=$(USER_POSIXUTILS) nice=$(USER_POSIXUTILS) stat=$(USER_STAT) chmod=$(USER_CHMOD) cp=$(USER_CP) rm=$(USER_RM) mkdir=$(USER_MKDIR) mv=$(USER_MV) tap=$(USER_TAP) svscan=$(USER_SVSCAN) webd=$(USER_WEBD) httpget=$(USER_HTTPGET) udpdns=$(USER_UDPDNS) udpecho=$(USER_UDPECHO) netstat=$(USER_NETSTAT) ifconfig=$(USER_IFCONFIG) route=$(USER_ROUTE) arp=$(USER_ARP) ping=$(USER_PING) host=$(USER_HOST) netcheck=$(USER_NETCHECK) netabi=$(USER_NETABI) tcpstress=$(USER_TCPSTRESS) tcpprobe=$(USER_TCPPROBE) sysabi=$(USER_SYSABI) spin=$(USER_SPIN) fpdemo=$(USER_FPDEMO) ui=$(USER_UI) desktop=$(USER_DESKTOP) displayd=$(USER_DISPLAYD) deskstudy=$(USER_DESKSTUDY) deskd=$(USER_DESKD) deskclient=$(USER_DESKCLIENT) deskio=$(USER_DESKIO) desktools=$(USER_DESKTOOLS) deskfs=$(USER_DESKFS) shotworker=$(USER_SHOTWORKER) desksketch=$(USER_DESKSKETCH) imageworker=$(USER_IMAGEWORKER) deskview=$(USER_DESKVIEW) deskhelp=$(USER_DESKHELP) deskfind=$(USER_DESKFIND) deskfind-worker=$(USER_FINDFSWORKER) desknet=$(USER_DESKNET) deskclock=$(USER_DESKCLOCK) clockprobe=$(USER_CLOCKPROBE) lifetimeprobe=$(USER_LIFETIMEPROBE) scopeprobe=$(USER_SCOPEPROBE) ptyprobe=$(USER_PTYPROBE) deskterm=$(USER_DESKTERM) gui=$(USER_GUI) surfacedemo=$(USER_SURFACEDEMO) gui2demo=$(USER_GUI2DEMO) guifail=$(USER_GUIFAIL) calc=$(USER_CALC) notes=$(USER_NOTES) textedit=$(USER_TEXTEDIT) paint=$(USER_PAINT) fileman=$(USER_FILEMAN) posixdemo=$(USER_POSIXDEMO) threadstress=$(USER_THREADSTRESS) execdemo=$(USER_EXECDEMO) fdprobe=$(USER_FDPROBE) lockprobe=$(USER_LOCKPROBE) ttydemo=$(USER_TTYDEMO) jsondemo=$(USER_JSONDEMO) inidemo=$(USER_INIDEMO) linedemo=$(USER_LINEDEMO) sqlitedemo=$(USER_SQLITEDEMO) sqlite3=$(USER_SQLITE3) jq=$(USER_JQ) bc=$(USER_BC) less=$(USER_LESS) xz=$(USER_XZ) zlibdemo=$(USER_ZLIBDEMO) lua=$(USER_LUA) awk=$(USER_AWK) uvdemo=$(USER_UVDEMO) libuvdemo=$(USER_LIBUVDEMO) nodeprobe=$(USER_NODEPROBE) libcprobe=$(USER_LIBCPROBE) tlsprobe=$(USER_TLSPROBE) cxxprobe=$(USER_CXXPROBE) cxxstlprobe=$(USER_CXXSTLPROBE) playwav=$(USER_PLAYWAV)

# The pointer study uses the compositor and one client, without app bundles.
build/trackpad-capture/initramfs.tar: TRACKPAD_IMAGE_ARGS := --compact-desktop
build/trackpad-pointer/initramfs.tar: TRACKPAD_IMAGE_ARGS := --trackpad-desktop deskd=$(USER_DESKD) deskclient=$(USER_DESKCLIENT)
build/trackpad-pointer/initramfs.tar: $(USER_DESKD) $(USER_DESKCLIENT)
build/trackpad-capture/initramfs.tar build/trackpad-pointer/initramfs.tar: $(USER_INIT) $(USER_SH) $(USER_ECHO) $(USER_SVSCAN) $(USER_WEBD) tools/mk_exfat_image.py tools/audio_fixture.py tools/pack_runtime_elf.py
	@mkdir -p $(@D)/ram
	cp $(USER_INIT) $(@D)/ram/init
	$(PYTHON) tools/pack_runtime_elf.py $(@D)/ram
	$(PYTHON) tools/mk_exfat_image.py $(@D)/ram/srvros.exfat $(TRACKPAD_IMAGE_ARGS) sh=$(USER_SH) echo=$(USER_ECHO) svscan=$(USER_SVSCAN) webd=$(USER_WEBD)
	tar --format=ustar --owner=0 --group=0 --numeric-owner --mtime=@0 -C $(@D)/ram -cf $@ ./init ./srvros.exfat

# Ordinary app registry and bundles on a small RAM volume for ESP trials.
PRO81_RAM_APPS := deskd deskclient deskfs desktools deskfind-worker deskprofiles srvapp srvpkg sh ls cat echo pwd
build/pro81-regular/srvros.exfat: $(DESKTOP_BUNDLE_STAMPS) $(addprefix build/userspace/,$(addsuffix .elf,$(PRO81_RAM_APPS))) tools/mk_exfat_image.py tools/pack_runtime_elf.py
	@mkdir -p $(@D)
	$(PYTHON) tools/mk_exfat_image.py $@ --compact-desktop $(addprefix --bundle=,$(DESKTOP_BUNDLES)) $(foreach app,$(PRO81_RAM_APPS),$(app)=build/userspace/$(app).elf)

# Regular app desktop with a temporary home and an attended Text document.
build/air62-desktop-image/initramfs.tar: $(USER_INIT) $(DESKTOP_BUNDLE_STAMPS) $(addprefix build/userspace/,$(addsuffix .elf,$(PRO81_RAM_APPS))) tools/mk_exfat_image.py tools/pack_runtime_elf.py tools/air62-desktop.txt tools/air62-brightness.txt tools/air62-power.txt tools/air62-sensors.txt tools/air62-keys.txt tools/air62-range.txt tools/air62-audio.txt
	@mkdir -p $(@D)/ram
	cp $(USER_INIT) $(@D)/ram/init
	$(PYTHON) tools/pack_runtime_elf.py $(@D)/ram
	$(PYTHON) tools/mk_exfat_image.py $(@D)/ram/srvros.exfat --compact-desktop --air62-checklist $(addprefix --bundle=,$(DESKTOP_BUNDLES)) $(foreach app,$(PRO81_RAM_APPS),$(app)=build/userspace/$(app).elf)
	tar --format=ustar --owner=0 --group=0 --numeric-owner --mtime=@0 -C $(@D)/ram -cf $@ ./init ./srvros.exfat

# Use the ordinary desktop with the SSD checklist in Text.
build/air62-ssd-image/initramfs.tar: $(USER_INIT) $(DESKTOP_BUNDLE_STAMPS) $(addprefix build/userspace/,$(addsuffix .elf,$(PRO81_RAM_APPS))) tools/mk_exfat_image.py tools/pack_runtime_elf.py tools/air62-ssd.txt
	@mkdir -p $(@D)/ram
	cp $(USER_INIT) $(@D)/ram/init
	$(PYTHON) tools/pack_runtime_elf.py $(@D)/ram
	$(PYTHON) tools/mk_exfat_image.py $(@D)/ram/srvros.exfat --compact-desktop --air62-ssd-checklist $(addprefix --bundle=,$(DESKTOP_BUNDLES)) $(foreach app,$(PRO81_RAM_APPS),$(app)=build/userspace/$(app).elf)
	tar --format=ustar --owner=0 --group=0 --numeric-owner --mtime=@0 -C $(@D)/ram -cf $@ ./init ./srvros.exfat

$(SECOND_EXFAT_IMAGE): $(EXFAT_IMAGE)
	cp $(EXFAT_IMAGE) $(SECOND_EXFAT_IMAGE)

$(NODE_RUNTIME_ELF): ports/srvros/node/probe-srvros-link.ps1 $(USER_CRT0_OBJ) $(USER_LIB_A) userspace/app.ld
	powershell -ExecutionPolicy Bypass -File ports/srvros/node/probe-srvros-link.ps1

$(NODE_RUNTIME_STRIPPED): $(NODE_RUNTIME_ELF)
	mkdir -p $(dir $@)
	llvm-strip -o $@ $(NODE_RUNTIME_ELF)

$(NODE_RUNTIME_EXFAT): tools/mk_exfat_image.py $(NODE_RUNTIME_STRIPPED)
	mkdir -p $(dir $@)
	$(PYTHON) tools/mk_exfat_image.py $@ node=$(NODE_RUNTIME_STRIPPED)

.PHONY: node-runtime-image
node-runtime-image: $(NODE_RUNTIME_EXFAT)

$(INITRAMFS): tools/pack_runtime_elf.py $(USER_INIT) $(USER_SH) $(USER_LS) $(USER_ECHO) $(USER_WRITE) $(USER_WC) $(USER_CLEAR) $(USER_PS) $(USER_KILL) $(USER_WHICH) $(USER_ENV) $(USER_PWD) $(USER_TRUE) $(USER_FALSE) $(USER_SLEEP) $(USER_DATE) $(USER_TOUCH) $(USER_MKTEMP) $(USER_BASENAME) $(USER_DIRNAME) $(USER_GREP) $(USER_GGREP) $(USER_SHA256SUM) $(USER_HEAD) $(USER_TAIL) $(USER_TEE) $(USER_MORE) $(USER_UNAME) $(USER_HOSTNAME) $(USER_UPTIME) $(USER_FIND) $(USER_DU) $(USER_DF) $(USER_SORT) $(USER_UNIQ) $(USER_CUT) $(USER_XARGS) $(USER_SEQ) $(USER_REALPATH) $(USER_ID) $(USER_WHOAMI) $(USER_READLINK) $(USER_CMP) $(USER_YES) $(USER_INSTALL) $(USER_DIFF) $(USER_TAR) $(USER_GZIP) $(USER_MINIZIP) $(USER_MINIUNZ) $(USER_PATCH) $(USER_MAKE) $(USER_BYACC) $(USER_SED) $(USER_EXPR) $(USER_PRINTF) $(USER_TR) $(USER_DD) $(USER_ED) $(USER_POSIXUTILS) $(USER_STAT) $(USER_CHMOD) $(USER_CP) $(USER_RM) $(USER_MKDIR) $(USER_MV) $(USER_TAP) $(USER_SVSCAN) $(USER_WEBD) $(USER_HTTPGET) $(USER_UDPDNS) $(USER_UDPECHO) $(USER_NETSTAT) $(USER_IFCONFIG) $(USER_ROUTE) $(USER_ARP) $(USER_PING) $(USER_HOST) $(USER_NETCHECK) $(USER_NETABI) $(USER_TCPSTRESS) $(USER_TCPPROBE) $(USER_SYSABI) $(USER_SPIN) $(USER_FPDEMO) $(USER_UI) $(USER_DESKTOP) $(USER_DISPLAYD) $(USER_GUI) $(USER_SURFACEDEMO) $(USER_GUI2DEMO) $(USER_GUIFAIL) $(USER_CALC) $(USER_NOTES) $(USER_TEXTEDIT) $(USER_PAINT) $(USER_FILEMAN) $(USER_POSIXDEMO) $(USER_THREADSTRESS) $(USER_EXECDEMO) $(USER_FDPROBE) $(USER_LOCKPROBE) $(USER_TTYDEMO) $(USER_JSONDEMO) $(USER_INIDEMO) $(USER_LINEDEMO) $(USER_SQLITEDEMO) $(USER_SQLITE3) $(USER_JQ) $(USER_BC) $(USER_LESS) $(USER_XZ) $(USER_ZLIBDEMO) $(USER_LUA) $(USER_AWK) $(USER_UVDEMO) $(USER_LIBUVDEMO) $(USER_NODEPROBE) $(USER_LIBCPROBE) $(USER_TLSPROBE) $(USER_CXXPROBE) $(USER_CXXSTLPROBE) $(EXFAT_IMAGE) $(shell find initramfs -type f 2>/dev/null | LC_ALL=C sort) $(USER_PLAYWAV)
	mkdir -p build
	rm -rf $(INITRAMFS_ROOT)
	mkdir -p $(INITRAMFS_ROOT)
	cp -R initramfs/. $(INITRAMFS_ROOT)/
	cp $(USER_INIT) $(INITRAMFS_ROOT)/init
	cp $(USER_SH) $(INITRAMFS_ROOT)/sh
	cp $(USER_LS) $(INITRAMFS_ROOT)/ls
	cp $(USER_ECHO) $(INITRAMFS_ROOT)/echo
	cp $(USER_WRITE) $(INITRAMFS_ROOT)/write
	cp $(USER_WC) $(INITRAMFS_ROOT)/wc
	cp $(USER_CLEAR) $(INITRAMFS_ROOT)/clear
	cp $(USER_PS) $(INITRAMFS_ROOT)/ps
	cp $(USER_KILL) $(INITRAMFS_ROOT)/kill
	cp $(USER_WHICH) $(INITRAMFS_ROOT)/which
	cp $(USER_ENV) $(INITRAMFS_ROOT)/env
	cp $(USER_PWD) $(INITRAMFS_ROOT)/pwd
	cp $(USER_TRUE) $(INITRAMFS_ROOT)/true
	cp $(USER_FALSE) $(INITRAMFS_ROOT)/false
	cp $(USER_SLEEP) $(INITRAMFS_ROOT)/sleep
	cp $(USER_DATE) $(INITRAMFS_ROOT)/date
	cp $(USER_TOUCH) $(INITRAMFS_ROOT)/touch
	cp $(USER_MKTEMP) $(INITRAMFS_ROOT)/mktemp
	cp $(USER_BASENAME) $(INITRAMFS_ROOT)/basename
	cp $(USER_DIRNAME) $(INITRAMFS_ROOT)/dirname
	cp $(USER_GREP) $(INITRAMFS_ROOT)/grep
	cp $(USER_GGREP) $(INITRAMFS_ROOT)/ggrep
	cp $(USER_SHA256SUM) $(INITRAMFS_ROOT)/sha256sum
	cp $(USER_HEAD) $(INITRAMFS_ROOT)/head
	cp $(USER_TAIL) $(INITRAMFS_ROOT)/tail
	cp $(USER_TEE) $(INITRAMFS_ROOT)/tee
	cp $(USER_MORE) $(INITRAMFS_ROOT)/more
	cp $(USER_UNAME) $(INITRAMFS_ROOT)/uname
	cp $(USER_HOSTNAME) $(INITRAMFS_ROOT)/hostname
	cp $(USER_UPTIME) $(INITRAMFS_ROOT)/uptime
	cp $(USER_FIND) $(INITRAMFS_ROOT)/find
	cp $(USER_DU) $(INITRAMFS_ROOT)/du
	cp $(USER_DF) $(INITRAMFS_ROOT)/df
	cp $(USER_SORT) $(INITRAMFS_ROOT)/sort
	cp $(USER_UNIQ) $(INITRAMFS_ROOT)/uniq
	cp $(USER_CUT) $(INITRAMFS_ROOT)/cut
	cp $(USER_XARGS) $(INITRAMFS_ROOT)/xargs
	cp $(USER_SEQ) $(INITRAMFS_ROOT)/seq
	cp $(USER_REALPATH) $(INITRAMFS_ROOT)/realpath
	cp $(USER_ID) $(INITRAMFS_ROOT)/id
	cp $(USER_WHOAMI) $(INITRAMFS_ROOT)/whoami
	cp $(USER_READLINK) $(INITRAMFS_ROOT)/readlink
	cp $(USER_CMP) $(INITRAMFS_ROOT)/cmp
	cp $(USER_YES) $(INITRAMFS_ROOT)/yes
	cp $(USER_INSTALL) $(INITRAMFS_ROOT)/install
	cp $(USER_DIFF) $(INITRAMFS_ROOT)/diff
	cp $(USER_TAR) $(INITRAMFS_ROOT)/tar
	cp $(USER_GZIP) $(INITRAMFS_ROOT)/gzip
	cp $(USER_GZIP) $(INITRAMFS_ROOT)/gunzip
	cp $(USER_MINIZIP) $(INITRAMFS_ROOT)/minizip
	cp $(USER_MINIUNZ) $(INITRAMFS_ROOT)/miniunz
	cp $(USER_PATCH) $(INITRAMFS_ROOT)/patch
	cp $(USER_MAKE) $(INITRAMFS_ROOT)/make
	cp $(USER_BYACC) $(INITRAMFS_ROOT)/byacc
	cp $(USER_SED) $(INITRAMFS_ROOT)/sed
	cp $(USER_EXPR) $(INITRAMFS_ROOT)/expr
	cp $(USER_PRINTF) $(INITRAMFS_ROOT)/printf
	cp $(USER_TR) $(INITRAMFS_ROOT)/tr
	cp $(USER_DD) $(INITRAMFS_ROOT)/dd
	cp $(USER_ED) $(INITRAMFS_ROOT)/ed
	cp $(USER_POSIXUTILS) $(INITRAMFS_ROOT)/ln
	cp $(USER_POSIXUTILS) $(INITRAMFS_ROOT)/sync
	cp $(USER_POSIXUTILS) $(INITRAMFS_ROOT)/test
	cp $(USER_POSIXUTILS) "$(INITRAMFS_ROOT)/["
	cp $(USER_POSIXUTILS) $(INITRAMFS_ROOT)/cksum
	cp $(USER_POSIXUTILS) $(INITRAMFS_ROOT)/sum
	cp $(USER_POSIXUTILS) $(INITRAMFS_ROOT)/comm
	cp $(USER_POSIXUTILS) $(INITRAMFS_ROOT)/paste
	cp $(USER_POSIXUTILS) $(INITRAMFS_ROOT)/join
	cp $(USER_POSIXUTILS) $(INITRAMFS_ROOT)/split
	cp $(USER_POSIXUTILS) $(INITRAMFS_ROOT)/od
	cp $(USER_POSIXUTILS) $(INITRAMFS_ROOT)/hexdump
	cp $(USER_POSIXUTILS) $(INITRAMFS_ROOT)/strings
	cp $(USER_POSIXUTILS) $(INITRAMFS_ROOT)/file
	cp $(USER_POSIXUTILS) $(INITRAMFS_ROOT)/tty
	cp $(USER_POSIXUTILS) $(INITRAMFS_ROOT)/stty
	cp $(USER_POSIXUTILS) $(INITRAMFS_ROOT)/time
	cp $(USER_POSIXUTILS) $(INITRAMFS_ROOT)/timeout
	cp $(USER_POSIXUTILS) $(INITRAMFS_ROOT)/nohup
	cp $(USER_POSIXUTILS) $(INITRAMFS_ROOT)/nice
	cp $(USER_STAT) $(INITRAMFS_ROOT)/stat
	cp $(USER_CHMOD) $(INITRAMFS_ROOT)/chmod
	cp $(USER_CP) $(INITRAMFS_ROOT)/cp
	cp $(USER_RM) $(INITRAMFS_ROOT)/rm
	cp $(USER_MKDIR) $(INITRAMFS_ROOT)/mkdir
	cp $(USER_MV) $(INITRAMFS_ROOT)/mv
	cp $(USER_TAP) $(INITRAMFS_ROOT)/tap
	cp $(USER_SVSCAN) $(INITRAMFS_ROOT)/svscan
	cp $(USER_WEBD) $(INITRAMFS_ROOT)/webd
	cp $(USER_PLAYWAV) $(INITRAMFS_ROOT)/playwav
	cp $(USER_HTTPGET) $(INITRAMFS_ROOT)/httpget
	cp $(USER_UDPDNS) $(INITRAMFS_ROOT)/udpdns
	cp $(USER_UDPECHO) $(INITRAMFS_ROOT)/udpecho
	cp $(USER_NETSTAT) $(INITRAMFS_ROOT)/netstat
	cp $(USER_IFCONFIG) $(INITRAMFS_ROOT)/ifconfig
	cp $(USER_ROUTE) $(INITRAMFS_ROOT)/route
	cp $(USER_ARP) $(INITRAMFS_ROOT)/arp
	cp $(USER_PING) $(INITRAMFS_ROOT)/ping
	cp $(USER_HOST) $(INITRAMFS_ROOT)/host
	cp $(USER_NETCHECK) $(INITRAMFS_ROOT)/netcheck
	cp $(USER_NETABI) $(INITRAMFS_ROOT)/netabi
	cp $(USER_TCPSTRESS) $(INITRAMFS_ROOT)/tcpstress
	cp $(USER_TCPPROBE) $(INITRAMFS_ROOT)/tcpprobe
	cp $(USER_SYSABI) $(INITRAMFS_ROOT)/sysabi
	cp $(USER_SPIN) $(INITRAMFS_ROOT)/spin
	cp $(USER_FPDEMO) $(INITRAMFS_ROOT)/fpdemo
	cp $(USER_UI) $(INITRAMFS_ROOT)/ui
	cp $(USER_DESKTOP) $(INITRAMFS_ROOT)/desktop
	cp $(USER_DISPLAYD) $(INITRAMFS_ROOT)/displayd
	cp $(USER_GUI) $(INITRAMFS_ROOT)/gui
	cp $(USER_SURFACEDEMO) $(INITRAMFS_ROOT)/surfacedemo
	cp $(USER_GUI2DEMO) $(INITRAMFS_ROOT)/gui2demo
	cp $(USER_GUIFAIL) $(INITRAMFS_ROOT)/guifail
	cp $(USER_CALC) $(INITRAMFS_ROOT)/calc
	cp $(USER_NOTES) $(INITRAMFS_ROOT)/notes
	cp $(USER_TEXTEDIT) $(INITRAMFS_ROOT)/textedit
	cp $(USER_PAINT) $(INITRAMFS_ROOT)/paint
	cp $(USER_FILEMAN) $(INITRAMFS_ROOT)/fileman
	cp $(USER_POSIXDEMO) $(INITRAMFS_ROOT)/posixdemo
	cp $(USER_THREADSTRESS) $(INITRAMFS_ROOT)/threadstress
	cp $(USER_EXECDEMO) $(INITRAMFS_ROOT)/execdemo
	cp $(USER_FDPROBE) $(INITRAMFS_ROOT)/fdprobe
	cp $(USER_LOCKPROBE) $(INITRAMFS_ROOT)/lockprobe
	cp $(USER_TTYDEMO) $(INITRAMFS_ROOT)/ttydemo
	cp $(USER_JSONDEMO) $(INITRAMFS_ROOT)/jsondemo
	cp $(USER_INIDEMO) $(INITRAMFS_ROOT)/inidemo
	cp $(USER_LINEDEMO) $(INITRAMFS_ROOT)/linedemo
	cp $(USER_SQLITEDEMO) $(INITRAMFS_ROOT)/sqlitedemo
	cp $(USER_SQLITE3) $(INITRAMFS_ROOT)/sqlite3
	cp $(USER_JQ) $(INITRAMFS_ROOT)/jq
	cp $(USER_BC) $(INITRAMFS_ROOT)/bc
	cp $(USER_LESS) $(INITRAMFS_ROOT)/less
	cp $(USER_XZ) $(INITRAMFS_ROOT)/xz
	cp $(USER_ZLIBDEMO) $(INITRAMFS_ROOT)/zlibdemo
	cp $(USER_LUA) $(INITRAMFS_ROOT)/lua
	cp $(USER_AWK) $(INITRAMFS_ROOT)/awk
	cp $(USER_UVDEMO) $(INITRAMFS_ROOT)/uvdemo
	cp $(USER_LIBUVDEMO) $(INITRAMFS_ROOT)/libuvdemo
	cp $(USER_NODEPROBE) $(INITRAMFS_ROOT)/nodeprobe
	cp $(USER_LIBCPROBE) $(INITRAMFS_ROOT)/libcprobe
	cp $(USER_TLSPROBE) $(INITRAMFS_ROOT)/tlsprobe
	cp $(USER_CXXPROBE) $(INITRAMFS_ROOT)/cxxprobe
	cp $(USER_CXXSTLPROBE) $(INITRAMFS_ROOT)/cxxstlprobe
	cp $(EXFAT_IMAGE) $(INITRAMFS_ROOT)/srvros.exfat
	$(PYTHON) tools/pack_runtime_elf.py $(INITRAMFS_ROOT)
	tar --format=ustar --owner=0 --group=0 --numeric-owner -C $(INITRAMFS_ROOT) -cf $(INITRAMFS) .

$(IMAGE): $(LIMINE_DIR)/.ready $(KERNEL) $(INITRAMFS) boot/limine.conf
	rm -rf $(ISO_ROOT)
	mkdir -p $(ISO_ROOT)/boot/limine
	mkdir -p $(ISO_ROOT)/EFI/BOOT
	cp $(KERNEL) $(ISO_ROOT)/boot/srvros.elf
	cp $(INITRAMFS) $(ISO_ROOT)/boot/initramfs.tar
	cp boot/limine.conf $(ISO_ROOT)/boot/limine/limine.conf
	cp $(LIMINE_DIR)/limine-bios.sys $(ISO_ROOT)/boot/limine/
	cp $(LIMINE_DIR)/limine-bios-cd.bin $(ISO_ROOT)/boot/limine/
	cp $(LIMINE_DIR)/limine-uefi-cd.bin $(ISO_ROOT)/boot/limine/
	cp $(LIMINE_DIR)/BOOTX64.EFI $(ISO_ROOT)/EFI/BOOT/
	cp $(LIMINE_DIR)/BOOTIA32.EFI $(ISO_ROOT)/EFI/BOOT/
	xorriso -as mkisofs -R -r -J \
		-b boot/limine/limine-bios-cd.bin \
		-no-emul-boot -boot-load-size 4 -boot-info-table \
		-hfsplus -apm-block-size 2048 \
		--efi-boot boot/limine/limine-uefi-cd.bin \
		-efi-boot-part --efi-boot-image --protective-msdos-label \
		$(ISO_ROOT) -o $(IMAGE)
	$(LIMINE_TOOL) bios-install $(IMAGE)

$(USB_IMAGE): $(LIMINE_DIR)/.ready $(KERNEL) $(INITRAMFS) $(EXFAT_IMAGE) boot/limine.conf tools/mk_usb_image.py
	$(PYTHON) tools/mk_usb_image.py \
		--output $@ \
		--kernel $(KERNEL) \
		--initramfs $(INITRAMFS) \
		--config boot/limine.conf \
		--bootx64 $(LIMINE_DIR)/BOOTX64.EFI \
		--bootia32 $(LIMINE_DIR)/BOOTIA32.EFI \
		--exfat $(EXFAT_IMAGE)

.PHONY: usb-image
usb-image: $(USB_IMAGE)

.PHONY: hardware-stage hardware-smoke
hardware-stage: $(LIMINE_DIR)/.ready $(KERNEL) $(INITRAMFS)
	$(PYTHON) tools/hardware_boot.py stage

hardware-smoke: hardware-stage test-core
	$(PYTHON) -m unittest discover -s tools -p test_hardware_boot.py
	$(PYTHON) tools/hardware_boot_smoke.py --qemu $(QEMU) --console-check --responsiveness-check

.PHONY: test-ehci
test-core: test-ehci
.PHONY: test-bcm4331-probe
test-core: test-bcm4331-probe
.PHONY: test-bcm43602-probe
test-core: test-bcm43602-probe
test-bcm43602-probe: build/tests/bcm43602-probe-host$(HOST_EXE)
	$<
	$(PYTHON) -m unittest discover -s tools -p test_bcm43602_inventory.py

build/tests/bcm43602-probe-host$(HOST_EXE): tools/test_bcm43602_probe.c kernel/src/drivers/bcm43602_probe.c kernel/src/drivers/bcm43602_probe.h kernel/src/drivers/bcm43602_start.inc kernel/src/drivers/bcm43602_rings.inc kernel/src/drivers/bcm43602_control.inc kernel/src/drivers/bcm43602_isolation.inc kernel/src/drivers/bcm43602_engines.inc kernel/src/drivers/intel_dma_observe.c kernel/src/sha256.c
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -I shared/include -I kernel/include -I $(LIMINE_PROTOCOL_DIR)/include $< kernel/src/drivers/intel_dma_observe.c kernel/src/sha256.c -o $@

test-bcm4331-probe: build/tests/bcm4331-probe-host$(HOST_EXE)
	$<

build/tests/bcm4331-probe-host$(HOST_EXE): tools/test_bcm4331_probe.c kernel/src/drivers/bcm4331_probe.c kernel/src/drivers/bcm4331_radio.inc kernel/src/drivers/bcm4331_station.inc kernel/src/drivers/bcm4331_wpa.inc kernel/src/drivers/bcm4331_desktop.inc kernel/src/drivers/mt76_rsn.c $(KERNEL_HEADERS) $(LIMINE_PROTOCOL_DIR)/.ready
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -ffunction-sections -fdata-sections -I shared/include -I kernel/include -I $(LIMINE_PROTOCOL_DIR)/include $< kernel/src/drivers/mt76_rsn.c -Wl,--gc-sections -o $@

.PHONY: test-bcm57765-packet
test-core: test-bcm57765-packet
test-bcm57765-packet: build/tests/bcm57765-packet-host$(HOST_EXE)
	$<

build/tests/bcm57765-packet-host$(HOST_EXE): tools/test_bcm57765_packet.c kernel/src/drivers/bcm57765_probe.c kernel/src/drivers/bcm57765_packet.inc kernel/src/drivers/bcm57765_s3_pci.inc kernel/src/drivers/bcm57765_wired.inc $(KERNEL_HEADERS) $(LIMINE_PROTOCOL_DIR)/.ready
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -ffunction-sections -fdata-sections -I shared/include -I kernel/include -I $(LIMINE_PROTOCOL_DIR)/include $< -Wl,--gc-sections -o $@

test-ehci: build/tests/ehci-host$(HOST_EXE) build/tests/ehci-enumeration-host$(HOST_EXE)
	$<
	build/tests/ehci-enumeration-host$(HOST_EXE)

build/tests/ehci-host$(HOST_EXE): tools/test_ehci.c kernel/src/drivers/apple_trackpad.c kernel/src/drivers/trackpad_pointer.c kernel/src/drivers/ehci.c kernel/src/drivers/ehci_keyboard.inc kernel/src/drivers/ehci_trackpad.inc kernel/src/drivers/ehci_desktop.inc kernel/src/drivers/ehci_storage.inc $(KERNEL_HEADERS) $(LIMINE_PROTOCOL_DIR)/.ready
	mkdir -p build/tests
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -ffunction-sections -fdata-sections -I shared/include -I kernel/include -I $(LIMINE_PROTOCOL_DIR)/include $(filter-out kernel/src/drivers/ehci.c,$(filter %.c,$^)) -Wl,--gc-sections -o $@

build/tests/ehci-enumeration-host$(HOST_EXE): tools/test_ehci_enumeration.c kernel/src/drivers/ehci_enumeration.c $(KERNEL_HEADERS)
	mkdir -p build/tests
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -I kernel/include $(filter %.c,$^) -o $@

.PHONY: test-xhci
test-xhci: build/tests/xhci-host$(HOST_EXE)
	$< tools/fixtures/apple-05ac-0291-config.bin tools/fixtures/apple-05ac-0262-config.bin tools/fixtures/apple-05ac-0290-config.bin
	$< --uvc-adapter

build/tests/pro112-gain$(HOST_EXE): tools/pro112_gain.c kernel/src/drivers/trackpad_pointer.c kernel/include/srvros/trackpad_pointer.h shared/include/srvros/pointer_config.h
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -I kernel/include -I shared/include $(filter %.c,$^) -o $@

.PHONY: test-pro112-ring
test-pro112-ring: build/tests/pro112-ring$(HOST_EXE)
	$<
build/tests/pro112-ring$(HOST_EXE): tools/test_pro112_ring.c kernel/diagnostics/pro112_ring.inc kernel/diagnostics/pro112_pointer.h
build/tests/pro112-ring$(HOST_EXE) build/tests/xhci-host$(HOST_EXE): tools/test_xhci.c kernel/src/drivers/air61_delivery.h kernel/src/drivers/hid_mouse.inc kernel/src/drivers/xhci_hotplug.inc tools/test_xhci_uvc.inc tools/test_xhci_wifi_rx.inc tools/test_xhci_wifi_mac_cycle.inc tools/test_xhci_wifi_cal_probe.inc tools/test_xhci_wifi_poweron.inc tools/test_xhci_wifi_passive.inc tools/test_xhci_wifi_window.inc tools/test_xhci_wifi_channel.inc kernel/src/drivers/xhci_wifi_channel.inc kernel/src/drivers/xhci_wifi_window.inc kernel/src/drivers/mt76_channel_plan.c kernel/src/drivers/mt76_scan.c kernel/src/drivers/mt76_discovery.c kernel/src/drivers/mt76_rx_window.c kernel/src/drivers/xhci_wifi_mac_cycle.inc kernel/src/drivers/xhci_wifi_cal_probe.inc kernel/src/drivers/xhci_wifi_poweron.inc kernel/src/drivers/xhci_wifi_passive.inc kernel/src/drivers/mt76_mac_cycle.c kernel/src/drivers/mt76_calibration.c kernel/src/drivers/mt76_poweron_calibration.c kernel/src/drivers/mt76_rx.c kernel/src/drivers/xhci.c kernel/src/drivers/xhci_uvc.inc kernel/src/drivers/usb_uvc.c kernel/src/drivers/camera_export.c kernel/src/drivers/xhci_network.inc kernel/src/drivers/xhci_wifi_firmware.inc kernel/src/drivers/xhci_wifi_mcu.inc kernel/src/drivers/xhci_wifi_cal5.inc kernel/src/drivers/xhci_wifi_early5.inc kernel/src/drivers/xhci_wifi_power5.inc kernel/src/drivers/xhci_wifi_handoff5.inc kernel/src/drivers/xhci_wifi_channel_vco5.inc kernel/src/drivers/xhci_wifi_vco5.inc kernel/src/drivers/xhci_wifi_dac5.inc kernel/src/drivers/xhci_wifi_rx.inc kernel/src/drivers/mt76_mcu.c kernel/src/drivers/mt76_trim5.c kernel/src/drivers/mt76_cvco5.c kernel/src/drivers/mt76_channel_vco5.c kernel/src/drivers/mt76_vco5.c kernel/src/drivers/mt76_dac5.c kernel/src/drivers/mt76_radio.c kernel/src/drivers/usb_ecm.c kernel/src/drivers/mt76_probe.c kernel/src/drivers/mt76_bringup.c kernel/src/drivers/mt76_firmware.c kernel/src/sha256.c kernel/src/drivers/trackpad_pointer.c kernel/src/drivers/apple_trackpad.c $(KERNEL_HEADERS) $(LIMINE_PROTOCOL_DIR)/.ready tools/test_xhci_wifi_tune.inc kernel/src/drivers/xhci_wifi_tune.inc kernel/src/drivers/mt76_channel_tune.c kernel/src/drivers/xhci_wifi_receive.inc tools/test_xhci_wifi_receive.inc kernel/src/drivers/xhci_wifi_scan.inc tools/test_xhci_wifi_scan.inc kernel/src/drivers/xhci_wifi_burst.inc tools/test_xhci_wifi_burst.inc kernel/src/drivers/mt76_scan_batch.c kernel/src/drivers/mt76_selection.c kernel/src/wifi_service.c kernel/src/block.c kernel/src/block_claim.c kernel/src/drivers/mt76_discovery5.c kernel/src/drivers/mt76_rsn.c kernel/src/drivers/mt76_power5.c kernel/src/drivers/mt76_power5_capture.c kernel/src/drivers/mt76_power5_cycle.c kernel/src/drivers/mt76_handoff5.c kernel/src/drivers/xhci_wifi_peer5.inc kernel/src/drivers/xhci_wifi_tx5.inc kernel/src/drivers/xhci_wifi_join5.inc kernel/src/drivers/mt76_eapol5.c kernel/src/drivers/mt76_join5.c kernel/src/drivers/mt76_peer5.c kernel/src/drivers/mt76_mgmt5.c
	mkdir -p build/tests
	$(HOST_CC) -DSRVROS_UVC_CAPTURE_HOST_TEST -DSRVROS_MT76_NET5_HOST_TEST -DSRVROS_RTL8188CU_STATION_TEST -std=c11 -O2 -Wall -Wextra -Werror -ffunction-sections -fdata-sections -I shared/include -I kernel/include -I $(LIMINE_PROTOCOL_DIR)/include $(if $(findstring pro112-ring,$@),tools/test_pro112_ring.c,$<) kernel/src/drivers/apple_trackpad.c kernel/src/drivers/trackpad_pointer.c kernel/src/drivers/usb_ecm.c kernel/src/drivers/usb_uvc.c kernel/src/drivers/camera_export.c kernel/src/drivers/mt76_probe.c kernel/src/drivers/mt76_bringup.c kernel/src/drivers/mt76_firmware.c kernel/src/sha256.c kernel/src/drivers/mt76_mcu.c kernel/src/drivers/mt76_trim5.c kernel/src/drivers/mt76_cvco5.c kernel/src/drivers/mt76_channel_vco5.c kernel/src/drivers/mt76_vco5.c kernel/src/drivers/mt76_dac5.c kernel/src/drivers/mt76_mac_cycle.c kernel/src/drivers/mt76_calibration.c kernel/src/drivers/mt76_poweron_calibration.c kernel/src/drivers/mt76_rx.c kernel/src/drivers/mt76_channel_plan.c kernel/src/drivers/mt76_channel_tune.c kernel/src/drivers/mt76_scan.c kernel/src/drivers/mt76_scan_batch.c kernel/src/drivers/mt76_selection.c kernel/src/wifi_service.c kernel/src/drivers/mt76_discovery.c kernel/src/drivers/mt76_discovery5.c kernel/src/drivers/mt76_rsn.c kernel/src/drivers/mt76_power5.c kernel/src/drivers/mt76_power5_capture.c kernel/src/drivers/mt76_power5_cycle.c kernel/src/drivers/mt76_handoff5.c kernel/src/drivers/mt76_peer5.c kernel/src/drivers/mt76_mgmt5.c kernel/src/drivers/mt76_eapol5.c kernel/src/drivers/mt76_join5.c kernel/src/drivers/mt76_rx_window.c kernel/src/drivers/mt76_radio.c $(WIFI_PROVIDER5_SOURCE) $(filter-out kernel/src/sha256.c kernel/src/drivers/mt76_mgmt5.c kernel/src/drivers/mt76_eapol5.c kernel/src/drivers/mt76_rsn.c,$(WPA5_SOURCES)) kernel/src/wpa2_nonce.c kernel/src/drivers/mt76_stream5_probe.c kernel/src/initramfs.c kernel/src/drivers/rtl8188cu_station.c -Wl,--gc-sections -o $@

# Same actual xHCI translation unit with an explicit modeled RF-parent fixture.
.PHONY: test-xhci-cal5-mcu
test-xhci-cal5-mcu: build/tests/xhci-cal5-mcu-host$(HOST_EXE)
	$< --wifi-cal5-mcu
.PHONY: test-xhci-early5 test-xhci-prime5
.PHONY: test-wifi-survey5
test-core: test-wifi-survey5
test-wifi-survey5: build/tests/xhci-cal5-mcu-host$(HOST_EXE) build/tests/mt76-rx5-deadline-host$(HOST_EXE)
	build/tests/xhci-cal5-mcu-host$(HOST_EXE) --wifi-survey5
	build/tests/mt76-rx5-deadline-host$(HOST_EXE)
	PYTHONDONTWRITEBYTECODE=1 $(PYTHON) -B -m unittest discover -s tools -p test_wifi_survey5_log.py
build/tests/mt76-rx5-deadline-host$(HOST_EXE): tools/test_mt76_rx5_deadline.c kernel/src/drivers/mt76_rx_window.c kernel/src/drivers/mt76_rx.c $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -I kernel/include $< kernel/src/drivers/mt76_rx_window.c kernel/src/drivers/mt76_rx.c -o $@
test-core: test-xhci-prime5
test-xhci-prime5: build/tests/xhci-cal5-mcu-host$(HOST_EXE)
	$< --wifi-prime5
	PYTHONDONTWRITEBYTECODE=1 $(PYTHON) -m unittest discover -s tools -p test_wifi_prime5_log.py
build/tests/xhci-host$(HOST_EXE) build/tests/xhci-cal5-cleanup-host$(HOST_EXE): kernel/src/drivers/xhci_wifi_prime5.inc
build/tests/xhci-host$(HOST_EXE) build/tests/xhci-cal5-cleanup-host$(HOST_EXE): kernel/src/drivers/xhci_wifi_survey5.inc kernel/src/drivers/xhci_wifi_survey5_owner.inc
test-core: test-xhci-early5
test-xhci-early5: build/tests/xhci-cal5-mcu-host$(HOST_EXE)
	$< --wifi-early5
	PYTHONDONTWRITEBYTECODE=1 $(PYTHON) -m unittest discover -s tools -p test_wifi_early5_observation.py
	PYTHONDONTWRITEBYTECODE=1 $(PYTHON) -m unittest discover -s tools -p test_wifi_early5_log.py
	PYTHONDONTWRITEBYTECODE=1 $(PYTHON) -m unittest discover -s tools -p test_wifi_early5_transport.py
	PYTHONDONTWRITEBYTECODE=1 $(PYTHON) -m unittest discover -s tools -p test_wifi_rx_compare5_log.py
	PYTHONDONTWRITEBYTECODE=1 $(PYTHON) -m unittest discover -s tools -p test_wifi_prefix_tables.py
build/tests/xhci-cal5-mcu-host$(HOST_EXE): tools/test_xhci.c tools/test_xhci_wifi_cal5_mcu.inc tools/test_xhci_wifi_early5.inc tools/test_xhci_wifi_survey5.inc tools/test_mt76_survey5_parent.c tools/test_mt76_channel_vco5.c tools/test_mt76_channel5.c kernel/src/drivers/xhci_wifi_early5.inc build/tests/xhci-host$(HOST_EXE) kernel/src/drivers/rtl8188cu_station.c tools/test_xhci_uvc.inc kernel/src/drivers/xhci_uvc.inc kernel/src/drivers/usb_uvc.c
	mkdir -p build/tests
	$(HOST_CC) -DSRVROS_XHCI_CAL5_MCU_TEST -DSRVROS_MT76_NET5_HOST_TEST -std=c11 -O2 -Wall -Wextra -Werror -ffunction-sections -fdata-sections -I shared/include -I kernel/include -I $(LIMINE_PROTOCOL_DIR)/include $< tools/test_mt76_survey5_parent.c kernel/src/drivers/apple_trackpad.c kernel/src/drivers/trackpad_pointer.c kernel/src/drivers/usb_ecm.c kernel/src/drivers/usb_uvc.c kernel/src/drivers/mt76_probe.c kernel/src/drivers/mt76_bringup.c kernel/src/drivers/mt76_firmware.c kernel/src/sha256.c kernel/src/drivers/mt76_mcu.c kernel/src/drivers/mt76_trim5.c kernel/src/drivers/mt76_cvco5.c kernel/src/drivers/mt76_channel_vco5.c kernel/src/drivers/mt76_vco5.c kernel/src/drivers/mt76_dac5.c kernel/src/drivers/mt76_mac_cycle.c kernel/src/drivers/mt76_calibration.c kernel/src/drivers/mt76_poweron_calibration.c kernel/src/drivers/mt76_rx.c kernel/src/drivers/mt76_channel_plan.c kernel/src/drivers/mt76_channel_tune.c kernel/src/drivers/mt76_scan.c kernel/src/drivers/mt76_scan_batch.c kernel/src/drivers/mt76_selection.c kernel/src/wifi_service.c kernel/src/drivers/mt76_discovery.c kernel/src/drivers/mt76_discovery5.c kernel/src/drivers/mt76_rsn.c kernel/src/drivers/mt76_power5.c kernel/src/drivers/mt76_power5_capture.c kernel/src/drivers/mt76_power5_cycle.c kernel/src/drivers/mt76_handoff5.c kernel/src/drivers/mt76_peer5.c kernel/src/drivers/mt76_mgmt5.c kernel/src/drivers/mt76_eapol5.c kernel/src/drivers/mt76_join5.c kernel/src/drivers/mt76_rx_window.c kernel/src/drivers/mt76_radio.c $(WIFI_PROVIDER5_SOURCE) $(filter-out kernel/src/sha256.c kernel/src/drivers/mt76_mgmt5.c kernel/src/drivers/mt76_eapol5.c kernel/src/drivers/mt76_rsn.c,$(WPA5_SOURCES)) kernel/src/wpa2_nonce.c kernel/src/drivers/mt76_stream5_probe.c kernel/src/initramfs.c kernel/src/drivers/rtl8188cu_station.c -Wl,--gc-sections -o $@

.PHONY: a1466-rehearsal
a1466-rehearsal: $(USB_IMAGE)
	$(PYTHON) tools/a1466_rehearsal.py --qemu $(QEMU)

.PHONY: qemu-a1466
qemu-a1466:
	$(PYTHON) tools/build_qemu_a1466.py

$(A1466_SSDT): ports/qemu-a1466/acpi/a1466-input.asl tools/build_a1466_ssdt.py
	$(PYTHON) tools/build_a1466_ssdt.py --output $@

.PHONY: a1466-emulator-smoke
a1466-emulator-smoke: qemu-a1466 $(A1466_SSDT) $(USB_IMAGE)
	$(PYTHON) tools/a1466_emulator_smoke.py --qemu $(QEMU_A1466) --ssdt $(A1466_SSDT)

.PHONY: presentation-screens
presentation-screens: $(IMAGE) $(EXFAT_IMAGE)
	$(PYTHON) tools/presentation_screens.py --qemu $(QEMU)

.PHONY: run
run: $(IMAGE)
	$(PYTHON) tools/qemu_run.py --qemu "$(QEMU)" --display-device "$(if $(QEMU_DISPLAY),$(QEMU_DISPLAY),virtio)" -- -M q35 -m 512M -boot d -serial stdio -no-reboot

.PHONY: run-net
run-net: $(IMAGE)
	$(PYTHON) tools/qemu_run.py --qemu "$(QEMU)" --display-device "$(if $(QEMU_DISPLAY),$(QEMU_DISPLAY),virtio)" -- -M q35 -m 512M -boot d -serial stdio \
		-netdev user,id=net0,hostfwd=tcp:127.0.0.1:8080-10.0.2.15:80 \
		-device e1000,netdev=net0 \
		-no-reboot

.PHONY: run-ahci-net
run-ahci-net: $(IMAGE) $(EXFAT_IMAGE)
	$(PYTHON) tools/qemu_run.py --qemu "$(QEMU)" --display-device "$(if $(QEMU_DISPLAY),$(QEMU_DISPLAY),virtio)" -- -M q35 -m 512M -boot d -serial stdio \
		-drive if=none,id=exfat,file=$(EXFAT_IMAGE),format=raw \
		-device ich9-ahci,id=ahci \
		-device ide-hd,drive=exfat,bus=ahci.0 \
		-netdev user,id=net0,hostfwd=tcp:127.0.0.1:8080-10.0.2.15:80 \
		-device e1000,netdev=net0 \
		-no-reboot

.PHONY: run-ahci2-net
run-ahci2-net: $(IMAGE) $(EXFAT_IMAGE) $(SECOND_EXFAT_IMAGE)
	$(PYTHON) tools/qemu_run.py --qemu "$(QEMU)" --display-device "$(if $(QEMU_DISPLAY),$(QEMU_DISPLAY),virtio)" -- -M q35 -m 512M -boot d -serial stdio \
		-drive if=none,id=exfat0,file=$(EXFAT_IMAGE),format=raw \
		-drive if=none,id=exfat1,file=$(SECOND_EXFAT_IMAGE),format=raw \
		-device ich9-ahci,id=ahci \
		-device ide-hd,drive=exfat0,bus=ahci.0 \
		-device ide-hd,drive=exfat1,bus=ahci.1 \
		-netdev user,id=net0,hostfwd=tcp:127.0.0.1:8080-10.0.2.15:80 \
		-device e1000,netdev=net0 \
		-no-reboot

.PHONY: run-virtio-net
run-virtio-net: $(IMAGE)
	$(PYTHON) tools/qemu_run.py --qemu "$(QEMU)" --display-device "$(if $(QEMU_DISPLAY),$(QEMU_DISPLAY),virtio)" --virtio-devices -- -M q35 -m 512M -boot d -serial stdio \
		-netdev user,id=net0,hostfwd=tcp:127.0.0.1:8080-10.0.2.15:80 \
		-device virtio-net-pci,netdev=net0,disable-legacy=on \
		-no-reboot

.PHONY: run-virtio
run-virtio: $(IMAGE) $(EXFAT_IMAGE)
	$(PYTHON) tools/qemu_run.py --qemu "$(QEMU)" --display-device "$(if $(QEMU_DISPLAY),$(QEMU_DISPLAY),virtio)" --virtio-devices -- -M q35 -m 1024M -boot d -serial stdio \
		-drive if=none,id=disk,file=$(EXFAT_IMAGE),format=raw \
		-device virtio-blk-pci,drive=disk,disable-legacy=on \
		-netdev user,id=net0 -device virtio-net-pci,netdev=net0,disable-legacy=on -no-reboot

.PHONY: debug
debug: $(IMAGE)
	$(PYTHON) tools/qemu_run.py --qemu "$(QEMU)" --display-device "$(if $(QEMU_DISPLAY),$(QEMU_DISPLAY),virtio)" -- -M q35 -m 512M -boot d -serial stdio -no-reboot -s -S

.PHONY: clean
clean:
	rm -rf build/kernel build/userspace build/iso_root $(INITRAMFS_ROOT) $(IMAGE) $(USB_IMAGE) $(INITRAMFS) $(EXFAT_IMAGE) $(SECOND_EXFAT_IMAGE)

.PHONY: distclean
distclean:
	rm -rf build

-include $(KERNEL_DEP) $(USER_INIT_DEP) $(USER_HELLO_DEP) $(USER_CAT_DEP) $(USER_MORE_DEP) $(USER_SH_DEP) $(USER_LS_DEP) $(USER_ECHO_DEP) $(USER_WRITE_DEP) $(USER_WC_DEP) $(USER_CLEAR_DEP) $(USER_PS_DEP) $(USER_KILL_DEP) $(USER_WHICH_DEP) $(USER_ENV_DEP) $(USER_PWD_DEP) $(USER_TRUE_DEP) $(USER_FALSE_DEP) $(USER_SLEEP_DEP) $(USER_DATE_DEP) $(USER_TOUCH_DEP) $(USER_MKTEMP_DEP) $(USER_BASENAME_DEP) $(USER_DIRNAME_DEP) $(USER_GREP_DEP) $(USER_HEAD_DEP) $(USER_TAIL_DEP) $(USER_TEE_DEP) $(USER_UNAME_DEP) $(USER_HOSTNAME_DEP) $(USER_UPTIME_DEP) $(USER_FIND_DEP) $(USER_DU_DEP) $(USER_DF_DEP) $(USER_SORT_DEP) $(USER_UNIQ_DEP) $(USER_CUT_DEP) $(USER_XARGS_DEP) $(USER_SEQ_DEP) $(USER_REALPATH_DEP) $(USER_ID_DEP) $(USER_WHOAMI_DEP) $(USER_READLINK_DEP) $(USER_CMP_DEP) $(USER_YES_DEP) $(USER_INSTALL_DEP) $(USER_DIFF_DEP) $(USER_TAR_DEP) $(USER_GZIP_DEP) $(USER_PATCH_DEP) $(USER_MAKE_DEP) $(USER_SED_DEP) $(USER_EXPR_DEP) $(USER_PRINTF_DEP) $(USER_TR_DEP) $(USER_DD_DEP) $(USER_ED_DEP) $(USER_POSIXUTILS_DEP) $(USER_STAT_DEP) $(USER_CHMOD_DEP) $(USER_CP_DEP) $(USER_RM_DEP) $(USER_MKDIR_DEP) $(USER_MV_DEP) $(USER_TAP_DEP) $(USER_SVSCAN_DEP) $(USER_WEBD_DEP) $(USER_HTTPGET_DEP) $(USER_UDPDNS_DEP) $(USER_UDPECHO_DEP) $(USER_NETSTAT_DEP) $(USER_IFCONFIG_DEP) $(USER_ROUTE_DEP) $(USER_ARP_DEP) $(USER_PING_DEP) $(USER_HOST_DEP) $(USER_NETCHECK_DEP) $(USER_NETABI_DEP) $(USER_TCPSTRESS_DEP) $(USER_TCPPROBE_DEP) $(USER_SYSABI_DEP) $(USER_SPIN_DEP) $(USER_FPDEMO_DEP) $(USER_UI_DEP) $(USER_DESKTOP_DEP) $(USER_DISPLAYD_DEP) $(USER_GUI_DEP) $(USER_SURFACEDEMO_DEP) $(USER_GUI2DEMO_DEP) $(USER_GUIFAIL_DEP) $(USER_CALC_DEP) $(USER_NOTES_DEP) $(USER_TEXTEDIT_DEP) $(USER_PAINT_DEP) $(USER_POSIXDEMO_DEP) $(USER_THREADSTRESS_DEP) $(USER_EXECDEMO_DEP) $(USER_FDPROBE_DEP) $(USER_LOCKPROBE_DEP) $(USER_TTYDEMO_DEP) $(USER_JSONDEMO_DEP) $(USER_INIDEMO_DEP) $(USER_LINEDEMO_DEP) $(USER_SQLITEDEMO_DEP) $(USER_ZLIBDEMO_DEP) $(USER_LUA_DEP) $(USER_UVDEMO_DEP) $(USER_LIBUVDEMO_DEP) $(USER_NODEPROBE_DEP) $(USER_LIBCPROBE_DEP) $(USER_TLSPROBE_DEP) $(USER_CXXPROBE_DEP) $(USER_CXXSTLPROBE_DEP) $(USER_LIB_DEP) $(ZLIB_DEP) $(MINIZIP_DEP) $(MINIUNZ_DEP) $(CJSON_DEP) $(INI_DEP) $(LINENOISE_DEP) $(UV_SRVROS_DEP) $(UV_UPSTREAM_CORE_DEP) $(SQLITE_DEP) $(BYACC_DEP) $(LUA_CORE_DEP)

.PHONY: test-console
test-console: build/tests/console-host$(HOST_EXE)
	$<

build/tests/console-host$(HOST_EXE): tools/test_console.c kernel/src/console.c shared/include/srvros/font5x7.h $(KERNEL_HEADERS) $(LIMINE_PROTOCOL_DIR)/.ready kernel/src/display_access.c
	mkdir -p build/tests
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -ffunction-sections -fdata-sections -I shared/include -I kernel/include -I $(LIMINE_PROTOCOL_DIR)/include $< -Wl,--gc-sections kernel/src/display_access.c -o $@

.PHONY: test-keyboard test-clock
test-keyboard: build/tests/keyboard-host$(HOST_EXE)
	$<
test-clock: build/tests/clock-host$(HOST_EXE)
	$<
build/tests/keyboard-host$(HOST_EXE): tools/test_keyboard.c kernel/src/arch/x86_64/keyboard.c $(KERNEL_HEADERS) $(LIMINE_PROTOCOL_DIR)/.ready
	mkdir -p build/tests
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -ffunction-sections -fdata-sections -I shared/include -I kernel/include -I $(LIMINE_PROTOCOL_DIR)/include $< -Wl,--gc-sections -o $@
build/tests/clock-host$(HOST_EXE): tools/test_clock.c kernel/src/arch/x86_64/clock.c $(KERNEL_HEADERS) $(LIMINE_PROTOCOL_DIR)/.ready
	mkdir -p build/tests
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -ffunction-sections -fdata-sections -I shared/include -I kernel/include -I $(LIMINE_PROTOCOL_DIR)/include $< -Wl,--gc-sections -o $@

.PHONY: test-storage
test-storage: build/tests/block-host$(HOST_EXE) build/tests/ahci-host$(HOST_EXE)
	build/tests/block-host$(HOST_EXE)
	build/tests/ahci-host$(HOST_EXE)

.PHONY: test-workspace-inspection
test-workspace-inspection: build/tests/installation-inspect-driver$(HOST_EXE) build/tests/workspace-gpt-driver$(HOST_EXE)
	$(PYTHON) -m unittest discover -s tools -p test_workspace_inspection.py -v

.PHONY: test-installed-root
test-installed-root: build/tests/exfat-driver$(HOST_EXE) build/tests/installation-export-driver$(HOST_EXE) build/tests/installation-inspect-driver$(HOST_EXE) build/tests/profile-image-driver$(HOST_EXE)
	CC='$(HOST_CC)' $(PYTHON) tools/test_installed_root.py
	$(PYTHON) -m unittest discover -s tools -p 'test_install*.py'
	$(PYTHON) tools/test_installed_root_exfat.py --driver build/tests/exfat-driver$(HOST_EXE) --output build/review/installed-root-host
test-core: test-installed-root
build/tests/block-host$(HOST_EXE): tools/test_block.c kernel/src/block.c kernel/src/block_claim.c $(KERNEL_HEADERS) $(LIMINE_PROTOCOL_DIR)/.ready
	mkdir -p build/tests
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -ffunction-sections -fdata-sections -I shared/include -I kernel/include -I $(LIMINE_PROTOCOL_DIR)/include $< -Wl,--gc-sections -o $@
build/tests/ahci-host$(HOST_EXE): tools/test_ahci.c kernel/src/air62_files.h kernel/src/drivers/ahci.c kernel/src/sha256.c kernel/src/block.c kernel/src/block_claim.c $(KERNEL_HEADERS) $(LIMINE_PROTOCOL_DIR)/.ready
	mkdir -p build/tests
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -ffunction-sections -fdata-sections -DSRVROS_BLOCK_HOST_TEST -DSRVROS_BLOCK_CLAIM_HOST_TEST -I shared/include -I kernel/include -I $(LIMINE_PROTOCOL_DIR)/include $< kernel/src/sha256.c kernel/src/block.c kernel/src/block_claim.c -Wl,--gc-sections -o $@

.PHONY: test-ahci-verify-vm
test-ahci-verify-vm: build/tests/ahci-verify-host$(HOST_EXE)
	$<

build/tests/ahci-verify-host$(HOST_EXE): tools/test_ahci.c tools/fixtures/ahci_verify_vm.h kernel/src/air62_files.h kernel/src/drivers/ahci.c kernel/src/sha256.c kernel/src/block.c kernel/src/block_claim.c $(KERNEL_HEADERS) $(LIMINE_PROTOCOL_DIR)/.ready
	mkdir -p build/tests
	$(HOST_CC) -DSRVROS_AHCI_QEMU_VERIFY -Itools/fixtures -std=c11 -O2 -Wall -Wextra -Werror -ffunction-sections -fdata-sections -DSRVROS_BLOCK_HOST_TEST -DSRVROS_BLOCK_CLAIM_HOST_TEST -I shared/include -I kernel/include -I $(LIMINE_PROTOCOL_DIR)/include $< kernel/src/sha256.c kernel/src/block.c kernel/src/block_claim.c -Wl,--gc-sections -o $@

.PHONY: test-air61-ssd-probe
test-core: test-air61-ssd-probe
test-air61-ssd-probe:
	$(PYTHON) -m unittest discover -s tools -p 'test_air61_ssd_*.py'

.PHONY: test-core
test-core: test-console test-keyboard test-clock test-storage test-xhci

.PHONY: test-latency test-workqueue test-serial
test-latency: build/tests/latency-host$(HOST_EXE)
	$<
test-workqueue: build/tests/workqueue-host$(HOST_EXE)
	$<
test-serial: build/tests/serial-host$(HOST_EXE)
	$<
build/tests/latency-host$(HOST_EXE): tools/test_latency.c kernel/src/latency.c $(KERNEL_HEADERS)
	mkdir -p build/tests
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -ffunction-sections -fdata-sections -I shared/include -I kernel/include -I $(LIMINE_PROTOCOL_DIR)/include $< -Wl,--gc-sections -o $@
build/tests/workqueue-host$(HOST_EXE): tools/test_workqueue.c kernel/src/workqueue.c $(KERNEL_HEADERS)
	mkdir -p build/tests
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -ffunction-sections -fdata-sections -I shared/include -I kernel/include -I $(LIMINE_PROTOCOL_DIR)/include $< -Wl,--gc-sections -o $@
build/tests/serial-host$(HOST_EXE): tools/test_serial.c kernel/src/arch/x86_64/serial.c $(KERNEL_HEADERS)
	mkdir -p build/tests
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -ffunction-sections -fdata-sections -I shared/include -I kernel/include -I $(LIMINE_PROTOCOL_DIR)/include $< -Wl,--gc-sections -o $@
test-core: test-latency test-workqueue test-serial

.PHONY: test-io-scheduler
test-io-scheduler: build/tests/io-scheduler-host$(HOST_EXE) build/tests/io-sync-gate-host$(HOST_EXE)
	$<
	build/tests/io-sync-gate-host$(HOST_EXE)
build/tests/io-sync-gate-host$(HOST_EXE): tools/test_io_scheduler.c tools/test_capture_gate_sync_bridge.c kernel/src/scheduler.c kernel/src/sync_timing.c $(KERNEL_HEADERS) $(LIMINE_PROTOCOL_DIR)/.ready
	@mkdir -p $(@D)
	$(HOST_CC) -DSRVROS_GATE_SYNC_INTEGRATION -std=c11 -O2 -Wall -Wextra -Werror -ffunction-sections -fdata-sections -I shared/include -I kernel/include -I $(LIMINE_PROTOCOL_DIR)/include tools/test_io_scheduler.c tools/test_capture_gate_sync_bridge.c -Wl,--gc-sections -o $@
build/tests/io-scheduler-host$(HOST_EXE): tools/test_io_scheduler.c kernel/src/scheduler.c kernel/src/capture_gate_timing_state.h $(KERNEL_HEADERS) $(LIMINE_PROTOCOL_DIR)/.ready
	mkdir -p build/tests
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -ffunction-sections -fdata-sections -I shared/include -I kernel/include -I $(LIMINE_PROTOCOL_DIR)/include $< -Wl,--gc-sections -o $@
test-core: test-io-scheduler

.PHONY: test-syscall-sleep
test-syscall-sleep: build/tests/syscall-sleep-host$(HOST_EXE)
	$<
build/tests/syscall-sleep-host$(HOST_EXE): tools/test_syscall_sleep.c kernel/src/arch/x86_64/syscall.c $(KERNEL_HEADERS) $(LIMINE_PROTOCOL_DIR)/.ready
	mkdir -p build/tests
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -ffunction-sections -fdata-sections -I shared/include -I kernel/include -I $(LIMINE_PROTOCOL_DIR)/include $< -Wl,--gc-sections -o $@
test-core: test-syscall-sleep

.PHONY: test-syscall-poll
test-syscall-poll: build/tests/syscall-poll-host$(HOST_EXE)
	$<
build/tests/syscall-poll-host$(HOST_EXE): tools/test_syscall_poll.c kernel/src/arch/x86_64/syscall.c $(KERNEL_HEADERS) $(LIMINE_PROTOCOL_DIR)/.ready
	mkdir -p build/tests
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -ffunction-sections -fdata-sections -I shared/include -I kernel/include -I $(LIMINE_PROTOCOL_DIR)/include $< -Wl,--gc-sections -o $@
test-core: test-syscall-poll

.PHONY: test-gui-wait
test-gui-wait: build/tests/gui-wait-host$(HOST_EXE)
	$<
build/tests/gui-wait-host$(HOST_EXE): tools/test_gui_wait.c kernel/src/arch/x86_64/syscall.c $(KERNEL_HEADERS) $(LIMINE_PROTOCOL_DIR)/.ready
	mkdir -p build/tests
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -ffunction-sections -fdata-sections -I shared/include -I kernel/include -I $(LIMINE_PROTOCOL_DIR)/include $< -Wl,--gc-sections -o $@
test-desktop: test-gui-wait

.PHONY: test-net-worker
test-net-worker: build/tests/net-worker-host$(HOST_EXE)
	$<
build/tests/net-worker-host$(HOST_EXE): tools/test_net_worker.c kernel/src/net.c $(KERNEL_HEADERS) tools/net_bounded_legacy_stubs.c
	mkdir -p build/tests
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -ffunction-sections -fdata-sections -I shared/include -I kernel/include -I $(LIMINE_PROTOCOL_DIR)/include $< tools/net_bounded_legacy_stubs.c -Wl,--gc-sections -o $@
test-core: test-net-worker

.PHONY: test-net-lifetime
test-net-lifetime: build/tests/net-lifetime-host$(HOST_EXE)
	@for mode in close pending inherited backlog abort deadline fin-failure simultaneous future-ack wrap-ack syn-ack stale-hold stale-io reuse stale-wait rst-window rst-connect receive-window receive-duplicate terminal-error terminal-eof timewait-pressure repeat-syn allocation-outbound allocation-inbound allocation-backlog partial-ack partial-fin partial-window overlap-wrap window-order window-overlap window-handshake persist-reopen persist-responsive persist-data persist-silent persist-close ipv4-fragments packet-bounds option-invalid option-valid mss-passive mss-active mss-default mss-syn-wire; do $< $$mode || exit $$?; done
build/tests/net-lifetime-host$(HOST_EXE): tools/test_net_lifetime.c kernel/src/net.c $(KERNEL_HEADERS) tools/net_bounded_legacy_stubs.c
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -ffunction-sections -fdata-sections -I shared/include -I kernel/include $< tools/net_bounded_legacy_stubs.c -Wl,--gc-sections -o $@
test-core: test-net-lifetime

.PHONY: test-syscall-cancel
test-syscall-cancel: build/tests/syscall-cancel-host$(HOST_EXE)
	$<
build/tests/syscall-cancel-host$(HOST_EXE): tools/test_syscall_cancel.c kernel/src/arch/x86_64/idt.c kernel/src/arch/x86_64/isr_frame.h kernel/src/arch/x86_64/descriptor_tables.h kernel/src/arch/x86_64/irq.h $(KERNEL_HEADERS) $(LIMINE_PROTOCOL_DIR)/.ready
	mkdir -p build/tests
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -ffunction-sections -fdata-sections -I shared/include -I kernel/include -I $(LIMINE_PROTOCOL_DIR)/include $< -Wl,--gc-sections -o $@
test-core: test-syscall-cancel

.PHONY: test-reserved-append
test-reserved-append: build/tests/reserved-append-syscall-host$(HOST_EXE) build/tests/reserved-append-scheduler-host$(HOST_EXE) build/tests/reserved-append-syscall-experimental-host$(HOST_EXE) build/tests/reserved-append-syscall-public-host$(HOST_EXE) $(LIMINE_PROTOCOL_DIR)/.ready
	build/tests/reserved-append-syscall-host$(HOST_EXE)
	build/tests/reserved-append-scheduler-host$(HOST_EXE)
	build/tests/reserved-append-syscall-experimental-host$(HOST_EXE)
	build/tests/reserved-append-syscall-public-host$(HOST_EXE)
	CC="$(HOST_CC)" $(PYTHON) tools/test_reserved_append.py --limine-include $(LIMINE_PROTOCOL_DIR)/include
build/tests/reserved-append-syscall-host$(HOST_EXE): tools/test_reserved_append_syscall.c kernel/src/arch/x86_64/syscall.c kernel/src/arch/x86_64/signal_io_backend.inc $(KERNEL_HEADERS) $(LIMINE_PROTOCOL_DIR)/.ready
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -ffunction-sections -fdata-sections -I shared/include -I kernel/include -I $(LIMINE_PROTOCOL_DIR)/include $< -Wl,--gc-sections -o $@
build/tests/reserved-append-scheduler-host$(HOST_EXE): tools/test_reserved_append_scheduler.c tools/test_io_scheduler.c kernel/src/scheduler.c $(KERNEL_HEADERS) $(LIMINE_PROTOCOL_DIR)/.ready
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -ffunction-sections -fdata-sections -I shared/include -I kernel/include -I $(LIMINE_PROTOCOL_DIR)/include $< -Wl,--gc-sections -o $@
build/tests/reserved-append-syscall-experimental-host$(HOST_EXE): tools/test_reserved_append_syscall.c kernel/src/arch/x86_64/syscall.c kernel/src/arch/x86_64/signal_io_backend.inc $(KERNEL_HEADERS) $(LIMINE_PROTOCOL_DIR)/.ready
	@mkdir -p $(@D)
	$(HOST_CC) -DSRVROS_SIGNAL_EXPERIMENTAL_INFO -DSRVROS_SIGNAL_PUBLIC_GUEST_TEST -std=c11 -O2 -Wall -Wextra -Werror -ffunction-sections -fdata-sections -I shared/include -I kernel/include -I $(LIMINE_PROTOCOL_DIR)/include $< -Wl,--gc-sections -o $@
build/tests/reserved-append-syscall-public-host$(HOST_EXE): tools/test_reserved_append_syscall.c kernel/src/arch/x86_64/syscall.c kernel/src/arch/x86_64/signal_io_backend.inc $(KERNEL_HEADERS) $(LIMINE_PROTOCOL_DIR)/.ready
	@mkdir -p $(@D)
	$(HOST_CC) -DSRVROS_SIGNAL_PUBLIC_GUEST_TEST -std=c11 -O2 -Wall -Wextra -Werror -ffunction-sections -fdata-sections -I shared/include -I kernel/include -I $(LIMINE_PROTOCOL_DIR)/include $< -Wl,--gc-sections -o $@
test-core: test-reserved-append

.PHONY: test-append-wait
test-append-wait:
	$(PYTHON) tools/test_append_wait.py
test-core: test-append-wait

.PHONY: test-commit-wait
test-commit-wait: build/tests/commit-wait-host$(HOST_EXE)
	$(PYTHON) tools/test_commit_wait.py --binary build/tests/commit-wait-host$(HOST_EXE)
	$(PYTHON) tools/test_commit_command.py --binary build/tests/commit-wait-host$(HOST_EXE)
build/tests/commit-wait-host$(HOST_EXE): tools/test_commit_wait.c tools/test_workspace_sync_content_wire.c tools/test_workspace_sync_content_wire.h kernel/src/sync_timing.c kernel/src/commit_wait_timing.inc kernel/src/workspace_log.c $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -ffunction-sections -fdata-sections -I kernel/include -I shared/include tools/test_commit_wait.c tools/test_workspace_sync_content_wire.c -Wl,--gc-sections -o $@
build/tests/sync-timing-host$(HOST_EXE) build/tests/workspace-sync-content-wire$(HOST_EXE) build/tests/workspace-sync-gate-wire$(HOST_EXE) build/tests/io-sync-gate-host$(HOST_EXE): kernel/src/commit_wait_timing.inc
test-core: test-commit-wait

.PHONY: test-sync-commit-boundary
test-sync-commit-boundary: $(LIMINE_PROTOCOL_DIR)/.ready
	CC="$(HOST_CC)" $(PYTHON) tools/test_sync_commit_boundary.py --limine-include $(LIMINE_PROTOCOL_DIR)/include
test-core: test-sync-commit-boundary

.PHONY: test-populated-save test-exfat-metadata-tail
test-populated-save: $(LIMINE_PROTOCOL_DIR)/.ready
	CC="$(HOST_CC)" $(PYTHON) tools/test_populated_save.py --limine-include $(LIMINE_PROTOCOL_DIR)/include
test-exfat-metadata-tail:
	CC="$(HOST_CC)" $(PYTHON) tools/test_exfat_metadata_tail.py
test-core: test-populated-save test-exfat-metadata-tail

.PHONY: test-syscall-io
test-syscall-io: build/tests/syscall-io-host$(HOST_EXE)
	$<
build/tests/syscall-io-host$(HOST_EXE): tools/test_syscall_io.c kernel/src/arch/x86_64/syscall.c $(KERNEL_HEADERS) $(LIMINE_PROTOCOL_DIR)/.ready
	mkdir -p build/tests
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -ffunction-sections -fdata-sections -I shared/include -I kernel/include -I $(LIMINE_PROTOCOL_DIR)/include $< -Wl,--gc-sections -o $@
test-core: test-syscall-io

.PHONY: storage-service-smoke
storage-service-smoke: $(IMAGE) $(EXFAT_IMAGE) test-core
	$(PYTHON) tools/storage_service_smoke.py --qemu $(QEMU) --boot-wait $(SMOKE_BOOT_WAIT)

.PHONY: test-fpu
test-fpu: build/tests/fpu-host$(HOST_EXE)
	$<
build/tests/fpu-host$(HOST_EXE): tools/test_fpu.c kernel/src/arch/x86_64/fpu.c kernel/src/arch/x86_64/fpu_test_state.h $(KERNEL_HEADERS)
	mkdir -p build/tests
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -mno-sse -mno-sse2 -ffunction-sections -fdata-sections -I shared/include -I kernel/include -I $(LIMINE_PROTOCOL_DIR)/include $< -Wl,--gc-sections -o $@
test-core: test-fpu

.PHONY: test-signal-context
test-signal-context: build/tests/signal-context-host$(HOST_EXE)
	$<
build/tests/signal-context-host$(HOST_EXE): tools/test_signal_context.c kernel/src/arch/x86_64/signal_context.c kernel/src/arch/x86_64/signal_context.h kernel/src/arch/x86_64/isr_frame.h shared/include/srvros/signal_abi.h
	mkdir -p build/tests
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -I shared/include tools/test_signal_context.c kernel/src/arch/x86_64/signal_context.c -o $@
build/kernel/src/arch/x86_64/signal_context.c.o: kernel/src/arch/x86_64/signal_context.h kernel/src/arch/x86_64/isr_frame.h
build/kernel/src/arch/x86_64/fpu.c.o build/kernel/src/arch/x86_64/isr.S.o: kernel/src/arch/x86_64/fpu_trap.h kernel/src/arch/x86_64/isr_frame.h
test-core: test-signal-context

.PHONY: test-pmm interrupt-smoke
test-pmm: build/tests/pmm-host$(HOST_EXE)
	$<
build/tests/pmm-host$(HOST_EXE): tools/test_pmm.c kernel/src/memory/pmm.c $(KERNEL_HEADERS) $(LIMINE_PROTOCOL_DIR)/.ready
	mkdir -p build/tests
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -ffunction-sections -fdata-sections -I shared/include -I kernel/include -I $(LIMINE_PROTOCOL_DIR)/include $< -Wl,--gc-sections -o $@
test-core: test-pro112-cache
.PHONY: test-pro112-cache
test-pro112-cache: build/tests/pro112-cache$(HOST_EXE)
	$< > build/tests/pro112-cache-refusal.log
	python3 tools/test_pro112_cache.py
build/tests/pro112-cache$(HOST_EXE): tools/test_haswell_cache_adapter.c kernel/diagnostics/haswell_firmware_adapter.c kernel/diagnostics/haswell_cache_walk.c kernel/diagnostics/haswell_firmware_core.c kernel/src/x86_cache.c kernel/diagnostics/haswell_cache_context.inc $(KERNEL_HEADERS) $(LIMINE_PROTOCOL_DIR)/.ready kernel/diagnostics/haswell_observer_profile.h
	@mkdir -p $(@D)
	$(HOST_CC) -DSRVROS_HCC_HOST_TEST -DSRVROS_PRO112_CACHE -DSRVROS_PRO112_DISPLAY -std=c11 -O2 -Wall -Wextra -Werror -I kernel/include -I $(LIMINE_PROTOCOL_DIR)/include $(filter %.c,$^) -o $@
test-core: test-pro112-firmware
.PHONY: test-pro112-firmware
test-pro112-firmware: build/tests/pro112-firmware$(HOST_EXE)
	$< > build/tests/pro112-firmware.log
	python3 tools/test_pro112_binding.py
build/tests/pro112-firmware$(HOST_EXE): tools/test_haswell_firmware_adapter.c kernel/diagnostics/haswell_firmware_adapter.c kernel/diagnostics/haswell_firmware_core.c $(KERNEL_HEADERS) $(LIMINE_PROTOCOL_DIR)/.ready kernel/diagnostics/haswell_observer_profile.h
	@mkdir -p $(@D)
	$(HOST_CC) -DSRVROS_PRO112_DISPLAY -std=c11 -O2 -Wall -Wextra -Werror -I kernel/include -I $(LIMINE_PROTOCOL_DIR)/include $(filter %.c,$^) -o $@
test-core: test-pro112-shadow
.PHONY: test-pro112-shadow
test-pro112-shadow: build/tests/pro112-shadow$(HOST_EXE)
	$<
build/tests/pro112-shadow$(HOST_EXE): tools/test_pro112_shadow.c kernel/diagnostics/pro112_shadow.c kernel/src/display_present.c kernel/src/display_access.c kernel/src/drivers/pro112_surface.c $(KERNEL_HEADERS) $(LIMINE_PROTOCOL_DIR)/.ready
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -I shared/include -I kernel/include -I $(LIMINE_PROTOCOL_DIR)/include $< kernel/src/display_access.c kernel/src/drivers/pro112_surface.c -o $@
test-core: test-pro112-reserve
.PHONY: test-pro112-reserve
test-pro112-reserve: build/tests/pro112-reserve$(HOST_EXE)
	$<
build/tests/pro112-reserve$(HOST_EXE): tools/test_pmm.c tools/test_pro112_reserve.inc kernel/src/memory/pmm.c kernel/diagnostics/pro112_reserve.inc kernel/diagnostics/pro112_pattern.inc $(KERNEL_HEADERS) $(LIMINE_PROTOCOL_DIR)/.ready kernel/diagnostics/pro112_layout.h
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -DSRVROS_PRO112_DISPLAY -I shared/include -I kernel/include -I $(LIMINE_PROTOCOL_DIR)/include $< -o $@
test-core: test-pmm

.PHONY: test-initramfs test-vmm-user-range
test-initramfs: build/tests/initramfs-host$(HOST_EXE)
	$<
build/tests/initramfs-host$(HOST_EXE): tools/test_initramfs.c kernel/src/initramfs.c $(KERNEL_HEADERS)
	mkdir -p build/tests
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -I kernel/include $< kernel/src/initramfs.c -o $@
test-vmm-user-range: build/tests/vmm-user-range-host$(HOST_EXE)
	$<
build/tests/vmm-user-range-host$(HOST_EXE): tools/test_vmm_user_range.c kernel/src/memory/vmm.c $(KERNEL_HEADERS) $(LIMINE_PROTOCOL_DIR)/.ready
	mkdir -p build/tests
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -ffunction-sections -fdata-sections -I kernel/include -I $(LIMINE_PROTOCOL_DIR)/include $< -Wl,--gc-sections -o $@
test-core: test-initramfs test-vmm-user-range

.PHONY: test-vmm-prepare
test-vmm-prepare: build/tests/vmm-prepare-host$(HOST_EXE)
	$<
build/tests/vmm-prepare-host$(HOST_EXE): tools/test_vmm_prepare.c kernel/src/memory/vmm.c $(KERNEL_HEADERS) $(LIMINE_PROTOCOL_DIR)/.ready
	mkdir -p build/tests
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -I shared/include -I kernel/include -I $(LIMINE_PROTOCOL_DIR)/include $< -o $@
test-core: test-vmm-prepare

.PHONY: test-user-fault test-process-fault
test-user-fault: build/tests/user-fault-host$(HOST_EXE)
	$<
build/tests/user-fault-host$(HOST_EXE): tools/test_user_fault.c kernel/src/arch/x86_64/idt.c $(KERNEL_HEADERS) $(LIMINE_PROTOCOL_DIR)/.ready
	mkdir -p build/tests
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -ffunction-sections -fdata-sections -I kernel/include -I shared/include -I $(LIMINE_PROTOCOL_DIR)/include $< -Wl,--gc-sections -o $@
test-process-fault: build/tests/process-fault-host$(HOST_EXE)
	$<
build/tests/process-fault-host$(HOST_EXE): tools/test_process_fault.c kernel/src/process.c $(KERNEL_HEADERS) $(LIMINE_PROTOCOL_DIR)/.ready
	mkdir -p build/tests
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -ffunction-sections -fdata-sections -I kernel/include -I shared/include -I $(LIMINE_PROTOCOL_DIR)/include $< -Wl,--gc-sections -o $@
test-core: test-user-fault test-process-fault

.PHONY: test-syscall-user-copy
test-syscall-user-copy: build/tests/syscall-user-copy-host$(HOST_EXE)
	$<
build/tests/syscall-user-copy-host$(HOST_EXE): tools/test_syscall_user_copy.c kernel/src/arch/x86_64/syscall.c $(KERNEL_HEADERS) $(LIMINE_PROTOCOL_DIR)/.ready
	mkdir -p build/tests
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -ffunction-sections -fdata-sections -I kernel/include -I shared/include -I $(LIMINE_PROTOCOL_DIR)/include $< -Wl,--gc-sections -o $@
test-core: test-syscall-user-copy
interrupt-smoke: $(IMAGE) $(EXFAT_IMAGE) test-core
	$(PYTHON) tools/interrupt_smoke.py --qemu $(QEMU) --boot-wait $(SMOKE_BOOT_WAIT)

.PHONY: usb-hotplug-smoke
usb-hotplug-smoke: all
	$(PYTHON) tools/usb_hotplug_smoke.py --qemu $(QEMU) --surprise
	$(PYTHON) tools/usb_hotplug_smoke.py --qemu $(QEMU) --hub --cycles 2
	$(PYTHON) tools/usb_hotplug_smoke.py --qemu $(QEMU) --desktop

.PHONY: test-usb-storage usb-storage-smoke
test-usb-storage: build/tests/usb-storage-host$(HOST_EXE)
	$<
build/tests/usb-storage-host$(HOST_EXE): tools/test_usb_storage.c tools/test_usb_content.inc kernel/src/drivers/usb_storage.c $(KERNEL_HEADERS)
	mkdir -p build/tests
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -I shared/include -I kernel/include $< -o $@
test-core: test-usb-storage
usb-storage-smoke: $(IMAGE) test-core
	$(PYTHON) tools/usb_storage_smoke.py --qemu $(QEMU)

.PHONY: test-autotest hardware-test-smoke
test-autotest: build/tests/autotest-host$(HOST_EXE)
	$<
build/tests/autotest-host$(HOST_EXE): tools/test_autotest.c kernel/src/autotest.c kernel/src/arch/x86_64/reboot.c $(KERNEL_HEADERS) $(LIMINE_PROTOCOL_DIR)/.ready
	mkdir -p build/tests
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -ffunction-sections -fdata-sections -I shared/include -I kernel/include -I $(LIMINE_PROTOCOL_DIR)/include $< -Wl,--gc-sections -o $@
test-core: test-autotest
hardware-test-smoke: $(IMAGE) test-core
	$(PYTHON) -m unittest discover -s tools -p 'test_hardware*.py'
	$(PYTHON) tools/hardware_test_smoke.py --qemu $(QEMU)

.PHONY: test-linux-inventory
test-linux-inventory:
	$(PYTHON) -m unittest discover -s tools -p 'test_capture_*.py'
test-core: test-linux-inventory

.PHONY: check-docs
check-docs:
	$(PYTHON) tools/check_docs.py

.PHONY: test-portable-profiles
test-portable-profiles:
	@mkdir -p build/tests
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -idirafter userspace/lib/include -I shared/include tools/test_profile_paths.c -o build/tests/profile-paths-host$(HOST_EXE)
	build/tests/profile-paths-host$(HOST_EXE)
	$(PYTHON) -m unittest discover -s tools -p test_profile_bundle.py -v

.PHONY: test-exfat-entries
test-exfat-entries: build/tests/exfat-entries-host$(HOST_EXE)
	$<
build/tests/exfat-entries-host$(HOST_EXE): tools/test_exfat_entries.c kernel/src/fs/exfat.c kernel/src/fs/sidecar_audit.inc kernel/src/fs/exfat_stream.inc $(KERNEL_HEADERS)
	mkdir -p build/tests
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -ffunction-sections -fdata-sections -I shared/include -I kernel/include -I $(LIMINE_PROTOCOL_DIR)/include $< -Wl,--gc-sections -o $@
test-core: test-exfat-entries

.PHONY: test-exfat-hardening
.PHONY: test-workspace-image
build/tests/workspace-image-host$(HOST_EXE): tools/workspace_image_host.c kernel/src/workspace_image.c kernel/src/block_claim.c kernel/src/fs/exfat.c $(FS_CORE) $(FS_HEADERS) kernel/src/fs/sidecar_audit.inc kernel/src/fs/exfat_stream.inc kernel/src/vfs.c $(KERNEL_HEADERS)
	mkdir -p build/tests
	$(HOST_CC) -DSRVROS_EXFAT_HOST_TEST -std=c11 -O2 -Wall -Wextra -Werror -ffunction-sections -fdata-sections -I shared/include -I kernel/include tools/workspace_image_host.c kernel/src/fs/exfat.c $(FS_CORE) kernel/src/vfs.c -Wl,--gc-sections -o $@
test-workspace-image: build/tests/workspace-image-host$(HOST_EXE) build/tests/exfat-driver$(HOST_EXE)
	$(PYTHON) tools/test_workspace_image.py

build/tests/exfat-driver$(HOST_EXE): tools/exfat_host_driver.c kernel/src/fs/exfat.c $(FS_CORE) $(FS_HEADERS) kernel/src/fs/sidecar_audit.inc kernel/src/fs/exfat_stream.inc kernel/src/block_claim.c kernel/src/vfs.c kernel/src/autotest_storage.c $(KERNEL_HEADERS)
	mkdir -p build/tests
	$(HOST_CC) -DSRVROS_EXFAT_HOST_TEST -std=c11 -O2 -Wall -Wextra -Werror -ffunction-sections -fdata-sections -I shared/include -I kernel/include tools/exfat_host_driver.c kernel/src/fs/exfat.c $(FS_CORE) kernel/src/vfs.c kernel/src/autotest_storage.c -Wl,--gc-sections -o $@
test-exfat-hardening: build/tests/exfat-driver$(HOST_EXE)
	$(PYTHON) tools/exfat_hardening_test.py

.PHONY: test-exfat-crash
test-exfat-crash: build/tests/exfat-driver$(HOST_EXE)
	$(PYTHON) tools/test_exfat_crash.py --driver $<
test-core: test-exfat-crash

.PHONY: test-exfat-growth
test-exfat-growth: build/tests/exfat-driver$(HOST_EXE)
	$(PYTHON) tools/test_exfat_crash.py --driver $< --growth --output build/review/allocation-growth/crash
test-core: test-exfat-growth

.PHONY: test-process-writeback
test-process-writeback: $(LIMINE_PROTOCOL_DIR)/.ready
	$(PYTHON) tools/test_exfat_import.py --process --limine-include $(LIMINE_PROTOCOL_DIR)/include --output build/review/writeback-retry/integration
test-core: test-process-writeback

.PHONY: test-exfat-retirement
test-exfat-retirement: build/tests/exfat-driver$(HOST_EXE)
	$(PYTHON) tools/test_exfat_crash.py --driver $< --retirement --output build/review/retirement-sidecar/crash
test-core: test-exfat-retirement

.PHONY: test-exfat-boot
test-exfat-boot: build/tests/exfat-driver$(HOST_EXE)
	$(PYTHON) tools/test_exfat_boot.py --driver $<
test-core: test-exfat-boot

.PHONY: test-exfat-scale
test-exfat-scale: build/tests/exfat-driver$(HOST_EXE)
	$(PYTHON) tools/exfat_scale_test.py

.PHONY: test-workspace
test-workspace: build/tests/workspace-host$(HOST_EXE) build/tests/sync-command-host$(HOST_EXE)
	build/tests/workspace-host$(HOST_EXE)
	build/tests/sync-command-host$(HOST_EXE)
build/tests/workspace-host$(HOST_EXE): tools/test_workspace.c kernel/src/workspace.c kernel/src/block_claim.c $(KERNEL_HEADERS)
	mkdir -p build/tests
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -I shared/include -I kernel/include $< -o $@
build/tests/sync-command-host$(HOST_EXE): tools/test_sync_command.c userspace/posixutils/posixutils.c $(USER_SYSROOT_HEADERS) userspace/widgets/include/srvros/desk_render.h
	mkdir -p build/tests
	$(HOST_CC) -D_DEFAULT_SOURCE -D_POSIX_C_SOURCE=200809L -std=c11 -O2 -Wall -Wextra -Werror -ffunction-sections -fdata-sections -I shared/include -idirafter userspace/lib/include $< -Wl,--gc-sections -o $@
test-core: test-workspace

.PHONY: workspace-smoke
workspace-smoke: $(IMAGE) test-core
	$(PYTHON) tools/workspace_smoke.py

.PHONY: test-workspace-io
test-workspace-io: build/tests/history-io-host$(HOST_EXE) build/tests/ed-host$(HOST_EXE)
	build/tests/history-io-host$(HOST_EXE)
	$(PYTHON) tools/test_ed_io.py
build/tests/history-io-host$(HOST_EXE): tools/test_history_io.c ports/srvros/linenoise.c ports/upstream/linenoise/linenoise.h $(USER_SYSROOT_HEADERS) userspace/widgets/include/srvros/desk_render.h
	mkdir -p build/tests
	$(HOST_CC) -D_DEFAULT_SOURCE -std=c11 -O2 -Wall -Wextra -Werror -ffunction-sections -fdata-sections -I shared/include -I ports/upstream/linenoise -idirafter userspace/lib/include $< -Wl,--gc-sections -o $@
build/tests/ed-host$(HOST_EXE): userspace/ed/ed.c
	mkdir -p build/tests
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror $< -o $@
test-core: test-workspace-io

.PHONY: test-process-output
test-process-output: build/tests/process-output-host$(HOST_EXE)
	$<
	$< teardown
build/tests/process-output-host$(HOST_EXE): tools/test_process_output.c tools/test_process_teardown.inc tools/test_process_teardown_fault.c kernel/src/arch/x86_64/idt.c kernel/src/process.c kernel/src/vfs_namespace.c kernel/src/pty.c kernel/src/pty_model.c $(KERNEL_HEADERS) $(LIMINE_PROTOCOL_DIR)/.ready
	mkdir -p build/tests
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -ffunction-sections -fdata-sections -I shared/include -I kernel/include -I $(LIMINE_PROTOCOL_DIR)/include -DSRVROS_PTY_HOST_TEST $< tools/test_process_teardown_fault.c kernel/src/vfs_namespace.c kernel/src/pty.c kernel/src/pty_model.c -Wl,--gc-sections -o $@
test-core: test-process-output

.PHONY: workspace-latency-smoke
workspace-latency-smoke: $(IMAGE) test-core
	$(PYTHON) tools/workspace_latency_smoke.py

# Native desktop foundation; deliberately opt-in, independent of GUI2.
DESKSTUDY_OBJ := build/userspace/deskstudy/deskstudy.c.o build/userspace/deskstudy/scene.c.o
$(USER_DESKSTUDY): $(ZIG) $(USER_CRT0_OBJ) $(DESKSTUDY_OBJ) $(USER_LIB_OBJ) userspace/app.ld
	mkdir -p $(dir $@)
	$(LD) $(USER_APP_LDFLAGS) $(USER_CRT0_OBJ) $(DESKSTUDY_OBJ) $(USER_LIB_OBJ) -o $@
-include $(DESKSTUDY_OBJ:.o=.d)

.PHONY: test-desktop
test-desktop: test-display-profile
.PHONY: test-display-profile
test-display-profile: build/tests/display-profile-host$(HOST_EXE)
	$<
build/tests/display-profile-host$(HOST_EXE): tools/test_display_profile.c kernel/src/display_profile.c kernel/include/srvros/display_profile.h $(LIMINE_PROTOCOL_DIR)/.ready
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -I kernel/include -I $(LIMINE_PROTOCOL_DIR)/include $(filter %.c,$^) -o $@

.PHONY: test-pro81-profile
test-desktop: test-pro81-profile
test-pro81-profile: build/tests/pro81-profile$(HOST_EXE)
	$<
	$(PYTHON) tools/test_pro81_desktop_smoke.py
build/tests/pro81-profile$(HOST_EXE): tools/test_pro81_desktop.c kernel/include/srvros/pro81_desktop.h
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -I kernel/include $< -o $@
.PHONY: test-pro112-display
test-core: test-pro112-display
test-pro112-display: build/tests/pro112-display$(HOST_EXE)
	$<
build/tests/pro112-display$(HOST_EXE): tools/test_pro112_display.c tools/test_pro112_wake.inc kernel/diagnostics/pro112_wake.inc kernel/diagnostics/pro112_wake_recipe.h kernel/diagnostics/haswell_wake_core.h kernel/diagnostics/pro112_route_profile.h kernel/diagnostics/pro112_route.inc kernel/diagnostics/pro112_opregion.inc kernel/src/drivers/intel_gt_firmware.c kernel/diagnostics/pro112_gt.inc kernel/src/drivers/intel_gt_preflight.c kernel/src/drivers/pro112_surface.c kernel/src/intel_boot_claim.c kernel/diagnostics/package_audit_core.c kernel/diagnostics/pro112_display.c kernel/diagnostics/pro112_ggtt.inc kernel/diagnostics/pro112_bind.inc $(KERNEL_HEADERS) $(LIMINE_PROTOCOL_DIR)/.ready kernel/diagnostics/pro112_layout.h
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -I kernel/include -I shared/include -I $(LIMINE_PROTOCOL_DIR)/include $(filter-out kernel/diagnostics/pro112_display.c,$(filter %.c,$^)) -o $@

.PHONY: test-pro112-park
test-pro112-park: build/tests/pro112-park$(HOST_EXE)
	$<
build/tests/pro112-park$(HOST_EXE): tools/test_pro112_park.inc kernel/diagnostics/pro112_park.inc tools/test_pro112_display.c tools/test_pro112_wake.inc kernel/diagnostics/pro112_wake.inc kernel/diagnostics/pro112_wake_recipe.h kernel/diagnostics/haswell_wake_core.h kernel/diagnostics/pro112_route_profile.h kernel/diagnostics/pro112_route.inc kernel/diagnostics/pro112_opregion.inc kernel/src/drivers/intel_gt_firmware.c kernel/diagnostics/pro112_gt.inc kernel/src/drivers/intel_gt_preflight.c kernel/src/drivers/pro112_surface.c kernel/src/intel_boot_claim.c kernel/diagnostics/package_audit_core.c kernel/diagnostics/pro112_display.c kernel/diagnostics/pro112_ggtt.inc kernel/diagnostics/pro112_bind.inc $(KERNEL_HEADERS) $(LIMINE_PROTOCOL_DIR)/.ready kernel/diagnostics/pro112_layout.h
	@mkdir -p $(@D)
	$(HOST_CC) -DSRVROS_PRO112_PARK_ONCE -std=c11 -O2 -Wall -Wextra -Werror -I kernel/include -I shared/include -I $(LIMINE_PROTOCOL_DIR)/include $(filter-out kernel/diagnostics/pro112_display.c,$(filter %.c,$^)) -o $@

PRO112_TRACE_FLAGS = $(if $(findstring pro112-interactive,$@),-DSRVROS_PRO112_INTERACTIVE -DSRVROS_PRO112_LIVE -DSRVROS_PRO112_BROKER -DSRVROS_PRO112_IMMEDIATE) $(if $(findstring pro112-apps,$@),-DSRVROS_PRO112_APPS -DSRVROS_PRO112_LIVE -DSRVROS_PRO112_BROKER -DSRVROS_PRO112_IMMEDIATE) $(if $(findstring pro112-forced,$@),-DSRVROS_PRO112_FORCED -DSRVROS_PRO112_LIVE -DSRVROS_PRO112_BROKER -DSRVROS_PRO112_IMMEDIATE) $(if $(findstring pro112-live,$@),-DSRVROS_PRO112_LIVE -DSRVROS_PRO112_BROKER -DSRVROS_PRO112_IMMEDIATE) $(if $(findstring pro112-present,$@),-DSRVROS_PRO112_PRESENT -DSRVROS_PRO112_BROKER -DSRVROS_PRO112_IMMEDIATE) $(if $(findstring pro112-immediate,$@),-DSRVROS_PRO112_IMMEDIATE) $(if $(findstring pro112-composite,$@),-DSRVROS_PRO112_IMMEDIATE -DSRVROS_PRO112_COMPOSITE)
.PHONY: test-pro112-composite
test-pro112-composite: build/tests/pro112-composite$(HOST_EXE) build/tests/pro112-composite-pin$(HOST_EXE)
	build/tests/pro112-composite-pin$(HOST_EXE)
	$<
.PHONY: test-pro112-immediate
.PHONY: test-pro112-startup
test-pro112-immediate: build/tests/pro112-immediate$(HOST_EXE) build/tests/pro112-immediate-pin$(HOST_EXE)
	build/tests/pro112-immediate-pin$(HOST_EXE)
	$<
test-pro112-startup: build/tests/pro112-startup$(HOST_EXE) build/tests/pro112-startup-pin$(HOST_EXE)
	build/tests/pro112-startup-pin$(HOST_EXE)
	$<
build/tests/pro112-interactive$(HOST_EXE) build/tests/pro112-apps$(HOST_EXE) build/tests/pro112-live$(HOST_EXE) build/tests/pro112-present$(HOST_EXE) build/tests/pro112-composite$(HOST_EXE) build/tests/pro112-immediate$(HOST_EXE) build/tests/pro112-startup$(HOST_EXE): tools/test_pro112_park.inc tools/test_pro112_rehearse.inc kernel/diagnostics/pro112_rehearse.inc kernel/diagnostics/pro112_park.inc tools/test_pro112_display.c tools/test_pro112_wake.inc kernel/diagnostics/pro112_wake.inc kernel/diagnostics/pro112_wake_recipe.h kernel/diagnostics/haswell_wake_core.h kernel/diagnostics/pro112_route_profile.h kernel/diagnostics/pro112_route.inc kernel/diagnostics/pro112_opregion.inc kernel/src/drivers/intel_gt_firmware.c kernel/diagnostics/pro112_gt.inc kernel/src/drivers/intel_gt_preflight.c kernel/src/drivers/pro112_surface.c kernel/src/intel_boot_claim.c kernel/diagnostics/package_audit_core.c kernel/diagnostics/pro112_display.c kernel/diagnostics/pro112_ggtt.inc kernel/diagnostics/pro112_bind.inc $(KERNEL_HEADERS) $(LIMINE_PROTOCOL_DIR)/.ready kernel/diagnostics/pro112_startup.inc kernel/diagnostics/pro112_layout.h kernel/diagnostics/pro112_motion.h kernel/diagnostics/pro112_motion.inc kernel/diagnostics/pro112_flip.inc tools/test_pro112_flip.inc
	@mkdir -p $(@D)
	$(HOST_CC) -DSRVROS_PRO112_PARK_ONCE -DSRVROS_PRO112_REHEARSE -DSRVROS_PRO112_DUAL -DSRVROS_PRO112_FLIP -DSRVROS_PRO112_MOTION -DSRVROS_PRO112_STARTUP $(PRO112_TRACE_FLAGS) -DSRVROS_AIR61_REGISTER_SAMPLE -std=c11 -O2 -Wall -Wextra -Werror -I kernel/include -I shared/include -I $(LIMINE_PROTOCOL_DIR)/include $(filter-out kernel/diagnostics/pro112_display.c,$(filter %.c,$^)) -o $@

build/tests/pro112-composite-pin$(HOST_EXE) build/tests/pro112-immediate-pin$(HOST_EXE) build/tests/pro112-startup-pin$(HOST_EXE): tools/test_pmm.c tools/test_pro112_reserve.inc kernel/src/memory/pmm.c kernel/diagnostics/pro112_reserve.inc kernel/diagnostics/pro112_pattern.inc $(KERNEL_HEADERS) $(LIMINE_PROTOCOL_DIR)/.ready kernel/diagnostics/pro112_startup.inc kernel/diagnostics/pro112_layout.h kernel/diagnostics/pro112_motion.h kernel/diagnostics/pro112_motion.inc kernel/diagnostics/pro112_flip.inc tools/test_pro112_flip.inc
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -DSRVROS_PRO112_DISPLAY -DSRVROS_PRO112_REHEARSE -DSRVROS_PRO112_DUAL -DSRVROS_PRO112_FLIP -DSRVROS_PRO112_MOTION -DSRVROS_PRO112_STARTUP $(PRO112_TRACE_FLAGS) -I shared/include -I kernel/include -I $(LIMINE_PROTOCOL_DIR)/include $< $(if $(findstring pro112-composite,$@),$(PRO112_SCENE_HOST)) -o $@
.PHONY: test-pro112-motion
test-pro112-motion: build/tests/pro112-motion$(HOST_EXE) build/tests/pro112-motion-pin$(HOST_EXE)
	build/tests/pro112-motion-pin$(HOST_EXE)
	$<
build/tests/pro112-motion$(HOST_EXE): tools/test_pro112_park.inc tools/test_pro112_rehearse.inc kernel/diagnostics/pro112_rehearse.inc kernel/diagnostics/pro112_park.inc tools/test_pro112_display.c tools/test_pro112_wake.inc kernel/diagnostics/pro112_wake.inc kernel/diagnostics/pro112_wake_recipe.h kernel/diagnostics/haswell_wake_core.h kernel/diagnostics/pro112_route_profile.h kernel/diagnostics/pro112_route.inc kernel/diagnostics/pro112_opregion.inc kernel/src/drivers/intel_gt_firmware.c kernel/diagnostics/pro112_gt.inc kernel/src/drivers/intel_gt_preflight.c kernel/src/drivers/pro112_surface.c kernel/src/intel_boot_claim.c kernel/diagnostics/package_audit_core.c kernel/diagnostics/pro112_display.c kernel/diagnostics/pro112_ggtt.inc kernel/diagnostics/pro112_bind.inc $(KERNEL_HEADERS) $(LIMINE_PROTOCOL_DIR)/.ready kernel/diagnostics/pro112_layout.h kernel/diagnostics/pro112_motion.h kernel/diagnostics/pro112_motion.inc kernel/diagnostics/pro112_flip.inc tools/test_pro112_flip.inc
	@mkdir -p $(@D)
	$(HOST_CC) -DSRVROS_PRO112_PARK_ONCE -DSRVROS_PRO112_REHEARSE -DSRVROS_PRO112_DUAL -DSRVROS_PRO112_FLIP -DSRVROS_PRO112_MOTION -DSRVROS_AIR61_REGISTER_SAMPLE -std=c11 -O2 -Wall -Wextra -Werror -I kernel/include -I shared/include -I $(LIMINE_PROTOCOL_DIR)/include $(filter-out kernel/diagnostics/pro112_display.c,$(filter %.c,$^)) -o $@

build/tests/pro112-motion-pin$(HOST_EXE): tools/test_pmm.c tools/test_pro112_reserve.inc kernel/src/memory/pmm.c kernel/diagnostics/pro112_reserve.inc kernel/diagnostics/pro112_pattern.inc $(KERNEL_HEADERS) $(LIMINE_PROTOCOL_DIR)/.ready kernel/diagnostics/pro112_layout.h kernel/diagnostics/pro112_motion.h kernel/diagnostics/pro112_motion.inc kernel/diagnostics/pro112_flip.inc tools/test_pro112_flip.inc
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -DSRVROS_PRO112_DISPLAY -DSRVROS_PRO112_REHEARSE -DSRVROS_PRO112_DUAL -DSRVROS_PRO112_FLIP -DSRVROS_PRO112_MOTION -I shared/include -I kernel/include -I $(LIMINE_PROTOCOL_DIR)/include $< -o $@
.PHONY: test-pro112-dual
test-pro112-dual: build/tests/pro112-dual$(HOST_EXE) build/tests/pro112-dual-pin$(HOST_EXE)
	build/tests/pro112-dual-pin$(HOST_EXE)
	$<
build/tests/pro112-dual$(HOST_EXE): tools/test_pro112_park.inc tools/test_pro112_rehearse.inc kernel/diagnostics/pro112_rehearse.inc kernel/diagnostics/pro112_park.inc tools/test_pro112_display.c tools/test_pro112_wake.inc kernel/diagnostics/pro112_wake.inc kernel/diagnostics/pro112_wake_recipe.h kernel/diagnostics/haswell_wake_core.h kernel/diagnostics/pro112_route_profile.h kernel/diagnostics/pro112_route.inc kernel/diagnostics/pro112_opregion.inc kernel/src/drivers/intel_gt_firmware.c kernel/diagnostics/pro112_gt.inc kernel/src/drivers/intel_gt_preflight.c kernel/src/drivers/pro112_surface.c kernel/src/intel_boot_claim.c kernel/diagnostics/package_audit_core.c kernel/diagnostics/pro112_display.c kernel/diagnostics/pro112_ggtt.inc kernel/diagnostics/pro112_bind.inc $(KERNEL_HEADERS) $(LIMINE_PROTOCOL_DIR)/.ready kernel/diagnostics/pro112_layout.h
	@mkdir -p $(@D)
	$(HOST_CC) -DSRVROS_PRO112_PARK_ONCE -DSRVROS_PRO112_REHEARSE -DSRVROS_PRO112_DUAL -DSRVROS_AIR61_REGISTER_SAMPLE -std=c11 -O2 -Wall -Wextra -Werror -I kernel/include -I shared/include -I $(LIMINE_PROTOCOL_DIR)/include $(filter-out kernel/diagnostics/pro112_display.c,$(filter %.c,$^)) -o $@

build/tests/pro112-dual-pin$(HOST_EXE): tools/test_pmm.c tools/test_pro112_reserve.inc kernel/src/memory/pmm.c kernel/diagnostics/pro112_reserve.inc kernel/diagnostics/pro112_pattern.inc $(KERNEL_HEADERS) $(LIMINE_PROTOCOL_DIR)/.ready kernel/diagnostics/pro112_layout.h
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -DSRVROS_PRO112_DISPLAY -DSRVROS_PRO112_REHEARSE -DSRVROS_PRO112_DUAL -I shared/include -I kernel/include -I $(LIMINE_PROTOCOL_DIR)/include $< -o $@
.PHONY: test-pro112-rehearse
test-pro112-rehearse: build/tests/pro112-rehearse$(HOST_EXE) build/tests/pro112-pin$(HOST_EXE)
	build/tests/pro112-pin$(HOST_EXE)
	$<
build/tests/pro112-rehearse$(HOST_EXE): tools/test_pro112_park.inc tools/test_pro112_rehearse.inc kernel/diagnostics/pro112_rehearse.inc kernel/diagnostics/pro112_park.inc tools/test_pro112_display.c tools/test_pro112_wake.inc kernel/diagnostics/pro112_wake.inc kernel/diagnostics/pro112_wake_recipe.h kernel/diagnostics/haswell_wake_core.h kernel/diagnostics/pro112_route_profile.h kernel/diagnostics/pro112_route.inc kernel/diagnostics/pro112_opregion.inc kernel/src/drivers/intel_gt_firmware.c kernel/diagnostics/pro112_gt.inc kernel/src/drivers/intel_gt_preflight.c kernel/src/drivers/pro112_surface.c kernel/src/intel_boot_claim.c kernel/diagnostics/package_audit_core.c kernel/diagnostics/pro112_display.c kernel/diagnostics/pro112_ggtt.inc kernel/diagnostics/pro112_bind.inc $(KERNEL_HEADERS) $(LIMINE_PROTOCOL_DIR)/.ready kernel/diagnostics/pro112_layout.h
	@mkdir -p $(@D)
	$(HOST_CC) -DSRVROS_PRO112_PARK_ONCE -DSRVROS_PRO112_REHEARSE -DSRVROS_AIR61_REGISTER_SAMPLE -std=c11 -O2 -Wall -Wextra -Werror -I kernel/include -I shared/include -I $(LIMINE_PROTOCOL_DIR)/include $(filter-out kernel/diagnostics/pro112_display.c,$(filter %.c,$^)) -o $@

build/tests/pro112-pin$(HOST_EXE): tools/test_pmm.c tools/test_pro112_reserve.inc kernel/src/memory/pmm.c kernel/diagnostics/pro112_reserve.inc kernel/diagnostics/pro112_pattern.inc $(KERNEL_HEADERS) $(LIMINE_PROTOCOL_DIR)/.ready kernel/diagnostics/pro112_layout.h
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -DSRVROS_PRO112_DISPLAY -DSRVROS_PRO112_REHEARSE -I shared/include -I kernel/include -I $(LIMINE_PROTOCOL_DIR)/include $< -o $@
.PHONY: test-pro112-pair
test-pro112-pair: build/tests/pro112-pair$(HOST_EXE) build/tests/pro112-pair-pmm$(HOST_EXE)
	build/tests/pro112-pair-pmm$(HOST_EXE)
	$<
build/tests/pro112-pair$(HOST_EXE): tools/test_pro112_flip.inc kernel/diagnostics/pro112_flip.inc tools/test_pro112_park.inc tools/test_pro112_rehearse.inc kernel/diagnostics/pro112_rehearse.inc kernel/diagnostics/pro112_park.inc tools/test_pro112_display.c tools/test_pro112_wake.inc kernel/diagnostics/pro112_wake.inc kernel/diagnostics/pro112_wake_recipe.h kernel/diagnostics/haswell_wake_core.h kernel/diagnostics/pro112_route_profile.h kernel/diagnostics/pro112_route.inc kernel/diagnostics/pro112_opregion.inc kernel/src/drivers/intel_gt_firmware.c kernel/diagnostics/pro112_gt.inc kernel/src/drivers/intel_gt_preflight.c kernel/src/drivers/pro112_surface.c kernel/src/intel_boot_claim.c kernel/diagnostics/package_audit_core.c kernel/diagnostics/pro112_display.c kernel/diagnostics/pro112_ggtt.inc kernel/diagnostics/pro112_bind.inc kernel/diagnostics/pro112_layout.h $(KERNEL_HEADERS) $(LIMINE_PROTOCOL_DIR)/.ready
	@mkdir -p $(@D)
	$(HOST_CC) -DSRVROS_PRO112_PAIR -std=c11 -O2 -Wall -Wextra -Werror -I kernel/include -I shared/include -I $(LIMINE_PROTOCOL_DIR)/include $(filter-out kernel/diagnostics/pro112_display.c,$(filter %.c,$^)) -o $@

build/tests/pro112-pair-pmm$(HOST_EXE): tools/test_pmm.c kernel/diagnostics/pro112_card.h tools/test_pro112_reserve.inc kernel/src/memory/pmm.c kernel/diagnostics/pro112_reserve.inc kernel/diagnostics/pro112_pattern.inc kernel/diagnostics/pro112_layout.h $(KERNEL_HEADERS) $(LIMINE_PROTOCOL_DIR)/.ready
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -DSRVROS_PRO112_DISPLAY -DSRVROS_PRO112_PAIR -I shared/include -I kernel/include -I $(LIMINE_PROTOCOL_DIR)/include $< -o $@
.PHONY: test-pro112-flip
test-pro112-flip: build/tests/pro112-flip$(HOST_EXE) build/tests/pro112-card$(HOST_EXE)
	build/tests/pro112-card$(HOST_EXE)
	$<
build/tests/pro112-flip$(HOST_EXE): tools/test_pro112_flip.inc kernel/diagnostics/pro112_flip.inc tools/test_pro112_park.inc tools/test_pro112_rehearse.inc kernel/diagnostics/pro112_rehearse.inc kernel/diagnostics/pro112_park.inc tools/test_pro112_display.c tools/test_pro112_wake.inc kernel/diagnostics/pro112_wake.inc kernel/diagnostics/pro112_wake_recipe.h kernel/diagnostics/haswell_wake_core.h kernel/diagnostics/pro112_route_profile.h kernel/diagnostics/pro112_route.inc kernel/diagnostics/pro112_opregion.inc kernel/src/drivers/intel_gt_firmware.c kernel/diagnostics/pro112_gt.inc kernel/src/drivers/intel_gt_preflight.c kernel/src/drivers/pro112_surface.c kernel/src/intel_boot_claim.c kernel/diagnostics/package_audit_core.c kernel/diagnostics/pro112_display.c kernel/diagnostics/pro112_ggtt.inc kernel/diagnostics/pro112_bind.inc $(KERNEL_HEADERS) $(LIMINE_PROTOCOL_DIR)/.ready kernel/diagnostics/pro112_layout.h
	@mkdir -p $(@D)
	$(HOST_CC) -DSRVROS_PRO112_PARK_ONCE -DSRVROS_PRO112_REHEARSE -DSRVROS_PRO112_FLIP -DSRVROS_AIR61_REGISTER_SAMPLE -std=c11 -O2 -Wall -Wextra -Werror -I kernel/include -I shared/include -I $(LIMINE_PROTOCOL_DIR)/include $(filter-out kernel/diagnostics/pro112_display.c,$(filter %.c,$^)) -o $@

build/tests/pro112-card$(HOST_EXE): tools/test_pmm.c kernel/diagnostics/pro112_card.h tools/test_pro112_reserve.inc kernel/src/memory/pmm.c kernel/diagnostics/pro112_reserve.inc kernel/diagnostics/pro112_pattern.inc $(KERNEL_HEADERS) $(LIMINE_PROTOCOL_DIR)/.ready kernel/diagnostics/pro112_layout.h
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -DSRVROS_PRO112_DISPLAY -DSRVROS_PRO112_REHEARSE -DSRVROS_PRO112_FLIP -I shared/include -I kernel/include -I $(LIMINE_PROTOCOL_DIR)/include $< -o $@
.PHONY: test-pro112-surface
test-core: test-pro112-surface
test-pro112-surface: build/tests/pro112-surface$(HOST_EXE)
	$<
build/tests/pro112-surface$(HOST_EXE): tools/test_pro112_surface.c kernel/src/drivers/pro112_surface.c kernel/include/srvros/pro112_surface.h kernel/include/srvros/pci.h $(LIMINE_PROTOCOL_DIR)/.ready
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -I kernel/include -I $(LIMINE_PROTOCOL_DIR)/include $(filter %.c,$^) -o $@

.PHONY: test-pro81-private
test-desktop: test-pro81-private
PRO81_TESTS := build/tests/pro81-normal$(HOST_EXE) $(addprefix build/tests/,$(addsuffix $(HOST_EXE),$(notdir $(PRO81_DIRS))))
test-pro81-private: $(PRO81_TESTS)
	@set -e; for test in $^; do "$$test"; done
build/tests/pro81-normal$(HOST_EXE): kernel/src/drivers/pro81_resume.inc kernel/src/drivers/backlight.c
build/tests/pro81-normal$(HOST_EXE): PRO81_VARIANT = -DSRVROS_PRO81_NORMAL
build/tests/pro81-normal$(HOST_EXE) build/tests/pro81-motion$(HOST_EXE) build/tests/pro81-desktop$(HOST_EXE): kernel/src/display_present.c kernel/src/drivers/pro81_motion.inc tools/test_pro81_motion.inc
$(PRO81_TESTS): tools/test_pro81_display_probe.c tools/test_pro81_private.inc kernel/src/drivers/pro81_display_probe.c kernel/src/drivers/pro81_display_regs.h kernel/src/drivers/pro81_private.inc kernel/src/drivers/pro81_flip.inc kernel/src/drivers/pro81_wake.inc kernel/src/drivers/pro81_ring.inc kernel/src/drivers/intel_alias_ram.inc kernel/src/intel_boot_claim.c kernel/src/scanout_space.c kernel/src/display_access.c $(KERNEL_HEADERS) $(LIMINE_PROTOCOL_DIR)/.ready
	@mkdir -p $(@D)
	$(HOST_CC) $(PRO81_VARIANT) -std=c11 -O2 -Wall -Wextra -Werror -DSRVROS_PRO81_DISPLAY_HOST_TEST -DSRVROS_SERVICE_WINDOW_HOST_TEST -DSRVROS_PRO81_PRIVATE=$(PRO81_MODE) -I kernel/include -I $(LIMINE_PROTOCOL_DIR)/include $(filter-out kernel/src/intel_boot_claim.c,$(filter %.c,$^)) -o $@

.PHONY: test-pro81-display-probe
test-desktop: test-pro81-display-probe
test-pro81-display-probe: build/tests/pro81-display-probe$(HOST_EXE)
	$<
build/tests/pro81-display-probe$(HOST_EXE): tools/test_pro81_display_probe.c kernel/src/drivers/pro81_display_probe.c kernel/src/drivers/pro81_display_regs.h kernel/src/intel_boot_claim.c $(KERNEL_HEADERS) $(LIMINE_PROTOCOL_DIR)/.ready
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -DSRVROS_PRO81_DISPLAY_HOST_TEST -I kernel/include -I $(LIMINE_PROTOCOL_DIR)/include $(filter-out kernel/src/intel_boot_claim.c,$(filter %.c,$^)) -o $@

.PHONY: test-pro81-s3-display
test-desktop: test-pro81-s3-display
test-pro81-s3-display: build/tests/pro81-s3-display-host$(HOST_EXE)
	$<
build/tests/pro81-s3-display-host$(HOST_EXE): tools/test_pro81_s3_display.c kernel/src/drivers/pro81_s3_display.c kernel/src/drivers/pro81_display_regs.h kernel/include/srvros/pro81_s3_display.h $(LIMINE_PROTOCOL_DIR)/.ready
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -DSRVROS_PRO81_S3_DISPLAY_HOST_TEST -I kernel/include -I $(LIMINE_PROTOCOL_DIR)/include $(filter %.c,$^) -o $@

test-core: test-desktop
test-desktop: build/tests/desktop-host$(HOST_EXE) build/tests/gui-host$(HOST_EXE) build/tests/apple-trackpad-host$(HOST_EXE)
	build/tests/desktop-host$(HOST_EXE)
	build/tests/gui-host$(HOST_EXE)
	build/tests/apple-trackpad-host$(HOST_EXE)
	build/tests/desktop-scene-host$(HOST_EXE)
	build/tests/desktop-overdraw-host$(HOST_EXE)
	build/tests/desktop-session-host$(HOST_EXE)
	build/tests/deskclient-host$(HOST_EXE)
	build/tests/desk-app-host$(HOST_EXE)
	build/tests/calculator-host$(HOST_EXE)
	build/tests/deskfs-host$(HOST_EXE)
	build/tests/file-job-host$(HOST_EXE)
	build/tests/file-pool-host$(HOST_EXE)
	build/tests/clipboard-host$(HOST_EXE)
	build/tests/tool-clipboard-host$(HOST_EXE)
build/tests/desktop-host$(HOST_EXE): tools/test_desktop.c userspace/deskstudy/scene.c userspace/deskstudy/scene.h userspace/widgets/render/desk_render.c userspace/widgets/render/desk_font.c userspace/widgets/include/srvros/desk_render.h userspace/widgets/render/desk_font_2x.inc
	mkdir -p build/tests
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -idirafter userspace/lib/include tools/test_desktop.c userspace/deskstudy/scene.c userspace/widgets/render/desk_render.c userspace/widgets/render/desk_font.c -o $@
build/tests/gui-host$(HOST_EXE): tools/test_gui.c kernel/src/gui.c $(KERNEL_HEADERS)
	mkdir -p build/tests
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -I kernel/include -I shared/include $< -o $@

build/tests/apple-trackpad-host$(HOST_EXE): tools/test_apple_trackpad.c kernel/src/drivers/apple_trackpad.c kernel/include/srvros/apple_trackpad.h
	mkdir -p build/tests
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -I kernel/include tools/test_apple_trackpad.c kernel/src/drivers/apple_trackpad.c -o $@

DESKD_NOTICE_SRC := userspace/deskd/notifications.c userspace/deskd/notification_view.c
DESKD_OBJ := build/userspace/deskd/profile_catalog.c.o build/userspace/deskd/profile_chooser.c.o build/userspace/deskd/notifications.c.o build/userspace/deskd/notification_view.c.o build/userspace/deskd/preferences.c.o build/userspace/deskd/menus.c.o build/userspace/deskd/clipboard.c.o build/userspace/deskd/deskd.c.o build/userspace/deskd/scene.c.o build/userspace/deskd/io_trial.c.o
DESKD_OBJ += build/userspace/deskd/session_supervisor.c.o
DESKCLIENT_OBJ := build/userspace/deskclient/deskclient.c.o
DESK_WIDGETS_INCLUDE := userspace/widgets/include
DESK_WIDGETS_SRC := $(wildcard userspace/widgets/src/*.c)
DESK_WIDGETS_HEADERS := $(wildcard userspace/widgets/include/srvros/*.h)
DESK_WIDGETS_OBJ := $(DESK_WIDGETS_SRC:%.c=build/%.c.o)
DESK_WIDGETS_A := build/userspace/widgets/libdeskwidgets.a
# Host tests share toolkit objects; production keeps its freestanding archive.
HOST_DESK_WIDGETS_OBJ := $(patsubst userspace/widgets/src/%.c,build/tests/widgets/%.o,$(DESK_WIDGETS_SRC))
HOST_DESK_WIDGETS_A := build/tests/widgets/libdeskwidgets.a
$(HOST_DESK_WIDGETS_A): $(HOST_DESK_WIDGETS_OBJ) Makefile
	@mkdir -p $(@D)
	rm -f $@.tmp
	$(HOST_AR) rcs $@.tmp $(HOST_DESK_WIDGETS_OBJ)
	mv $@.tmp $@
build/tests/widgets/%.o: userspace/widgets/src/%.c Makefile
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -ffunction-sections -fdata-sections -idirafter userspace/lib/include -I shared/include -I $(DESK_WIDGETS_INCLUDE) -MMD -MP -c $< -o $@
-include $(HOST_DESK_WIDGETS_OBJ:.o=.d)
.PHONY: widget-library
widget-library: $(DESK_WIDGETS_A)
$(DESKD_OBJ) $(DESKCLIENT_OBJ) $(DESK_WIDGETS_OBJ): USER_CFLAGS += -I $(DESK_WIDGETS_INCLUDE)
$(DESK_WIDGETS_A): $(ZIG) $(DESK_WIDGETS_OBJ)
	$(AR) rcs $@ $(DESK_WIDGETS_OBJ)
-include $(DESK_WIDGETS_OBJ:.o=.d)
build/userspace/deskd/profile_chooser.c.o: USER_CFLAGS += -I ports/upstream/cjson
$(USER_DESKD): $(ZIG) $(USER_CRT0_OBJ) $(DESKD_OBJ) $(DESK_WIDGETS_A) $(CJSON_OBJ) $(USER_LIB_OBJ) userspace/app.ld
	$(LD) $(USER_APP_LDFLAGS) $(USER_CRT0_OBJ) $(DESKD_OBJ) $(DESK_WIDGETS_A) $(CJSON_OBJ) $(USER_LIB_OBJ) -o $@
$(USER_DESKCLIENT): $(ZIG) $(USER_CRT0_OBJ) $(DESKCLIENT_OBJ) $(DESK_WIDGETS_A) $(USER_LIB_OBJ) userspace/app.ld
	$(LD) $(USER_APP_LDFLAGS) $(USER_CRT0_OBJ) $(DESKCLIENT_OBJ) $(DESK_WIDGETS_A) $(USER_LIB_OBJ) -o $@
-include $(DESKD_OBJ:.o=.d) $(DESKCLIENT_OBJ:.o=.d)

test-desktop: build/tests/desktop-scene-host$(HOST_EXE) build/tests/desktop-overdraw-host$(HOST_EXE)
build/tests/desktop-overdraw-host$(HOST_EXE): tools/test_desktop_overdraw.c shared/include/srvros/desktop_protocol.h userspace/deskd/scene.c $(DESKD_NOTICE_SRC) userspace/deskd/scene.h userspace/widgets/render/desk_render.c userspace/widgets/render/desk_font.c $(HOST_DESK_WIDGETS_A) $(DESK_WIDGETS_HEADERS) userspace/deskd/menus.c userspace/widgets/render/desk_font_2x.inc
	mkdir -p build/tests
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -I shared/include -I $(DESK_WIDGETS_INCLUDE) -idirafter userspace/lib/include tools/test_desktop_overdraw.c userspace/deskd/scene.c $(DESKD_NOTICE_SRC) userspace/deskd/menus.c $(HOST_DESK_WIDGETS_A) userspace/widgets/render/desk_render.c userspace/widgets/render/desk_font.c -o $@

build/tests/desktop-scene-host$(HOST_EXE): tools/test_desktop_scene.c shared/include/srvros/desktop_protocol.h userspace/deskd/scene.c $(DESKD_NOTICE_SRC) userspace/deskd/scene.h userspace/widgets/render/desk_render.c userspace/widgets/render/desk_font.c $(HOST_DESK_WIDGETS_A) $(DESK_WIDGETS_HEADERS) userspace/deskd/menus.c userspace/widgets/render/desk_font_2x.inc
	mkdir -p build/tests
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -I shared/include -I $(DESK_WIDGETS_INCLUDE) -idirafter userspace/lib/include tools/test_desktop_scene.c userspace/deskd/scene.c $(DESKD_NOTICE_SRC) userspace/deskd/menus.c $(HOST_DESK_WIDGETS_A) userspace/widgets/render/desk_render.c userspace/widgets/render/desk_font.c -o $@

test-desktop: build/tests/desktop-session-host$(HOST_EXE)
build/tests/desktop-session-host$(HOST_EXE): userspace/deskd/operation_trace.h userspace/deskd/scene.c tools/test_desktop_session.c $(DESKD_NOTICE_SRC) userspace/deskd/notifications.h userspace/deskd/notification_view.h userspace/deskd/preferences.c userspace/deskd/preferences.h userspace/lib/src/desk_preferences.c userspace/deskd/deskd.c userspace/deskd/display_settings.h userspace/deskd/presentation.h userspace/deskd/loop_timing.h userspace/deskd/render_timing.h userspace/deskd/registry.h userspace/deskd/lifecycle_worker.h userspace/deskd/app_launch.h $(APP_BUNDLE_SRC) $(APP_BUNDLE_HEADER) $(APP_STORE_SRC) $(APP_STORE_HEADER) userspace/lib/include/srvros/desk_capture_job.h userspace/playwav/io_stress_volume.h userspace/deskd/battery_trial.h userspace/deskd/io_trial.h shared/include/srvros/perf_sample.h shared/include/srvros/desktop_trial.h userspace/deskd/scene.h shared/include/srvros/desktop_protocol.h userspace/widgets/render/desk_render.c userspace/lib/include/srvros/desk_log.h $(HOST_DESK_WIDGETS_A) $(DESK_WIDGETS_HEADERS) userspace/deskd/menus.c
	mkdir -p build/tests
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -ffunction-sections -fdata-sections -I shared/include -I $(DESK_WIDGETS_INCLUDE) -idirafter userspace/lib/include -D_XOPEN_SOURCE=700 tools/test_desktop_session.c $(APP_BUNDLE_SRC) $(APP_STORE_SRC) userspace/deskd/preferences.c userspace/lib/src/desk_preferences.c userspace/deskd/scene.c $(DESKD_NOTICE_SRC) userspace/deskd/menus.c $(HOST_DESK_WIDGETS_A) userspace/deskd/clipboard.c userspace/widgets/render/desk_render.c userspace/widgets/render/desk_font.c -Wl,--gc-sections -o $@

.PHONY: test-trackpad-capture
.PHONY: test-loop-timing
test-loop-timing:
	$(PYTHON) tools/test_loop_timing.py
test-core: test-loop-timing

test-core: test-trackpad-capture
test-trackpad-capture: build/tests/trackpad-capture-host$(HOST_EXE)
	$<
	$(PYTHON) tools/test_trackpad_capture_smoke.py
build/tests/trackpad-capture-host$(HOST_EXE): tools/test_trackpad_capture.c kernel/src/trackpad_test.c $(KERNEL_HEADERS)
	mkdir -p build/tests
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -ffunction-sections -fdata-sections -I kernel/include -I shared/include $< -Wl,--gc-sections -o $@

.PHONY: test-pointer
test-core: test-pointer
test-pointer: build/tests/trackpad-pointer-host$(HOST_EXE) build/tests/mouse-input-host$(HOST_EXE) build/tests/mouse-position-host$(HOST_EXE)
	build/tests/trackpad-pointer-host$(HOST_EXE)
	build/tests/mouse-input-host$(HOST_EXE)
	build/tests/mouse-position-host$(HOST_EXE)
	build/tests/syscall-mouse-host$(HOST_EXE)

build/tests/trackpad-pointer-host$(HOST_EXE): tools/test_trackpad_pointer.c kernel/src/drivers/trackpad_pointer.c kernel/include/srvros/trackpad_pointer.h kernel/include/srvros/apple_trackpad.h shared/include/srvros/pointer_config.h
	mkdir -p build/tests
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -I kernel/include -I shared/include tools/test_trackpad_pointer.c kernel/src/drivers/trackpad_pointer.c -o $@

build/tests/mouse-input-host$(HOST_EXE): tools/test_mouse_input.c kernel/src/drivers/air61_delivery.h kernel/src/drivers/mouse_input.c kernel/include/srvros/mouse.h shared/include/srvros/mouse_flags.h
	mkdir -p build/tests
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -I shared/include -I kernel/include $< -o $@

build/tests/mouse-position-host$(HOST_EXE): tools/test_mouse_position.c shared/include/srvros/mouse_position.h shared/include/srvros/mouse_flags.h
	mkdir -p build/tests
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -I shared/include $< -o $@

test-pointer: build/tests/syscall-mouse-host$(HOST_EXE)
build/tests/syscall-mouse-host$(HOST_EXE): tools/test_syscall_mouse.c kernel/src/arch/x86_64/syscall.c $(KERNEL_HEADERS) $(LIMINE_PROTOCOL_DIR)/.ready
	mkdir -p build/tests
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -ffunction-sections -fdata-sections -I shared/include -I kernel/include -I $(LIMINE_PROTOCOL_DIR)/include $< -Wl,--gc-sections -o $@

test-desktop: build/tests/deskclient-host$(HOST_EXE)
build/tests/deskclient-host$(HOST_EXE): tools/test_deskclient.c userspace/deskclient/deskclient.c userspace/widgets/render/desk_render.c userspace/widgets/render/desk_font.c shared/include/srvros/desktop_protocol.h userspace/lib/include/srvros/desk_log.h $(HOST_DESK_WIDGETS_A) $(DESK_WIDGETS_HEADERS) userspace/widgets/render/desk_font_2x.inc
	mkdir -p build/tests
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -ffunction-sections -fdata-sections -idirafter userspace/lib/include -I shared/include -I $(DESK_WIDGETS_INCLUDE) $< $(HOST_DESK_WIDGETS_A) userspace/widgets/render/desk_render.c userspace/widgets/render/desk_font.c -Wl,--gc-sections -o $@

.PHONY: test-widgets
test-desktop: test-widgets
test-widgets: build/tests/widgets-host$(HOST_EXE) build/tests/widget-text-host$(HOST_EXE) build/tests/widget-edit-host$(HOST_EXE) build/tests/widget-ui-host$(HOST_EXE)
	build/tests/widgets-host$(HOST_EXE)
	build/tests/widget-text-host$(HOST_EXE)
	build/tests/widget-edit-host$(HOST_EXE)
	build/tests/widget-ui-host$(HOST_EXE)
build/tests/widgets-host$(HOST_EXE): tools/test_widgets.c $(HOST_DESK_WIDGETS_A) $(DESK_WIDGETS_HEADERS) userspace/widgets/render/desk_render.c userspace/widgets/render/desk_font.c userspace/widgets/include/srvros/desk_render.h userspace/widgets/render/desk_font_2x.inc
	mkdir -p build/tests
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -idirafter userspace/lib/include -I shared/include -I $(DESK_WIDGETS_INCLUDE) tools/test_widgets.c $(HOST_DESK_WIDGETS_A) userspace/widgets/render/desk_render.c userspace/widgets/render/desk_font.c -o $@
build/tests/widget-%-host$(HOST_EXE): tools/test_widget_%.c $(HOST_DESK_WIDGETS_A) $(DESK_WIDGETS_HEADERS) userspace/widgets/render/desk_render.c userspace/widgets/render/desk_font.c userspace/widgets/include/srvros/desk_render.h userspace/widgets/render/desk_font_2x.inc
	mkdir -p build/tests
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -idirafter userspace/lib/include -I shared/include -I $(DESK_WIDGETS_INCLUDE) $< $(HOST_DESK_WIDGETS_A) userspace/widgets/render/desk_render.c userspace/widgets/render/desk_font.c -o $@

DESKIO_OBJ := build/userspace/deskio/deskio.c.o
$(USER_DESKIO): $(ZIG) $(USER_CRT0_OBJ) $(DESKIO_OBJ) $(USER_LIB_OBJ) userspace/app.ld
	$(LD) $(USER_APP_LDFLAGS) $(USER_CRT0_OBJ) $(DESKIO_OBJ) $(USER_LIB_OBJ) -o $@
-include $(DESKIO_OBJ:.o=.d)

test-core: test-desktop-io
.PHONY: test-desktop-io
test-desktop-io: build/tests/desktop-io-host$(HOST_EXE) build/tests/desktop-io-state-host$(HOST_EXE)
	build/tests/desktop-io-host$(HOST_EXE)
	build/tests/desktop-io-state-host$(HOST_EXE)
build/tests/desktop-io-host$(HOST_EXE): tools/test_desktop_io.c userspace/deskio/deskio.c shared/include/srvros/desktop_trial.h userspace/lib/include/srvros/trial_file.h
	mkdir -p build/tests
	$(HOST_CC) -D_DEFAULT_SOURCE -std=c11 -O2 -Wall -Wextra -Werror -ffunction-sections -fdata-sections -I shared/include -idirafter userspace/lib/include $< -Wl,--gc-sections -o $@
build/tests/desktop-io-state-host$(HOST_EXE): tools/test_desktop_io_state.c userspace/deskd/io_trial.c userspace/deskd/io_trial.h shared/include/srvros/perf_sample.h shared/include/srvros/desktop_trial.h userspace/lib/include/srvros/desk_log.h
	mkdir -p build/tests
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -ffunction-sections -fdata-sections -I shared/include -idirafter userspace/lib/include $< -Wl,--gc-sections -o $@

# Optional application services live above the pure widget library. Link this
# archive before widgets and libc; generic userspace programs do not depend on it.
DESK_RUNTIME_SRC := $(wildcard userspace/desktop_runtime/*.c)
DESK_RUNTIME_OBJ := $(DESK_RUNTIME_SRC:%.c=build/%.c.o)
DESK_RUNTIME_A := build/userspace/desktop_runtime/libdeskruntime.a
$(DESK_RUNTIME_OBJ): USER_CFLAGS += -I $(DESK_WIDGETS_INCLUDE)
$(DESK_RUNTIME_A): $(ZIG) $(DESK_RUNTIME_OBJ)
	$(AR) rcs $@ $(DESK_RUNTIME_OBJ)
-include $(DESK_RUNTIME_OBJ:.o=.d)

.PHONY: test-desktop-chooser
test-desktop: test-desktop-chooser
test-desktop-chooser: build/tests/desktop-chooser-host$(HOST_EXE)
	$<
build/tests/desktop-chooser-host$(HOST_EXE): tools/test_desktop_chooser.c userspace/desktop_runtime/chooser.c userspace/lib/include/srvros/desk_chooser.h $(HOST_DESK_WIDGETS_A) $(DESK_WIDGETS_HEADERS)
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -I userspace/widgets/include -idirafter userspace/lib/include -I shared/include tools/test_desktop_chooser.c userspace/desktop_runtime/chooser.c $(HOST_DESK_WIDGETS_A) userspace/widgets/render/desk_render.c userspace/widgets/render/desk_font.c -o $@

DESKTOOLS_OBJ := $(patsubst %.c,build/%.c.o,$(wildcard userspace/apps/desktools/*.c))
DESKFS_OBJ := build/userspace/deskfs/deskfs.c.o
$(DESKTOOLS_OBJ): USER_CFLAGS += -I $(DESK_WIDGETS_INCLUDE)
$(USER_DESKTOOLS): $(ZIG) $(USER_CRT0_OBJ) $(DESKTOOLS_OBJ) $(DESK_RUNTIME_A) $(DESK_WIDGETS_A) $(USER_LIB_OBJ) userspace/app.ld
	$(LD) $(USER_APP_LDFLAGS) $(USER_CRT0_OBJ) $(DESKTOOLS_OBJ) $(DESK_RUNTIME_A) $(DESK_WIDGETS_A) $(USER_LIB_OBJ) -o $@
$(USER_DESKFS): $(ZIG) $(USER_CRT0_OBJ) $(DESKFS_OBJ) $(USER_LIB_OBJ) userspace/app.ld
	$(LD) $(USER_APP_LDFLAGS) $(USER_CRT0_OBJ) $(DESKFS_OBJ) $(USER_LIB_OBJ) -o $@
-include $(DESKTOOLS_OBJ:.o=.d) $(DESKFS_OBJ:.o=.d)

CALCULATOR_SRC := $(addprefix userspace/apps/desktools/,calculator.c calculator_programmer.c calculator_convert.c)
CALCULATOR_HEADER := userspace/apps/desktools/calculator.h
test-desktop: build/tests/desk-app-host$(HOST_EXE) build/tests/calculator-host$(HOST_EXE)
build/tests/desk-app-host$(HOST_EXE): userspace/lib/include/srvros/desk_application.h userspace/lib/include/srvros/desk_connection.h userspace/lib/include/srvros/desk_app.h shared/include/srvros/desktop_protocol.h tools/test_desk_app.c userspace/lib/src/desk_app.c userspace/lib/src/desk_preferences.c userspace/widgets/render/desk_render.c userspace/widgets/render/desk_font.c userspace/widgets/render/desk_font_2x.inc
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -idirafter userspace/lib/include -I shared/include $(filter %.c,$^) -o $@
build/tests/calculator-host$(HOST_EXE): tools/test_calculator.c $(CALCULATOR_SRC) $(CALCULATOR_HEADER)
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror $(filter %.c %.a,$^) -lm -o $@

test-desktop: build/tests/deskfs-host$(HOST_EXE)
build/tests/deskfs-host$(HOST_EXE): tools/test_deskfs.c userspace/deskfs/deskfs.c shared/include/srvros/desktop_file.h shared/include/srvros/syscall_numbers.h
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -ffunction-sections -fdata-sections -idirafter userspace/lib/include -I shared/include $< -Wl,--gc-sections -o $@

.PHONY: test-syscall-replace
test-core: test-syscall-replace
test-syscall-replace: build/tests/syscall-replace-host$(HOST_EXE)
	build/tests/syscall-replace-host$(HOST_EXE)
build/tests/syscall-replace-host$(HOST_EXE): tools/test_syscall_replace.c kernel/src/arch/x86_64/syscall.c $(KERNEL_HEADERS) $(LIMINE_PROTOCOL_DIR)/.ready
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -ffunction-sections -fdata-sections -I shared/include -I kernel/include -I $(LIMINE_PROTOCOL_DIR)/include $< -Wl,--gc-sections -o $@

test-desktop: build/tests/file-job-host$(HOST_EXE)
build/tests/file-job-host$(HOST_EXE): tools/test_file_job.c userspace/lib/src/desk_file_job.c userspace/lib/include/srvros/desk_file_job.h shared/include/srvros/desktop_file.h
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -ffunction-sections -fdata-sections -idirafter userspace/lib/include -I shared/include $< -Wl,--gc-sections -o $@

test-desktop: build/tests/file-pool-host$(HOST_EXE)
build/tests/file-pool-host$(HOST_EXE): tools/test_file_pool.c userspace/lib/src/desk_file_job.c userspace/lib/include/srvros/desk_file_job.h shared/include/srvros/desktop_file.h
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -ffunction-sections -fdata-sections -idirafter userspace/lib/include -I shared/include $< -Wl,--gc-sections -o $@

test-desktop: build/tests/clipboard-host$(HOST_EXE)
build/tests/clipboard-host$(HOST_EXE): tools/test_clipboard.c userspace/deskd/clipboard.c userspace/lib/src/desk_clipboard.c userspace/deskd/clipboard.h userspace/lib/include/srvros/desk_clipboard.h shared/include/srvros/desktop_protocol.h
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -idirafter userspace/lib/include -I shared/include tools/test_clipboard.c userspace/deskd/clipboard.c userspace/lib/src/desk_clipboard.c -o $@

test-desktop: build/tests/tool-clipboard-host$(HOST_EXE)
build/tests/tool-clipboard-host$(HOST_EXE): tools/test_tool_clipboard.c userspace/apps/desktools/app.h userspace/apps/desktools/clipboard.c userspace/lib/src/desk_clipboard.c $(HOST_DESK_WIDGETS_A) $(DESK_WIDGETS_HEADERS) userspace/lib/include/srvros/desk_theme_preferences.h
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -idirafter userspace/lib/include -I shared/include -I $(DESK_WIDGETS_INCLUDE) tools/test_tool_clipboard.c userspace/apps/desktools/clipboard.c userspace/lib/src/desk_clipboard.c $(HOST_DESK_WIDGETS_A) userspace/widgets/render/desk_render.c userspace/widgets/render/desk_font.c -o $@

.PHONY: test-posix-poll
test-core: test-posix-poll
test-posix-poll: build/tests/posix-poll-host$(HOST_EXE)
	$<
build/tests/posix-poll-host$(HOST_EXE): tools/test_posix_poll.c tools/legacy_signal_fixture.h userspace/lib/src/posix_poll.c userspace/lib/include/srvros/sys.h shared/include/srvros/syscall_numbers.h userspace/lib/src/signal_runtime.h userspace/lib/src/socket_signal.h shared/include/srvros/signal_abi.h userspace/lib/include/signal.h userspace/lib/include/sys/select.h
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -ffreestanding -O2 -Wall -Wextra -Werror -I userspace/lib/include -I shared/include $< -o $@

.PHONY: test-posix-dir
test-core: test-posix-dir
test-posix-dir: build/tests/posix-dir-host$(HOST_EXE)
	build/tests/posix-dir-host$(HOST_EXE)
build/tests/posix-dir-host$(HOST_EXE): tools/test_posix_dir.c userspace/lib/src/posix_dir.c
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -idirafter userspace/lib/include -I shared/include $< -o $@

.PHONY: test-pty-model
test-core: test-pty-model
test-pty-model: build/tests/pty-model-host$(HOST_EXE)
	build/tests/pty-model-host$(HOST_EXE)
build/tests/pty-model-host$(HOST_EXE): tools/test_pty_model.c kernel/src/pty_model.c kernel/include/srvros/pty_model.h shared/include/srvros/syscall_numbers.h
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -I kernel/include -I shared/include tools/test_pty_model.c kernel/src/pty_model.c -o $@

PTYPROBE_OBJ := build/userspace/ptyprobe/ptyprobe.c.o
$(USER_PTYPROBE): $(ZIG) $(USER_CRT0_OBJ) $(PTYPROBE_OBJ) $(USER_LIB_OBJ) userspace/app.ld
	$(LD) $(USER_APP_LDFLAGS) $(USER_CRT0_OBJ) $(PTYPROBE_OBJ) $(USER_LIB_OBJ) -o $@
-include $(PTYPROBE_OBJ:.o=.d)

.PHONY: test-pty
test-core: test-pty
test-pty: build/tests/pty-host$(HOST_EXE)
	$<
build/tests/pty-host$(HOST_EXE): tools/test_pty.c kernel/src/pty.c kernel/src/pty_model.c kernel/include/srvros/pty.h kernel/include/srvros/pty_model.h
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -DSRVROS_PTY_HOST_TEST -I kernel/include -I shared/include tools/test_pty.c kernel/src/pty.c kernel/src/pty_model.c -o $@

.PHONY: test-terminal
test-widgets: test-terminal
test-terminal: build/tests/terminal-host$(HOST_EXE)
	build/tests/terminal-host$(HOST_EXE)
	build/tests/terminal-view-host$(HOST_EXE)
build/tests/terminal-host$(HOST_EXE): tools/test_terminal.c userspace/widgets/src/terminal.c userspace/widgets/include/srvros/desk_terminal.h
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -I userspace/widgets/include tools/test_terminal.c userspace/widgets/src/terminal.c -o $@

test-terminal: build/tests/terminal-view-host$(HOST_EXE)
build/tests/terminal-view-host$(HOST_EXE): tools/test_terminal_view.c userspace/widgets/src/terminal_view.c userspace/widgets/src/terminal.c userspace/widgets/src/widgets.c userspace/widgets/render/desk_render.c userspace/widgets/render/desk_font.c $(DESK_WIDGETS_HEADERS) userspace/widgets/render/desk_font_2x.inc
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -I userspace/widgets/include -idirafter userspace/lib/include -I shared/include tools/test_terminal_view.c userspace/widgets/src/terminal_view.c userspace/widgets/src/terminal.c userspace/widgets/src/widgets.c userspace/widgets/render/desk_render.c userspace/widgets/render/desk_font.c -o $@

DESKTERM_OBJ := build/userspace/apps/deskterm/deskterm.c.o
$(DESKTERM_OBJ): USER_CFLAGS += -I $(DESK_WIDGETS_INCLUDE)
$(USER_DESKTERM): $(ZIG) $(USER_CRT0_OBJ) $(DESKTERM_OBJ) $(DESK_RUNTIME_A) $(DESK_WIDGETS_A) $(USER_LIB_OBJ) userspace/app.ld
	$(LD) $(USER_APP_LDFLAGS) $(USER_CRT0_OBJ) $(DESKTERM_OBJ) $(DESK_RUNTIME_A) $(DESK_WIDGETS_A) $(USER_LIB_OBJ) -o $@
-include $(DESKTERM_OBJ:.o=.d)

.PHONY: test-conio-terminal
test-core: test-conio-terminal
test-conio-terminal: build/tests/conio-terminal-host$(HOST_EXE)
	$<
build/tests/conio-terminal-host$(HOST_EXE): tools/test_conio_terminal.c userspace/lib/src/conio.c
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -ffunction-sections -fdata-sections -idirafter userspace/lib/include -I shared/include $^ -Wl,--gc-sections -o $@

.PHONY: test-line-terminal
test-core: test-line-terminal
test-line-terminal: build/tests/line-terminal-host$(HOST_EXE)
	$<
build/tests/line-terminal-host$(HOST_EXE): tools/test_line_terminal.c ports/srvros/linenoise.c userspace/widgets/src/terminal.c userspace/widgets/include/srvros/desk_terminal.h
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -ffunction-sections -fdata-sections -I ports/upstream/linenoise -I userspace/widgets/include -idirafter userspace/lib/include -I shared/include $< userspace/widgets/src/terminal.c -Wl,--gc-sections -o $@

.PHONY: test-wait-ownership
test-core: test-wait-ownership
test-wait-ownership: build/tests/wait-ownership-host$(HOST_EXE)
	$<
build/tests/wait-ownership-host$(HOST_EXE): tools/test_wait_ownership.c kernel/src/process.c $(KERNEL_HEADERS) $(LIMINE_PROTOCOL_DIR)/.ready
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -ffunction-sections -fdata-sections -I kernel/include -I shared/include -I $(LIMINE_PROTOCOL_DIR)/include $< -Wl,--gc-sections -o $@

.PHONY: test-menu
test-widgets: test-menu
test-menu: build/tests/menu-host$(HOST_EXE)
	build/tests/menu-host$(HOST_EXE)
	build/tests/menu-transport-host$(HOST_EXE)
build/tests/menu-host$(HOST_EXE): tools/test_menu.c userspace/widgets/src/desk_menu.c userspace/widgets/src/widgets.c userspace/widgets/src/text.c userspace/widgets/render/desk_render.c userspace/widgets/render/desk_font.c $(DESK_WIDGETS_HEADERS) shared/include/srvros/desktop_menu.h userspace/widgets/render/desk_font_2x.inc
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -I userspace/widgets/include -idirafter userspace/lib/include -I shared/include tools/test_menu.c userspace/widgets/src/desk_menu.c userspace/widgets/src/widgets.c userspace/widgets/src/text.c userspace/widgets/render/desk_render.c userspace/widgets/render/desk_font.c -o $@

test-menu: build/tests/menu-transport-host$(HOST_EXE)
build/tests/menu-transport-host$(HOST_EXE): tools/test_menu_transport.c userspace/deskd/menus.c userspace/deskd/menus.h userspace/widgets/src/desk_menu.c userspace/widgets/src/text.c shared/include/srvros/desktop_protocol.h shared/include/srvros/desktop_menu.h
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -ffunction-sections -fdata-sections -I userspace/widgets/include -idirafter userspace/lib/include -I shared/include tools/test_menu_transport.c userspace/deskd/menus.c userspace/widgets/src/desk_menu.c userspace/widgets/src/text.c -Wl,--gc-sections -o $@

.PHONY: test-dialog
test-widgets: test-dialog
test-dialog: build/tests/dialog-host$(HOST_EXE)
	$<
build/tests/dialog-host$(HOST_EXE): tools/test_dialog.c $(HOST_DESK_WIDGETS_A) $(DESK_WIDGETS_HEADERS) userspace/widgets/render/desk_render.c userspace/widgets/render/desk_font.c userspace/widgets/render/desk_font_2x.inc
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -I userspace/widgets/include -idirafter userspace/lib/include -I shared/include tools/test_dialog.c $(HOST_DESK_WIDGETS_A) userspace/widgets/render/desk_render.c userspace/widgets/render/desk_font.c -o $@

.PHONY: test-file-picker
test-widgets: test-file-picker
test-file-picker: build/tests/file-picker-host$(HOST_EXE)
	build/tests/file-picker-host$(HOST_EXE)
	build/tests/tool-picker-host$(HOST_EXE)
build/tests/file-picker-host$(HOST_EXE): tools/test_file_picker.c $(HOST_DESK_WIDGETS_A) $(DESK_WIDGETS_HEADERS) userspace/widgets/render/desk_render.c userspace/widgets/render/desk_font.c userspace/widgets/render/desk_font_2x.inc
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -I userspace/widgets/include -idirafter userspace/lib/include -I shared/include tools/test_file_picker.c $(HOST_DESK_WIDGETS_A) userspace/widgets/render/desk_render.c userspace/widgets/render/desk_font.c -o $@

test-file-picker: build/tests/tool-picker-host$(HOST_EXE)
build/tests/tool-picker-host$(HOST_EXE): userspace/lib/include/srvros/desk_chooser.h tools/test_tool_picker.c userspace/desktop_runtime/chooser.c userspace/apps/desktools/picker.c userspace/apps/desktools/app.h $(HOST_DESK_WIDGETS_A) $(DESK_WIDGETS_HEADERS) userspace/lib/include/srvros/desk_theme_preferences.h
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -ffunction-sections -fdata-sections -I userspace/widgets/include -idirafter userspace/lib/include -I shared/include tools/test_tool_picker.c userspace/desktop_runtime/chooser.c userspace/apps/desktools/picker.c $(HOST_DESK_WIDGETS_A) userspace/widgets/render/desk_render.c userspace/widgets/render/desk_font.c -Wl,--gc-sections -o $@

.PHONY: test-rtc
test-rtc: build/tests/rtc-host$(HOST_EXE)
	$<
build/tests/rtc-host$(HOST_EXE): tools/test_rtc.c kernel/src/arch/x86_64/rtc.c $(KERNEL_HEADERS) $(LIMINE_PROTOCOL_DIR)/.ready
	mkdir -p build/tests
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -ffunction-sections -fdata-sections -I shared/include -I kernel/include -I $(LIMINE_PROTOCOL_DIR)/include $< -Wl,--gc-sections -o $@
test-core: test-rtc

CLOCKPROBE_OBJ := build/userspace/clockprobe/clockprobe.c.o
$(USER_CLOCKPROBE): $(ZIG) $(USER_CRT0_OBJ) $(CLOCKPROBE_OBJ) $(USER_LIB_OBJ) userspace/app.ld
	$(LD) $(USER_APP_LDFLAGS) $(USER_CRT0_OBJ) $(CLOCKPROBE_OBJ) $(USER_LIB_OBJ) -o $@
-include $(CLOCKPROBE_OBJ:.o=.d)

.PHONY: test-check
test-check: build/tests/check-host$(HOST_EXE)
	$<
build/tests/check-host$(HOST_EXE): tools/test_check.c $(HOST_DESK_WIDGETS_A) $(DESK_WIDGETS_HEADERS) userspace/widgets/render/desk_render.c userspace/widgets/render/desk_font.c userspace/widgets/render/desk_font_2x.inc
	mkdir -p build/tests
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -idirafter userspace/lib/include -I shared/include -I userspace/widgets/include tools/test_check.c $(HOST_DESK_WIDGETS_A) userspace/widgets/render/desk_render.c userspace/widgets/render/desk_font.c -o $@
test-widgets: test-check

.PHONY: test-preferences
test-preferences: build/tests/preferences-host$(HOST_EXE) build/tests/preferences-finish-host$(HOST_EXE)
	build/tests/preferences-host$(HOST_EXE)
	build/tests/preferences-finish-host$(HOST_EXE)
build/tests/preferences-host$(HOST_EXE): userspace/lib/include/srvros/profile_preferences.h tools/test_preferences.c userspace/deskd/preferences.c userspace/deskd/preferences.h userspace/lib/src/desk_preferences.c userspace/lib/include/srvros/desk_preferences.h shared/include/srvros/desktop_preferences.h
	mkdir -p build/tests
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -idirafter userspace/lib/include -I shared/include tools/test_preferences.c userspace/deskd/preferences.c userspace/lib/src/desk_preferences.c -o $@
build/tests/preferences-finish-host$(HOST_EXE): tools/test_preferences_finish.c userspace/deskd/preferences.c userspace/deskd/preferences.h userspace/lib/src/desk_preferences.c userspace/lib/include/srvros/profile_preferences.h
	mkdir -p build/tests
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -idirafter userspace/lib/include -I shared/include tools/test_preferences_finish.c userspace/deskd/preferences.c userspace/lib/src/desk_preferences.c -o $@
.PHONY: test-profile-switch
test-profile-switch: test-preferences build/tests/session-supervisor-host$(HOST_EXE)
	build/tests/session-supervisor-host$(HOST_EXE)
build/tests/session-supervisor-host$(HOST_EXE): tools/test_session_supervisor.c userspace/deskd/session_supervisor.c userspace/deskd/session_supervisor.h userspace/lib/include/srvros/sys.h shared/include/srvros/session_scope.h
	mkdir -p build/tests
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -Dchdir=fake_chdir -idirafter userspace/lib/include -I shared/include tools/test_session_supervisor.c userspace/deskd/session_supervisor.c -o $@
test-desktop: test-preferences

.PHONY: test-settings
test-settings: build/tests/settings-host$(HOST_EXE)
	$<
build/tests/settings-host$(HOST_EXE): tools/test_settings.c userspace/apps/desktools/settings.c userspace/apps/desktools/app.h userspace/lib/src/desk_preferences.c $(HOST_DESK_WIDGETS_A) $(DESK_WIDGETS_HEADERS) userspace/lib/include/srvros/desk_theme_preferences.h shared/include/srvros/desktop_wallpaper.h userspace/widgets/render/desk_render.c userspace/widgets/render/desk_font.c
	mkdir -p build/tests
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -idirafter userspace/lib/include -I shared/include -I userspace/widgets/include tools/test_settings.c userspace/lib/src/desk_preferences.c $(HOST_DESK_WIDGETS_A) userspace/widgets/render/desk_render.c userspace/widgets/render/desk_font.c -o $@
test-desktop: test-settings

.PHONY: test-runtime-elf
test-runtime-elf: $(EXFAT_IMAGE)
	$(PYTHON) tools/test_runtime_elf.py

.PHONY: test-vfs-time
test-vfs-time: build/tests/vfs-time-host$(HOST_EXE)
	$<
build/tests/vfs-time-host$(HOST_EXE): tools/test_vfs_time.c kernel/src/vfs.c $(KERNEL_HEADERS)
	mkdir -p build/tests
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -ffunction-sections -fdata-sections -I shared/include -I kernel/include $< -Wl,--gc-sections -o $@
test-core: test-vfs-time

.PHONY: test-table
test-table: build/tests/table-host$(HOST_EXE)
	$<
build/tests/table-host$(HOST_EXE): tools/test_table.c $(HOST_DESK_WIDGETS_A) $(DESK_WIDGETS_HEADERS) userspace/widgets/render/desk_render.c userspace/widgets/render/desk_font.c userspace/widgets/render/desk_font_2x.inc
	mkdir -p build/tests
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -idirafter userspace/lib/include -I shared/include -I userspace/widgets/include tools/test_table.c $(HOST_DESK_WIDGETS_A) userspace/widgets/render/desk_render.c userspace/widgets/render/desk_font.c -o $@
test-widgets: test-table

.PHONY: test-system
test-system: build/tests/system-host$(HOST_EXE)
	$<
build/tests/system-host$(HOST_EXE): tools/test_system.c userspace/apps/desktools/system.c userspace/apps/desktools/app.h kernel/src/wifi_service.c kernel/src/drivers/mt76_selection.c $(HOST_DESK_WIDGETS_A) $(DESK_WIDGETS_HEADERS) userspace/lib/include/srvros/desk_theme_preferences.h
	mkdir -p build/tests
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -idirafter userspace/lib/include -I shared/include -I kernel/include -I userspace/widgets/include tools/test_system.c kernel/src/wifi_service.c kernel/src/drivers/mt76_selection.c $(HOST_DESK_WIDGETS_A) userspace/widgets/render/desk_render.c userspace/widgets/render/desk_font.c -o $@
test-desktop: test-system

.PHONY: test-prompt
test-prompt: build/tests/prompt-host$(HOST_EXE)
	$<
build/tests/prompt-host$(HOST_EXE): tools/test_prompt.c $(HOST_DESK_WIDGETS_A) $(DESK_WIDGETS_HEADERS) userspace/widgets/render/desk_render.c userspace/widgets/render/desk_font.c userspace/widgets/render/desk_font_2x.inc
	mkdir -p build/tests
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -idirafter userspace/lib/include -I shared/include -I userspace/widgets/include tools/test_prompt.c $(HOST_DESK_WIDGETS_A) userspace/widgets/render/desk_render.c userspace/widgets/render/desk_font.c -o $@
test-widgets: test-prompt

.PHONY: test-file-change
test-file-change: build/tests/file-change-host$(HOST_EXE)
	$<
build/tests/file-change-host$(HOST_EXE): tools/test_file_change.c kernel/src/arch/x86_64/syscall.c $(KERNEL_HEADERS) $(LIMINE_PROTOCOL_DIR)/.ready
	mkdir -p build/tests
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -ffunction-sections -fdata-sections -I shared/include -I kernel/include -I $(LIMINE_PROTOCOL_DIR)/include $< -Wl,--gc-sections -o $@
test-core: test-file-change

.PHONY: test-file-verify
test-file-verify: build/tests/file-verify-host$(HOST_EXE)
	$<
build/tests/file-verify-host$(HOST_EXE): tools/test_file_verify.c kernel/src/file_verify.c kernel/src/arch/x86_64/syscall.c shared/include/srvros/file_verify.h kernel/include/srvros/file_verify_kernel.h $(KERNEL_HEADERS) $(LIMINE_PROTOCOL_DIR)/.ready
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -ffunction-sections -fdata-sections -I shared/include -I kernel/include -I $(LIMINE_PROTOCOL_DIR)/include $< kernel/src/file_verify.c -Wl,--gc-sections -o $@
test-core: test-file-verify

.PHONY: test-files
test-files: build/tests/files-host$(HOST_EXE)
	$<
build/tests/files-host$(HOST_EXE): tools/test_files.c $(APP_BUNDLE_HEADER) userspace/apps/desktools/picker.c userspace/desktop_runtime/chooser.c userspace/apps/desktools/files_app.c userspace/apps/desktools/app.h shared/include/srvros/desktop_apps.h $(HOST_DESK_WIDGETS_A) $(DESK_WIDGETS_HEADERS) shared/include/srvros/desktop_file.h shared/include/srvros/sdxc.h userspace/lib/include/srvros/desk_theme_preferences.h
	mkdir -p build/tests
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -idirafter userspace/lib/include -I shared/include -I userspace/widgets/include tools/test_files.c userspace/desktop_runtime/chooser.c $(HOST_DESK_WIDGETS_A) userspace/widgets/render/desk_render.c userspace/widgets/render/desk_font.c -o $@
test-desktop: test-files

.PHONY: test-strftime
test-strftime: build/tests/strftime-host$(HOST_EXE)
	$<
build/tests/strftime-host$(HOST_EXE): tools/test_strftime.c userspace/lib/src/posix_strftime.c
	mkdir -p build/tests
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror $< -o $@
test-core: test-strftime

.PHONY: test-palette
test-palette: build/tests/palette-host$(HOST_EXE)
	$<
build/tests/palette-host$(HOST_EXE): tools/test_palette.c $(HOST_DESK_WIDGETS_A) $(DESK_WIDGETS_HEADERS) userspace/widgets/render/desk_render.c userspace/widgets/render/desk_font.c userspace/widgets/render/desk_font_2x.inc
	mkdir -p build/tests
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -idirafter userspace/lib/include -I shared/include -I userspace/widgets/include tools/test_palette.c $(HOST_DESK_WIDGETS_A) userspace/widgets/render/desk_render.c userspace/widgets/render/desk_font.c -o $@
test-widgets: test-palette

.PHONY: test-search
test-search: build/tests/search-host$(HOST_EXE) build/tests/tool-search-host$(HOST_EXE)
	build/tests/search-host$(HOST_EXE)
	build/tests/tool-search-host$(HOST_EXE)
build/tests/search-host$(HOST_EXE): tools/test_search.c $(HOST_DESK_WIDGETS_A) $(DESK_WIDGETS_HEADERS)
	mkdir -p build/tests
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -idirafter userspace/lib/include -I shared/include -I userspace/widgets/include $< $(HOST_DESK_WIDGETS_A) userspace/widgets/render/desk_render.c userspace/widgets/render/desk_font.c -o $@
build/tests/tool-search-host$(HOST_EXE): tools/test_tool_search.c userspace/apps/desktools/search.c userspace/apps/desktools/app.h $(HOST_DESK_WIDGETS_A) $(DESK_WIDGETS_HEADERS) userspace/lib/include/srvros/desk_theme_preferences.h
	mkdir -p build/tests
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -idirafter userspace/lib/include -I shared/include -I userspace/widgets/include $< $(HOST_DESK_WIDGETS_A) userspace/widgets/render/desk_render.c userspace/widgets/render/desk_font.c -o $@
test-widgets: test-search

.PHONY: test-calendar
test-calendar: build/tests/calendar-host$(HOST_EXE)
	$<
build/tests/calendar-host$(HOST_EXE): tools/test_calendar.c userspace/lib/src/posix_calendar.c shared/include/srvros/calendar.h
	mkdir -p build/tests
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -I shared/include $< -o $@
test-core: test-calendar

.PHONY: test-calendar-widget
test-calendar-widget: build/tests/calendar-widget-host$(HOST_EXE)
	$<
build/tests/calendar-widget-host$(HOST_EXE): tools/test_calendar_widget.c $(HOST_DESK_WIDGETS_A) $(DESK_WIDGETS_HEADERS) shared/include/srvros/calendar.h
	mkdir -p build/tests
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -idirafter userspace/lib/include -I shared/include -I userspace/widgets/include $< $(HOST_DESK_WIDGETS_A) userspace/widgets/render/desk_render.c userspace/widgets/render/desk_font.c -o $@
test-widgets: test-calendar-widget

.PHONY: test-text-history
test-widgets: test-text-history
test-text-history: build/tests/text-history-host$(HOST_EXE)
	$<
build/tests/text-history-host$(HOST_EXE): tools/test_text_history.c userspace/widgets/src/text.c userspace/widgets/include/srvros/desk_text.h
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -I userspace/widgets/include tools/test_text_history.c userspace/widgets/src/text.c -o $@

.PHONY: test-tabs
test-widgets: test-tabs
test-tabs: build/tests/tabs-host$(HOST_EXE)
	$<
build/tests/tabs-host$(HOST_EXE): tools/test_tabs.c $(HOST_DESK_WIDGETS_A) $(DESK_WIDGETS_HEADERS) userspace/widgets/render/desk_render.c userspace/widgets/render/desk_font.c userspace/widgets/render/desk_font_2x.inc
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -idirafter userspace/lib/include -I shared/include -I $(DESK_WIDGETS_INCLUDE) tools/test_tabs.c $(HOST_DESK_WIDGETS_A) userspace/widgets/render/desk_render.c userspace/widgets/render/desk_font.c -o $@

.PHONY: test-posix-math
test-core: test-posix-math
test-posix-math: build/tests/posix-math-host$(HOST_EXE)
	$<
build/tests/posix-math-host$(HOST_EXE): tools/test_posix_math.c userspace/lib/src/posix_math.c userspace/lib/include/math.h
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -fno-builtin -idirafter userspace/lib/include $(filter %.c,$^) -o $@

.PHONY: test-number
test-core: test-number
test-number: build/tests/number-host$(HOST_EXE)
	$<
build/tests/number-host$(HOST_EXE): tools/test_number.c userspace/lib/src/posix_number.c
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror tools/test_number.c -lm -o $@

.PHONY: test-calculator-app
test-desktop: test-calculator-app
test-calculator-app: build/tests/calculator-app-host$(HOST_EXE) build/tests/calculator-host$(HOST_EXE)
	$(word 1,$^)
	$(word 2,$^)
build/tests/calculator-app-host$(HOST_EXE): tools/test_calculator_app.c userspace/apps/desktools/calculator_app.c $(CALCULATOR_SRC) $(CALCULATOR_HEADER) userspace/apps/desktools/app.h $(HOST_DESK_WIDGETS_A) $(DESK_WIDGETS_HEADERS) userspace/lib/include/srvros/desk_theme_preferences.h
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -idirafter userspace/lib/include -I shared/include -I $(DESK_WIDGETS_INCLUDE) tools/test_calculator_app.c $(CALCULATOR_SRC) $(HOST_DESK_WIDGETS_A) userspace/widgets/render/desk_render.c userspace/widgets/render/desk_font.c -lm -o $@

.PHONY: test-image-view
test-widgets: test-image-view
test-image-view: build/tests/image-view-host$(HOST_EXE)
	$<
build/tests/image-view-host$(HOST_EXE): tools/test_image_view.c tools/image_view_reference.h $(HOST_DESK_WIDGETS_A) $(DESK_WIDGETS_HEADERS) userspace/widgets/render/desk_render.c userspace/widgets/render/desk_font.c userspace/widgets/render/desk_font_2x.inc
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -idirafter userspace/lib/include -I shared/include -I $(DESK_WIDGETS_INCLUDE) tools/test_image_view.c $(HOST_DESK_WIDGETS_A) userspace/widgets/render/desk_render.c userspace/widgets/render/desk_font.c -o $@

IMAGEWORKER_OBJ := build/userspace/imageworker/imageworker.c.o build/userspace/imageworker/decode.c.o
$(USER_IMAGEWORKER): $(ZIG) $(USER_CRT0_OBJ) $(IMAGEWORKER_OBJ) $(USER_LIB_OBJ) userspace/app.ld
	$(LD) $(USER_APP_LDFLAGS) $(USER_CRT0_OBJ) $(IMAGEWORKER_OBJ) $(USER_LIB_OBJ) -o $@
-include $(IMAGEWORKER_OBJ:.o=.d)

.PHONY: test-image-decode
test-image-decode: build/tests/image-decode-host$(HOST_EXE)
	build/tests/image-decode-host$(HOST_EXE)
build/tests/image-decode-host$(HOST_EXE): tools/test_image_decode.c userspace/imageworker/decode.c userspace/imageworker/decode.h shared/include/srvros/desktop_image.h shared/include/srvros/image_limits.h ports/upstream/stb/stb_image.h
	@mkdir -p $(@D)
	$(HOST_CC) -D_DEFAULT_SOURCE -std=c11 -O2 -Wall -Wextra -Werror -I shared/include tools/test_image_decode.c userspace/imageworker/decode.c -o $@

.PHONY: test-image-job
test-image-job: build/tests/image-job-host$(HOST_EXE)
	build/tests/image-job-host$(HOST_EXE)
build/tests/image-job-host$(HOST_EXE): tools/test_image_job.c userspace/lib/src/desk_image_job.c userspace/lib/include/srvros/desk_image_job.h shared/include/srvros/desktop_image.h
	@mkdir -p $(@D)
	$(HOST_CC) -D_DEFAULT_SOURCE -std=c11 -O2 -Wall -Wextra -Werror -I shared/include -idirafter userspace/lib/include $< -o $@

DESKVIEW_OBJ := build/userspace/apps/deskview/deskview.c.o
$(DESKVIEW_OBJ): USER_CFLAGS += -I $(DESK_WIDGETS_INCLUDE)
$(USER_DESKVIEW): $(ZIG) $(USER_CRT0_OBJ) $(DESKVIEW_OBJ) $(DESK_RUNTIME_A) $(DESK_WIDGETS_A) $(USER_LIB_OBJ) userspace/app.ld
	$(LD) $(USER_APP_LDFLAGS) $(USER_CRT0_OBJ) $(DESKVIEW_OBJ) $(DESK_RUNTIME_A) $(DESK_WIDGETS_A) $(USER_LIB_OBJ) -o $@
-include $(DESKVIEW_OBJ:.o=.d)
test-desktop: test-image-view test-image-decode test-image-job

.PHONY: test-preview-app
test-preview-app: build/tests/preview-app-host$(HOST_EXE)
	$<
build/tests/preview-app-host$(HOST_EXE): userspace/desktop_runtime/commands.c userspace/lib/include/srvros/desk_commands.h userspace/lib/include/srvros/desk_runtime.h userspace/lib/include/srvros/desk_chooser.h userspace/desktop_runtime/chooser.c tools/test_preview_app.c userspace/apps/deskview/deskview.c userspace/lib/src/desk_image_job.c $(HOST_DESK_WIDGETS_A) $(DESK_WIDGETS_HEADERS) userspace/lib/include/srvros/desk_theme_preferences.h
	@mkdir -p $(@D)
	$(HOST_CC) -D_DEFAULT_SOURCE -std=c11 -O2 -Wall -Wextra -Werror -ffunction-sections -fdata-sections -idirafter userspace/lib/include -I shared/include -I userspace/widgets/include tools/test_preview_app.c userspace/desktop_runtime/commands.c userspace/desktop_runtime/chooser.c userspace/lib/src/desk_image_job.c $(HOST_DESK_WIDGETS_A) userspace/widgets/render/desk_render.c userspace/widgets/render/desk_font.c -Wl,--gc-sections -o $@
test-desktop: test-preview-app

.PHONY: test-image-worker
test-image-worker: build/tests/image-worker-host$(HOST_EXE)
	$<
build/tests/image-worker-host$(HOST_EXE): tools/test_image_worker.c userspace/imageworker/imageworker.c userspace/imageworker/decode.c userspace/imageworker/decode.h userspace/imageworker/daylight_blend.h shared/include/srvros/wallpaper_daylight.h shared/include/srvros/wallpaper_daylight_data.h ports/upstream/stb/stb_image.h
	@mkdir -p $(@D)
	$(HOST_CC) -D_DEFAULT_SOURCE -std=c11 -O2 -Wall -Wextra -Werror -ffunction-sections -fdata-sections -idirafter userspace/lib/include -I shared/include tools/test_image_worker.c userspace/imageworker/decode.c -Wl,--gc-sections -lm -o $@
test-desktop: test-image-worker

.PHONY: test-document-view
test-document-view: build/tests/document-view-host$(HOST_EXE)
	$<
build/tests/document-view-host$(HOST_EXE): tools/test_document_view.c $(HOST_DESK_WIDGETS_A) $(DESK_WIDGETS_HEADERS)
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -idirafter userspace/lib/include -I shared/include -I userspace/widgets/include $< $(HOST_DESK_WIDGETS_A) userspace/widgets/render/desk_render.c userspace/widgets/render/desk_font.c -o $@
test-desktop: test-document-view

SRVPKG_OBJ := $(SRVPKG_CORE:%.c=build/%.c.o) build/userspace/srvpkg/review.c.o build/userspace/srvpkg/sha256.c.o
$(SRVPKG_OBJ): USER_CFLAGS += -I kernel/include -I userspace/localauth/vendor -I ports/upstream/zlib -I $(DESK_WIDGETS_INCLUDE)
build/userspace/srvpkg/sha256.c.o: kernel/src/sha256.c $(ZIG) $(USER_SYSROOT_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(USER_CFLAGS) -c $< -o $@
$(USER_SRVPKG): $(ZIG) $(USER_CRT0_OBJ) $(SRVPKG_OBJ) build/userspace/localauth/vendor/monocypher.c.o $(ZLIB_OBJ) $(DESK_WIDGETS_A) $(USER_LIB_OBJ) userspace/app.ld
	$(LD) $(USER_APP_LDFLAGS) $(filter %.o %.a,$^) -o $@
-include $(SRVPKG_OBJ:.o=.d)

DESKHELP_OBJ := build/userspace/apps/deskhelp/deskhelp.c.o build/userspace/apps/deskhelp/content.c.o
$(DESKHELP_OBJ): USER_CFLAGS += -I $(DESK_WIDGETS_INCLUDE)
$(USER_DESKHELP): $(ZIG) $(USER_CRT0_OBJ) $(DESKHELP_OBJ) $(DESK_WIDGETS_A) $(USER_LIB_OBJ) userspace/app.ld
	$(LD) $(USER_APP_LDFLAGS) $(USER_CRT0_OBJ) $(DESKHELP_OBJ) $(DESK_WIDGETS_A) $(USER_LIB_OBJ) -o $@
-include $(DESKHELP_OBJ:.o=.d)

.PHONY: test-help-app
test-help-app: build/tests/help-app-host$(HOST_EXE)
	$<
build/tests/help-app-host$(HOST_EXE): tools/test_help_app.c userspace/apps/deskhelp/deskhelp.c userspace/apps/deskhelp/content.c userspace/apps/deskhelp/content.h userspace/lib/src/desk_clipboard.c $(HOST_DESK_WIDGETS_A) $(DESK_WIDGETS_HEADERS) userspace/lib/include/srvros/desk_theme_preferences.h
	@mkdir -p $(@D)
	$(HOST_CC) -D_DEFAULT_SOURCE -std=c11 -O2 -Wall -Wextra -Werror -ffunction-sections -fdata-sections -idirafter userspace/lib/include -I shared/include -I userspace/widgets/include tools/test_help_app.c userspace/apps/deskhelp/content.c userspace/lib/src/desk_clipboard.c $(HOST_DESK_WIDGETS_A) userspace/widgets/render/desk_render.c userspace/widgets/render/desk_font.c -Wl,--gc-sections -o $@
test-desktop: test-help-app

.PHONY: bench-image-view
bench-image-view: build/tests/image-view-bench$(HOST_EXE)
	$<
build/tests/image-view-bench$(HOST_EXE): tools/bench_image_view.c tools/image_view_reference.h $(HOST_DESK_WIDGETS_A) $(DESK_WIDGETS_HEADERS)
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -idirafter userspace/lib/include -I shared/include -I userspace/widgets/include $< $(HOST_DESK_WIDGETS_A) userspace/widgets/render/desk_render.c userspace/widgets/render/desk_font.c -o $@

.PHONY: test-notices test-time-model
test-notices: build/tests/notices-host$(HOST_EXE)
	$<
build/tests/notices-host$(HOST_EXE): tools/test_notices.c $(DESKD_NOTICE_SRC) userspace/deskd/notifications.h userspace/deskd/notification_view.h userspace/lib/src/desk_notify.c $(HOST_DESK_WIDGETS_A) $(DESK_WIDGETS_HEADERS) shared/include/srvros/desktop_notice.h
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -idirafter userspace/lib/include -I shared/include -I $(DESK_WIDGETS_INCLUDE) tools/test_notices.c $(DESKD_NOTICE_SRC) userspace/lib/src/desk_notify.c $(HOST_DESK_WIDGETS_A) userspace/widgets/render/desk_render.c userspace/widgets/render/desk_font.c -o $@
test-time-model: build/tests/time-model-host$(HOST_EXE)
	$<
build/tests/time-model-host$(HOST_EXE): tools/test_time_model.c userspace/widgets/src/time_model.c userspace/widgets/include/srvros/desk_time_model.h
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -I $(DESK_WIDGETS_INCLUDE) tools/test_time_model.c userspace/widgets/src/time_model.c -o $@
test-desktop: test-notices test-time-model

DESKPROFILES_OBJ := $(patsubst %.c,build/%.c.o,$(wildcard userspace/apps/deskprofiles/*.c))
$(DESKPROFILES_OBJ): USER_CFLAGS += -I $(DESK_WIDGETS_INCLUDE) -I ports/upstream/cjson
$(USER_DESKPROFILES): $(ZIG) $(USER_CRT0_OBJ) $(DESKPROFILES_OBJ) $(DESK_RUNTIME_A) $(DESK_WIDGETS_A) $(CJSON_OBJ) $(USER_LIB_OBJ) userspace/app.ld
	$(LD) $(USER_APP_LDFLAGS) $(USER_CRT0_OBJ) $(DESKPROFILES_OBJ) $(DESK_RUNTIME_A) $(DESK_WIDGETS_A) $(CJSON_OBJ) $(USER_LIB_OBJ) -o $@
-include $(DESKPROFILES_OBJ:.o=.d)

DESKCLOCK_OBJ := build/userspace/apps/deskclock/deskclock.c.o
$(DESKCLOCK_OBJ): USER_CFLAGS += -I $(DESK_WIDGETS_INCLUDE)
$(USER_DESKCLOCK): $(ZIG) $(USER_CRT0_OBJ) $(DESKCLOCK_OBJ) $(DESK_WIDGETS_A) $(USER_LIB_OBJ) userspace/app.ld
	$(LD) $(USER_APP_LDFLAGS) $(USER_CRT0_OBJ) $(DESKCLOCK_OBJ) $(DESK_WIDGETS_A) $(USER_LIB_OBJ) -o $@
-include $(DESKCLOCK_OBJ:.o=.d)

.PHONY: test-clock-app
test-clock-app: build/tests/clock-app-host$(HOST_EXE)
	$<
build/tests/clock-app-host$(HOST_EXE): tools/test_clock_app.c userspace/apps/deskclock/deskclock.c userspace/lib/src/desk_notify.c userspace/lib/src/desk_clipboard.c $(HOST_DESK_WIDGETS_A) $(DESK_WIDGETS_HEADERS) userspace/lib/include/srvros/desk_theme_preferences.h
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -ffunction-sections -fdata-sections -idirafter userspace/lib/include -I shared/include -I $(DESK_WIDGETS_INCLUDE) tools/test_clock_app.c userspace/lib/src/desk_notify.c userspace/lib/src/desk_clipboard.c $(HOST_DESK_WIDGETS_A) userspace/widgets/render/desk_render.c userspace/widgets/render/desk_font.c -Wl,--gc-sections -o $@
test-desktop: test-clock-app

.PHONY: test-popup
test-popup: build/tests/popup-host$(HOST_EXE)
	$<
build/tests/popup-host$(HOST_EXE): tools/test_popup.c $(HOST_DESK_WIDGETS_A) $(DESK_WIDGETS_HEADERS)
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -idirafter userspace/lib/include -I shared/include -I $(DESK_WIDGETS_INCLUDE) $< $(HOST_DESK_WIDGETS_A) userspace/widgets/render/desk_render.c userspace/widgets/render/desk_font.c -o $@
test-desktop: test-popup

.PHONY: test-tool-context
test-tool-context: build/tests/tool-context-host$(HOST_EXE)
	$<
build/tests/tool-context-host$(HOST_EXE): tools/test_tool_context.c userspace/apps/desktools/menus.c userspace/apps/desktools/app.h $(HOST_DESK_WIDGETS_A) $(DESK_WIDGETS_HEADERS) userspace/lib/include/srvros/desk_theme_preferences.h
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -ffunction-sections -fdata-sections -idirafter userspace/lib/include -I shared/include -I $(DESK_WIDGETS_INCLUDE) $< $(HOST_DESK_WIDGETS_A) userspace/widgets/render/desk_render.c userspace/widgets/render/desk_font.c -Wl,--gc-sections -o $@
test-desktop: test-tool-context

.PHONY: test-properties
test-properties: build/tests/properties-host$(HOST_EXE)
	$<
build/tests/properties-host$(HOST_EXE): tools/test_properties.c $(HOST_DESK_WIDGETS_A) $(DESK_WIDGETS_HEADERS)
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -idirafter userspace/lib/include -I shared/include -I $(DESK_WIDGETS_INCLUDE) $< $(HOST_DESK_WIDGETS_A) userspace/widgets/render/desk_render.c userspace/widgets/render/desk_font.c -o $@
test-desktop: test-properties

.PHONY: test-file-info
test-file-info: build/tests/file-info-host$(HOST_EXE)
	$<
build/tests/file-info-host$(HOST_EXE): tools/test_file_info.c userspace/apps/desktools/file_info.c userspace/apps/desktools/app.h userspace/lib/src/desk_clipboard.c $(HOST_DESK_WIDGETS_A) $(DESK_WIDGETS_HEADERS) userspace/lib/include/srvros/desk_theme_preferences.h
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -ffunction-sections -fdata-sections -idirafter userspace/lib/include -I shared/include -I $(DESK_WIDGETS_INCLUDE) $< userspace/lib/src/desk_clipboard.c $(HOST_DESK_WIDGETS_A) userspace/widgets/render/desk_render.c userspace/widgets/render/desk_font.c -Wl,--gc-sections -o $@
test-desktop: test-file-info

SHOTWORKER_OBJ := build/userspace/shotworker/shotworker.c.o build/userspace/shotworker/save.c.o
$(USER_SHOTWORKER): $(ZIG) $(USER_CRT0_OBJ) $(SHOTWORKER_OBJ) $(USER_LIB_OBJ) userspace/app.ld
	$(LD) $(USER_APP_LDFLAGS) $(USER_CRT0_OBJ) $(SHOTWORKER_OBJ) $(USER_LIB_OBJ) -o $@
-include $(SHOTWORKER_OBJ:.o=.d)

.PHONY: test-capture test-bmp
test-bmp: build/tests/bmp-host$(HOST_EXE)
	$<
build/tests/bmp-host$(HOST_EXE): tools/test_bmp.c userspace/lib/src/bmp.c userspace/lib/include/srvros/bmp.h
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -idirafter userspace/lib/include $< userspace/lib/src/bmp.c -o $@
test-capture: build/tests/capture-job-host$(HOST_EXE) build/tests/capture-save-host$(HOST_EXE) build/tests/capture-transport-host$(HOST_EXE) build/tests/capture-pacing-host$(HOST_EXE) test-bmp
	build/tests/capture-job-host$(HOST_EXE)
	build/tests/capture-save-host$(HOST_EXE)
	build/tests/capture-transport-host$(HOST_EXE)
	build/tests/capture-pacing-host$(HOST_EXE)
test-capture: test-capture-owner
.PHONY: test-capture-owner
test-capture-owner: build/tests/capture-owner-host$(HOST_EXE)
	build/tests/capture-owner-host$(HOST_EXE)
build/tests/capture-owner-host$(HOST_EXE): tools/test_capture_worker.c userspace/deskd/capture_worker.h userspace/lib/src/desk_capture_job.c userspace/lib/include/srvros/desk_capture_job.h shared/include/srvros/desktop_capture.h
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -pthread -I shared/include -idirafter userspace/lib/include $< -o $@
build/tests/capture-pacing-host$(HOST_EXE): tools/test_capture_pacing.c userspace/lib/src/desk_capture_job.c userspace/lib/include/srvros/desk_capture_job.h shared/include/srvros/desktop_capture.h
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -I shared/include -idirafter userspace/lib/include $< -o $@
build/tests/capture-job-host$(HOST_EXE): tools/test_capture_job.c userspace/lib/src/desk_capture_job.c userspace/lib/include/srvros/desk_capture_job.h shared/include/srvros/desktop_capture.h
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -I shared/include -idirafter userspace/lib/include $< -o $@
build/tests/capture-save-host$(HOST_EXE): tools/test_capture_save.c userspace/shotworker/save.c userspace/shotworker/save.h shared/include/srvros/desktop_capture.h
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -I shared/include -idirafter userspace/lib/include $< -o $@
test-desktop: test-capture

.PHONY: test-slider test-color-panel
test-slider: build/tests/slider-host$(HOST_EXE)
	$<
build/tests/slider-host$(HOST_EXE): tools/test_slider.c $(HOST_DESK_WIDGETS_A) $(DESK_WIDGETS_HEADERS)
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -I shared/include -I $(DESK_WIDGETS_INCLUDE) -idirafter userspace/lib/include $< $(HOST_DESK_WIDGETS_A) userspace/widgets/render/desk_render.c userspace/widgets/render/desk_font.c -o $@
test-color-panel: build/tests/color-panel-host$(HOST_EXE)
	$<
build/tests/color-panel-host$(HOST_EXE): tools/test_color_panel.c $(HOST_DESK_WIDGETS_A) $(DESK_WIDGETS_HEADERS)
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -I shared/include -I $(DESK_WIDGETS_INCLUDE) -idirafter userspace/lib/include $< $(HOST_DESK_WIDGETS_A) userspace/widgets/render/desk_render.c userspace/widgets/render/desk_font.c -o $@
test-desktop: test-slider test-color-panel

.PHONY: test-bitmap test-paint
test-bitmap: build/tests/bitmap-host$(HOST_EXE)
	$<
build/tests/bitmap-host$(HOST_EXE): tools/test_bitmap.c userspace/widgets/src/bitmap.c userspace/widgets/include/srvros/desk_bitmap.h
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -I $(DESK_WIDGETS_INCLUDE) $< userspace/widgets/src/bitmap.c -o $@
test-paint: build/tests/paint-host$(HOST_EXE)
	$<
build/tests/paint-host$(HOST_EXE): tools/test_paint.c $(HOST_DESK_WIDGETS_A) $(DESK_WIDGETS_HEADERS)
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -I shared/include -I $(DESK_WIDGETS_INCLUDE) -idirafter userspace/lib/include $< $(HOST_DESK_WIDGETS_A) userspace/widgets/render/desk_render.c userspace/widgets/render/desk_font.c -o $@
test-desktop: test-bitmap test-paint

DESKSKETCH_OBJ := build/userspace/apps/desksketch/desksketch.c.o
$(DESKSKETCH_OBJ): USER_CFLAGS += -I $(DESK_WIDGETS_INCLUDE)
$(USER_DESKSKETCH): $(ZIG) $(USER_CRT0_OBJ) $(DESKSKETCH_OBJ) $(DESK_WIDGETS_A) $(USER_LIB_OBJ) userspace/app.ld
	$(LD) $(USER_APP_LDFLAGS) $(USER_CRT0_OBJ) $(DESKSKETCH_OBJ) $(DESK_WIDGETS_A) $(USER_LIB_OBJ) -o $@
-include $(DESKSKETCH_OBJ:.o=.d)

.PHONY: test-sketch-app
test-sketch-app: build/tests/sketch-app-host$(HOST_EXE)
	$<
build/tests/sketch-app-host$(HOST_EXE): tools/test_sketch_app.c userspace/apps/desksketch/desksketch.c $(HOST_DESK_WIDGETS_A) $(DESK_WIDGETS_HEADERS) userspace/lib/include/srvros/desk_theme_preferences.h
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -ffunction-sections -fdata-sections -I shared/include -I $(DESK_WIDGETS_INCLUDE) -idirafter userspace/lib/include $< $(HOST_DESK_WIDGETS_A) userspace/widgets/render/desk_render.c userspace/widgets/render/desk_font.c -Wl,--gc-sections -o $@
test-desktop: test-sketch-app

.PHONY: test-file-crc
test-file-crc: build/tests/file-crc-host$(HOST_EXE)
	$<
build/tests/file-crc-host$(HOST_EXE): tools/test_file_crc.c shared/include/srvros/desktop_file.h
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -I shared/include $< -o $@
test-desktop: test-file-crc

.PHONY: test-text-replace
test-text-replace: build/tests/text-replace-host$(HOST_EXE)
	$<
build/tests/text-replace-host$(HOST_EXE): tools/test_text_replace.c userspace/widgets/src/text.c userspace/widgets/src/text_search.c userspace/widgets/include/srvros/desk_text.h
	mkdir -p build/tests
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -I userspace/widgets/include tools/test_text_replace.c userspace/widgets/src/text.c userspace/widgets/src/text_search.c -o $@
test-desktop: test-text-replace

.PHONY: test-e1000-link
test-e1000-link: build/tests/e1000-link-host$(HOST_EXE)
	$<
build/tests/e1000-link-host$(HOST_EXE): tools/test_e1000_link.c kernel/src/drivers/e1000.c $(KERNEL_HEADERS) $(LIMINE_PROTOCOL_DIR)/.ready
	mkdir -p build/tests
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -ffunction-sections -fdata-sections -I shared/include -I kernel/include -I $(LIMINE_PROTOCOL_DIR)/include tools/test_e1000_link.c -Wl,--gc-sections -o $@
test-core: test-e1000-link

.PHONY: test-command-job
test-command-job: build/tests/command-job-host$(HOST_EXE)
	$<
build/tests/command-job-host$(HOST_EXE): tools/test_command_job.c userspace/lib/src/desk_command_job.c userspace/lib/include/srvros/desk_command_job.h shared/include/srvros/syscall_numbers.h
	mkdir -p build/tests
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -idirafter userspace/lib/include -I shared/include tools/test_command_job.c -o $@
test-desktop: test-command-job

DESKNET_OBJ := build/userspace/apps/desknet/desknet.c.o
$(DESKNET_OBJ): USER_CFLAGS += -I $(DESK_WIDGETS_INCLUDE)
$(USER_DESKNET): $(ZIG) $(USER_CRT0_OBJ) $(DESKNET_OBJ) $(DESK_WIDGETS_A) $(USER_LIB_OBJ) userspace/app.ld
	$(LD) $(USER_APP_LDFLAGS) $(USER_CRT0_OBJ) $(DESKNET_OBJ) $(DESK_WIDGETS_A) $(USER_LIB_OBJ) -o $@
-include $(DESKNET_OBJ:.o=.d)

.PHONY: test-network-app
test-network-app: build/tests/network-app-host$(HOST_EXE)
	$<
build/tests/network-app-host$(HOST_EXE): tools/test_network_app.c userspace/apps/desknet/desknet.c userspace/lib/src/desk_clipboard.c $(HOST_DESK_WIDGETS_A) $(DESK_WIDGETS_HEADERS) userspace/lib/include/srvros/desk_theme_preferences.h
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -ffunction-sections -fdata-sections -idirafter userspace/lib/include -I shared/include -I $(DESK_WIDGETS_INCLUDE) tools/test_network_app.c userspace/lib/src/desk_clipboard.c $(HOST_DESK_WIDGETS_A) userspace/widgets/render/desk_render.c userspace/widgets/render/desk_font.c -Wl,--gc-sections -o $@
test-desktop: test-network-app

DESKFIND_OBJ := build/userspace/apps/deskfind/deskfind.c.o
FINDFSWORKER_OBJ := build/userspace/apps/deskfind/worker.c.o
$(DESKFIND_OBJ) $(FINDFSWORKER_OBJ): USER_CFLAGS += -I $(DESK_WIDGETS_INCLUDE)
$(USER_DESKFIND): $(ZIG) $(USER_CRT0_OBJ) $(DESKFIND_OBJ) $(DESK_WIDGETS_A) $(USER_LIB_OBJ) userspace/app.ld
	$(LD) $(USER_APP_LDFLAGS) $(USER_CRT0_OBJ) $(DESKFIND_OBJ) $(DESK_WIDGETS_A) $(USER_LIB_OBJ) -o $@
$(USER_FINDFSWORKER): $(ZIG) $(USER_CRT0_OBJ) $(FINDFSWORKER_OBJ) $(DESK_WIDGETS_A) $(USER_LIB_OBJ) userspace/app.ld
	$(LD) $(USER_APP_LDFLAGS) $(USER_CRT0_OBJ) $(FINDFSWORKER_OBJ) $(DESK_WIDGETS_A) $(USER_LIB_OBJ) -o $@
-include $(DESKFIND_OBJ:.o=.d) $(FINDFSWORKER_OBJ:.o=.d)

.PHONY: test-file-search test-find-worker
test-file-search: build/tests/file-search-host$(HOST_EXE)
	$<
build/tests/file-search-host$(HOST_EXE): tools/test_file_search.c $(HOST_DESK_WIDGETS_A) $(DESK_WIDGETS_HEADERS) shared/include/srvros/desktop_search.h
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -idirafter userspace/lib/include -I shared/include -I $(DESK_WIDGETS_INCLUDE) $< $(HOST_DESK_WIDGETS_A) -o $@
test-find-worker: build/tests/find-worker-host$(HOST_EXE)
	$<
build/tests/find-worker-host$(HOST_EXE): tools/test_find_worker.c userspace/apps/deskfind/worker.c $(HOST_DESK_WIDGETS_A) $(DESK_WIDGETS_HEADERS) userspace/lib/include/srvros/desk_theme_preferences.h shared/include/srvros/desktop_search.h
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -idirafter userspace/lib/include -I shared/include -I $(DESK_WIDGETS_INCLUDE) $< $(HOST_DESK_WIDGETS_A) -o $@
test-desktop: test-file-search test-find-worker

.PHONY: test-find-app
test-find-app: build/tests/find-app-host$(HOST_EXE)
	$<
build/tests/find-app-host$(HOST_EXE): tools/test_find_app.c userspace/apps/deskfind/deskfind.c userspace/lib/src/desk_clipboard.c $(HOST_DESK_WIDGETS_A) $(DESK_WIDGETS_HEADERS) userspace/lib/include/srvros/desk_theme_preferences.h shared/include/srvros/desktop_search.h
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -ffunction-sections -fdata-sections -idirafter userspace/lib/include -I shared/include -I $(DESK_WIDGETS_INCLUDE) tools/test_find_app.c userspace/lib/src/desk_clipboard.c $(HOST_DESK_WIDGETS_A) userspace/widgets/render/desk_render.c userspace/widgets/render/desk_font.c -Wl,--gc-sections -o $@
test-desktop: test-find-app

.PHONY: test-path
test-path: build/tests/path-host$(HOST_EXE)
	$<
build/tests/path-host$(HOST_EXE): tools/test_path.c $(HOST_DESK_WIDGETS_A) $(DESK_WIDGETS_HEADERS)
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -idirafter userspace/lib/include -I shared/include -I $(DESK_WIDGETS_INCLUDE) $< $(HOST_DESK_WIDGETS_A) -o $@
test-desktop: test-path

.PHONY: test-widget-boundary
test-widgets: test-widget-boundary
test-widget-boundary: $(HOST_DESK_WIDGETS_A)
	$(PYTHON) -m unittest discover -s tools -p test_widget_boundary.py
	$(PYTHON) tools/check_widget_boundary.py --nm $(HOST_NM) $(HOST_DESK_WIDGETS_A)

test-core: test-acpi-io-rule
.PHONY: test-acpi-io-rule
test-acpi-io-rule: build/tests/acpi-io-rule-host$(HOST_EXE)
	$<
build/tests/acpi-io-rule-host$(HOST_EXE): tools/test_acpi_io_rule.c kernel/src/drivers/acpi_io_rule.c kernel/include/srvros/acpi_io_rule.h
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -I kernel/include tools/test_acpi_io_rule.c kernel/src/drivers/acpi_io_rule.c -o $@

test-core: test-acpi-ec-resources
.PHONY: test-acpi-ec-resources
test-acpi-ec-resources: build/tests/acpi-ec-resources-host$(HOST_EXE)
	$<
build/tests/acpi-ec-resources-host$(HOST_EXE): tools/test_acpi_ec_resources.c kernel/src/drivers/acpi_ec_resources.c kernel/include/srvros/acpi_ec_resources.h
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -I kernel/include tools/test_acpi_ec_resources.c kernel/src/drivers/acpi_ec_resources.c -o $@

.PHONY: test-ec-transport
test-core: test-ec-transport
test-ec-transport: build/tests/ec-transport-host$(HOST_EXE)
	$<
build/tests/ec-transport-host$(HOST_EXE): tools/test_ec_transport.c kernel/src/drivers/ec_transport.c kernel/include/srvros/ec_transport.h
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -I kernel/include tools/test_ec_transport.c kernel/src/drivers/ec_transport.c -o $@

.PHONY: test-workspace-log
test-core: test-workspace-log
test-workspace-log: build/tests/workspace-log-host$(HOST_EXE) build/tests/bootlog-host$(HOST_EXE)
	build/tests/workspace-log-host$(HOST_EXE)
	build/tests/bootlog-host$(HOST_EXE)
build/tests/workspace-log-host$(HOST_EXE): tools/test_workspace_log.c kernel/src/workspace_log.c kernel/include/srvros/bootlog.h kernel/include/srvros/power.h kernel/include/srvros/workspace_log.h kernel/include/srvros/audio.h kernel/include/srvros/thermal.h kernel/include/srvros/exfat.h shared/include/srvros/audio_stream_abi.h shared/include/srvros/audio_abi.h shared/include/srvros/thermal_abi.h
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -I shared/include -I kernel/include $< -o $@
build/tests/bootlog-host$(HOST_EXE): tools/test_bootlog.c kernel/src/bootlog.c kernel/include/srvros/bootlog.h
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -I shared/include -I kernel/include $< -o $@

.PHONY: test-ec-smbus
test-core: test-ec-smbus
test-ec-smbus: build/tests/ec-smbus-host$(HOST_EXE)
	$<
build/tests/ec-smbus-host$(HOST_EXE): tools/test_ec_smbus.c kernel/src/drivers/ec_smbus.c kernel/src/drivers/ec_transport.c kernel/include/srvros/ec_smbus.h kernel/include/srvros/ec_transport.h
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -I kernel/include tools/test_ec_smbus.c kernel/src/drivers/ec_smbus.c kernel/src/drivers/ec_transport.c -o $@

.PHONY: test-laptop-resources
test-core: test-laptop-resources
test-laptop-resources: build/tests/laptop-resources-host$(HOST_EXE)
	$<
build/tests/laptop-resources-host$(HOST_EXE): tools/test_laptop_resources.c kernel/src/drivers/laptop_resources.c kernel/include/srvros/laptop_probe.h kernel/include/srvros/display_profile.h
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -I kernel/include tools/test_laptop_resources.c kernel/src/drivers/laptop_resources.c -o $@

.PHONY: test-laptop-firmware-digest
test-core: test-laptop-firmware-digest
test-laptop-firmware-digest: build/tests/laptop-firmware-digest$(HOST_EXE)
	$<
build/tests/laptop-firmware-digest$(HOST_EXE): tools/test_laptop_firmware_digest.c kernel/src/drivers/laptop_resources.c kernel/include/srvros/laptop_probe.h kernel/include/srvros/display_profile.h
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror $(if $(filter x86_64 amd64,$(shell uname -m)),-mno-sse -mno-sse2) -I kernel/include $< -o $@

.PHONY: test-desktop-host-tools
test-core: test-desktop-host-tools
test-desktop-host-tools:
	$(PYTHON) tools/test_optimized_records.py
	$(PYTHON) tools/test_libc_symbol_audit.py
	$(PYTHON) tools/test_mk_usb_image.py
	$(PYTHON) tools/test_desktop_wait_records.py
	$(PYTHON) tools/test_app_timing.py
	$(PYTHON) tools/test_desktop_combined_workload.py
	$(PYTHON) tools/test_desktop_io_result.py
	$(PYTHON) tools/test_desktop_session_workload.py
	$(PYTHON) tools/test_hardware_cpu_load.py
	CC="$(HOST_CC)" $(PYTHON) tools/test_cpu_load_capture.py
	$(PYTHON) tools/test_hardware_boot.py
	$(PYTHON) tools/test_device_checks.py
	$(PYTHON) tools/test_hardware_desktop.py
	$(PYTHON) tools/test_trial.py
	$(PYTHON) tools/test_trial_qualify.py
	$(PYTHON) tools/test_trial_prepare.py
	$(PYTHON) tools/test_trial_compare.py

.PHONY: test-backlight
test-core: test-backlight
test-backlight: build/tests/backlight-host$(HOST_EXE)
	$<
build/tests/backlight-host$(HOST_EXE): tools/test_backlight.c kernel/src/drivers/backlight.c kernel/include/srvros/backlight.h kernel/src/display_access.c
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -I kernel/include tools/test_backlight.c kernel/src/drivers/backlight.c kernel/src/display_access.c -o $@

.PHONY: test-hda
test-core: test-hda
test-hda: build/tests/hda-host$(HOST_EXE)
	$<
build/tests/hda-host$(HOST_EXE): tools/test_hda.c kernel/src/drivers/hda_core.c kernel/src/drivers/hda_codec.c kernel/include/srvros/hda_core.h kernel/include/srvros/hda_codec.h
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -I kernel/include tools/test_hda.c kernel/src/drivers/hda_core.c kernel/src/drivers/hda_codec.c -o $@

.PHONY: test-pci-config
test-core: test-pci-config
test-pci-config: build/tests/pci-config-host$(HOST_EXE)
	$<
build/tests/pci-config-host$(HOST_EXE): tools/test_pci_config.c kernel/src/arch/x86_64/pci.c kernel/include/srvros/pci.h
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -ffunction-sections -fdata-sections -I kernel/include -I shared/include tools/test_pci_config.c -Wl,--gc-sections -o $@

.PHONY: test-devices
test-core: test-devices
test-devices: build/tests/devices-host$(HOST_EXE)
	$<
build/tests/devices-host$(HOST_EXE): tools/test_devices.c kernel/src/drivers/devices.c kernel/include/srvros/devices.h shared/include/srvros/device_abi.h
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -I kernel/include -I shared/include tools/test_devices.c kernel/src/drivers/devices.c -o $@

UACPI_SRC := $(wildcard ports/upstream/uacpi/source/*.c)
UACPI_HEADERS := $(shell find ports/upstream/uacpi/include -type f)
.PHONY: acpi-namespace
acpi-namespace: build/tools/acpi-namespace$(HOST_EXE)
build/tools/acpi-namespace$(HOST_EXE): tools/acpi_namespace_probe.c kernel/src/drivers/acpi_ec_resources.c kernel/include/srvros/acpi_ec_resources.h kernel/src/drivers/acpi_io_rule.c kernel/include/srvros/acpi_io_rule.h $(UACPI_SRC) $(UACPI_HEADERS)
	@mkdir -p $(@D)
	$(HOST_CC) -std=gnu11 -O2 -Wall -Wextra -I kernel/include -I ports/upstream/uacpi/include -DUACPI_REDUCED_HARDWARE -DUACPI_NATIVE_MMIO $< kernel/src/drivers/acpi_ec_resources.c kernel/src/drivers/acpi_io_rule.c $(UACPI_SRC) -o $@

.PHONY: test-acpi-namespace
test-acpi-namespace: acpi-namespace
	$(PYTHON) tools/test_acpi_namespace.py

.PHONY: test-uacpi-namespace-root
test-core: test-uacpi-namespace-root
test-uacpi-namespace-root: build/tests/uacpi-namespace-root-host$(HOST_EXE)
	$<
build/tests/uacpi-namespace-root-host$(HOST_EXE): tools/test_uacpi_namespace_root.c $(UACPI_SRC) $(UACPI_HEADERS)
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -ffunction-sections -fdata-sections -I ports/upstream/uacpi/include $< -Wl,--gc-sections -o $@

.PHONY: test-uacpi-table-install
test-core: test-uacpi-table-install
test-uacpi-table-install: build/tests/uacpi-table-install-host$(HOST_EXE)
	$<
build/tests/uacpi-table-install-host$(HOST_EXE): tools/test_uacpi_table_install.c $(UACPI_SRC) $(UACPI_HEADERS)
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -ffunction-sections -fdata-sections -I ports/upstream/uacpi/include $< -Wl,--gc-sections -o $@

.PHONY: test-uacpi-gas
test-core: test-uacpi-gas
test-uacpi-gas: build/tests/uacpi-gas-host$(HOST_EXE)
	$<
build/tests/uacpi-gas-host$(HOST_EXE): tools/test_uacpi_gas.c $(UACPI_SRC) $(UACPI_HEADERS)
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -ffunction-sections -fdata-sections -DUACPI_FORMATTED_LOGGING -I ports/upstream/uacpi/include $< ports/upstream/uacpi/source/stdlib.c -Wl,--gc-sections -o $@

.PHONY: test-make-bootstrap
test-make-bootstrap:
	$(PYTHON) -m unittest discover -s tools -p test_make_bootstrap.py
test-core: test-make-bootstrap

build/kernel/ports/%.c.o: ports/%.c $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready $(UACPI_HEADERS) Makefile
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -I ports/upstream/uacpi/include -DUACPI_REDUCED_HARDWARE -DUACPI_NATIVE_MMIO -c $< -o $@

.PHONY: test-net-device
test-core: test-net-device
test-net-device: build/tests/net-device-host$(HOST_EXE)
	$<
build/tests/net-device-host$(HOST_EXE): tools/test_net_device.c kernel/src/net_device.c kernel/include/srvros/net_device.h shared/include/srvros/syscall_numbers.h
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -I kernel/include -I shared/include $< -o $@

.PHONY: test-mt76-net5
test-core: test-mt76-net5
test-mt76-net5: build/tests/mt76-net5-host$(HOST_EXE)
	$<
build/tests/mt76-net5-host$(HOST_EXE): tools/test_mt76_net5.c kernel/src/drivers/mt76_net5.c kernel/include/srvros/mt76_net5.h kernel/src/net_device.c kernel/include/srvros/net_device.h kernel/include/srvros/net.h kernel/include/srvros/timer.h shared/include/srvros/syscall_numbers.h
	@mkdir -p $(@D)
	$(HOST_CC) -DSRVROS_MT76_NET5_HOST_TEST -std=c11 -O2 -Wall -Wextra -Werror -I kernel/include -I shared/include $< kernel/src/drivers/mt76_net5.c -o $@

.PHONY: test-mt76-net5-stack
test-core: test-mt76-net5-stack
test-mt76-net5-stack: build/tests/mt76-net5-stack-host$(HOST_EXE)
	$<
build/tests/mt76-net5-stack-host$(HOST_EXE): tools/test_mt76_net5_stack.c kernel/src/net.c kernel/src/net_device.c kernel/src/drivers/mt76_net5.c $(KERNEL_HEADERS) tools/net_bounded_legacy_stubs.c
	@mkdir -p $(@D)
	$(HOST_CC) -DSRVROS_MT76_NET5_HOST_TEST -DSRVROS_NET_DEVICE_HOST_TEST -std=c11 -O2 -Wall -Wextra -Werror -ffunction-sections -fdata-sections -I kernel/include -I shared/include $< tools/net_bounded_legacy_stubs.c kernel/src/net_device.c kernel/src/drivers/mt76_net5.c -Wl,--gc-sections -o $@

.PHONY: test-usb-ecm
test-core: test-usb-ecm
test-usb-ecm: build/tests/usb-ecm-host$(HOST_EXE)
	$<
build/tests/usb-ecm-host$(HOST_EXE): tools/test_usb_ecm.c kernel/src/drivers/usb_ecm.c kernel/include/srvros/usb_ecm.h
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -I kernel/include tools/test_usb_ecm.c kernel/src/drivers/usb_ecm.c -o $@

.PHONY: test-sbs
test-core: test-sbs
test-sbs: build/tests/sbs-host$(HOST_EXE)
	$<
build/tests/sbs-host$(HOST_EXE): tools/test_sbs.c tools/sbs_fixture.h kernel/src/drivers/sbs_sample.c kernel/src/drivers/ec_smbus.c kernel/src/drivers/ec_transport.c kernel/include/srvros/sbs_sample.h kernel/include/srvros/ec_smbus.h kernel/include/srvros/ec_transport.h
	mkdir -p build/tests
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -I kernel/include tools/test_sbs.c kernel/src/drivers/sbs_sample.c kernel/src/drivers/ec_smbus.c kernel/src/drivers/ec_transport.c -o $@

.PHONY: test-thermal
test-core: test-thermal
test-thermal: build/tests/thermal-host$(HOST_EXE)
	$<
build/tests/thermal-host$(HOST_EXE): tools/test_thermal.c kernel/src/drivers/thermal_core.c kernel/include/srvros/thermal.h shared/include/srvros/thermal_abi.h
	mkdir -p build/tests
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -I shared/include -I kernel/include tools/test_thermal.c kernel/src/drivers/thermal_core.c -o $@

.PHONY: test-process-loader
test-core: test-process-mapping-storage
.PHONY: test-process-mapping-storage
test-process-mapping-storage: build/tests/process-mapping-storage-host$(HOST_EXE)
	$<
build/tests/process-mapping-storage-host$(HOST_EXE): tools/test_process_mapping_storage.c kernel/src/process.c $(KERNEL_HEADERS) $(LIMINE_PROTOCOL_DIR)/.ready
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -ffunction-sections -fdata-sections -I kernel/include -I shared/include -I $(LIMINE_PROTOCOL_DIR)/include $< -Wl,--gc-sections -o $@
test-core: test-process-loader
test-process-loader: build/tests/process-loader-host$(HOST_EXE)
	$<
build/tests/process-loader-host$(HOST_EXE): tools/test_process_loader.c kernel/src/process.c kernel/src/vfs_namespace.c $(KERNEL_HEADERS) $(LIMINE_PROTOCOL_DIR)/.ready
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -ffunction-sections -fdata-sections -I kernel/include -I shared/include -I $(LIMINE_PROTOCOL_DIR)/include $< kernel/src/vfs_namespace.c -Wl,--gc-sections -o $@

.PHONY: test-aml-boundary
test-core: test-aml-boundary
test-aml-boundary: build/tests/aml-boundary-host$(HOST_EXE)
	$<
build/tests/aml-boundary-host$(HOST_EXE): tools/test_aml_probe_boundary.c ports/srvros/uacpi/kernel/probe.c ports/srvros/uacpi/kernel/pro81_sleep_aml.c ports/srvros/uacpi/kernel/probe_session.h $(KERNEL_HEADERS) $(UACPI_HEADERS) $(LIMINE_PROTOCOL_DIR)/.ready
	@mkdir -p $(@D)
	$(HOST_CC) -std=gnu11 -O2 -Wall -Wextra -Werror -ffunction-sections -fdata-sections -DUACPI_REDUCED_HARDWARE -DUACPI_NATIVE_MMIO -I ports/upstream/uacpi/include -I kernel/include -I shared/include -I $(LIMINE_PROTOCOL_DIR)/include $< -Wl,--gc-sections -o $@

.PHONY: test-audio-service
test-core: test-audio-service
test-audio-service: build/tests/audio-service-host$(HOST_EXE)
	$<
build/tests/audio-service-host$(HOST_EXE): tools/test_audio_service.c kernel/src/drivers/audio.c $(KERNEL_HEADERS) $(LIMINE_PROTOCOL_DIR)/.ready
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -ffunction-sections -fdata-sections -I kernel/include -I shared/include -I $(LIMINE_PROTOCOL_DIR)/include $< -Wl,--gc-sections -o $@

.PHONY: test-smc
test-core: test-smc
test-smc: build/tests/smc-values-host$(HOST_EXE) build/tests/smc-info-host$(HOST_EXE) build/tests/smc-host$(HOST_EXE) build/tests/smc-service-host$(HOST_EXE)
	build/tests/smc-host$(HOST_EXE)
	build/tests/smc-service-host$(HOST_EXE)
	build/tests/smc-info-host$(HOST_EXE)
	build/tests/smc-values-host$(HOST_EXE)
build/tests/smc-host$(HOST_EXE): tools/test_smc.c tools/smc_model.h kernel/src/drivers/smc_transport.c kernel/include/srvros/smc_transport.h
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -I kernel/include tools/test_smc.c kernel/src/drivers/smc_transport.c -o $@
build/tests/smc-info-host$(HOST_EXE): private SMC_INFO_FLAG := -DSRVROS_PRO112_BATTERY_INFO
build/tests/smc-values-host$(HOST_EXE): private SMC_INFO_FLAG := -DSRVROS_PRO112_BATTERY_INFO -DSRVROS_PRO112_BATTERY_VALUES
build/tests/smc-values-host$(HOST_EXE) build/tests/smc-info-host$(HOST_EXE) build/tests/smc-service-host$(HOST_EXE): tools/test_smc_service.c kernel/src/battery_diagnostic.c userspace/widgets/src/battery.c userspace/widgets/include/srvros/desk_battery.h tools/smc_model.h kernel/src/drivers/smc.c kernel/src/drivers/smc_transport.c kernel/src/drivers/battery_cache.c $(KERNEL_HEADERS) $(LIMINE_PROTOCOL_DIR)/.ready
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -ffunction-sections -fdata-sections -I kernel/include -I shared/include -I $(LIMINE_PROTOCOL_DIR)/include -I userspace/widgets/include $(SMC_INFO_FLAG) tools/test_smc_service.c kernel/src/battery_diagnostic.c userspace/widgets/src/battery.c kernel/src/drivers/smc_transport.c kernel/src/drivers/battery_cache.c -Wl,--gc-sections -o $@

# The verified-write fixture never replaces the normal AHCI object or ELF.
.PHONY: ahci-verify-vm-kernel
ahci-verify-vm-kernel: build/ahci-verify-vm/srvros.elf
build/ahci-verify-vm/srvros.elf: $(filter-out build/kernel/src/drivers/ahci.c.o,$(KERNEL_OBJ)) \
	build/ahci-verify-vm/ahci.c.o kernel/linker.ld
	$(LD) $(LDFLAGS) $(filter %.o,$^) -o $@
build/ahci-verify-vm/ahci.c.o: kernel/src/drivers/ahci.c tools/fixtures/ahci_verify_vm.h $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -DSRVROS_AHCI_QEMU_VERIFY -Itools/fixtures -c $< -o $@
-include build/ahci-verify-vm/ahci.c.d

# Explicit disposable guest fixture. Only the alternate SMC object admits its
# synthetic transport. The ordinary kernel and ISO keep their native binding.
.PHONY: smc-als-vm-kernel
smc-als-vm-kernel: build/smc-als-vm/srvros.elf
build/smc-als-vm/srvros.elf: $(filter-out build/kernel/src/drivers/smc.c.o,$(KERNEL_OBJ)) \
	build/smc-als-vm/smc.c.o build/tools/fixtures/smc_als_vm.c.o kernel/linker.ld
	$(LD) $(LDFLAGS) $(filter %.o,$^) -o $@
build/smc-als-vm/smc.c.o: kernel/src/drivers/smc.c $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -DSRVROS_SMC_VM_FIXTURE -c $< -o $@
-include build/smc-als-vm/smc.c.d build/tools/fixtures/smc_als_vm.c.d

.PHONY: smc-lksb-vm-kernel
smc-lksb-vm-kernel: build/smc-lksb-vm/srvros.elf
build/smc-lksb-vm/srvros.elf: $(filter-out build/kernel/src/drivers/smc.c.o,$(KERNEL_OBJ)) \
	build/smc-lksb-vm/smc.c.o build/tools/fixtures/smc_lksb_vm.c.o kernel/linker.ld
	$(LD) $(LDFLAGS) $(filter %.o,$^) -o $@
build/smc-lksb-vm/smc.c.o: kernel/src/drivers/smc.c $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -DSRVROS_SMC_VM_FIXTURE -DSRVROS_SMC_KEYBOARD_VM_FIXTURE -c $< -o $@
-include build/smc-lksb-vm/smc.c.d build/tools/fixtures/smc_lksb_vm.c.d

.PHONY: smc-fan-vm-kernel
smc-fan-vm-kernel: build/smc-fan-vm/srvros.elf
build/smc-fan-vm/srvros.elf: $(filter-out build/kernel/src/drivers/smc.c.o,$(KERNEL_OBJ)) \
	build/smc-fan-vm/smc.c.o build/tools/fixtures/smc_fan_vm.c.o kernel/linker.ld
	$(LD) $(LDFLAGS) $(filter %.o,$^) -o $@
build/smc-fan-vm/smc.c.o: kernel/src/drivers/smc.c $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -DSRVROS_SMC_VM_FIXTURE -DSRVROS_SMC_FAN_VM_FIXTURE -c $< -o $@
-include build/smc-fan-vm/smc.c.d build/tools/fixtures/smc_fan_vm.c.d

LOWER_DEVICE_TESTS := build/tests/sdhci-pio$(HOST_EXE) build/tests/sdhci-card$(HOST_EXE) \
	build/tests/usb-uvc$(HOST_EXE) build/tests/smc-fan-trial$(HOST_EXE) \
	build/tests/smc-keyboard-trial$(HOST_EXE) build/tests/charger-policy$(HOST_EXE)
.PHONY: test-lower-device-cores
test-core: test-lower-device-cores
test-lower-device-cores: $(LOWER_DEVICE_TESTS)
	@set -e; for test in $^; do $$test; done
build/tests/sdhci-pio$(HOST_EXE): tools/test_sdhci.c kernel/src/drivers/sdhci.c kernel/include/srvros/sdhci.h
build/tests/sdhci-card$(HOST_EXE): tools/test_sdhci_card.c kernel/src/drivers/sdhci_card.c kernel/src/drivers/sdhci.c kernel/include/srvros/sdhci.h
build/tests/usb-uvc$(HOST_EXE): tools/test_usb_uvc.c kernel/src/drivers/usb_uvc.c kernel/include/srvros/usb_uvc.h
build/tests/smc-fan-trial$(HOST_EXE): tools/test_smc_fan_trial.c kernel/src/drivers/smc_fan_trial.c kernel/include/srvros/smc_fan_trial.h
build/tests/smc-keyboard-trial$(HOST_EXE): tools/test_smc_keyboard_trial.c kernel/src/drivers/smc_keyboard_trial.c kernel/include/srvros/smc_keyboard_trial.h
build/tests/charger-policy$(HOST_EXE): tools/test_charger_policy.c kernel/src/drivers/charger_policy.c kernel/include/srvros/charger_policy.h kernel/include/srvros/battery_service.h kernel/include/srvros/sbs_sample.h
$(LOWER_DEVICE_TESTS):
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -I kernel/include -I shared/include $(filter %.c,$^) -o $@

$(USER_PLAYWAV): $(ZIG) $(USER_CRT0_OBJ) build/userspace/playwav/playwav.c.o build/userspace/playwav/wav.c.o build/userspace/playwav/convert.c.o build/userspace/playwav/io_stress.c.o $(USER_LIB_OBJ) userspace/app.ld
	mkdir -p $(dir $@)
	$(LD) $(USER_APP_LDFLAGS) $(USER_CRT0_OBJ) build/userspace/playwav/playwav.c.o build/userspace/playwav/wav.c.o build/userspace/playwav/convert.c.o build/userspace/playwav/io_stress.c.o $(USER_LIB_OBJ) -o $@
-include build/userspace/playwav/playwav.c.d build/userspace/playwav/wav.c.d build/userspace/playwav/convert.c.d build/userspace/playwav/io_stress.c.d

.PHONY: test-audio-stream
test-core: test-audio-stream
test-audio-stream: build/tests/audio-stream-host$(HOST_EXE)
	$<
build/tests/audio-stream-host$(HOST_EXE): tools/test_audio_stream.c tools/test_audio_service.c kernel/src/drivers/audio.c kernel/src/drivers/audio_stream.inc $(KERNEL_HEADERS) $(LIMINE_PROTOCOL_DIR)/.ready
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -ffunction-sections -fdata-sections -I kernel/include -I shared/include -I $(LIMINE_PROTOCOL_DIR)/include $< -Wl,--gc-sections -o $@
build/tests/audio-service-host$(HOST_EXE): kernel/src/drivers/audio_stream.inc
.PHONY: test-wav
test-core: test-wav
test-wav: build/tests/wav-host$(HOST_EXE)
	$<
build/tests/wav-host$(HOST_EXE): tools/test_wav.c userspace/playwav/wav.c userspace/playwav/wav.h
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror tools/test_wav.c userspace/playwav/wav.c -o $@
.PHONY: test-pcm-convert
test-core: test-pcm-convert
test-pcm-convert: build/tests/pcm-convert-host$(HOST_EXE)
	$<
build/tests/pcm-convert-host$(HOST_EXE): tools/test_pcm_convert.c userspace/playwav/convert.c userspace/playwav/convert.h
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror tools/test_pcm_convert.c userspace/playwav/convert.c -o $@

.PHONY: test-acpi-work
test-core: test-acpi-work
test-acpi-work: build/tests/acpi-work-host$(HOST_EXE)
	$<
build/tests/acpi-work-host$(HOST_EXE): tools/test_acpi_work_queue.c ports/srvros/uacpi/runtime/work_queue.c ports/srvros/uacpi/runtime/work_queue.h $(UACPI_HEADERS)
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -I ports/upstream/uacpi/include tools/test_acpi_work_queue.c ports/srvros/uacpi/runtime/work_queue.c -o $@

# Compile-only feasibility check for the future live adapter. These objects are
# never linked into KERNEL_OBJ and never replace the isolated probe objects.
UACPI_RUNTIME_CHECK_SRC := $(UACPI_SRC) ports/srvros/uacpi/runtime/work_queue.c
UACPI_RUNTIME_CHECK_OBJ := $(UACPI_RUNTIME_CHECK_SRC:%.c=build/acpi-runtime-check/%.c.o)
.PHONY: check-acpi-runtime-build
check-acpi-runtime-build: build/acpi-runtime-check/combined.o
build/acpi-runtime-check/combined.o: $(UACPI_RUNTIME_CHECK_OBJ)
	$(LD) -m elf_x86_64 -r $(UACPI_RUNTIME_CHECK_OBJ) -o $@
build/acpi-runtime-check/%.c.o: %.c $(ZIG) $(UACPI_HEADERS) ports/srvros/uacpi/runtime/work_queue.h Makefile
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -I ports/upstream/uacpi/include -DUACPI_NATIVE_MMIO -c $< -o $@
-include $(UACPI_RUNTIME_CHECK_OBJ:.o=.d)

.PHONY: test-heap
test-core: test-heap
test-heap: build/tests/heap-host$(HOST_EXE)
	$<
build/tests/heap-host$(HOST_EXE): tools/test_heap.c kernel/src/memory/heap.c $(KERNEL_HEADERS) $(LIMINE_PROTOCOL_DIR)/.ready
	@mkdir -p $(@D)
	$(HOST_CC) -std=gnu11 -O2 -Wall -Wextra -Werror -I kernel/include -I shared/include -I $(LIMINE_PROTOCOL_DIR)/include $< -o $@

.PHONY: test-semaphore
test-core: test-semaphore
test-semaphore: build/tests/semaphore-host$(HOST_EXE)
	$<
build/tests/semaphore-host$(HOST_EXE): tools/test_semaphore.c kernel/src/semaphore.c kernel/include/srvros/semaphore.h kernel/include/srvros/scheduler.h kernel/include/srvros/timer.h
	@mkdir -p $(@D)
	$(HOST_CC) -std=gnu11 -O2 -Wall -Wextra -Werror -I kernel/include $< -o $@

.PHONY: test-irq-handlers
test-core: test-irq-handlers
test-irq-handlers: build/tests/irq-handlers-host$(HOST_EXE)
	$<
build/tests/irq-handlers-host$(HOST_EXE): tools/test_irq_handlers.c kernel/src/irq_handlers.c kernel/include/srvros/irq_handlers.h
	@mkdir -p $(@D)
	$(HOST_CC) -std=gnu11 -O2 -Wall -Wextra -Werror -I kernel/include $< -o $@

.PHONY: test-ioapic
test-core: test-ioapic
test-ioapic: build/tests/ioapic-host$(HOST_EXE)
	$<
build/tests/ioapic-host$(HOST_EXE): tools/test_ioapic.c kernel/src/arch/x86_64/ioapic.c kernel/src/arch/x86_64/ioapic.h $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(HOST_CC) -std=gnu11 -O2 -Wall -Wextra -Werror -I kernel/include -I shared/include $< -o $@

.PHONY: test-acpi-worker
test-core: test-acpi-worker
test-acpi-worker: build/tests/acpi-worker-host$(HOST_EXE)
	$<
build/tests/acpi-worker-host$(HOST_EXE): tools/test_acpi_worker.c ports/srvros/uacpi/runtime/work_worker.c ports/srvros/uacpi/runtime/work_worker.h ports/srvros/uacpi/runtime/work_queue.c ports/srvros/uacpi/runtime/work_queue.h $(UACPI_HEADERS) $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(HOST_CC) -std=gnu11 -O2 -Wall -Wextra -Werror -I kernel/include -I ports/upstream/uacpi/include tools/test_acpi_worker.c ports/srvros/uacpi/runtime/work_queue.c -o $@

test-core: test-sci-owner
test-core: test-ec-query-budget
test-core: test-acpi-event-io
.PHONY: test-acpi-event-io
test-acpi-event-io: build/tests/acpi-event-io-host$(HOST_EXE)
	$<
build/tests/acpi-event-io-host$(HOST_EXE): tools/test_acpi_event_io.c ports/srvros/uacpi/runtime/event_io.c ports/srvros/uacpi/runtime/event_io.h kernel/src/drivers/acpi_ec_resources.c kernel/include/srvros/acpi_ec_resources.h
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -I kernel/include tools/test_acpi_event_io.c ports/srvros/uacpi/runtime/event_io.c kernel/src/drivers/acpi_ec_resources.c -o $@

.PHONY: test-ec-query-budget
test-ec-query-budget: build/tests/ec-query-budget-host$(HOST_EXE)
	$<
build/tests/ec-query-budget-host$(HOST_EXE): tools/test_ec_query_budget.c ports/srvros/uacpi/runtime/ec_query_budget.c ports/srvros/uacpi/runtime/ec_query_budget.h
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror tools/test_ec_query_budget.c ports/srvros/uacpi/runtime/ec_query_budget.c -o $@

.PHONY: test-sci-owner
test-sci-owner: build/tests/sci-owner-host$(HOST_EXE)
	$<
build/tests/sci-owner-host$(HOST_EXE): tools/test_sci_owner.c ports/srvros/uacpi/runtime/sci_owner.c ports/srvros/uacpi/runtime/sci_owner.h kernel/include/srvros/acpi.h kernel/include/srvros/irq_handlers.h
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -I kernel/include tools/test_sci_owner.c ports/srvros/uacpi/runtime/sci_owner.c -o $@

.PHONY: test-sci-gate
test-core: test-sci-gate
test-sci-gate: build/tests/sci-gate-host$(HOST_EXE)
	$<
build/tests/sci-gate-host$(HOST_EXE): tools/test_sci_gate.c ports/srvros/uacpi/runtime/sci_test.c $(UACPI_HEADERS) $(KERNEL_HEADERS) $(LIMINE_PROTOCOL_DIR)/.ready
	@mkdir -p $(@D)
	$(HOST_CC) -std=gnu11 -O2 -Wall -Wextra -Werror -ffunction-sections -fdata-sections -I kernel/include -I shared/include -I $(LIMINE_PROTOCOL_DIR)/include -I ports/upstream/uacpi/include $< -Wl,--gc-sections -o $@

# Explicit, separate VM-only runtime kernel. Never substitutes build/kernel/srvros.elf.
UACPI_VM_SRC := $(UACPI_SRC) ports/srvros/uacpi/runtime/qemu_adapter.c ports/srvros/uacpi/runtime/ec_fixture.c ports/srvros/uacpi/runtime/sci_owner.c ports/srvros/uacpi/runtime/ec_query_budget.c ports/srvros/uacpi/runtime/event_io.c
UACPI_VM_OBJ := $(UACPI_VM_SRC:%.c=build/acpi-runtime/%.c.o)
UACPI_WORK_NATIVE_OBJ := $(filter %/runtime/work_queue.c.o %/runtime/work_worker.c.o %/runtime/work_worker_test.c.o %/runtime/sci_test.c.o,$(UACPI_KERNEL_OBJ))
.PHONY: acpi-runtime-vm-kernel
acpi-runtime-vm-kernel: build/acpi-runtime/srvros.elf
build/acpi-runtime/srvros.elf: $(filter-out $(UACPI_KERNEL_OBJ),$(KERNEL_OBJ)) $(UACPI_WORK_NATIVE_OBJ) $(UACPI_VM_OBJ) kernel/linker.ld
	$(LD) -m elf_x86_64 -nostdlib -static -z max-page-size=0x1000 --gc-sections -T kernel/linker.ld $(filter-out kernel/linker.ld,$^) -o $@
build/acpi-runtime/%.c.o: %.c $(ZIG) $(UACPI_HEADERS) Makefile
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -I ports/upstream/uacpi/include -DUACPI_NATIVE_MMIO -c $< -o $@
-include $(UACPI_VM_OBJ:.o=.d)

.PHONY: test-gfx-blit
test-gfx-blit: build/tests/gfx-blit-host$(HOST_EXE) build/tests/gfx-blit-pro121$(HOST_EXE)
	$<
	build/tests/gfx-blit-pro121$(HOST_EXE)
build/tests/gfx-blit-pro121$(HOST_EXE): private BLIT_FLAGS := -DSRVROS_PRO121_PACKED_BLIT
build/tests/gfx-blit-host$(HOST_EXE) build/tests/gfx-blit-pro121$(HOST_EXE): tools/test_gfx_blit.c kernel/src/arch/x86_64/syscall.c $(KERNEL_HEADERS) $(LIMINE_PROTOCOL_DIR)/.ready
	mkdir -p build/tests
	$(HOST_CC) $(BLIT_FLAGS) -std=c11 -O2 -Wall -Wextra -Werror -ffunction-sections -fdata-sections -I shared/include -I kernel/include -I $(LIMINE_PROTOCOL_DIR)/include $< -Wl,--gc-sections -o $@
test-core: test-gfx-blit

.PHONY: test-scheduler-status
test-scheduler-status: build/tests/scheduler-status-host$(HOST_EXE)
	$<
build/tests/scheduler-status-host$(HOST_EXE): tools/test_scheduler_status.c kernel/src/arch/x86_64/syscall.c $(KERNEL_HEADERS) $(LIMINE_PROTOCOL_DIR)/.ready
	mkdir -p build/tests
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -ffunction-sections -fdata-sections -I shared/include -I kernel/include -I $(LIMINE_PROTOCOL_DIR)/include $< -Wl,--gc-sections -o $@
test-core: test-scheduler-status

.PHONY: test-serial-records
test-serial-records:
	$(PYTHON) -m unittest discover -s tools -p test_serial_records.py
test-core: test-serial-records

.PHONY: test-power
test-core: test-power
test-power: build/tests/air72-connected-power$(HOST_EXE) build/tests/air72-park-power$(HOST_EXE)
build/tests/air72-park-power$(HOST_EXE): private HOST_CC += -DSRVROS_AIR72_PARK
build/tests/air72-connected-power$(HOST_EXE) build/tests/air72-park-power$(HOST_EXE): tools/test_air72_connected_power.c kernel/src/air72_connected_power.inc kernel/src/air72_discharge.inc kernel/include/srvros/battery_service.h kernel/include/srvros/power.h kernel/include/srvros/scheduler.h
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -I kernel/include -I shared/include $< -o $@
test-power: test-air72-power-report build/tests/air72-idle-host$(HOST_EXE) build/tests/air72-dim-host$(HOST_EXE)
build/tests/air72-dim-host$(HOST_EXE): tools/test_air72_dim.c kernel/src/drivers/intel_air72_dim.inc userspace/deskd/battery_dim.h shared/include/srvros/battery_abi.h
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -I shared/include $< -o $@
build/tests/air72-idle-host$(HOST_EXE): tools/test_air72_idle.c kernel/src/air72_idle.inc kernel/diagnostics/air72_park.h kernel/src/arch/x86_64/lapic.h
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -I kernel/include $< -o $@
.PHONY: test-air72-power-report
test-air72-power-report:
	$(PYTHON) -B -m unittest discover -s tools -p test_air72_power.py
test-power: build/tests/power-host$(HOST_EXE) build/tests/power-service-host$(HOST_EXE) build/tests/power-platform-host$(HOST_EXE)
	build/tests/power-host$(HOST_EXE)
	build/tests/power-service-host$(HOST_EXE)
	build/tests/air72-connected-power$(HOST_EXE)
	build/tests/air72-park-power$(HOST_EXE)
	build/tests/air72-idle-host$(HOST_EXE)
	build/tests/air72-dim-host$(HOST_EXE)
	build/tests/power-platform-host$(HOST_EXE)
build/tests/power-host$(HOST_EXE): tools/test_power.c kernel/src/drivers/power_core.c kernel/include/srvros/power.h kernel/include/srvros/idle_audit.h
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -I kernel/include tools/test_power.c kernel/src/drivers/power_core.c -o $@
build/tests/power-service-host$(HOST_EXE): tools/test_power_service.c kernel/src/drivers/power.c kernel/src/drivers/power_core.c kernel/include/srvros/power.h $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -I kernel/include -I shared/include tools/test_power_service.c kernel/src/drivers/power_core.c -o $@

.PHONY: test-vm-sockets
test-core: test-vm-sockets
test-vm-sockets:
	$(PYTHON) tools/test_vm_sockets.py

# Explicit battery diagnostic: full uACPI, never the ordinary desktop payload.
UACPI_BATTERY_SRC := $(UACPI_SRC) ports/srvros/uacpi/runtime/battery_event_hold.c ports/srvros/uacpi/runtime/battery_runtime.c ports/srvros/uacpi/runtime/sci_owner.c ports/srvros/uacpi/runtime/ec_query_budget.c ports/srvros/uacpi/runtime/event_io.c
UACPI_BATTERY_OBJ := $(UACPI_BATTERY_SRC:%.c=build/acpi-battery/%.c.o)
.PHONY: acpi-battery-kernel
acpi-battery-kernel: build/acpi-battery/srvros.elf
build/acpi-battery/srvros.elf: $(filter-out $(UACPI_KERNEL_OBJ),$(KERNEL_OBJ)) $(UACPI_WORK_NATIVE_OBJ) $(UACPI_BATTERY_OBJ) build/acpi-battery/ports/srvros/uacpi/runtime/battery_native_platform.c.o kernel/linker.ld
	$(LD) -m elf_x86_64 -nostdlib -static -z max-page-size=0x1000 --gc-sections -T kernel/linker.ld $(filter-out kernel/linker.ld,$^) -o $@
build/acpi-battery/%.c.o: %.c $(ZIG) $(UACPI_HEADERS) $(KERNEL_HEADERS) Makefile
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -I ports/upstream/uacpi/include -DUACPI_NATIVE_MMIO -c $< -o $@
-include $(UACPI_BATTERY_OBJ:.o=.d) build/acpi-battery/ports/srvros/uacpi/runtime/battery_native_platform.c.d
.PHONY: acpi-battery-vm-kernel
acpi-battery-vm-kernel: build/acpi-battery/vm.elf
build/acpi-battery/vm.elf: $(filter-out $(UACPI_KERNEL_OBJ),$(KERNEL_OBJ)) $(UACPI_WORK_NATIVE_OBJ) $(UACPI_BATTERY_OBJ) build/acpi-battery/ports/srvros/uacpi/runtime/battery_vm_platform.c.o kernel/linker.ld
	$(LD) -m elf_x86_64 -nostdlib -static -z max-page-size=0x1000 --gc-sections -T kernel/linker.ld $(filter-out kernel/linker.ld,$^) -o $@
-include build/acpi-battery/ports/srvros/uacpi/runtime/battery_vm_platform.c.d
.PHONY: test-battery-native-policy
test-core: test-battery-native-policy
test-battery-native-policy: build/tests/battery-native-policy$(HOST_EXE)
	$<
build/tests/battery-native-policy$(HOST_EXE): tools/test_battery_native_policy.c ports/srvros/uacpi/runtime/battery_native_policy.h ports/srvros/uacpi/runtime/battery_bounded_policy.h
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror $< -o $@

.PHONY: test-battery-event-hold
test-core: test-battery-event-hold
test-battery-event-hold: build/tests/battery-event-hold$(HOST_EXE)
	$<
build/tests/battery-event-hold$(HOST_EXE): tools/test_battery_event_hold.c ports/srvros/uacpi/runtime/battery_event_hold.c ports/srvros/uacpi/runtime/battery_event_hold.h
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror $(filter %.c,$^) -o $@

.PHONY: test-battery-transition
test-core: test-battery-transition
test-battery-transition: build/tests/battery-transition$(HOST_EXE)
	$<
	$(PYTHON) tools/test_battery_smbus_transition_records.py
build/tests/battery-transition$(HOST_EXE): tools/test_battery_transition.c ports/srvros/uacpi/runtime/battery_transition.h kernel/include/srvros/sbs_sample.h
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -I kernel/include -I shared/include $< -o $@

.PHONY: test-battery-cache
test-core: test-battery-cache
test-battery-cache: build/tests/battery-cache$(HOST_EXE)
	$<
build/tests/battery-cache$(HOST_EXE): tools/test_battery_cache.c kernel/src/drivers/battery_cache.c kernel/include/srvros/battery_cache.h kernel/include/srvros/battery_service.h kernel/include/srvros/sbs_sample.h
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -I kernel/include -I shared/include $(filter %.c,$^) -o $@

.PHONY: test-exfat-scratch
test-exfat-scratch: build/tests/exfat-driver$(HOST_EXE)
	$(PYTHON) tools/test_exfat_bitmap.py
	$(PYTHON) tools/test_exfat_allocation_check.py
	$(PYTHON) tools/exfat_scratch_test.py
test-core: test-exfat-scratch

.PHONY: test-sci-observe
test-core: test-sci-observe
test-sci-observe: build/tests/sci-observe-host$(HOST_EXE)
	$<
build/tests/sci-observe-host$(HOST_EXE): tools/test_sci_observe.c ports/srvros/uacpi/runtime/sci_observe.h
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror $< -o $@

.PHONY: test-sci-observe-records
test-core: test-sci-observe-records
test-sci-observe-records:
	$(PYTHON) tools/test_sci_observe_records.py

.PHONY: test-lapic-snapshot
test-core: test-lapic-snapshot
test-lapic-snapshot: build/tests/lapic-snapshot-host$(HOST_EXE)
	$<
build/tests/lapic-snapshot-host$(HOST_EXE): tools/test_lapic_snapshot.c kernel/src/arch/x86_64/lapic.c kernel/src/arch/x86_64/lapic.h $(KERNEL_HEADERS) $(LIMINE_PROTOCOL_DIR)/.ready
	@mkdir -p $(@D)
	$(HOST_CC) -std=gnu11 -O2 -Wall -Wextra -Werror -I kernel/include -I shared/include -I $(LIMINE_PROTOCOL_DIR)/include $< -o $@

.PHONY: test-mt76-probe
test-core: test-mt76-probe
test-mt76-probe: build/tests/mt76-probe-host$(HOST_EXE)
	$<
	$(PYTHON) tools/test_wifi_usb_inventory.py
build/tests/mt76-probe-host$(HOST_EXE): tools/test_mt76_probe.c kernel/src/drivers/mt76_probe.c kernel/include/srvros/mt76_probe.h
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -I kernel/include tools/test_mt76_probe.c kernel/src/drivers/mt76_probe.c -o $@

.PHONY: test-irq-completion
test-core: test-irq-completion
test-irq-completion: build/tests/irq-completion-host$(HOST_EXE)
	$<
build/tests/irq-completion-host$(HOST_EXE): tools/test_irq_completion.c kernel/src/irq_handlers.c kernel/src/arch/x86_64/irq.c $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(HOST_CC) -std=gnu11 -O2 -Wall -Wextra -Werror -I kernel/include -I shared/include $< -o $@

.PHONY: test-ec-query-rearm
test-core: test-ec-query-rearm
test-ec-query-rearm: build/tests/ec-query-rearm-host$(HOST_EXE)
	$<
build/tests/ec-query-rearm-host$(HOST_EXE): tools/test_ec_query_rearm.c ports/srvros/uacpi/runtime/ec_query_rearm.h
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror $< -o $@

.PHONY: test-battery-desktop-records
test-core: test-battery-desktop-records
test-battery-desktop-records:
	$(PYTHON) tools/test_battery_desktop_records.py

.PHONY: test-wifi-firmware-audit
test-core: test-wifi-firmware-audit
test-wifi-firmware-audit:
	$(PYTHON) tools/test_wifi_firmware_audit.py

.PHONY: test-mt76-bringup
test-core: test-mt76-bringup
test-mt76-bringup: build/tests/mt76-bringup-host$(HOST_EXE)
	$<
build/tests/mt76-bringup-host$(HOST_EXE): tools/test_mt76_bringup.c kernel/src/drivers/mt76_bringup.c kernel/src/drivers/mt76_probe.c kernel/include/srvros/mt76_bringup.h kernel/include/srvros/mt76_probe.h
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -I kernel/include tools/test_mt76_bringup.c kernel/src/drivers/mt76_bringup.c kernel/src/drivers/mt76_probe.c -o $@

.PHONY: test-mt76-upload test-wifi-calibration-audit
test-core: test-mt76-upload test-wifi-calibration-audit
test-wifi-calibration-audit:
	$(PYTHON) tools/test_wifi_calibration_audit.py
test-mt76-upload: build/tests/mt76-upload-host$(HOST_EXE)
	$<
build/tests/mt76-upload-host$(HOST_EXE): tools/test_mt76_upload.c kernel/src/drivers/mt76_bringup.c kernel/src/drivers/mt76_probe.c kernel/include/srvros/mt76_bringup.h kernel/include/srvros/mt76_probe.h
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -I kernel/include tools/test_mt76_upload.c kernel/src/drivers/mt76_bringup.c kernel/src/drivers/mt76_probe.c -o $@

.PHONY: test-mt76-prepare test-wifi-firmware-package
test-core: test-mt76-prepare test-wifi-firmware-package
test-wifi-firmware-package:
	$(PYTHON) tools/test_wifi_firmware_package.py
test-mt76-prepare: build/tests/mt76-prepare-host$(HOST_EXE)
	$<
build/tests/mt76-prepare-host$(HOST_EXE): tools/test_mt76_prepare.c kernel/src/drivers/mt76_bringup.c kernel/src/drivers/mt76_probe.c kernel/include/srvros/mt76_bringup.h kernel/include/srvros/mt76_probe.h
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -I kernel/include tools/test_mt76_prepare.c kernel/src/drivers/mt76_bringup.c kernel/src/drivers/mt76_probe.c -o $@

.PHONY: test-battery-view
test-core: test-battery-view
test-battery-view: build/tests/battery-view$(HOST_EXE)
	$<
build/tests/battery-view$(HOST_EXE): tools/test_battery_view.c kernel/src/drivers/battery_cache.c userspace/widgets/src/battery.c userspace/widgets/include/srvros/desk_battery.h kernel/include/srvros/battery_snapshot.h shared/include/srvros/battery_abi.h shared/include/srvros/battery_control_abi.h
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -I kernel/include -I shared/include -I userspace/widgets/include tools/test_battery_view.c kernel/src/drivers/battery_cache.c userspace/widgets/src/battery.c -o $@

.PHONY: test-mt76-firmware
test-core: test-mt76-firmware
test-mt76-firmware: build/tests/mt76-firmware-host$(HOST_EXE)
	$<
build/tests/mt76-firmware-host$(HOST_EXE): tools/test_mt76_firmware.c kernel/src/initramfs.c kernel/src/sha256.c kernel/src/drivers/mt76_firmware.c kernel/src/drivers/mt76_probe.c kernel/include/srvros/sha256.h kernel/include/srvros/mt76_bringup.h
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -I kernel/include $< kernel/src/initramfs.c kernel/src/sha256.c kernel/src/drivers/mt76_firmware.c kernel/src/drivers/mt76_probe.c -o $@

.PHONY: test-mt76-mcu test-wifi-channel-policy
test-core: test-mt76-mcu test-wifi-channel-policy
test-wifi-channel-policy:
	$(PYTHON) tools/test_wifi_channel_policy.py
test-mt76-mcu: build/tests/mt76-mcu-host$(HOST_EXE)
	$<
build/tests/mt76-mcu-host$(HOST_EXE): tools/test_mt76_mcu.c kernel/src/drivers/mt76_mcu.c kernel/include/srvros/mt76_mcu.h
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -I kernel/include tools/test_mt76_mcu.c kernel/src/drivers/mt76_mcu.c -o $@

.PHONY: test-mt76-radio
test-core: test-mt76-radio
test-mt76-radio: build/tests/mt76-radio-host$(HOST_EXE)
	$<
build/tests/mt76-radio-host$(HOST_EXE): tools/test_mt76_radio.c kernel/src/drivers/mt76_radio.c kernel/include/srvros/mt76_radio.h kernel/include/srvros/mt76_bringup.h
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -I kernel/include tools/test_mt76_radio.c kernel/src/drivers/mt76_radio.c -o $@

.PHONY: test-mt76-mac
test-core: test-mt76-mac
test-mt76-mac: build/tests/mt76-mac-host$(HOST_EXE)
	$<
build/tests/mt76-mac-host$(HOST_EXE): tools/test_mt76_mac.c kernel/src/drivers/mt76_mcu.c kernel/include/srvros/mt76_mcu.h
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -I kernel/include tools/test_mt76_mac.c kernel/src/drivers/mt76_mcu.c -o $@

.PHONY: test-battery-control
test-core: test-battery-control
test-battery-control: build/tests/battery-control$(HOST_EXE)
	$<
build/tests/battery-control$(HOST_EXE): tools/test_battery_control.c kernel/src/drivers/battery_control_policy.c kernel/include/srvros/battery_control.h kernel/include/srvros/battery_service.h shared/include/srvros/battery_control_abi.h
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -I kernel/include -I shared/include tools/test_battery_control.c kernel/src/drivers/battery_control_policy.c -o $@

.PHONY: test-battery-controls-records
test-core: test-battery-controls-records
test-battery-controls-records:
	$(PYTHON) tools/test_battery_controls_records.py
	$(PYTHON) tools/test_battery_workspace_controls_records.py
	$(PYTHON) tools/test_battery_control_files_records.py
	$(PYTHON) tools/test_battery_home_records.py
	$(PYTHON) tools/test_battery_home_desktop_records.py

.PHONY: test-battery-reset-policy
test-core: test-battery-reset-policy
test-battery-reset-policy: build/tests/battery-reset-policy$(HOST_EXE)
	$<
build/tests/battery-reset-policy$(HOST_EXE): tools/test_battery_reset_policy.c ports/srvros/uacpi/runtime/battery_reset_policy.h
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror $< -o $@

.PHONY: test-battery-recovery-resources
test-core: test-battery-recovery-resources
test-battery-recovery-resources: build/tests/battery-recovery-resources$(HOST_EXE)
	$<
build/tests/battery-recovery-resources$(HOST_EXE): tools/test_battery_recovery_resources.c ports/srvros/uacpi/runtime/battery_recovery_resources.h kernel/include/srvros/ec_transport.h
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -I kernel/include $< -o $@

.PHONY: test-battery-query
test-core: test-battery-query
test-battery-query: build/tests/battery-query-receipt$(HOST_EXE)
	$<
	$(PYTHON) tools/test_battery_query_records.py
	$(PYTHON) tools/test_battery_native_query_records.py
build/tests/battery-query-receipt$(HOST_EXE): tools/test_battery_query_receipt.c ports/srvros/uacpi/runtime/battery_query_receipt.h ports/srvros/uacpi/runtime/battery_query_policy.h
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror $< -o $@

.PHONY: test-battery-smbus-records
test-core: test-battery-smbus-records
test-battery-smbus-records:
	$(PYTHON) tools/test_battery_smbus_records.py

.PHONY: test-battery-native-smbus-records
test-core: test-battery-native-smbus-records
test-battery-native-smbus-records:
	$(PYTHON) tools/test_battery_native_smbus_records.py
	$(PYTHON) tools/test_battery_smbus_workspace_records.py
	$(PYTHON) tools/test_battery_smbus_files_records.py

.PHONY: test-battery-event-accounting
test-core: test-battery-event-accounting
test-battery-event-accounting: build/tests/battery-event-accounting$(HOST_EXE)
	$<
	$(PYTHON) tools/test_battery_monitor_records.py
build/tests/battery-event-accounting$(HOST_EXE): tools/test_battery_event_accounting.c ports/srvros/uacpi/runtime/battery_event_accounting.h
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror $< -o $@

.PHONY: test-mt76-format
test-core: test-mt76-format
test-mt76-format: build/tests/mt76-format-host$(HOST_EXE)
	$<
build/tests/mt76-format-host$(HOST_EXE): tools/test_mt76_format.c kernel/src/drivers/mt76_mcu.c kernel/include/srvros/mt76_mcu.h
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -I kernel/include tools/test_mt76_format.c kernel/src/drivers/mt76_mcu.c -o $@

.PHONY: test-mt76-bbp
test-core: test-mt76-bbp
test-mt76-bbp: build/tests/mt76-bbp-host$(HOST_EXE)
	$<
build/tests/mt76-bbp-host$(HOST_EXE): tools/test_mt76_bbp.c kernel/src/drivers/mt76_radio.c kernel/include/srvros/mt76_radio.h
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -I kernel/include tools/test_mt76_bbp.c kernel/src/drivers/mt76_radio.c -o $@

.PHONY: test-mt76-bbp-core
test-core: test-mt76-bbp-core
test-mt76-bbp-core: build/tests/mt76-bbp-core-host$(HOST_EXE)
	$<
build/tests/mt76-bbp-core-host$(HOST_EXE): tools/test_mt76_bbp_core.c kernel/src/drivers/mt76_mcu.c kernel/include/srvros/mt76_mcu.h
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -I kernel/include tools/test_mt76_bbp_core.c kernel/src/drivers/mt76_mcu.c -o $@

.PHONY: test-mt76-bbp-front
test-core: test-mt76-bbp-front
test-mt76-bbp-front: build/tests/mt76-bbp-front-host$(HOST_EXE)
	$<
build/tests/mt76-bbp-front-host$(HOST_EXE): tools/test_mt76_bbp_front.c kernel/src/drivers/mt76_mcu.c kernel/include/srvros/mt76_mcu.h
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -I kernel/include tools/test_mt76_bbp_front.c kernel/src/drivers/mt76_mcu.c -o $@

.PHONY: test-mt76-bbp-agc
test-core: test-mt76-bbp-agc
test-mt76-bbp-agc: build/tests/mt76-bbp-agc-host$(HOST_EXE)
	$<
build/tests/mt76-bbp-agc-host$(HOST_EXE): tools/test_mt76_bbp_agc.c kernel/src/drivers/mt76_mcu.c kernel/include/srvros/mt76_mcu.h
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -I kernel/include tools/test_mt76_bbp_agc.c kernel/src/drivers/mt76_mcu.c -o $@

.PHONY: test-mt76-bbp-batch
test-core: test-mt76-bbp-batch
test-mt76-bbp-batch: build/tests/mt76-bbp-batch-host$(HOST_EXE)
	$<
build/tests/mt76-bbp-batch-host$(HOST_EXE): tools/test_mt76_bbp_batch.c kernel/src/drivers/mt76_mcu.c kernel/include/srvros/mt76_mcu.h
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -I kernel/include tools/test_mt76_bbp_batch.c kernel/src/drivers/mt76_mcu.c -o $@

.PHONY: test-mt76-compact
test-core: test-mt76-compact
test-mt76-compact: build/tests/mt76-compact-host$(HOST_EXE)
	$<
build/tests/mt76-compact-host$(HOST_EXE): tools/test_mt76_compact.c kernel/src/drivers/mt76_mcu.c kernel/include/srvros/mt76_mcu.h
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -I kernel/include tools/test_mt76_compact.c kernel/src/drivers/mt76_mcu.c -o $@

.PHONY: test-process-lifetime
test-core: test-process-lifetime
test-process-lifetime: build/tests/process-lifetime-host$(HOST_EXE)
	$<
build/tests/process-lifetime-host$(HOST_EXE): tools/test_process_lifetime.c kernel/src/process.c $(KERNEL_HEADERS) $(LIMINE_PROTOCOL_DIR)/.ready
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -ffunction-sections -fdata-sections -I kernel/include -I shared/include -I $(LIMINE_PROTOCOL_DIR)/include $< -Wl,--gc-sections -o $@

LIFETIMEPROBE_OBJ := build/userspace/lifetimeprobe/lifetimeprobe.c.o
$(USER_LIFETIMEPROBE): $(ZIG) $(USER_CRT0_OBJ) $(LIFETIMEPROBE_OBJ) $(USER_LIB_OBJ) userspace/app.ld
	$(LD) $(USER_APP_LDFLAGS) $(USER_CRT0_OBJ) $(LIFETIMEPROBE_OBJ) $(USER_LIB_OBJ) -o $@
-include $(LIFETIMEPROBE_OBJ:.o=.d)

SCOPEPROBE_OBJ := build/userspace/scopeprobe/scopeprobe.c.o
$(USER_SCOPEPROBE): $(ZIG) $(USER_CRT0_OBJ) $(SCOPEPROBE_OBJ) $(USER_LIB_OBJ) userspace/app.ld
	$(LD) $(USER_APP_LDFLAGS) $(USER_CRT0_OBJ) $(SCOPEPROBE_OBJ) $(USER_LIB_OBJ) -o $@
-include $(SCOPEPROBE_OBJ:.o=.d)

LOCAL_AUTH_OBJ := $(addprefix build/userspace/localauth/,accounts.c.o console.c.o crypto.c.o vendor/monocypher.c.o)
LOCAL_AUTH_DESKTOP := build/userspace/localauth/desktop_login.c.o
LOCAL_AUTH_SIGNIN := build/userspace/localauth/signin.c.o $(LOCAL_AUTH_DESKTOP)
LOCAL_AUTH_ENROLL := build/userspace/localauth/enroll.c.o $(LOCAL_AUTH_DESKTOP)
LOCAL_AUTH_SESSION := build/userspace/localauth/session.c.o
LOCAL_AUTH_RESET_TEST_OBJ := $(addprefix build/userspace/localauth/,accounts-reset-test.o enroll-reset-test.o)

build/userspace/localauth/desktop_login.c.o: USER_CFLAGS += -I $(DESK_WIDGETS_INCLUDE)
$(USER_LOCAL_SIGNIN): $(LOCAL_AUTH_SIGNIN) $(LOCAL_AUTH_OBJ) $(DESK_WIDGETS_A) $(USER_CRT0_OBJ) $(USER_LIB_OBJ) $(ZIG) userspace/app.ld
	$(LD) $(USER_APP_LDFLAGS) $(USER_CRT0_OBJ) $(LOCAL_AUTH_SIGNIN) $(LOCAL_AUTH_OBJ) $(DESK_WIDGETS_A) $(USER_LIB_OBJ) -o $@

$(USER_LOCAL_ENROLL): $(LOCAL_AUTH_ENROLL) $(LOCAL_AUTH_OBJ) $(DESK_WIDGETS_A) $(USER_CRT0_OBJ) $(USER_LIB_OBJ) $(ZIG) userspace/app.ld
	$(LD) $(USER_APP_LDFLAGS) $(USER_CRT0_OBJ) $(LOCAL_AUTH_ENROLL) $(LOCAL_AUTH_OBJ) $(DESK_WIDGETS_A) $(USER_LIB_OBJ) -o $@

$(USER_LOCAL_SESSION): $(LOCAL_AUTH_SESSION) $(USER_CRT0_OBJ) $(USER_LIB_OBJ) $(ZIG) userspace/app.ld
	$(LD) $(USER_APP_LDFLAGS) $(USER_CRT0_OBJ) $(LOCAL_AUTH_SESSION) $(USER_LIB_OBJ) -o $@

build/userspace/test_local_signin_session.elf: userspace/localauth/session.c $(USER_CRT0_OBJ) $(USER_LIB_OBJ) $(ZIG) userspace/app.ld
	mkdir -p $(@D)
	$(CC) $(USER_CFLAGS) -DLOCAL_AUTH_VM_TEST -c $< -o build/userspace/test_local_signin_session.o
	$(LD) $(USER_APP_LDFLAGS) $(USER_CRT0_OBJ) build/userspace/test_local_signin_session.o $(USER_LIB_OBJ) -o $@

build/userspace/localauth/%-reset-test.o: userspace/localauth/%.c $(ZIG)
	mkdir -p $(@D)
	$(CC) $(USER_CFLAGS) -DLOCAL_AUTH_ACCOUNT_VM_TEST -c $< -o $@

LOCAL_AUTH_RESET_TEST_SUPPORT := $(filter-out build/userspace/localauth/accounts.c.o,$(LOCAL_AUTH_OBJ))
build/userspace/test_local_auth_reset.elf: $(LOCAL_AUTH_RESET_TEST_OBJ) $(LOCAL_AUTH_RESET_TEST_SUPPORT) $(USER_CRT0_OBJ) $(USER_LIB_OBJ) $(ZIG) userspace/app.ld
	$(LD) $(USER_APP_LDFLAGS) $(USER_CRT0_OBJ) $(LOCAL_AUTH_RESET_TEST_OBJ) $(LOCAL_AUTH_RESET_TEST_SUPPORT) $(USER_LIB_OBJ) -o $@

-include $(LOCAL_AUTH_OBJ:.o=.d) $(LOCAL_AUTH_SIGNIN:.o=.d) $(LOCAL_AUTH_ENROLL:.o=.d) $(LOCAL_AUTH_SESSION:.o=.d) $(LOCAL_AUTH_RESET_TEST_OBJ:.o=.d)

.PHONY: test-local-auth-crypto
test-core: test-local-auth-crypto
test-local-auth-crypto: build/tests/local-auth-crypto-host$(HOST_EXE)
	$<

build/tests/local-auth-crypto-host$(HOST_EXE): tools/test_local_auth_crypto.c userspace/localauth/crypto.c userspace/localauth/crypto.h userspace/localauth/vendor/monocypher.c userspace/localauth/vendor/monocypher.h
	@mkdir -p $(@D)
	$(HOST_CC) -std=gnu11 -O2 -Wall -Wextra -Werror $< userspace/localauth/vendor/monocypher.c -o $@

.PHONY: test-desktop-battery-trial
test-core: test-desktop-battery-trial
test-desktop-battery-trial: build/tests/desktop-battery-trial$(HOST_EXE)
	$<
build/tests/desktop-battery-trial$(HOST_EXE): tools/test_desktop_battery_trial.c userspace/deskd/battery_trial.h shared/include/srvros/battery_abi.h
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -I shared/include $< -o $@

.PHONY: test-battery-preflight
test-core: test-battery-preflight
test-battery-preflight: build/tests/battery-preflight-host$(HOST_EXE)
	$<
build/tests/battery-preflight-host$(HOST_EXE): tools/test_battery_preflight.c kernel/src/drivers/laptop_probe.c kernel/include/srvros/laptop_probe.h kernel/include/srvros/display_profile.h $(LIMINE_PROTOCOL_DIR)/.ready
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -ffunction-sections -fdata-sections -Wl,--gc-sections -I kernel/include -I shared/include -I $(LIMINE_PROTOCOL_DIR)/include tools/test_battery_preflight.c -o $@

# Air6,1 is a separate five-sample diagnostic binary, never a desktop profile.
.PHONY: acpi-air61-battery-kernel
acpi-air61-battery-kernel: build/acpi-air61-battery/srvros.elf
build/acpi-air61-battery/srvros.elf: $(filter-out $(UACPI_KERNEL_OBJ),$(KERNEL_OBJ)) $(UACPI_WORK_NATIVE_OBJ) $(UACPI_BATTERY_OBJ) build/acpi-air61-battery/battery_native_platform.o kernel/linker.ld
	$(LD) -m elf_x86_64 -nostdlib -static -z max-page-size=0x1000 --gc-sections -T kernel/linker.ld $(filter-out kernel/linker.ld,$^) -o $@
build/acpi-air61-battery/battery_native_platform.o: ports/srvros/uacpi/runtime/battery_native_platform.c $(ZIG) $(UACPI_HEADERS) $(KERNEL_HEADERS) Makefile
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -I ports/upstream/uacpi/include -DUACPI_NATIVE_MMIO -DSRVROS_BATTERY_AIR61 -c $< -o $@
-include build/acpi-air61-battery/battery_native_platform.d

# First Air7,1 diagnostic shares the runtime but has a separate platform gate.
.PHONY: acpi-air71-battery-kernel
acpi-air71-battery-kernel: build/acpi-air71-battery/srvros.elf
build/acpi-air71-battery/srvros.elf: $(filter-out $(UACPI_KERNEL_OBJ),$(KERNEL_OBJ)) $(UACPI_WORK_NATIVE_OBJ) $(UACPI_BATTERY_OBJ) build/acpi-air71-battery/battery_native_platform.o kernel/linker.ld
	$(LD) -m elf_x86_64 -nostdlib -static -z max-page-size=0x1000 --gc-sections -T kernel/linker.ld $(filter-out kernel/linker.ld,$^) -o $@
build/acpi-air71-battery/battery_native_platform.o: ports/srvros/uacpi/runtime/battery_native_platform.c $(ZIG) $(UACPI_HEADERS) $(KERNEL_HEADERS) Makefile
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -I ports/upstream/uacpi/include -DUACPI_NATIVE_MMIO -DSRVROS_BATTERY_AIR71 -c $< -o $@
-include build/acpi-air71-battery/battery_native_platform.d

.PHONY: test-air61-battery-policy
test-core: test-air61-battery-policy
test-air61-battery-policy: build/tests/air61-battery-policy$(HOST_EXE)
	$<
build/tests/air61-battery-policy$(HOST_EXE): tools/test_battery_native_policy.c ports/srvros/uacpi/runtime/battery_native_policy.h ports/srvros/uacpi/runtime/battery_bounded_policy.h
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -DSRVROS_BATTERY_AIR61 $< -o $@

.PHONY: test-air61-battery-profile
test-core: test-air61-battery-profile
test-air61-battery-profile: build/tests/air61-battery-profile$(HOST_EXE)
	$<
test-core: test-air71-battery-profile
.PHONY: test-air71-battery-profile
test-air71-battery-profile: build/tests/air71-battery-profile$(HOST_EXE)
	$<
build/tests/air71-battery-profile$(HOST_EXE): private AIR_BATTERY_FLAGS := -DSRVROS_BATTERY_AIR71
build/tests/air71-battery-profile$(HOST_EXE) build/tests/air61-battery-profile$(HOST_EXE): tools/test_air61_battery_profile.c ports/srvros/uacpi/runtime/battery_native_platform.c $(UACPI_HEADERS) $(KERNEL_HEADERS) $(LIMINE_PROTOCOL_DIR)/.ready
	@mkdir -p $(@D)
	$(HOST_CC) $(AIR_BATTERY_FLAGS) -std=c11 -O2 -Wall -Wextra -Werror -Wno-misleading-indentation -ffunction-sections -fdata-sections -I kernel/include -I shared/include -I $(LIMINE_PROTOCOL_DIR)/include -I ports/upstream/uacpi/include $< -Wl,--gc-sections -o $@

.PHONY: test-battery-failure-display
test-core: test-battery-failure-display
test-battery-failure-display: build/tests/battery-failure-display$(HOST_EXE)
	$<
build/tests/battery-failure-display$(HOST_EXE): tools/test_battery_failure_display.c ports/srvros/uacpi/runtime/battery_failure_display.h
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror $< -o $@

.PHONY: test-log-archive
test-core: test-log-archive
test-log-archive:
	$(PYTHON) tools/test_hardware_log_archive.py

.PHONY: acpi-air61-battery-vm-kernel
acpi-air61-battery-vm-kernel: build/acpi-air61-battery/vm.elf
build/acpi-air61-battery/vm.elf: $(filter-out $(UACPI_KERNEL_OBJ),$(KERNEL_OBJ)) $(UACPI_WORK_NATIVE_OBJ) $(UACPI_BATTERY_OBJ) build/acpi-air61-battery/battery_vm_platform.o kernel/linker.ld
	$(LD) -m elf_x86_64 -nostdlib -static -z max-page-size=0x1000 --gc-sections -T kernel/linker.ld $(filter-out kernel/linker.ld,$^) -o $@
build/acpi-air61-battery/battery_vm_platform.o: ports/srvros/uacpi/runtime/battery_vm_platform.c $(ZIG) $(UACPI_HEADERS) $(KERNEL_HEADERS) Makefile
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -I ports/upstream/uacpi/include -DUACPI_NATIVE_MMIO -DSRVROS_BATTERY_AIR61 -c $< -o $@
-include build/acpi-air61-battery/battery_vm_platform.d

.PHONY: acpi-air71-battery-vm-kernel
acpi-air71-battery-vm-kernel: build/acpi-air71-battery/vm.elf
build/acpi-air71-battery/vm.elf: $(filter-out $(UACPI_KERNEL_OBJ),$(KERNEL_OBJ)) $(UACPI_WORK_NATIVE_OBJ) $(UACPI_BATTERY_OBJ) build/acpi-air71-battery/battery_vm_platform.o kernel/linker.ld
	$(LD) -m elf_x86_64 -nostdlib -static -z max-page-size=0x1000 --gc-sections -T kernel/linker.ld $(filter-out kernel/linker.ld,$^) -o $@
build/acpi-air71-battery/battery_vm_platform.o: ports/srvros/uacpi/runtime/battery_vm_platform.c $(ZIG) $(UACPI_HEADERS) $(KERNEL_HEADERS) Makefile
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -I ports/upstream/uacpi/include -DUACPI_NATIVE_MMIO -DSRVROS_BATTERY_AIR71 -c $< -o $@
-include build/acpi-air71-battery/battery_vm_platform.d

.PHONY: test-scheduler-activity
test-scheduler-activity:
	$(PYTHON) tools/test_scheduler_activity.py
test-core: test-scheduler-activity

.PHONY: test-storage-wait-result
test-core: test-storage-wait-result
test-storage-wait-result:
	$(PYTHON) tools/test_storage_wait_result.py

.PHONY: test-tcp-accept
test-core: test-tcp-accept
test-tcp-accept: build/tests/tcp-accept-host$(HOST_EXE)
	$<
build/tests/tcp-accept-host$(HOST_EXE): tools/test_tcp_accept.c kernel/src/net.c $(KERNEL_HEADERS) tools/net_bounded_legacy_stubs.c
	mkdir -p build/tests
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -ffunction-sections -fdata-sections -I shared/include -I kernel/include -I $(LIMINE_PROTOCOL_DIR)/include $< tools/net_bounded_legacy_stubs.c -Wl,--gc-sections -o $@

.PHONY: test-e1000-rx
test-core: test-e1000-rx
test-e1000-rx: build/tests/e1000-rx-host$(HOST_EXE)
	$<
build/tests/e1000-rx-host$(HOST_EXE): tools/test_e1000_rx.c kernel/src/drivers/e1000.c $(KERNEL_HEADERS)
	mkdir -p build/tests
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -ffunction-sections -fdata-sections -I shared/include -I kernel/include -I $(LIMINE_PROTOCOL_DIR)/include $< -Wl,--gc-sections -o $@

.PHONY: test-mt76-rf-probe
test-core: test-mt76-rf-probe
test-mt76-rf-probe: build/tests/mt76-rf-probe-host$(HOST_EXE)
	build/tests/mt76-rf-probe-host$(HOST_EXE)
build/tests/mt76-rf-probe-host$(HOST_EXE): tools/test_mt76_rf_probe.c kernel/src/drivers/mt76_mcu.c kernel/include/srvros/mt76_mcu.h
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -I kernel/include $< kernel/src/drivers/mt76_mcu.c -o $@

.PHONY: test-mt76-rf-central
test-core: test-mt76-rf-central
test-mt76-rf-central: build/tests/mt76-rf-central-host$(HOST_EXE)
	build/tests/mt76-rf-central-host$(HOST_EXE)
build/tests/mt76-rf-central-host$(HOST_EXE): tools/test_mt76_rf_central.c kernel/src/drivers/mt76_mcu.c kernel/include/srvros/mt76_mcu.h
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -I kernel/include $< kernel/src/drivers/mt76_mcu.c -o $@

.PHONY: test-mt76-rf-six
test-core: test-mt76-rf-six
test-mt76-rf-six: build/tests/mt76-rf-six-host$(HOST_EXE)
	build/tests/mt76-rf-six-host$(HOST_EXE)
build/tests/mt76-rf-six-host$(HOST_EXE): tools/test_mt76_rf_six.c kernel/src/drivers/mt76_mcu.c kernel/include/srvros/mt76_mcu.h
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -I kernel/include $< kernel/src/drivers/mt76_mcu.c -o $@

.PHONY: test-mt76-rf-csr
test-core: test-mt76-rf-csr
test-mt76-rf-csr: build/tests/mt76-rf-csr-host$(HOST_EXE)
	build/tests/mt76-rf-csr-host$(HOST_EXE)
build/tests/mt76-rf-csr-host$(HOST_EXE): tools/test_mt76_rf_csr.c kernel/src/drivers/mt76_mcu.c kernel/include/srvros/mt76_mcu.h
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -I kernel/include $< kernel/src/drivers/mt76_mcu.c -o $@

.PHONY: test-mt76-rf-write
test-core: test-mt76-rf-write
test-mt76-rf-write: build/tests/mt76-rf-write-host$(HOST_EXE)
	build/tests/mt76-rf-write-host$(HOST_EXE)
build/tests/mt76-rf-write-host$(HOST_EXE): tools/test_mt76_rf_write.c kernel/src/drivers/mt76_mcu.c kernel/include/srvros/mt76_mcu.h
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -I kernel/include $< kernel/src/drivers/mt76_mcu.c -o $@

.PHONY: test-mt76-rf-state
test-core: test-mt76-rf-state
test-mt76-rf-state: build/tests/mt76-rf-state-host$(HOST_EXE)
	build/tests/mt76-rf-state-host$(HOST_EXE)
build/tests/mt76-rf-state-host$(HOST_EXE): tools/test_mt76_rf_state.c kernel/src/drivers/mt76_mcu.c kernel/include/srvros/mt76_mcu.h
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -I kernel/include $< kernel/src/drivers/mt76_mcu.c -o $@

.PHONY: test-mt76-rf-table
test-core: test-mt76-rf-table
test-mt76-rf-table: build/tests/mt76-rf-table-host$(HOST_EXE)
	build/tests/mt76-rf-table-host$(HOST_EXE)
build/tests/mt76-rf-table-host$(HOST_EXE): tools/test_mt76_rf_table.c kernel/src/drivers/mt76_mcu.c kernel/include/srvros/mt76_mcu.h
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -I kernel/include $< kernel/src/drivers/mt76_mcu.c -o $@

.PHONY: test-mt76-rf-bank5
test-core: test-mt76-rf-bank5
test-mt76-rf-bank5: build/tests/mt76-rf-bank5-host$(HOST_EXE)
	build/tests/mt76-rf-bank5-host$(HOST_EXE)
build/tests/mt76-rf-bank5-host$(HOST_EXE): tools/test_mt76_rf_bank5.c kernel/src/drivers/mt76_mcu.c kernel/include/srvros/mt76_mcu.h
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -I kernel/include $< kernel/src/drivers/mt76_mcu.c -o $@

.PHONY: test-mt76-rf-bank6
test-core: test-mt76-rf-bank6
test-mt76-rf-bank6: build/tests/mt76-rf-bank6-host$(HOST_EXE)
	build/tests/mt76-rf-bank6-host$(HOST_EXE)
build/tests/mt76-rf-bank6-host$(HOST_EXE): tools/test_mt76_rf_bank6.c kernel/src/drivers/mt76_mcu.c kernel/include/srvros/mt76_mcu.h
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -I kernel/include $< kernel/src/drivers/mt76_mcu.c -o $@

.PHONY: test-mt76-rf-vga
test-core: test-mt76-rf-vga
test-mt76-rf-vga: build/tests/mt76-rf-vga-host$(HOST_EXE)
	build/tests/mt76-rf-vga-host$(HOST_EXE)
build/tests/mt76-rf-vga-host$(HOST_EXE): tools/test_mt76_rf_vga.c kernel/src/drivers/mt76_mcu.c kernel/include/srvros/mt76_mcu.h
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -I kernel/include $< kernel/src/drivers/mt76_mcu.c -o $@

.PHONY: test-mt76-rf-g20
test-core: test-mt76-rf-g20
test-mt76-rf-g20: build/tests/mt76-rf-g20-host$(HOST_EXE)
	build/tests/mt76-rf-g20-host$(HOST_EXE)
build/tests/mt76-rf-g20-host$(HOST_EXE): tools/test_mt76_rf_g20.c kernel/src/drivers/mt76_mcu.c kernel/include/srvros/mt76_mcu.h
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -I kernel/include $< kernel/src/drivers/mt76_mcu.c -o $@

.PHONY: test-mt76-rf-trim
test-core: test-mt76-rf-trim
test-mt76-rf-trim: build/tests/mt76-rf-trim-host$(HOST_EXE)
	build/tests/mt76-rf-trim-host$(HOST_EXE)
build/tests/mt76-rf-trim-host$(HOST_EXE): tools/test_mt76_rf_trim.c kernel/src/drivers/mt76_mcu.c kernel/include/srvros/mt76_mcu.h
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -I kernel/include $< kernel/src/drivers/mt76_mcu.c -o $@

.PHONY: test-mt76-rf-cal
test-core: test-mt76-rf-cal
test-mt76-rf-cal: build/tests/mt76-rf-cal-host$(HOST_EXE)
	build/tests/mt76-rf-cal-host$(HOST_EXE)
build/tests/mt76-rf-cal-host$(HOST_EXE): tools/test_mt76_rf_cal.c kernel/src/drivers/mt76_mcu.c kernel/include/srvros/mt76_mcu.h
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -I kernel/include $< kernel/src/drivers/mt76_mcu.c -o $@

.PHONY: test-mt76-rf-wait
test-core: test-mt76-rf-wait
test-mt76-rf-wait: build/tests/mt76-rf-wait-host$(HOST_EXE)
	build/tests/mt76-rf-wait-host$(HOST_EXE)
build/tests/mt76-rf-wait-host$(HOST_EXE): tools/test_mt76_rf_wait.c kernel/src/drivers/mt76_mcu.c kernel/include/srvros/mt76_mcu.h
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -I kernel/include $< kernel/src/drivers/mt76_mcu.c -o $@

.PHONY: test-mt76-path
test-core: test-mt76-path
test-mt76-path: build/tests/mt76-path-host$(HOST_EXE)
	build/tests/mt76-path-host$(HOST_EXE)
build/tests/mt76-path-host$(HOST_EXE): tools/test_mt76_path.c kernel/src/drivers/mt76_mcu.c kernel/include/srvros/mt76_mcu.h
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -I kernel/include $< kernel/src/drivers/mt76_mcu.c -o $@

.PHONY: test-mt76-channel-state
test-core: test-mt76-channel-state
test-mt76-channel-state: build/tests/mt76-channel-state-host$(HOST_EXE)
	build/tests/mt76-channel-state-host$(HOST_EXE)
build/tests/mt76-channel-state-host$(HOST_EXE): tools/test_mt76_channel_state.c kernel/src/drivers/mt76_mcu.c kernel/include/srvros/mt76_mcu.h
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -I kernel/include $< kernel/src/drivers/mt76_mcu.c -o $@

.PHONY: test-mt76-channel-observe
test-core: test-mt76-channel-observe
test-mt76-channel-observe: build/tests/mt76-channel-observe-host$(HOST_EXE)
	build/tests/mt76-channel-observe-host$(HOST_EXE)
build/tests/mt76-channel-observe-host$(HOST_EXE): tools/test_mt76_channel_observe.c kernel/src/drivers/mt76_mcu.c kernel/include/srvros/mt76_mcu.h
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -I kernel/include $< kernel/src/drivers/mt76_mcu.c -o $@

.PHONY: test-mt76-usb-cycle
test-core: test-mt76-usb-cycle
test-mt76-usb-cycle: build/tests/mt76-usb-cycle-host$(HOST_EXE)
	build/tests/mt76-usb-cycle-host$(HOST_EXE)
build/tests/mt76-usb-cycle-host$(HOST_EXE): tools/test_mt76_usb_cycle.c kernel/src/drivers/mt76_mcu.c kernel/include/srvros/mt76_mcu.h
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -I kernel/include $< kernel/src/drivers/mt76_mcu.c -o $@

.PHONY: test-mt76-bw-observe
test-core: test-mt76-bw-observe
test-mt76-bw-observe: build/tests/mt76-bw-observe-host$(HOST_EXE)
	build/tests/mt76-bw-observe-host$(HOST_EXE)
build/tests/mt76-bw-observe-host$(HOST_EXE): tools/test_mt76_bw_observe.c kernel/src/drivers/mt76_mcu.c kernel/include/srvros/mt76_mcu.h
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -I kernel/include $< kernel/src/drivers/mt76_mcu.c -o $@

.PHONY: test-mt76-bbp20
test-core: test-mt76-bbp20
test-mt76-bbp20: build/tests/mt76-bbp20-host$(HOST_EXE)
	build/tests/mt76-bbp20-host$(HOST_EXE)
build/tests/mt76-bbp20-host$(HOST_EXE): tools/test_mt76_bbp20.c kernel/src/drivers/mt76_mcu.c kernel/include/srvros/mt76_mcu.h
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -I kernel/include $< kernel/src/drivers/mt76_mcu.c -o $@

.PHONY: test-mt76-channel-probe
test-core: test-mt76-channel-probe
test-mt76-channel-probe: build/tests/mt76-channel-probe-host$(HOST_EXE)
	build/tests/mt76-channel-probe-host$(HOST_EXE)
build/tests/mt76-channel-probe-host$(HOST_EXE): tools/test_mt76_channel_probe.c kernel/src/drivers/mt76_mcu.c kernel/include/srvros/mt76_mcu.h
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -I kernel/include $< kernel/src/drivers/mt76_mcu.c -o $@

.PHONY: test-mt76-rf-band2g
test-core: test-mt76-rf-band2g
test-mt76-rf-band2g: build/tests/mt76-rf-band2g-host$(HOST_EXE)
	build/tests/mt76-rf-band2g-host$(HOST_EXE)
build/tests/mt76-rf-band2g-host$(HOST_EXE): tools/test_mt76_rf_band2g.c kernel/src/drivers/mt76_mcu.c kernel/include/srvros/mt76_mcu.h
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -I kernel/include $< kernel/src/drivers/mt76_mcu.c -o $@


.PHONY: test-mt76-band-mac
test-core: test-mt76-band-mac
test-mt76-band-mac: build/tests/mt76-band-mac-host$(HOST_EXE)
	build/tests/mt76-band-mac-host$(HOST_EXE)
build/tests/mt76-band-mac-host$(HOST_EXE): tools/test_mt76_band_mac.c kernel/src/drivers/mt76_mcu.c kernel/include/srvros/mt76_mcu.h
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -I kernel/include $< kernel/src/drivers/mt76_mcu.c -o $@

.PHONY: test-mt76-synth1
test-core: test-mt76-synth1
test-mt76-synth1: build/tests/mt76-synth1-host$(HOST_EXE)
	build/tests/mt76-synth1-host$(HOST_EXE)
build/tests/mt76-synth1-host$(HOST_EXE): tools/test_mt76_synth1.c kernel/src/drivers/mt76_mcu.c kernel/include/srvros/mt76_mcu.h
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -I kernel/include $< kernel/src/drivers/mt76_mcu.c -o $@

.PHONY: test-mt76-post
test-core: test-mt76-post
test-mt76-post: build/tests/mt76-post-host$(HOST_EXE)
	build/tests/mt76-post-host$(HOST_EXE)
build/tests/mt76-post-host$(HOST_EXE): tools/test_mt76_post.c kernel/src/drivers/mt76_mcu.c kernel/include/srvros/mt76_mcu.h
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -I kernel/include $< kernel/src/drivers/mt76_mcu.c -o $@


.PHONY: test-mt76-post-mac
test-core: test-mt76-post-mac
test-mt76-post-mac: build/tests/mt76-post-mac-host$(HOST_EXE)
	build/tests/mt76-post-mac-host$(HOST_EXE)
build/tests/mt76-post-mac-host$(HOST_EXE): tools/test_mt76_post_mac.c kernel/src/drivers/mt76_mcu.c kernel/include/srvros/mt76_mcu.h
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -I kernel/include $< kernel/src/drivers/mt76_mcu.c -o $@

.PHONY: test-mt76-gain-inventory
test-core: test-mt76-gain-inventory
test-mt76-gain-inventory: build/tests/mt76-gain-inventory-host$(HOST_EXE)
	build/tests/mt76-gain-inventory-host$(HOST_EXE)
build/tests/mt76-gain-inventory-host$(HOST_EXE): tools/test_mt76_gain_inventory.c kernel/src/drivers/mt76_mcu.c kernel/include/srvros/mt76_mcu.h
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -I kernel/include $< kernel/src/drivers/mt76_mcu.c -o $@


build/tests/mt76-channel-bbp-host$(HOST_EXE): tools/test_mt76_channel_bbp.c kernel/src/drivers/mt76_mcu.c kernel/include/srvros/mt76_mcu.h
	@mkdir -p build/tests
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -Ikernel/include tools/test_mt76_channel_bbp.c kernel/src/drivers/mt76_mcu.c -o $@
.PHONY: test-mt76-channel-bbp
test-mt76-channel-bbp: build/tests/mt76-channel-bbp-host$(HOST_EXE)
	$<

test-core: test-mt76-channel-bbp

.PHONY: test-mt76-post-vco
test-core: test-mt76-post-vco
test-mt76-post-vco: build/tests/mt76-post-vco-host$(HOST_EXE)
	build/tests/mt76-post-vco-host$(HOST_EXE)
build/tests/mt76-post-vco-host$(HOST_EXE): tools/test_mt76_post_vco.c kernel/src/drivers/mt76_mcu.c kernel/include/srvros/mt76_mcu.h
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -I kernel/include $< kernel/src/drivers/mt76_mcu.c -o $@

.PHONY: test-battery-startup-timing
test-core: test-battery-startup-timing
test-battery-startup-timing: build/tests/battery-startup-timing$(HOST_EXE)
	$<
build/tests/battery-startup-timing$(HOST_EXE): tools/test_battery_startup_timing.c ports/srvros/uacpi/runtime/battery_startup_timing.h
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -Wall -Wextra -Werror $< -o $@

.PHONY: test-stdio-float
test-core: test-stdio-float
test-stdio-float: build/tests/stdio-float-host$(HOST_EXE)
	$<
build/tests/stdio-float-host$(HOST_EXE): tools/test_stdio_float.c userspace/lib/src/stdio_float.h
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror tools/test_stdio_float.c -lm -o $@

# Private formatter header also participates in userspace incremental builds.
build/userspace/lib/src/posix_stdio.c.o: userspace/lib/src/stdio_float.h

.PHONY: bench-heap-startup
bench-heap-startup: build/tests/heap-startup-bench$(HOST_EXE)
	$<
build/tests/heap-startup-bench$(HOST_EXE): tools/bench_heap_startup.c kernel/src/memory/heap.c $(KERNEL_HEADERS) $(LIMINE_PROTOCOL_DIR)/.ready
	@mkdir -p $(@D)
	$(HOST_CC) -std=gnu11 -O2 -Wall -Wextra -Werror -I kernel/include -I shared/include -I $(LIMINE_PROTOCOL_DIR)/include $< -o $@

.PHONY: test-posix-capture
test-core: test-posix-capture
test-posix-capture: build/tests/posix-capture-host$(HOST_EXE) build/tests/block-ram-host$(HOST_EXE)
	build/tests/block-ram-host$(HOST_EXE)
	$<
	$(PYTHON) tools/test_posix_capture_result.py
build/tests/posix-capture-host$(HOST_EXE): tools/test_posix_capture.c kernel/src/posix_capture.c kernel/include/srvros/posix_capture.h
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -I kernel/include -I shared/include tools/test_posix_capture.c -o $@

build/tests/block-ram-host$(HOST_EXE): tools/test_block_ram.c kernel/src/block_ram.c kernel/include/srvros/block.h $(LIMINE_PROTOCOL_DIR)/.ready
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -I kernel/include -I shared/include -I $(LIMINE_PROTOCOL_DIR)/include tools/test_block_ram.c kernel/src/block_ram.c -o $@

.PHONY: test-audio-io-receipt
test-core: test-audio-io-receipt
test-audio-io-receipt: build/tests/audio-io-receipt$(HOST_EXE)
	$<
build/tests/audio-io-receipt$(HOST_EXE): tools/test_audio_io_receipt.c userspace/playwav/io_stress_receipt.h
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror $< -o $@

.PHONY: test-battery-transfer
test-core: test-battery-transfer
test-battery-transfer: build/tests/battery-transfer$(HOST_EXE)
	$<
	$(PYTHON) tools/test_battery_protocol_records.py
build/tests/battery-transfer$(HOST_EXE): tools/test_battery_transfer.c tools/sbs_fixture.h ports/srvros/uacpi/runtime/battery_runtime.c ports/srvros/uacpi/runtime/battery_transfer_diagnostic.h ports/srvros/uacpi/runtime/battery_protocol_diagnostic.h kernel/src/drivers/ec_transport.c kernel/src/drivers/ec_smbus.c kernel/src/drivers/sbs_sample.c $(UACPI_HEADERS) $(KERNEL_HEADERS) $(LIMINE_PROTOCOL_DIR)/.ready
	@mkdir -p $(@D)
	$(HOST_CC) -std=gnu11 -O2 -Wall -Wextra -Werror -Wno-misleading-indentation -ffunction-sections -fdata-sections -I kernel/include -I shared/include -I $(LIMINE_PROTOCOL_DIR)/include -I ports/upstream/uacpi/include $< kernel/src/drivers/ec_transport.c kernel/src/drivers/ec_smbus.c kernel/src/drivers/sbs_sample.c -Wl,--gc-sections -o $@

.PHONY: test-process-service
test-process-service: build/tests/process-service-host$(HOST_EXE)
	$<
build/tests/process-service-host$(HOST_EXE): tools/test_process_service.c kernel/src/process.c kernel/src/vfs_namespace.c $(KERNEL_HEADERS) $(LIMINE_PROTOCOL_DIR)/.ready
	mkdir -p build/tests
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -ffunction-sections -fdata-sections -I shared/include -I kernel/include -I build/limine-protocol/include $< kernel/src/vfs_namespace.c -Wl,--gc-sections -o $@
test-core: test-process-service

.PHONY: test-process-foreground
test-process-foreground: build/tests/process-foreground-host$(HOST_EXE)
	$<
build/tests/process-foreground-host$(HOST_EXE): tools/test_process_foreground.c tools/test_process_service.c kernel/src/process.c kernel/src/vfs_namespace.c $(KERNEL_HEADERS) $(LIMINE_PROTOCOL_DIR)/.ready
	mkdir -p build/tests
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -ffunction-sections -fdata-sections -I shared/include -I kernel/include -I build/limine-protocol/include $< kernel/src/vfs_namespace.c -Wl,--gc-sections -o $@
test-core: test-process-foreground

.PHONY: test-process-spawn-failure
test-process-spawn-failure: build/tests/process-spawn-failure-host$(HOST_EXE)
	$<
build/tests/process-spawn-failure-host$(HOST_EXE): tools/test_process_spawn_failure.c kernel/src/process.c kernel/src/vfs_namespace.c $(KERNEL_HEADERS) $(LIMINE_PROTOCOL_DIR)/.ready
	mkdir -p build/tests
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -ffunction-sections -fdata-sections -I shared/include -I kernel/include -I build/limine-protocol/include $< kernel/src/vfs_namespace.c -Wl,--gc-sections -o $@
test-core: test-process-spawn-failure

.PHONY: test-process-image-metadata test-process-image-lifecycle test-fpu-metadata test-fpu-user-trap
test-process-image-metadata: build/tests/process-image-metadata-host$(HOST_EXE)
	$<
build/tests/process-image-metadata-host$(HOST_EXE): tools/test_process_image_metadata.c kernel/src/process.c $(KERNEL_HEADERS) $(LIMINE_PROTOCOL_DIR)/.ready
	mkdir -p build/tests
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -ffunction-sections -fdata-sections -I shared/include -I kernel/include -I $(LIMINE_PROTOCOL_DIR)/include $< -Wl,--gc-sections -o $@
test-process-image-lifecycle: build/tests/process-image-lifecycle-host$(HOST_EXE)
	$<
build/tests/process-image-lifecycle-host$(HOST_EXE): tools/test_process_image_lifecycle.c kernel/src/process.c kernel/src/vfs_namespace.c $(KERNEL_HEADERS) $(LIMINE_PROTOCOL_DIR)/.ready
	mkdir -p build/tests
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -ffunction-sections -fdata-sections -I shared/include -I kernel/include -I $(LIMINE_PROTOCOL_DIR)/include $< kernel/src/vfs_namespace.c -Wl,--gc-sections -o $@
test-fpu-metadata: build/tests/fpu-metadata-host$(HOST_EXE)
	$<
build/tests/fpu-metadata-host$(HOST_EXE): tools/test_fpu_metadata.c kernel/src/arch/x86_64/fpu.c $(KERNEL_HEADERS)
	mkdir -p build/tests
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -mno-sse -mno-sse2 -mno-mmx -mno-80387 -ffunction-sections -fdata-sections -I shared/include -I kernel/include $< -Wl,--gc-sections -o $@
test-core: test-process-image-metadata test-process-image-lifecycle test-fpu-metadata
test-fpu-user-trap: build/tests/fpu-user-trap-host$(HOST_EXE)
	$<
build/tests/fpu-user-trap-host$(HOST_EXE): tools/test_fpu_user_trap.c kernel/src/arch/x86_64/fpu.c kernel/src/arch/x86_64/fpu_trap.h kernel/src/arch/x86_64/isr_frame.h $(KERNEL_HEADERS)
	mkdir -p build/tests
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -mno-sse -mno-sse2 -mno-mmx -mno-80387 -ffunction-sections -fdata-sections -I shared/include -I kernel/include $< -Wl,--gc-sections -o $@
test-core: test-fpu-user-trap

.PHONY: test-graphics-service
test-graphics-service: build/tests/graphics-service-host$(HOST_EXE)
	$<
build/tests/graphics-service-host$(HOST_EXE): tools/test_graphics_service.c kernel/src/arch/x86_64/syscall.c $(KERNEL_HEADERS) $(LIMINE_PROTOCOL_DIR)/.ready
	mkdir -p build/tests
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -ffunction-sections -fdata-sections -I shared/include -I kernel/include -I build/limine-protocol/include $< -Wl,--gc-sections -o $@
test-core: test-graphics-service

.PHONY: test-time-contracts
test-core: test-time-contracts
test-time-contracts:
	CC="$(HOST_CC)" $(PYTHON) tools/test_time_contracts.py

.PHONY: test-sync-contracts
test-core: test-sync-contracts
test-sync-contracts:
	CC="$(HOST_CC)" $(PYTHON) tools/test_sync_contracts.py

.PHONY: test-desktop-runtime
test-desktop: test-desktop-runtime
test-desktop-runtime: build/tests/desktop-runtime-host$(HOST_EXE)
	$<
build/tests/desktop-runtime-host$(HOST_EXE): tools/test_desktop_runtime.c userspace/desktop_runtime/runtime.c userspace/desktop_runtime/runtime_jobs.c userspace/desktop_runtime/commands.c userspace/lib/include/srvros/desk_runtime.h userspace/lib/include/srvros/desk_commands.h
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -idirafter userspace/lib/include -I shared/include $(filter %.c,$^) -o $@

.PHONY: test-tool-commands
test-desktop: test-tool-commands
test-tool-commands: build/tests/tool-commands-host$(HOST_EXE)
	$<
build/tests/tool-commands-host$(HOST_EXE): tools/test_tool_commands.c userspace/apps/desktools/menus.c userspace/apps/desktools/app.h userspace/desktop_runtime/commands.c userspace/lib/include/srvros/desk_commands.h $(HOST_DESK_WIDGETS_A) $(DESK_WIDGETS_HEADERS) userspace/lib/include/srvros/desk_theme_preferences.h
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -ffunction-sections -fdata-sections -idirafter userspace/lib/include -I shared/include -I $(DESK_WIDGETS_INCLUDE) tools/test_tool_commands.c userspace/desktop_runtime/commands.c $(HOST_DESK_WIDGETS_A) userspace/widgets/render/desk_render.c userspace/widgets/render/desk_font.c -Wl,--gc-sections -o $@

.PHONY: test-futex-contracts
test-core: test-futex-contracts
test-futex-contracts:
	CC="$(HOST_CC)" $(PYTHON) tools/test_futex_contracts.py

.PHONY: test-thread-smoke-harness
test-core: test-thread-smoke-harness
test-thread-smoke-harness:
	$(PYTHON) tools/test_thread_smoke.py

.PHONY: test-event-adapters
test-core: test-event-adapters
test-event-adapters:
	CC="$(HOST_CC)" $(PYTHON) tools/test_event_adapters.py

.PHONY: test-mt76-agc-state
test-core: test-mt76-agc-state
test-mt76-agc-state: build/tests/mt76-agc-state-host$(HOST_EXE)
	build/tests/mt76-agc-state-host$(HOST_EXE)
build/tests/mt76-agc-state-host$(HOST_EXE): tools/test_mt76_agc_state.c kernel/src/drivers/mt76_mcu.c kernel/include/srvros/mt76_mcu.h
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -I kernel/include $< kernel/src/drivers/mt76_mcu.c -o $@

.PHONY: test-mt76-rx5
test-core: test-mt76-rx5
test-mt76-rx5: build/tests/mt76-rx5-host$(HOST_EXE)
	./build/tests/mt76-rx5-host$(HOST_EXE)
build/tests/mt76-rx5-host$(HOST_EXE): tools/test_mt76_rx5.c tools/test_mt76_rx.c kernel/src/drivers/mt76_rx.c kernel/include/srvros/mt76_rx.h
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -I kernel/include $< kernel/src/drivers/mt76_rx.c -o $@

.PHONY: test-mt76-rx
test-core: test-mt76-rx
test-mt76-rx: build/tests/mt76-rx-host$(HOST_EXE)
	$<
build/tests/mt76-rx-host$(HOST_EXE): tools/test_mt76_rx.c kernel/src/drivers/mt76_rx.c kernel/include/srvros/mt76_rx.h
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -I kernel/include $< kernel/src/drivers/mt76_rx.c -o $@

.PHONY: test-mt76-calibration
test-core: test-mt76-calibration
test-mt76-calibration: build/tests/mt76-calibration-host$(HOST_EXE)
	$<
build/tests/mt76-calibration-host$(HOST_EXE): tools/test_mt76_calibration.c kernel/src/drivers/mt76_calibration.c kernel/include/srvros/mt76_calibration.h
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -I kernel/include $< kernel/src/drivers/mt76_calibration.c -o $@
.PHONY: test-exfat-import
test-core: test-exfat-import
test-exfat-import:
	$(PYTHON) tools/test_exfat_generator.py
	CC="$(HOST_CC)" $(PYTHON) tools/test_exfat_import.py

.PHONY: test-window-set
test-desktop: test-tool-timing
.PHONY: test-tool-timing
test-tool-timing: build/tests/tool-timing-host$(HOST_EXE)
	$<
build/tests/tool-timing-host$(HOST_EXE): tools/test_tool_timing.c userspace/apps/desktools/timing.h userspace/lib/include/srvros/desk_log.h shared/include/srvros/scheduler_abi.h userspace/lib/include/srvros/desk_theme_preferences.h
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -idirafter userspace/lib/include -I shared/include $< -o $@

test-desktop: test-window-set
test-window-set: build/tests/window-set-host$(HOST_EXE)
	$<
build/tests/window-set-host$(HOST_EXE): tools/test_window_set.c userspace/desktop_runtime/window_set.c userspace/desktop_runtime/runtime.c userspace/lib/include/srvros/desk_window_set.h userspace/lib/include/srvros/desk_runtime.h
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -idirafter userspace/lib/include -I shared/include tools/test_window_set.c userspace/desktop_runtime/runtime.c -o $@

.PHONY: test-terminal-commands
test-desktop: test-terminal-commands
test-terminal-commands: build/tests/terminal-commands-host$(HOST_EXE)
	$<
build/tests/terminal-commands-host$(HOST_EXE): tools/test_terminal_commands.c userspace/apps/deskterm/deskterm.c userspace/desktop_runtime/commands.c userspace/lib/include/srvros/desk_commands.h $(DESK_WIDGETS_HEADERS) userspace/lib/include/srvros/desk_theme_preferences.h
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -ffunction-sections -fdata-sections -idirafter userspace/lib/include -I shared/include -I $(DESK_WIDGETS_INCLUDE) tools/test_terminal_commands.c userspace/desktop_runtime/commands.c -Wl,--gc-sections -o $@

.PHONY: test-storage-leases
test-storage-leases: build/tests/block-host$(HOST_EXE) build/tests/workspace-host$(HOST_EXE) build/tests/usb-storage-host$(HOST_EXE) build/tests/workspace-image-host$(HOST_EXE)
	build/tests/block-host$(HOST_EXE)
	build/tests/workspace-host$(HOST_EXE)
	build/tests/usb-storage-host$(HOST_EXE)
	$(PYTHON) tools/test_storage_leases.py

.PHONY: test-scheduler-trace
test-scheduler-trace: build/tests/scheduler-trace-host$(HOST_EXE)
	$<
build/tests/scheduler-trace-host$(HOST_EXE): tools/test_scheduler_trace.c kernel/src/arch/x86_64/syscall.c $(KERNEL_HEADERS) $(LIMINE_PROTOCOL_DIR)/.ready
	mkdir -p build/tests
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -ffunction-sections -fdata-sections -I shared/include -I kernel/include -I $(LIMINE_PROTOCOL_DIR)/include $< -Wl,--gc-sections -o $@
test-core: test-scheduler-trace

.PHONY: test-mt76-mac-cycle
test-core: test-mt76-mac-cycle
test-mt76-mac-cycle: build/tests/mt76-mac-cycle-host$(HOST_EXE)
	$<
build/tests/mt76-mac-cycle-host$(HOST_EXE): tools/test_mt76_mac_cycle.c kernel/src/drivers/mt76_mac_cycle.c kernel/include/srvros/mt76_mac_cycle.h
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -I kernel/include $< kernel/src/drivers/mt76_mac_cycle.c -o $@

.PHONY: test-mt76-calibration-probe
test-core: test-mt76-calibration-probe
test-mt76-calibration-probe: build/tests/mt76-calibration-probe-host$(HOST_EXE)
	$<
build/tests/mt76-calibration-probe-host$(HOST_EXE): tools/test_mt76_calibration_probe.c kernel/src/drivers/mt76_calibration.c kernel/include/srvros/mt76_calibration.h
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -I kernel/include $< kernel/src/drivers/mt76_calibration.c -o $@

.PHONY: test-mt76-poweron5-calibration
test-core: test-mt76-poweron5-calibration
test-mt76-poweron5-calibration: build/tests/mt76-poweron5-calibration-host$(HOST_EXE)
	./build/tests/mt76-poweron5-calibration-host$(HOST_EXE)
build/tests/mt76-poweron5-calibration-host$(HOST_EXE): tools/test_mt76_poweron_calibration.c kernel/src/drivers/mt76_poweron_calibration.c kernel/src/drivers/mt76_bringup.c $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -DMT76_TEST_HIGH -ffunction-sections -fdata-sections -I kernel/include $< kernel/src/drivers/mt76_poweron_calibration.c kernel/src/drivers/mt76_bringup.c -Wl,--gc-sections -o $@

.PHONY: test-mt76-poweron-calibration
test-core: test-mt76-poweron-calibration
test-mt76-poweron-calibration: build/tests/mt76-poweron-calibration-host$(HOST_EXE)
	./$<
build/tests/mt76-poweron-calibration-host$(HOST_EXE): tools/test_mt76_poweron_calibration.c kernel/src/drivers/mt76_poweron_calibration.c kernel/src/drivers/mt76_bringup.c kernel/include/srvros/mt76_poweron_calibration.h $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -ffunction-sections -fdata-sections -I kernel/include $< kernel/src/drivers/mt76_poweron_calibration.c kernel/src/drivers/mt76_bringup.c -Wl,--gc-sections -o $@

.PHONY: test-mt76-rx-window
test-core: test-mt76-rx-window
test-mt76-rx-window: build/tests/mt76-rx-window-host$(HOST_EXE)
	$(HOST_RUN) $<

build/tests/mt76-rx-window-host$(HOST_EXE): tools/test_mt76_rx_window.c kernel/src/drivers/mt76_rx_window.c kernel/src/drivers/mt76_rx.c kernel/include/srvros/mt76_rx_window.h kernel/include/srvros/mt76_rx.h
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -I kernel/include $< kernel/src/drivers/mt76_rx_window.c kernel/src/drivers/mt76_rx.c -o $@

.PHONY: test-operation-timing
test-operation-timing:
	$(PYTHON) tools/test_operation_timing.py
test-desktop: test-operation-timing

build/tests/capture-transport-host$(HOST_EXE): tools/test_capture_transport.c userspace/shotworker/shotworker.c shared/include/srvros/desktop_capture.h shared/include/srvros/io_limits.h
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -ffunction-sections -fdata-sections -I shared/include -idirafter userspace/lib/include $< -Wl,--gc-sections -o $@

.PHONY: test-mt76-discovery
test-core: test-mt76-discovery
test-mt76-discovery: build/tests/mt76-discovery-host$(HOST_EXE)
	$(HOST_RUN) $<

build/tests/mt76-discovery-host$(HOST_EXE): tools/test_mt76_discovery.c kernel/src/drivers/mt76_discovery.c kernel/src/drivers/mt76_rx_window.c kernel/src/drivers/mt76_rx.c kernel/include/srvros/mt76_discovery.h $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -I kernel/include $< kernel/src/drivers/mt76_discovery.c kernel/src/drivers/mt76_rx_window.c kernel/src/drivers/mt76_rx.c -o $@

.PHONY: test-audio-io-volume
test-audio-io-volume: build/tests/audio-io-volume-host$(HOST_EXE)
	$<
build/tests/audio-io-volume-host$(HOST_EXE): tools/test_audio_io_volume.c userspace/playwav/io_stress_volume.h
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror $< -o $@
test-core: test-audio-io-volume

.PHONY: test-mt76-channel-plan
test-core: test-mt76-channel-plan
test-mt76-channel-plan: build/tests/mt76-channel-plan-host$(HOST_EXE)
	$(HOST_RUN) $< tools/fixtures/mt7610-us-channel-plan.bin

build/tests/mt76-channel-plan-host$(HOST_EXE): tools/test_mt76_channel_plan.c kernel/src/drivers/mt76_channel_plan.c kernel/include/srvros/mt76_channel_plan.h tools/fixtures/mt7610-us-channel-plan.bin
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -I kernel/include $< kernel/src/drivers/mt76_channel_plan.c -o $@

.PHONY: test-mt76-channel-tune
test-core: test-mt76-channel-tune
test-mt76-channel-tune: build/tests/mt76-channel-tune-host$(HOST_EXE)
	$(HOST_RUN) $< tools/fixtures/mt7610-us-channel-plan.bin

build/tests/mt76-channel-tune-host$(HOST_EXE): tools/test_mt76_channel_tune.c kernel/src/drivers/mt76_channel_tune.c kernel/include/srvros/mt76_channel_tune.h kernel/src/drivers/mt76_channel_plan.c tools/fixtures/mt7610-us-channel-plan.bin
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -I kernel/include $< kernel/src/drivers/mt76_channel_tune.c kernel/src/drivers/mt76_channel_plan.c -o $@

.PHONY: test-desktop-power
test-core: test-desktop-power
test-desktop-power: build/tests/desktop-power$(HOST_EXE)
	$<
	$(PYTHON) tools/test_desktop_power_records.py
build/tests/desktop-power$(HOST_EXE): tools/test_desktop_power.c userspace/deskd/power_trial.h
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror $< -o $@

.PHONY: test-lifecycle-wait
test-core: test-lifecycle-wait
test-lifecycle-wait: build/tests/lifecycle-wait$(HOST_EXE)
	$<
build/tests/lifecycle-wait$(HOST_EXE): tools/test_lifecycle_wait.c userspace/deskd/lifecycle_worker.h userspace/deskd/app_launch.h $(APP_BUNDLE_SRC) $(APP_BUNDLE_HEADER) $(APP_STORE_SRC) $(APP_STORE_HEADER) userspace/lib/include/srvros/desk_launch_owner.h userspace/lib/include/srvros/sys.h userspace/lib/include/srvros/profile_session.h userspace/lib/include/srvros/profile_paths.h
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -D_XOPEN_SOURCE=700 -pthread -idirafter userspace/lib/include -I shared/include $(filter %.c,$^) -o $@

.PHONY: test-mt76-scan
test-core: test-mt76-scan
test-mt76-scan: build/tests/mt76-scan-host$(HOST_EXE)
	$(HOST_RUN) $<
build/tests/mt76-scan-host$(HOST_EXE): tools/test_mt76_scan.c kernel/src/drivers/mt76_scan.c kernel/src/drivers/mt76_channel_plan.c kernel/src/drivers/mt76_rx.c $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -I kernel/include $< kernel/src/drivers/mt76_scan.c kernel/src/drivers/mt76_channel_plan.c kernel/src/drivers/mt76_rx.c -o $@

.PHONY: test-process-event
test-core: test-process-event
test-process-event: build/tests/process-event-host$(HOST_EXE)
	$<
build/tests/process-event-host$(HOST_EXE): tools/test_process_event.c kernel/src/process.c $(KERNEL_HEADERS) $(LIMINE_PROTOCOL_DIR)/.ready
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -ffunction-sections -fdata-sections -I kernel/include -I shared/include -I $(LIMINE_PROTOCOL_DIR)/include $< -Wl,--gc-sections -o $@

.PHONY: test-wifi-scan-log
test-core: test-wifi-scan-log
test-wifi-scan-log:
	$(PYTHON) -m unittest discover -s tools -p test_wifi_scan_log.py

.PHONY: test-mt76-scan-batch
test-core: test-mt76-scan-batch
test-mt76-scan-batch: build/tests/mt76-scan-batch-host$(HOST_EXE)
	$(HOST_RUN) $<
build/tests/mt76-scan-batch-host$(HOST_EXE): tools/test_mt76_scan_batch.c kernel/src/drivers/mt76_scan_batch.c kernel/src/drivers/mt76_scan.c kernel/src/drivers/mt76_discovery.c kernel/src/drivers/mt76_rx_window.c kernel/src/drivers/mt76_channel_plan.c kernel/src/drivers/mt76_rx.c kernel/src/drivers/mt76_selection.c $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -I kernel/include $< kernel/src/drivers/mt76_scan_batch.c kernel/src/drivers/mt76_scan.c kernel/src/drivers/mt76_discovery.c kernel/src/drivers/mt76_rx_window.c kernel/src/drivers/mt76_channel_plan.c kernel/src/drivers/mt76_rx.c kernel/src/drivers/mt76_selection.c -o $@

.PHONY: test-wifi-burst-log
test-core: test-wifi-burst-log
test-wifi-burst-log:
	$(PYTHON) -m unittest discover -s tools -p test_wifi_burst_log.py

.PHONY: test-mt76-selection
test-core: test-mt76-selection
test-mt76-selection: build/tests/mt76-selection-host$(HOST_EXE)
	$<
build/tests/mt76-selection-host$(HOST_EXE): tools/test_mt76_selection.c kernel/src/drivers/mt76_selection.c $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -I kernel/include $< kernel/src/drivers/mt76_selection.c -o $@

.PHONY: test-wifi-service test-wifi-syscall
test-core: test-wifi-service test-wifi-syscall
test-wifi-service: build/tests/wifi-service-host$(HOST_EXE)
	$<
build/tests/wifi-service-host$(HOST_EXE): tools/test_wifi_service.c kernel/src/wifi_service.c kernel/src/drivers/mt76_selection.c $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -I shared/include -I kernel/include $< kernel/src/drivers/mt76_selection.c -o $@
test-wifi-syscall: build/tests/wifi-syscall-host$(HOST_EXE)
	$<
build/tests/wifi-syscall-host$(HOST_EXE): tools/test_wifi_syscall.c kernel/src/arch/x86_64/syscall.c $(KERNEL_HEADERS) $(LIMINE_PROTOCOL_DIR)/.ready
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -ffunction-sections -fdata-sections -I shared/include -I kernel/include -I kernel/src/arch/x86_64 -I $(LIMINE_PROTOCOL_DIR)/include $< -Wl,--gc-sections -o $@


# MP request exists only in this explicit diagnostic ELF. Ordinary objects and
# boot requests are never overwritten. AP code has no C runtime dependencies.
AP_PROBE_OBJ := build/ap-probe/window-gate.o build/ap-probe/window-report.o build/ap-probe/ecam-report.o build/ap-probe/ecam-pci.o build/ap-probe/ecam-vmm.o build/ap-probe/ecam-gate.o build/ap-probe/haswell-alias-core.o build/ap-probe/haswell-cache-walk.o build/ap-probe/haswell-firmware-core.o build/ap-probe/haswell-firmware-adapter.o build/ap-probe/haswell-backing.o build/ap-probe/power.o build/ap-probe/platform.o build/ap-probe/package.o build/ap-probe/scheduler.o build/ap-probe/main.o build/ap-probe/requests.o build/ap-probe/probe.o build/ap-probe/entry.o
AP_PROBE_BASE := $(filter-out build/kernel/src/arch/x86_64/pci.c.o build/kernel/src/memory/vmm.c.o build/kernel/src/main.c.o build/kernel/src/limine_requests.c.o build/kernel/src/scheduler.c.o build/kernel/src/drivers/power.c.o build/kernel/diagnostics/package_audit_core.c.o,$(KERNEL_OBJ))
.PHONY: ap-probe-kernel
ap-probe-kernel: build/ap-probe/srvros.elf

# Keep the verified previous release on a 300 MiB ESP. Only the isolated
# slot observer uses this RAM volume with the ordinary /init entry point.
AIR61_PROBE_APPS := sh echo svscan webd
build/air61-slots/initramfs.tar: $(USER_INIT) $(addprefix build/userspace/,$(addsuffix .elf,$(AIR61_PROBE_APPS))) tools/mk_exfat_image.py tools/audio_fixture.py tools/pack_runtime_elf.py
	@mkdir -p $(@D)/ram
	cp $(USER_INIT) $(@D)/ram/init
	$(PYTHON) tools/mk_exfat_image.py $(@D)/ram/srvros.exfat --probe-userspace $(foreach app,$(AIR61_PROBE_APPS),$(app)=build/userspace/$(app).elf)
	tar --format=ustar --owner=0 --group=0 --numeric-owner --mtime=@0 -C $(@D)/ram -cf $@ ./init ./srvros.exfat

.PHONY: air61-slot-probe
air61-slot-probe: ap-probe-kernel build/air61-slots/initramfs.tar
build/ap-probe/main.o: kernel/src/main.c $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -DSRVROS_AP_PROBE -c $< -o $@
build/ap-probe/requests.o: kernel/src/limine_requests.c $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -DSRVROS_AP_PROBE -c $< -o $@
build/ap-probe/probe.o: kernel/diagnostics/ap_probe.c $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -DSRVROS_AP_PROBE -mno-sse -mno-sse2 -c $< -o $@
build/ap-probe/entry.o: kernel/diagnostics/ap_probe.S $(ZIG)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -c $< -o $@
build/ap-probe/srvros.elf: $(AP_PROBE_OBJ) $(AP_PROBE_BASE) kernel/linker.ld
	$(LD) $(LDFLAGS) --undefined=haswell_ecam_boot_prepare --undefined=haswell_ecam_boot_handoff --undefined=haswell_ecam_boot_retire --undefined=haswell_ecam_boot_gate_result --undefined=vmm_ecam_boot_result --undefined=vmm_air61_window_prepare --undefined=vmm_air61_window_retire $(AP_PROBE_OBJ) $(AP_PROBE_BASE) -o $@
# Dedicated Air6,1 image. No wake writer in the ordinary AP probe.
AIR71_TIMER_OBJ := $(filter-out build/ap-probe/main.o build/ap-probe/probe.o,$(AP_PROBE_OBJ)) build/air71-ap-timer/main.o build/air71-ap-timer/probe.o build/intel-gt-wake-check-vcs1-c3/idt.o
build/air71-ap-timer/main.o: kernel/src/main.c $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -DSRVROS_AP_PROBE -DSRVROS_AIR71_AP_TIMER -c $< -o $@
build/air71-ap-timer/probe.o: kernel/diagnostics/ap_probe.c kernel/diagnostics/air71_private_timer.inc $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -DSRVROS_AP_PROBE -DSRVROS_AIR71_AP_OWNER -DSRVROS_AIR71_AP_TIMER -mno-sse -mno-sse2 -c $< -o $@
build/air71-ap-timer/srvros.elf: $(AIR71_TIMER_OBJ) $(filter-out build/kernel/src/arch/x86_64/idt.c.o,$(AP_PROBE_BASE)) kernel/linker.ld
	$(LD) $(LDFLAGS) $(filter %.o,$^) -o $@

AIR71_SINGLE_OBJ := $(filter-out build/ap-probe/main.o build/ap-probe/probe.o build/ap-probe/entry.o,$(AP_PROBE_OBJ)) build/air71-single/entry.o build/air71-single/main.o build/air71-single/probe.o build/intel-gt-wake-check-vcs1-c3/idt.o
build/air71-single/main.o: kernel/src/main.c $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -DSRVROS_AP_PROBE -DSRVROS_AIR71_AP_TIMER -DSRVROS_AIR71_SINGLE -c $< -o $@
build/air71-single/probe.o: kernel/diagnostics/ap_probe.c kernel/diagnostics/air71_private_timer.inc kernel/diagnostics/air71_single.inc kernel/diagnostics/air71_mwait_caps.inc $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -DSRVROS_AP_PROBE -DSRVROS_AIR71_AP_OWNER -DSRVROS_AIR71_AP_TIMER -DSRVROS_AIR71_SINGLE -mno-sse -mno-sse2 -c $< -o $@
build/air71-single/srvros.elf: $(AIR71_SINGLE_OBJ) $(filter-out build/kernel/src/arch/x86_64/idt.c.o,$(AP_PROBE_BASE)) kernel/linker.ld
	$(LD) $(LDFLAGS) $(filter %.o,$^) -o $@

build/air71-single/entry.o: kernel/diagnostics/ap_probe.S $(ZIG)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -DSRVROS_AIR71_SINGLE -c $< -o $@

AIR71_ALLIDLE_OBJ := $(filter-out build/ap-probe/main.o build/ap-probe/probe.o,$(AP_PROBE_OBJ)) build/air71-allidle/main.o build/air71-allidle/probe.o build/air71-allidle/idt.o
build/air71-allidle/main.o: kernel/src/main.c $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -DSRVROS_AP_PROBE -DSRVROS_AIR71_AP_TIMER -DSRVROS_AIR71_ALLIDLE -c $< -o $@
build/air71-allidle/probe.o: kernel/diagnostics/ap_probe.c kernel/diagnostics/air71_private_timer.inc kernel/diagnostics/air71_allidle.inc kernel/diagnostics/early_rtc.inc kernel/diagnostics/air71_mwait_caps.inc $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -DSRVROS_AP_PROBE -DSRVROS_AIR71_AP_OWNER -DSRVROS_AIR71_AP_TIMER -DSRVROS_AIR71_ALLIDLE -mno-sse -mno-sse2 -c $< -o $@
build/air71-allidle/srvros.elf: $(AIR71_ALLIDLE_OBJ) $(filter-out build/kernel/src/arch/x86_64/idt.c.o,$(AP_PROBE_BASE)) kernel/linker.ld
	$(LD) $(LDFLAGS) $(filter %.o,$^) -o $@

build/air71-allidle/idt.o: kernel/src/arch/x86_64/idt.c $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -DSRVROS_AIR71_ALLIDLE -c $< -o $@

AIR71_CYCLES_OBJ := $(filter-out build/ap-probe/main.o build/ap-probe/probe.o build/ap-probe/entry.o,$(AP_PROBE_OBJ)) build/air71-cycles/entry.o build/air71-cycles/main.o build/air71-cycles/probe.o build/intel-gt-wake-check-vcs1-c3/idt.o
build/air71-cycles/main.o: kernel/src/main.c $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -DSRVROS_AP_PROBE -DSRVROS_AIR71_AP_TIMER -DSRVROS_AIR71_SINGLE -DSRVROS_AIR71_CYCLES -c $< -o $@
build/air71-cycles/probe.o: kernel/diagnostics/ap_probe.c kernel/diagnostics/air71_private_timer.inc kernel/diagnostics/air71_single.inc kernel/diagnostics/air71_mwait_caps.inc $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -DSRVROS_AP_PROBE -DSRVROS_AIR71_AP_OWNER -DSRVROS_AIR71_AP_TIMER -DSRVROS_AIR71_SINGLE -DSRVROS_AIR71_CYCLES -mno-sse -mno-sse2 -c $< -o $@
build/air71-cycles/srvros.elf: $(AIR71_CYCLES_OBJ) $(filter-out build/kernel/src/arch/x86_64/idt.c.o,$(AP_PROBE_BASE)) kernel/linker.ld
	$(LD) $(LDFLAGS) $(filter %.o,$^) -o $@

build/air71-cycles/entry.o: kernel/diagnostics/ap_probe.S $(ZIG)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -DSRVROS_AIR71_SINGLE -DSRVROS_AIR71_CYCLES -c $< -o $@

# Air7,2 can request C3 only on the secondary processors. The BSP stays
# active and releases the monitored mailboxes without a timer interrupt.
AIR72_PEER_OBJ := $(filter-out build/ap-probe/probe.o build/ap-probe/entry.o,$(AP_PROBE_OBJ)) build/air72-peer/probe.o build/air72-peer/entry.o
build/air72-peer/probe.o: kernel/diagnostics/ap_probe.c $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -DSRVROS_AP_PROBE -DSRVROS_AIR72_PEER -mno-sse -mno-sse2 -c $< -o $@
build/air72-peer/entry.o: kernel/diagnostics/ap_probe.S $(ZIG)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -DSRVROS_AIR72_PEER -c $< -o $@
build/air72-peer/srvros.elf: $(AIR72_PEER_OBJ) $(AP_PROBE_BASE) kernel/linker.ld
	$(LD) $(LDFLAGS) $(AIR72_PEER_OBJ) $(AP_PROBE_BASE) -o $@

AIR71_AP_OBJ := $(filter-out build/ap-probe/probe.o,$(AP_PROBE_OBJ)) build/air71-ap/probe.o
build/air71-ap/probe.o: kernel/diagnostics/ap_probe.c $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -DSRVROS_AP_PROBE -DSRVROS_AIR71_AP_OWNER -mno-sse -mno-sse2 -c $< -o $@
build/air71-ap/srvros.elf: $(AIR71_AP_OBJ) $(AP_PROBE_BASE) kernel/linker.ld
	$(LD) $(LDFLAGS) $(AIR71_AP_OBJ) $(AP_PROBE_BASE) -o $@

AIR71_C3_OBJ := $(filter-out build/ap-probe/entry.o build/ap-probe/probe.o build/ap-probe/power.o,$(AP_PROBE_OBJ)) build/air71-c3/probe.o build/air71-c3/power.o build/air71-c3/entry.o
build/air71-c3/entry.o: kernel/diagnostics/ap_probe.S $(ZIG)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -DSRVROS_AIR71_C3 -c $< -o $@
build/air71-c3/probe.o: kernel/diagnostics/ap_probe.c $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -DSRVROS_AP_PROBE -DSRVROS_AIR71_C3 -mno-sse -mno-sse2 -c $< -o $@
build/air71-c3/power.o: kernel/src/drivers/power.c $(ZIG) $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -DSRVROS_AP_PROBE -DSRVROS_AIR71_C3 -c $< -o $@
build/air71-c3/srvros.elf: $(AIR71_C3_OBJ) $(AP_PROBE_BASE) kernel/linker.ld
	$(LD) $(LDFLAGS) $(AIR71_C3_OBJ) $(AP_PROBE_BASE) -o $@

AIR71_PACKAGE_OBJ := $(filter-out build/air71-c3/probe.o,$(AIR71_C3_OBJ)) build/air71-package/probe.o
build/air71-package/probe.o: kernel/diagnostics/ap_probe.c $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -DSRVROS_AP_PROBE -DSRVROS_AIR71_C3 -DSRVROS_AIR71_PACKAGE -mno-sse -mno-sse2 -c $< -o $@
build/air71-package/srvros.elf: $(AIR71_PACKAGE_OBJ) $(AP_PROBE_BASE) kernel/linker.ld
	$(LD) $(LDFLAGS) $(AIR71_PACKAGE_OBJ) $(AP_PROBE_BASE) -o $@

AIR71_PLATFORM_OBJ := $(filter-out build/air71-package/probe.o build/air71-c3/power.o,$(AIR71_PACKAGE_OBJ)) build/air71-platform/probe.o build/air71-platform/power.o
build/air71-platform/probe.o: kernel/diagnostics/ap_probe.c kernel/diagnostics/air71_platform.inc kernel/diagnostics/air71_gpu_ready.inc $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -DSRVROS_AP_PROBE -DSRVROS_AIR71_C3 -DSRVROS_AIR71_PACKAGE -DSRVROS_AIR71_PLATFORM -mno-sse -mno-sse2 -c $< -o $@
build/air71-platform/power.o: kernel/src/drivers/power.c $(ZIG) $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -DSRVROS_AP_PROBE -DSRVROS_AIR71_C3 -DSRVROS_AIR71_PLATFORM -c $< -o $@
build/air71-platform/srvros.elf: $(AIR71_PLATFORM_OBJ) $(AP_PROBE_BASE) kernel/linker.ld
	$(LD) $(LDFLAGS) $(AIR71_PLATFORM_OBJ) $(AP_PROBE_BASE) -o $@

AIR61_WAKE_OBJ := $(filter-out build/ap-probe/main.o build/ap-probe/platform.o,$(AP_PROBE_OBJ)) build/air61-wake/main.o build/air61-wake/platform.o
.PHONY: air61-wake-probe test-air61-wake
air61-wake-probe: build/air61-wake/srvros.elf build/air61-slots/initramfs.tar
build/air61-wake/main.o: kernel/src/main.c $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -DSRVROS_AP_PROBE -DSRVROS_AIR61_WAKE_ONCE -c $< -o $@
build/air61-wake/platform.o: kernel/diagnostics/platform_audit.c $(wildcard kernel/diagnostics/*.inc) kernel/diagnostics/haswell_wake_core.h kernel/src/drivers/air61_tiles.h kernel/src/drivers/intel_cache_cpu.inc $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -DSRVROS_AIR61_WAKE_ONCE -c $< -o $@
build/air61-wake/srvros.elf: $(AIR61_WAKE_OBJ) $(AP_PROBE_BASE) kernel/linker.ld
	$(LD) $(LDFLAGS) --undefined=haswell_ecam_boot_prepare --undefined=haswell_ecam_boot_handoff --undefined=haswell_ecam_boot_retire --undefined=haswell_ecam_boot_gate_result --undefined=vmm_ecam_boot_result --undefined=vmm_air61_window_prepare --undefined=vmm_air61_window_retire $(AIR61_WAKE_OBJ) $(AP_PROBE_BASE) -o $@
build/tests/air61-wake$(HOST_EXE): tools/test_air61_wake.c kernel/diagnostics/haswell_wake_core.h
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror $< -o $@
build/tests/air61-wake-adapter$(HOST_EXE): tools/test_hsw_backing_adapter.c tools/test_platform_sample.c kernel/src/drivers/intel_gt_preflight.c kernel/src/drivers/intel_gt_firmware.c kernel/diagnostics/haswell_backing_core.c kernel/diagnostics/haswell_backing_adapter.inc kernel/diagnostics/haswell_gt.inc kernel/diagnostics/haswell_opregion.inc kernel/diagnostics/haswell_copy.inc kernel/diagnostics/haswell_flush.inc kernel/src/drivers/intel_cache_cpu.inc kernel/src/drivers/air61_tiles.h $(KERNEL_HEADERS) $(LIMINE_PROTOCOL_DIR)/.ready tools/test_air61_wake_mocks.inc kernel/diagnostics/haswell_wake.inc kernel/diagnostics/haswell_wake_core.h
	@mkdir -p $(@D)
	$(HOST_CC) -DSRVROS_AIR61_WAKE_ONCE -std=c11 -O2 -Wall -Wextra -Werror -ffunction-sections -fdata-sections -I kernel/include -I shared/include -I $(LIMINE_PROTOCOL_DIR)/include tools/test_hsw_backing_adapter.c kernel/src/drivers/intel_gt_preflight.c kernel/src/drivers/intel_gt_firmware.c kernel/diagnostics/haswell_backing_core.c -Wl,--gc-sections -o $@
test-air61-wake: build/tests/air61-wake$(HOST_EXE) build/tests/air61-wake-adapter$(HOST_EXE)
	$<
	$(PYTHON) -m unittest discover -s tools -p test_air61_wake.py
test-core: test-air61-wake

build/ap-probe/ecam-vmm.o: kernel/src/memory/vmm.c kernel/src/memory/ecam_boot.inc kernel/src/memory/air61_window.inc $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -DSRVROS_ECAM_BOOT -DSRVROS_AIR61_WINDOW -c $< -o $@
build/ap-probe/ecam-pci.o: kernel/src/arch/x86_64/pci.c $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -DSRVROS_ECAM_BOOT -c $< -o $@
build/ap-probe/ecam-report.o: kernel/diagnostics/haswell_ecam_report.c $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -c $< -o $@
build/ap-probe/ecam-gate.o: kernel/diagnostics/haswell_ecam_boot.c $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -c $< -o $@

.PHONY: test-ap-probe
test-ap-probe: build/tests/ap-probe-host$(HOST_EXE)
	$<
	$(PYTHON) -m unittest discover -s tools -p test_hardware_ap_owner.py
	$(PYTHON) -m unittest discover -s tools -p test_hardware_ap_c3.py
build/tests/ap-probe-host$(HOST_EXE): tools/test_ap_probe.c kernel/include/srvros/ap_probe.h
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -Wall -Wextra -Werror -I kernel/include $< -o $@
test-core: test-ap-probe

.PHONY: test-wifi-ui-log
test-core: test-wifi-ui-log
test-wifi-ui-log:
	$(PYTHON) -m unittest discover -s tools -p test_wifi_ui_log.py

build/ap-probe/scheduler.o: kernel/src/scheduler.c $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -DSRVROS_AP_PROBE -c $< -o $@


.PHONY: test-net-datagram test-posix-datagram
test-net-datagram: build/tests/net-datagram-host$(HOST_EXE)
	@for mode in icmp-checksum icmp-code icmp-reply udp-wire udp-pressure udp-truncate udp-send-reuse udp-close-wait udp-inherited udp-bind udp-try-send; do $< $$mode || exit $$?; done
build/tests/net-datagram-host$(HOST_EXE): tools/test_net_datagram.c kernel/src/net.c $(KERNEL_HEADERS) tools/net_bounded_legacy_stubs.c
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -ffunction-sections -fdata-sections -I shared/include -I kernel/include $< tools/net_bounded_legacy_stubs.c -Wl,--gc-sections -o $@
test-posix-datagram: build/tests/posix-datagram-host$(HOST_EXE)
	@for mode in truncate zero address empty oom bind-cache; do $< $$mode || exit $$?; done
build/tests/posix-datagram-host$(HOST_EXE): tools/test_posix_datagram.c userspace/lib/src/posix_socket.c userspace/lib/include/sys/socket.h shared/include/srvros/syscall_numbers.h shared/include/srvros/dns_wire.h userspace/lib/include/netdb.h userspace/lib/include/srvros/resolver_trace.h tools/posix_socket_host_names.h
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -ffunction-sections -fdata-sections -idirafter userspace/lib/include -I shared/include $< -Wl,--gc-sections -o $@
test-core: test-net-datagram test-posix-datagram

build/ap-probe/package.o: kernel/diagnostics/package_audit_core.c $(ZIG) $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -c $< -o $@
.PHONY: test-package-audit
test-package-audit: build/tests/package-audit$(HOST_EXE) build/tests/platform-sample$(HOST_EXE)
	$<
	$(PYTHON) -m unittest discover -s tools -p test_hardware_package.py
	build/tests/platform-sample$(HOST_EXE)
	$(PYTHON) -m unittest discover -s tools -p test_hardware_platform.py
	$(PYTHON) -m unittest discover -s tools -p test_platform_backing.py
build/tests/package-audit$(HOST_EXE): tools/test_package_audit.c kernel/diagnostics/package_audit_core.c kernel/include/srvros/package_audit.h
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -Wall -Wextra -Werror -I kernel/include tools/test_package_audit.c kernel/diagnostics/package_audit_core.c -o $@
test-core: test-package-audit

build/ap-probe/haswell-backing.o: kernel/diagnostics/haswell_backing_core.c $(ZIG) $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -c $< -o $@

build/ap-probe/platform.o: kernel/diagnostics/platform_audit.c kernel/diagnostics/haswell_backing_adapter.inc kernel/diagnostics/haswell_gt.inc kernel/diagnostics/haswell_opregion.inc kernel/diagnostics/haswell_copy.inc kernel/diagnostics/haswell_flush.inc kernel/src/drivers/intel_cache_cpu.inc kernel/src/drivers/air61_tiles.h kernel/diagnostics/platform_backing.inc kernel/diagnostics/platform_owner.inc kernel/diagnostics/display_owner_core.c kernel/diagnostics/platform_hda.inc $(ZIG) $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -c $< -o $@

.PHONY: test-net-query test-posix-udp-owner
test-net-query: build/tests/net-query-host$(HOST_EXE)
	@for mode in arp-overlap arp-timeout arp-cache arp-exit arp-opcode dns-overlap dns-arp-overlap dns-completed-overlap dns-source dns-id dns-exit dns-failure-retry dns-timeout dns-last-poll dns-deadline-wake; do $< $$mode || exit $$?; done
build/tests/net-query-host$(HOST_EXE): tools/test_net_query.c kernel/src/net.c $(KERNEL_HEADERS) tools/net_bounded_legacy_stubs.c
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -ffunction-sections -fdata-sections -I shared/include -I kernel/include $< tools/net_bounded_legacy_stubs.c -Wl,--gc-sections -o $@
test-posix-udp-owner: build/tests/posix-udp-owner-host$(HOST_EXE)
	@for mode in filter-from filter-msg filter-zero filter-recv unconnected reuse-filter reuse-restart reuse-flags close-only retry-control dontwait-control dup-reuse; do $< $$mode || exit $$?; done
build/tests/posix-udp-owner-host$(HOST_EXE): tools/test_posix_udp_owner.c userspace/lib/src/posix_socket.c userspace/lib/include/sys/socket.h shared/include/srvros/syscall_numbers.h shared/include/srvros/dns_wire.h userspace/lib/include/netdb.h userspace/lib/include/srvros/resolver_trace.h tools/posix_socket_host_names.h
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -ffunction-sections -fdata-sections -idirafter userspace/lib/include -I shared/include $< -Wl,--gc-sections -o $@
test-core: test-net-query test-posix-udp-owner test-socket-aliases

.PHONY: test-socket-aliases
test-socket-aliases: build/tests/socket-aliases-host$(HOST_EXE)
	$<
build/tests/socket-aliases-host$(HOST_EXE): tools/test_socket_aliases.c tools/test_posix_udp_owner.c tools/posix_socket_host_names.h userspace/lib/src/posix_socket.c $(USER_SYSROOT_HEADERS)
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -ffunction-sections -fdata-sections -I shared/include -idirafter userspace/lib/include $< -Wl,--gc-sections -o $@

.PHONY: test-fd-io-restart
test-core: test-fd-io-restart
test-fd-io-restart: build/tests/fd-io-restart-host$(HOST_EXE)
	$<
build/tests/fd-io-restart-file.o: userspace/lib/src/posix_file.c tools/posix_file_host_names.h $(USER_SYSROOT_HEADERS)
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -ffreestanding -ffunction-sections -fdata-sections -I shared/include -I userspace/lib/include -include tools/posix_file_host_names.h -c $< -o $@
build/tests/fd-io-restart-host$(HOST_EXE): tools/test_fd_io_restart.c tools/legacy_signal_fixture.h build/tests/fd-io-restart-file.o $(USER_SYSROOT_HEADERS)
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -I shared/include -idirafter userspace/lib/include $< build/tests/fd-io-restart-file.o -Wl,--gc-sections -o $@

.PHONY: test-dns-response test-socket-calls test-socket-try-io
DNS_RESPONSE_MODES := valid case question qtype qclass qr opcode tc rcode self-pointer forward-pointer bad-pointer unrelated trailing-answer trailing-additional bounds cname interior-pointer header-pointer cname-cycle cname-length cname-conflict unrelated-first
test-dns-response: build/tests/dns-kernel-host$(HOST_EXE) build/tests/dns-libc-host$(HOST_EXE)
	@for binary in $^; do for mode in $(DNS_RESPONSE_MODES); do $$binary $$mode || exit $$?; done; done
build/tests/dns-kernel-host$(HOST_EXE): tools/test_dns_response.c kernel/src/net.c shared/include/srvros/dns_wire.h $(KERNEL_HEADERS) tools/net_bounded_legacy_stubs.c
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -ffunction-sections -fdata-sections -I shared/include -I kernel/include $< tools/net_bounded_legacy_stubs.c -Wl,--gc-sections -o $@
build/tests/dns-libc-host$(HOST_EXE): tools/test_dns_response.c userspace/lib/src/posix_socket.c shared/include/srvros/dns_wire.h shared/include/srvros/syscall_numbers.h userspace/lib/include/netdb.h userspace/lib/include/srvros/resolver_trace.h tools/posix_socket_host_names.h
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -DTEST_DNS_LIBC -ffunction-sections -fdata-sections -I shared/include -idirafter userspace/lib/include $< -Wl,--gc-sections -o $@
PIPE_MESSAGE_MODES := send-raw send-pseudo recv-raw recv-pseudo recv-discard recv-overlap \
	send-interrupt send-interrupt-reuse recv-interrupt recv-interrupt-reuse \
	send-large send-short send-error recv-error send-empty send-empty-discard \
	recv-empty send-right-pseudo send-nosignal send-interrupt-right-reuse \
	send-pseudo-interrupt-backing-reuse
test-socket-calls: build/tests/socket-calls-host$(HOST_EXE)
	@for mode in unix-copy rights-const connect-reuse connect-restart connect-control accept-reuse accept-restart accept-control flags-recv flags-send flags-peek flags-udp-recv flags-udp-send raw-retry raw-full addrinfo-numeric dns-retry dns-truncate dns-source dns-flood dns-source-flood dns-near-deadline dns-error dns-interrupt dns-recv-error dns-recv-intr dns-recv-again dns-readable-error dns-pollerr dns-busy dns-send-error stream-error-send stream-error-recv stream-error-send-callback stream-error-recv-callback $(addprefix pipe-message-,$(PIPE_MESSAGE_MODES)); do $< $$mode || exit $$?; done
build/tests/socket-calls-host$(HOST_EXE): tools/test_socket_calls.c userspace/lib/src/posix_socket.c shared/include/srvros/dns_wire.h shared/include/srvros/syscall_numbers.h userspace/lib/include/netdb.h userspace/lib/include/srvros/resolver_trace.h tools/posix_socket_host_names.h
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -ffunction-sections -fdata-sections -I shared/include -idirafter userspace/lib/include $< -Wl,--gc-sections -o $@
test-socket-try-io: build/tests/socket-try-io-host$(HOST_EXE)
	$<
build/tests/socket-try-io-host$(HOST_EXE): tools/test_socket_try_io.c kernel/src/arch/x86_64/syscall.c $(KERNEL_HEADERS) $(LIMINE_PROTOCOL_DIR)/.ready
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -ffunction-sections -fdata-sections -I shared/include -I kernel/include -I $(LIMINE_PROTOCOL_DIR)/include $< -Wl,--gc-sections -o $@
test-net-transfer: build/tests/net-transfer-host$(HOST_EXE)
	$<
build/tests/net-transfer-host$(HOST_EXE): tools/test_net_transfer.c kernel/src/net.c $(KERNEL_HEADERS) tools/net_bounded_legacy_stubs.c
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -ffunction-sections -fdata-sections -I shared/include -I kernel/include $< tools/net_bounded_legacy_stubs.c -Wl,--gc-sections -o $@
.PHONY: test-net-transfer
test-core: test-dns-response test-socket-calls test-socket-try-io test-net-transfer

.PHONY: test-pipe-message
test-core: test-pipe-message
test-pipe-message: build/tests/pipe-message-host$(HOST_EXE)
	$<
build/tests/pipe-message-host$(HOST_EXE): tools/test_pipe_message_syscall.c kernel/src/arch/x86_64/syscall.c $(KERNEL_HEADERS) $(LIMINE_PROTOCOL_DIR)/.ready
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -ffunction-sections -fdata-sections -I shared/include -I kernel/include -I $(LIMINE_PROTOCOL_DIR)/include $< -Wl,--gc-sections -o $@

.PHONY: test-pipe-user-mapping
test-core: test-pipe-user-mapping
test-pipe-user-mapping: build/tests/pipe-user-mapping-host$(HOST_EXE)
	$<
build/tests/pipe-user-mapping-host$(HOST_EXE): tools/test_pipe_user_mapping.c kernel/src/arch/x86_64/syscall.c $(KERNEL_HEADERS) $(LIMINE_PROTOCOL_DIR)/.ready
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -ffunction-sections -fdata-sections -I shared/include -I kernel/include -I $(LIMINE_PROTOCOL_DIR)/include $< -Wl,--gc-sections -o $@

# Capture hook is absent from the ordinary power object and ordinary kernel.
build/ap-probe/power.o: kernel/src/drivers/power.c $(ZIG) $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -DSRVROS_AP_PROBE -c $< -o $@

build/tests/power-platform-host$(HOST_EXE): tools/test_power_service.c kernel/src/drivers/power.c kernel/src/drivers/power_core.c $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -DSRVROS_AP_PROBE -I kernel/include -I shared/include tools/test_power_service.c kernel/src/drivers/power_core.c -o $@

build/tests/platform-sample$(HOST_EXE): tools/test_platform_sample.c kernel/diagnostics/haswell_backing_adapter.inc kernel/diagnostics/haswell_gt.inc kernel/diagnostics/haswell_opregion.inc kernel/diagnostics/haswell_copy.inc kernel/diagnostics/haswell_flush.inc kernel/src/drivers/intel_cache_cpu.inc kernel/src/drivers/air61_tiles.h kernel/diagnostics/platform_backing.inc kernel/diagnostics/platform_owner.inc kernel/diagnostics/display_owner_core.c kernel/diagnostics/platform_hda.inc kernel/diagnostics/platform_audit.c kernel/diagnostics/package_audit_core.c $(KERNEL_HEADERS) $(LIMINE_PROTOCOL_DIR)/.ready
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -ffunction-sections -fdata-sections -I kernel/include -I shared/include -I $(LIMINE_PROTOCOL_DIR)/include $< -Wl,--gc-sections -o $@

.PHONY: test-file-service
test-desktop: test-file-service
test-file-service: build/tests/file-service-host$(HOST_EXE)
	$<
	$(PYTHON) -m unittest discover -s tools -p test_file_service_records.py
build/tests/file-service-host$(HOST_EXE): tools/test_file_service.c userspace/apps/desktools/file_service.h userspace/lib/src/desk_file_job.c userspace/lib/include/srvros/desk_file_job.h userspace/lib/include/srvros/desk_theme_preferences.h
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -pthread -ffunction-sections -fdata-sections -idirafter userspace/lib/include -I shared/include $< -Wl,--gc-sections -o $@

.PHONY: test-tool-text-history
test-desktop: test-tool-text-history
test-tool-text-history: build/tests/tool-text-history-host$(HOST_EXE)
	$<
build/tests/tool-text-history-host$(HOST_EXE): tools/test_tool_text_history.c userspace/apps/desktools/text_app.c userspace/apps/desktools/app.h userspace/widgets/src/text.c $(DESK_WIDGETS_HEADERS) userspace/lib/include/srvros/desk_theme_preferences.h
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -ffunction-sections -fdata-sections -idirafter userspace/lib/include -I shared/include -I userspace/widgets/include tools/test_tool_text_history.c userspace/widgets/src/text.c -Wl,--gc-sections -o $@

.PHONY: test-lifetime-timing
test-desktop: test-lifetime-timing
test-lifetime-timing:
	$(PYTHON) tools/test_lifetime_timing.py

.PHONY: test-lifetime-trace
test-desktop: test-lifetime-trace
test-lifetime-trace: build/tests/lifetime-trace-host$(HOST_EXE)
	$<
build/tests/lifetime-trace-host$(HOST_EXE): tools/test_lifetime_trace.c userspace/deskd/operation_trace.h
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -idirafter userspace/lib/include -I shared/include $< -o $@

.PHONY: test-exfat-read-cache
test-core: test-exfat-read-cache
test-exfat-read-cache: build/tests/exfat-read-cache$(HOST_EXE)
	$<
build/tests/exfat-read-cache$(HOST_EXE): tools/test_exfat_read_cache.c kernel/src/fs/exfat.c kernel/src/fs/sidecar_audit.inc kernel/src/fs/exfat_stream.inc $(KERNEL_HEADERS)
	mkdir -p build/tests
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -ffunction-sections -fdata-sections -I shared/include -I kernel/include $< -Wl,--gc-sections -o $@

.PHONY: test-exfat-read-reuse
test-exfat-read-reuse: build/tests/exfat-driver$(HOST_EXE) build/tests/exfat-uncached-driver$(HOST_EXE)
	$(PYTHON) tools/test_exfat_read_reuse.py --driver build/tests/exfat-driver$(HOST_EXE) --baseline build/tests/exfat-uncached-driver$(HOST_EXE)
build/tests/exfat-uncached-driver$(HOST_EXE): tools/exfat_host_driver.c kernel/src/fs/exfat.c $(FS_CORE) $(FS_HEADERS) kernel/src/fs/sidecar_audit.inc kernel/src/fs/exfat_stream.inc kernel/src/vfs.c kernel/src/autotest_storage.c $(KERNEL_HEADERS)
	mkdir -p build/tests
	$(HOST_CC) -DSRVROS_EXFAT_HOST_TEST -DSRVROS_EXFAT_READ_CACHE_OFF -std=c11 -O2 -Wall -Wextra -Werror -ffunction-sections -fdata-sections -I shared/include -I kernel/include tools/exfat_host_driver.c kernel/src/fs/exfat.c $(FS_CORE) kernel/src/vfs.c kernel/src/autotest_storage.c -Wl,--gc-sections -o $@

.PHONY: test-desktop-probe
test-desktop: test-desktop-probe
test-desktop-probe: build/tests/desktop-probe$(HOST_EXE)
	$<
build/tests/desktop-probe$(HOST_EXE): tools/test_desktop_probe.c userspace/lib/src/desktop.c userspace/lib/include/srvros/sys.h shared/include/srvros/syscall_numbers.h
	mkdir -p build/tests
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -ffunction-sections -fdata-sections -I shared/include -idirafter userspace/lib/include $< -Wl,--gc-sections -o $@

.PHONY: test-exfat-bitmap-span test-exfat-bitmap-io
build/tests/exfat-bitmap-span-host$(HOST_EXE): tools/test_exfat_bitmap_span.c kernel/src/fs/exfat.c kernel/src/fs/sidecar_audit.inc kernel/src/fs/exfat_stream.inc $(KERNEL_HEADERS)
	mkdir -p build/tests
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -ffunction-sections -fdata-sections -I shared/include -I kernel/include $< -Wl,--gc-sections -o $@
test-exfat-bitmap-span: build/tests/exfat-bitmap-span-host$(HOST_EXE)
	$<
build/tests/exfat-bitmap-full-driver$(HOST_EXE): tools/exfat_host_driver.c kernel/src/fs/exfat.c $(FS_CORE) $(FS_HEADERS) kernel/src/fs/sidecar_audit.inc kernel/src/fs/exfat_stream.inc kernel/src/vfs.c kernel/src/autotest_storage.c $(KERNEL_HEADERS)
	mkdir -p build/tests
	$(HOST_CC) -DSRVROS_EXFAT_HOST_TEST -DSRVROS_EXFAT_BITMAP_SPAN_OFF -std=c11 -O2 -Wall -Wextra -Werror -ffunction-sections -fdata-sections -I shared/include -I kernel/include $< kernel/src/fs/exfat.c $(FS_CORE) kernel/src/vfs.c kernel/src/autotest_storage.c -Wl,--gc-sections -o $@
test-exfat-bitmap-io: build/tests/exfat-driver$(HOST_EXE) build/tests/exfat-bitmap-full-driver$(HOST_EXE)
	$(PYTHON) tools/test_exfat_bitmap_io.py --driver build/tests/exfat-driver$(HOST_EXE) --baseline build/tests/exfat-bitmap-full-driver$(HOST_EXE)
test-core: test-exfat-bitmap-span

build/tests/exfat-cost-host$(HOST_EXE): tools/test_exfat_cost.c kernel/src/fs/exfat.c kernel/src/fs/sidecar_audit.inc kernel/src/fs/exfat_stream.inc $(KERNEL_HEADERS)
	mkdir -p build/tests
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -ffunction-sections -fdata-sections -I shared/include -I kernel/include $< -Wl,--gc-sections -o $@
.PHONY: test-exfat-cost
test-exfat-cost: build/tests/exfat-cost-host$(HOST_EXE)
	$<
test-core: test-exfat-cost

.PHONY: test-exfat-append
build/tests/exfat-noappend-driver$(HOST_EXE): tools/exfat_host_driver.c kernel/src/fs/exfat.c $(FS_CORE) $(FS_HEADERS) kernel/src/fs/sidecar_audit.inc kernel/src/fs/exfat_stream.inc kernel/src/vfs.c kernel/src/autotest_storage.c $(KERNEL_HEADERS)
	mkdir -p build/tests
	$(HOST_CC) -DSRVROS_EXFAT_HOST_TEST -DSRVROS_EXFAT_APPEND_OFF -std=c11 -O2 -Wall -Wextra -Werror -ffunction-sections -fdata-sections -I shared/include -I kernel/include $< kernel/src/fs/exfat.c $(FS_CORE) kernel/src/vfs.c kernel/src/autotest_storage.c -Wl,--gc-sections -o $@
test-exfat-append: build/tests/exfat-driver$(HOST_EXE) build/tests/exfat-noappend-driver$(HOST_EXE)
	$(PYTHON) tools/test_exfat_append.py --driver build/tests/exfat-driver$(HOST_EXE) --baseline build/tests/exfat-noappend-driver$(HOST_EXE)

.PHONY: test-exfat-contiguous-append
test-core: test-exfat-contiguous-append
test-exfat-contiguous-append: $(LIMINE_PROTOCOL_DIR)/.ready
	$(PYTHON) -m unittest discover -s tools -p 'test_append_contiguity.py'
	$(PYTHON) tools/test_contiguous_append.py
test-core: test-exfat-append
.PHONY: test-linux-rc6-baseline
test-core: test-linux-rc6-baseline
test-linux-rc6-baseline:
	$(PYTHON) -m unittest discover -s tools -p test_linux_rc6_baseline.py

.PHONY: test-linux-package-compare
test-core: test-linux-package-compare
test-linux-package-compare: build/tests/linux-package-pci-host$(HOST_EXE)
	SRVROS_LINUX_PCI_READER=$< $(PYTHON) -m unittest discover -s tools -p test_linux_package_compare.py
build/tests/linux-package-pci-host$(HOST_EXE): tools/linux_package_pci.c kernel/diagnostics/package_audit_core.c kernel/include/srvros/package_audit.h
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -I kernel/include -I shared/include tools/linux_package_pci.c kernel/diagnostics/package_audit_core.c -o $@

.PHONY: test-wifi-channel-log
test-core: test-wifi-channel-log
test-wifi-channel-log:
	$(PYTHON) -m unittest discover -s tools -p test_wifi_channel_log.py

.PHONY: test-mt76-5ghz-plan
test-core: test-mt76-5ghz-plan
test-mt76-5ghz-plan: build/tests/mt76-5ghz-plan-host$(HOST_EXE)
	$(HOST_RUN) $< tools/fixtures/mt7610-us5-channel161-frequency.bin
build/tests/mt76-5ghz-plan-host$(HOST_EXE): tools/test_mt76_5ghz_plan.c kernel/src/drivers/mt76_channel_plan.c kernel/include/srvros/mt76_channel_plan.h tools/fixtures/mt7610-us5-channel161-frequency.bin
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -I kernel/include $< kernel/src/drivers/mt76_channel_plan.c -o $@
.PHONY: test-cpu-receipt-tail
test-core: test-cpu-receipt-tail
test-cpu-receipt-tail:
	$(PYTHON) -m unittest discover -s tools -p test_cpu_receipt_tail.py

.PHONY: test-mt76-rf-band5g
test-core: test-mt76-rf-band5g
test-mt76-rf-band5g: build/tests/mt76-rf-band5g-host$(HOST_EXE)
	$(HOST_RUN) $< tools/fixtures/mt7610-5ghz-band.bin
build/tests/mt76-rf-band5g-host$(HOST_EXE): tools/test_mt76_rf_band5g.c kernel/src/drivers/mt76_mcu.c kernel/include/srvros/mt76_mcu.h tools/fixtures/mt7610-5ghz-band.bin
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -I kernel/include $< kernel/src/drivers/mt76_mcu.c -o $@

.PHONY: test-mt76-band5g-mac
test-core: test-mt76-band5g-mac
test-mt76-band5g-mac: build/tests/mt76-band5g-mac-host$(HOST_EXE)
	$(HOST_RUN) $< tools/fixtures/mt7610-5ghz-mac.bin
build/tests/mt76-band5g-mac-host$(HOST_EXE): tools/test_mt76_band5g_mac.c kernel/src/drivers/mt76_mcu.c kernel/include/srvros/mt76_mcu.h tools/fixtures/mt7610-5ghz-mac.bin
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -I kernel/include $< kernel/src/drivers/mt76_mcu.c -o $@

.PHONY: test-audio-io-producer
test-core: test-audio-io-producer
test-audio-io-producer: build/tests/audio-io-producer-host$(HOST_EXE)
	$<
build/tests/audio-io-producer-host$(HOST_EXE): tools/test_audio_io_producer.c userspace/playwav/io_stress.c userspace/playwav/io_stress_receipt.h
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -ffunction-sections -fdata-sections -idirafter userspace/lib/include -I shared/include $< -Wl,--gc-sections -o $@

.PHONY: test-cpu-checkpoint-budget
test-core: test-cpu-checkpoint-budget
test-cpu-checkpoint-budget:
	$(PYTHON) -m unittest discover -s tools -p test_cpu_checkpoint_budget.py

.PHONY: test-mt76-rf-a20
test-core: test-mt76-rf-a20
test-mt76-rf-a20: build/tests/mt76-rf-a20-host$(HOST_EXE)
	$(HOST_RUN) $< tools/fixtures/mt7610-5ghz-a20-hb.bin
build/tests/mt76-rf-a20-host$(HOST_EXE): tools/test_mt76_rf_a20.c kernel/src/drivers/mt76_mcu.c kernel/include/srvros/mt76_mcu.h tools/fixtures/mt7610-5ghz-a20-hb.bin
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -I kernel/include $< kernel/src/drivers/mt76_mcu.c -o $@

.PHONY: test-mt76-5ghz-prereq
test-core: test-mt76-5ghz-prereq
test-mt76-5ghz-prereq: build/tests/mt76-5ghz-prereq-host$(HOST_EXE)
	$(HOST_RUN) $<
build/tests/mt76-5ghz-prereq-host$(HOST_EXE): tools/test_mt76_5ghz_prereq.c kernel/src/drivers/mt76_mcu.c kernel/include/srvros/mt76_mcu.h
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -I kernel/include $< kernel/src/drivers/mt76_mcu.c -o $@

.PHONY: test-wifi-5ghz-prereq-log
test-core: test-wifi-5ghz-prereq-log
test-wifi-5ghz-prereq-log:
	$(PYTHON) -m unittest discover -s tools -p test_wifi_5ghz_prereq_log.py

.PHONY: test-mt76-5ghz-band
test-core: test-mt76-5ghz-band
test-mt76-5ghz-band: build/tests/mt76-5ghz-band-host$(HOST_EXE)
	$(HOST_RUN) $<
build/tests/mt76-5ghz-band-host$(HOST_EXE): tools/test_mt76_5ghz_band.c kernel/src/drivers/mt76_mcu.c kernel/include/srvros/mt76_mcu.h
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -I kernel/include $< kernel/src/drivers/mt76_mcu.c -o $@

.PHONY: test-wifi-5ghz-band-log
test-core: test-wifi-5ghz-band-log
test-wifi-5ghz-band-log:
	$(PYTHON) -m unittest discover -s tools -p test_wifi_5ghz_band_log.py

.PHONY: test-mt76-synth5
test-core: test-mt76-synth5
test-mt76-synth5: build/tests/mt76-synth5-host$(HOST_EXE)
	$(HOST_RUN) $< tools/fixtures/mt7610-us5-channel161-frequency.bin
build/tests/mt76-synth5-host$(HOST_EXE): tools/test_mt76_synth5.c kernel/src/drivers/mt76_mcu.c kernel/include/srvros/mt76_mcu.h
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -I kernel/include $< kernel/src/drivers/mt76_mcu.c -o $@

.PHONY: test-wifi-5ghz-channel-log
test-core: test-wifi-5ghz-channel-log
test-wifi-5ghz-channel-log:
	$(PYTHON) -m unittest discover -s tools -p test_wifi_5ghz_channel_log.py

.PHONY: test-mt76-a20-inventory
test-core: test-mt76-a20-inventory
test-mt76-a20-inventory: build/tests/mt76-a20-inventory-host$(HOST_EXE)
	$(HOST_RUN) $<
build/tests/mt76-a20-inventory-host$(HOST_EXE): tools/test_mt76_a20_inventory.c kernel/src/drivers/mt76_mcu.c kernel/include/srvros/mt76_mcu.h
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -I kernel/include $< kernel/src/drivers/mt76_mcu.c -o $@

.PHONY: test-wifi-a20-inventory-log
test-core: test-wifi-a20-inventory-log
test-wifi-a20-inventory-log:
	$(PYTHON) -m unittest discover -s tools -p test_wifi_a20_inventory_log.py

.PHONY: test-cpu-capture-format
test-core: test-cpu-capture-format
test-cpu-capture-format:
	$(PYTHON) -m unittest discover -s tools -p test_cpu_capture_format.py

.PHONY: test-mt76-a20-cycle
test-core: test-mt76-a20-cycle
test-mt76-a20-cycle: build/tests/mt76-a20-cycle-host$(HOST_EXE)
	$(HOST_RUN) $< tools/fixtures/mt7610-5ghz-a20-hb.bin
build/tests/mt76-a20-cycle-host$(HOST_EXE): tools/test_mt76_a20_cycle.c kernel/src/drivers/mt76_mcu.c kernel/include/srvros/mt76_mcu.h
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -I kernel/include $< kernel/src/drivers/mt76_mcu.c -o $@

.PHONY: test-wifi-a20-cycle-log
test-core: test-wifi-a20-cycle-log
test-wifi-a20-cycle-log:
	$(PYTHON) -m unittest discover -s tools -p test_wifi_a20_cycle_log.py

.PHONY: test-mt76-frontend
test-core: test-mt76-frontend
test-mt76-frontend: build/tests/mt76-frontend-host$(HOST_EXE)
	$(HOST_RUN) $< tools/fixtures/mt7610-5ghz-frontend-targets.bin
build/tests/mt76-frontend-host$(HOST_EXE): tools/test_mt76_frontend.c kernel/src/drivers/mt76_mcu.c kernel/include/srvros/mt76_mcu.h
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -I kernel/include $< kernel/src/drivers/mt76_mcu.c -o $@

.PHONY: test-wifi-frontend-log
test-core: test-wifi-frontend-log
test-wifi-frontend-log:
	$(PYTHON) -m unittest discover -s tools -p test_wifi_frontend_log.py

.PHONY: test-app-registry
test-desktop: test-app-registry
test-app-registry: build/tests/app-registry-host$(HOST_EXE)
	$<
build/tests/app-registry-host$(HOST_EXE): tools/test_app_registry.c shared/include/srvros/desktop_apps.h shared/include/srvros/desktop_protocol.h
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -I shared/include $< -o $@

.PHONY: test-widget-theme widget-theme-preview
test-widgets: test-widget-theme
test-widget-theme: build/tests/widget-theme-host$(HOST_EXE)
	$<
build/tests/widget-theme-host$(HOST_EXE): tools/test_widget_theme.c $(HOST_DESK_WIDGETS_A) $(DESK_WIDGETS_HEADERS) userspace/widgets/render/desk_render.c userspace/widgets/render/desk_font.c userspace/widgets/render/desk_font_2x.inc
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -I $(DESK_WIDGETS_INCLUDE) -idirafter userspace/lib/include -I shared/include $< $(HOST_DESK_WIDGETS_A) userspace/widgets/render/desk_render.c userspace/widgets/render/desk_font.c -o $@
widget-theme-preview: build/tests/render-widget-theme$(HOST_EXE)
	@mkdir -p build/review/theme
	$< build/review/theme/silver.ppm
build/tests/render-widget-theme$(HOST_EXE): tools/render_widget_theme.c $(HOST_DESK_WIDGETS_A) $(DESK_WIDGETS_HEADERS) userspace/widgets/render/desk_render.c userspace/widgets/render/desk_font.c userspace/widgets/render/desk_font_2x.inc
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -I $(DESK_WIDGETS_INCLUDE) -idirafter userspace/lib/include -I shared/include $< $(HOST_DESK_WIDGETS_A) userspace/widgets/render/desk_render.c userspace/widgets/render/desk_font.c -o $@

.PHONY: test-desktop-presentation
test-desktop: test-desktop-presentation
test-desktop-presentation: build/tests/desktop-presentation-host$(HOST_EXE)
	./$<
build/tests/desktop-presentation-host$(HOST_EXE): tools/test_desktop_presentation.c userspace/deskd/presentation.h shared/include/srvros/desktop_scale.h userspace/widgets/include/srvros/desk_render.h
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -idirafter userspace/lib/include -I shared/include $< -o $@

.PHONY: test-virtio-gpu-probe
test-core: test-virtio-gpu-probe
test-virtio-gpu-probe: build/tests/virtio-gpu-probe-host$(HOST_EXE)
	$<
build/tests/virtio-gpu-probe-host$(HOST_EXE): tools/test_virtio_gpu_probe.c kernel/src/drivers/virtio_gpu_probe.c kernel/include/srvros/timer.h kernel/include/srvros/virtio_gpu_probe.h kernel/include/srvros/pci.h kernel/include/srvros/vmm.h kernel/include/srvros/pmm.h $(LIMINE_PROTOCOL_DIR)/.ready
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -I shared/include -I kernel/include -I $(LIMINE_PROTOCOL_DIR)/include $< -o $@

.PHONY: test-display-present
test-core: test-display-present
.PHONY: test-desktop-drag
test-desktop: test-desktop-drag
test-desktop-drag: build/tests/desktop-drag-host$(HOST_EXE)
	$<
	$(PYTHON) tools/test_air_drag_report.py
	$(PYTHON) tools/test_air61_submit.py
	$(PYTHON) tools/test_pro81_drag_report.py
build/tests/desktop-drag-host$(HOST_EXE): tools/test_desktop_input_timing.c userspace/deskd/input_timing.h shared/include/srvros/perf_sample.h shared/include/srvros/scheduler_abi.h
	@mkdir -p build/tests
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -I shared/include $< -o $@

.PHONY: test-air-home-wifi
test-air-home-wifi: build/tests/air-home-wifi$(HOST_EXE) test-xhci-wifi-desktop test-air-http
	$<
build/tests/air-home-wifi$(HOST_EXE): tools/test_air_home_wifi.c kernel/src/air_home_wifi.inc kernel/src/wpa2_crypto.c $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -I kernel/include -I shared/include $< kernel/src/wpa2_crypto.c -o $@

.PHONY: test-air-http
test-air-http: build/tests/air-http$(HOST_EXE)
	$<
	$(PYTHON) tools/test_air_http_report.py
build/tests/air-http$(HOST_EXE): tools/test_air_http.c userspace/init/edimax_trial.c userspace/init/edimax_trial.h userspace/init/http_trial.h userspace/init/http_trial.c $(wildcard shared/include/srvros/*.h) userspace/lib/include/srvros/sys.h
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -ffunction-sections -fdata-sections -Wl,--gc-sections -I shared/include -idirafter userspace/lib/include $< userspace/init/http_trial.c -o $@

# Explicit only. The EFI observer and synthetic volume never enter a release.
.PHONY: test-pro121-efi vm-pro121-efi vm-pro121-efi-kernel test-pro121-efi-import
P121_EFI := build/pro121-efi
test-pro121-efi-import: $(P121_EFI)/import-test$(HOST_EXE) $(P121_EFI)/snapshot-test$(HOST_EXE) $(P121_EFI)/return-test$(HOST_EXE)
	$<
	$(P121_EFI)/snapshot-test$(HOST_EXE)
	$(P121_EFI)/return-test$(HOST_EXE)
	$(PYTHON) tools/test_pro121_efi_report.py
$(P121_EFI)/return-test$(HOST_EXE): tools/test_pro121_efi_return.c kernel/diagnostics/pro121_efi_return.c $(wildcard kernel/diagnostics/pro121_efi_*.h) $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -UNDEBUG -Wall -Wextra -Werror -Ikernel/include $< -o $@
$(P121_EFI)/snapshot-test$(HOST_EXE): tools/test_pro121_efi_snapshot.c kernel/diagnostics/pro121_efi_snapshot.c kernel/src/sha256.c kernel/diagnostics/pro121_efi_native.c $(wildcard kernel/diagnostics/pro121_efi_*.h) $(KERNEL_HEADERS) $(LIMINE_PROTOCOL_DIR)/.ready
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -UNDEBUG -Wall -Wextra -Werror -ffunction-sections -fdata-sections -Wl,--gc-sections -Ikernel/include -I$(LIMINE_PROTOCOL_DIR)/include $(wordlist 1,3,$^) -o $@
$(P121_EFI)/import-test$(HOST_EXE): tools/test_pro121_efi_import.c kernel/diagnostics/pro121_efi_snapshot.c kernel/src/sha256.c kernel/diagnostics/pro121_efi_import.c $(wildcard kernel/diagnostics/pro121_efi_*.h) $(KERNEL_HEADERS) $(LIMINE_PROTOCOL_DIR)/.ready
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -UNDEBUG -Wall -Wextra -Werror -Ikernel/include -I$(LIMINE_PROTOCOL_DIR)/include $(wordlist 1,3,$^) -o $@
$(P121_EFI)/vm.o $(P121_EFI)/native.o $(P121_EFI)/return.o: kernel/diagnostics/pro121_efi_return.h
$(P121_EFI)/vm.o: kernel/diagnostics/pro121_efi_fixture.h
$(P121_EFI)/%.o: kernel/diagnostics/pro121_efi_%.c kernel/diagnostics/pro121_efi_import.h kernel/diagnostics/pro121_efi_snapshot.h $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -Wframe-larger-than=2048 -c $< -o $@
$(P121_EFI)/port.o: kernel/diagnostics/intel_bdw_bcs_port.c $(ZIG) $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -c $< -o $@
$(P121_EFI)/native.elf: $(P121_EFI)/import.o $(P121_EFI)/return.o $(P121_EFI)/snapshot.o $(P121_EFI)/native.o $(P121_EFI)/port.o $(KERNEL_OBJ) kernel/linker.ld
	$(LD) $(LDFLAGS) --entry=pro121_efi_native_start $(filter %.o,$^) -o $@
$(P121_EFI)/srvros.elf: $(P121_EFI)/import.o $(P121_EFI)/return.o $(P121_EFI)/snapshot.o $(P121_EFI)/vm.o $(KERNEL_OBJ) kernel/linker.ld
	$(LD) $(LDFLAGS) --entry=pro121_efi_vm_start $(filter %.o,$^) -o $@
vm-pro121-efi-kernel: $(P121_EFI)/srvros.elf $(LIMINE_DIR)/BOOTX64.EFI
	ZIG="$(ZIG)" bash tools/pro121_efi_vm.sh --kernel
test-pro121-efi: $(ZIG)
	$(ZIG) test -O ReleaseSafe boot/pro121-handoff/observer.zig
vm-pro121-efi: $(ZIG)
	ZIG="$(ZIG)" bash tools/pro121_efi_vm.sh

.PHONY: test-pro121-post-exit
test-core: test-pro121-post-exit
test-pro121-post-exit: build/tests/pro121-post-exit$(HOST_EXE)
	$<
build/tests/pro121-post-exit$(HOST_EXE): tools/test_pro121_post_exit.c kernel/diagnostics/pro121_efi_snapshot.c kernel/src/sha256.c kernel/src/display_access.c kernel/src/scanout_space.c kernel/diagnostics/intel_bdw_bcs_port.c $(wildcard kernel/diagnostics/pro121_efi_*.h) $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -UNDEBUG -Wall -Wextra -Werror -Ikernel/include $(filter %.c,$^) -o $@

.PHONY: test-pro121-single-lease
test-core: test-pro121-single-lease
test-pro121-single-lease: build/tests/pro121-single-lease$(HOST_EXE)
	$(PYTHON) tools/pro121_single_lease.py $<
build/tests/pro121-single-lease$(HOST_EXE): tools/test_pro121_single_lease.c kernel/src/display_access.c kernel/src/scanout_space.c kernel/diagnostics/intel_bdw_bcs_port.c $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -UNDEBUG -Wall -Wextra -Werror -Ikernel/include $(filter %.c,$^) -o $@

.PHONY: test-pro121-flip-ownership
test-core: test-pro121-flip-ownership
test-pro121-flip-ownership: build/tests/pro121-flip-ownership$(HOST_EXE)
	$<
build/tests/pro121-flip-ownership$(HOST_EXE): tools/test_pro121_flip_ownership.c kernel/src/display_access.c kernel/src/scanout_space.c kernel/src/scanout_transfer.c kernel/diagnostics/intel_bdw_bcs_port.c $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -UNDEBUG -Wall -Wextra -Werror -Ikernel/include $(filter %.c,$^) -o $@

.PHONY: test-pro121-original-flip
test-core: test-pro121-original-flip
test-pro121-original-flip: build/tests/pro121-original-flip$(HOST_EXE)
	$<
build/tests/pro121-original-flip$(HOST_EXE): tools/test_pro121_original_flip.c kernel/include/srvros/intel_bdw_surface.h kernel/include/srvros/ram_copy.h kernel/include/srvros/intel_bdw_primary_flip.h
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -UNDEBUG -Wall -Wextra -Werror -Ikernel/include $< -o $@

.PHONY: test-intel-bdw-surface
test-core: test-intel-bdw-surface
test-intel-bdw-surface: build/tests/intel-bdw-surface$(HOST_EXE)
	$<
build/tests/intel-bdw-surface$(HOST_EXE): tools/test_intel_bdw_surface.c kernel/include/srvros/intel_bdw_surface.h kernel/include/srvros/ram_copy.h
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -Ikernel/include $< -o $@

.PHONY: test-intel-gt-desktop
test-intel-gt-desktop: build/tests/intel-gt-desktop-host$(HOST_EXE) build/tests/intel-gt-desktop-boot$(HOST_EXE) build/tests/air72-desktop-boot$(HOST_EXE) test-desktop-drag
	$(PYTHON) tools/test_intel_gt_desktop_boot.py $(word 2,$^) $(word 3,$^)
	@for mode in 0 1 2 3 4 5 6 7 8 9 10 11 12 13 14 15 16 17 18 19 20 21; do $< $$mode || exit 1; done
	@echo "Broadwell desktop PASS (rotation, damage, recovery and fault retention)"
.PHONY: test-intel-gt-air71-desktop
test-intel-gt-air71-desktop: build/tests/intel-gt-air71-desktop-host$(HOST_EXE) test-air71-desktop-admission
	@for mode in 0 1 2 3 4 5 6 7 8 9 10 11 12 13 14 15 16 17 18 19 20 21; do $< $$mode || exit 1; done
	@echo "Air7,1 desktop PASS (rotation, damage, recovery and fault retention)"
build/tests/intel-gt-air71-desktop-host$(HOST_EXE): private DESK_FLAGS := -DSRVROS_AIR71_SCANOUT
build/tests/intel-gt-air71-desktop-host$(HOST_EXE) build/tests/intel-gt-desktop-host$(HOST_EXE): tools/test_intel_bdw_desktop.c kernel/include/srvros/intel_bdw_surface.h kernel/src/drivers/intel_bdw_desktop.inc kernel/src/display_present.c kernel/src/display_access.c kernel/diagnostics/intel_bdw_primary_flip.c $(KERNEL_HEADERS) $(LIMINE_PROTOCOL_DIR)/.ready
	@mkdir -p build/tests
	$(HOST_CC) $(DESK_FLAGS) -std=c11 -O2 -Wall -Wextra -Werror -I shared/include -I kernel/include -I $(LIMINE_PROTOCOL_DIR)/include $< kernel/src/display_access.c kernel/diagnostics/intel_bdw_primary_flip.c -o $@

test-display-present: build/tests/display-present-host$(HOST_EXE)
	$<
build/tests/display-present-host$(HOST_EXE): tools/test_display_present.c kernel/src/display_present.c kernel/include/srvros/display_present.h $(LIMINE_PROTOCOL_DIR)/.ready kernel/src/display_access.c
	@mkdir -p build/tests
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -I shared/include -I kernel/include -I $(LIMINE_PROTOCOL_DIR)/include $< kernel/src/display_access.c -o $@

.PHONY: test-virtio-pci test-virtio-rng test-virtio-net test-virtio-input test-virtio-block
test-core: test-virtio-pci test-virtio-rng test-virtio-net test-virtio-input test-virtio-block
test-virtio-pci: build/tests/virtio-pci-host$(HOST_EXE)
	$<
test-virtio-rng: build/tests/virtio-rng-host$(HOST_EXE)
	$<
test-virtio-net: build/tests/virtio-net-host$(HOST_EXE)
	$<
test-virtio-input: build/tests/virtio-input-host$(HOST_EXE)
	$<
test-virtio-block: build/tests/virtio-block-host$(HOST_EXE)
	$<
build/tests/virtio-%-host$(HOST_EXE): tools/test_virtio_%.c kernel/src/drivers/virtio_%.c $(KERNEL_HEADERS) $(LIMINE_PROTOCOL_DIR)/.ready
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -I shared/include -I kernel/include -I $(LIMINE_PROTOCOL_DIR)/include $< -o $@

.PHONY: test-mt76-pa5
test-core: test-mt76-pa5
test-mt76-pa5: build/tests/mt76-pa5-host$(HOST_EXE)
	$(HOST_RUN) $< tools/fixtures/mt7610-5ghz-pa-cycle.bin
build/tests/mt76-pa5-host$(HOST_EXE): tools/test_mt76_pa5.c kernel/src/drivers/mt76_mcu.c kernel/include/srvros/mt76_mcu.h tools/fixtures/mt7610-5ghz-pa-cycle.bin
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -I kernel/include $< kernel/src/drivers/mt76_mcu.c -o $@

.PHONY: test-wifi-pa5-log
test-core: test-wifi-pa5-log
test-wifi-pa5-log:
	$(PYTHON) -m unittest discover -s tools -p test_wifi_pa5_log.py

.PHONY: test-mt76-bbp5
test-core: test-mt76-bbp5
test-mt76-bbp5: build/tests/mt76-bbp5-host$(HOST_EXE)
	$(HOST_RUN) $< tools/fixtures/mt7610-5ghz-bbp-cycle.bin
build/tests/mt76-bbp5-host$(HOST_EXE): tools/test_mt76_bbp5.c kernel/src/drivers/mt76_mcu.c kernel/include/srvros/mt76_mcu.h tools/fixtures/mt7610-5ghz-bbp-cycle.bin
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -I kernel/include $< kernel/src/drivers/mt76_mcu.c -o $@

.PHONY: test-wifi-bbp5-log
test-core: test-wifi-bbp5-log
test-wifi-bbp5-log:
	$(PYTHON) -m unittest discover -s tools -p test_wifi_bbp5_log.py

.PHONY: test-qmp-hid-input
test-core: test-qmp-hid-input
test-qmp-hid-input:
	$(PYTHON) tools/test_qmp_hid_input.py

.PHONY: test-shell-quoting
test-core: test-shell-quoting
test-shell-quoting: build/tests/shell-quoting-host$(HOST_EXE)
	$<
build/tests/shell-quoting-host$(HOST_EXE): tools/test_shell_quoting.c userspace/sh/sh.c $(USER_SYSROOT_HEADERS) ports/upstream/linenoise/linenoise.h
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -ffunction-sections -fdata-sections -idirafter userspace/lib/include -I shared/include -I ports/upstream/linenoise $< -Wl,--gc-sections -o $@



# Third-party source preparation and target compilation belong to SrvrPorts.
include ports/srvros/awk/build.mk
include ports/srvros/sqlite/build.mk
include ports/srvros/jq/build.mk
include ports/srvros/bc/build.mk
include ports/srvros/less/build.mk
include ports/srvros/xz/build.mk
include ports/srvros/diffutils/build.mk
include ports/srvros/patch/build.mk
include ports/srvros/grep/build.mk
include ports/srvros/sha256sum/build.mk
include ports/srvros/file-magic/build.mk
include ports/srvros/gnu-sort/build.mk
include ports/srvros/sed/build.mk

# Grep and Diff retain their bundled GNU matcher, including GNU-only flags.
GGREP_LINK_INPUTS := $(filter-out build/userspace/lib/src/posix_fnmatch.c.o,$(GGREP_LINK_INPUTS))
$(USER_DIFF) build/userspace/diff-diagnostic.elf: private USER_LIB_OBJ := $(filter-out build/userspace/lib/src/posix_fnmatch.c.o,$(USER_LIB_OBJ))
$(USER_DIFF) $(USER_GGREP) build/userspace/diff-diagnostic.elf build/userspace/ggrep-diagnostic.elf: Makefile
# Compatibility forwarding sources include the canonical SrvrUI implementation.
# Keep incremental OS builds sensitive to changes to the included files.
build/userspace/lib/src/desk_render.c.o: userspace/widgets/render/desk_render.c userspace/widgets/include/srvros/desk_render.h

.PHONY: test-mt76-channel5
test-core: test-mt76-channel5
test-mt76-channel5: build/tests/mt76-channel5-host$(HOST_EXE)
	$<
build/tests/mt76-channel5-host$(HOST_EXE): tools/test_mt76_channel5.c kernel/src/drivers/mt76_mcu.c kernel/include/srvros/mt76_mcu.h
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -I kernel/include tools/test_mt76_channel5.c kernel/src/drivers/mt76_mcu.c -o $@

.PHONY: test-wifi-held-log
test-core: test-wifi-held-log
test-wifi-held-log:
	$(PYTHON) -m unittest discover -s tools -p test_wifi_held_log.py

.PHONY: test-mt76-trim5
test-core: test-mt76-trim5
test-mt76-trim5: build/tests/mt76-trim5-host$(HOST_EXE)
	$<
build/tests/mt76-trim5-host$(HOST_EXE): tools/test_mt76_trim5.c tools/test_mt76_channel5.c kernel/src/drivers/mt76_trim5.c kernel/include/srvros/mt76_trim5.h kernel/src/drivers/mt76_mcu.c kernel/include/srvros/mt76_mcu.h
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -I kernel/include tools/test_mt76_trim5.c kernel/src/drivers/mt76_trim5.c kernel/src/drivers/mt76_mcu.c -o $@

build/userspace/lib/src/desk_font.c.o: userspace/widgets/render/desk_font.c userspace/widgets/include/srvros/desk_render.h userspace/widgets/render/desk_font_2x.inc

.PHONY: test-display-owner
test-core: test-display-owner
test-display-owner: build/tests/display-owner$(HOST_EXE)
	$<
build/tests/display-owner$(HOST_EXE): tools/test_display_owner.c kernel/diagnostics/display_owner_core.c kernel/include/srvros/display_owner.h
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -I kernel/include tools/test_display_owner.c kernel/diagnostics/display_owner_core.c -o $@

.PHONY: test-intel-display-capture
test-core: test-intel-display-capture
test-intel-display-capture: build/tests/intel-display-capture$(HOST_EXE) build/tests/intel-display-probe$(HOST_EXE)
	build/tests/intel-display-capture$(HOST_EXE)
	build/tests/intel-display-probe$(HOST_EXE)
	$(PYTHON) -m unittest discover -s tools -p test_intel_display_capture.py
.PHONY: test-air71-home
test-air71-home: build/tests/air71-home-capture$(HOST_EXE) build/tests/air71-desktop-capture$(HOST_EXE) build/tests/air72-desktop-boot$(HOST_EXE)
	$(PYTHON) tools/test_air71_home.py $^
build/tests/air71-home-capture$(HOST_EXE): kernel/src/drivers/pro121_display.h tools/test_intel_display_capture.c kernel/src/drivers/intel_display_capture.c kernel/src/drivers/intel_gt_boot.c $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(HOST_CC) $(INTEL_AIR71_HOME_FLAGS) -std=c11 -Wall -Wextra -Werror -I kernel/include $(filter %.c,$^) -o $@
.PHONY: test-air71-desktop-admission
test-air71-desktop-admission: build/tests/air71-desktop-capture$(HOST_EXE) build/tests/intel-display-capture$(HOST_EXE) build/tests/intel-gt-desktop-boot$(HOST_EXE)
	$(PYTHON) tools/test_air71_desktop_admission.py $^
build/tests/air71-desktop-capture$(HOST_EXE): private CAPTURE_FLAGS := -DSRVROS_AIR71_DESKTOP_TRIAL
build/tests/air71-desktop-capture$(HOST_EXE) build/tests/intel-display-capture$(HOST_EXE): kernel/src/drivers/pro121_display.h tools/test_intel_display_capture.c kernel/src/drivers/intel_display_capture.c kernel/include/srvros/intel_display_capture.h
	mkdir -p $(dir $@)
	$(HOST_CC) $(CAPTURE_FLAGS) -std=c11 -Wall -Wextra -Werror -I kernel/include tools/test_intel_display_capture.c kernel/src/drivers/intel_display_capture.c -o $@
build/tests/intel-display-probe$(HOST_EXE): kernel/src/drivers/pro121_fences.h kernel/src/drivers/pro121_fences.inc kernel/src/drivers/pro121_backing.h kernel/src/drivers/pro121_display.h kernel/src/drivers/intel_gt_wake.inc tools/test_intel_display_probe.c kernel/src/intel_boot_claim.c kernel/src/drivers/intel_display_probe.c kernel/src/drivers/intel_display_capture.c kernel/src/drivers/intel_display_backing.c kernel/src/drivers/intel_dma_observe.c kernel/src/drivers/intel_ggtt_window.c kernel/src/drivers/intel_gt_preflight.c kernel/src/drivers/intel_gt_firmware.c kernel/diagnostics/package_audit_core.c $(KERNEL_HEADERS) $(LIMINE_PROTOCOL_DIR)/.ready
	mkdir -p $(dir $@)
	$(HOST_CC) -std=c11 -Wall -Wextra -Werror -I shared/include -I kernel/include -I $(LIMINE_PROTOCOL_DIR)/include tools/test_intel_display_probe.c kernel/src/drivers/intel_display_capture.c kernel/src/drivers/intel_display_backing.c kernel/src/drivers/intel_dma_observe.c kernel/src/drivers/intel_ggtt_window.c kernel/src/drivers/intel_gt_preflight.c kernel/src/drivers/intel_gt_firmware.c kernel/diagnostics/package_audit_core.c -o $@

.PHONY: test-intel-display-backing
test-core: test-intel-display-backing
test-intel-display-backing: build/tests/intel-display-backing$(HOST_EXE) build/tests/intel-display-probe$(HOST_EXE)
	build/tests/intel-display-backing$(HOST_EXE)
	$(PYTHON) -m unittest discover -s tools -p test_intel_display_backing.py
build/tests/intel-display-backing$(HOST_EXE): kernel/src/drivers/pro121_fences.h kernel/src/drivers/pro121_fences.inc kernel/src/drivers/pro121_backing.h tools/test_intel_display_backing.c kernel/src/drivers/intel_display_backing.c kernel/include/srvros/intel_display_backing.h
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -I kernel/include tools/test_intel_display_backing.c kernel/src/drivers/intel_display_backing.c -o $@
# The session fixture includes display transaction implementation directly.
build/tests/desktop-session-host$(HOST_EXE): userspace/deskd/display_settings.h
build/tests/desktop-session-host$(HOST_EXE) build/tests/preferences-host$(HOST_EXE) build/tests/settings-host$(HOST_EXE): shared/include/srvros/desktop_scale.h

.PHONY: test-vfs-namespace
test-vfs-namespace:
	CC="$(HOST_CC)" $(PYTHON) tools/test_exfat_import.py --namespace --output build/review/vfs-namespace
.PHONY: test-expr-bounds
test-core: test-expr-bounds
test-expr-bounds: build/tests/expr-bounds-host$(HOST_EXE)
	$<

build/tests/expr-bounds-host$(HOST_EXE): tools/test_expr_bounds.c userspace/expr/expr.c userspace/lib/include/srvros/cli.h
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -ffunction-sections -fdata-sections -I shared/include -idirafter userspace/lib/include $< -Wl,--gc-sections -o $@

.PHONY: test-uv-bounds test-uv-lifetime
test-core: test-uv-bounds test-uv-lifetime
test-uv-bounds: build/tests/uv-bounds-host$(HOST_EXE)
	$<
test-uv-lifetime: build/tests/uv-lifetime-host$(HOST_EXE)
	$<

build/tests/uv-bounds-host$(HOST_EXE): tools/test_uv_bounds.c tools/uv_host_compat.h ports/srvros/uv.c ports/srvros/uv.h
	@mkdir -p $(@D)
	$(HOST_CC) -D_GNU_SOURCE -std=gnu11 -O2 -Wall -Wextra -Werror -pthread -ffunction-sections -fdata-sections -I shared/include -idirafter userspace/lib/include -I ports/srvros -include tools/uv_host_compat.h tools/test_uv_bounds.c ports/srvros/uv.c -Wl,--gc-sections -o $@

build/tests/uv-lifetime-host$(HOST_EXE): tools/test_uv_lifetime.c tools/uv_host_compat.h ports/srvros/uv.c ports/srvros/uv.h
	@mkdir -p $(@D)
	$(HOST_CC) -D_GNU_SOURCE -std=gnu11 -O2 -Wall -Wextra -Werror -pthread -ffunction-sections -fdata-sections -I shared/include -idirafter userspace/lib/include -I ports/srvros -include tools/uv_host_compat.h tools/test_uv_lifetime.c -Wl,--gc-sections -o $@

.PHONY: test-diff-errors test-patch-alloc test-tap-create
test-core: test-diff-errors test-patch-alloc test-tap-create
test-diff-errors: build/tests/diff-errors-host$(HOST_EXE)
	$<
test-patch-alloc: build/tests/patch-alloc-host$(HOST_EXE)
	$<
test-tap-create: build/tests/tap-create-host$(HOST_EXE)
	$<

build/tests/diff-errors-host$(HOST_EXE): tools/test_diff_errors.c userspace/diff/diff.c
	@mkdir -p $(@D)
	$(HOST_CC) -D_DEFAULT_SOURCE -std=gnu11 -O2 -Wall -Wextra -Werror -ffunction-sections -fdata-sections -I shared/include -idirafter userspace/lib/include $< -Wl,--gc-sections -o $@

build/tests/patch-alloc-host$(HOST_EXE): tools/test_patch_alloc.c userspace/patch/patch.c
	@mkdir -p $(@D)
	$(HOST_CC) -D_DEFAULT_SOURCE -std=gnu11 -O2 -Wall -Wextra -Werror -ffunction-sections -fdata-sections -I shared/include -idirafter userspace/lib/include $< -Wl,--gc-sections -o $@

build/tests/tap-create-host$(HOST_EXE): tools/test_tap_create.c userspace/tap/tap.c
	@mkdir -p $(@D)
	$(HOST_CC) -D_DEFAULT_SOURCE -std=gnu11 -O2 -Wall -Wextra -Werror -ffunction-sections -fdata-sections -I shared/include -idirafter userspace/lib/include $< -Wl,--gc-sections -o $@

.PHONY: test-gui2-path-bounds
test-core: test-gui2-path-bounds
test-gui2-path-bounds: build/tests/gui2-path-bounds-host$(HOST_EXE)
	$<

build/tests/gui2-path-bounds-host$(HOST_EXE): tools/test_gui2_path_bounds.c userspace/lib/src/gui2.c
	@mkdir -p $(@D)
	$(HOST_CC) -D_DEFAULT_SOURCE -std=gnu11 -O2 -Wall -Wextra -Werror -ffunction-sections -fdata-sections -I shared/include -idirafter userspace/lib/include $< -Wl,--gc-sections -o $@

.PHONY: test-sh-arithmetic
test-core: test-sh-arithmetic
test-sh-arithmetic: build/tests/sh-arithmetic-host$(HOST_EXE)
	$<
build/tests/sh-arithmetic-host$(HOST_EXE): tools/test_sh_arithmetic.c userspace/sh/sh.c userspace/lib/include/srvros/cli.h shared/include/srvros/syscall_numbers.h ports/upstream/linenoise/linenoise.h
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -ffunction-sections -fdata-sections -idirafter userspace/lib/include -I shared/include -I ports/upstream/linenoise $< -Wl,--gc-sections -o $@

.PHONY: test-syscall-namespace
test-core: test-syscall-namespace
test-syscall-namespace: build/tests/syscall-namespace-host$(HOST_EXE)
	$<
build/tests/syscall-namespace-host$(HOST_EXE): tools/test_syscall_namespace.c kernel/src/arch/x86_64/syscall.c $(KERNEL_HEADERS) $(LIMINE_PROTOCOL_DIR)/.ready
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -ffunction-sections -fdata-sections -I shared/include -I kernel/include -I $(LIMINE_PROTOCOL_DIR)/include $< -Wl,--gc-sections -o $@
.PHONY: test-profile-desktop
# Profile integration runs on the same matched host compiler as desktop tests.
test-profile-desktop: test-portable-profiles test-preferences build/tests/profile-image-driver$(HOST_EXE)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -idirafter userspace/lib/include -I shared/include tools/test_profile_session.c -o build/tests/profile-session-host$(HOST_EXE)
	build/tests/profile-session-host$(HOST_EXE)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -idirafter userspace/lib/include -I shared/include tools/test_profile_startup.c userspace/lib/src/desk_preferences.c -o build/tests/profile-startup-host$(HOST_EXE)
	build/tests/profile-startup-host$(HOST_EXE)
	$(PYTHON) -m unittest discover -s tools -p test_profile_image.py -v
build/tests/profile-image-driver$(HOST_EXE): tools/profile_image_driver.c tools/exfat_host_driver.c kernel/src/fs/exfat.c $(FS_CORE) $(FS_HEADERS) kernel/src/fs/sidecar_audit.inc kernel/src/fs/exfat_stream.inc kernel/src/vfs.c kernel/src/autotest_storage.c $(KERNEL_HEADERS)
	@mkdir -p build/tests
	$(HOST_CC) -DSRVROS_EXFAT_HOST_TEST -std=c11 -O2 -Wall -Wextra -Werror -ffunction-sections -fdata-sections -I shared/include -I kernel/include tools/profile_image_driver.c kernel/src/fs/exfat.c $(FS_CORE) kernel/src/vfs.c kernel/src/autotest_storage.c -Wl,--gc-sections -o $@

.PHONY: test-scanout-lifetime
test-core: test-scanout-lifetime
test-scanout-lifetime: build/tests/scanout-lifetime$(HOST_EXE)
	$<
build/tests/scanout-lifetime$(HOST_EXE): tools/test_scanout_lifetime.c kernel/src/scanout_lifetime.c kernel/include/srvros/scanout_lifetime.h
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -I kernel/include tools/test_scanout_lifetime.c kernel/src/scanout_lifetime.c -o $@

.PHONY: test-intel-scanout-trial
test-core: test-intel-scanout-trial
test-intel-scanout-trial: build/tests/intel-scanout-trial$(HOST_EXE) build/tests/intel-display-probe$(HOST_EXE)
	build/tests/intel-scanout-trial$(HOST_EXE)
	$(PYTHON) -m unittest discover -s tools -p test_intel_scanout_lifetime.py
	$(PYTHON) -m unittest discover -s tools -p test_scanout_publish_model.py
build/tests/intel-scanout-trial$(HOST_EXE): tools/test_intel_scanout_trial.c kernel/src/drivers/intel_scanout_trial.c kernel/diagnostics/scanout_publish_model.inc kernel/src/scanout_lifetime.c kernel/src/scanout_publish.c kernel/src/scanout_space.c $(KERNEL_HEADERS) $(LIMINE_PROTOCOL_DIR)/.ready
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -I kernel/include -I $(LIMINE_PROTOCOL_DIR)/include tools/test_intel_scanout_trial.c kernel/src/scanout_lifetime.c kernel/src/scanout_publish.c kernel/src/scanout_space.c -o $@
-include $(USER_PROFILE_DEP)

.PHONY: test-guest-profiles
test-guest-profiles: build/tests/guest-profile-host$(HOST_EXE)
	$(PYTHON) tools/test_guest_profile.py $< -v
build/tests/guest-profile-host$(HOST_EXE): $(USER_PROFILE_C) userspace/lib/src/desk_preferences.c userspace/lib/include/srvros/profile_preferences.h userspace/lib/include/srvros/profile_limits.h userspace/profile/codec.h userspace/profile/stream.h userspace/profile/memory.h userspace/profile/restore.inc ports/upstream/cjson/cJSON.c ports/upstream/cjson/cJSON.h userspace/lib/include/srvros/profile_session.h userspace/lib/include/srvros/profile_paths.h
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -D_DARWIN_C_SOURCE -D_POSIX_C_SOURCE=200809L -DSRVROS_PROFILE_HOST_TEST -Wall -Wextra -Werror -idirafter userspace/lib/include -I shared/include -I ports/upstream/cjson $(USER_PROFILE_C) userspace/lib/src/desk_preferences.c ports/upstream/cjson/cJSON.c -o $@

.PHONY: test-haswell-backing
test-core: test-haswell-backing
build/tests/air61-tiles$(HOST_EXE): tools/test_air61_tiles.c kernel/src/drivers/air61_tiles.h
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror $< -o $@

test-haswell-backing: build/tests/hsw-backing$(HOST_EXE) build/tests/hsw-backing-adapter$(HOST_EXE) build/tests/air61-tiles$(HOST_EXE)
	build/tests/air61-tiles$(HOST_EXE)
	build/tests/hsw-backing$(HOST_EXE)
	build/tests/hsw-backing-adapter$(HOST_EXE) > build/tests/hsw-backing-producer.log
	build/tests/hsw-backing-adapter$(HOST_EXE) tilectl > build/tests/hsw-backing-producer-v2.log
	build/tests/hsw-backing-adapter$(HOST_EXE) tilectl max > build/tests/hsw-backing-producer-v2-max.log
	build/tests/hsw-backing-adapter$(HOST_EXE) fences32 > build/tests/hsw-backing-producer-v3.log
	build/tests/hsw-backing-adapter$(HOST_EXE) fences32 max > build/tests/hsw-backing-producer-v3-max.log
	$(PYTHON) -m unittest discover -s tools -p test_hardware_haswell_backing.py
	$(PYTHON) -m unittest discover -s tools -p test_hardware_haswell_tilectl.py
	$(PYTHON) -m unittest discover -s tools -p test_hardware_haswell_fences.py
	$(PYTHON) -m unittest discover -s tools -p test_haswell_backing_audit.py
	$(PYTHON) -m unittest discover -s tools -p test_haswell_path_audit.py
	$(PYTHON) -m unittest discover -s tools -p test_haswell_layout_proposal.py
	$(PYTHON) tools/check_hsw_capture_tail.py --log build/tests/hsw-backing-producer.log --output build/tests/hsw-backing-tail.json
	$(PYTHON) tools/check_hsw_capture_tail.py --log build/tests/hsw-backing-producer-v2-max.log --output build/tests/hsw-backing-tail-v2.json
	$(PYTHON) tools/check_hsw_capture_tail.py --log build/tests/hsw-backing-producer-v3-max.log --output build/tests/hsw-backing-tail-v3.json
build/tests/hsw-backing$(HOST_EXE): tools/test_hsw_backing.c kernel/diagnostics/haswell_backing_core.c kernel/include/srvros/haswell_backing.h
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -I kernel/include tools/test_hsw_backing.c kernel/diagnostics/haswell_backing_core.c -o $@
build/tests/hsw-backing-adapter$(HOST_EXE): tools/test_hsw_backing_adapter.c tools/test_platform_sample.c kernel/src/drivers/intel_gt_preflight.c kernel/src/drivers/intel_gt_firmware.c kernel/diagnostics/haswell_backing_core.c kernel/diagnostics/haswell_backing_adapter.inc kernel/diagnostics/haswell_gt.inc kernel/diagnostics/haswell_opregion.inc kernel/diagnostics/haswell_copy.inc kernel/diagnostics/haswell_flush.inc kernel/src/drivers/intel_cache_cpu.inc kernel/src/drivers/air61_tiles.h $(KERNEL_HEADERS) $(LIMINE_PROTOCOL_DIR)/.ready
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -ffunction-sections -fdata-sections -I kernel/include -I shared/include -I $(LIMINE_PROTOCOL_DIR)/include tools/test_hsw_backing_adapter.c kernel/src/drivers/intel_gt_preflight.c kernel/src/drivers/intel_gt_firmware.c kernel/diagnostics/haswell_backing_core.c -Wl,--gc-sections -o $@
.PHONY: test-profile-chooser
test-profile-chooser: test-guest-profiles build/tests/profile-catalog-host$(HOST_EXE)
	build/tests/profile-catalog-host$(HOST_EXE) $(CURDIR)/build/tests/guest-profile-host$(HOST_EXE)
build/tests/profile-catalog-host$(HOST_EXE): tools/test_profile_catalog.c userspace/deskd/profile_catalog.c userspace/deskd/profile_catalog.h userspace/lib/include/srvros/profile_limits.h userspace/deskd/profile_startup.h userspace/lib/src/desk_preferences.c ports/upstream/cjson/cJSON.c ports/upstream/cjson/cJSON.h
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -D_POSIX_C_SOURCE=200809L -O2 -Wall -Wextra -Werror -idirafter userspace/lib/include -I shared/include -I ports/upstream/cjson tools/test_profile_catalog.c userspace/lib/src/desk_preferences.c ports/upstream/cjson/cJSON.c -o $@

.PHONY: test-e1000-init
test-core: test-e1000-init
test-e1000-init: build/tests/e1000-init-host$(HOST_EXE)
	$<
	$< map
	$< alloc
	$< none
build/tests/e1000-init-host$(HOST_EXE): tools/test_e1000_init.c kernel/src/drivers/e1000.c $(KERNEL_HEADERS) $(LIMINE_PROTOCOL_DIR)/.ready
	mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -ffunction-sections -fdata-sections -I shared/include -I kernel/include -I $(LIMINE_PROTOCOL_DIR)/include $< -Wl,--gc-sections -o $@

.PHONY: test-salvage
test-core: test-salvage
test-salvage: build/tests/salvage-host$(HOST_EXE)
	$<
build/tests/salvage-host$(HOST_EXE): tools/test_salvage.c userspace/lib/src/salvage.c userspace/lib/include/srvros/salvage.h
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -idirafter userspace/lib/include $< -o $@

.PHONY: test-usb-retire-block
test-core: test-usb-retire-block
test-usb-retire-block: build/tests/usb-retire-block$(HOST_EXE)
	$<
build/tests/usb-retire-block$(HOST_EXE): tools/test_usb_retire_block.c kernel/src/usb_media.c kernel/src/block.c kernel/src/block_claim.c kernel/src/drivers/usb_storage.c $(KERNEL_HEADERS) $(LIMINE_PROTOCOL_DIR)/.ready
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -ffunction-sections -fdata-sections -I shared/include -I kernel/include -I $(LIMINE_PROTOCOL_DIR)/include $< -Wl,--gc-sections -o $@
USER_SALVAGE := build/userspace/salvage.elf
USER_SALVAGE_OBJ := build/userspace/salvage/salvage.c.o
$(USER_SALVAGE): $(ZIG) $(USER_CRT0_OBJ) $(USER_SALVAGE_OBJ) $(USER_LIB_OBJ) userspace/app.ld
	@mkdir -p $(@D)
	$(LD) $(USER_APP_LDFLAGS) $(USER_CRT0_OBJ) $(USER_SALVAGE_OBJ) $(USER_LIB_OBJ) -o $@
$(EXFAT_IMAGE): $(USER_SALVAGE)
-include build/userspace/salvage/salvage.c.d

.PHONY: test-salvage-cli
test-core: test-salvage-cli
test-salvage-cli: build/tests/salvage-cli-host$(HOST_EXE)
	$<
build/tests/salvage-cli-host$(HOST_EXE): tools/test_salvage_cli.c userspace/salvage/salvage.c userspace/lib/include/srvros/salvage.h
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -idirafter userspace/lib/include $< -o $@

.PHONY: test-scanout-space
test-core: test-scanout-space
test-scanout-space: build/tests/scanout-space$(HOST_EXE)
	$<
build/tests/scanout-space$(HOST_EXE): tools/test_scanout_space.c kernel/src/scanout_space.c kernel/include/srvros/scanout_space.h
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -I kernel/include tools/test_scanout_space.c kernel/src/scanout_space.c -o $@

.PHONY: test-file-fsync
test-core: test-file-fsync
test-file-fsync: build/tests/file-fsync-host$(HOST_EXE)
	$<
build/tests/file-fsync-host$(HOST_EXE): tools/test_syscall_fsync.c kernel/src/arch/x86_64/syscall.c $(KERNEL_HEADERS) $(LIMINE_PROTOCOL_DIR)/.ready
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -ffunction-sections -fdata-sections -I shared/include -I kernel/include -I $(LIMINE_PROTOCOL_DIR)/include $< -Wl,--gc-sections -o $@

.PHONY: test-dirty-salvage-scope
test-core: test-dirty-salvage-scope
test-dirty-salvage-scope:
	$(PYTHON) -m unittest discover -s tools -p test_dirty_salvage_scope.py -v

.PHONY: test-wifi-trim5-log
test-core: test-wifi-trim5-log
test-wifi-trim5-log:
	$(PYTHON) -m unittest discover -s tools -p test_wifi_trim5_log.py

.PHONY: test-mt76-dac5 test-wifi-dac5-log
test-core: test-mt76-dac5 test-wifi-dac5-log
test-mt76-dac5: build/tests/mt76-dac5-host$(HOST_EXE)
	$< tools/fixtures/mt7610-5ghz-dac-cycle.bin
build/tests/mt76-dac5-host$(HOST_EXE): tools/test_mt76_dac5.c kernel/src/drivers/mt76_dac5.c kernel/include/srvros/mt76_dac5.h kernel/src/drivers/mt76_mcu.c kernel/include/srvros/mt76_mcu.h
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -I kernel/include tools/test_mt76_dac5.c kernel/src/drivers/mt76_dac5.c kernel/src/drivers/mt76_mcu.c -o $@
test-wifi-dac5-log:
	$(PYTHON) -m unittest discover -s tools -p test_wifi_dac5_log.py

.PHONY: test-mt76-vco5 test-wifi-vco5-log
test-core: test-mt76-vco5 test-wifi-vco5-log
test-mt76-vco5: build/tests/mt76-vco5-host$(HOST_EXE)
	$< tools/fixtures/mt7610-5ghz-vco-cycle.bin
build/tests/mt76-vco5-host$(HOST_EXE): tools/test_mt76_vco5.c kernel/src/drivers/mt76_vco5.c kernel/include/srvros/mt76_vco5.h kernel/src/drivers/mt76_mcu.c kernel/include/srvros/mt76_mcu.h
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -I kernel/include tools/test_mt76_vco5.c kernel/src/drivers/mt76_vco5.c kernel/src/drivers/mt76_mcu.c -o $@
test-wifi-vco5-log:
	$(PYTHON) -m unittest discover -s tools -p test_wifi_vco5_log.py

.PHONY: test-fpu-init-mask
test-fpu-init-mask: build/tests/fpu-init-mask-host$(HOST_EXE)
	$<
build/tests/fpu-init-mask-host$(HOST_EXE): tools/test_fpu_init_mask.c kernel/src/arch/x86_64/fpu.c kernel/src/arch/x86_64/fpu_trap.h $(KERNEL_HEADERS)
	mkdir -p build/tests
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -mno-sse -mno-sse2 -mno-mmx -mno-80387 -ffunction-sections -fdata-sections -I shared/include -I kernel/include $< -Wl,--gc-sections -o $@
test-core: test-fpu-init-mask

.PHONY: test-process-thread-ids
test-process-thread-ids: build/tests/process-thread-ids-host$(HOST_EXE)
	$<
build/tests/process-thread-ids-host$(HOST_EXE): tools/test_process_thread_ids.c tools/test_process_service.c kernel/src/process.c $(KERNEL_HEADERS) $(LIMINE_PROTOCOL_DIR)/.ready
	mkdir -p build/tests
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -ffunction-sections -fdata-sections -I shared/include -I kernel/include -I build/limine-protocol/include $< kernel/src/vfs_namespace.c -Wl,--gc-sections -o $@
test-core: test-process-thread-ids

.PHONY: test-vmm-user-frame-copy test-process-user-frame-copy
test-vmm-user-frame-copy: build/tests/vmm-user-frame-copy-host$(HOST_EXE)
	$<
build/tests/vmm-user-frame-copy-host$(HOST_EXE): tools/test_vmm_user_frame_copy.c kernel/src/memory/vmm.c kernel/src/arch/x86_64/user_frame_copy.h kernel/src/arch/x86_64/fpu_trap.h kernel/src/arch/x86_64/isr_frame.h $(KERNEL_HEADERS) $(LIMINE_PROTOCOL_DIR)/.ready
	mkdir -p build/tests
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -ffunction-sections -fdata-sections -I shared/include -I kernel/include -I build/limine-protocol/include $< -Wl,--gc-sections -o $@
test-process-user-frame-copy: build/tests/process-user-frame-copy-host$(HOST_EXE)
	$<
build/tests/process-user-frame-copy-host$(HOST_EXE): tools/test_process_user_frame_copy.c kernel/src/process.c kernel/src/arch/x86_64/user_frame_copy.h kernel/src/arch/x86_64/fpu_trap.h $(KERNEL_HEADERS) $(LIMINE_PROTOCOL_DIR)/.ready
	mkdir -p build/tests
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -ffunction-sections -fdata-sections -I shared/include -I kernel/include -I build/limine-protocol/include $< -Wl,--gc-sections -o $@
test-core: test-vmm-user-frame-copy test-process-user-frame-copy

.PHONY: test-signal-state test-process-signal-state
test-signal-state: build/tests/signal-state-host$(HOST_EXE)
	$<
build/tests/signal-state-host$(HOST_EXE): tools/test_signal_state.c kernel/src/arch/x86_64/signal_state.c kernel/src/arch/x86_64/signal_state.h kernel/src/arch/x86_64/signal_context.c kernel/src/arch/x86_64/signal_context.h kernel/src/arch/x86_64/isr_frame.h shared/include/srvros/signal_abi.h
	mkdir -p build/tests
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -I shared/include $< kernel/src/arch/x86_64/signal_state.c kernel/src/arch/x86_64/signal_context.c -o $@
test-process-signal-state: build/tests/process-signal-state-host$(HOST_EXE)
	$<
build/tests/process-signal-state-host$(HOST_EXE): tools/test_process_signal_state.c tools/test_process_user_frame_copy.c kernel/src/process.c kernel/src/process_signal.h kernel/src/arch/x86_64/signal_state.c kernel/src/arch/x86_64/signal_state.h kernel/src/arch/x86_64/signal_context.c kernel/src/arch/x86_64/signal_context.h $(KERNEL_HEADERS) $(LIMINE_PROTOCOL_DIR)/.ready
	mkdir -p build/tests
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -ffunction-sections -fdata-sections -I shared/include -I kernel/include -I build/limine-protocol/include $< kernel/src/arch/x86_64/signal_state.c kernel/src/arch/x86_64/signal_context.c -Wl,--gc-sections -o $@
test-core: test-signal-state test-process-signal-state

.PHONY: test-process-signal-delivery
test-process-signal-delivery: build/tests/process-signal-delivery-host$(HOST_EXE)
	$<
build/tests/process-signal-delivery-host$(HOST_EXE): tools/test_process_signal_delivery.c tools/test_process_user_frame_copy.c kernel/src/process.c kernel/src/process_signal.h kernel/src/arch/x86_64/signal_state.c kernel/src/arch/x86_64/signal_state.h kernel/src/arch/x86_64/signal_context.c kernel/src/arch/x86_64/signal_context.h kernel/src/arch/x86_64/fpu_trap.h kernel/src/arch/x86_64/user_frame_copy.h $(KERNEL_HEADERS) $(LIMINE_PROTOCOL_DIR)/.ready
	mkdir -p build/tests
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -ffunction-sections -fdata-sections -I shared/include -I kernel/include -I build/limine-protocol/include $< kernel/src/arch/x86_64/signal_state.c kernel/src/arch/x86_64/signal_context.c -Wl,--gc-sections -o $@
test-core: test-process-signal-delivery

.PHONY: test-process-signal-action-defaults
test-process-signal-action-defaults: build/tests/process-signal-action-defaults-host$(HOST_EXE)
	$<
build/tests/process-signal-action-defaults-host$(HOST_EXE): tools/test_process_signal_action_defaults.c tools/test_process_user_frame_copy.c kernel/src/process.c kernel/src/process_signal.h kernel/src/arch/x86_64/signal_state.c kernel/src/arch/x86_64/signal_context.c $(KERNEL_HEADERS) $(LIMINE_PROTOCOL_DIR)/.ready
	mkdir -p build/tests
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -ffunction-sections -fdata-sections -I shared/include -I kernel/include -I build/limine-protocol/include $< kernel/src/arch/x86_64/signal_state.c kernel/src/arch/x86_64/signal_context.c -Wl,--gc-sections -o $@
test-core: test-process-signal-action-defaults

.PHONY: test-signal-experimental-admission
test-core: test-signal-experimental-admission
test-signal-experimental-admission:
	$(PYTHON) tools/test_signal_experimental_admission.py --output build/tests/signal-experimental-admission

build/tests/installation-inspect-driver$(HOST_EXE): tools/installation_inspect_driver.c tools/installation_readonly_host.h kernel/src/fs/exfat.c $(FS_CORE) $(FS_HEADERS) kernel/src/fs/sidecar_audit.inc kernel/src/fs/exfat_stream.inc kernel/src/block_claim.c kernel/src/vfs.c kernel/src/autotest_storage.c $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(HOST_CC) -DSRVROS_EXFAT_HOST_TEST -std=c11 -O2 -Wall -Wextra -Werror -ffunction-sections -fdata-sections -I shared/include -I kernel/include tools/installation_inspect_driver.c kernel/src/fs/exfat.c $(FS_CORE) kernel/src/vfs.c kernel/src/autotest_storage.c -Wl,--gc-sections -o $@

build/tests/installation-export-driver$(HOST_EXE): tools/installation_export_driver.c tools/installation_readonly_host.h kernel/src/fs/exfat.c $(FS_CORE) $(FS_HEADERS) kernel/src/fs/sidecar_audit.inc kernel/src/fs/exfat_stream.inc kernel/src/block_claim.c kernel/src/vfs.c kernel/src/autotest_storage.c $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(HOST_CC) -DSRVROS_EXFAT_HOST_TEST -std=c11 -O2 -Wall -Wextra -Werror -ffunction-sections -fdata-sections -I shared/include -I kernel/include tools/installation_export_driver.c kernel/src/fs/exfat.c $(FS_CORE) kernel/src/vfs.c kernel/src/autotest_storage.c -Wl,--gc-sections -o $@

# Diagnostic helper injected only into disposable local-isolation test images.
build/userspace/test_local_isolation.elf: tools/test_local_isolation.c $(USER_CRT0_OBJ) $(USER_LIB_OBJ) $(ZIG) userspace/app.ld
	mkdir -p $(@D)
	$(CC) $(USER_CFLAGS) -c $< -o build/userspace/test_local_isolation.o
	$(LD) $(USER_APP_LDFLAGS) $(USER_CRT0_OBJ) build/userspace/test_local_isolation.o $(USER_LIB_OBJ) -o $@

build/userspace/test_desktop_scope.elf: tools/test_desktop_scope.c $(USER_CRT0_OBJ) $(USER_LIB_OBJ) $(ZIG) userspace/app.ld
	mkdir -p $(@D)
	$(CC) $(USER_CFLAGS) -c $< -o build/userspace/test_desktop_scope.o
	$(LD) $(USER_APP_LDFLAGS) $(USER_CRT0_OBJ) build/userspace/test_desktop_scope.o $(USER_LIB_OBJ) -o $@

# Diagnostic helper injected only into disposable less-test images.
build/userspace/test_less_probe.elf: tools/test_less_probe.c userspace/widgets/src/terminal.c $(USER_CRT0_OBJ) $(USER_LIB_OBJ) $(ZIG) userspace/app.ld
	mkdir -p build/userspace/less-probe
	$(CC) $(USER_CFLAGS) -I userspace/widgets/include -c tools/test_less_probe.c -o build/userspace/less-probe/probe.o
	$(CC) $(USER_CFLAGS) -I userspace/widgets/include -c userspace/widgets/src/terminal.c -o build/userspace/less-probe/model.o
	$(LD) $(USER_APP_LDFLAGS) $(USER_CRT0_OBJ) build/userspace/less-probe/probe.o build/userspace/less-probe/model.o $(USER_LIB_OBJ) -o $@

.PHONY: test-mt76-cal5-hook
test-core: test-mt76-cal5-hook
test-mt76-cal5-hook: build/tests/mt76-cal5-hook-host$(HOST_EXE)
	./build/tests/mt76-cal5-hook-host$(HOST_EXE)
build/tests/mt76-cal5-hook-host$(HOST_EXE): tools/test_mt76_cal5_hook.c tools/test_mt76_channel_vco5.c tools/test_mt76_channel5.c kernel/src/drivers/mt76_channel_vco5.c kernel/src/drivers/mt76_cvco5.c kernel/src/drivers/mt76_trim5.c kernel/src/drivers/mt76_mcu.c $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -I kernel/include -iquote tools $< kernel/src/drivers/mt76_channel_vco5.c kernel/src/drivers/mt76_cvco5.c kernel/src/drivers/mt76_trim5.c kernel/src/drivers/mt76_mcu.c -o $@

.PHONY: test-mt76-channel-vco5 test-mt76-cvco5 test-wifi-channel-vco5-log
test-core: test-mt76-channel-vco5 test-mt76-cvco5 test-wifi-channel-vco5-log
test-mt76-channel-vco5: build/tests/mt76-channel-vco5-host$(HOST_EXE)
	$<
build/tests/mt76-channel-vco5-host$(HOST_EXE): tools/test_mt76_channel_vco5.c tools/test_mt76_channel5.c kernel/src/drivers/mt76_channel_vco5.c kernel/src/drivers/mt76_cvco5.c kernel/src/drivers/mt76_trim5.c kernel/src/drivers/mt76_mcu.c $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -I kernel/include -iquote tools tools/test_mt76_channel_vco5.c kernel/src/drivers/mt76_channel_vco5.c kernel/src/drivers/mt76_cvco5.c kernel/src/drivers/mt76_trim5.c kernel/src/drivers/mt76_mcu.c -o $@
test-mt76-cvco5: build/tests/mt76-cvco5-host$(HOST_EXE)
	$< tools/fixtures/mt7610-5ghz-channel-vco.bin
build/tests/mt76-cvco5-host$(HOST_EXE): tools/test_mt76_cvco5.c kernel/src/drivers/mt76_cvco5.c kernel/src/drivers/mt76_mcu.c $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -I kernel/include tools/test_mt76_cvco5.c kernel/src/drivers/mt76_cvco5.c kernel/src/drivers/mt76_mcu.c -o $@
test-wifi-channel-vco5-log:
	$(PYTHON) -m unittest discover -s tools -p test_wifi_channel_vco5_log.py

.PHONY: test-wifi-cal5-log
test-core: test-wifi-cal5-log
test-wifi-cal5-log:
	PYTHONDONTWRITEBYTECODE=1 $(PYTHON) -m unittest discover -s tools -p test_wifi_cal5_log.py

# Firmware-only capture lives only in the dedicated diagnostic ELF.
build/ap-probe/haswell-firmware-core.o: kernel/diagnostics/haswell_firmware_core.c $(ZIG) $(KERNEL_HEADERS) kernel/diagnostics/haswell_observer_profile.h
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -c $< -o $@
build/ap-probe/haswell-firmware-adapter.o: kernel/diagnostics/haswell_firmware_adapter.c kernel/diagnostics/haswell_cache_context.inc kernel/diagnostics/haswell_alias_adapter.inc $(ZIG) $(KERNEL_HEADERS) $(LIMINE_PROTOCOL_DIR)/.ready kernel/diagnostics/haswell_observer_profile.h
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -c $< -o $@

.PHONY: test-haswell-firmware
test-core: test-haswell-firmware
test-haswell-firmware: build/tests/hsw-firmware-core$(HOST_EXE) build/tests/hsw-firmware-adapter$(HOST_EXE) build/tests/ecam-profile$(HOST_EXE) build/tests/air61-window-combined$(HOST_EXE)
	build/tests/hsw-firmware-core$(HOST_EXE) > build/tests/hsw-firmware-core.log
	build/tests/hsw-firmware-adapter$(HOST_EXE) > build/tests/hsw-firmware-refusal.log
	$(PYTHON) -m unittest discover -s tools -p test_hardware_haswell_firmware.py
	$(PYTHON) -m unittest discover -s tools -p test_haswell_vtd_read_audit.py
	$(PYTHON) -m unittest discover -s tools -p test_haswell_vtd_read_lifetime_audit.py
	$(PYTHON) -m unittest discover -s tools -p test_haswell_vtd_admission_audit.py
build/tests/hsw-firmware-core$(HOST_EXE): tools/test_haswell_firmware.c kernel/diagnostics/haswell_firmware_core.c kernel/include/srvros/haswell_firmware.h kernel/diagnostics/haswell_observer_profile.h
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -I kernel/include $< kernel/diagnostics/haswell_firmware_core.c -o $@
build/tests/hsw-firmware-adapter$(HOST_EXE): tools/test_haswell_firmware_adapter.c kernel/diagnostics/haswell_alias_core.c kernel/diagnostics/haswell_cache_context.inc kernel/diagnostics/haswell_alias_adapter.inc kernel/diagnostics/haswell_cache_walk.c kernel/src/x86_cache.c kernel/diagnostics/haswell_firmware_core.c kernel/diagnostics/haswell_firmware_adapter.c kernel/include/srvros/haswell_firmware.h $(LIMINE_PROTOCOL_DIR)/.ready kernel/diagnostics/haswell_observer_profile.h
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -I kernel/include -I $(LIMINE_PROTOCOL_DIR)/include $< kernel/diagnostics/haswell_firmware_core.c kernel/diagnostics/haswell_firmware_adapter.c kernel/diagnostics/haswell_cache_walk.c kernel/src/x86_cache.c kernel/diagnostics/haswell_alias_core.c -o $@

# xz diagnostic helper is injected only into disposable qualification images.
build/userspace/test_xz_probe.elf: tools/test_xz_probe.c $(USER_CRT0_OBJ) $(USER_LIB_OBJ) $(ZIG) userspace/app.ld
	mkdir -p build/userspace/xz-probe
	$(CC) $(USER_CFLAGS) -c tools/test_xz_probe.c -o build/userspace/xz-probe/probe.o
	$(LD) $(USER_APP_LDFLAGS) $(USER_CRT0_OBJ) build/userspace/xz-probe/probe.o $(USER_LIB_OBJ) -o $@

build/userspace/test_xz_alloc_probe.elf: tools/test_xz_probe.c $(XZ_DIR)/allocator.o $(addprefix $(XZ_DIR)/,$(XZ_LZMA_SOURCES:.c=.o)) $(USER_CRT0_OBJ) $(USER_LIB_OBJ) $(ZIG) userspace/app.ld
	mkdir -p build/userspace/xz-probe
	$(CC) $(USER_CFLAGS) $(XZ_INCLUDES) $(XZ_DEFS) -DXZ_ALLOC_DIAGNOSTIC -c tools/test_xz_probe.c -o build/userspace/xz-probe/alloc-probe.o
	$(LD) $(USER_APP_LDFLAGS) $(USER_CRT0_OBJ) build/userspace/xz-probe/alloc-probe.o $(XZ_DIR)/allocator.o $(addprefix $(XZ_DIR)/,$(XZ_LZMA_SOURCES:.c=.o)) $(USER_LIB_OBJ) -o $@

build/tests/workspace-gpt-driver$(HOST_EXE): tools/workspace_gpt_driver.c kernel/src/block.c kernel/src/block_claim.c $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -ffunction-sections -fdata-sections -I shared/include -I kernel/include $< -Wl,--gc-sections -o $@

.PHONY: test-mt76-rsn test-mt76-discovery5 test-wifi-discovery5-log
test-core: test-mt76-rsn test-mt76-discovery5 test-wifi-discovery5-log
test-wifi-discovery5-log:
	$(PYTHON) -m unittest discover -s tools -p test_wifi_discovery5_log.py
test-mt76-rsn: build/tests/mt76-rsn-host$(HOST_EXE)
	$<
build/tests/mt76-rsn-host$(HOST_EXE): tools/test_mt76_rsn.c kernel/src/drivers/mt76_rsn.c $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -I kernel/include $< kernel/src/drivers/mt76_rsn.c -o $@
test-mt76-discovery5: build/tests/mt76-discovery5-host$(HOST_EXE)
	$<
build/tests/mt76-discovery5-host$(HOST_EXE): tools/test_mt76_discovery5.c kernel/src/drivers/mt76_discovery5.c kernel/src/drivers/mt76_discovery.c kernel/src/drivers/mt76_rsn.c kernel/src/drivers/mt76_rx_window.c kernel/src/drivers/mt76_rx.c $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -I kernel/include $< kernel/src/drivers/mt76_discovery5.c kernel/src/drivers/mt76_discovery.c kernel/src/drivers/mt76_rsn.c kernel/src/drivers/mt76_rx_window.c kernel/src/drivers/mt76_rx.c -o $@

.PHONY: test-mt76-mgmt5
test-core: test-mt76-mgmt5
test-mt76-mgmt5: build/tests/mt76-mgmt5-host$(HOST_EXE)
	$<
build/tests/mt76-mgmt5-host$(HOST_EXE): tools/test_mt76_mgmt5.c kernel/src/drivers/mt76_mgmt5.c kernel/src/drivers/mt76_rsn.c $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -I kernel/include $< kernel/src/drivers/mt76_mgmt5.c kernel/src/drivers/mt76_rsn.c -o $@

.PHONY: test-wpa2-nonce
test-core: test-wpa2-nonce
test-wpa2-nonce: build/tests/wpa2-nonce-host$(HOST_EXE)
	$<
build/tests/wpa2-nonce-host$(HOST_EXE): tools/test_wpa2_nonce.c kernel/src/wpa2_nonce.c $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -I kernel/include $< -o $@

.PHONY: test-mt76-power5
test-core: test-mt76-power5
test-mt76-power5: build/tests/mt76-power5-host$(HOST_EXE)
	$<
build/tests/mt76-power5-host$(HOST_EXE): tools/test_mt76_power5.c kernel/src/drivers/mt76_power5.c $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -I kernel/include $< kernel/src/drivers/mt76_power5.c -o $@

.PHONY: test-profile-stream
test-profile-stream: test-portable-profiles test-profile-chooser test-file-stream build/tests/profile-ui-host$(HOST_EXE)
	$(PYTHON) tools/test_guest_profile_stream.py build/tests/guest-profile-host$(HOST_EXE) -v
	SRVROS_PROFILE_GUEST_TEST_BINARY=$(CURDIR)/build/tests/guest-profile-host$(HOST_EXE) $(PYTHON) tools/test_profile_stream.py -v
	build/tests/profile-ui-host$(HOST_EXE)

build/tests/profile-ui-host$(HOST_EXE): tools/test_profile_ui.c userspace/apps/deskprofiles/deskprofiles.c userspace/lib/include/srvros/profile_session.h $(wildcard userspace/widgets/include/srvros/*.h) ports/upstream/cjson/cJSON.c ports/upstream/cjson/cJSON.h
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -D_DARWIN_C_SOURCE -Wall -Wextra -Werror -ffunction-sections -fdata-sections -I shared/include -idirafter userspace/lib/include -I userspace/widgets/include -I ports/upstream/cjson tools/test_profile_ui.c ports/upstream/cjson/cJSON.c -Wl,--gc-sections -o $@

.PHONY: test-file-stream test-exfat-stream
test-core: test-exfat-stream
.PHONY: test-fat test-fat-fold
test-fat-fold: build/tests/fat-fold-host$(HOST_EXE)
	$(PYTHON) tools/generate_fat_fold.py --verify $<
build/tests/fat-fold-host$(HOST_EXE): tools/test_fat_fold.c kernel/src/fs/fat_fold.inc kernel/src/fs/fat_fold_data.inc
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror $< -o $@

test-fat: build/tests/fat-host$(HOST_EXE) test-fat-fold
	$(PYTHON) tools/test_fat.py --driver $<
build/tests/fat-host$(HOST_EXE): tools/test_fat.c tools/test_volume_stream.h tools/exfat_host_driver.c $(FS_CORE) $(FS_HEADERS) kernel/src/fs/exfat.c kernel/src/fs/sidecar_audit.inc kernel/src/fs/exfat_stream.inc kernel/src/block_claim.c kernel/src/vfs.c kernel/src/vfs_namespace.c $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(HOST_CC) -DSRVROS_EXFAT_HOST_TEST -std=c11 -O2 -Wall -Wextra -Werror -ffunction-sections -fdata-sections -I shared/include -I kernel/include $< $(FS_CORE) kernel/src/fs/exfat.c kernel/src/vfs.c kernel/src/vfs_namespace.c -Wl,--gc-sections -o $@

.PHONY: test-iso9660
test-iso9660: build/tests/ext2-host$(HOST_EXE)
	$(PYTHON) tools/test_iso9660.py --driver $<

.PHONY: test-ext4-links
test-ext4-links: build/tests/ext2-host$(HOST_EXE)
	$(PYTHON) tools/test_ext4_links.py --driver $<

.PHONY: test-ext4
test-ext4: build/tests/ext2-host$(HOST_EXE)
	$(PYTHON) tools/test_ext4.py --driver $<

.PHONY: test-ext3
test-ext3: build/tests/ext2-host$(HOST_EXE)
	$(PYTHON) tools/test_ext2.py --driver $< --ext3

.PHONY: test-ext2
test-ext2: build/tests/ext2-host$(HOST_EXE)
	$(PYTHON) tools/test_ext2.py --driver $<
build/tests/ext2-host$(HOST_EXE): tools/test_ext2.c tools/test_volume_stream.h tools/exfat_host_driver.c $(FS_CORE) $(FS_HEADERS) kernel/src/fs/exfat.c kernel/src/fs/sidecar_audit.inc kernel/src/fs/exfat_stream.inc kernel/src/block_claim.c kernel/src/vfs.c kernel/src/vfs_namespace.c $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(HOST_CC) -DSRVROS_EXFAT_HOST_TEST -std=c11 -O2 -Wall -Wextra -Werror -ffunction-sections -fdata-sections -I shared/include -I kernel/include $< $(FS_CORE) kernel/src/fs/exfat.c kernel/src/vfs.c kernel/src/vfs_namespace.c -Wl,--gc-sections -o $@

build/userspace/test_ext2_rename_guest.elf: tools/test_ext2_rename_guest.c $(USER_CRT0_OBJ) $(USER_LIB_OBJ) $(ZIG) userspace/app.ld
	mkdir -p build/userspace/ext2-rename
	$(CC) $(USER_CFLAGS) -c tools/test_ext2_rename_guest.c -o build/userspace/ext2-rename/probe.o
	$(LD) $(USER_APP_LDFLAGS) $(USER_CRT0_OBJ) build/userspace/ext2-rename/probe.o $(USER_LIB_OBJ) -o $@

build/userspace/test_ext4_links_guest.elf: tools/test_ext4_links_guest.c $(USER_CRT0_OBJ) $(USER_LIB_OBJ) $(ZIG) userspace/app.ld
	mkdir -p build/userspace/ext4-links
	$(CC) $(USER_CFLAGS) -c tools/test_ext4_links_guest.c -o build/userspace/ext4-links/probe.o
	$(LD) $(USER_APP_LDFLAGS) $(USER_CRT0_OBJ) build/userspace/ext4-links/probe.o $(USER_LIB_OBJ) -o $@

.PHONY: test-ext3-metadata
test-ext3-metadata: build/tests/ext2-write-host$(HOST_EXE)
	$(PYTHON) tools/test_ext3_metadata.py --driver $<

.PHONY: test-ext3-large
test-ext3-large: build/tests/ext2-write-host$(HOST_EXE)
	$(PYTHON) tools/test_ext3_large.py --driver $<

.PHONY: test-ext4-fast
test-ext4-fast: build/tests/ext2-write-host$(HOST_EXE)
	$(PYTHON) tools/test_ext4_fast.py --driver $<
	$(PYTHON) tools/test_ext4_fast_dirs.py --driver $<
	$(PYTHON) tools/test_ext4_fast_links.py --driver $<
	$(PYTHON) tools/test_ext4_fast_orphans.py --driver $<
	$(PYTHON) tools/test_ext4_fast_truncate.py --driver $<

.PHONY: test-ext-recovery
test-ext-recovery: build/tests/ext2-write-host$(HOST_EXE)
	$(PYTHON) tools/test_ext_recovery.py --driver $<

.PHONY: test-ext-orphans
test-ext-orphans: build/tests/ext2-write-host$(HOST_EXE)
	$(PYTHON) tools/test_ext_orphans.py --driver $<

.PHONY: test-ext3-data
test-ext3-data: build/tests/ext2-write-host$(HOST_EXE)
	$(PYTHON) tools/test_ext3_data.py --driver $<

.PHONY: test-ext3-revokes
test-ext3-revokes: build/tests/ext2-write-host$(HOST_EXE)
	$(PYTHON) tools/test_ext3_revokes.py --driver $<

.PHONY: test-ext4-write
test-ext4-write: build/tests/ext2-write-host$(HOST_EXE)
	$(PYTHON) tools/test_ext2_write.py --driver $< --ext4

.PHONY: test-ext3-write
test-ext3-write: build/tests/ext2-write-host$(HOST_EXE)
	$(PYTHON) tools/test_ext2_write.py --driver $< --ext3

.PHONY: test-ext2-write
test-ext2-write: build/tests/ext2-write-host$(HOST_EXE)
	$(PYTHON) tools/test_ext2_write.py --driver $<
build/tests/ext2-write-host$(HOST_EXE): tools/test_ext2_write.c tools/exfat_host_driver.c $(FS_CORE) $(FS_HEADERS) kernel/src/fs/exfat.c kernel/src/fs/sidecar_audit.inc kernel/src/fs/exfat_stream.inc kernel/src/block_claim.c kernel/src/vfs.c kernel/src/vfs_namespace.c $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(HOST_CC) -DSRVROS_EXFAT_HOST_TEST -std=c11 -O2 -Wall -Wextra -Werror -ffunction-sections -fdata-sections -I shared/include -I kernel/include $< $(FS_CORE) kernel/src/fs/exfat.c kernel/src/vfs.c kernel/src/vfs_namespace.c -Wl,--gc-sections -o $@

.PHONY: test-fat-write
test-fat-write: build/tests/fat-write-host$(HOST_EXE)
	$(PYTHON) tools/test_fat_write.py --driver $<
build/tests/fat-write-host$(HOST_EXE): tools/test_fat_write.c tools/exfat_host_driver.c $(FS_CORE) $(FS_HEADERS) kernel/src/fs/exfat.c kernel/src/fs/sidecar_audit.inc kernel/src/fs/exfat_stream.inc kernel/src/block_claim.c kernel/src/vfs.c kernel/src/vfs_namespace.c $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(HOST_CC) -DSRVROS_EXFAT_HOST_TEST -std=c11 -O2 -Wall -Wextra -Werror -ffunction-sections -fdata-sections -I shared/include -I kernel/include $< $(FS_CORE) kernel/src/fs/exfat.c kernel/src/vfs.c kernel/src/vfs_namespace.c -Wl,--gc-sections -o $@

.PHONY: test-fat-recovery
test-fat-recovery: build/tests/fat-recovery-host$(HOST_EXE)
	$(PYTHON) tools/test_fat_recovery.py --driver $<
build/tests/fat-recovery-host$(HOST_EXE): tools/test_fat_recovery.c tools/exfat_host_driver.c $(FS_CORE) $(FS_HEADERS) kernel/src/fs/exfat.c kernel/src/fs/sidecar_audit.inc kernel/src/fs/exfat_stream.inc kernel/src/block_claim.c kernel/src/vfs.c kernel/src/vfs_namespace.c $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(HOST_CC) -DSRVROS_EXFAT_HOST_TEST -std=c11 -O2 -Wall -Wextra -Werror -ffunction-sections -fdata-sections -I shared/include -I kernel/include $< $(FS_CORE) kernel/src/fs/exfat.c kernel/src/vfs.c kernel/src/vfs_namespace.c -Wl,--gc-sections -o $@

.PHONY: test-filesystem
test-core: test-filesystem
test-filesystem: build/tests/filesystem-host$(HOST_EXE)
	$<
build/tests/filesystem-host$(HOST_EXE): tools/test_filesystem.c kernel/src/fs/filesystem.c $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(HOST_CC) -DSRVROS_FS_HOST_TEST -std=c11 -O2 -Wall -Wextra -Werror -ffunction-sections -fdata-sections -I shared/include -I kernel/include $< kernel/src/fs/filesystem.c -Wl,--gc-sections -o $@

test-file-stream: build/tests/file-stream-manager-host$(HOST_EXE) build/tests/file-stream-syscall-host$(HOST_EXE) build/tests/file-stream-process-host$(HOST_EXE) build/tests/file-stream-cleanup-host$(HOST_EXE)
	build/tests/file-stream-manager-host$(HOST_EXE)
	build/tests/file-stream-syscall-host$(HOST_EXE)
	build/tests/file-stream-process-host$(HOST_EXE)
	build/tests/file-stream-cleanup-host$(HOST_EXE)

build/tests/file-stream-manager-host$(HOST_EXE): tools/test_file_stream.c kernel/src/file_stream.c $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -ffunction-sections -fdata-sections -I shared/include -I kernel/include $< -Wl,--gc-sections -o $@

build/tests/file-stream-syscall-host$(HOST_EXE): tools/test_file_stream_syscall.c kernel/src/arch/x86_64/syscall.c $(KERNEL_HEADERS) $(LIMINE_PROTOCOL_DIR)/.ready
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -ffunction-sections -fdata-sections -I shared/include -I kernel/include -I $(LIMINE_PROTOCOL_DIR)/include $< -Wl,--gc-sections -o $@

build/tests/file-stream-process-host$(HOST_EXE): tools/test_file_stream_process.c tools/test_process_output.c tools/test_process_teardown.inc tools/test_process_teardown_fault.c kernel/src/process.c kernel/src/vfs_namespace.c kernel/src/pty.c kernel/src/pty_model.c $(KERNEL_HEADERS) $(LIMINE_PROTOCOL_DIR)/.ready
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -ffunction-sections -fdata-sections -I shared/include -I kernel/include -I $(LIMINE_PROTOCOL_DIR)/include -DSRVROS_PTY_HOST_TEST $< tools/test_process_teardown_fault.c kernel/src/vfs_namespace.c kernel/src/pty.c kernel/src/pty_model.c -Wl,--gc-sections -o $@

build/tests/file-stream-cleanup-host$(HOST_EXE): tools/test_file_stream_cleanup.c kernel/src/process.c $(KERNEL_HEADERS) $(LIMINE_PROTOCOL_DIR)/.ready
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -ffunction-sections -fdata-sections -I shared/include -I kernel/include -I $(LIMINE_PROTOCOL_DIR)/include $< -Wl,--gc-sections -o $@

test-exfat-stream:
	CC="$(HOST_CC)" $(PYTHON) tools/test_exfat_stream.py


# Injected only into disposable GNU diff qualification images.
build/userspace/test_diff_probe.elf: tools/test_diff_probe.c $(USER_CRT0_OBJ) $(USER_LIB_OBJ) $(ZIG) userspace/app.ld
	mkdir -p build/userspace/diff-probe
	$(CC) $(USER_CFLAGS) -c tools/test_diff_probe.c -o build/userspace/diff-probe/probe.o
	$(LD) $(USER_APP_LDFLAGS) $(USER_CRT0_OBJ) build/userspace/diff-probe/probe.o $(USER_LIB_OBJ) -o $@

.PHONY: test-mt76-power5-capture
test-core: test-mt76-power5-capture
test-mt76-power5-capture: build/tests/mt76-power5-capture-host$(HOST_EXE)
	$<
build/tests/mt76-power5-capture-host$(HOST_EXE): tools/test_mt76_power5_capture.c kernel/src/drivers/mt76_power5_capture.c kernel/src/drivers/mt76_power5.c $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -I kernel/include $< kernel/src/drivers/mt76_power5_capture.c kernel/src/drivers/mt76_power5.c -o $@

.PHONY: test-mt76-power5-cycle
test-core: test-mt76-power5-cycle
test-mt76-power5-cycle: build/tests/mt76-power5-cycle-host$(HOST_EXE)
	$<
build/tests/mt76-power5-cycle-host$(HOST_EXE): tools/test_mt76_power5_cycle.c kernel/src/drivers/mt76_power5_cycle.c kernel/src/drivers/mt76_power5_capture.c kernel/src/drivers/mt76_power5.c $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -I kernel/include $< kernel/src/drivers/mt76_power5_cycle.c kernel/src/drivers/mt76_power5_capture.c kernel/src/drivers/mt76_power5.c -o $@

.PHONY: test-xhci-power5
test-core: test-xhci-power5
test-xhci-power5: build/tests/xhci-power5-host$(HOST_EXE)
	$<
build/tests/xhci-power5-host$(HOST_EXE): tools/test_xhci_wifi_power5.c kernel/src/drivers/xhci_wifi_power5.inc kernel/src/drivers/mt76_power5_cycle.c kernel/src/drivers/mt76_power5_capture.c kernel/src/drivers/mt76_power5.c $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(HOST_CC) -std=gnu11 -O2 -Wall -Wextra -Werror -I kernel/include $< kernel/src/drivers/mt76_power5_cycle.c kernel/src/drivers/mt76_power5_capture.c kernel/src/drivers/mt76_power5.c -o $@

.PHONY: test-wifi-power5-log
test-core: test-wifi-power5-log
test-wifi-power5-log:
	PYTHONDONTWRITEBYTECODE=1 $(PYTHON) -m unittest discover -s tools -p test_wifi_power5_log.py

# Injected only into disposable GNU Patch qualification images.
build/userspace/test_patch_probe.elf: tools/test_patch_probe.c $(USER_CRT0_OBJ) $(USER_LIB_OBJ) $(ZIG) userspace/app.ld
	mkdir -p build/userspace/patch-probe
	$(CC) $(USER_CFLAGS) -c tools/test_patch_probe.c -o build/userspace/patch-probe/probe.o
	$(LD) $(USER_APP_LDFLAGS) $(USER_CRT0_OBJ) build/userspace/patch-probe/probe.o $(USER_LIB_OBJ) -o $@

build/ap-probe/haswell-cache-walk.o: kernel/diagnostics/haswell_cache_walk.c $(ZIG) $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -c $< -o $@
.PHONY: test-haswell-cache-context
test-core: test-haswell-cache-context
test-haswell-cache-context: build/tests/hsw-cache-walk$(HOST_EXE) build/tests/hsw-cache-adapter$(HOST_EXE)
	build/tests/hsw-cache-walk$(HOST_EXE)
	build/tests/hsw-cache-adapter$(HOST_EXE) > build/tests/hsw-cache-refusal.log
	$(PYTHON) -m unittest discover -s tools -p test_hardware_haswell_cache.py
build/tests/hsw-cache-walk$(HOST_EXE): tools/test_haswell_cache_walk.c kernel/diagnostics/haswell_cache_walk.c kernel/include/srvros/haswell_cache_context.h
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -I kernel/include $< kernel/diagnostics/haswell_cache_walk.c -o $@
build/tests/hsw-cache-adapter$(HOST_EXE): tools/test_haswell_cache_adapter.c kernel/diagnostics/haswell_firmware_adapter.c kernel/diagnostics/haswell_cache_context.inc kernel/diagnostics/haswell_alias_adapter.inc kernel/diagnostics/haswell_cache_walk.c kernel/diagnostics/haswell_firmware_core.c kernel/src/x86_cache.c $(KERNEL_HEADERS) $(LIMINE_PROTOCOL_DIR)/.ready kernel/diagnostics/haswell_observer_profile.h
	@mkdir -p $(@D)
	$(HOST_CC) -DSRVROS_HCC_HOST_TEST -std=c11 -O2 -Wall -Wextra -Werror -I kernel/include -I $(LIMINE_PROTOCOL_DIR)/include $< kernel/diagnostics/haswell_firmware_adapter.c kernel/diagnostics/haswell_cache_walk.c kernel/diagnostics/haswell_firmware_core.c kernel/src/x86_cache.c -o $@

.PHONY: test-mt76-handoff5
test-core: test-mt76-handoff5
test-mt76-handoff5: build/tests/mt76-handoff5-host$(HOST_EXE)
	$<
build/tests/mt76-handoff5-host$(HOST_EXE): tools/test_mt76_handoff5.c kernel/src/drivers/mt76_handoff5.c kernel/include/srvros/mt76_handoff5.h
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -I kernel/include $< kernel/src/drivers/mt76_handoff5.c -o $@

.PHONY: test-xhci-handoff5
test-core: test-xhci-handoff5
test-xhci-handoff5: build/tests/xhci-handoff5-host$(HOST_EXE)
	$<
build/tests/xhci-handoff5-host$(HOST_EXE): tools/test_xhci_wifi_handoff5.c kernel/src/drivers/xhci_wifi_handoff5.inc kernel/src/drivers/mt76_handoff5.c $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(HOST_CC) -std=gnu11 -O2 -Wall -Wextra -Werror -I kernel/include $< kernel/src/drivers/mt76_handoff5.c -o $@

.PHONY: test-wifi-handoff5-log
test-core: test-wifi-handoff5-log
test-wifi-handoff5-log:
	PYTHONDONTWRITEBYTECODE=1 $(PYTHON) -m unittest discover -s tools -p test_wifi_handoff5_log.py

build/ap-probe/haswell-alias-core.o: kernel/diagnostics/haswell_alias_core.c $(ZIG) $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -c $< -o $@

.PHONY: test-haswell-alias-context
test-core: test-haswell-alias-context
test-haswell-alias-context: build/tests/hsw-alias-core$(HOST_EXE) build/tests/hsw-alias-adapter$(HOST_EXE)
	build/tests/hsw-alias-core$(HOST_EXE)
	build/tests/hsw-alias-adapter$(HOST_EXE) > build/tests/hsw-alias-refusal.log
	$(PYTHON) -m unittest discover -s tools -p test_hardware_haswell_alias.py
build/tests/hsw-alias-core$(HOST_EXE): tools/test_haswell_alias_core.c kernel/diagnostics/haswell_alias_core.c $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -I kernel/include $< kernel/diagnostics/haswell_alias_core.c -o $@
build/tests/hsw-alias-adapter$(HOST_EXE): tools/test_haswell_cache_adapter.c kernel/diagnostics/haswell_firmware_adapter.c kernel/diagnostics/haswell_cache_context.inc kernel/diagnostics/haswell_alias_adapter.inc kernel/diagnostics/haswell_alias_core.c kernel/diagnostics/haswell_cache_walk.c kernel/diagnostics/haswell_firmware_core.c kernel/src/x86_cache.c $(KERNEL_HEADERS) $(LIMINE_PROTOCOL_DIR)/.ready kernel/diagnostics/haswell_observer_profile.h
	@mkdir -p $(@D)
	$(HOST_CC) -DSRVROS_HCC_HOST_TEST -DSRVROS_HAC_HOST_TEST -std=c11 -O2 -Wall -Wextra -Werror -I kernel/include -I $(LIMINE_PROTOCOL_DIR)/include $< kernel/diagnostics/haswell_firmware_adapter.c kernel/diagnostics/haswell_alias_core.c kernel/diagnostics/haswell_cache_walk.c kernel/diagnostics/haswell_firmware_core.c kernel/src/x86_cache.c -o $@

.PHONY: test-haswell-alias-layout
test-haswell-alias-context: test-haswell-alias-layout
test-haswell-alias-layout: build/tests/hsw-alias-ecam$(HOST_EXE)
	$<
	$(PYTHON) -m unittest discover -s tools -p test_haswell_alias_layout.py
build/tests/hsw-alias-ecam$(HOST_EXE): tools/test_haswell_alias_ecam.c kernel/src/arch/x86_64/pci.c kernel/src/arch/x86_64/io.h kernel/src/memory/vmm.c kernel/diagnostics/haswell_alias_core.c $(KERNEL_HEADERS) $(LIMINE_PROTOCOL_DIR)/.ready
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -ffunction-sections -fdata-sections -I shared/include -I kernel/include -I $(LIMINE_PROTOCOL_DIR)/include $< kernel/diagnostics/haswell_alias_core.c -Wl,--gc-sections -o $@

.PHONY: test-mt76-peer5
test-core: test-mt76-peer5
test-mt76-peer5: build/tests/mt76-peer5-host$(HOST_EXE)
	$<
build/tests/mt76-peer5-host$(HOST_EXE): tools/test_mt76_peer5.c tools/test_mt76_discovery5.c kernel/src/drivers/mt76_peer5.c kernel/src/drivers/mt76_mgmt5.c kernel/src/drivers/mt76_discovery5.c kernel/src/drivers/mt76_discovery.c kernel/src/drivers/mt76_rsn.c kernel/src/drivers/mt76_rx_window.c kernel/src/drivers/mt76_rx.c $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -I kernel/include $< kernel/src/drivers/mt76_peer5.c kernel/src/drivers/mt76_mgmt5.c kernel/src/drivers/mt76_discovery5.c kernel/src/drivers/mt76_discovery.c kernel/src/drivers/mt76_rsn.c kernel/src/drivers/mt76_rx_window.c kernel/src/drivers/mt76_rx.c -o $@

.PHONY: test-xhci-peer5
test-core: test-xhci-peer5
test-xhci-peer5: build/tests/xhci-peer5-host$(HOST_EXE)
	$<
build/tests/xhci-peer5-host$(HOST_EXE): tools/test_xhci_wifi_peer5.c kernel/src/drivers/xhci_wifi_peer5.inc kernel/src/drivers/mt76_mgmt5.c kernel/src/drivers/mt76_rsn.c $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -I kernel/include $< kernel/src/drivers/mt76_mgmt5.c kernel/src/drivers/mt76_rsn.c -o $@

.PHONY: test-wifi-peer5-log
test-core: test-wifi-peer5-log
test-wifi-peer5-log:
	PYTHONDONTWRITEBYTECODE=1 $(PYTHON) -m unittest discover -s tools -p test_wifi_peer5_log.py

.PHONY: test-haswell-ecam-proposal
test-haswell-alias-context: test-haswell-ecam-proposal
test-haswell-ecam-proposal: test-haswell-alias-layout
	$(PYTHON) -m unittest discover -s tools -p test_haswell_ecam_proposal.py

test-core: test-pro112-ecam
.PHONY: test-pro112-ecam
test-pro112-ecam: build/tests/pro112-boot_gate$(HOST_EXE) build/tests/pro112-pci$(HOST_EXE) build/tests/pro112-profile$(HOST_EXE)
	build/tests/pro112-boot_gate$(HOST_EXE)
	build/tests/pro112-pci$(HOST_EXE)
	$(PYTHON) -m unittest discover -s tools -p test_pro112_ecam.py
build/tests/pro112-boot_gate$(HOST_EXE) build/tests/pro112-pci$(HOST_EXE) build/tests/pro112-profile$(HOST_EXE): build/tests/pro112-%$(HOST_EXE): tools/test_ecam_%.c tools/test_ecam_profile.c tools/test_ecam_boot_gate.c tools/test_ecam_boot.c kernel/src/arch/x86_64/pci.c kernel/diagnostics/haswell_ecam_report.c kernel/diagnostics/haswell_ecam_boot.c kernel/src/memory/vmm.c kernel/src/memory/ecam_boot.inc kernel/diagnostics/haswell_firmware_core.c kernel/src/x86_cache.c $(KERNEL_HEADERS) $(LIMINE_PROTOCOL_DIR)/.ready kernel/diagnostics/haswell_observer_profile.h
	@mkdir -p $(@D)
	$(HOST_CC) -DSRVROS_PRO112_DISPLAY -DSRVROS_PRO112_ECAM -std=c11 -O2 -Wall -Wextra -Werror -ffunction-sections -fdata-sections -I shared/include -I kernel/include -I $(LIMINE_PROTOCOL_DIR)/include $< kernel/diagnostics/haswell_firmware_core.c kernel/src/x86_cache.c -Wl,--gc-sections -o $@

.PHONY: test-ecam-boot
test-core: test-ecam-boot
test-ecam-boot: build/tests/ecam-boot$(HOST_EXE) build/tests/ecam-boot-gate$(HOST_EXE) build/tests/ecam-profile$(HOST_EXE) build/tests/ecam-pci$(HOST_EXE)
	build/tests/ecam-boot$(HOST_EXE)
	build/tests/ecam-boot-gate$(HOST_EXE)
	build/tests/ecam-pci$(HOST_EXE)
	$(PYTHON) -m unittest discover -s tools -p test_hardware_haswell_ecam.py
build/tests/ecam-profile$(HOST_EXE): tools/test_ecam_profile.c tools/test_ecam_boot_gate.c tools/test_ecam_boot.c kernel/diagnostics/haswell_ecam_report.c kernel/diagnostics/haswell_ecam_boot.c kernel/src/memory/vmm.c kernel/src/memory/ecam_boot.inc kernel/diagnostics/haswell_firmware_core.c kernel/src/x86_cache.c $(KERNEL_HEADERS) $(LIMINE_PROTOCOL_DIR)/.ready kernel/diagnostics/haswell_observer_profile.h
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -ffunction-sections -fdata-sections -I shared/include -I kernel/include -I $(LIMINE_PROTOCOL_DIR)/include $< kernel/diagnostics/haswell_firmware_core.c kernel/src/x86_cache.c -Wl,--gc-sections -o $@
build/tests/ecam-boot$(HOST_EXE): tools/test_ecam_boot.c kernel/src/memory/vmm.c kernel/src/memory/ecam_boot.inc $(KERNEL_HEADERS) $(LIMINE_PROTOCOL_DIR)/.ready
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -ffunction-sections -fdata-sections -I shared/include -I kernel/include -I $(LIMINE_PROTOCOL_DIR)/include $< -Wl,--gc-sections -o $@
build/tests/ecam-pci$(HOST_EXE): tools/test_ecam_pci.c tools/test_ecam_profile.c tools/test_ecam_boot_gate.c tools/test_ecam_boot.c kernel/src/arch/x86_64/pci.c kernel/diagnostics/haswell_ecam_report.c kernel/diagnostics/haswell_ecam_boot.c kernel/src/memory/vmm.c kernel/src/memory/ecam_boot.inc kernel/diagnostics/haswell_firmware_core.c kernel/src/x86_cache.c $(KERNEL_HEADERS) $(LIMINE_PROTOCOL_DIR)/.ready kernel/diagnostics/haswell_observer_profile.h
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -ffunction-sections -fdata-sections -I shared/include -I kernel/include -I $(LIMINE_PROTOCOL_DIR)/include $< kernel/diagnostics/haswell_firmware_core.c kernel/src/x86_cache.c -Wl,--gc-sections -o $@
build/tests/ecam-boot-gate$(HOST_EXE): tools/test_ecam_boot_gate.c tools/test_ecam_boot.c kernel/diagnostics/haswell_ecam_boot.c kernel/src/memory/vmm.c kernel/src/memory/ecam_boot.inc kernel/diagnostics/haswell_firmware_core.c kernel/src/x86_cache.c $(KERNEL_HEADERS) $(LIMINE_PROTOCOL_DIR)/.ready kernel/diagnostics/haswell_observer_profile.h
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -ffunction-sections -fdata-sections -I shared/include -I kernel/include -I $(LIMINE_PROTOCOL_DIR)/include $< kernel/diagnostics/haswell_firmware_core.c kernel/src/x86_cache.c -Wl,--gc-sections -o $@

.PHONY: test-mt76-join5
test-core: test-mt76-join5
test-mt76-join5: build/tests/mt76-join5-host$(HOST_EXE)
	$<
build/tests/mt76-join5-host$(HOST_EXE): tools/test_mt76_join5.c kernel/src/drivers/mt76_join5.c kernel/src/drivers/mt76_mgmt5.c kernel/src/drivers/mt76_rsn.c $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -I kernel/include $< kernel/src/drivers/mt76_join5.c kernel/src/drivers/mt76_mgmt5.c kernel/src/drivers/mt76_rsn.c -o $@

.PHONY: test-xhci-tx5
test-core: test-xhci-tx5
test-xhci-tx5: build/tests/xhci-tx5-host$(HOST_EXE)
	$<
build/tests/xhci-tx5-host$(HOST_EXE): tools/test_xhci_wifi_tx5.c kernel/src/drivers/xhci_wifi_tx5.inc $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -I kernel/include $< -o $@

.PHONY: test-wifi-tx5-log
test-core: test-wifi-tx5-log
test-wifi-tx5-log:
	PYTHONDONTWRITEBYTECODE=1 $(PYTHON) -m unittest discover -s tools -p test_wifi_tx5_log.py

.PHONY: test-xhci-join5
test-core: test-xhci-join5
test-xhci-join5: build/tests/xhci-join5-host$(HOST_EXE)
	$<
build/tests/xhci-join5-host$(HOST_EXE): tools/test_xhci_wifi_join5.c kernel/src/drivers/xhci_wifi_join5.inc kernel/src/drivers/mt76_eapol5.c kernel/src/drivers/mt76_join5.c kernel/src/drivers/mt76_mac_cycle.c kernel/src/drivers/mt76_mgmt5.c kernel/src/drivers/mt76_rx.c kernel/src/drivers/mt76_rsn.c $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(HOST_CC) -std=gnu11 -O2 -Wall -Wextra -Werror -I kernel/include $< kernel/src/drivers/mt76_eapol5.c kernel/src/drivers/mt76_join5.c kernel/src/drivers/mt76_mac_cycle.c kernel/src/drivers/mt76_mgmt5.c kernel/src/drivers/mt76_rx.c kernel/src/drivers/mt76_rsn.c -o $@

.PHONY: test-wifi-join5-log
test-core: test-wifi-join5-log
test-wifi-join5-log: build/tests/xhci-join5-host$(HOST_EXE)
	PYTHONDONTWRITEBYTECODE=1 $(PYTHON) -m unittest discover -s tools -p test_wifi_join5_log.py

.PHONY: test-wpa2-crypto
test-core: test-wpa2-crypto
test-wpa2-crypto: build/tests/wpa2-crypto-host$(HOST_EXE) build/tests/wpa2-crypto-shared.so
	build/tests/wpa2-crypto-host$(HOST_EXE)
	$(PYTHON) tools/test_wpa2_crypto.py build/tests/wpa2-crypto-shared.so
build/tests/wpa2-crypto-host$(HOST_EXE): tools/test_wpa2_crypto.c kernel/src/wpa2_crypto.c kernel/include/srvros/wpa2_crypto.h
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -I kernel/include $< -o $@
build/tests/wpa2-crypto-shared.so: kernel/src/wpa2_crypto.c kernel/include/srvros/wpa2_crypto.h
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -fPIC -shared -I kernel/include $< -o $@

.PHONY: test-wpa2-handshake
test-core: test-wpa2-handshake
test-wpa2-handshake: build/tests/wpa2-keywrap-host$(HOST_EXE) build/tests/wpa2-handshake-host$(HOST_EXE)
	build/tests/wpa2-keywrap-host$(HOST_EXE)
	build/tests/wpa2-handshake-host$(HOST_EXE)
build/tests/wpa2-keywrap-host$(HOST_EXE): tools/test_wpa2_keywrap.c kernel/src/wpa2_keywrap.c kernel/src/wpa2_aes128.c kernel/include/srvros/wpa2_keywrap.h
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -I kernel/include $< kernel/src/wpa2_keywrap.c -o $@
build/tests/wpa2-handshake-host$(HOST_EXE): tools/test_wpa2_handshake.c tools/fixtures/wpa2-handshake-synthetic.h kernel/src/wpa2_handshake.c kernel/src/wpa2_keywrap.c kernel/src/wpa2_aes128.c kernel/src/wpa2_crypto.c kernel/src/drivers/mt76_rsn.c $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -I kernel/include $< kernel/src/wpa2_handshake.c kernel/src/wpa2_keywrap.c kernel/src/wpa2_aes128.c kernel/src/wpa2_crypto.c kernel/src/drivers/mt76_rsn.c -o $@

# Optional independent crypto oracle;requires host Python cryptography.
.PHONY: test-wpa2-handshake-differential
test-wpa2-handshake-differential: build/tests/wpa2-handshake-shared.so
	$(PYTHON) tools/test_wpa2_handshake.py $<
build/tests/wpa2-handshake-shared.so: tools/wpa2_handshake_probe.c kernel/src/wpa2_handshake.c kernel/src/wpa2_keywrap.c kernel/src/wpa2_aes128.c kernel/src/wpa2_crypto.c kernel/src/drivers/mt76_rsn.c $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -fPIC -shared -I kernel/include $< kernel/src/wpa2_handshake.c kernel/src/wpa2_keywrap.c kernel/src/wpa2_aes128.c kernel/src/wpa2_crypto.c kernel/src/drivers/mt76_rsn.c -o $@

.PHONY: test-mt76-eapol5
test-core: test-mt76-eapol5
test-mt76-eapol5: build/tests/mt76-eapol5-host$(HOST_EXE)
	$<
build/tests/mt76-eapol5-host$(HOST_EXE): tools/test_mt76_eapol5.c tools/fixtures/wpa2-handshake-synthetic.h kernel/src/drivers/mt76_eapol5.c kernel/src/drivers/mt76_rx.c kernel/src/drivers/mt76_rsn.c kernel/src/wpa2_handshake.c kernel/src/wpa2_crypto.c kernel/src/wpa2_keywrap.c kernel/src/wpa2_aes128.c $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -I kernel/include $< kernel/src/drivers/mt76_eapol5.c kernel/src/drivers/mt76_rx.c kernel/src/drivers/mt76_rsn.c kernel/src/wpa2_handshake.c kernel/src/wpa2_crypto.c kernel/src/wpa2_keywrap.c kernel/src/wpa2_aes128.c -o $@

.PHONY: test-wifi-eapol5-log
test-core: test-wifi-eapol5-log
test-wifi-eapol5-log: build/tests/xhci-join5-host$(HOST_EXE)
	PYTHONDONTWRITEBYTECODE=1 $(PYTHON) -m unittest discover -s tools -p test_wifi_eapol5_log.py

.PHONY: test-wpa2-ccmp
test-core: test-wpa2-ccmp
test-wpa2-ccmp: build/tests/wpa2-ccmp-host$(HOST_EXE)
	$<
build/tests/wpa2-ccmp-host$(HOST_EXE): tools/test_wpa2_ccmp.c tools/fixtures/wpa2-ccmp-synthetic.h tools/fixtures/wpa2-handshake-synthetic.h kernel/src/wpa2_ccmp.c kernel/src/wpa2_aes128.c kernel/src/wpa2_handshake.c kernel/src/wpa2_crypto.c kernel/src/wpa2_keywrap.c kernel/src/drivers/mt76_rsn.c $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -I kernel/include $< kernel/src/wpa2_ccmp.c kernel/src/wpa2_aes128.c kernel/src/wpa2_handshake.c kernel/src/wpa2_crypto.c kernel/src/wpa2_keywrap.c kernel/src/drivers/mt76_rsn.c -o $@

.PHONY: test-wpa2-ccmp-differential
test-wpa2-ccmp-differential: build/tests/wpa2-ccmp-shared.so
	$(PYTHON) tools/test_wpa2_ccmp.py $<
build/tests/wpa2-ccmp-shared.so: tools/wpa2_handshake_probe.c kernel/src/wpa2_ccmp.c kernel/src/wpa2_aes128.c kernel/src/wpa2_handshake.c kernel/src/wpa2_crypto.c kernel/src/wpa2_keywrap.c kernel/src/drivers/mt76_rsn.c $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -fPIC -shared -I kernel/include $< kernel/src/wpa2_ccmp.c kernel/src/wpa2_aes128.c kernel/src/wpa2_handshake.c kernel/src/wpa2_crypto.c kernel/src/wpa2_keywrap.c kernel/src/drivers/mt76_rsn.c -o $@

.PHONY: test-air61-window
test-core: test-air61-window
test-air61-window: build/tests/air61-window$(HOST_EXE)
	build/tests/air61-window$(HOST_EXE)
build/tests/air61-window$(HOST_EXE): tools/test_air61_window.c kernel/src/memory/vmm.c kernel/src/memory/air61_window.inc kernel/diagnostics/haswell_alias_core.c $(KERNEL_HEADERS) $(LIMINE_PROTOCOL_DIR)/.ready
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -ffunction-sections -fdata-sections -I shared/include -I kernel/include -I $(LIMINE_PROTOCOL_DIR)/include $< kernel/diagnostics/haswell_alias_core.c -Wl,--gc-sections -o $@

build/ap-probe/window-gate.o: kernel/diagnostics/air61_window_gate.c kernel/diagnostics/haswell_ecam_boot.c $(KERNEL_HEADERS) $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -c $< -o $@
build/ap-probe/window-report.o: kernel/diagnostics/air61_window_report.c $(KERNEL_HEADERS) $(ZIG)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -c $< -o $@

.PHONY: test-air61-window-profile
test-core: test-air61-window-profile
test-air61-window-profile: build/tests/air61-window-profile$(HOST_EXE) build/tests/air61-window-combined$(HOST_EXE)
	$(PYTHON) -m unittest discover -s tools -p test_hardware_air61_window.py
build/tests/air61-window-profile$(HOST_EXE): tools/test_air61_window_profile.c tools/test_air61_window.c kernel/src/memory/air61_window.inc kernel/src/memory/vmm.c kernel/diagnostics/air61_window_gate.c kernel/diagnostics/haswell_ecam_boot.c kernel/diagnostics/air61_window_report.c kernel/diagnostics/haswell_alias_core.c kernel/diagnostics/haswell_firmware_core.c kernel/src/x86_cache.c $(KERNEL_HEADERS) $(LIMINE_PROTOCOL_DIR)/.ready kernel/diagnostics/haswell_observer_profile.h
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -ffunction-sections -fdata-sections -I shared/include -I kernel/include -I $(LIMINE_PROTOCOL_DIR)/include $< kernel/diagnostics/haswell_alias_core.c kernel/diagnostics/haswell_firmware_core.c kernel/src/x86_cache.c -Wl,--gc-sections -o $@
build/tests/air61-window-combined$(HOST_EXE): tools/test_air61_window_combined.c tools/test_ecam_profile.c tools/test_ecam_boot_gate.c tools/test_ecam_boot.c kernel/diagnostics/air61_window_gate.c kernel/diagnostics/air61_window_report.c kernel/diagnostics/haswell_ecam_boot.c kernel/src/memory/air61_window.inc kernel/diagnostics/haswell_ecam_report.c kernel/src/memory/vmm.c kernel/src/memory/ecam_boot.inc kernel/diagnostics/haswell_alias_core.c kernel/diagnostics/haswell_firmware_core.c kernel/src/x86_cache.c $(KERNEL_HEADERS) $(LIMINE_PROTOCOL_DIR)/.ready kernel/diagnostics/haswell_observer_profile.h
	@mkdir -p $(@D)
	$(HOST_CC) -DSRVROS_ECAM_GATE_HOST_TEST -std=c11 -O2 -Wall -Wextra -Werror -ffunction-sections -fdata-sections -I shared/include -I kernel/include -I $(LIMINE_PROTOCOL_DIR)/include $< kernel/diagnostics/air61_window_gate.c kernel/diagnostics/air61_window_report.c kernel/diagnostics/haswell_alias_core.c kernel/diagnostics/haswell_firmware_core.c kernel/src/x86_cache.c -Wl,--gc-sections -o $@

.PHONY: test-mt76-wpa5
test-core: test-mt76-wpa5
test-mt76-wpa5: build/tests/mt76-wpa5-host$(HOST_EXE)
	$<
WIFI_PROVIDER5_SOURCE := kernel/src/drivers/mt76_net5.c kernel/src/drivers/mt76_dma5.c kernel/src/drivers/mt76_fence5.c
build/tests/xhci-host$(HOST_EXE) build/tests/xhci-wpa5-host$(HOST_EXE) build/tests/xhci-data5-host$(HOST_EXE) build/tests/xhci-provider5-host$(HOST_EXE): $(WIFI_PROVIDER5_SOURCE) kernel/src/drivers/xhci_wifi_provider5.inc kernel/src/drivers/xhci_wifi_reuse5.inc kernel/src/net_device.c
WPA5_SOURCES := kernel/src/sha256.c kernel/src/drivers/mt76_wpa5.c kernel/src/drivers/mt76_mgmt5.c kernel/src/drivers/mt76_eapol5.c kernel/src/drivers/mt76_data5.c kernel/src/drivers/mt76_ip5.c kernel/src/drivers/mt76_rsn.c kernel/src/wpa2_handshake.c kernel/src/wpa2_ccmp.c kernel/src/wpa2_crypto.c kernel/src/wpa2_keywrap.c kernel/src/wpa2_aes128.c
build/tests/mt76-wpa5-host$(HOST_EXE): tools/test_mt76_wpa5.c tools/fixtures/wpa2-handshake-synthetic.h $(WPA5_SOURCES) $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -I kernel/include -I shared/include $< $(WPA5_SOURCES) -o $@

.PHONY: test-xhci-wpa5
test-core: test-xhci-wpa5
test-xhci-wpa5: build/tests/xhci-wpa5-host$(HOST_EXE)
	$<
build/tests/xhci-wpa5-host$(HOST_EXE): tools/test_xhci_wifi_wpa5.c kernel/src/drivers/xhci_wifi_wpa5.inc kernel/src/drivers/xhci_wifi_join5.inc $(WPA5_SOURCES) kernel/src/drivers/mt76_join5.c kernel/src/drivers/mt76_mac_cycle.c kernel/src/drivers/mt76_rx.c $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(HOST_CC) -DSRVROS_MT76_NET5_HOST_TEST -std=gnu11 -O2 -Wall -Wextra -Werror -I kernel/include -I shared/include $< $(WIFI_PROVIDER5_SOURCE) $(WPA5_SOURCES) kernel/src/drivers/mt76_join5.c kernel/src/drivers/mt76_mac_cycle.c kernel/src/drivers/mt76_rx.c -o $@
build/tests/xhci-host$(HOST_EXE): kernel/src/drivers/xhci_wifi_wpa5.inc

.PHONY: test-wifi-wpa5-log
test-core: test-wifi-wpa5-log
test-wifi-wpa5-log: build/tests/xhci-wpa5-host$(HOST_EXE)
	$(PYTHON) -m unittest discover -s tools -p test_wifi_wpa5_log.py
	$(PYTHON) -m unittest discover -s tools -p test_wifi_wpa5_credentials.py
build/tests/xhci-host$(HOST_EXE): $(WPA5_SOURCES) kernel/src/wpa2_nonce.c kernel/src/initramfs.c kernel/src/drivers/rtl8188cu_station.c tools/fixtures/wpa2-handshake-synthetic.h tools/test_xhci_rtl8188cu_station.inc

.PHONY: test-mt76-data5
test-core: test-mt76-data5
test-mt76-data5: build/tests/mt76-data5-host$(HOST_EXE)
	$<
build/tests/mt76-data5-host$(HOST_EXE): tools/test_mt76_data5.c tools/fixtures/wpa2-handshake-synthetic.h tools/fixtures/wpa2-ccmp-synthetic.h kernel/src/drivers/mt76_data5.c $(WPA5_SOURCES) $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -I kernel/include -I shared/include $< $(WPA5_SOURCES) -o $@

.PHONY: test-mt76-data5-differential
test-mt76-data5-differential: build/tests/mt76-data5-shared.so
	$(PYTHON) tools/test_mt76_data5.py $<
build/tests/mt76-data5-shared.so: tools/wpa2_handshake_probe.c kernel/src/drivers/mt76_data5.c $(WPA5_SOURCES) $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -fPIC -shared -I kernel/include -I shared/include $< $(WPA5_SOURCES) -o $@

.PHONY: test-mt76-ip5
test-core: test-mt76-ip5
test-mt76-ip5: build/tests/mt76-ip5-shared.so
	$(PYTHON) tools/test_mt76_ip5.py $<
build/tests/mt76-ip5-shared.so: tools/mt76_ip5_probe.c kernel/src/drivers/mt76_ip5.c kernel/src/sha256.c kernel/include/srvros/sha256.h kernel/include/srvros/mt76_ip5.h shared/include/srvros/dns_wire.h
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -fPIC -shared -I kernel/include -I shared/include $< kernel/src/drivers/mt76_ip5.c kernel/src/sha256.c -o $@

.PHONY: test-xhci-data5
test-core: test-xhci-data5
test-xhci-data5: build/tests/xhci-data5-host$(HOST_EXE)
	$<
build/tests/xhci-data5-host$(HOST_EXE): tools/test_xhci_wifi_data5.c tools/test_xhci_wifi_wpa5.c tools/fixtures/mt76-data5-synthetic.h kernel/src/drivers/xhci_wifi_wpa5.inc kernel/src/drivers/xhci_wifi_join5.inc $(WPA5_SOURCES) kernel/src/drivers/mt76_join5.c kernel/src/drivers/mt76_mac_cycle.c kernel/src/drivers/mt76_rx.c $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(HOST_CC) -DSRVROS_MT76_NET5_HOST_TEST -std=gnu11 -O2 -Wall -Wextra -Werror -I kernel/include -I shared/include $< $(WIFI_PROVIDER5_SOURCE) $(WPA5_SOURCES) kernel/src/drivers/mt76_join5.c kernel/src/drivers/mt76_mac_cycle.c kernel/src/drivers/mt76_rx.c -o $@

.PHONY: test-wifi-data5-log
test-core: test-wifi-data5-log
test-wifi-data5-log: build/tests/xhci-data5-host$(HOST_EXE) build/tests/mt76-ip5-shared.so
	$(PYTHON) -m unittest discover -s tools -p test_wifi_data5_log.py
	$(PYTHON) tools/mt76_data5_fixture.py build/tests/mt76-ip5-shared.so --check

.PHONY: test-xhci-provider5 test-wifi-provider5-log
test-core: test-xhci-provider5 test-wifi-provider5-log
test-xhci-provider5: build/tests/xhci-provider5-host$(HOST_EXE)
	$<
build/tests/xhci-provider5-host$(HOST_EXE): tools/test_xhci_wifi_provider5.c tools/test_xhci_wifi_wpa5.c tools/fixtures/mt76-data5-synthetic.h kernel/src/drivers/xhci_wifi_wpa5.inc kernel/src/drivers/xhci_wifi_join5.inc $(WPA5_SOURCES) kernel/src/drivers/mt76_join5.c kernel/src/drivers/mt76_mac_cycle.c kernel/src/drivers/mt76_rx.c $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(HOST_CC) -DSRVROS_MT76_NET5_HOST_TEST -std=gnu11 -O2 -Wall -Wextra -Werror -I kernel/include -I shared/include $< $(WIFI_PROVIDER5_SOURCE) $(WPA5_SOURCES) kernel/src/drivers/mt76_join5.c kernel/src/drivers/mt76_mac_cycle.c kernel/src/drivers/mt76_rx.c -o $@
test-wifi-provider5-log: build/tests/xhci-provider5-host$(HOST_EXE)
	$(PYTHON) -m unittest discover -s tools -p test_wifi_provider5_log.py

.PHONY: test-mt76-dma5
test-core: test-mt76-dma5
test-mt76-dma5: build/tests/mt76-dma5-host$(HOST_EXE)
	$<
build/tests/mt76-dma5-host$(HOST_EXE): tools/test_mt76_dma5.c kernel/src/drivers/mt76_dma5.c kernel/include/srvros/mt76_dma5.h
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -I kernel/include $< kernel/src/drivers/mt76_dma5.c -o $@

.PHONY: test-mt76-dma5-stack
test-core: test-mt76-dma5-stack
test-mt76-dma5-stack: build/tests/mt76-dma5-stack-host$(HOST_EXE)
	$<
build/tests/mt76-dma5-stack-host$(HOST_EXE): tools/test_mt76_dma5_stack.c tools/test_mt76_net5_stack.c kernel/src/net.c kernel/src/net_device.c kernel/src/drivers/mt76_net5.c kernel/src/drivers/mt76_dma5.c $(KERNEL_HEADERS) tools/net_bounded_legacy_stubs.c
	@mkdir -p $(@D)
	$(HOST_CC) -DSRVROS_MT76_NET5_HOST_TEST -DSRVROS_NET_DEVICE_HOST_TEST -std=c11 -O2 -Wall -Wextra -Werror -ffunction-sections -fdata-sections -I kernel/include -I shared/include $< tools/net_bounded_legacy_stubs.c kernel/src/net_device.c kernel/src/drivers/mt76_net5.c kernel/src/drivers/mt76_dma5.c -Wl,--gc-sections -o $@

.PHONY: test-xhci-reuse5
test-core: test-xhci-reuse5
test-xhci-reuse5: build/tests/xhci-reuse5-host$(HOST_EXE)
	$<
build/tests/xhci-reuse5-host$(HOST_EXE): tools/test_xhci_wifi_reuse5.c tools/test_xhci_wifi_wpa5.c kernel/src/drivers/xhci_wifi_wpa5.inc kernel/src/drivers/xhci_wifi_provider5.inc kernel/src/drivers/xhci_wifi_reuse5.inc $(WIFI_PROVIDER5_SOURCE) $(WPA5_SOURCES) $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(HOST_CC) -DSRVROS_MT76_NET5_HOST_TEST -std=gnu11 -O2 -Wall -Wextra -Werror -I kernel/include -I shared/include $< $(WIFI_PROVIDER5_SOURCE) $(WPA5_SOURCES) kernel/src/drivers/mt76_join5.c kernel/src/drivers/mt76_mac_cycle.c kernel/src/drivers/mt76_rx.c -o $@

.PHONY: test-wifi-reuse5-log
test-core: test-wifi-reuse5-log
test-wifi-reuse5-log: build/tests/xhci-reuse5-host$(HOST_EXE)
	$(PYTHON) -m unittest discover -s tools -p test_wifi_reuse5_log.py

.PHONY: test-wifi-completion-foundations test-xhci-rx5 test-mt76-dma5-native63 test-wifi-workspace-proof
test-core: test-xhci-rx5 test-mt76-dma5-native63 test-wifi-workspace-proof
test-wifi-completion-foundations: test-xhci-rx5 test-mt76-dma5-native63 test-wifi-workspace-proof

test-mt76-dma5-native63: build/tests/mt76-dma5-native63-host$(HOST_EXE)
	$<
build/tests/mt76-dma5-native63-host$(HOST_EXE): tools/test_mt76_dma5_native63.c kernel/src/drivers/mt76_dma5.c kernel/include/srvros/mt76_dma5.h
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -I kernel/include $< kernel/src/drivers/mt76_dma5.c -o $@

test-wifi-workspace-proof:
	$(PYTHON) -B -m unittest discover -s tools -p test_wifi_workspace_proof.py

# Rename only this provider object's sink;the legacy fixture keeps its refusal.
build/tests/mt76-net5-rx5.o: kernel/src/drivers/mt76_net5.c $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(HOST_CC) -DSRVROS_MT76_NET5_HOST_TEST -Dnet_handle_ethernet_frame=rx5_deliver -std=gnu11 -O2 -Wall -Wextra -Werror -I kernel/include -I shared/include -c $< -o $@
test-xhci-rx5: build/tests/xhci-rx5-host$(HOST_EXE)
	$<
build/tests/xhci-rx5-host$(HOST_EXE): tools/test_xhci_wifi_rx5.c tools/test_xhci_wifi_wpa5.c kernel/src/drivers/xhci_wifi_wpa5.inc kernel/src/drivers/xhci_wifi_provider5.inc kernel/src/drivers/xhci_wifi_reuse5.inc kernel/src/drivers/mt76_dma5.c $(WPA5_SOURCES) $(KERNEL_HEADERS) kernel/src/net_device.c kernel/src/drivers/mt76_join5.c kernel/src/drivers/mt76_mac_cycle.c kernel/src/drivers/mt76_rx.c build/tests/mt76-net5-rx5.o
	@mkdir -p $(@D)
	$(HOST_CC) -DSRVROS_MT76_NET5_HOST_TEST -std=gnu11 -O2 -Wall -Wextra -Werror -I kernel/include -I shared/include $< kernel/src/drivers/mt76_dma5.c $(WPA5_SOURCES) kernel/src/drivers/mt76_join5.c kernel/src/drivers/mt76_mac_cycle.c kernel/src/drivers/mt76_rx.c build/tests/mt76-net5-rx5.o -o $@

.PHONY: test-air61-read-window air61-read-window-object
test-core: test-air61-read-window
test-air61-read-window: build/tests/air61-read-window$(HOST_EXE)
	$<
AIR61_READ_TEST_UNITS := kernel/diagnostics/haswell_alias_core.c kernel/diagnostics/haswell_firmware_core.c kernel/src/x86_cache.c
build/tests/air61-read-gate0.o: tools/test_air61_read_gate.c kernel/diagnostics/air61_read_gate_instance.c kernel/diagnostics/haswell_ecam_boot.c $(KERNEL_HEADERS) $(LIMINE_PROTOCOL_DIR)/.ready
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -ffunction-sections -fdata-sections -Ishared/include -Ikernel/include -I$(LIMINE_PROTOCOL_DIR)/include -DAIR61_READ_GATE_PASS=0 -c $< -o $@
build/tests/air61-read-gate1.o: tools/test_air61_read_gate.c kernel/diagnostics/air61_read_gate_instance.c kernel/diagnostics/haswell_ecam_boot.c $(KERNEL_HEADERS) $(LIMINE_PROTOCOL_DIR)/.ready
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -ffunction-sections -fdata-sections -Ishared/include -Ikernel/include -I$(LIMINE_PROTOCOL_DIR)/include -DAIR61_READ_GATE_PASS=1 -c $< -o $@
build/tests/air61-read-window$(HOST_EXE): tools/test_air61_read_window.c tools/test_air61_window_profile.c tools/test_air61_window.c kernel/src/memory/vmm.c kernel/src/memory/air61_window.inc kernel/src/memory/air61_read_window.inc build/tests/air61-read-gate0.o build/tests/air61-read-gate1.o $(AIR61_READ_TEST_UNITS) $(KERNEL_HEADERS)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -ffunction-sections -fdata-sections -Ishared/include -Ikernel/include -I$(LIMINE_PROTOCOL_DIR)/include $< build/tests/air61-read-gate0.o build/tests/air61-read-gate1.o $(AIR61_READ_TEST_UNITS) -Wl,--gc-sections -o $@
air61-read-window-object: build/air61-read-window/vmm.o
build/air61-read-window/vmm.o: kernel/src/memory/vmm.c kernel/src/memory/ecam_boot.inc kernel/src/memory/air61_window.inc kernel/src/memory/air61_read_window.inc $(KERNEL_HEADERS) $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -DSRVROS_ECAM_BOOT -DSRVROS_AIR61_WINDOW -DSRVROS_AIR61_READ_WINDOW -c $< -o $@

AIR61_READ_BRIDGE_UNITS := kernel/diagnostics/air61_read_gate.c kernel/diagnostics/air61_read_report.c
.PHONY: air61-read-qualification-objects
air61-read-qualification-objects: air61-read-window-object build/air61-read-window/gate0.o build/air61-read-window/gate1.o build/air61-read-window/bridge.o build/air61-read-window/report.o
build/air61-read-window/gate0.o: kernel/diagnostics/air61_read_gate_instance.c kernel/diagnostics/haswell_ecam_boot.c $(KERNEL_HEADERS) $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -DAIR61_READ_GATE_INSTANCE=0 -c $< -o $@
build/air61-read-window/gate1.o: kernel/diagnostics/air61_read_gate_instance.c kernel/diagnostics/haswell_ecam_boot.c $(KERNEL_HEADERS) $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -DAIR61_READ_GATE_INSTANCE=1 -c $< -o $@
build/air61-read-window/bridge.o: kernel/diagnostics/air61_read_gate.c $(KERNEL_HEADERS) $(ZIG)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -c $< -o $@
build/air61-read-window/report.o: kernel/diagnostics/air61_read_report.c $(KERNEL_HEADERS) $(ZIG)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -c $< -o $@
.PHONY: test-air61-read-qualification
test-core: test-air61-read-qualification
test-air61-read-qualification: build/tests/air61-read-qualification$(HOST_EXE)
	$(PYTHON) -m unittest discover -s tools -p test_air61_read_qualification.py
build/tests/air61-read-qualification$(HOST_EXE): tools/test_air61_read_qualification.c tools/test_air61_read_window.c tools/test_air61_window_profile.c tools/test_air61_window.c $(AIR61_READ_BRIDGE_UNITS) build/tests/air61-read-gate0.o build/tests/air61-read-gate1.o $(AIR61_READ_TEST_UNITS) $(KERNEL_HEADERS)
	$(HOST_CC) -DSRVROS_ECAM_GATE_HOST_TEST -std=c11 -O2 -Wall -Wextra -Werror -ffunction-sections -fdata-sections -Ishared/include -Ikernel/include -I$(LIMINE_PROTOCOL_DIR)/include $< build/tests/air61-read-gate0.o build/tests/air61-read-gate1.o $(AIR61_READ_BRIDGE_UNITS) $(AIR61_READ_TEST_UNITS) -Wl,--gc-sections -o $@

# Separate opt-in ELF. Never overwrite existing normal/AP objects.
AIR61_READ_BOOT_OBJ := $(filter-out build/ap-probe/window-gate.o build/ap-probe/window-report.o build/ap-probe/main.o build/ap-probe/ecam-vmm.o,$(AP_PROBE_OBJ)) build/air61-read-window/native-vmm.o build/air61-read-window/gate0.o build/air61-read-window/gate1.o build/air61-read-window/bridge.o build/air61-read-window/report.o build/air61-read-window/envelope.o build/air61-read-window/main.o
.PHONY: air61-read-kernel
air61-read-kernel: build/air61-read-window/srvros.elf
build/air61-read-window/main.o: kernel/src/main.c $(KERNEL_HEADERS) $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -DSRVROS_AP_PROBE -DSRVROS_AIR61_READ_QUALIFICATION -c $< -o $@
build/air61-read-window/envelope.o: kernel/diagnostics/air61_read_envelope.c $(KERNEL_HEADERS) $(ZIG)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -c $< -o $@
build/air61-read-window/srvros.elf: $(AIR61_READ_BOOT_OBJ) $(AP_PROBE_BASE) kernel/linker.ld
	$(LD) $(LDFLAGS) --undefined=haswell_ecam_boot_prepare --undefined=haswell_ecam_boot_handoff --undefined=haswell_ecam_boot_retire --undefined=haswell_ecam_boot_gate_result --undefined=vmm_ecam_boot_result --undefined=vmm_air61_read_window_qualify $(AIR61_READ_BOOT_OBJ) $(AP_PROBE_BASE) -o $@

build/tests/air61-read-combined$(HOST_EXE): tools/test_air61_read_combined.c tools/test_ecam_profile.c tools/test_ecam_boot_gate.c tools/test_ecam_boot.c kernel/src/memory/air61_read_window.inc kernel/src/memory/air61_window.inc kernel/src/memory/ecam_boot.inc kernel/src/memory/vmm.c kernel/diagnostics/air61_read_envelope.c kernel/diagnostics/haswell_ecam_report.c $(AIR61_READ_BRIDGE_UNITS) build/tests/air61-read-gate0.o build/tests/air61-read-gate1.o $(AIR61_READ_TEST_UNITS) $(KERNEL_HEADERS)
	$(HOST_CC) -DSRVROS_ECAM_GATE_HOST_TEST -std=c11 -O2 -Wall -Wextra -Werror -ffunction-sections -fdata-sections -Ishared/include -Ikernel/include -I$(LIMINE_PROTOCOL_DIR)/include $< build/tests/air61-read-gate0.o build/tests/air61-read-gate1.o $(AIR61_READ_BRIDGE_UNITS) kernel/diagnostics/air61_read_envelope.c $(AIR61_READ_TEST_UNITS) -Wl,--gc-sections -o $@
.PHONY: test-air61-read-profile
test-core: test-air61-read-profile
test-air61-read-profile: build/tests/air61-read-combined$(HOST_EXE)
	$(PYTHON) -m unittest discover -s tools -p test_hardware_air61_read_profile.py

build/air61-read-window/native-vmm.o: kernel/src/memory/vmm.c kernel/src/memory/ecam_boot.inc kernel/src/memory/air61_read_window.inc $(KERNEL_HEADERS) $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -DSRVROS_ECAM_BOOT -DSRVROS_AIR61_READ_WINDOW -c $< -o $@

# Read-enabled isolation: no ordinary/AP/v7 target selects these objects.
AIR61_SAMPLE_BOOT_OBJ := $(filter-out build/air61-read-window/gate0.o build/air61-read-window/gate1.o build/air61-read-window/native-vmm.o build/air61-read-window/bridge.o build/air61-read-window/report.o build/air61-read-window/envelope.o build/air61-read-window/main.o,$(AIR61_READ_BOOT_OBJ)) $(addprefix build/air61-register-sample/,vmm.o bridge.o report.o envelope.o main.o gate0.o gate1.o)
.PHONY: air61-sample-kernel
air61-sample-kernel: build/air61-register-sample/srvros.elf
build/air61-register-sample/vmm.o: kernel/src/memory/vmm.c kernel/src/memory/ecam_boot.inc kernel/src/memory/air61_read_window.inc $(KERNEL_HEADERS) $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -DSRVROS_ECAM_BOOT -DSRVROS_AIR61_READ_WINDOW -DSRVROS_AIR61_REGISTER_SAMPLE -c $< -o $@
build/air61-register-sample/main.o: kernel/src/main.c $(KERNEL_HEADERS) $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -DSRVROS_AP_PROBE -DSRVROS_AIR61_READ_QUALIFICATION -DSRVROS_AIR61_REGISTER_SAMPLE -c $< -o $@
build/air61-register-sample/bridge.o: kernel/diagnostics/air61_read_gate.c $(KERNEL_HEADERS) $(ZIG)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -DSRVROS_AIR61_REGISTER_SAMPLE -c $< -o $@
build/air61-register-sample/report.o: kernel/diagnostics/air61_read_report.c $(KERNEL_HEADERS) $(ZIG)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -DSRVROS_AIR61_REGISTER_SAMPLE -c $< -o $@
build/air61-register-sample/envelope.o: kernel/diagnostics/air61_read_envelope.c $(KERNEL_HEADERS) $(ZIG)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -DSRVROS_AIR61_REGISTER_SAMPLE -c $< -o $@
build/air61-register-sample/srvros.elf: $(AIR61_SAMPLE_BOOT_OBJ) $(AP_PROBE_BASE) kernel/linker.ld
	$(LD) $(LDFLAGS) --undefined=vmm_air61_register_sample $(AIR61_SAMPLE_BOOT_OBJ) $(AP_PROBE_BASE) -o $@

.PHONY: test-air61-register-sample
test-core: test-air61-register-sample
test-air61-register-sample: build/tests/air61-register-backend$(HOST_EXE) build/tests/air61-register-sample$(HOST_EXE)
	build/tests/air61-register-backend$(HOST_EXE)
	$(PYTHON) -m unittest discover -s tools -p test_hardware_air61_register_sample.py
build/tests/air61-register-backend$(HOST_EXE): tools/test_air61_read_window.c tools/test_air61_sample_priming.inc tools/test_air61_window_profile.c tools/test_air61_window.c kernel/src/memory/vmm.c kernel/src/memory/air61_read_window.inc build/tests/air61-sample-gate0.o build/tests/air61-sample-gate1.o $(AIR61_READ_TEST_UNITS) $(KERNEL_HEADERS)
	$(HOST_CC) -DSRVROS_AIR61_REGISTER_SAMPLE -std=c11 -O2 -Wall -Wextra -Werror -ffunction-sections -fdata-sections -Ishared/include -Ikernel/include -I$(LIMINE_PROTOCOL_DIR)/include $< build/tests/air61-sample-gate0.o build/tests/air61-sample-gate1.o $(AIR61_READ_TEST_UNITS) -Wl,--gc-sections -o $@
build/tests/air61-register-sample$(HOST_EXE): tools/test_air61_register_sample.c tools/test_air61_sample_priming.inc tools/test_air61_read_combined.c tools/test_ecam_profile.c tools/test_ecam_boot_gate.c tools/test_ecam_boot.c kernel/src/memory/vmm.c kernel/src/memory/air61_read_window.inc $(AIR61_READ_BRIDGE_UNITS) kernel/diagnostics/air61_read_envelope.c build/tests/air61-sample-gate0.o build/tests/air61-sample-gate1.o $(AIR61_READ_TEST_UNITS) $(KERNEL_HEADERS)
	$(HOST_CC) -DSRVROS_ECAM_GATE_HOST_TEST -DSRVROS_AIR61_REGISTER_SAMPLE -std=c11 -O2 -Wall -Wextra -Werror -ffunction-sections -fdata-sections -Ishared/include -Ikernel/include -I$(LIMINE_PROTOCOL_DIR)/include $< build/tests/air61-sample-gate0.o build/tests/air61-sample-gate1.o $(AIR61_READ_BRIDGE_UNITS) kernel/diagnostics/air61_read_envelope.c $(AIR61_READ_TEST_UNITS) -Wl,--gc-sections -o $@

build/air61-register-sample/gate%.o: kernel/diagnostics/air61_read_gate_instance.c kernel/diagnostics/haswell_ecam_boot.c $(KERNEL_HEADERS) $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -DSRVROS_AIR61_REGISTER_SAMPLE -DAIR61_READ_GATE_INSTANCE=$* -c $< -o $@
build/tests/air61-sample-gate%.o: tools/test_air61_read_gate.c kernel/diagnostics/air61_read_gate_instance.c kernel/diagnostics/haswell_ecam_boot.c $(KERNEL_HEADERS) $(LIMINE_PROTOCOL_DIR)/.ready
	@mkdir -p $(@D)
	$(HOST_CC) -DSRVROS_AIR61_REGISTER_SAMPLE -std=c11 -O2 -Wall -Wextra -Werror -ffunction-sections -fdata-sections -Ishared/include -Ikernel/include -I$(LIMINE_PROTOCOL_DIR)/include -DAIR61_READ_GATE_PASS=$* -c $< -o $@


# Isolated Pro11,2 DRHD0 reader. No ordinary image selects these objects.
PRO112_SERIES_FLAGS := -DSRVROS_PRO112_SERIES -DSRVROS_PRO112_DISPLAY -DSRVROS_PRO112_ECAM -DSRVROS_PRO112_ALIAS
PRO112_SAMPLE_FLAGS := $(PRO112_SERIES_FLAGS) -DSRVROS_PRO112_SAMPLE -DSRVROS_AIR61_REGISTER_SAMPLE
PRO112_SERIES_NAMES := main.o workspace_log.o vmm.o bridge.o report.o envelope.o gate0.o gate1.o
PRO112_SAMPLE_OBJ := $(addprefix build/pro112-sample/,$(PRO112_SERIES_NAMES))
PRO112_DRY_OBJ := $(addprefix build/pro112-series/,$(PRO112_SERIES_NAMES))
$(PRO112_SAMPLE_OBJ): private SERIES_FLAGS := $(PRO112_SAMPLE_FLAGS)
$(PRO112_DRY_OBJ): private SERIES_FLAGS := $(PRO112_SERIES_FLAGS)
build/pro112-sample/main.o build/pro112-series/main.o: kernel/src/main.c
build/pro112-sample/workspace_log.o build/pro112-series/workspace_log.o: kernel/src/workspace_log.c
build/pro112-sample/vmm.o build/pro112-series/vmm.o: kernel/src/memory/vmm.c kernel/src/memory/ecam_boot.inc kernel/src/memory/air61_read_window.inc
build/pro112-sample/vmm.o build/pro112-series/vmm.o: CFLAGS += -DSRVROS_AIR61_READ_WINDOW
build/pro112-sample/bridge.o build/pro112-series/bridge.o: kernel/diagnostics/air61_read_gate.c
build/pro112-sample/report.o build/pro112-series/report.o: kernel/diagnostics/air61_read_report.c
build/pro112-sample/envelope.o build/pro112-series/envelope.o: kernel/diagnostics/air61_read_envelope.c
build/pro112-sample/gate0.o build/pro112-series/gate0.o build/pro112-sample/gate1.o build/pro112-series/gate1.o: kernel/diagnostics/air61_read_gate_instance.c kernel/diagnostics/haswell_ecam_boot.c kernel/diagnostics/haswell_observer_profile.h
build/pro112-sample/gate0.o build/pro112-series/gate0.o: CFLAGS += -DAIR61_READ_GATE_INSTANCE=0
build/pro112-sample/gate1.o build/pro112-series/gate1.o: CFLAGS += -DAIR61_READ_GATE_INSTANCE=1
$(PRO112_SAMPLE_OBJ) $(PRO112_DRY_OBJ): $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(SERIES_FLAGS) -DSRVROS_ECAM_BOOT -c $(firstword $(filter %.c,$^)) -o $@
-include $(PRO112_SAMPLE_OBJ:.o=.d) $(PRO112_DRY_OBJ:.o=.d)
build/pro112-sample/srvros.elf: $(PRO112_SAMPLE_OBJ)
# Private RAM-only binding trial. Reuse the no-read series and input guard.
PRO112_BIND_OBJ := build/pro112-bind/display.o build/pro112-bind/pmm.o
build/pro112-bind/display.o: kernel/diagnostics/pro112_display.c
build/pro112-bind/pmm.o: kernel/src/memory/pmm.c
$(PRO112_BIND_OBJ): $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -DSRVROS_PRO112_DISPLAY -DSRVROS_PRO112_BIND -c $(filter %.c,$^) -o $@
-include $(PRO112_BIND_OBJ:.o=.d)
PRO112_GT_OBJ := build/pro112-gt/display.o build/pro112-gt/main.o
build/pro112-gt/display.o: kernel/diagnostics/pro112_display.c
build/pro112-gt/main.o: kernel/src/main.c
$(PRO112_GT_OBJ): $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(PRO112_SERIES_FLAGS) -DSRVROS_ECAM_BOOT -DSRVROS_PRO112_BIND -DSRVROS_PRO112_GT -c $(filter %.c,$^) -o $@
-include $(PRO112_GT_OBJ:.o=.d)
PRO112_OP_OBJ := build/pro112-opregion/display.o build/pro112-opregion/fw-adapter.o
build/pro112-opregion/display.o: kernel/diagnostics/pro112_display.c
build/pro112-opregion/fw-adapter.o: kernel/diagnostics/haswell_firmware_adapter.c
build/pro112-route/display.o: kernel/diagnostics/pro112_display.c
build/pro112-route/display.o: private CFLAGS += -DSRVROS_PRO112_ROUTE
$(PRO112_OP_OBJ) build/pro112-route/display.o: $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(PRO112_SERIES_FLAGS) -DSRVROS_ECAM_BOOT -DSRVROS_PRO112_CACHE -DSRVROS_PRO112_BIND -DSRVROS_PRO112_GT -DSRVROS_PRO112_OPREGION -c $(filter %.c,$^) -o $@
-include $(PRO112_OP_OBJ:.o=.d) build/pro112-route/display.d
PRO112_OP_BASE := build/pro112-gt/main.o $(filter-out %/main.o,$(PRO112_DRY_OBJ)) build/pro112-bind/pmm.o $(filter-out %/main.o %/workspace_log.o %/vmm.o build/pro112-alias/fw-adapter.o build/pro112-display/fw-adapter.o build/pro112-display/display.o build/pro112-display/pmm.o,$(PRO112_ALIAS_OBJ) $(PRO112_ECAM_OBJ) $(PRO112_OBJ)) $(PRO112_ECAM_BASE) kernel/linker.ld
PRO112_WAKE_OBJ := build/pro112-wake/display.o build/pro112-wake/main.o build/pro112-wake/fw-adapter.o
build/pro112-wake/display.o: kernel/diagnostics/pro112_display.c
build/pro112-wake/main.o: kernel/src/main.c
build/pro112-wake/fw-adapter.o: kernel/diagnostics/haswell_firmware_adapter.c
$(PRO112_WAKE_OBJ): $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(PRO112_SERIES_FLAGS) -DSRVROS_ECAM_BOOT -DSRVROS_PRO112_CACHE -DSRVROS_PRO112_BIND -DSRVROS_PRO112_GT -DSRVROS_PRO112_OPREGION -DSRVROS_PRO112_ROUTE -DSRVROS_PRO112_WAKE -c $(filter %.c,$^) -o $@
-include $(PRO112_WAKE_OBJ:.o=.d)
build/pro112-wake/srvros.elf: $(PRO112_WAKE_OBJ) $(filter-out build/pro112-gt/main.o,$(PRO112_OP_BASE))
	$(LD) $(LDFLAGS) --wrap=uacpi_notify_all $(filter %.o,$^) -o $@

PRO112_PARK_OBJ := build/pro112-park/display.o build/pro112-park/main.o build/pro112-park/fw-adapter.o
build/pro112-park/display.o: kernel/diagnostics/pro112_display.c
build/pro112-park/main.o: kernel/src/main.c
build/pro112-park/fw-adapter.o: kernel/diagnostics/haswell_firmware_adapter.c
$(PRO112_PARK_OBJ): $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(PRO112_SERIES_FLAGS) -DSRVROS_ECAM_BOOT -DSRVROS_PRO112_CACHE -DSRVROS_PRO112_BIND -DSRVROS_PRO112_GT -DSRVROS_PRO112_OPREGION -DSRVROS_PRO112_ROUTE -DSRVROS_PRO112_WAKE -DSRVROS_PRO112_PARK_ONCE -c $(filter %.c,$^) -o $@
-include $(PRO112_PARK_OBJ:.o=.d)
build/pro112-park/srvros.elf: $(PRO112_PARK_OBJ) $(filter-out build/pro112-gt/main.o,$(PRO112_OP_BASE))
	$(LD) $(LDFLAGS) --wrap=uacpi_notify_all $(filter %.o,$^) -o $@

PRO112_STARTUP_OBJ := build/pro112-startup/pmm.o build/pro112-startup/display.o build/pro112-startup/main.o build/pro112-startup/fw-adapter.o
PRO112_COMPOSITE_OBJ := $(PRO112_STARTUP_OBJ:build/pro112-startup/%=build/pro112-composite/%)
PRO112_SCENE := kernel/diagnostics/pro112_composite.c userspace/deskd/scene.c $(DESKD_NOTICE_SRC) userspace/deskd/menus.c userspace/widgets/render/desk_render.c userspace/widgets/render/desk_font.c
PRO112_SCENE_HOST = -DC112_HOST -Dsnprintf=c112_no_format -I $(DESK_WIDGETS_INCLUDE) -idirafter userspace/lib/include $(PRO112_SCENE) $(HOST_DESK_WIDGETS_A)
build/tests/pro112-composite-pin$(HOST_EXE): $(PRO112_SCENE) kernel/diagnostics/pro112_composite.h $(HOST_DESK_WIDGETS_A) $(DESK_WIDGETS_HEADERS) userspace/deskd/scene.h
PRO112_SCENE_OBJ := $(patsubst %.c,build/pro112-composite/render/%.o,$(PRO112_SCENE) $(DESK_WIDGETS_SRC) userspace/lib/src/posix_string.c)
build/pro112-composite/render/%.o: %.c $(ZIG)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -I $(DESK_WIDGETS_INCLUDE) -I userspace/lib/include -Dsnprintf=c112_no_format -Dmemcmp=c112_memcmp -fstack-usage -c $< -o $@
-include $(PRO112_SCENE_OBJ:.o=.d) $(PRO112_COMPOSITE_OBJ:.o=.d)
build/pro112-interactive/xhci.o: kernel/src/drivers/xhci.c
build/pro112-interactive/mouse.o: kernel/src/drivers/mouse_input.c
PRO112_INTERACTIVE_OBJ := build/pro112-interactive/xhci.o build/pro112-interactive/mouse.o $(PRO112_STARTUP_OBJ:build/pro112-startup/%=build/pro112-interactive/%)
PRO112_APPS_OBJ := $(PRO112_STARTUP_OBJ:build/pro112-startup/%=build/pro112-apps/%)
PRO112_FORCED_OBJ := $(PRO112_STARTUP_OBJ:build/pro112-startup/%=build/pro112-forced/%)
PRO112_LIVE_OBJ := $(PRO112_STARTUP_OBJ:build/pro112-startup/%=build/pro112-live/%)
PRO112_PRESENT_OBJ := $(PRO112_STARTUP_OBJ:build/pro112-startup/%=build/pro112-present/%)
PRO112_IMMEDIATE_OBJ := $(PRO112_STARTUP_OBJ:build/pro112-startup/%=build/pro112-immediate/%)
build/pro112-interactive/display.o build/pro112-apps/display.o build/pro112-forced/display.o build/pro112-live/display.o build/pro112-present/display.o build/pro112-composite/display.o build/pro112-immediate/display.o build/pro112-startup/display.o: kernel/diagnostics/pro112_display.c
build/pro112-interactive/pmm.o build/pro112-apps/pmm.o build/pro112-forced/pmm.o build/pro112-live/pmm.o build/pro112-present/pmm.o build/pro112-composite/pmm.o build/pro112-immediate/pmm.o build/pro112-startup/pmm.o: kernel/src/memory/pmm.c
build/pro112-interactive/main.o: kernel/diagnostics/pro112_panel.inc
build/pro112-interactive/main.o build/pro112-apps/main.o build/pro112-forced/main.o build/pro112-live/main.o build/pro112-present/main.o build/pro112-composite/main.o build/pro112-immediate/main.o build/pro112-startup/main.o: kernel/src/main.c
build/pro112-interactive/fw-adapter.o build/pro112-apps/fw-adapter.o build/pro112-forced/fw-adapter.o build/pro112-live/fw-adapter.o build/pro112-present/fw-adapter.o build/pro112-composite/fw-adapter.o build/pro112-immediate/fw-adapter.o build/pro112-startup/fw-adapter.o: kernel/diagnostics/haswell_firmware_adapter.c
$(PRO112_INTERACTIVE_OBJ) $(PRO112_APPS_OBJ) $(PRO112_FORCED_OBJ) $(PRO112_LIVE_OBJ) $(PRO112_PRESENT_OBJ) $(PRO112_COMPOSITE_OBJ) $(PRO112_IMMEDIATE_OBJ) $(PRO112_STARTUP_OBJ): $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(PRO112_SAMPLE_FLAGS) -DSRVROS_PRO112_REHEARSE -DSRVROS_PRO112_DUAL -DSRVROS_PRO112_FLIP -DSRVROS_PRO112_MOTION -DSRVROS_PRO112_STARTUP $(PRO112_TRACE_FLAGS) -DSRVROS_ECAM_BOOT -DSRVROS_PRO112_CACHE -DSRVROS_PRO112_BIND -DSRVROS_PRO112_GT -DSRVROS_PRO112_OPREGION -DSRVROS_PRO112_ROUTE -DSRVROS_PRO112_WAKE -DSRVROS_PRO112_PARK_ONCE -c $(filter %.c,$^) -o $@
-include $(PRO112_STARTUP_OBJ:.o=.d) $(PRO112_IMMEDIATE_OBJ:.o=.d) $(PRO112_PRESENT_OBJ:.o=.d) $(PRO112_LIVE_OBJ:.o=.d) $(PRO112_FORCED_OBJ:.o=.d) $(PRO112_APPS_OBJ:.o=.d) $(PRO112_INTERACTIVE_OBJ:.o=.d)
build/pro112-composite/srvros.elf: $(PRO112_COMPOSITE_OBJ) $(PRO112_SCENE_OBJ) $(filter-out %/main.o,$(PRO112_SAMPLE_OBJ)) $(filter-out build/pro112-gt/main.o build/pro112-bind/pmm.o $(PRO112_DRY_OBJ),$(PRO112_OP_BASE))
	$(LD) $(LDFLAGS) --wrap=uacpi_notify_all $(filter %.o,$^) -o $@
$(PRO112_INTERACTIVE_OBJ): private CFLAGS += -DSRVROS_PRO112_POINTER
.PHONY: pro112-home
pro112-home: build/pro112-interactive/srvros.elf $(INITRAMFS) $(LIMINE_DIR)/BOOTX64.EFI

PRO112_HOME_OBJECTS := $(PRO112_INTERACTIVE_OBJ) $(filter-out %/main.o,$(PRO112_SAMPLE_OBJ)) $(filter-out build/kernel/src/drivers/xhci.c.o build/kernel/src/drivers/mouse_input.c.o build/pro112-gt/main.o build/pro112-bind/pmm.o $(PRO112_DRY_OBJ),$(PRO112_OP_BASE))
.PHONY: pro112-battery-info
pro112-battery-info: build/pro112-battery-info/srvros.elf $(INITRAMFS) $(LIMINE_DIR)/BOOTX64.EFI
build/pro112-battery-info/smc.c.o: kernel/src/drivers/smc.c $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -DSRVROS_PRO112_BATTERY_INFO -c $< -o $@
build/pro112-battery-info/srvros.elf: $(subst build/kernel/src/drivers/smc.c.o,build/pro112-battery-info/smc.c.o,$(PRO112_HOME_OBJECTS))
	$(LD) $(LDFLAGS) --wrap=uacpi_notify_all $(filter %.o,$^) -o $@
.PHONY: pro112-battery-values
pro112-battery-values: build/pro112-battery-values/srvros.elf $(INITRAMFS) $(LIMINE_DIR)/BOOTX64.EFI
build/pro112-battery-values/smc.c.o: kernel/src/drivers/smc.c $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -DSRVROS_PRO112_BATTERY_INFO -DSRVROS_PRO112_BATTERY_VALUES -c $< -o $@
build/pro112-battery-values/srvros.elf: $(subst build/kernel/src/drivers/smc.c.o,build/pro112-battery-values/smc.c.o,$(PRO112_HOME_OBJECTS))
	$(LD) $(LDFLAGS) --wrap=uacpi_notify_all $(filter %.o,$^) -o $@
build/pro112-interactive/srvros.elf: $(PRO112_HOME_OBJECTS)
	$(LD) $(LDFLAGS) --wrap=uacpi_notify_all $(filter %.o,$^) -o $@
build/pro112-apps/srvros.elf: $(PRO112_APPS_OBJ) $(filter-out %/main.o,$(PRO112_SAMPLE_OBJ)) $(filter-out build/pro112-gt/main.o build/pro112-bind/pmm.o $(PRO112_DRY_OBJ),$(PRO112_OP_BASE))
	$(LD) $(LDFLAGS) --wrap=uacpi_notify_all $(filter %.o,$^) -o $@
build/pro112-forced/srvros.elf: $(PRO112_FORCED_OBJ) $(filter-out %/main.o,$(PRO112_SAMPLE_OBJ)) $(filter-out build/pro112-gt/main.o build/pro112-bind/pmm.o $(PRO112_DRY_OBJ),$(PRO112_OP_BASE))
	$(LD) $(LDFLAGS) --wrap=uacpi_notify_all --wrap=display_present_frame --wrap=console_release_framebuffer_mute_owner $(filter %.o,$^) -o $@
build/pro112-live/srvros.elf: $(PRO112_LIVE_OBJ) $(filter-out %/main.o,$(PRO112_SAMPLE_OBJ)) $(filter-out build/pro112-gt/main.o build/pro112-bind/pmm.o $(PRO112_DRY_OBJ),$(PRO112_OP_BASE))
	$(LD) $(LDFLAGS) --wrap=uacpi_notify_all $(filter %.o,$^) -o $@
build/pro112-present/srvros.elf: $(PRO112_PRESENT_OBJ) $(filter-out %/main.o,$(PRO112_SAMPLE_OBJ)) $(filter-out build/pro112-gt/main.o build/pro112-bind/pmm.o $(PRO112_DRY_OBJ),$(PRO112_OP_BASE))
	$(LD) $(LDFLAGS) --wrap=uacpi_notify_all $(filter %.o,$^) -o $@
build/pro112-immediate/srvros.elf: $(PRO112_IMMEDIATE_OBJ) $(filter-out %/main.o,$(PRO112_SAMPLE_OBJ)) $(filter-out build/pro112-gt/main.o build/pro112-bind/pmm.o $(PRO112_DRY_OBJ),$(PRO112_OP_BASE))
	$(LD) $(LDFLAGS) --wrap=uacpi_notify_all $(filter %.o,$^) -o $@
build/pro112-startup/srvros.elf: $(PRO112_STARTUP_OBJ) $(filter-out %/main.o,$(PRO112_SAMPLE_OBJ)) $(filter-out build/pro112-gt/main.o build/pro112-bind/pmm.o $(PRO112_DRY_OBJ),$(PRO112_OP_BASE))
	$(LD) $(LDFLAGS) --wrap=uacpi_notify_all $(filter %.o,$^) -o $@

PRO112_MOTION_OBJ := build/pro112-motion/pmm.o build/pro112-motion/display.o build/pro112-motion/main.o build/pro112-motion/fw-adapter.o
build/pro112-motion/display.o: kernel/diagnostics/pro112_display.c
build/pro112-motion/pmm.o: kernel/src/memory/pmm.c
build/pro112-motion/main.o: kernel/src/main.c
build/pro112-motion/fw-adapter.o: kernel/diagnostics/haswell_firmware_adapter.c
$(PRO112_MOTION_OBJ): $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(PRO112_SAMPLE_FLAGS) -DSRVROS_PRO112_REHEARSE -DSRVROS_PRO112_DUAL -DSRVROS_PRO112_FLIP -DSRVROS_PRO112_MOTION -DSRVROS_ECAM_BOOT -DSRVROS_PRO112_CACHE -DSRVROS_PRO112_BIND -DSRVROS_PRO112_GT -DSRVROS_PRO112_OPREGION -DSRVROS_PRO112_ROUTE -DSRVROS_PRO112_WAKE -DSRVROS_PRO112_PARK_ONCE -c $(filter %.c,$^) -o $@
-include $(PRO112_MOTION_OBJ:.o=.d)
build/pro112-motion/srvros.elf: $(PRO112_MOTION_OBJ) $(filter-out %/main.o,$(PRO112_SAMPLE_OBJ)) $(filter-out build/pro112-gt/main.o build/pro112-bind/pmm.o $(PRO112_DRY_OBJ),$(PRO112_OP_BASE))
	$(LD) $(LDFLAGS) --wrap=uacpi_notify_all $(filter %.o,$^) -o $@

PRO112_DUAL_OBJ := build/pro112-dual/pmm.o build/pro112-dual/display.o build/pro112-dual/main.o build/pro112-dual/fw-adapter.o
build/pro112-dual/display.o: kernel/diagnostics/pro112_display.c
build/pro112-dual/pmm.o: kernel/src/memory/pmm.c
build/pro112-dual/main.o: kernel/src/main.c
build/pro112-dual/fw-adapter.o: kernel/diagnostics/haswell_firmware_adapter.c
$(PRO112_DUAL_OBJ): $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(PRO112_SAMPLE_FLAGS) -DSRVROS_PRO112_REHEARSE -DSRVROS_PRO112_DUAL -DSRVROS_ECAM_BOOT -DSRVROS_PRO112_CACHE -DSRVROS_PRO112_BIND -DSRVROS_PRO112_GT -DSRVROS_PRO112_OPREGION -DSRVROS_PRO112_ROUTE -DSRVROS_PRO112_WAKE -DSRVROS_PRO112_PARK_ONCE -c $(filter %.c,$^) -o $@
-include $(PRO112_DUAL_OBJ:.o=.d)
build/pro112-dual/srvros.elf: $(PRO112_DUAL_OBJ) $(filter-out %/main.o,$(PRO112_SAMPLE_OBJ)) $(filter-out build/pro112-gt/main.o build/pro112-bind/pmm.o $(PRO112_DRY_OBJ),$(PRO112_OP_BASE))
	$(LD) $(LDFLAGS) --wrap=uacpi_notify_all $(filter %.o,$^) -o $@

PRO112_REHEARSE_OBJ := build/pro112-rehearse/pmm.o build/pro112-rehearse/display.o build/pro112-rehearse/main.o build/pro112-rehearse/fw-adapter.o
build/pro112-rehearse/display.o: kernel/diagnostics/pro112_display.c
build/pro112-rehearse/pmm.o: kernel/src/memory/pmm.c
build/pro112-rehearse/main.o: kernel/src/main.c
build/pro112-rehearse/fw-adapter.o: kernel/diagnostics/haswell_firmware_adapter.c
$(PRO112_REHEARSE_OBJ): $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(PRO112_SAMPLE_FLAGS) -DSRVROS_PRO112_REHEARSE -DSRVROS_ECAM_BOOT -DSRVROS_PRO112_CACHE -DSRVROS_PRO112_BIND -DSRVROS_PRO112_GT -DSRVROS_PRO112_OPREGION -DSRVROS_PRO112_ROUTE -DSRVROS_PRO112_WAKE -DSRVROS_PRO112_PARK_ONCE -c $(filter %.c,$^) -o $@
-include $(PRO112_REHEARSE_OBJ:.o=.d)
build/pro112-rehearse/srvros.elf: $(PRO112_REHEARSE_OBJ) $(filter-out %/main.o,$(PRO112_SAMPLE_OBJ)) $(filter-out build/pro112-gt/main.o build/pro112-bind/pmm.o $(PRO112_DRY_OBJ),$(PRO112_OP_BASE))
	$(LD) $(LDFLAGS) --wrap=uacpi_notify_all $(filter %.o,$^) -o $@

PRO112_PAIR_OBJ := build/pro112-pair/pmm.o build/pro112-pair/display.o build/pro112-pair/main.o build/pro112-pair/fw-adapter.o
build/pro112-pair/display.o: kernel/diagnostics/pro112_display.c
build/pro112-pair/pmm.o: kernel/src/memory/pmm.c
build/pro112-pair/main.o: kernel/src/main.c
build/pro112-pair/fw-adapter.o: kernel/diagnostics/haswell_firmware_adapter.c
$(PRO112_PAIR_OBJ): $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(PRO112_SAMPLE_FLAGS) -DSRVROS_PRO112_PAIR -DSRVROS_ECAM_BOOT -DSRVROS_PRO112_CACHE -DSRVROS_PRO112_BIND -DSRVROS_PRO112_GT -DSRVROS_PRO112_OPREGION -DSRVROS_PRO112_ROUTE -c $(filter %.c,$^) -o $@
-include $(PRO112_PAIR_OBJ:.o=.d)
build/pro112-pair/srvros.elf: $(PRO112_PAIR_OBJ) $(filter-out %/main.o,$(PRO112_SAMPLE_OBJ)) $(filter-out build/pro112-gt/main.o build/pro112-bind/pmm.o $(PRO112_DRY_OBJ),$(PRO112_OP_BASE))
	$(LD) $(LDFLAGS) --wrap=uacpi_notify_all $(filter %.o,$^) -o $@

PRO112_FLIP_OBJ := build/pro112-flip/pmm.o build/pro112-flip/display.o build/pro112-flip/main.o build/pro112-flip/fw-adapter.o
build/pro112-flip/display.o: kernel/diagnostics/pro112_display.c
build/pro112-flip/pmm.o: kernel/src/memory/pmm.c
build/pro112-flip/main.o: kernel/src/main.c
build/pro112-flip/fw-adapter.o: kernel/diagnostics/haswell_firmware_adapter.c
$(PRO112_FLIP_OBJ): $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(PRO112_SAMPLE_FLAGS) -DSRVROS_PRO112_REHEARSE -DSRVROS_PRO112_FLIP -DSRVROS_ECAM_BOOT -DSRVROS_PRO112_CACHE -DSRVROS_PRO112_BIND -DSRVROS_PRO112_GT -DSRVROS_PRO112_OPREGION -DSRVROS_PRO112_ROUTE -DSRVROS_PRO112_WAKE -DSRVROS_PRO112_PARK_ONCE -c $(filter %.c,$^) -o $@
-include $(PRO112_FLIP_OBJ:.o=.d)
build/pro112-flip/srvros.elf: $(PRO112_FLIP_OBJ) $(filter-out %/main.o,$(PRO112_SAMPLE_OBJ)) $(filter-out build/pro112-gt/main.o build/pro112-bind/pmm.o $(PRO112_DRY_OBJ),$(PRO112_OP_BASE))
	$(LD) $(LDFLAGS) --wrap=uacpi_notify_all $(filter %.o,$^) -o $@

build/pro112-route/srvros.elf: build/pro112-route/display.o build/pro112-opregion/fw-adapter.o $(PRO112_OP_BASE)
build/pro112-opregion/srvros.elf: $(PRO112_OP_OBJ) $(PRO112_OP_BASE)
build/pro112-opregion/srvros.elf build/pro112-route/srvros.elf:
	$(LD) $(LDFLAGS) --wrap=uacpi_notify_all $(filter %.o,$^) -o $@

build/pro112-gt/srvros.elf: $(PRO112_GT_OBJ) $(filter-out %/main.o,$(PRO112_DRY_OBJ)) build/pro112-bind/pmm.o $(filter-out %/main.o %/workspace_log.o %/vmm.o build/pro112-display/fw-adapter.o build/pro112-display/display.o build/pro112-display/pmm.o,$(PRO112_ALIAS_OBJ) $(PRO112_ECAM_OBJ) $(PRO112_OBJ)) $(PRO112_ECAM_BASE) kernel/linker.ld
	$(LD) $(LDFLAGS) --wrap=uacpi_notify_all $(filter %.o,$^) -o $@

build/pro112-bind/srvros.elf: $(PRO112_DRY_OBJ) $(PRO112_BIND_OBJ) $(filter-out %/main.o %/workspace_log.o %/vmm.o build/pro112-display/fw-adapter.o build/pro112-display/display.o build/pro112-display/pmm.o,$(PRO112_ALIAS_OBJ) $(PRO112_ECAM_OBJ) $(PRO112_OBJ)) $(PRO112_ECAM_BASE) kernel/linker.ld
	$(LD) $(LDFLAGS) --wrap=uacpi_notify_all $(filter %.o,$^) -o $@

build/pro112-series/srvros.elf: $(PRO112_DRY_OBJ)
build/pro112-sample/srvros.elf build/pro112-series/srvros.elf: $(filter-out %/main.o %/workspace_log.o %/vmm.o build/pro112-display/fw-adapter.o,$(PRO112_ALIAS_OBJ) $(PRO112_ECAM_OBJ) $(PRO112_OBJ)) $(PRO112_ECAM_BASE) kernel/linker.ld
	$(LD) $(LDFLAGS) --wrap=uacpi_notify_all $(filter %.o,$^) -o $@

PRO112_SAMPLE_HOST_FLAGS = $(PRO112_SAMPLE_FLAGS) -std=c11 -O2 -Wall -Wextra -Werror -ffunction-sections -fdata-sections -Ishared/include -Ikernel/include -I$(LIMINE_PROTOCOL_DIR)/include
build/tests/pro112-sample-gate%.o: tools/test_air61_read_gate.c kernel/diagnostics/air61_read_gate_instance.c kernel/diagnostics/haswell_ecam_boot.c kernel/diagnostics/haswell_observer_profile.h $(KERNEL_HEADERS) $(LIMINE_PROTOCOL_DIR)/.ready
	@mkdir -p $(@D)
	$(HOST_CC) $(PRO112_SAMPLE_HOST_FLAGS) -DAIR61_READ_GATE_PASS=$* -c $< -o $@
build/tests/pro112-sample$(HOST_EXE): tools/test_air61_register_sample.c tools/test_air61_sample_priming.inc tools/test_air61_read_combined.c tools/test_ecam_profile.c tools/test_ecam_boot_gate.c tools/test_ecam_boot.c kernel/src/memory/vmm.c kernel/src/memory/air61_read_window.inc $(AIR61_READ_BRIDGE_UNITS) kernel/diagnostics/air61_read_envelope.c kernel/diagnostics/haswell_ecam_report.c build/tests/pro112-sample-gate0.o build/tests/pro112-sample-gate1.o $(AIR61_READ_TEST_UNITS) $(KERNEL_HEADERS)
	$(HOST_CC) $(PRO112_SAMPLE_HOST_FLAGS) -DSRVROS_ECAM_GATE_HOST_TEST $< $(filter %.o,$^) $(AIR61_READ_BRIDGE_UNITS) kernel/diagnostics/air61_read_envelope.c $(AIR61_READ_TEST_UNITS) -Wl,--gc-sections -o $@
build/tests/pro112-series-gate%.o: tools/test_air61_read_gate.c kernel/diagnostics/air61_read_gate_instance.c kernel/diagnostics/haswell_ecam_boot.c kernel/diagnostics/haswell_observer_profile.h $(KERNEL_HEADERS) $(LIMINE_PROTOCOL_DIR)/.ready
	@mkdir -p $(@D)
	$(HOST_CC) $(filter-out -DSRVROS_PRO112_SAMPLE -DSRVROS_AIR61_REGISTER_SAMPLE,$(PRO112_SAMPLE_HOST_FLAGS)) -DAIR61_READ_GATE_PASS=$* -c $< -o $@
build/tests/pro112-series$(HOST_EXE): tools/test_air61_read_combined.c tools/test_air61_sample_priming.inc tools/test_ecam_profile.c tools/test_ecam_boot_gate.c tools/test_ecam_boot.c kernel/src/memory/vmm.c kernel/src/memory/air61_read_window.inc $(AIR61_READ_BRIDGE_UNITS) kernel/diagnostics/air61_read_envelope.c kernel/diagnostics/haswell_ecam_report.c build/tests/pro112-series-gate0.o build/tests/pro112-series-gate1.o $(AIR61_READ_TEST_UNITS) $(KERNEL_HEADERS)
	$(HOST_CC) $(filter-out -DSRVROS_PRO112_SAMPLE -DSRVROS_AIR61_REGISTER_SAMPLE,$(PRO112_SAMPLE_HOST_FLAGS)) -DSRVROS_ECAM_GATE_HOST_TEST $< $(filter %.o,$^) $(AIR61_READ_BRIDGE_UNITS) kernel/diagnostics/air61_read_envelope.c $(AIR61_READ_TEST_UNITS) -Wl,--gc-sections -o $@
.PHONY: test-pro112-sample
test-core: test-pro112-sample
test-pro112-sample: build/tests/pro112-sample$(HOST_EXE) build/tests/pro112-series$(HOST_EXE)
	$(PYTHON) -m unittest discover -s tools -p test_pro112_sample.py

.PHONY: test-haswell-vtd-capabilities
test-core: test-haswell-vtd-capabilities
test-haswell-vtd-capabilities:
	$(PYTHON) -m unittest discover -s tools -p test_haswell_vtd_capability_audit.py

.PHONY: test-render-timing
test-core: test-render-timing
test-render-timing: build/tests/desktop-session-host$(HOST_EXE)
	$(PYTHON) tools/test_render_timing.py

.PHONY: test-mt76-fence5
test-core: test-mt76-fence5
test-wifi-completion-foundations: test-mt76-fence5
test-mt76-fence5: build/tests/mt76-fence5-host$(HOST_EXE)
	$<
build/tests/mt76-fence5-host$(HOST_EXE): tools/test_mt76_fence5.c kernel/src/drivers/mt76_fence5.c kernel/src/drivers/mt76_dma5.c kernel/include/srvros/mt76_fence5.h kernel/include/srvros/mt76_dma5.h
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -I kernel/include $< kernel/src/drivers/mt76_fence5.c kernel/src/drivers/mt76_dma5.c -o $@


.PHONY: test-mt76-dma5-noop test-xhci-fence5
test-core: test-mt76-dma5-noop test-xhci-fence5
test-wifi-completion-foundations: test-mt76-dma5-noop test-xhci-fence5
test-mt76-dma5-noop: build/tests/mt76-dma5-noop-host$(HOST_EXE)
	$<
build/tests/mt76-dma5-noop-host$(HOST_EXE): tools/test_mt76_dma5_noop.c kernel/src/drivers/mt76_dma5.c kernel/src/drivers/mt76_fence5.c kernel/include/srvros/mt76_dma5.h kernel/include/srvros/mt76_fence5.h
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -I kernel/include $< kernel/src/drivers/mt76_dma5.c kernel/src/drivers/mt76_fence5.c -o $@
test-xhci-fence5: build/tests/xhci-fence5-host$(HOST_EXE)
	$<
build/tests/xhci-host$(HOST_EXE): kernel/src/drivers/xhci_wifi_fence5.inc kernel/src/drivers/xhci_wifi_nop5.inc
build/tests/xhci-fence5-host$(HOST_EXE): tools/test_xhci_wifi_fence5.c tools/test_xhci.c kernel/src/drivers/xhci.c kernel/src/drivers/xhci_uvc.inc kernel/src/drivers/usb_uvc.c kernel/src/drivers/xhci_wifi_fence5.inc kernel/src/drivers/xhci_wifi_nop5.inc $(WIFI_PROVIDER5_SOURCE) $(KERNEL_HEADERS) build/tests/xhci-host$(HOST_EXE)
	@mkdir -p $(@D)
	$(HOST_CC) -DSRVROS_MT76_NET5_HOST_TEST -std=c11 -O2 -Wall -Wextra -Werror -ffunction-sections -fdata-sections -I shared/include -I kernel/include -I $(LIMINE_PROTOCOL_DIR)/include $< kernel/src/drivers/apple_trackpad.c kernel/src/drivers/trackpad_pointer.c kernel/src/drivers/usb_ecm.c kernel/src/drivers/usb_uvc.c kernel/src/drivers/mt76_probe.c kernel/src/drivers/mt76_bringup.c kernel/src/drivers/mt76_firmware.c kernel/src/sha256.c kernel/src/drivers/mt76_mcu.c kernel/src/drivers/mt76_trim5.c kernel/src/drivers/mt76_cvco5.c kernel/src/drivers/mt76_channel_vco5.c kernel/src/drivers/mt76_vco5.c kernel/src/drivers/mt76_dac5.c kernel/src/drivers/mt76_mac_cycle.c kernel/src/drivers/mt76_calibration.c kernel/src/drivers/mt76_poweron_calibration.c kernel/src/drivers/mt76_rx.c kernel/src/drivers/mt76_channel_plan.c kernel/src/drivers/mt76_channel_tune.c kernel/src/drivers/mt76_scan.c kernel/src/drivers/mt76_scan_batch.c kernel/src/drivers/mt76_selection.c kernel/src/wifi_service.c kernel/src/drivers/mt76_discovery.c kernel/src/drivers/mt76_discovery5.c kernel/src/drivers/mt76_rsn.c kernel/src/drivers/mt76_power5.c kernel/src/drivers/mt76_power5_capture.c kernel/src/drivers/mt76_power5_cycle.c kernel/src/drivers/mt76_handoff5.c kernel/src/drivers/mt76_peer5.c kernel/src/drivers/mt76_mgmt5.c kernel/src/drivers/mt76_eapol5.c kernel/src/drivers/mt76_join5.c kernel/src/drivers/mt76_rx_window.c kernel/src/drivers/mt76_radio.c $(WIFI_PROVIDER5_SOURCE) $(filter-out kernel/src/sha256.c kernel/src/drivers/mt76_mgmt5.c kernel/src/drivers/mt76_eapol5.c kernel/src/drivers/mt76_rsn.c,$(WPA5_SOURCES)) kernel/src/wpa2_nonce.c kernel/src/drivers/mt76_stream5_probe.c kernel/src/initramfs.c -Wl,--gc-sections -o $@


.PHONY: test-xhci-nop5 test-wifi-nop5-log
test-core: test-xhci-nop5 test-wifi-nop5-log
test-wifi-completion-foundations: test-xhci-nop5
test-xhci-nop5: build/tests/xhci-nop5-host$(HOST_EXE)
	$<
build/tests/xhci-nop5-host$(HOST_EXE): tools/test_xhci_wifi_nop5.c tools/test_xhci.c kernel/src/drivers/xhci.c kernel/src/drivers/xhci_uvc.inc kernel/src/drivers/usb_uvc.c kernel/src/drivers/xhci_wifi_fence5.inc kernel/src/drivers/xhci_wifi_nop5.inc $(WIFI_PROVIDER5_SOURCE) $(KERNEL_HEADERS) build/tests/xhci-host$(HOST_EXE)
	@mkdir -p $(@D)
	$(HOST_CC) -DSRVROS_MT76_NET5_HOST_TEST -std=c11 -O2 -Wall -Wextra -Werror -ffunction-sections -fdata-sections -I shared/include -I kernel/include -I $(LIMINE_PROTOCOL_DIR)/include $< kernel/src/drivers/apple_trackpad.c kernel/src/drivers/trackpad_pointer.c kernel/src/drivers/usb_ecm.c kernel/src/drivers/usb_uvc.c kernel/src/drivers/mt76_probe.c kernel/src/drivers/mt76_bringup.c kernel/src/drivers/mt76_firmware.c kernel/src/sha256.c kernel/src/drivers/mt76_mcu.c kernel/src/drivers/mt76_trim5.c kernel/src/drivers/mt76_cvco5.c kernel/src/drivers/mt76_channel_vco5.c kernel/src/drivers/mt76_vco5.c kernel/src/drivers/mt76_dac5.c kernel/src/drivers/mt76_mac_cycle.c kernel/src/drivers/mt76_calibration.c kernel/src/drivers/mt76_poweron_calibration.c kernel/src/drivers/mt76_rx.c kernel/src/drivers/mt76_channel_plan.c kernel/src/drivers/mt76_channel_tune.c kernel/src/drivers/mt76_scan.c kernel/src/drivers/mt76_scan_batch.c kernel/src/drivers/mt76_selection.c kernel/src/wifi_service.c kernel/src/drivers/mt76_discovery.c kernel/src/drivers/mt76_discovery5.c kernel/src/drivers/mt76_rsn.c kernel/src/drivers/mt76_power5.c kernel/src/drivers/mt76_power5_capture.c kernel/src/drivers/mt76_power5_cycle.c kernel/src/drivers/mt76_handoff5.c kernel/src/drivers/mt76_peer5.c kernel/src/drivers/mt76_mgmt5.c kernel/src/drivers/mt76_eapol5.c kernel/src/drivers/mt76_join5.c kernel/src/drivers/mt76_rx_window.c kernel/src/drivers/mt76_radio.c $(WIFI_PROVIDER5_SOURCE) $(filter-out kernel/src/sha256.c kernel/src/drivers/mt76_mgmt5.c kernel/src/drivers/mt76_eapol5.c kernel/src/drivers/mt76_rsn.c,$(WPA5_SOURCES)) kernel/src/wpa2_nonce.c kernel/src/drivers/mt76_stream5_probe.c kernel/src/initramfs.c -Wl,--gc-sections -o $@
test-wifi-nop5-log: build/tests/xhci-nop5-host$(HOST_EXE)
	$< --trace > build/tests/xhci-nop5-trace.log
	WIFI_NOP5_TRACE=build/tests/xhci-nop5-trace.log $(PYTHON) -B -m unittest discover -s tools -p test_wifi_nop5_log.py

.PHONY: test-wifi-main-dispatch
test-core: test-wifi-main-dispatch
test-wifi-completion-foundations: test-wifi-main-dispatch
test-wifi-main-dispatch:
	WIFI_DISPATCH_CC="$(HOST_CC)" $(PYTHON) -B -m unittest discover -s tools -p test_wifi_main_dispatch.py

.PHONY: test-lifecycle-receipts
test-desktop: test-lifecycle-receipts
test-lifecycle-receipts: build/tests/desktop-session-host$(HOST_EXE)
	$(PYTHON) -m unittest discover -s tools -p test_app_timing.py
	$(PYTHON) tools/test_lifecycle_cycle_wire.py --host build/tests/desktop-session-host$(HOST_EXE)

.PHONY: test-capture-write-timing
test-capture-write-timing: build/tests/capture-write-timing-host$(HOST_EXE) build/tests/workspace-capture-write-wire$(HOST_EXE)
	$<
	$(PYTHON) -m unittest discover -s tools -p test_capture_write_timing.py
	$(PYTHON) tools/test_capture_write_wire.py --binary build/tests/workspace-capture-write-wire$(HOST_EXE)
build/tests/capture-write-timing-host$(HOST_EXE): tools/test_capture_write_timing.c kernel/src/capture_write_timing_state.h kernel/include/srvros/capture_write_timing.h
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -I kernel/include $< -o $@
build/tests/workspace-capture-write-wire$(HOST_EXE): tools/test_workspace_capture_write_wire.c kernel/src/workspace_log.c kernel/src/capture_write_timing_state.h kernel/src/capture_gate_timing_state.h $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -ffunction-sections -fdata-sections -I kernel/include -I shared/include $< -Wl,--gc-sections -o $@
test-core: test-capture-write-timing

# The real process host fixture includes this private timing implementation.
build/tests/process-output-host$(HOST_EXE): kernel/src/capture_write_timing_state.h
build/tests/process-output-host$(HOST_EXE) build/tests/process-loader-host$(HOST_EXE) \
build/tests/process-service-host$(HOST_EXE) build/tests/process-spawn-failure-host$(HOST_EXE) \
build/tests/process-image-lifecycle-host$(HOST_EXE) build/tests/process-private-spawn-host$(HOST_EXE) \
build/tests/file-stream-process-host$(HOST_EXE): tools/test_process_isolation_stubs.inc

.PHONY: test-vfs-metadata-restore test-exfat-metadata-restore
test-core: test-vfs-metadata-restore test-exfat-metadata-restore
test-wifi-completion-foundations: test-vfs-metadata-restore test-exfat-metadata-restore
test-vfs-metadata-restore: build/tests/vfs-metadata-restore-host$(HOST_EXE)
	$<
build/tests/vfs-metadata-restore-host$(HOST_EXE): tools/test_vfs_metadata_restore.c kernel/src/vfs.c $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -ffunction-sections -fdata-sections -I shared/include -I kernel/include $< -Wl,--gc-sections -o $@
test-exfat-metadata-restore: build/tests/exfat-metadata-restore-host$(HOST_EXE)
	$<
build/tests/exfat-metadata-restore-host$(HOST_EXE): tools/test_exfat_metadata_restore.c tools/test_exfat_import.c tools/test_vfs_namespace.inc kernel/src/vfs.c kernel/src/fs/exfat.c $(FS_CORE) $(FS_HEADERS) kernel/src/vfs_namespace.c $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(HOST_CC) -DSRVROS_EXFAT_HOST_TEST -idirafter userspace/lib/include -std=c11 -O1 -g -Wall -Wextra -Werror -ffunction-sections -fdata-sections -I shared/include -I kernel/include $< $(FS_CORE) kernel/src/vfs.c kernel/src/vfs_namespace.c -Wl,--gc-sections -o $@


.PHONY: test-mt76-stream5-probe test-mt76-net5-ready
test-core: test-mt76-stream5-probe test-mt76-net5-ready
test-wifi-completion-foundations: test-mt76-stream5-probe test-mt76-net5-ready
build/tests/xhci-host$(HOST_EXE) build/tests/xhci-fence5-host$(HOST_EXE) build/tests/xhci-nop5-host$(HOST_EXE): kernel/src/drivers/mt76_stream5_probe.c kernel/include/srvros/mt76_stream5_probe.h kernel/src/drivers/xhci_wifi_stream5.inc
test-mt76-stream5-probe: build/tests/mt76-stream5-probe-host$(HOST_EXE)
	$<
build/tests/mt76-stream5-probe-host$(HOST_EXE): tools/test_mt76_stream5_probe.c kernel/src/drivers/mt76_stream5_probe.c kernel/src/drivers/mt76_ip5.c kernel/src/sha256.c kernel/include/srvros/mt76_stream5_probe.h kernel/include/srvros/mt76_ip5.h shared/include/srvros/dns_wire.h
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -I kernel/include -I shared/include $< kernel/src/drivers/mt76_stream5_probe.c kernel/src/drivers/mt76_ip5.c kernel/src/sha256.c -o $@
test-mt76-net5-ready: build/tests/mt76-net5-ready-host$(HOST_EXE)
	$<
build/tests/mt76-net5-ready-host$(HOST_EXE): tools/test_mt76_net5_ready.c tools/test_mt76_net5.c kernel/src/drivers/mt76_net5.c kernel/include/srvros/mt76_net5.h kernel/include/srvros/net_device.h
	@mkdir -p $(@D)
	$(HOST_CC) -DSRVROS_MT76_NET5_HOST_TEST -std=c11 -O2 -Wall -Wextra -Werror -I kernel/include -I shared/include $< kernel/src/drivers/mt76_net5.c -o $@

.PHONY: test-xhci-stream5
test-core: test-xhci-stream5
test-wifi-completion-foundations: test-xhci-stream5
test-xhci-stream5: build/tests/xhci-stream5-host$(HOST_EXE)
	$<
build/tests/xhci-stream5-host$(HOST_EXE): tools/test_xhci_wifi_stream5.c tools/test_xhci.c kernel/src/drivers/xhci.c kernel/src/drivers/xhci_uvc.inc kernel/src/drivers/usb_uvc.c kernel/src/drivers/xhci_wifi_fence5.inc kernel/src/drivers/xhci_wifi_nop5.inc kernel/src/drivers/xhci_wifi_stream5.inc kernel/include/srvros/mt76_stream5_probe.h $(WIFI_PROVIDER5_SOURCE) $(KERNEL_HEADERS) build/tests/xhci-host$(HOST_EXE)
	@mkdir -p $(@D)
	$(HOST_CC) -DSRVROS_MT76_NET5_HOST_TEST -std=c11 -O2 -Wall -Wextra -Werror -ffunction-sections -fdata-sections -I shared/include -I kernel/include -I $(LIMINE_PROTOCOL_DIR)/include $< kernel/src/drivers/apple_trackpad.c kernel/src/drivers/trackpad_pointer.c kernel/src/drivers/usb_ecm.c kernel/src/drivers/usb_uvc.c kernel/src/drivers/mt76_probe.c kernel/src/drivers/mt76_bringup.c kernel/src/drivers/mt76_firmware.c kernel/src/sha256.c kernel/src/drivers/mt76_mcu.c kernel/src/drivers/mt76_trim5.c kernel/src/drivers/mt76_cvco5.c kernel/src/drivers/mt76_channel_vco5.c kernel/src/drivers/mt76_vco5.c kernel/src/drivers/mt76_dac5.c kernel/src/drivers/mt76_mac_cycle.c kernel/src/drivers/mt76_calibration.c kernel/src/drivers/mt76_poweron_calibration.c kernel/src/drivers/mt76_rx.c kernel/src/drivers/mt76_channel_plan.c kernel/src/drivers/mt76_channel_tune.c kernel/src/drivers/mt76_scan.c kernel/src/drivers/mt76_scan_batch.c kernel/src/drivers/mt76_selection.c kernel/src/wifi_service.c kernel/src/drivers/mt76_discovery.c kernel/src/drivers/mt76_discovery5.c kernel/src/drivers/mt76_rsn.c kernel/src/drivers/mt76_power5.c kernel/src/drivers/mt76_power5_capture.c kernel/src/drivers/mt76_power5_cycle.c kernel/src/drivers/mt76_handoff5.c kernel/src/drivers/mt76_peer5.c kernel/src/drivers/mt76_mgmt5.c kernel/src/drivers/mt76_eapol5.c kernel/src/drivers/mt76_join5.c kernel/src/drivers/mt76_rx_window.c kernel/src/drivers/mt76_radio.c $(WIFI_PROVIDER5_SOURCE) $(filter-out kernel/src/sha256.c kernel/src/drivers/mt76_mgmt5.c kernel/src/drivers/mt76_eapol5.c kernel/src/drivers/mt76_rsn.c,$(WPA5_SOURCES)) kernel/src/wpa2_nonce.c kernel/src/drivers/mt76_stream5_probe.c kernel/src/initramfs.c -Wl,--gc-sections -o $@
.PHONY: test-wifi-stream5-log
test-core: test-wifi-stream5-log
test-wifi-completion-foundations: test-wifi-stream5-log
test-wifi-stream5-log: build/tests/xhci-stream5-host$(HOST_EXE)
	$< --trace > build/tests/xhci-stream5-trace.log
	WIFI_STREAM5_TRACE=build/tests/xhci-stream5-trace.log $(PYTHON) -B -m unittest discover -s tools -p test_wifi_stream5_log.py

.PHONY: test-sync-timing
test-sync-timing: build/tests/sync-timing-host$(HOST_EXE) build/tests/workspace-sync-content-wire$(HOST_EXE) build/tests/workspace-sync-gate-wire$(HOST_EXE)
	build/tests/sync-timing-host$(HOST_EXE)
	$(PYTHON) -m unittest discover -s tools -p test_sync_timing.py
	$(PYTHON) -m unittest discover -s tools -p test_sync_content.py
	$(PYTHON) tools/test_sync_content_wire.py --binary build/tests/sync-timing-host$(HOST_EXE)
	$(PYTHON) tools/test_sync_content_wire.py --binary build/tests/workspace-sync-content-wire$(HOST_EXE) --production-formatter
	$(PYTHON) tools/test_capture_gate_sync_wire.py --binary build/tests/workspace-sync-gate-wire$(HOST_EXE)
build/tests/sync-timing-host$(HOST_EXE): tools/test_sync_timing.c kernel/src/sync_timing.c $(KERNEL_HEADERS)
	mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -I kernel/include -I shared/include $< -o $@
build/tests/workspace-sync-content-wire$(HOST_EXE): tools/test_sync_timing.c tools/test_workspace_sync_content_wire.c tools/test_workspace_sync_content_wire.h kernel/src/workspace_log.c kernel/src/sync_timing.c $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(HOST_CC) -DSRVROS_WORKSPACE_SYNC_CONTENT_WIRE -std=c11 -O2 -Wall -Wextra -Werror -ffunction-sections -fdata-sections -I kernel/include -I shared/include tools/test_sync_timing.c tools/test_workspace_sync_content_wire.c -Wl,--gc-sections -o $@
build/tests/workspace-sync-gate-wire$(HOST_EXE): tools/test_sync_timing.c tools/test_workspace_capture_write_wire.c kernel/src/workspace_log.c kernel/src/sync_timing.c kernel/src/capture_write_timing_state.h kernel/src/capture_gate_timing_state.h $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(HOST_CC) -DSRVROS_CAPTURE_GATE_SYNC_WIRE -std=c11 -O2 -Wall -Wextra -Werror -ffunction-sections -fdata-sections -I kernel/include -I shared/include tools/test_sync_timing.c tools/test_workspace_capture_write_wire.c -Wl,--gc-sections -o $@
test-core: test-sync-timing

.PHONY: test-xhci-stream5-dhcp test-wifi-stream5-dhcp-log test-mt76-ip5-retry
test-core: test-xhci-stream5-dhcp test-wifi-stream5-dhcp-log test-mt76-ip5-retry
test-wifi-completion-foundations: test-xhci-stream5-dhcp test-wifi-stream5-dhcp-log test-mt76-ip5-retry
test-xhci-stream5-dhcp: build/tests/xhci-stream5-dhcp-host$(HOST_EXE)
	$<
test-wifi-stream5-dhcp-log: build/tests/xhci-stream5-dhcp-host$(HOST_EXE)
	$< --trace > build/tests/xhci-stream5-dhcp-trace.log
	WIFI_STREAM5_DHCP_TRACE=build/tests/xhci-stream5-dhcp-trace.log $(PYTHON) -B -m unittest discover -s tools -p test_wifi_stream5_dhcp_log.py
test-mt76-ip5-retry: build/tests/mt76-ip5-retry-host$(HOST_EXE)
	$<
build/tests/xhci-stream5-dhcp-host$(HOST_EXE): tools/test_xhci_wifi_stream5_dhcp.c tools/test_xhci_wifi_stream5.c tools/fixtures/mt76-stream5-dhcp-synthetic.h tools/test_xhci.c kernel/src/drivers/xhci.c kernel/src/drivers/xhci_uvc.inc kernel/src/drivers/usb_uvc.c kernel/src/drivers/xhci_wifi_fence5.inc kernel/src/drivers/xhci_wifi_nop5.inc kernel/src/drivers/xhci_wifi_stream5.inc kernel/include/srvros/mt76_stream5_probe.h $(WIFI_PROVIDER5_SOURCE) $(KERNEL_HEADERS) build/tests/xhci-host$(HOST_EXE)
	@mkdir -p $(@D)
	$(HOST_CC) -DSRVROS_MT76_NET5_HOST_TEST -std=c11 -O2 -Wall -Wextra -Werror -ffunction-sections -fdata-sections -I shared/include -I kernel/include -I $(LIMINE_PROTOCOL_DIR)/include $< kernel/src/drivers/apple_trackpad.c kernel/src/drivers/trackpad_pointer.c kernel/src/drivers/usb_ecm.c kernel/src/drivers/usb_uvc.c kernel/src/drivers/mt76_probe.c kernel/src/drivers/mt76_bringup.c kernel/src/drivers/mt76_firmware.c kernel/src/sha256.c kernel/src/drivers/mt76_mcu.c kernel/src/drivers/mt76_trim5.c kernel/src/drivers/mt76_cvco5.c kernel/src/drivers/mt76_channel_vco5.c kernel/src/drivers/mt76_vco5.c kernel/src/drivers/mt76_dac5.c kernel/src/drivers/mt76_mac_cycle.c kernel/src/drivers/mt76_calibration.c kernel/src/drivers/mt76_poweron_calibration.c kernel/src/drivers/mt76_rx.c kernel/src/drivers/mt76_channel_plan.c kernel/src/drivers/mt76_channel_tune.c kernel/src/drivers/mt76_scan.c kernel/src/drivers/mt76_scan_batch.c kernel/src/drivers/mt76_selection.c kernel/src/wifi_service.c kernel/src/drivers/mt76_discovery.c kernel/src/drivers/mt76_discovery5.c kernel/src/drivers/mt76_rsn.c kernel/src/drivers/mt76_power5.c kernel/src/drivers/mt76_power5_capture.c kernel/src/drivers/mt76_power5_cycle.c kernel/src/drivers/mt76_handoff5.c kernel/src/drivers/mt76_peer5.c kernel/src/drivers/mt76_mgmt5.c kernel/src/drivers/mt76_eapol5.c kernel/src/drivers/mt76_join5.c kernel/src/drivers/mt76_rx_window.c kernel/src/drivers/mt76_radio.c $(WIFI_PROVIDER5_SOURCE) $(filter-out kernel/src/sha256.c kernel/src/drivers/mt76_mgmt5.c kernel/src/drivers/mt76_eapol5.c kernel/src/drivers/mt76_rsn.c,$(WPA5_SOURCES)) kernel/src/wpa2_nonce.c kernel/src/drivers/mt76_stream5_probe.c kernel/src/initramfs.c -Wl,--gc-sections -o $@
build/tests/mt76-ip5-retry-host$(HOST_EXE): tools/test_mt76_ip5_retry.c tools/test_mt76_stream5_probe.c kernel/src/drivers/mt76_stream5_probe.c kernel/src/drivers/mt76_ip5.c kernel/src/sha256.c kernel/include/srvros/mt76_stream5_probe.h kernel/include/srvros/mt76_ip5.h shared/include/srvros/dns_wire.h
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -I kernel/include -I shared/include $< kernel/src/drivers/mt76_stream5_probe.c kernel/src/drivers/mt76_ip5.c kernel/src/sha256.c -o $@

.PHONY: test-net-dhcp-retry
test-core: test-net-dhcp-retry
test-wifi-completion-foundations: test-net-dhcp-retry
test-net-dhcp-retry: build/tests/net-dhcp-retry-host$(HOST_EXE)
	$<
build/tests/net-dhcp-retry-host$(HOST_EXE): tools/test_net_dhcp_retry.c kernel/src/net.c kernel/src/net_device.c $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -ffunction-sections -fdata-sections -I kernel/include -I shared/include $< -Wl,--gc-sections -o $@

.PHONY: test-net-probe-quiet
test-core: test-net-probe-quiet
test-wifi-completion-foundations: test-net-probe-quiet
test-net-probe-quiet: build/tests/net-probe-quiet-host$(HOST_EXE)
	$<
build/tests/net-probe-quiet-host$(HOST_EXE): tools/test_net_probe_quiet.c kernel/src/net.c $(KERNEL_HEADERS) tools/net_bounded_legacy_stubs.c
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -ffunction-sections -fdata-sections -I kernel/include -I shared/include $< tools/net_bounded_legacy_stubs.c -Wl,--gc-sections -o $@

# Optional independent AP oracle needs Python cryptography and OpenSSL headers.
# It is intentionally separate from the portable default test-core dependencies.
.PHONY: test-mt76-stack5-peer
test-mt76-stack5-peer:
	$(PYTHON) -B tools/test_mt76_stack5_peer.py
build/tests/xhci-host$(HOST_EXE) build/tests/xhci-fence5-host$(HOST_EXE) build/tests/xhci-nop5-host$(HOST_EXE) build/tests/xhci-stream5-host$(HOST_EXE) build/tests/xhci-stream5-dhcp-host$(HOST_EXE): kernel/src/drivers/xhci_wifi_stack5.inc

HOST_OPENSSL_CFLAGS ?=
HOST_OPENSSL_LIBS ?= -lcrypto
.PHONY: test-xhci-stack5 test-xhci-wifi-paired test-xhci-wifi-desktop
test-xhci-stack5: build/tests/xhci-stack5-host$(HOST_EXE)
	$<
test-xhci-wifi-paired: build/tests/xhci-stack5-host$(HOST_EXE)
	$< --paired-case 0
	$< --paired-case 1
	$< --paired-case 2
	$< --paired-case 3
	$< --paired-case 4
	$< --paired-case 5
test-xhci-wifi-desktop: build/tests/xhci-stack5-host$(HOST_EXE)
	$< --desktop-case
	$< --desktop-hub
	$< --desktop-removed
	$< --desktop-rf
	$< --desktop-reconnect
	$< --desktop-home
	$< --desktop-probe
	$< --desktop-home-reject 21
	$< --desktop-home-reject 22
	$< --desktop-home-reject 66
	$< --desktop-home-reject 68
	$< --desktop-home-reject 25
	$< --desktop-home-reject 26
	$< --desktop-home-dhcp 77
	$< --desktop-home-dhcp 58
	$< --desktop-home-dhcp 76
	$< --desktop-home-dhcp 42
	$< --desktop-home-dhcp 56
	$< --desktop-home-dhcp 142
	$< --desktop-home-dhcp 242
	$< --desktop-reattach
	$< --desktop-replug
	$< --desktop-air-replug
	$< --desktop-surprise
	$< --desktop-hotplug
	$< --desktop-hotplug-after
	$< --desktop-idle
	$< --desktop-idle-after
	$< --desktop-disconnect-unplug
	$< --desktop-active-remove 0
	$< --desktop-active-remove 1
	$< --desktop-active-remove 2
	$< --desktop-active-remove 3
build/tests/xhci-stack5-host$(HOST_EXE): tools/test_xhci_wifi_stack5.c tools/test_http_native_guard.c kernel/src/http_network_probe.c tools/test_xhci_wifi_stream5.c tools/fixtures/mt76-stream5-dhcp-synthetic.h tools/test_xhci.c kernel/src/drivers/xhci.c kernel/src/drivers/xhci_wifi_fence5.inc kernel/src/drivers/xhci_wifi_nop5.inc kernel/src/drivers/xhci_wifi_stream5.inc kernel/include/srvros/mt76_stream5_probe.h $(WIFI_PROVIDER5_SOURCE) $(KERNEL_HEADERS) build/tests/xhci-host$(HOST_EXE) tools/fixtures/mt76-stack5-peer.c tools/fixtures/mt76-stack5-peer.h kernel/src/net.c kernel/src/net_device.c kernel/src/drivers/xhci_wifi_stack5.inc kernel/src/drivers/mt76_stack5_probe.c kernel/include/srvros/mt76_stack5_probe.h tools/test_mt76_survey5_parent.c tools/test_mt76_channel_vco5.c kernel/src/drivers/rtl8188cu_station.c tools/test_xhci_rtl8188cu_station.inc tools/test_xhci_netgear_auto.inc tools/test_xhci_netgear_replug.inc userspace/init/netgear_trial.h build/tests/netgear-auto-fixture.o build/tests/http-trial-fixture.o tools/test_xhci_uvc.inc kernel/src/drivers/xhci_uvc.inc kernel/src/drivers/usb_uvc.c
	@mkdir -p $(@D)
	$(HOST_CC) -DSRVROS_NETGEAR_AUTO_FIXTURE -DSRVROS_MT76_NET5_HOST_TEST -DSRVROS_NET_DEVICE_HOST_TEST -DSRVROS_RTL8188CU_STATION_TEST -DSRVROS_RTL8188CU_IP_TEST $(HOST_OPENSSL_CFLAGS) -std=c11 -O2 -Wall -Wextra -Werror -ffunction-sections -fdata-sections -I shared/include -I kernel/include -I $(LIMINE_PROTOCOL_DIR)/include $< kernel/src/drivers/apple_trackpad.c kernel/src/drivers/trackpad_pointer.c kernel/src/drivers/usb_ecm.c kernel/src/drivers/usb_uvc.c kernel/src/drivers/mt76_probe.c kernel/src/drivers/mt76_bringup.c kernel/src/drivers/mt76_firmware.c kernel/src/sha256.c kernel/src/drivers/mt76_mcu.c kernel/src/drivers/mt76_trim5.c kernel/src/drivers/mt76_cvco5.c kernel/src/drivers/mt76_channel_vco5.c kernel/src/drivers/mt76_vco5.c kernel/src/drivers/mt76_dac5.c kernel/src/drivers/mt76_mac_cycle.c kernel/src/drivers/mt76_calibration.c kernel/src/drivers/mt76_poweron_calibration.c kernel/src/drivers/mt76_rx.c kernel/src/drivers/mt76_channel_plan.c kernel/src/drivers/mt76_channel_tune.c kernel/src/drivers/mt76_scan.c kernel/src/drivers/mt76_scan_batch.c kernel/src/drivers/mt76_selection.c kernel/src/wifi_service.c kernel/src/drivers/mt76_discovery.c kernel/src/drivers/mt76_discovery5.c kernel/src/drivers/mt76_rsn.c kernel/src/drivers/mt76_power5.c kernel/src/drivers/mt76_power5_capture.c kernel/src/drivers/mt76_power5_cycle.c kernel/src/drivers/mt76_handoff5.c kernel/src/drivers/mt76_peer5.c kernel/src/drivers/mt76_mgmt5.c kernel/src/drivers/mt76_eapol5.c kernel/src/drivers/mt76_join5.c kernel/src/drivers/mt76_rx_window.c kernel/src/drivers/mt76_radio.c $(WIFI_PROVIDER5_SOURCE) $(filter-out kernel/src/sha256.c kernel/src/drivers/mt76_mgmt5.c kernel/src/drivers/mt76_eapol5.c kernel/src/drivers/mt76_rsn.c,$(WPA5_SOURCES)) kernel/src/wpa2_nonce.c kernel/src/drivers/mt76_stream5_probe.c kernel/src/initramfs.c kernel/src/drivers/mt76_stack5_probe.c kernel/src/drivers/rtl8188cu_station.c kernel/src/net.c kernel/src/net_device.c tools/test_http_native_guard.c tools/fixtures/mt76-stack5-peer.c tools/test_mt76_survey5_parent.c build/tests/netgear-auto-fixture.o build/tests/http-trial-fixture.o -Wl,--gc-sections $(HOST_OPENSSL_LIBS) -o $@
build/tests/netgear-auto-fixture.o: userspace/init/netgear_trial.c userspace/init/netgear_trial.h
build/tests/http-trial-fixture.o: userspace/init/http_trial.c
build/tests/netgear-auto-fixture.o build/tests/http-trial-fixture.o: userspace/init/http_trial.h $(wildcard shared/include/srvros/*.h) userspace/lib/include/srvros/sys.h
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -I shared/include -idirafter userspace/lib/include -c $(filter %.c,$^) -o $@
build/tests/xhci-host$(HOST_EXE) build/tests/xhci-stream5-host$(HOST_EXE) build/tests/xhci-stream5-dhcp-host$(HOST_EXE): kernel/include/srvros/mt76_stack5_probe.h

.PHONY: test-net-bounded-probe test-wifi-stack5-log
test-core: test-net-bounded-probe
test-wifi-completion-foundations: test-net-bounded-probe
test-net-bounded-probe: build/tests/net-bounded-probe-host$(HOST_EXE)
	$<
.PHONY: test-net-bootstrap-abort
test-core: test-net-bootstrap-abort
test-net-bootstrap-abort: build/tests/net-bootstrap-abort-host$(HOST_EXE)
	$<
build/tests/net-bootstrap-abort-host$(HOST_EXE): tools/test_net_bootstrap_abort.c tools/test_net_bounded_probe.c tools/test_net_dhcp_retry.c kernel/src/net.c kernel/src/net_device.c $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -ffunction-sections -fdata-sections -I kernel/include -I shared/include $< -Wl,--gc-sections -o $@
build/tests/net-bounded-probe-host$(HOST_EXE): tools/test_net_bounded_probe.c tools/test_net_dhcp_retry.c kernel/src/net.c kernel/src/net_device.c $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -ffunction-sections -fdata-sections -I kernel/include -I shared/include $< -Wl,--gc-sections -o $@
WIFI_STACK5_TRACE_ARGS ?=
test-wifi-stack5-log: build/tests/xhci-stack5-host$(HOST_EXE)
	$< --trace $(WIFI_STACK5_TRACE_ARGS) > build/tests/xhci-stack5-trace.log
	$< --trace-retry $(WIFI_STACK5_TRACE_ARGS) > build/tests/xhci-stack5-retry-trace.log
	WIFI_STACK5_TRACE=build/tests/xhci-stack5-trace.log WIFI_STACK5_RETRY_TRACE=build/tests/xhci-stack5-retry-trace.log $(PYTHON) -B -m unittest discover -s tools -p test_wifi_stack5_log.py

.PHONY: test-exfat-link-batch
test-core: test-exfat-link-batch
test-exfat-link-batch: build/tests/exfat-link-batch-host$(HOST_EXE) build/tests/exfat-driver$(HOST_EXE) build/tests/exfat-unbatched-links-driver$(HOST_EXE)
	build/tests/exfat-link-batch-host$(HOST_EXE)
	$(PYTHON) tools/test_exfat_link_io.py --driver build/tests/exfat-driver$(HOST_EXE) --baseline build/tests/exfat-unbatched-links-driver$(HOST_EXE)
build/tests/exfat-link-batch-host$(HOST_EXE): tools/test_exfat_link_batch.c kernel/src/fs/exfat.c kernel/src/fs/sidecar_audit.inc kernel/src/fs/exfat_stream.inc $(KERNEL_HEADERS)
	mkdir -p build/tests
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -ffunction-sections -fdata-sections -I shared/include -I kernel/include $< -Wl,--gc-sections -o $@
build/tests/exfat-unbatched-links-driver$(HOST_EXE): tools/exfat_host_driver.c kernel/src/fs/exfat.c $(FS_CORE) $(FS_HEADERS) kernel/src/fs/sidecar_audit.inc kernel/src/fs/exfat_stream.inc kernel/src/vfs.c kernel/src/autotest_storage.c $(KERNEL_HEADERS)
	mkdir -p build/tests
	$(HOST_CC) -DSRVROS_EXFAT_HOST_TEST -DSRVROS_EXFAT_LINK_BATCH_OFF -std=c11 -O2 -Wall -Wextra -Werror -ffunction-sections -fdata-sections -I shared/include -I kernel/include $< kernel/src/fs/exfat.c $(FS_CORE) kernel/src/vfs.c kernel/src/autotest_storage.c -Wl,--gc-sections -o $@

.PHONY: test-exfat-inspection
test-core: test-exfat-inspection
test-exfat-inspection: build/tests/exfat-driver$(HOST_EXE)
	$(PYTHON) -B tools/test_exfat_inspection_mount.py --driver $< --output build/review/exfat-inspection
	$(PYTHON) -B -m unittest discover -s tools -p test_exfat_allocation_check.py

.PHONY: test-exfat-sidecar-equality
test-core: test-exfat-sidecar-equality
test-exfat-sidecar-equality: build/tests/exfat-sidecar-equality-host$(HOST_EXE) build/tests/exfat-driver$(HOST_EXE) build/tests/exfat-sidecar-rewrite-driver$(HOST_EXE)
	build/tests/exfat-sidecar-equality-host$(HOST_EXE)
	$(PYTHON) -m unittest discover -s tools -p test_sidecar_equality.py
	$(PYTHON) tools/test_exfat_sidecar_io.py --driver build/tests/exfat-driver$(HOST_EXE) --baseline build/tests/exfat-sidecar-rewrite-driver$(HOST_EXE)
build/tests/exfat-sidecar-equality-host$(HOST_EXE): tools/test_exfat_sidecar_equality.c kernel/src/fs/exfat.c kernel/src/fs/sidecar_audit.inc kernel/src/fs/exfat_stream.inc $(KERNEL_HEADERS)
	mkdir -p build/tests
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -ffunction-sections -fdata-sections -I shared/include -I kernel/include $< -Wl,--gc-sections -o $@
build/tests/exfat-sidecar-rewrite-driver$(HOST_EXE): tools/exfat_host_driver.c kernel/src/fs/exfat.c $(FS_CORE) $(FS_HEADERS) kernel/src/fs/sidecar_audit.inc kernel/src/fs/exfat_stream.inc kernel/src/vfs.c kernel/src/autotest_storage.c $(KERNEL_HEADERS)
	mkdir -p build/tests
	$(HOST_CC) -DSRVROS_EXFAT_HOST_TEST -DSRVROS_EXFAT_SIDECAR_EQUALITY_OFF -std=c11 -O2 -Wall -Wextra -Werror -ffunction-sections -fdata-sections -I shared/include -I kernel/include $< kernel/src/fs/exfat.c $(FS_CORE) kernel/src/vfs.c kernel/src/autotest_storage.c -Wl,--gc-sections -o $@

.PHONY: test-net-tcp-try test-http-exact
test-core: test-net-tcp-try test-http-exact
test-wifi-completion-foundations: test-net-tcp-try test-http-exact
test-net-tcp-try: build/tests/net-tcp-try-host$(HOST_EXE)
	$<
build/tests/net-tcp-try-host$(HOST_EXE): tools/test_net_tcp_try.c kernel/src/net.c $(KERNEL_HEADERS)
	mkdir -p build/tests
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -ffunction-sections -fdata-sections -I shared/include -I kernel/include $< -Wl,--gc-sections -o $@
test-http-exact: build/tests/http-exact-host$(HOST_EXE)
	$<
build/tests/http-exact-host$(HOST_EXE): tools/test_http_exact.c userspace/wifihttpprobe/http_exact.c userspace/wifihttpprobe/http_exact.h
	mkdir -p build/tests
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror $< userspace/wifihttpprobe/http_exact.c -o $@

.PHONY: test-net-tcp-frontend test-net-tcp-frontend-sdk
test-core: test-net-tcp-frontend test-net-tcp-frontend-sdk
test-wifi-completion-foundations: test-net-tcp-frontend test-net-tcp-frontend-sdk
test-net-tcp-frontend: build/tests/net-tcp-frontend-host$(HOST_EXE)
	$<
build/tests/net-tcp-frontend-host$(HOST_EXE): tools/test_net_tcp_frontend.c tools/test_net_tcp_try.c kernel/src/net.c kernel/src/arch/x86_64/syscall.c $(KERNEL_HEADERS) $(LIMINE_PROTOCOL_DIR)/.ready
	mkdir -p build/tests
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -ffunction-sections -fdata-sections -I shared/include -I kernel/include -I $(LIMINE_PROTOCOL_DIR)/include $< -Wl,--gc-sections -o $@
test-net-tcp-frontend-sdk: build/tests/net-tcp-frontend-sdk-host$(HOST_EXE)
	$<
build/tests/net-tcp-frontend-sdk-host$(HOST_EXE): tools/test_net_tcp_frontend_sdk.c userspace/lib/src/sys.c userspace/lib/include/srvros/sys.h userspace/lib/include/srvros/cli.h $(KERNEL_HEADERS)
	mkdir -p build/tests
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -ffunction-sections -fdata-sections -DSRVROS_SYS_HOST_TEST -I shared/include -idirafter userspace/lib/include $< userspace/lib/src/sys.c -Wl,--gc-sections -o $@

.PHONY: test-xhci-cal5-cleanup test-wifi-cal5-cleanup-log
test-core: test-xhci-cal5-cleanup test-wifi-cal5-cleanup-log
test-wifi-completion-foundations: test-xhci-cal5-cleanup test-wifi-cal5-cleanup-log
test-xhci-cal5-cleanup: build/tests/xhci-cal5-cleanup-host$(HOST_EXE)
	$<
build/tests/xhci-cal5-cleanup-host$(HOST_EXE): tools/test_xhci_wifi_cal5_cleanup.c tools/test_xhci.c tools/test_xhci_wifi_rx.inc tools/test_xhci_wifi_mac_cycle.inc tools/test_xhci_wifi_cal_probe.inc tools/test_xhci_wifi_poweron.inc tools/test_xhci_wifi_passive.inc tools/test_xhci_wifi_window.inc tools/test_xhci_wifi_channel.inc kernel/src/drivers/xhci_wifi_channel.inc kernel/src/drivers/xhci_wifi_window.inc kernel/src/drivers/mt76_channel_plan.c kernel/src/drivers/mt76_scan.c kernel/src/drivers/mt76_discovery.c kernel/src/drivers/mt76_rx_window.c kernel/src/drivers/xhci_wifi_mac_cycle.inc kernel/src/drivers/xhci_wifi_cal_probe.inc kernel/src/drivers/xhci_wifi_poweron.inc kernel/src/drivers/xhci_wifi_passive.inc kernel/src/drivers/mt76_mac_cycle.c kernel/src/drivers/mt76_calibration.c kernel/src/drivers/mt76_poweron_calibration.c kernel/src/drivers/mt76_rx.c kernel/src/drivers/xhci.c kernel/src/drivers/xhci_uvc.inc kernel/src/drivers/usb_uvc.c kernel/src/drivers/xhci_network.inc kernel/src/drivers/xhci_wifi_firmware.inc kernel/src/drivers/xhci_wifi_mcu.inc kernel/src/drivers/xhci_wifi_cal5.inc kernel/src/drivers/xhci_wifi_early5.inc kernel/src/drivers/xhci_wifi_power5.inc kernel/src/drivers/xhci_wifi_handoff5.inc kernel/src/drivers/xhci_wifi_channel_vco5.inc kernel/src/drivers/xhci_wifi_vco5.inc kernel/src/drivers/xhci_wifi_dac5.inc kernel/src/drivers/xhci_wifi_rx.inc kernel/src/drivers/mt76_mcu.c kernel/src/drivers/mt76_trim5.c kernel/src/drivers/mt76_cvco5.c kernel/src/drivers/mt76_channel_vco5.c kernel/src/drivers/mt76_vco5.c kernel/src/drivers/mt76_dac5.c kernel/src/drivers/mt76_radio.c kernel/src/drivers/usb_ecm.c kernel/src/drivers/mt76_probe.c kernel/src/drivers/mt76_bringup.c kernel/src/drivers/mt76_firmware.c kernel/src/sha256.c kernel/src/drivers/trackpad_pointer.c kernel/src/drivers/apple_trackpad.c $(KERNEL_HEADERS) $(LIMINE_PROTOCOL_DIR)/.ready tools/test_xhci_wifi_tune.inc kernel/src/drivers/xhci_wifi_tune.inc kernel/src/drivers/mt76_channel_tune.c kernel/src/drivers/xhci_wifi_receive.inc tools/test_xhci_wifi_receive.inc kernel/src/drivers/xhci_wifi_scan.inc tools/test_xhci_wifi_scan.inc kernel/src/drivers/xhci_wifi_burst.inc tools/test_xhci_wifi_burst.inc kernel/src/drivers/mt76_scan_batch.c kernel/src/drivers/mt76_selection.c kernel/src/wifi_service.c kernel/src/block.c kernel/src/block_claim.c kernel/src/drivers/mt76_discovery5.c kernel/src/drivers/mt76_rsn.c kernel/src/drivers/mt76_power5.c kernel/src/drivers/mt76_power5_capture.c kernel/src/drivers/mt76_power5_cycle.c kernel/src/drivers/mt76_handoff5.c kernel/src/drivers/xhci_wifi_peer5.inc kernel/src/drivers/xhci_wifi_tx5.inc kernel/src/drivers/xhci_wifi_join5.inc kernel/src/drivers/mt76_eapol5.c kernel/src/drivers/mt76_join5.c kernel/src/drivers/mt76_peer5.c kernel/src/drivers/mt76_mgmt5.c
	@mkdir -p $(@D)
	$(HOST_CC) -DSRVROS_MT76_NET5_HOST_TEST -std=c11 -O2 -Wall -Wextra -Werror -ffunction-sections -fdata-sections -I shared/include -I kernel/include -I $(LIMINE_PROTOCOL_DIR)/include $< kernel/src/drivers/apple_trackpad.c kernel/src/drivers/trackpad_pointer.c kernel/src/drivers/usb_ecm.c kernel/src/drivers/usb_uvc.c kernel/src/drivers/mt76_probe.c kernel/src/drivers/mt76_bringup.c kernel/src/drivers/mt76_firmware.c kernel/src/sha256.c kernel/src/drivers/mt76_mcu.c kernel/src/drivers/mt76_trim5.c kernel/src/drivers/mt76_cvco5.c kernel/src/drivers/mt76_channel_vco5.c kernel/src/drivers/mt76_vco5.c kernel/src/drivers/mt76_dac5.c kernel/src/drivers/mt76_mac_cycle.c kernel/src/drivers/mt76_calibration.c kernel/src/drivers/mt76_poweron_calibration.c kernel/src/drivers/mt76_rx.c kernel/src/drivers/mt76_channel_plan.c kernel/src/drivers/mt76_channel_tune.c kernel/src/drivers/mt76_scan.c kernel/src/drivers/mt76_scan_batch.c kernel/src/drivers/mt76_selection.c kernel/src/wifi_service.c kernel/src/drivers/mt76_discovery.c kernel/src/drivers/mt76_discovery5.c kernel/src/drivers/mt76_rsn.c kernel/src/drivers/mt76_power5.c kernel/src/drivers/mt76_power5_capture.c kernel/src/drivers/mt76_power5_cycle.c kernel/src/drivers/mt76_handoff5.c kernel/src/drivers/mt76_peer5.c kernel/src/drivers/mt76_mgmt5.c kernel/src/drivers/mt76_eapol5.c kernel/src/drivers/mt76_join5.c kernel/src/drivers/mt76_rx_window.c kernel/src/drivers/mt76_radio.c $(WIFI_PROVIDER5_SOURCE) $(filter-out kernel/src/sha256.c kernel/src/drivers/mt76_mgmt5.c kernel/src/drivers/mt76_eapol5.c kernel/src/drivers/mt76_rsn.c,$(WPA5_SOURCES)) kernel/src/wpa2_nonce.c kernel/src/drivers/mt76_stream5_probe.c kernel/src/initramfs.c -Wl,--gc-sections -o $@
test-wifi-cal5-cleanup-log:
	PYTHONDONTWRITEBYTECODE=1 $(PYTHON) -m unittest discover -s tools -p test_wifi_cal5_cleanup_log.py

.PHONY: test-wifi-join5-cleanup-log
test-core: test-wifi-join5-cleanup-log
test-wifi-join5-cleanup-log: build/tests/xhci-join5-host$(HOST_EXE)
	PYTHONDONTWRITEBYTECODE=1 $(PYTHON) -m unittest discover -s tools -p test_wifi_join5_cleanup_log.py
.PHONY: test-sync-content
test-sync-content: $(LIMINE_PROTOCOL_DIR)/.ready build/tests/desktop-session-host$(HOST_EXE)
	$(PYTHON) tools/test_sync_content_integration.py --limine-include $(LIMINE_PROTOCOL_DIR)/include
	$(PYTHON) -m unittest discover -s tools -p test_sync_content.py
	$(PYTHON) -m unittest discover -s tools -p test_sync_commands.py
	$(PYTHON) -m unittest discover -s tools -p test_sync_command_phases.py
	$(PYTHON) -m unittest discover -s tools -p test_capture_history.py
	$(PYTHON) tools/test_capture_history_wire.py --host build/tests/desktop-session-host$(HOST_EXE)
	$(PYTHON) -m unittest discover -s tools -p test_capture_transfer.py
	$(PYTHON) tools/test_capture_transfer_wire.py --host build/tests/desktop-session-host$(HOST_EXE)
test-core: test-sync-content

.PHONY: test-http-child
test-core: test-http-child
test-wifi-completion-foundations: test-http-child
.PHONY: test-http-network-probe test-e1000-probe-sample
test-core: test-http-network-probe test-e1000-probe-sample
test-wifi-completion-foundations: test-http-network-probe test-e1000-probe-sample
test-http-network-probe: build/tests/http-network-probe-host$(HOST_EXE)
	$<
build/tests/http-network-probe-host$(HOST_EXE): tools/test_http_network_probe.c kernel/src/http_network_probe.c $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -ffunction-sections -fdata-sections -DSRVROS_HTTP_NETWORK_HOST_TEST -I kernel/include -I shared/include $< kernel/src/http_network_probe.c -Wl,--gc-sections -o $@
test-e1000-probe-sample: build/tests/e1000-probe-sample-host$(HOST_EXE)
	$<
build/tests/e1000-probe-sample-host$(HOST_EXE): tools/test_e1000_probe_sample.c tools/test_e1000_link.c kernel/src/drivers/e1000.c $(KERNEL_HEADERS) $(LIMINE_PROTOCOL_DIR)/.ready
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -ffunction-sections -fdata-sections -I shared/include -I kernel/include -I $(LIMINE_PROTOCOL_DIR)/include $< -Wl,--gc-sections -o $@
.PHONY: test-net-prepared-worker
test-core: test-net-prepared-worker
test-wifi-completion-foundations: test-net-prepared-worker
test-net-prepared-worker: build/tests/net-prepared-worker-host$(HOST_EXE)
	$<
build/tests/net-prepared-worker-host$(HOST_EXE): tools/test_net_prepared_worker.c kernel/src/net.c $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -ffunction-sections -fdata-sections -I kernel/include -I shared/include $< -Wl,--gc-sections -o $@
test-http-child: build/tests/process-pipe-handoff-host$(HOST_EXE) build/tests/http-child-owner-host$(HOST_EXE) build/tests/httpget-wifi-exact-host$(HOST_EXE) build/tests/init-network-probe-host$(HOST_EXE)
	build/tests/process-pipe-handoff-host$(HOST_EXE)
	build/tests/http-child-owner-host$(HOST_EXE)
	build/tests/httpget-wifi-exact-host$(HOST_EXE)
	build/tests/init-network-probe-host$(HOST_EXE)
build/tests/process-pipe-handoff-host$(HOST_EXE): tools/test_process_pipe_handoff.c tools/test_process_pipe_handoff_support.inc kernel/src/process.c kernel/src/vfs_namespace.c $(KERNEL_HEADERS) $(LIMINE_PROTOCOL_DIR)/.ready
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -ffunction-sections -fdata-sections -I kernel/include -I shared/include -I kernel/src -I $(LIMINE_PROTOCOL_DIR)/include $< kernel/src/vfs_namespace.c -Wl,--gc-sections -o $@
build/tests/http-child-owner-host$(HOST_EXE): tools/test_http_child_owner.c kernel/src/http_child.c $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -ffunction-sections -fdata-sections -I kernel/include -I shared/include $< kernel/src/http_child.c -Wl,--gc-sections -o $@
build/tests/httpget-wifi-exact-host$(HOST_EXE): tools/test_httpget_wifi_exact.c userspace/httpget/wifi_exact.c userspace/httpget/wifi_exact.h userspace/wifihttpprobe/http_exact.c userspace/wifihttpprobe/http_exact.h userspace/lib/src/sys.c $(KERNEL_HEADERS) userspace/lib/include/srvros/sys.h
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -ffunction-sections -fdata-sections -DSRVROS_SYS_HOST_TEST -I shared/include -idirafter userspace/lib/include -Wl,--wrap=http_exact_build_request -Wl,--wrap=http_exact_init -Wl,--wrap=http_exact_feed $< userspace/httpget/wifi_exact.c userspace/wifihttpprobe/http_exact.c userspace/lib/src/sys.c -Wl,--gc-sections -o $@
build/tests/init-network-probe-host$(HOST_EXE): tools/test_init_network_probe.c userspace/init/network_probe.c userspace/init/network_probe.h userspace/lib/src/sys.c $(KERNEL_HEADERS) userspace/lib/include/srvros/sys.h
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -ffunction-sections -fdata-sections -DSRVROS_SYS_HOST_TEST -I shared/include -idirafter userspace/lib/include $< userspace/init/network_probe.c userspace/lib/src/sys.c -Wl,--gc-sections -o $@

.PHONY: test-xhci-http5-bridge
test-core: test-xhci-http5-bridge
test-xhci-http5-bridge: build/tests/xhci-http5-bridge-host$(HOST_EXE)
	$<
build/tests/xhci-http5-bridge-host$(HOST_EXE): tools/test_xhci_wifi_http5_bridge.c kernel/src/drivers/xhci_wifi_http5.inc $(KERNEL_HEADERS) kernel/include/srvros/dhcp_radio5.h
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -I shared/include -I kernel/include $< -o $@

.PHONY: test-wifi-http5-log
test-core: test-wifi-http5-log
test-wifi-http5-log: build/tests/xhci-stack5-host$(HOST_EXE) build/tests/http-network-probe-host$(HOST_EXE) build/tests/xhci-http5-bridge-host$(HOST_EXE)
	PYTHONDONTWRITEBYTECODE=1 $(PYTHON) -m unittest discover -s tools -p 'test_wifi_http5_log.py'

.PHONY: test-http-network-dns-fixture
test-core: test-http-network-dns-fixture
test-http-network-dns-fixture: build/tests/http-network-vm-mode-host$(HOST_EXE)
	$<
	PYTHONDONTWRITEBYTECODE=1 $(PYTHON) -m unittest discover -s tools -p 'test_http_network_dns_fixture.py'
build/tests/http-network-vm-mode-host$(HOST_EXE): tools/test_http_network_vm_mode.c kernel/src/http_network_vm.c $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -ffunction-sections -fdata-sections -I kernel/include -I shared/include $< -Wl,--gc-sections -o $@

.PHONY: test-xhci-http5-rx-handoff
test-core: test-xhci-http5-rx-handoff
test-wifi-completion-foundations: test-xhci-http5-rx-handoff
test-xhci-http5-rx-handoff: build/tests/xhci-http5-rx-handoff-host$(HOST_EXE)
	$<
build/tests/xhci-http5-rx-handoff-host$(HOST_EXE): tools/test_xhci_http5_rx_handoff.c kernel/src/drivers/xhci_wifi_http5_rx_handoff.inc kernel/src/net_device.c kernel/src/drivers/mt76_net5.c kernel/src/drivers/mt76_dma5.c $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(HOST_CC) -DSRVROS_MT76_NET5_HOST_TEST -std=c11 -O2 -Wall -Wextra -Werror -ffunction-sections -fdata-sections -I shared/include -I kernel/include $< kernel/src/drivers/mt76_net5.c kernel/src/drivers/mt76_dma5.c -Wl,--gc-sections -o $@

# These fixtures include the controller and its private HTTP owner transitively.
# Keep incremental host builds matched when terminal ownership changes.
build/tests/xhci-cal5-cleanup-host$(HOST_EXE) \
 build/tests/xhci-data5-host$(HOST_EXE) \
 build/tests/xhci-fence5-host$(HOST_EXE) \
 build/tests/xhci-handoff5-host$(HOST_EXE) \
 build/tests/xhci-host$(HOST_EXE) \
 build/tests/xhci-http5-bridge-host$(HOST_EXE) \
 build/tests/xhci-http5-rx-handoff-host$(HOST_EXE) \
 build/tests/xhci-join5-host$(HOST_EXE) \
 build/tests/xhci-nop5-host$(HOST_EXE) \
 build/tests/xhci-peer5-host$(HOST_EXE) \
 build/tests/xhci-power5-host$(HOST_EXE) \
 build/tests/xhci-provider5-host$(HOST_EXE) \
 build/tests/xhci-reuse5-host$(HOST_EXE) \
 build/tests/xhci-rx5-host$(HOST_EXE) \
 build/tests/xhci-stack5-host$(HOST_EXE) \
 build/tests/xhci-stream5-dhcp-host$(HOST_EXE) \
 build/tests/xhci-stream5-host$(HOST_EXE) \
 build/tests/xhci-tx5-host$(HOST_EXE) \
 build/tests/xhci-wpa5-host$(HOST_EXE): kernel/src/drivers/xhci_wifi_http5_rx_handoff.inc kernel/src/drivers/xhci_wifi_http5.inc kernel/src/drivers/xhci_wifi_stack5.inc

.PHONY: test-http-dhcp-log test-http-dhcp-native-log
test-core: test-http-dhcp-log
test-wifi-completion-foundations: test-http-dhcp-log
test-http-dhcp-log:
	PYTHONDONTWRITEBYTECODE=1 $(PYTHON) -m unittest discover -s tools -p 'test_http_dhcp_log.py'
# Optional native provider/CCMP fixture keeps OpenSSL out of portable foundations.
test-http-dhcp-native-log: build/tests/xhci-stack5-host$(HOST_EXE)
	WIFI_DHCP_NATIVE_BINARY=build/tests/xhci-stack5-host$(HOST_EXE) PYTHONDONTWRITEBYTECODE=1 $(PYTHON) -m unittest discover -s tools -p 'test_http_dhcp_log.py'

.PHONY: test-capture-media-integration
test-capture-media-integration: $(LIMINE_PROTOCOL_DIR)/.ready
	$(PYTHON) tools/test_capture_media_integration.py
test-core: test-capture-media-integration

build/tests/desktop-session-host$(HOST_EXE): userspace/deskd/capture_worker.h


# Two fresh native connection lifetimes share one registered adapter.
.PHONY: test-xhci-reconnect5 test-mt76-stack5-peer-generations
test-xhci-reconnect5: build/tests/xhci-stack5-host$(HOST_EXE) test-mt76-stack5-peer-generations
	$< --reconnect-case 0
	$< --reconnect-case 1
	$< --reconnect-case 2
	$< --reconnect-case 3
	$< --reconnect-case 4
	$< --reconnect-case 5
	$< --reconnect-case 6
	$< --reconnect-case 7
	$< --reconnect-case 8
	$< --reconnect-case 9
	$< --reconnect-case 10
	$< --reconnect-case 11
	$< --reconnect-case 12
	$< --reconnect-case 13
	$< --reconnect-case 14
	$< --reconnect-case 15
	$< --reconnect-case 16
	$< --reconnect-case 17
	$< --reconnect-case 18
test-mt76-stack5-peer-generations: build/tests/mt76-stack5-peer-generations-host$(HOST_EXE)
	$<
build/tests/mt76-stack5-peer-generations-host$(HOST_EXE): tools/test_mt76_stack5_peer_generations.c tools/fixtures/mt76-stack5-peer.c tools/fixtures/mt76-stack5-peer.h
	@mkdir -p $(@D)
	$(HOST_CC) $(HOST_OPENSSL_CFLAGS) -std=c11 -O2 -Wall -Wextra -Werror -Itools/fixtures $< tools/fixtures/mt76-stack5-peer.c $(HOST_OPENSSL_LIBS) -o $@
build/kernel/src/drivers/xhci.c.o build/tests/xhci-host$(HOST_EXE) build/tests/xhci-stack5-host$(HOST_EXE): kernel/src/drivers/xhci_wifi_reconnect5.inc

.PHONY: test-wifi-reconnect5-log test-wifi-reconnect5-native-log
test-core: test-wifi-reconnect5-log
test-wifi-completion-foundations: test-wifi-reconnect5-log
test-wifi-reconnect5-log:
	PYTHONDONTWRITEBYTECODE=1 $(PYTHON) -m unittest discover -s tools -p test_wifi_reconnect5_log.py
# Explicit OpenSSL/native composition, kept out of portable foundation inputs.
test-wifi-reconnect5-native-log: build/tests/xhci-stack5-host$(HOST_EXE)
	$< --trace-reconnect > build/tests/xhci-reconnect5-trace.log
	WIFI_RECONNECT5_PARENT="$(WIFI_RECONNECT5_PARENT)" WIFI_RECONNECT5_BINARY=$< WIFI_RECONNECT5_TRACE=build/tests/xhci-reconnect5-trace.log PYTHONDONTWRITEBYTECODE=1 $(PYTHON) -m unittest discover -s tools -p test_wifi_reconnect5_log.py

.PHONY: test-wifi-mcu-bulk-observation
.PHONY: test-mt76-linux-mcu-timing
test-mt76-linux-mcu-timing:
	PYTHONDONTWRITEBYTECODE=1 $(PYTHON) -m unittest discover -s tools -p test_mt76_linux_mcu_timing.py

test-core: test-wifi-mcu-bulk-observation test-xhci-cal5-mcu
test-wifi-completion-foundations: test-wifi-mcu-bulk-observation test-xhci-cal5-mcu
test-wifi-mcu-bulk-observation:
	PYTHONDONTWRITEBYTECODE=1 $(PYTHON) -m unittest discover -s tools -p test_wifi_mcu_bulk_observation.py

.PHONY: test-wifi-mcu-failure-details
.PHONY: test-wifi-mcu-loss-trace
test-core: test-wifi-mcu-loss-trace
test-wifi-completion-foundations: test-wifi-mcu-loss-trace
test-wifi-mcu-loss-trace: build/tests/xhci-cal5-mcu-host$(HOST_EXE)
	WIFI_MCU_LOSS_BINARY=$< PYTHONDONTWRITEBYTECODE=1 $(PYTHON) -m unittest discover -s tools -p test_wifi_mcu_loss_trace.py

test-core: test-wifi-mcu-failure-details
test-wifi-completion-foundations: test-wifi-mcu-failure-details
test-wifi-mcu-failure-details: build/tests/xhci-cal5-mcu-host$(HOST_EXE)
	WIFI_MCU_DETAILS_BINARY=$< PYTHONDONTWRITEBYTECODE=1 $(PYTHON) -m unittest discover -s tools -p test_wifi_mcu_failure_details.py

.PHONY: test-startup-journal
test-core: test-startup-journal
test-startup-journal: build/tests/startup-journal-host$(HOST_EXE)
	./build/tests/startup-journal-host$(HOST_EXE)
	$(PYTHON) -B -m unittest discover -s tools -p 'test_startup_journal.py'
build/tests/startup-journal-host$(HOST_EXE): tools/test_startup_journal.c kernel/src/startup_journal.c kernel/include/srvros/startup_journal.h kernel/src/sha256.c
	@mkdir -p build/tests
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -I kernel/include $< kernel/src/sha256.c -o $@

.PHONY: test-stack5-dhcp-receipts
test-stack5-dhcp-receipts: build/tests/xhci-stack5-host$(HOST_EXE)
	WIFI_DHCP_NATIVE_BINARY=$< PYTHONDONTWRITEBYTECODE=1 $(PYTHON) -m unittest discover -s tools -p test_wifi_stack5_dhcp_log.py
test-core: test-stack5-dhcp-receipts

.PHONY: test-xhci-http-reconnect5
test-core: test-xhci-http-reconnect5
test-xhci-http-reconnect5: build/tests/xhci-http-reconnect5-host$(HOST_EXE)
	$<
	$< --case 1
	$< --case 2
	$< --case 3
	$< --case 4
	$< --case 5
	$< --case 6
	$< --case 7
	$< --case 8
	$< --case 9
	$< --case 10
	$< --case 11
	$< --case 12
	$< --case 13
	$< --case 14
	$< --case 15
	$< --case 16
	$< --case 17
	$< --case 18
	$< --case 19
	$< --case 20
	$< --case 21
	$< --case 22
	$< --case 23
	$< --case 24
	$< --case 25
	$< --case 26
	$< --case 27
	$< --case 28
	$< --case 29
	$< --case 30
	$< --case 31
	$< --case 32
	$< --case 33
	$< --case 34
	$< --case 35
	$< --case 36
	$< --case 37
	$< --case 38
	$< --case 39
	$< --case 40
	$< --case 41
	$< --case 42
	$< --case 43
	$< --case 44
	$< --case 45
	$< --case 46
	$< --case 47
	$< --case 48
	$< --case 49
	$< --case 50
	$< --case 51
	$< --case 52
	$< --case 53
	$< --case 54
	$< --case 55
	$< --case 56
	$< --case 57
	$< --case 58
	$< --case 59
	$< --case 60
	$< --case 61
	$< --case 62
	$< --case 63
	$< --case 64
	$< --case 65
build/tests/xhci-http-reconnect5-host$(HOST_EXE): tools/test_xhci_wifi_http_reconnect.c tools/test_mt76_http_rf_parent.c tools/test_mt76_survey5_parent.c tools/test_mt76_channel_vco5.c userspace/wifihttpprobe/http_exact.c userspace/wifihttpprobe/http_exact.h tools/test_xhci_wifi_stack5.c tools/test_http_native_guard.c kernel/src/http_network_probe.c tools/test_xhci_wifi_stream5.c tools/fixtures/mt76-stream5-dhcp-synthetic.h tools/test_xhci.c kernel/src/drivers/xhci.c kernel/src/drivers/xhci_uvc.inc kernel/src/drivers/usb_uvc.c kernel/src/drivers/xhci_wifi_fence5.inc kernel/src/drivers/xhci_wifi_nop5.inc kernel/src/drivers/xhci_wifi_stream5.inc kernel/include/srvros/mt76_stream5_probe.h $(WIFI_PROVIDER5_SOURCE) $(KERNEL_HEADERS) build/tests/xhci-host$(HOST_EXE) tools/fixtures/mt76-stack5-peer.c tools/fixtures/mt76-stack5-peer.h kernel/src/net.c kernel/src/net_device.c kernel/src/drivers/xhci_wifi_stack5.inc kernel/src/drivers/mt76_stack5_probe.c kernel/include/srvros/mt76_stack5_probe.h
	@mkdir -p $(@D)
	$(HOST_CC) -DSRVROS_MT76_NET5_HOST_TEST -DSRVROS_NET_DEVICE_HOST_TEST -DSRVROS_NET_PREPARED_WORKER_HOST_TEST $(HOST_OPENSSL_CFLAGS) -std=c11 -O2 -Wall -Wextra -Werror -ffunction-sections -fdata-sections -I shared/include -I kernel/include -I $(LIMINE_PROTOCOL_DIR)/include $< tools/test_mt76_http_rf_parent.c kernel/src/drivers/apple_trackpad.c kernel/src/drivers/trackpad_pointer.c kernel/src/drivers/usb_ecm.c kernel/src/drivers/usb_uvc.c kernel/src/drivers/mt76_probe.c kernel/src/drivers/mt76_bringup.c kernel/src/drivers/mt76_firmware.c kernel/src/sha256.c kernel/src/drivers/mt76_mcu.c kernel/src/drivers/mt76_trim5.c kernel/src/drivers/mt76_cvco5.c kernel/src/drivers/mt76_channel_vco5.c kernel/src/drivers/mt76_vco5.c kernel/src/drivers/mt76_dac5.c kernel/src/drivers/mt76_mac_cycle.c kernel/src/drivers/mt76_calibration.c kernel/src/drivers/mt76_poweron_calibration.c kernel/src/drivers/mt76_rx.c kernel/src/drivers/mt76_channel_plan.c kernel/src/drivers/mt76_channel_tune.c kernel/src/drivers/mt76_scan.c kernel/src/drivers/mt76_scan_batch.c kernel/src/drivers/mt76_selection.c kernel/src/wifi_service.c kernel/src/drivers/mt76_discovery.c kernel/src/drivers/mt76_discovery5.c kernel/src/drivers/mt76_rsn.c kernel/src/drivers/mt76_power5.c kernel/src/drivers/mt76_power5_capture.c kernel/src/drivers/mt76_power5_cycle.c kernel/src/drivers/mt76_handoff5.c kernel/src/drivers/mt76_peer5.c kernel/src/drivers/mt76_mgmt5.c kernel/src/drivers/mt76_eapol5.c kernel/src/drivers/mt76_join5.c kernel/src/drivers/mt76_rx_window.c kernel/src/drivers/mt76_radio.c $(WIFI_PROVIDER5_SOURCE) $(filter-out kernel/src/sha256.c kernel/src/drivers/mt76_mgmt5.c kernel/src/drivers/mt76_eapol5.c kernel/src/drivers/mt76_rsn.c,$(WPA5_SOURCES)) kernel/src/wpa2_nonce.c kernel/src/drivers/mt76_stream5_probe.c kernel/src/initramfs.c kernel/src/drivers/mt76_stack5_probe.c kernel/src/net.c kernel/src/net_device.c tools/test_http_native_guard.c tools/fixtures/mt76-stack5-peer.c userspace/wifihttpprobe/http_exact.c -Wl,--gc-sections $(HOST_OPENSSL_LIBS) -o $@
build/kernel/src/drivers/xhci.c.o build/tests/xhci-host$(HOST_EXE) build/tests/xhci-stack5-host$(HOST_EXE) build/tests/xhci-http-reconnect5-host$(HOST_EXE): kernel/src/drivers/xhci_wifi_http_reconnect5.inc kernel/src/drivers/xhci_wifi_desktop5.inc

.PHONY: test-wifi-http-reconnect5-log
test-core: test-wifi-http-reconnect5-log
test-wifi-http-reconnect5-log: build/tests/xhci-http-reconnect5-host$(HOST_EXE)
	$< --trace > build/tests/xhci-http-reconnect5-trace.log
	WIFI_HTTP_RECONNECT5_TRACE=build/tests/xhci-http-reconnect5-trace.log WIFI_HTTP_RECONNECT5_BINARY=$< PYTHONDONTWRITEBYTECODE=1 $(PYTHON) -m unittest discover -s tools -p test_wifi_http_reconnect5_log.py
	WIFI_AUTH_RADIO5_BINARY=$< PYTHONDONTWRITEBYTECODE=1 $(PYTHON) -m unittest discover -s tools -p test_wifi_auth_radio5_log.py

.PHONY: test-http-reconnect-collection
test-core: test-http-reconnect-collection
test-http-reconnect-collection:
	PYTHONDONTWRITEBYTECODE=1 $(PYTHON) -m unittest discover -s tools -p test_http_reconnect_collection.py

.PHONY: test-exfat-nofat
test-core: test-exfat-nofat
test-exfat-nofat: build/tests/exfat-nofat-host$(HOST_EXE)
	build/tests/exfat-nofat-host$(HOST_EXE)
	CC="$(HOST_CC)" $(PYTHON) tools/test_populated_save.py --compare-nofat --output build/review/exfat-nofat-save
	CC="$(HOST_CC)" $(PYTHON) tools/test_contiguous_append.py --compare-nofat --output build/review/exfat-nofat-append
build/tests/exfat-nofat-host$(HOST_EXE): tools/test_exfat_nofat.c kernel/src/fs/exfat.c kernel/src/fs/sidecar_audit.inc kernel/src/fs/exfat_stream.inc $(KERNEL_HEADERS)
	mkdir -p build/tests
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -ffunction-sections -fdata-sections -I shared/include -I kernel/include $< -Wl,--gc-sections -o $@

.PHONY: test-exfat-stream-allocation
test-core: test-exfat-stream-allocation
test-exfat-stream-allocation:
	CC="$(HOST_CC)" $(PYTHON) tools/test_exfat_stream_allocation.py

.PHONY: test-exfat-fat-window test-exfat-io-stack
test-core: test-exfat-fat-window test-exfat-io-stack
test-exfat-fat-window: build/tests/exfat-fat-window-host$(HOST_EXE)
	build/tests/exfat-fat-window-host$(HOST_EXE)
build/tests/exfat-fat-window-host$(HOST_EXE): tools/test_exfat_fat_window.c kernel/src/fs/exfat.c kernel/src/fs/sidecar_audit.inc kernel/src/fs/exfat_stream.inc $(KERNEL_HEADERS)
	mkdir -p build/tests
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -ffunction-sections -fdata-sections -I shared/include -I kernel/include $< -Wl,--gc-sections -o $@
test-exfat-io-stack:
	CC="$(HOST_CC)" $(PYTHON) tools/test_exfat_io_stack.py

# Isolated real workspace/exFAT/VFS/BOT comparison on disposable regular media.
.PHONY: test-storage-compare
test-storage-compare: build/tests/workspace-compare-host$(HOST_EXE) build/tests/workspace-compare-legacy$(HOST_EXE) build/tests/storage-role-wire$(HOST_EXE) build/tests/exfat-driver$(HOST_EXE)
	build/tests/storage-role-wire$(HOST_EXE)
	$(PYTHON) tools/test_storage_compare.py
build/tests/workspace-compare-host$(HOST_EXE) build/tests/workspace-compare-legacy$(HOST_EXE): tools/workspace_compare_host.c tools/storage_compare_host.h kernel/src/storage_compare.inc kernel/src/workspace.c kernel/src/block.c kernel/src/block_claim.c kernel/src/drivers/usb_storage.c kernel/src/fs/exfat.c $(FS_CORE) $(FS_HEADERS) kernel/src/fs/sidecar_audit.inc kernel/src/fs/exfat_stream.inc kernel/src/vfs.c $(KERNEL_HEADERS)
	mkdir -p build/tests
	$(HOST_CC) $(if $(findstring legacy,$@),-DSRVROS_EXFAT_LEGACY_ROLE_MODEL,) -D_POSIX_C_SOURCE=200809L -DSRVROS_WORKSPACE_HOST_TEST -DSRVROS_STORAGE_COMPARE_HOST_TEST -DSRVROS_EXFAT_HOST_TEST -DSRVROS_USB_STORAGE_HOST_TEST -DSRVROS_BLOCK_HOST_TEST -DSRVROS_BLOCK_CLAIM_HOST_TEST -include tools/storage_compare_host.h -std=c11 -O2 -Wall -Wextra -Werror -ffunction-sections -fdata-sections -I shared/include -I kernel/include tools/workspace_compare_host.c kernel/src/workspace.c kernel/src/block.c kernel/src/block_claim.c kernel/src/fs/exfat.c $(FS_CORE) kernel/src/drivers/usb_storage.c kernel/src/vfs.c -Wl,--gc-sections -o $@
test-core: test-storage-compare

.PHONY: test-exfat-sidecar-remount
test-core: test-exfat-sidecar-remount
test-exfat-sidecar-remount: build/tests/exfat-sidecar-remount$(HOST_EXE) build/tests/exfat-sidecar-legacy-order$(HOST_EXE) build/tests/exfat-driver$(HOST_EXE)
	$(PYTHON) tools/test_exfat_sidecar_remount.py --driver build/tests/exfat-sidecar-remount$(HOST_EXE) --baseline build/tests/exfat-sidecar-legacy-order$(HOST_EXE)
build/tests/exfat-sidecar-remount$(HOST_EXE) build/tests/exfat-sidecar-legacy-order$(HOST_EXE): tools/test_exfat_sidecar_remount.c tools/exfat_host_driver.c kernel/src/fs/exfat.c $(FS_CORE) $(FS_HEADERS) kernel/src/fs/sidecar_audit.inc kernel/src/fs/exfat_stream.inc kernel/src/vfs.c kernel/src/autotest_storage.c $(KERNEL_HEADERS)
	mkdir -p build/tests
	$(HOST_CC) $(if $(findstring legacy-order,$@),-DSRVROS_EXFAT_SIDECAR_ORDER_OFF,) -DSRVROS_EXFAT_HOST_TEST -std=c11 -O2 -Wall -Wextra -Werror -ffunction-sections -fdata-sections -I shared/include -I kernel/include $< kernel/src/fs/exfat.c $(FS_CORE) kernel/src/vfs.c kernel/src/autotest_storage.c -Wl,--gc-sections -o $@

build/tests/storage-role-wire$(HOST_EXE): tools/test_storage_role_wire.c kernel/src/storage_compare.inc kernel/src/workspace.c $(KERNEL_HEADERS)
	mkdir -p build/tests
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -ffunction-sections -fdata-sections -I shared/include -I kernel/include $< -Wl,--gc-sections -o $@

.PHONY: test-wifi-first-auth5-log
test-core: test-wifi-first-auth5-log
test-wifi-first-auth5-log: build/tests/xhci-join5-host$(HOST_EXE)
	PYTHONDONTWRITEBYTECODE=1 $(PYTHON) -m unittest discover -s tools -p test_wifi_first_auth5_log.py

.PHONY: test-wifi-encrypted5-log
test-core: test-wifi-encrypted5-log
test-wifi-encrypted5-log: build/tests/xhci-http-reconnect5-host$(HOST_EXE)
	PYTHONDONTWRITEBYTECODE=1 $(PYTHON) -m unittest discover -s tools -p test_wifi_encrypted5_log.py

# Sidecar update comparison keeps the original full-scan build as a host control.
build/tests/workspace-compare-directory-old$(HOST_EXE): tools/workspace_compare_host.c tools/storage_compare_host.h kernel/src/storage_compare.inc kernel/src/workspace.c kernel/src/block.c kernel/src/block_claim.c kernel/src/drivers/usb_storage.c kernel/src/fs/exfat.c $(FS_CORE) $(FS_HEADERS) kernel/src/fs/sidecar_audit.inc kernel/src/fs/exfat_stream.inc kernel/src/vfs.c $(KERNEL_HEADERS)
	mkdir -p build/tests
	$(HOST_CC) -DSRVROS_EXFAT_SIDECAR_DIRECTORY_OFF -D_POSIX_C_SOURCE=200809L -DSRVROS_WORKSPACE_HOST_TEST -DSRVROS_STORAGE_COMPARE_HOST_TEST -DSRVROS_EXFAT_HOST_TEST -DSRVROS_USB_STORAGE_HOST_TEST -DSRVROS_BLOCK_HOST_TEST -DSRVROS_BLOCK_CLAIM_HOST_TEST -include tools/storage_compare_host.h -std=c11 -O2 -Wall -Wextra -Werror -ffunction-sections -fdata-sections -I shared/include -I kernel/include tools/workspace_compare_host.c kernel/src/workspace.c kernel/src/block.c kernel/src/block_claim.c kernel/src/fs/exfat.c $(FS_CORE) kernel/src/drivers/usb_storage.c kernel/src/vfs.c -Wl,--gc-sections -o $@

.PHONY: test-sidecar-cost
test-core: test-sidecar-cost
test-sidecar-cost: build/tests/workspace-compare-host$(HOST_EXE) build/tests/workspace-compare-directory-old$(HOST_EXE) build/tests/exfat-driver$(HOST_EXE)
	$(PYTHON) tools/test_sidecar_cost.py

.PHONY: test-sidecar-directory-faults
test-core: test-sidecar-directory-faults
test-sidecar-directory-faults:
	$(PYTHON) tools/test_exfat_metadata_tail.py --directory-only --output build/review/sidecar-directory-faults

.PHONY: test-wifi-connection-handoff5-log
test-core: test-wifi-connection-handoff5-log
test-wifi-connection-handoff5-log:
	PYTHONDONTWRITEBYTECODE=1 $(PYTHON) -m unittest discover -s tools -p test_wifi_connection_handoff5_log.py

.PHONY: test-process-private-lifecycle
test-core: test-process-private-lifecycle
test-process-private-lifecycle: build/tests/process-private-lifecycle-host$(HOST_EXE)
	build/tests/process-private-lifecycle-host$(HOST_EXE)
build/tests/process-private-lifecycle-host$(HOST_EXE): tools/test_process_private_lifecycle.c kernel/src/process.c $(KERNEL_HEADERS) $(LIMINE_PROTOCOL_DIR)/.ready
	mkdir -p build/tests
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -ffunction-sections -fdata-sections -I shared/include -I kernel/include -I build/limine-protocol/include $< -Wl,--gc-sections -o $@

.PHONY: test-process-private-spawn
test-core: test-process-private-spawn
test-process-private-spawn: build/tests/process-private-spawn-host$(HOST_EXE)
	$<
build/tests/process-private-spawn-host$(HOST_EXE): tools/test_process_private_spawn.c kernel/src/process.c kernel/src/arch/x86_64/process_context.S $(KERNEL_HEADERS) $(LIMINE_PROTOCOL_DIR)/.ready
	mkdir -p build/tests
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -ffunction-sections -fdata-sections -I shared/include -I kernel/include -I build/limine-protocol/include $< kernel/src/arch/x86_64/process_context.S -Wl,--gc-sections -o $@

.PHONY: test-exfat-memory-view
test-core: test-exfat-memory-view
test-exfat-memory-view: build/tests/exfat-memory-view-host$(HOST_EXE)
	$<
build/tests/exfat-memory-view-host$(HOST_EXE): tools/test_exfat_memory_view.c kernel/src/fs/exfat.c $(KERNEL_HEADERS)
	mkdir -p build/tests
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -ffunction-sections -fdata-sections -I shared/include -I kernel/include $< -Wl,--gc-sections -o $@

.PHONY: test-packet-observation test-wifi-packet5-log
test-core: test-packet-observation test-wifi-packet5-log
test-packet-observation: build/tests/packet-observation-host$(HOST_EXE)
	$<
build/tests/packet-observation-host$(HOST_EXE): tools/test_packet_observation.c kernel/include/srvros/packet_observation.h
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -I kernel/include $< -o $@
test-wifi-packet5-log: build/tests/xhci-http-reconnect5-host$(HOST_EXE)
	PYTHONDONTWRITEBYTECODE=1 $(PYTHON) -m unittest discover -s tools -p test_wifi_packet5_log.py
.PHONY: test-launch-gate-trace
test-core: test-launch-gate-trace
test-launch-gate-trace: $(LIMINE_PROTOCOL_DIR)/.ready
	SRVROS_LIMINE_INCLUDE="$(LIMINE_PROTOCOL_DIR)/include" CC="$(HOST_CC)" $(PYTHON) tools/test_launch_gate_trace.py

.PHONY: test-desk-launch-owner
test-desk-launch-owner: build/tests/desk-launch-owner-host$(HOST_EXE)
	$<
build/tests/desk-launch-owner-host$(HOST_EXE): tools/test_desk_launch_owner.c userspace/lib/include/srvros/desk_launch_owner.h $(USER_SYSROOT_HEADERS)
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -I shared/include -idirafter userspace/lib/include $< -o $@
test-core test-desktop: test-desk-launch-owner
build/tests/desktop-session-host$(HOST_EXE) $(DESKD_OBJ) $(DESKCLIENT_OBJ): userspace/lib/include/srvros/desk_launch_owner.h

.PHONY: test-net-empty-snapshot
test-core: test-net-empty-snapshot
test-net-empty-snapshot: build/tests/net-empty-snapshot-host$(HOST_EXE)
	$<
build/tests/net-empty-snapshot-host$(HOST_EXE): tools/test_net_empty_snapshot.c kernel/src/net.c kernel/src/net_device.c $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -ffunction-sections -fdata-sections -I shared/include -I kernel/include $< -Wl,--gc-sections -o $@

.PHONY: test-dhcp-identity5 test-wifi-dhcp-identity5-log
test-core: test-dhcp-identity5 test-wifi-dhcp-identity5-log
test-dhcp-identity5: build/tests/dhcp-identity5-host$(HOST_EXE)
	$<
build/tests/dhcp-identity5-host$(HOST_EXE): tools/test_dhcp_identity5.c kernel/include/srvros/dhcp_identity5.h kernel/include/srvros/packet_observation.h
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -I kernel/include $< -o $@
test-wifi-dhcp-identity5-log: build/tests/xhci-http-reconnect5-host$(HOST_EXE)
	PYTHONDONTWRITEBYTECODE=1 $(PYTHON) -m unittest discover -s tools -p test_wifi_dhcp_identity5_log.py
.PHONY: test-control-timing
test-core test-desktop: test-control-timing
test-control-timing: build/tests/desktop-session-host$(HOST_EXE)
	$(PYTHON) tools/test_control_timing.py
build/tests/desktop-session-host$(HOST_EXE) $(DESKD_OBJ): userspace/deskd/control_timing.h

.PHONY: test-dhcp-radio5 test-wifi-dhcp-radio5-log
test-core: test-dhcp-radio5 test-wifi-dhcp-radio5-log
test-dhcp-radio5: build/tests/dhcp-radio5-host$(HOST_EXE)
	$<
build/tests/dhcp-radio5-host$(HOST_EXE): tools/test_dhcp_radio5.c kernel/include/srvros/dhcp_radio5.h kernel/include/srvros/packet_observation.h
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -I kernel/include $< -o $@
test-wifi-dhcp-radio5-log: build/tests/xhci-http-reconnect5-host$(HOST_EXE)
	PYTHONDONTWRITEBYTECODE=1 $(PYTHON) -m unittest discover -s tools -p test_wifi_dhcp_radio5_log.py

.PHONY: test-wifi-handshake5-log
test-core: test-wifi-handshake5-log
test-wifi-handshake5-log: build/tests/xhci-http-reconnect5-host$(HOST_EXE)
	PYTHONDONTWRITEBYTECODE=1 WIFI_HANDSHAKE5_BINARY=$< $(PYTHON) -m unittest discover -s tools -p test_wifi_handshake5_log.py

.PHONY: test-directory-dispatch
test-core: test-directory-dispatch
test-directory-dispatch:
	CC="$(HOST_CC)" $(PYTHON) tools/test_directory_dispatch.py --output build/tests/directory-dispatch

# Disposable bounded GNU grep probe, never staged in the normal image.
build/userspace/test_grep_probe.elf: tools/test_grep_probe.c $(USER_CRT0_OBJ) $(USER_LIB_OBJ) $(ZIG) userspace/app.ld
	mkdir -p build/userspace/grep-probe
	$(CC) $(USER_CFLAGS) -c $< -o build/userspace/grep-probe/probe.o
	$(LD) $(USER_APP_LDFLAGS) $(USER_CRT0_OBJ) build/userspace/grep-probe/probe.o $(USER_LIB_OBJ) -o $@

# Disposable sha256sum probe, never staged in the normal image.
build/userspace/test_sha256sum_probe.elf: tools/test_sha256sum_probe.c $(USER_CRT0_OBJ) $(USER_LIB_OBJ) $(ZIG) userspace/app.ld
	mkdir -p build/userspace/sha256sum-probe
	$(CC) $(USER_CFLAGS) -c $< -o build/userspace/sha256sum-probe/probe.o
	$(LD) $(USER_APP_LDFLAGS) $(USER_CRT0_OBJ) build/userspace/sha256sum-probe/probe.o $(USER_LIB_OBJ) -o $@

# RTL8188CUS passive receive shares the native xHCI test translation unit.
build/kernel/src/drivers/xhci.c.o build/tests/xhci-host$(HOST_EXE): kernel/src/drivers/xhci_rtl8188cu_passive.inc kernel/src/drivers/xhci_rtl8188cu_wpa.inc

build/tests/xhci-host$(HOST_EXE) build/tests/xhci-stack5-host$(HOST_EXE): kernel/src/drivers/xhci_rtl8188cu_ip.inc
build/kernel/src/drivers/xhci.c.o build/tests/xhci-stack5-host$(HOST_EXE): kernel/src/drivers/xhci_rtl8188cu_desktop.inc

build/kernel/src/drivers/xhci.c.o build/tests/xhci-host$(HOST_EXE) build/tests/xhci-stack5-host$(HOST_EXE): kernel/src/drivers/xhci_rtl8822bu_firmware.inc kernel/src/drivers/xhci_rtl8822bu_phy.inc kernel/src/drivers/xhci_rtl8822bu_rx.inc kernel/src/drivers/xhci_rtl8822bu_station.inc
build/tests/xhci-host$(HOST_EXE) build/tests/xhci-stack5-host$(HOST_EXE): tools/test_xhci_rtl8822bu_firmware.inc
build/kernel/src/drivers/xhci.c.o build/tests/xhci-host$(HOST_EXE) build/tests/xhci-stack5-host$(HOST_EXE): kernel/src/drivers/xhci_rtl8822bu_ip.inc kernel/src/drivers/xhci_rtl8822bu_desktop.inc

# Disposable Lua stream-error probe, outside the normal image.
build/userspace/test_earlier_lua_io.elf: tools/test_earlier_lua_io.c $(USER_CRT0_OBJ) $(USER_LIB_OBJ) $(ZIG) userspace/app.ld
	mkdir -p build/userspace/earlier-cli-probe
	$(CC) $(USER_CFLAGS) -c $< -o build/userspace/earlier-cli-probe/lua-io.o
	$(LD) $(USER_APP_LDFLAGS) $(USER_CRT0_OBJ) build/userspace/earlier-cli-probe/lua-io.o $(USER_LIB_OBJ) -o $@

# Native comparator and disposable probe for the bounded libmagic profile.
build/tests/file-magic-reference$(HOST_EXE): tools/file_magic_reference.c $(FILE_MAGIC_DB)
	mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -I $(FILE_MAGIC_SRC) $< $(FILE_MAGIC_SRC)/.libs/libmagic.a -lm -o $@

# The disposable file classifier probe is separate from the shipped image.
build/userspace/test_file_magic_probe.elf: tools/test_file_magic_probe.c $(USER_CRT0_OBJ) $(USER_LIB_OBJ) $(ZIG) userspace/app.ld
	mkdir -p build/userspace/file-magic-probe
	$(CC) $(USER_CFLAGS) -c $< -o build/userspace/file-magic-probe/probe.o
	$(LD) $(USER_APP_LDFLAGS) $(USER_CRT0_OBJ) build/userspace/file-magic-probe/probe.o $(USER_LIB_OBJ) -o $@

# The gsort probe runs only in disposable qualification images.
build/userspace/test_gsort_probe.elf: tools/test_gsort_probe.c $(USER_CRT0_OBJ) $(USER_LIB_OBJ) $(ZIG) userspace/app.ld
	mkdir -p $(@D)/gsort-probe
	$(CC) $(USER_CFLAGS) -c $< -o $(@D)/gsort-probe/probe.o
	$(LD) $(USER_APP_LDFLAGS) $(USER_CRT0_OBJ) $(@D)/gsort-probe/probe.o $(USER_LIB_OBJ) -o $@

build/userspace/test_gsed_probe.elf: tools/test_gsed_probe.c $(USER_CRT0_OBJ) $(USER_LIB_OBJ) $(ZIG) userspace/app.ld
	mkdir -p $(@D)/gsed-probe
	$(CC) $(USER_CFLAGS) -c $< -o $(@D)/gsed-probe/probe.o
	$(LD) $(USER_APP_LDFLAGS) $(USER_CRT0_OBJ) $(@D)/gsed-probe/probe.o $(USER_LIB_OBJ) -o $@

.PHONY: test-intel-dma
test-core: test-intel-dma
test-intel-dma: build/tests/intel-dma$(HOST_EXE) build/tests/intel-display-probe$(HOST_EXE)
	build/tests/intel-dma$(HOST_EXE)
	$(PYTHON) -m unittest discover -s tools -p test_intel_dma_observe.py
build/tests/intel-dma$(HOST_EXE): tools/test_intel_dma_observe.c kernel/src/drivers/intel_dma_observe.c kernel/include/srvros/intel_dma_observe.h
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -I kernel/include tools/test_intel_dma_observe.c kernel/src/drivers/intel_dma_observe.c -o $@

.PHONY: test-intel-peer-dma-tables test-intel-peer-dma-control test-intel-peer-dma-q35 test-intel-peer-pci-hold
test-core: test-intel-peer-dma-tables test-intel-peer-dma-control test-intel-peer-pci-hold
test-intel-peer-dma-tables: build/tests/intel-peer-dma-tables$(HOST_EXE) build/tests/intel-peer-fenced$(HOST_EXE) build/tests/intel-peer-surface$(HOST_EXE) build/tests/intel-peer-proxy$(HOST_EXE) build/tests/intel-peer-mailbox$(HOST_EXE) build/tests/intel-peer-isolate$(HOST_EXE) build/tests/intel-peer-memory$(HOST_EXE) build/tests/intel-peer-route$(HOST_EXE) build/tests/intel-peer-plan$(HOST_EXE) build/tests/intel-bdw-frame-owner$(HOST_EXE) build/tests/intel-peer-watch$(HOST_EXE) build/tests/intel-peer-order$(HOST_EXE)
	$<
	build/tests/intel-peer-fenced$(HOST_EXE)
	build/tests/intel-peer-surface$(HOST_EXE)
	build/tests/intel-peer-proxy$(HOST_EXE)
	build/tests/intel-peer-mailbox$(HOST_EXE)
	build/tests/intel-peer-isolate$(HOST_EXE)
	build/tests/intel-peer-memory$(HOST_EXE)
	build/tests/intel-peer-route$(HOST_EXE)
	build/tests/intel-peer-plan$(HOST_EXE)
	build/tests/intel-bdw-frame-owner$(HOST_EXE)
	build/tests/intel-peer-watch$(HOST_EXE)
	build/tests/intel-peer-order$(HOST_EXE)
	build/tests/intel-peer-rcs$(HOST_EXE)
test-intel-peer-dma-tables: build/tests/intel-peer-rcs$(HOST_EXE)
build/tests/intel-peer-rcs$(HOST_EXE): tools/test_intel_peer_rcs.c kernel/src/drivers/intel_peer_rcs.inc kernel/diagnostics/intel_bdw_vm.c kernel/diagnostics/intel_bdw_bcs_context.c kernel/diagnostics/intel_bdw_render.c kernel/diagnostics/intel_bdw_bcs_flush.c kernel/diagnostics/intel_bdw_ggtt.c kernel/src/scanout_space.c $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -UNDEBUG -Wall -Wextra -Werror -ffunction-sections -Wl,--gc-sections -I kernel/include -I shared/include $(filter %.c,$^) -o $@
build/tests/intel-peer-order$(HOST_EXE): tools/test_intel_peer_order.c kernel/src/drivers/intel_peer_order.inc kernel/include/srvros/intel_peer_pci_hold.h
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -UNDEBUG -Wall -Wextra -Werror -I kernel/include $< -o $@
build/tests/intel-peer-watch$(HOST_EXE): tools/test_intel_peer_watch.c kernel/src/drivers/intel_peer_watch.inc kernel/include/srvros/intel_bdw_frame_owner.h
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -UNDEBUG -Wall -Wextra -Werror -I kernel/include $< -o $@
build/tests/intel-bdw-frame-owner$(HOST_EXE): tools/test_intel_bdw_frame_owner.c kernel/include/srvros/intel_bdw_frame_owner.h
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -UNDEBUG -Wall -Wextra -Werror -I kernel/include $< -o $@
build/tests/intel-peer-route$(HOST_EXE): tools/test_intel_peer_route.c kernel/src/drivers/intel_peer_route.inc kernel/diagnostics/intel_bdw_ggtt.c $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -UNDEBUG -Wall -Wextra -Werror -ffunction-sections -fdata-sections -I kernel/include $< kernel/diagnostics/intel_bdw_ggtt.c -Wl,--gc-sections -o $@
build/tests/intel-peer-plan$(HOST_EXE): tools/test_intel_peer_plan.c kernel/src/drivers/intel_peer_plan.inc kernel/diagnostics/intel_bdw_ggtt.c $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -UNDEBUG -Wall -Wextra -Werror -ffunction-sections -fdata-sections -I kernel/include $< kernel/diagnostics/intel_bdw_ggtt.c -Wl,--gc-sections -o $@
build/tests/intel-peer-memory$(HOST_EXE): tools/test_intel_peer_memory.c kernel/src/drivers/intel_peer_memory.inc $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -UNDEBUG -Wall -Wextra -Werror -I kernel/include $< -o $@
build/tests/intel-peer-isolate$(HOST_EXE): tools/test_intel_peer_isolate.c kernel/src/drivers/intel_peer_isolate.inc $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -UNDEBUG -Wall -Wextra -Werror -I kernel/include $< -o $@
build/tests/intel-peer-mailbox$(HOST_EXE): tools/test_intel_peer_mailbox.c kernel/src/drivers/intel_peer_mailbox.inc kernel/src/drivers/intel_peer_conflict.inc $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -UNDEBUG -Wall -Wextra -Werror -I kernel/include $< -o $@
build/tests/intel-peer-proxy$(HOST_EXE): tools/test_intel_peer_proxy.c kernel/src/drivers/intel_peer_proxy.inc $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -UNDEBUG -Wall -Wextra -Werror -I kernel/include $< -o $@
build/tests/intel-peer-surface$(HOST_EXE): tools/test_intel_peer_surface.c kernel/src/drivers/intel_peer_surface.inc $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -UNDEBUG -Wall -Wextra -Werror -I kernel/include $< -o $@
build/tests/intel-peer-fenced$(HOST_EXE): tools/test_intel_peer_fenced.c kernel/src/drivers/intel_peer_fenced.inc $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -UNDEBUG -Wall -Wextra -Werror -I kernel/include $< -o $@
build/tests/intel-peer-dma-tables$(HOST_EXE): tools/test_intel_peer_dma_tables.c kernel/diagnostics/intel_peer_dma_tables.c kernel/include/srvros/intel_peer_dma_tables.h kernel/include/srvros/intel_bdw_render.h kernel/include/srvros/intel_dma_observe.h kernel/include/srvros/air_gpu_boot.h
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -UNDEBUG -Wall -Wextra -Werror -I kernel/include $(filter %.c,$^) -o $@
test-intel-peer-dma-control: build/tests/intel-peer-dma-control$(HOST_EXE)
	$<
build/tests/intel-peer-dma-control$(HOST_EXE): tools/test_intel_peer_dma_control.c kernel/diagnostics/intel_peer_dma_control.c kernel/include/srvros/intel_peer_dma_control.h kernel/include/srvros/intel_dma_observe.h
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -UNDEBUG -Wall -Wextra -Werror -I kernel/include $(filter %.c,$^) -o $@
test-intel-peer-dma-q35: build/tests/intel-peer-dma-tables$(HOST_EXE) build/tests/intel-peer-dma-control$(HOST_EXE)
	$(PYTHON) tools/test_intel_peer_dma_q35.py $^
test-intel-peer-pci-hold: build/tests/intel-peer-pci-hold$(HOST_EXE)
	$<
build/tests/intel-peer-pci-hold$(HOST_EXE): tools/test_intel_peer_pci_hold.c kernel/src/drivers/intel_air71_peers.inc kernel/diagnostics/intel_peer_pci_hold.c kernel/include/srvros/intel_peer_pci_hold.h tools/intel_air_pci_fixture.inc
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -UNDEBUG -Wall -Wextra -Werror -I kernel/include $(filter %.c,$^) -o $@


.PHONY: test-scanout-publish
test-core: test-scanout-publish
test-scanout-publish: build/tests/scanout-publish$(HOST_EXE)
	$<
build/tests/scanout-publish$(HOST_EXE): tools/test_scanout_publish.c kernel/src/scanout_publish.c kernel/src/scanout_space.c kernel/include/srvros/scanout_publish.h kernel/include/srvros/scanout_space.h
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -I kernel/include tools/test_scanout_publish.c kernel/src/scanout_publish.c kernel/src/scanout_space.c -o $@

.PHONY: test-x86-cache
test-core: test-x86-cache
test-x86-cache: build/tests/x86-cache$(HOST_EXE)
build/tests/x86-cache$(HOST_EXE): tools/test_x86_cache.c kernel/src/x86_cache.c kernel/include/srvros/x86_cache.h
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -I kernel/include tools/test_x86_cache.c kernel/src/x86_cache.c -o $@
test-x86-cache: build/tests/intel-cache-probe$(HOST_EXE) build/tests/intel-display-probe$(HOST_EXE)
	build/tests/x86-cache$(HOST_EXE)
	$(PYTHON) -m unittest discover -s tools -p test_intel_cache.py
build/tests/intel-cache-probe$(HOST_EXE): tools/test_intel_cache_probe.c kernel/src/drivers/intel_cache_probe.c kernel/src/x86_cache.c kernel/include/srvros/x86_cache.h kernel/include/srvros/intel_scanout_trial.h
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -DSRVROS_CACHE_PROBE_HOST_TEST -I kernel/include tools/test_intel_cache_probe.c kernel/src/drivers/intel_cache_probe.c kernel/src/x86_cache.c -o $@


.PHONY: test-intel-window
test-core: test-intel-window
test-intel-window: build/tests/intel-window$(HOST_EXE) build/tests/intel-display-probe$(HOST_EXE) build/tests/intel-cache-probe$(HOST_EXE)
	build/tests/intel-window$(HOST_EXE)
	$(PYTHON) -m unittest discover -s tools -p test_intel_ggtt_window.py
build/tests/intel-window$(HOST_EXE): tools/test_intel_ggtt_window.c kernel/src/drivers/intel_ggtt_window.c kernel/include/srvros/intel_ggtt_window.h
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -I kernel/include tools/test_intel_ggtt_window.c kernel/src/drivers/intel_ggtt_window.c -o $@

.PHONY: test-intel-boot-claim
test-core: test-intel-boot-claim
test-intel-boot-claim: build/tests/intel-boot-claim$(HOST_EXE)
	$<
build/tests/intel-boot-claim$(HOST_EXE): tools/test_intel_boot_claim.c kernel/src/intel_boot_claim.c kernel/src/drivers/intel_gfx.c $(KERNEL_HEADERS) $(LIMINE_PROTOCOL_DIR)/.ready
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -I shared/include -I kernel/include -I $(LIMINE_PROTOCOL_DIR)/include $< -o $@

.PHONY: test-console-recovery
test-core: test-console-recovery
test-console-recovery: build/tests/console-recovery$(HOST_EXE)
	$<
build/tests/console-recovery$(HOST_EXE): tools/test_console_recovery.c userspace/guifail/guifail.c $(USER_SYSROOT_HEADERS)
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -ffreestanding -O2 -Wall -Wextra -Werror -ffunction-sections -fdata-sections -I shared/include -I userspace/lib/include $< -Wl,--gc-sections -o $@

.PHONY: test-scanout-handoff
test-core: test-scanout-handoff
test-scanout-handoff: build/tests/scanout-handoff$(HOST_EXE) build/tests/scanout-handoff-lifetime$(HOST_EXE)
	$<
	$(PYTHON) -m unittest discover -s tools -p test_scanout_handoff_lifetime.py
build/tests/scanout-handoff$(HOST_EXE): tools/test_scanout_handoff.c kernel/src/scanout_handoff.c kernel/src/scanout_space.c kernel/src/display_access.c $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -I kernel/include tools/test_scanout_handoff.c kernel/src/scanout_handoff.c kernel/src/scanout_space.c kernel/src/display_access.c -o $@
build/tests/scanout-handoff-lifetime$(HOST_EXE): tools/test_scanout_handoff_lifetime.c kernel/src/scanout_handoff.c kernel/src/scanout_space.c kernel/src/display_access.c $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -I kernel/include $< kernel/src/scanout_handoff.c kernel/src/scanout_space.c kernel/src/display_access.c -o $@

.PHONY: test-intel-handoff
test-core: test-intel-handoff
test-intel-handoff: build/tests/intel-handoff-probe$(HOST_EXE) test-scanout-handoff
	$(PYTHON) -m unittest discover -s tools -p test_intel_handoff.py
	$< 0
	$< 1
	$< 2
	$< 3
	$< 4
	$< 5
build/tests/intel-handoff-probe$(HOST_EXE): tools/test_intel_handoff_probe.c kernel/src/drivers/intel_handoff_probe.c kernel/src/display_access.c kernel/src/scanout_handoff.c kernel/src/scanout_space.c $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -I kernel/include tools/test_intel_handoff_probe.c kernel/src/drivers/intel_handoff_probe.c kernel/src/display_access.c kernel/src/scanout_handoff.c kernel/src/scanout_space.c -o $@

.PHONY: test-intel-gt-access
test-core: test-intel-gt-access
test-intel-gt-access: build/tests/intel-gt-access$(HOST_EXE)
	$<
build/tests/intel-gt-access$(HOST_EXE): tools/test_intel_gt_access.c kernel/src/drivers/intel_gt_access.c kernel/src/display_access.c $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -I kernel/include tools/test_intel_gt_access.c kernel/src/drivers/intel_gt_access.c -o $@

.PHONY: test-intel-gt-preflight
test-core: test-intel-gt-preflight
test-intel-gt-preflight: build/tests/intel-gt-preflight$(HOST_EXE) build/tests/intel-display-probe$(HOST_EXE) build/tests/intel-cache-probe$(HOST_EXE) build/tests/intel-handoff-probe$(HOST_EXE)
	$<
	$(PYTHON) -m unittest discover -s tools -p test_intel_gt_preflight.py
build/tests/intel-gt-preflight$(HOST_EXE): tools/test_intel_gt_preflight.c kernel/src/drivers/intel_gt_preflight.c kernel/src/drivers/intel_gt_firmware.c $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -I kernel/include tools/test_intel_gt_preflight.c kernel/src/drivers/intel_gt_preflight.c kernel/src/drivers/intel_gt_firmware.c -o $@


.PHONY: test-intel-gt-firmware
test-core: test-intel-gt-firmware
test-intel-gt-firmware: build/tests/intel-gt-firmware$(HOST_EXE) build/tests/intel-display-probe$(HOST_EXE) build/tests/intel-cache-probe$(HOST_EXE) build/tests/intel-handoff-probe$(HOST_EXE)
	$<
	$(PYTHON) -m unittest discover -s tools -p test_intel_gt_firmware.py
build/tests/intel-gt-firmware$(HOST_EXE): tools/test_intel_gt_firmware.c kernel/src/drivers/intel_gt_firmware.c $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -I kernel/include $< kernel/src/drivers/intel_gt_firmware.c -o $@


# Write-capable GT code is linked only into this matched, opt-in CPU0 diagnostic.
INTEL_WAKE_BASE := $(filter-out build/kernel/src/drivers/intel_display_probe.c.o build/kernel/src/limine_requests.c.o,$(KERNEL_OBJ))
build/intel-wake/probe.o: kernel/src/drivers/intel_display_probe.c kernel/src/drivers/intel_gt_wake.inc $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -DSRVROS_AIR71_WAKE -DSRVROS_INTEL_WAKE_TRIAL -c $< -o $@
build/intel-wake/requests.o: kernel/src/limine_requests.c $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -DSRVROS_INTEL_WAKE_TRIAL -c $< -o $@
build/intel-wake/srvros.elf: build/intel-wake/probe.o build/intel-wake/requests.o $(INTEL_WAKE_BASE) kernel/linker.ld
	$(LD) $(LDFLAGS) build/intel-wake/probe.o build/intel-wake/requests.o $(INTEL_WAKE_BASE) -o $@

.PHONY: test-intel-gt-boot
test-core: test-intel-gt-boot
test-intel-gt-boot: build/tests/intel-gt-boot$(HOST_EXE) build/tests/intel-wake-adapter$(HOST_EXE) build/tests/intel-display-probe$(HOST_EXE) build/tests/intel-cache-probe$(HOST_EXE) build/tests/intel-handoff-probe$(HOST_EXE)
	$<
	$(PYTHON) -m unittest discover -s tools -p test_intel_gt_wake.py
build/tests/intel-gt-boot$(HOST_EXE): tools/test_intel_gt_boot.c kernel/src/drivers/intel_gt_boot.c $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -I kernel/include $< kernel/src/drivers/intel_gt_boot.c -o $@
build/tests/intel-wake-adapter$(HOST_EXE): tools/test_intel_display_probe.c kernel/src/drivers/intel_display_probe.c kernel/src/drivers/intel_gt_wake.inc kernel/src/drivers/intel_gt_boot.c kernel/src/drivers/intel_gt_access.c $(KERNEL_HEADERS) $(LIMINE_PROTOCOL_DIR)/.ready
	@mkdir -p $(@D)
	$(HOST_CC) -DSRVROS_AIR71_WAKE -DSRVROS_INTEL_WAKE_TRIAL -std=c11 -O2 -Wall -Wextra -Werror -I shared/include -I kernel/include -I $(LIMINE_PROTOCOL_DIR)/include $< kernel/src/drivers/intel_display_capture.c kernel/src/drivers/intel_display_backing.c kernel/src/drivers/intel_dma_observe.c kernel/src/drivers/intel_ggtt_window.c kernel/src/drivers/intel_gt_preflight.c kernel/src/drivers/intel_gt_firmware.c kernel/src/drivers/intel_gt_boot.c kernel/src/drivers/intel_gt_access.c kernel/diagnostics/package_audit_core.c -o $@

# Engine pages and reads are linked only into the explicit census ELF.
build/intel-engines/probe.o: kernel/src/drivers/intel_display_probe.c kernel/src/drivers/intel_gt_wake.inc $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -DSRVROS_AIR71_ENGINES -DSRVROS_INTEL_WAKE_TRIAL -DSRVROS_INTEL_ENGINE_TRIAL -c $< -o $@
build/intel-engines/srvros.elf: build/intel-engines/probe.o build/intel-wake/requests.o $(INTEL_WAKE_BASE) kernel/linker.ld
	$(LD) $(LDFLAGS) build/intel-engines/probe.o build/intel-wake/requests.o $(INTEL_WAKE_BASE) -o $@
build/tests/intel-engine-adapter$(HOST_EXE): tools/test_intel_display_probe.c kernel/src/drivers/intel_display_probe.c kernel/src/drivers/intel_gt_wake.inc kernel/src/drivers/intel_gt_boot.c kernel/src/drivers/intel_gt_access.c kernel/src/drivers/intel_engine_census.c $(KERNEL_HEADERS) $(LIMINE_PROTOCOL_DIR)/.ready
	@mkdir -p $(@D)
	$(HOST_CC) -DSRVROS_AIR71_ENGINES -DSRVROS_INTEL_WAKE_TRIAL -DSRVROS_INTEL_ENGINE_TRIAL -std=c11 -O2 -Wall -Wextra -Werror -I shared/include -I kernel/include -I $(LIMINE_PROTOCOL_DIR)/include $< kernel/src/drivers/intel_display_capture.c kernel/src/drivers/intel_display_backing.c kernel/src/drivers/intel_dma_observe.c kernel/src/drivers/intel_ggtt_window.c kernel/src/drivers/intel_gt_preflight.c kernel/src/drivers/intel_gt_firmware.c kernel/src/drivers/intel_gt_boot.c kernel/src/drivers/intel_gt_access.c kernel/src/drivers/intel_engine_census.c kernel/diagnostics/package_audit_core.c -o $@


.PHONY: test-intel-engines
test-core: test-intel-engines
test-intel-engines: build/tests/intel-engine-adapter$(HOST_EXE) build/tests/intel-cache-probe$(HOST_EXE) build/tests/intel-handoff-probe$(HOST_EXE)
	$(PYTHON) -m unittest discover -s tools -p test_intel_engine_census.py

build/intel-blitter/probe.o: kernel/src/drivers/intel_display_probe.c kernel/src/drivers/intel_gt_wake.inc kernel/src/drivers/intel_blitter_trial.inc $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -DSRVROS_AIR71_BLITTER -DSRVROS_INTEL_WAKE_TRIAL -DSRVROS_INTEL_ENGINE_TRIAL -DSRVROS_INTEL_BLITTER_TRIAL -c $< -o $@
build/intel-blitter/srvros.elf: build/intel-blitter/probe.o build/intel-wake/requests.o $(INTEL_WAKE_BASE) kernel/linker.ld
	$(LD) $(LDFLAGS) build/intel-blitter/probe.o build/intel-wake/requests.o $(INTEL_WAKE_BASE) -o $@
build/tests/intel-blitter-adapter$(HOST_EXE): tools/test_intel_display_probe.c kernel/src/drivers/intel_display_probe.c kernel/src/drivers/intel_gt_wake.inc kernel/src/drivers/intel_gt_boot.c kernel/src/drivers/intel_gt_access.c kernel/src/drivers/intel_engine_census.c kernel/src/drivers/intel_blitter.c kernel/src/drivers/intel_blitter_trial.inc $(KERNEL_HEADERS) $(LIMINE_PROTOCOL_DIR)/.ready
	@mkdir -p $(@D)
	$(HOST_CC) -DSRVROS_AIR71_BLITTER -DSRVROS_INTEL_WAKE_TRIAL -DSRVROS_INTEL_ENGINE_TRIAL -DSRVROS_INTEL_BLITTER_TRIAL -std=c11 -O2 -Wall -Wextra -Werror -I shared/include -I kernel/include -I $(LIMINE_PROTOCOL_DIR)/include $< kernel/src/drivers/intel_display_capture.c kernel/src/drivers/intel_display_backing.c kernel/src/drivers/intel_dma_observe.c kernel/src/drivers/intel_ggtt_window.c kernel/src/drivers/intel_gt_preflight.c kernel/src/drivers/intel_gt_firmware.c kernel/src/drivers/intel_gt_boot.c kernel/src/drivers/intel_gt_access.c kernel/src/drivers/intel_engine_census.c kernel/src/drivers/intel_blitter.c kernel/diagnostics/package_audit_core.c -o $@

.PHONY: test-intel-blitter
test-core: test-intel-blitter
test-intel-blitter: build/tests/intel-blitter-adapter$(HOST_EXE) build/tests/intel-blitter-core$(HOST_EXE) build/tests/intel-cache-probe$(HOST_EXE) build/tests/intel-handoff-probe$(HOST_EXE)
	$(PYTHON) -m unittest discover -s tools -p test_intel_blitter.py
build/tests/intel-blitter-core$(HOST_EXE): tools/test_intel_blitter.c kernel/src/drivers/intel_blitter.c kernel/src/drivers/intel_gt_access.c $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -Ikernel/include $< kernel/src/drivers/intel_blitter.c kernel/src/drivers/intel_gt_access.c -o $@

# Independent read-only display-HDA image: no GT requester/engine writer linked.
build/intel-hda/probe.o: kernel/src/drivers/intel_display_probe.c kernel/src/drivers/intel_hda_observer.inc $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -DSRVROS_INTEL_HDA_OBSERVER -c $< -o $@
build/intel-hda/requests.o: kernel/src/limine_requests.c $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -DSRVROS_INTEL_HDA_OBSERVER -c $< -o $@
build/intel-hda/srvros.elf: build/intel-hda/probe.o build/intel-hda/requests.o $(INTEL_WAKE_BASE) kernel/linker.ld
	$(LD) $(LDFLAGS) build/intel-hda/probe.o build/intel-hda/requests.o $(INTEL_WAKE_BASE) -o $@
build/tests/intel-hda-core$(HOST_EXE): tools/test_intel_display_hda.c kernel/src/drivers/intel_display_hda.c $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -Ikernel/include $< kernel/src/drivers/intel_display_hda.c -o $@
build/tests/intel-hda-adapter$(HOST_EXE): tools/test_intel_hda_adapter.c tools/test_intel_display_probe.c kernel/src/drivers/intel_display_probe.c kernel/src/drivers/intel_hda_observer.inc $(KERNEL_HEADERS) $(LIMINE_PROTOCOL_DIR)/.ready
	@mkdir -p $(@D)
	$(HOST_CC) -DSRVROS_INTEL_HDA_OBSERVER -std=c11 -O2 -Wall -Wextra -Werror -Ishared/include -Ikernel/include -I$(LIMINE_PROTOCOL_DIR)/include $< kernel/src/drivers/intel_display_capture.c kernel/src/drivers/intel_display_backing.c kernel/src/drivers/intel_dma_observe.c kernel/src/drivers/intel_ggtt_window.c kernel/src/drivers/intel_gt_preflight.c kernel/src/drivers/intel_gt_firmware.c kernel/src/drivers/intel_gt_boot.c kernel/src/drivers/intel_display_hda.c kernel/diagnostics/package_audit_core.c -o $@
.PHONY: test-intel-hda
test-core: test-intel-hda
test-intel-hda: build/tests/intel-hda-core$(HOST_EXE) build/tests/intel-hda-adapter$(HOST_EXE) build/tests/intel-cache-probe$(HOST_EXE) build/tests/intel-handoff-probe$(HOST_EXE)
	$(PYTHON) -m unittest discover -s tools -p test_intel_display_hda.py

# Separate cooperative display-HDA requester image. No GT/BCS writers or AML.
build/intel-hda-owner/probe.o: kernel/src/drivers/intel_display_probe.c kernel/src/drivers/intel_hda_observer.inc kernel/src/drivers/intel_hda_owner_trial.inc $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -DSRVROS_AIR71_HDA_OWNER -DSRVROS_INTEL_HDA_OWNER -c $< -o $@
build/intel-hda-owner/requests.o: kernel/src/limine_requests.c $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -DSRVROS_INTEL_HDA_OWNER -c $< -o $@
# Keep the Air7,1 command16 trial out of all other HDA owner images.
build/intel-hda-owner/owner.o: kernel/src/drivers/intel_hda_owner.c $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -DSRVROS_AIR71_HDA_OWNER -c $< -o $@
HDA_OWNER_BASE := $(filter-out build/kernel/src/drivers/intel_hda_owner.c.o,$(INTEL_WAKE_BASE))
build/intel-hda-owner/srvros.elf: build/intel-hda-owner/probe.o build/intel-hda-owner/requests.o build/intel-hda-owner/owner.o $(HDA_OWNER_BASE) kernel/linker.ld
	$(LD) $(LDFLAGS) build/intel-hda-owner/probe.o build/intel-hda-owner/requests.o build/intel-hda-owner/owner.o $(HDA_OWNER_BASE) -o $@
build/tests/intel-hda-owner-core$(HOST_EXE): tools/test_intel_hda_owner.c kernel/src/drivers/intel_hda_owner.c kernel/src/drivers/intel_display_hda.c $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -Ikernel/include $< kernel/src/drivers/intel_hda_owner.c kernel/src/drivers/intel_display_hda.c -o $@
build/tests/intel-hda-owner-adapter$(HOST_EXE): tools/test_intel_hda_owner_adapter.c tools/test_intel_display_probe.c kernel/src/drivers/intel_display_probe.c kernel/src/drivers/intel_hda_observer.inc kernel/src/drivers/intel_hda_owner_trial.inc $(KERNEL_HEADERS) $(LIMINE_PROTOCOL_DIR)/.ready
	@mkdir -p $(@D)
	$(HOST_CC) -DSRVROS_AIR71_HDA_OWNER -DSRVROS_INTEL_HDA_OWNER -std=c11 -O2 -Wall -Wextra -Werror -Ishared/include -Ikernel/include -I$(LIMINE_PROTOCOL_DIR)/include $< kernel/src/drivers/intel_display_capture.c kernel/src/drivers/intel_display_backing.c kernel/src/drivers/intel_dma_observe.c kernel/src/drivers/intel_ggtt_window.c kernel/src/drivers/intel_gt_preflight.c kernel/src/drivers/intel_gt_firmware.c kernel/src/drivers/intel_gt_boot.c kernel/src/drivers/intel_display_hda.c kernel/src/drivers/intel_hda_owner.c kernel/diagnostics/package_audit_core.c -o $@
.PHONY: test-intel-hda-owner
test-core: test-intel-hda-owner
test-intel-hda-owner: build/tests/intel-hda-owner-core$(HOST_EXE) build/tests/intel-hda-owner-adapter$(HOST_EXE) build/tests/intel-cache-probe$(HOST_EXE) build/tests/intel-handoff-probe$(HOST_EXE)
	$(PYTHON) -m unittest discover -s tools -p test_intel_hda_owner.py

build/kernel/src/drivers/intel_display_probe.c.o build/intel-hda/probe.o build/intel-wake/probe.o build/intel-engines/probe.o build/intel-blitter/probe.o: kernel/src/drivers/intel_hda_owner_trial.inc kernel/src/drivers/intel_hda_observer.inc

build/tests/intel-hda-lease-core$(HOST_EXE): tools/test_intel_hda_lease.c tools/test_intel_hda_owner.c kernel/src/drivers/intel_hda_owner.c kernel/src/drivers/intel_display_hda.c $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -Ikernel/include $< kernel/src/drivers/intel_hda_owner.c kernel/src/drivers/intel_display_hda.c -o $@
build/intel-hda-lease/probe.o: kernel/src/drivers/intel_display_probe.c kernel/src/drivers/intel_hda_observer.inc kernel/src/drivers/intel_hda_owner_trial.inc $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -DSRVROS_AIR71_HDA_OWNER -DSRVROS_INTEL_HDA_OWNER -DSRVROS_INTEL_HDA_LEASE -c $< -o $@
build/intel-hda-lease/requests.o: kernel/src/limine_requests.c $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -DSRVROS_INTEL_HDA_LEASE -c $< -o $@
build/intel-hda-lease/srvros.elf: build/intel-hda-lease/probe.o build/intel-hda-lease/requests.o build/intel-hda-owner/owner.o $(HDA_OWNER_BASE) kernel/linker.ld
	$(LD) $(LDFLAGS) build/intel-hda-lease/probe.o build/intel-hda-lease/requests.o build/intel-hda-owner/owner.o $(HDA_OWNER_BASE) -o $@
build/tests/intel-hda-lease-adapter$(HOST_EXE): tools/test_intel_hda_owner_adapter.c tools/test_intel_display_probe.c kernel/src/drivers/intel_display_probe.c kernel/src/drivers/intel_hda_observer.inc kernel/src/drivers/intel_hda_owner_trial.inc $(KERNEL_HEADERS) $(LIMINE_PROTOCOL_DIR)/.ready
	@mkdir -p $(@D)
	$(HOST_CC) -DSRVROS_AIR71_HDA_OWNER -DSRVROS_INTEL_HDA_OWNER -DSRVROS_INTEL_HDA_LEASE -std=c11 -O2 -Wall -Wextra -Werror -Ishared/include -Ikernel/include -I$(LIMINE_PROTOCOL_DIR)/include $< kernel/src/drivers/intel_display_capture.c kernel/src/drivers/intel_display_backing.c kernel/src/drivers/intel_dma_observe.c kernel/src/drivers/intel_ggtt_window.c kernel/src/drivers/intel_gt_preflight.c kernel/src/drivers/intel_gt_firmware.c kernel/src/drivers/intel_gt_boot.c kernel/src/drivers/intel_display_hda.c kernel/src/drivers/intel_hda_owner.c kernel/diagnostics/package_audit_core.c -o $@
.PHONY: test-intel-hda-lease
test-core: test-intel-hda-lease
test-intel-hda-lease: build/tests/intel-hda-lease-core$(HOST_EXE) build/tests/intel-hda-lease-adapter$(HOST_EXE) build/tests/intel-cache-probe$(HOST_EXE) build/tests/intel-handoff-probe$(HOST_EXE)
	$(PYTHON) -m unittest discover -s tools -p test_intel_hda_lease.py

build/intel-readers/probe.o: kernel/src/drivers/intel_display_probe.c kernel/src/drivers/intel_hda_observer.inc kernel/src/drivers/intel_hda_owner_trial.inc kernel/src/drivers/intel_reader_trial.inc $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -DSRVROS_AIR71_HDA_OWNER -DSRVROS_INTEL_HDA_OWNER -DSRVROS_INTEL_HDA_LEASE -DSRVROS_INTEL_READER_TRIAL -c $< -o $@
build/intel-readers/requests.o: kernel/src/limine_requests.c $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -DSRVROS_INTEL_HDA_LEASE -DSRVROS_INTEL_READER_TRIAL -c $< -o $@
build/intel-readers/srvros.elf: build/intel-readers/probe.o build/intel-readers/requests.o build/intel-hda-owner/owner.o $(HDA_OWNER_BASE) kernel/linker.ld
	$(LD) $(LDFLAGS) build/intel-readers/probe.o build/intel-readers/requests.o build/intel-hda-owner/owner.o $(HDA_OWNER_BASE) -o $@
build/tests/intel-readers-adapter$(HOST_EXE): tools/test_intel_hda_owner_adapter.c kernel/src/drivers/intel_reader_audit.c tools/test_intel_display_probe.c kernel/src/drivers/intel_display_probe.c kernel/src/drivers/intel_hda_observer.inc kernel/src/drivers/intel_hda_owner_trial.inc kernel/src/drivers/intel_reader_trial.inc $(KERNEL_HEADERS) $(LIMINE_PROTOCOL_DIR)/.ready
	@mkdir -p $(@D)
	$(HOST_CC) -DSRVROS_AIR71_HDA_OWNER -DSRVROS_INTEL_HDA_OWNER -DSRVROS_INTEL_HDA_LEASE -DSRVROS_INTEL_READER_TRIAL -std=c11 -O2 -Wall -Wextra -Werror -Ishared/include -Ikernel/include -I$(LIMINE_PROTOCOL_DIR)/include $< kernel/src/drivers/intel_display_capture.c kernel/src/drivers/intel_display_backing.c kernel/src/drivers/intel_dma_observe.c kernel/src/drivers/intel_ggtt_window.c kernel/src/drivers/intel_gt_preflight.c kernel/src/drivers/intel_gt_firmware.c kernel/src/drivers/intel_gt_boot.c kernel/src/drivers/intel_display_hda.c kernel/src/drivers/intel_hda_owner.c kernel/src/drivers/intel_reader_audit.c kernel/diagnostics/package_audit_core.c -o $@
.PHONY: test-intel-readers
test-core: test-intel-readers
test-intel-readers: build/tests/intel-readers-core$(HOST_EXE) build/tests/intel-readers-adapter$(HOST_EXE) build/tests/intel-cache-probe$(HOST_EXE) build/tests/intel-handoff-probe$(HOST_EXE)
	$(PYTHON) -m unittest discover -s tools -p test_intel_readers.py

build/tests/intel-readers-core$(HOST_EXE): tools/test_intel_readers.c kernel/src/drivers/intel_reader_audit.c $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -Ikernel/include $< kernel/src/drivers/intel_reader_audit.c -o $@

build/tests/intel-completion-adapter$(HOST_EXE): tools/test_intel_display_probe.c kernel/src/drivers/intel_display_probe.c kernel/src/drivers/intel_gt_wake.inc kernel/src/drivers/intel_gt_boot.c kernel/src/drivers/intel_gt_access.c kernel/src/drivers/intel_engine_census.c kernel/src/drivers/intel_completion_trial.inc kernel/src/drivers/intel_completion_audit.c $(KERNEL_HEADERS) $(LIMINE_PROTOCOL_DIR)/.ready
	@mkdir -p $(@D)
	$(HOST_CC) -DSRVROS_AIR71_COMPLETION -DSRVROS_INTEL_WAKE_TRIAL -DSRVROS_INTEL_ENGINE_TRIAL -DSRVROS_INTEL_COMPLETION_TRIAL -std=c11 -O2 -Wall -Wextra -Werror -I shared/include -I kernel/include -I $(LIMINE_PROTOCOL_DIR)/include $< kernel/src/drivers/intel_display_capture.c kernel/src/drivers/intel_display_backing.c kernel/src/drivers/intel_dma_observe.c kernel/src/drivers/intel_ggtt_window.c kernel/src/drivers/intel_gt_preflight.c kernel/src/drivers/intel_gt_firmware.c kernel/src/drivers/intel_gt_boot.c kernel/src/drivers/intel_gt_access.c kernel/src/drivers/intel_engine_census.c kernel/src/drivers/intel_completion_audit.c kernel/diagnostics/package_audit_core.c -o $@

build/intel-completion/probe.o: kernel/src/drivers/intel_display_probe.c kernel/src/drivers/intel_gt_wake.inc kernel/src/drivers/intel_completion_trial.inc $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -DSRVROS_AIR71_COMPLETION -DSRVROS_INTEL_WAKE_TRIAL -DSRVROS_INTEL_ENGINE_TRIAL -DSRVROS_INTEL_COMPLETION_TRIAL -c $< -o $@
build/intel-completion/requests.o: kernel/src/limine_requests.c $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -DSRVROS_INTEL_COMPLETION_TRIAL -c $< -o $@
build/intel-completion/srvros.elf: build/intel-completion/probe.o build/intel-completion/requests.o $(INTEL_WAKE_BASE) kernel/linker.ld
	$(LD) $(LDFLAGS) build/intel-completion/probe.o build/intel-completion/requests.o $(INTEL_WAKE_BASE) -o $@

build/tests/intel-completion-core$(HOST_EXE): tools/test_intel_completion_audit.c kernel/src/drivers/intel_completion_audit.c kernel/src/drivers/intel_gt_access.c $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -Ikernel/include $< kernel/src/drivers/intel_completion_audit.c kernel/src/drivers/intel_gt_access.c kernel/src/drivers/intel_engine_census.c -o $@
.PHONY: test-intel-completion
test-core: test-intel-completion
test-intel-completion: build/tests/intel-completion-core$(HOST_EXE) build/tests/intel-completion-adapter$(HOST_EXE) build/tests/intel-cache-probe$(HOST_EXE) build/tests/intel-handoff-probe$(HOST_EXE)
	$(PYTHON) -m unittest discover -s tools -p test_intel_completion_audit.py


# Separate BDW BCS request/ready/cancel image; no GDRST/reset/TLB/cache writer.
build/intel-reset-ready/probe.o: kernel/src/drivers/intel_display_probe.c kernel/src/drivers/intel_gt_wake.inc kernel/src/drivers/intel_completion_trial.inc kernel/src/drivers/intel_reset_ready_trial.inc $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -DSRVROS_AIR71_RESET_READY -DSRVROS_INTEL_WAKE_TRIAL -DSRVROS_INTEL_ENGINE_TRIAL -DSRVROS_INTEL_COMPLETION_TRIAL -DSRVROS_INTEL_RESET_READY_TRIAL -c $< -o $@
build/intel-reset-ready/requests.o: kernel/src/limine_requests.c $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -DSRVROS_INTEL_RESET_READY_TRIAL -c $< -o $@
build/intel-reset-ready/srvros.elf: build/intel-reset-ready/probe.o build/intel-reset-ready/requests.o $(INTEL_WAKE_BASE) kernel/linker.ld
	$(LD) $(LDFLAGS) build/intel-reset-ready/probe.o build/intel-reset-ready/requests.o $(INTEL_WAKE_BASE) -o $@
build/tests/intel-reset-ready-core$(HOST_EXE): tools/test_intel_reset_ready.c kernel/src/drivers/intel_reset_ready.c kernel/src/drivers/intel_completion_audit.c kernel/src/drivers/intel_gt_access.c $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -Ikernel/include $< kernel/src/drivers/intel_reset_ready.c kernel/src/drivers/intel_completion_audit.c kernel/src/drivers/intel_gt_access.c kernel/src/drivers/intel_engine_census.c -o $@
build/tests/intel-reset-ready-adapter$(HOST_EXE): tools/test_intel_display_probe.c kernel/src/drivers/intel_display_probe.c kernel/src/drivers/intel_gt_wake.inc kernel/src/drivers/intel_completion_trial.inc kernel/src/drivers/intel_reset_ready_trial.inc kernel/src/drivers/intel_reset_ready.c $(KERNEL_HEADERS) $(LIMINE_PROTOCOL_DIR)/.ready
	@mkdir -p $(@D)
	$(HOST_CC) -DSRVROS_AIR71_RESET_READY -DSRVROS_INTEL_WAKE_TRIAL -DSRVROS_INTEL_ENGINE_TRIAL -DSRVROS_INTEL_COMPLETION_TRIAL -DSRVROS_INTEL_RESET_READY_TRIAL -std=c11 -O2 -Wall -Wextra -Werror -Ishared/include -Ikernel/include -I$(LIMINE_PROTOCOL_DIR)/include $< kernel/src/drivers/intel_display_capture.c kernel/src/drivers/intel_display_backing.c kernel/src/drivers/intel_dma_observe.c kernel/src/drivers/intel_ggtt_window.c kernel/src/drivers/intel_gt_preflight.c kernel/src/drivers/intel_gt_firmware.c kernel/src/drivers/intel_gt_boot.c kernel/src/drivers/intel_gt_access.c kernel/src/drivers/intel_engine_census.c kernel/src/drivers/intel_completion_audit.c kernel/src/drivers/intel_reset_ready.c kernel/diagnostics/package_audit_core.c -o $@
.PHONY: test-intel-reset-ready
test-core: test-intel-reset-ready
test-intel-reset-ready: build/tests/intel-reset-ready-core$(HOST_EXE) build/tests/intel-reset-ready-adapter$(HOST_EXE) build/tests/intel-cache-probe$(HOST_EXE) build/tests/intel-handoff-probe$(HOST_EXE)
	$(PYTHON) -m unittest discover -s tools -p test_intel_reset_ready.py


# Core host fixture; native diagnostic links its object separately from KERNEL_C.
.PHONY: test-intel-bcs-reset
BCS_RESET_CORE := kernel/diagnostics/intel_bcs_reset.c
build/tests/intel-bcs-reset$(HOST_EXE): tools/test_intel_bcs_reset.c tools/test_intel_completion_audit.c $(BCS_RESET_CORE) kernel/src/drivers/intel_blitter.c kernel/src/drivers/intel_reset_ready.c kernel/src/drivers/intel_completion_audit.c kernel/src/drivers/intel_gt_access.c $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -Ikernel/include $< $(BCS_RESET_CORE) kernel/src/drivers/intel_blitter.c kernel/src/drivers/intel_reset_ready.c kernel/src/drivers/intel_completion_audit.c kernel/src/drivers/intel_gt_access.c kernel/src/drivers/intel_engine_census.c -o $@
test-core: test-intel-bcs-reset
test-intel-bcs-reset: build/tests/intel-bcs-reset$(HOST_EXE)
	$(PYTHON) -m unittest discover -s tools -p test_intel_bcs_reset.py

# Separate BCS-only reset image; no memory/cache/translation writer.
build/intel-bcs-reset/probe.o: kernel/src/drivers/intel_display_probe.c kernel/src/drivers/intel_bcs_trial.inc kernel/src/drivers/intel_gt_wake.inc kernel/src/drivers/intel_completion_trial.inc kernel/src/drivers/intel_reset_ready_trial.inc $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -DSRVROS_INTEL_WAKE_TRIAL -DSRVROS_INTEL_ENGINE_TRIAL -DSRVROS_INTEL_COMPLETION_TRIAL -DSRVROS_INTEL_BCS_RESET_TRIAL -c $< -o $@
build/intel-bcs-reset/requests.o: kernel/src/limine_requests.c $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -DSRVROS_INTEL_BCS_RESET_TRIAL -c $< -o $@
build/intel-bcs-reset/srvros.elf: build/intel-bcs-reset/probe.o build/intel-bcs-reset/requests.o build/intel-bcs-reset/core.o $(INTEL_WAKE_BASE) kernel/linker.ld
	$(LD) $(LDFLAGS) build/intel-bcs-reset/probe.o build/intel-bcs-reset/requests.o build/intel-bcs-reset/core.o $(INTEL_WAKE_BASE) -o $@
build/intel-bcs-reset/core.o: kernel/diagnostics/intel_bcs_reset.c $(KERNEL_HEADERS) $(ZIG)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -c $< -o $@
build/tests/intel-bcs-adapter$(HOST_EXE): tools/test_intel_display_probe.c $(wildcard kernel/src/drivers/intel*.c) kernel/diagnostics/intel_bcs_reset.c kernel/src/drivers/intel_bcs_trial.inc kernel/src/drivers/intel_gt_wake.inc kernel/src/drivers/intel_reset_ready_trial.inc $(KERNEL_HEADERS) $(LIMINE_PROTOCOL_DIR)/.ready
	@mkdir -p $(@D)
	$(HOST_CC) -DSRVROS_INTEL_WAKE_TRIAL -DSRVROS_INTEL_ENGINE_TRIAL -DSRVROS_INTEL_COMPLETION_TRIAL -DSRVROS_INTEL_BCS_RESET_TRIAL -std=c11 -O2 -Wall -Wextra -Werror -Ishared/include -Ikernel/include -I$(LIMINE_PROTOCOL_DIR)/include $< kernel/src/drivers/intel_display_capture.c kernel/src/drivers/intel_display_backing.c kernel/src/drivers/intel_dma_observe.c kernel/src/drivers/intel_ggtt_window.c kernel/src/drivers/intel_gt_preflight.c kernel/src/drivers/intel_gt_firmware.c kernel/src/drivers/intel_gt_boot.c kernel/src/drivers/intel_gt_access.c kernel/src/drivers/intel_engine_census.c kernel/src/drivers/intel_completion_audit.c kernel/src/drivers/intel_reset_ready.c kernel/diagnostics/intel_bcs_reset.c kernel/src/drivers/intel_blitter.c kernel/diagnostics/package_audit_core.c -o $@
.PHONY: test-intel-bcs-native
test-core: test-intel-bcs-native
test-intel-bcs-native: build/tests/intel-bcs-adapter$(HOST_EXE) build/tests/intel-cache-probe$(HOST_EXE) build/tests/intel-handoff-probe$(HOST_EXE)
	$(PYTHON) -m unittest discover -s tools -p test_intel_bcs_native.py


build/intel-shutdown/probe.o: kernel/src/drivers/intel_display_probe.c kernel/src/drivers/intel_gt_wake.inc kernel/src/drivers/intel_blitter_trial.inc kernel/src/drivers/intel_shutdown_trial.inc $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -DSRVROS_AIR71_SHUTDOWN -DSRVROS_INTEL_WAKE_TRIAL -DSRVROS_INTEL_ENGINE_TRIAL -DSRVROS_INTEL_BLITTER_TRIAL -DSRVROS_INTEL_SHUTDOWN_TRIAL -c $< -o $@
build/intel-shutdown/srvros.elf: build/intel-shutdown/probe.o build/intel-shutdown/requests.o $(INTEL_WAKE_BASE) kernel/linker.ld
	$(LD) $(LDFLAGS) build/intel-shutdown/probe.o build/intel-shutdown/requests.o $(INTEL_WAKE_BASE) -o $@
build/tests/intel-shutdown-adapter$(HOST_EXE): tools/test_intel_display_probe.c kernel/src/drivers/intel_display_probe.c kernel/src/drivers/intel_gt_wake.inc kernel/src/drivers/intel_gt_boot.c kernel/src/drivers/intel_gt_access.c kernel/src/drivers/intel_engine_census.c kernel/src/drivers/intel_blitter.c kernel/src/drivers/intel_blitter_trial.inc kernel/src/drivers/intel_shutdown_trial.inc $(KERNEL_HEADERS) $(LIMINE_PROTOCOL_DIR)/.ready
	@mkdir -p $(@D)
	$(HOST_CC) -DSRVROS_AIR71_SHUTDOWN -DSRVROS_INTEL_WAKE_TRIAL -DSRVROS_INTEL_ENGINE_TRIAL -DSRVROS_INTEL_BLITTER_TRIAL -DSRVROS_INTEL_SHUTDOWN_TRIAL -std=c11 -O2 -Wall -Wextra -Werror -I shared/include -I kernel/include -I $(LIMINE_PROTOCOL_DIR)/include $< kernel/src/drivers/intel_display_capture.c kernel/src/drivers/intel_display_backing.c kernel/src/drivers/intel_dma_observe.c kernel/src/drivers/intel_ggtt_window.c kernel/src/drivers/intel_gt_preflight.c kernel/src/drivers/intel_gt_firmware.c kernel/src/drivers/intel_gt_boot.c kernel/src/drivers/intel_gt_access.c kernel/src/drivers/intel_engine_census.c kernel/src/drivers/intel_blitter.c kernel/diagnostics/package_audit_core.c -o $@

.PHONY: test-intel-shutdown
test-core: test-intel-shutdown
test-intel-shutdown: build/tests/intel-gt-boot$(HOST_EXE) build/tests/intel-shutdown-adapter$(HOST_EXE) build/tests/intel-cache-probe$(HOST_EXE) build/tests/intel-handoff-probe$(HOST_EXE)
	$(PYTHON) -m unittest discover -s tools -p test_intel_shutdown.py

build/intel-shutdown/requests.o: kernel/src/limine_requests.c $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -DSRVROS_INTEL_SHUTDOWN_TRIAL -c $< -o $@

# Separate fresh already-disabled shutdown/reset image; old reset recipe is unchanged.
build/intel-bcs-shutdown/probe.o: kernel/src/drivers/intel_display_probe.c kernel/src/drivers/intel_bcs_trial.inc kernel/src/drivers/intel_gt_wake.inc kernel/src/drivers/intel_completion_trial.inc kernel/src/drivers/intel_reset_ready_trial.inc $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -DSRVROS_AIR71_BCS_RESET -DSRVROS_INTEL_WAKE_TRIAL -DSRVROS_INTEL_ENGINE_TRIAL -DSRVROS_INTEL_COMPLETION_TRIAL -DSRVROS_INTEL_BCS_RESET_TRIAL -DSRVROS_INTEL_BCS_SHUTDOWN_TRIAL -c $< -o $@
build/intel-bcs-shutdown/requests.o: kernel/src/limine_requests.c $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -DSRVROS_INTEL_BCS_SHUTDOWN_TRIAL -c $< -o $@
build/intel-bcs-shutdown/srvros.elf: build/intel-bcs-shutdown/probe.o build/intel-bcs-shutdown/requests.o build/intel-bcs-reset/core.o $(INTEL_WAKE_BASE) kernel/linker.ld
	$(LD) $(LDFLAGS) build/intel-bcs-shutdown/probe.o build/intel-bcs-shutdown/requests.o build/intel-bcs-reset/core.o $(INTEL_WAKE_BASE) -o $@
build/tests/intel-bcs-shutdown-adapter$(HOST_EXE): tools/test_intel_display_probe.c $(wildcard kernel/src/drivers/intel*.c) kernel/diagnostics/intel_bcs_reset.c kernel/diagnostics/package_audit_core.c $(KERNEL_HEADERS) kernel/src/drivers/intel_bcs_trial.inc kernel/src/drivers/intel_gt_wake.inc kernel/src/drivers/intel_completion_trial.inc kernel/src/drivers/intel_reset_ready_trial.inc $(LIMINE_PROTOCOL_DIR)/.ready
	@mkdir -p $(@D)
	$(HOST_CC) -DSRVROS_AIR71_BCS_RESET -DSRVROS_INTEL_WAKE_TRIAL -DSRVROS_INTEL_ENGINE_TRIAL -DSRVROS_INTEL_COMPLETION_TRIAL -DSRVROS_INTEL_BCS_RESET_TRIAL -DSRVROS_INTEL_BCS_SHUTDOWN_TRIAL -std=c11 -O2 -Wall -Wextra -Werror -Ishared/include -Ikernel/include -I$(LIMINE_PROTOCOL_DIR)/include $< kernel/src/drivers/intel_display_capture.c kernel/src/drivers/intel_display_backing.c kernel/src/drivers/intel_dma_observe.c kernel/src/drivers/intel_ggtt_window.c kernel/src/drivers/intel_gt_preflight.c kernel/src/drivers/intel_gt_firmware.c kernel/src/drivers/intel_gt_boot.c kernel/src/drivers/intel_gt_access.c kernel/src/drivers/intel_engine_census.c kernel/src/drivers/intel_completion_audit.c kernel/src/drivers/intel_reset_ready.c kernel/diagnostics/intel_bcs_reset.c kernel/src/drivers/intel_blitter.c kernel/diagnostics/package_audit_core.c -o $@
.PHONY: test-intel-bcs-shutdown
test-core: test-intel-bcs-shutdown
test-intel-bcs-shutdown: build/tests/intel-completion-core$(HOST_EXE) build/tests/intel-bcs-reset$(HOST_EXE) build/tests/intel-bcs-shutdown-adapter$(HOST_EXE) build/tests/intel-gt-boot$(HOST_EXE) build/tests/intel-cache-probe$(HOST_EXE) build/tests/intel-handoff-probe$(HOST_EXE)
	$(PYTHON) -m unittest discover -s tools -p test_intel_bcs_shutdown.py

# Read-only all-engine reset-control prerequisites. Only the existing GT
# requester alias is writable; no reset/engine/PTE writer is linked.
build/intel-takeover/probe.o: kernel/src/drivers/intel_display_probe.c kernel/src/drivers/intel_gt_wake.inc kernel/src/drivers/intel_takeover_trial.inc kernel/src/drivers/intel_completion_trial.inc $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -DSRVROS_AIR71_TAKEOVER -DSRVROS_INTEL_WAKE_TRIAL -DSRVROS_INTEL_ENGINE_TRIAL -DSRVROS_INTEL_COMPLETION_TRIAL -DSRVROS_INTEL_TAKEOVER_PREFLIGHT -c $< -o $@
build/intel-takeover/requests.o: kernel/src/limine_requests.c $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -DSRVROS_INTEL_TAKEOVER_PREFLIGHT -c $< -o $@
build/intel-takeover/srvros.elf: build/intel-takeover/probe.o build/intel-takeover/requests.o $(INTEL_WAKE_BASE) kernel/linker.ld
	$(LD) $(LDFLAGS) build/intel-takeover/probe.o build/intel-takeover/requests.o $(INTEL_WAKE_BASE) -o $@

build/tests/intel-takeover-adapter$(HOST_EXE): tools/test_intel_display_probe.c kernel/src/drivers/intel_display_probe.c kernel/src/drivers/intel_gt_wake.inc kernel/src/drivers/intel_gt_boot.c kernel/src/drivers/intel_gt_access.c kernel/src/drivers/intel_engine_census.c kernel/src/drivers/intel_completion_trial.inc kernel/src/drivers/intel_completion_audit.c kernel/src/drivers/intel_takeover_preflight.c $(KERNEL_HEADERS) $(LIMINE_PROTOCOL_DIR)/.ready
	@mkdir -p $(@D)
	$(HOST_CC) -DSRVROS_AIR71_TAKEOVER -DSRVROS_INTEL_WAKE_TRIAL -DSRVROS_INTEL_ENGINE_TRIAL -DSRVROS_INTEL_COMPLETION_TRIAL -DSRVROS_INTEL_TAKEOVER_PREFLIGHT -std=c11 -O2 -Wall -Wextra -Werror -I shared/include -I kernel/include -I $(LIMINE_PROTOCOL_DIR)/include $< kernel/src/drivers/intel_display_capture.c kernel/src/drivers/intel_display_backing.c kernel/src/drivers/intel_dma_observe.c kernel/src/drivers/intel_ggtt_window.c kernel/src/drivers/intel_gt_preflight.c kernel/src/drivers/intel_gt_firmware.c kernel/src/drivers/intel_gt_boot.c kernel/src/drivers/intel_gt_access.c kernel/src/drivers/intel_engine_census.c kernel/src/drivers/intel_completion_audit.c kernel/src/drivers/intel_takeover_preflight.c kernel/diagnostics/package_audit_core.c -o $@

build/tests/intel-takeover-core$(HOST_EXE): tools/test_intel_takeover.c tools/test_intel_completion_audit.c kernel/src/drivers/intel_takeover_preflight.c $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -Ikernel/include $< kernel/src/drivers/intel_takeover_preflight.c kernel/src/drivers/intel_completion_audit.c kernel/src/drivers/intel_gt_access.c -o $@
.PHONY: test-intel-takeover
test-core: test-intel-takeover
test-intel-takeover: build/tests/intel-takeover-core$(HOST_EXE) build/tests/intel-takeover-adapter$(HOST_EXE) build/tests/intel-gt-boot$(HOST_EXE) build/tests/intel-cache-probe$(HOST_EXE) build/tests/intel-handoff-probe$(HOST_EXE)
	$(PYTHON) -m unittest discover -s tools -p test_intel_takeover.py

build/tests/intel-engine-prepare-core$(HOST_EXE): tools/test_intel_engine_prepare.c tools/test_intel_takeover.c tools/test_intel_completion_audit.c kernel/src/drivers/intel_engine_prepare.c kernel/src/drivers/intel_takeover_preflight.c $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -Ikernel/include $< kernel/src/drivers/intel_engine_prepare.c kernel/src/drivers/intel_takeover_preflight.c kernel/src/drivers/intel_completion_audit.c kernel/src/drivers/intel_gt_access.c -o $@
.PHONY: test-intel-engine-prepare
test-core: test-intel-engine-prepare
test-intel-engine-prepare: build/tests/intel-engine-prepare-core$(HOST_EXE) build/tests/intel-engine-prepare-adapter$(HOST_EXE) build/tests/intel-gt-boot$(HOST_EXE) build/tests/intel-cache-probe$(HOST_EXE) build/tests/intel-handoff-probe$(HOST_EXE)
	$(PYTHON) -m unittest discover -s tools -p test_intel_engine_prepare.py

build/intel-engine-prepare/probe.o: kernel/src/drivers/intel_display_probe.c kernel/src/drivers/intel_gt_wake.inc kernel/src/drivers/intel_takeover_trial.inc kernel/src/drivers/intel_engine_prepare_trial.inc kernel/src/drivers/intel_completion_trial.inc $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -DSRVROS_AIR71_PREPARE -DSRVROS_INTEL_WAKE_TRIAL -DSRVROS_INTEL_ENGINE_TRIAL -DSRVROS_INTEL_COMPLETION_TRIAL -DSRVROS_INTEL_TAKEOVER_PREFLIGHT -DSRVROS_INTEL_ENGINE_PREPARE -DSRVROS_INTEL_PREPARE_GAM -c $< -o $@
build/intel-engine-prepare/requests.o: kernel/src/limine_requests.c $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -DSRVROS_INTEL_TAKEOVER_PREFLIGHT -DSRVROS_INTEL_ENGINE_PREPARE -c $< -o $@
build/intel-engine-prepare/srvros.elf: build/intel-engine-prepare/probe.o build/intel-engine-prepare/requests.o $(INTEL_WAKE_BASE) kernel/linker.ld
	$(LD) $(LDFLAGS) build/intel-engine-prepare/probe.o build/intel-engine-prepare/requests.o $(INTEL_WAKE_BASE) -o $@

build/tests/intel-engine-prepare-adapter$(HOST_EXE): tools/test_intel_display_probe.c kernel/src/drivers/intel_display_probe.c kernel/src/drivers/intel_gt_wake.inc kernel/src/drivers/intel_gt_boot.c kernel/src/drivers/intel_gt_access.c kernel/src/drivers/intel_engine_census.c kernel/src/drivers/intel_completion_trial.inc kernel/src/drivers/intel_completion_audit.c kernel/src/drivers/intel_takeover_preflight.c kernel/src/drivers/intel_engine_prepare.c $(KERNEL_HEADERS) $(LIMINE_PROTOCOL_DIR)/.ready
	@mkdir -p $(@D)
	$(HOST_CC) -DSRVROS_AIR71_PREPARE -DSRVROS_INTEL_WAKE_TRIAL -DSRVROS_INTEL_ENGINE_TRIAL -DSRVROS_INTEL_COMPLETION_TRIAL -DSRVROS_INTEL_TAKEOVER_PREFLIGHT -DSRVROS_INTEL_ENGINE_PREPARE -DSRVROS_INTEL_PREPARE_GAM -std=c11 -O2 -Wall -Wextra -Werror -I shared/include -I kernel/include -I $(LIMINE_PROTOCOL_DIR)/include $< kernel/src/drivers/intel_display_capture.c kernel/src/drivers/intel_display_backing.c kernel/src/drivers/intel_dma_observe.c kernel/src/drivers/intel_ggtt_window.c kernel/src/drivers/intel_gt_preflight.c kernel/src/drivers/intel_gt_firmware.c kernel/src/drivers/intel_gt_boot.c kernel/src/drivers/intel_gt_access.c kernel/src/drivers/intel_engine_census.c kernel/src/drivers/intel_completion_audit.c kernel/src/drivers/intel_takeover_preflight.c kernel/src/drivers/intel_engine_prepare.c kernel/diagnostics/package_audit_core.c -o $@

# Host fixtures include these driver fragments directly; keep incremental
# validation tied to the report/provider source actually being exercised.
build/tests/intel-engine-prepare-adapter$(HOST_EXE): kernel/src/drivers/intel_engine_prepare_trial.inc kernel/src/drivers/intel_takeover_trial.inc
build/tests/intel-takeover-adapter$(HOST_EXE): kernel/src/drivers/intel_takeover_trial.inc

# Read-only Air7,2 PCI AF requester prerequisites; no PCI command/FLR writer.
build/tests/intel-requester-core$(HOST_EXE): tools/test_intel_requester.c tools/test_intel_takeover.c tools/test_intel_completion_audit.c kernel/src/drivers/intel_pci_requester.c kernel/src/drivers/intel_takeover_preflight.c $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -Ikernel/include $< kernel/src/drivers/intel_pci_requester.c kernel/src/drivers/intel_takeover_preflight.c kernel/src/drivers/intel_completion_audit.c kernel/src/drivers/intel_gt_access.c -o $@
build/intel-requester/probe.o: kernel/src/drivers/intel_display_probe.c kernel/src/drivers/intel_gt_wake.inc kernel/src/drivers/intel_takeover_trial.inc kernel/src/drivers/intel_requester_trial.inc kernel/src/drivers/intel_completion_trial.inc $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -DSRVROS_AIR71_REQUESTER -DSRVROS_INTEL_WAKE_TRIAL -DSRVROS_INTEL_ENGINE_TRIAL -DSRVROS_INTEL_COMPLETION_TRIAL -DSRVROS_INTEL_TAKEOVER_PREFLIGHT -DSRVROS_INTEL_REQUESTER_AUDIT -c $< -o $@
build/intel-requester/requests.o: kernel/src/limine_requests.c $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -DSRVROS_INTEL_TAKEOVER_PREFLIGHT -DSRVROS_INTEL_REQUESTER_AUDIT -c $< -o $@
build/intel-requester/srvros.elf: build/intel-requester/probe.o build/intel-requester/requests.o $(INTEL_WAKE_BASE) kernel/linker.ld
	$(LD) $(LDFLAGS) build/intel-requester/probe.o build/intel-requester/requests.o $(INTEL_WAKE_BASE) -o $@

build/tests/intel-requester-adapter$(HOST_EXE): tools/test_intel_display_probe.c kernel/src/drivers/intel_display_probe.c kernel/src/drivers/intel_gt_wake.inc kernel/src/drivers/intel_gt_boot.c kernel/src/drivers/intel_gt_access.c kernel/src/drivers/intel_engine_census.c kernel/src/drivers/intel_completion_trial.inc kernel/src/drivers/intel_completion_audit.c kernel/src/drivers/intel_takeover_preflight.c $(KERNEL_HEADERS) $(LIMINE_PROTOCOL_DIR)/.ready kernel/src/drivers/intel_pci_requester.c
	@mkdir -p $(@D)
	$(HOST_CC) -DSRVROS_AIR71_REQUESTER -DSRVROS_INTEL_WAKE_TRIAL -DSRVROS_INTEL_ENGINE_TRIAL -DSRVROS_INTEL_COMPLETION_TRIAL -DSRVROS_INTEL_TAKEOVER_PREFLIGHT -DSRVROS_INTEL_REQUESTER_AUDIT -std=c11 -O2 -Wall -Wextra -Werror -I shared/include -I kernel/include -I $(LIMINE_PROTOCOL_DIR)/include $< kernel/src/drivers/intel_display_capture.c kernel/src/drivers/intel_display_backing.c kernel/src/drivers/intel_dma_observe.c kernel/src/drivers/intel_ggtt_window.c kernel/src/drivers/intel_gt_preflight.c kernel/src/drivers/intel_gt_firmware.c kernel/src/drivers/intel_gt_boot.c kernel/src/drivers/intel_gt_access.c kernel/src/drivers/intel_engine_census.c kernel/src/drivers/intel_completion_audit.c kernel/src/drivers/intel_takeover_preflight.c kernel/src/drivers/intel_pci_requester.c kernel/diagnostics/package_audit_core.c -o $@


build/tests/intel-requester-adapter$(HOST_EXE): kernel/src/drivers/intel_requester_trial.inc kernel/src/drivers/intel_takeover_trial.inc
.PHONY: test-intel-requester
test-core: test-intel-requester
test-intel-requester: build/tests/intel-requester-core$(HOST_EXE) build/tests/intel-requester-adapter$(HOST_EXE) build/tests/intel-gt-boot$(HOST_EXE) build/tests/intel-cache-probe$(HOST_EXE) build/tests/intel-handoff-probe$(HOST_EXE)
	$(PYTHON) -m unittest discover -s tools -p test_intel_requester.py

# Read-only composition under the original five-engine preparation borrow.
build/tests/intel-engine-prepare-action$(HOST_EXE): tools/test_intel_engine_prepare_action.c tools/test_intel_engine_prepare.c tools/test_intel_takeover.c tools/test_intel_completion_audit.c kernel/src/drivers/intel_engine_prepare.c kernel/src/drivers/intel_takeover_preflight.c $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -Ikernel/include $< kernel/src/drivers/intel_engine_prepare.c kernel/src/drivers/intel_takeover_preflight.c kernel/src/drivers/intel_completion_audit.c kernel/src/drivers/intel_gt_access.c -o $@
.PHONY: test-intel-engine-prepare-action
test-core: test-intel-engine-prepare-action
test-intel-engine-prepare-action: build/tests/intel-engine-prepare-action$(HOST_EXE)
	$(PYTHON) -m unittest discover -s tools -p test_intel_engine_prepare_action.py

# PCI AF readout bound to the already-live preparation borrow; no native caller.
build/tests/intel-pci-held$(HOST_EXE): tools/test_intel_pci_held.c tools/test_intel_engine_prepare.c tools/test_intel_takeover.c tools/test_intel_completion_audit.c kernel/src/drivers/intel_pci_held.c kernel/src/drivers/intel_pci_requester.c kernel/src/drivers/intel_engine_prepare.c kernel/src/drivers/intel_takeover_preflight.c $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -Ikernel/include $< kernel/src/drivers/intel_pci_held.c kernel/src/drivers/intel_pci_requester.c kernel/src/drivers/intel_engine_prepare.c kernel/src/drivers/intel_takeover_preflight.c kernel/src/drivers/intel_completion_audit.c kernel/src/drivers/intel_gt_access.c -o $@
.PHONY: test-intel-pci-held
test-core: test-intel-pci-held
test-intel-pci-held: build/tests/intel-pci-held$(HOST_EXE)
	$(PYTHON) -m unittest discover -s tools -p test_intel_pci_held.py

# Isolated read-only PCI capture inside maintained engine preparation.
build/intel-held-requester/probe.o: kernel/src/drivers/intel_display_probe.c kernel/src/drivers/intel_gt_wake.inc kernel/src/drivers/intel_takeover_trial.inc kernel/src/drivers/intel_engine_prepare_trial.inc kernel/src/drivers/intel_pci_held_trial.inc kernel/src/drivers/intel_completion_trial.inc $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -DSRVROS_AIR71_HELD -DSRVROS_INTEL_WAKE_TRIAL -DSRVROS_INTEL_ENGINE_TRIAL -DSRVROS_INTEL_COMPLETION_TRIAL -DSRVROS_INTEL_TAKEOVER_PREFLIGHT -DSRVROS_INTEL_HELD_REQUESTER -DSRVROS_INTEL_ENGINE_PREPARE -c $< -o $@
build/intel-held-requester/requests.o: kernel/src/limine_requests.c $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -DSRVROS_INTEL_TAKEOVER_PREFLIGHT -DSRVROS_INTEL_HELD_REQUESTER -DSRVROS_INTEL_ENGINE_PREPARE -c $< -o $@
build/intel-held-requester/srvros.elf: build/intel-held-requester/probe.o build/intel-held-requester/requests.o $(INTEL_WAKE_BASE) kernel/linker.ld
	$(LD) $(LDFLAGS) build/intel-held-requester/probe.o build/intel-held-requester/requests.o $(INTEL_WAKE_BASE) -o $@

build/tests/intel-held-requester-adapter$(HOST_EXE): tools/test_intel_display_probe.c kernel/src/drivers/intel_display_probe.c kernel/src/drivers/intel_gt_wake.inc kernel/src/drivers/intel_gt_boot.c kernel/src/drivers/intel_gt_access.c kernel/src/drivers/intel_engine_census.c kernel/src/drivers/intel_completion_trial.inc kernel/src/drivers/intel_completion_audit.c kernel/src/drivers/intel_takeover_preflight.c kernel/src/drivers/intel_engine_prepare.c kernel/src/drivers/intel_pci_held.c kernel/src/drivers/intel_pci_requester.c $(KERNEL_HEADERS) $(LIMINE_PROTOCOL_DIR)/.ready
	@mkdir -p $(@D)
	$(HOST_CC) -DSRVROS_AIR71_HELD -DSRVROS_INTEL_WAKE_TRIAL -DSRVROS_INTEL_ENGINE_TRIAL -DSRVROS_INTEL_COMPLETION_TRIAL -DSRVROS_INTEL_TAKEOVER_PREFLIGHT -DSRVROS_INTEL_HELD_REQUESTER -DSRVROS_INTEL_ENGINE_PREPARE -std=c11 -O2 -Wall -Wextra -Werror -I shared/include -I kernel/include -I $(LIMINE_PROTOCOL_DIR)/include $< kernel/src/drivers/intel_display_capture.c kernel/src/drivers/intel_display_backing.c kernel/src/drivers/intel_dma_observe.c kernel/src/drivers/intel_ggtt_window.c kernel/src/drivers/intel_gt_preflight.c kernel/src/drivers/intel_gt_firmware.c kernel/src/drivers/intel_gt_boot.c kernel/src/drivers/intel_gt_access.c kernel/src/drivers/intel_engine_census.c kernel/src/drivers/intel_completion_audit.c kernel/src/drivers/intel_takeover_preflight.c kernel/src/drivers/intel_engine_prepare.c kernel/src/drivers/intel_pci_held.c kernel/src/drivers/intel_pci_requester.c kernel/diagnostics/package_audit_core.c -o $@

build/tests/intel-held-requester-adapter$(HOST_EXE): kernel/src/drivers/intel_pci_held_trial.inc kernel/src/drivers/intel_engine_prepare_trial.inc kernel/src/drivers/intel_takeover_trial.inc
.PHONY: test-intel-held-requester
test-core: test-intel-held-requester
test-intel-held-requester: build/tests/intel-engine-prepare-adapter$(HOST_EXE) build/tests/intel-held-requester-adapter$(HOST_EXE) build/tests/intel-gt-boot$(HOST_EXE) build/tests/intel-cache-probe$(HOST_EXE) build/tests/intel-handoff-probe$(HOST_EXE)
	$(PYTHON) -m unittest discover -s tools -p test_intel_held_requester.py
	$(PYTHON) -m unittest discover -s tools -p test_intel_held_adapter.py
	$(PYTHON) -m unittest discover -s tools -p test_intel_held_staging.py

# Private backing qualification; no native GPU PTE or plane writer.
build/intel-memory/trial.o: kernel/src/drivers/intel_memory_trial.c $(KERNEL_HEADERS) $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -DSRVROS_INTEL_MEMORY_TRIAL -c $< -o $@
INTEL_MEMORY_BASE := $(filter-out build/kernel/src/drivers/intel_memory_trial.c.o,$(KERNEL_OBJ))
build/intel-memory/srvros.elf: build/intel-memory/trial.o $(INTEL_MEMORY_BASE) kernel/linker.ld
	$(LD) $(LDFLAGS) build/intel-memory/trial.o $(INTEL_MEMORY_BASE) -o $@

build/tests/scanout-memory$(HOST_EXE): tools/test_scanout_memory.c kernel/src/scanout_memory.c kernel/src/scanout_publish.c kernel/src/scanout_space.c $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -Ikernel/include $< kernel/src/scanout_memory.c kernel/src/scanout_publish.c kernel/src/scanout_space.c -o $@

.PHONY: test-scanout-transfer
test-core: test-scanout-transfer
test-scanout-transfer: build/tests/scanout-transfer$(HOST_EXE)
	$(PYTHON) -m unittest discover -s tools -p test_scanout_transfer.py
PRIMARY_FLIP_HOST_SOURCES := kernel/src/scanout_publish.c kernel/src/scanout_space.c kernel/diagnostics/intel_bdw_primary_flip.c kernel/diagnostics/intel_bdw_flip_trial.c kernel/diagnostics/intel_bdw_edp_baseline.c tools/test_intel_bdw_flip_rollback.c
SCANOUT_TRANSFER_HOST_SOURCES := $(PRIMARY_FLIP_HOST_SOURCES) kernel/diagnostics/intel_bdw_bcs_port.c kernel/diagnostics/intel_bdw_stolen_scanout.c kernel/diagnostics/intel_bdw_scanout_page_store.c kernel/src/scanout_handoff.c kernel/diagnostics/intel_bdw_scanout_mapping.c kernel/diagnostics/intel_bdw_ggtt.c kernel/src/scanout_transfer.c kernel/src/scanout_memory.c kernel/src/display_access.c
SCANOUT_TRANSFER_HOST_SOURCES += kernel/diagnostics/intel_bdw_boot_scanout.c tools/test_intel_bdw_boot_scanout.c
SCANOUT_TRANSFER_HOST_SOURCES += kernel/diagnostics/intel_bdw_boot_window.c kernel/diagnostics/intel_bdw_boot_drain.c tools/test_intel_bdw_boot_drain.c
SCANOUT_TRANSFER_HOST_SOURCES += kernel/diagnostics/intel_bdw_existing_flip.c
SCANOUT_TRANSFER_HOST_SOURCES += kernel/diagnostics/intel_bdw_vm.c kernel/diagnostics/intel_bdw_render.c kernel/diagnostics/intel_bdw_bcs_flush.c kernel/diagnostics/intel_bdw_bcs_context.c tools/test_intel_bdw_vm.c
SCANOUT_TRANSFER_HOST_SOURCES += kernel/diagnostics/intel_bdw_private_frame.c kernel/diagnostics/intel_bdw_present.c kernel/src/scanout_lifetime.c
SCANOUT_TRANSFER_HOST_SOURCES += kernel/diagnostics/intel_bdw_present_backend.c kernel/src/display_present.c
build/tests/scanout-transfer$(HOST_EXE): tools/test_scanout_transfer.c $(SCANOUT_TRANSFER_HOST_SOURCES) $(KERNEL_HEADERS) $(LIMINE_PROTOCOL_DIR)/.ready
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -DSRVROS_SERVICE_WINDOW_HOST_TEST -Ikernel/include -I$(LIMINE_PROTOCOL_DIR)/include $< $(SCANOUT_TRANSFER_HOST_SOURCES) -o $@

# Linux i915 comparator used on the physical Broadwell host.
build/tests/intel-bdw-engine-drain-host: tools/intel_bdw_engine_drain_host.c tools/intel_bdw_private_io.inc tools/intel_bdw_private_flush.inc kernel/diagnostics/intel_bdw_render.c kernel/diagnostics/intel_bdw_bcs_context.c kernel/diagnostics/intel_bdw_private_vm.c kernel/diagnostics/intel_bdw_bcs_flush.c tools/intel_bdw_i915_host.h $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -Ikernel/include $(filter %.c,$^) -o $@

SCANOUT_GUEST_DIR := build/tests/scanout-guest
SCANOUT_GUEST_OBJECTS := $(addprefix $(SCANOUT_GUEST_DIR)/,$(patsubst %.c,%.o,tools/test_scanout_transfer.c $(SCANOUT_TRANSFER_HOST_SOURCES)))
$(SCANOUT_GUEST_DIR)/%.o: %.c $(KERNEL_HEADERS) $(USER_SYSROOT_HEADERS) $(ZIG)
	@mkdir -p $(dir $@)
	$(CC) $(USER_CFLAGS) -UNDEBUG -Ikernel/include -c $< -o $@

$(SCANOUT_GUEST_DIR)/tools/test_scanout_transfer.o: private USER_CFLAGS += -I$(LIMINE_PROTOCOL_DIR)/include
$(SCANOUT_GUEST_DIR)/kernel/src/display_present.o: private USER_CFLAGS += -DSRVROS_SERVICE_WINDOW_HOST_TEST -I$(LIMINE_PROTOCOL_DIR)/include
$(SCANOUT_GUEST_DIR)/tools/test_scanout_transfer.o $(SCANOUT_GUEST_DIR)/kernel/src/display_present.o: $(LIMINE_PROTOCOL_DIR)/.ready

$(SCANOUT_GUEST_DIR)/ownedpage: $(SCANOUT_GUEST_OBJECTS) $(USER_CRT0_OBJ) $(USER_LIB_A) userspace/app.ld
	$(LD) $(USER_APP_LDFLAGS) $(USER_CRT0_OBJ) $(SCANOUT_GUEST_OBJECTS) $(USER_LIB_A) -o $@

$(SCANOUT_GUEST_DIR)/tools/test_display_present.o $(SCANOUT_GUEST_DIR)/tools/test_console.o: private USER_CFLAGS += -I$(LIMINE_PROTOCOL_DIR)/include
$(SCANOUT_GUEST_DIR)/tools/test_display_present.o: kernel/src/display_present.c $(LIMINE_PROTOCOL_DIR)/.ready
$(SCANOUT_GUEST_DIR)/tools/test_console.o: kernel/src/console.c $(LIMINE_PROTOCOL_DIR)/.ready
$(SCANOUT_GUEST_DIR)/presentstage: $(SCANOUT_GUEST_DIR)/tools/test_display_present.o $(SCANOUT_GUEST_DIR)/kernel/src/display_access.o $(USER_CRT0_OBJ) $(USER_LIB_A) userspace/app.ld
	$(LD) $(USER_APP_LDFLAGS) $(filter %.o %.a,$^) -o $@
$(SCANOUT_GUEST_DIR)/presentconsole: $(SCANOUT_GUEST_DIR)/tools/test_console.o $(SCANOUT_GUEST_DIR)/kernel/src/display_access.o $(USER_CRT0_OBJ) $(USER_LIB_A) userspace/app.ld
	$(LD) $(USER_APP_LDFLAGS) $(filter %.o %.a,$^) -o $@
.PHONY: smoke-owned-presentation
smoke-owned-presentation: $(SCANOUT_GUEST_DIR)/presentstage $(SCANOUT_GUEST_DIR)/presentconsole $(KERNEL) $(USER_INIT) $(LIMINE_DIR)/.ready
	$(PYTHON) tools/scanout_owned_page_smoke.py --qemu $(QEMU) --presentation

.PHONY: smoke-scanout-owned-page
smoke-scanout-owned-page: $(SCANOUT_GUEST_DIR)/ownedpage $(KERNEL) $(USER_INIT) $(LIMINE_DIR)/.ready
	$(PYTHON) tools/scanout_owned_page_smoke.py --qemu $(QEMU)

.PHONY: test-scanout-memory
test-core: test-scanout-memory
test-scanout-memory: build/tests/scanout-memory$(HOST_EXE)
	$<
build/tests/intel-memory-trial$(HOST_EXE): tools/test_intel_memory_trial.c kernel/src/drivers/intel_memory_trial.c kernel/src/scanout_memory.c kernel/src/scanout_publish.c kernel/src/scanout_space.c $(KERNEL_HEADERS) $(LIMINE_PROTOCOL_DIR)/.ready
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -Ikernel/include -I$(LIMINE_PROTOCOL_DIR)/include $< kernel/src/scanout_memory.c kernel/src/scanout_publish.c kernel/src/scanout_space.c -o $@
.PHONY: test-intel-memory
test-core: test-intel-memory
test-intel-memory: build/tests/intel-memory-trial$(HOST_EXE)
	$(PYTHON) -m unittest discover -s tools -p test_intel_memory.py

# Separate BCS8 writer while the original five-engine preparation stays live.
.PHONY: test-intel-held-interval
test-core: test-intel-held-interval
test-intel-held-interval: build/tests/intel-gt-boot$(HOST_EXE) build/tests/intel-held-interval$(HOST_EXE) build/tests/boot-held-interval$(HOST_EXE) build/tests/intel-held-interval-adapter$(HOST_EXE) build/tests/intel-held-reset-adapter$(HOST_EXE) build/tests/intel-cache-probe$(HOST_EXE) build/tests/intel-handoff-probe$(HOST_EXE)
	$(PYTHON) -m unittest discover -s tools -p test_intel_held_interval.py
	$(PYTHON) -m unittest discover -s tools -p test_intel_held_interval_adapter.py
	build/tests/boot-held-interval$(HOST_EXE)
	build/tests/intel-held-interval-adapter$(HOST_EXE) --wake-engine-report
build/tests/boot-held-interval$(HOST_EXE): tools/test_boot_held_interval.c tools/test_boot_system_init.c kernel/src/boot_system_init.inc kernel/src/drivers/intel_gt_boot.c $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -DSRVROS_INTEL_PREPARE_RESET -DSRVROS_INTEL_HELD_INTERVAL -Ikernel/include $< kernel/src/drivers/intel_gt_boot.c -o $@
build/tests/intel-held-interval$(HOST_EXE): tools/test_intel_held_interval.c tools/test_intel_engine_held_reset.c tools/test_intel_engine_prepare.c kernel/diagnostics/intel_held_interval.c kernel/diagnostics/intel_engine_held_reset.c kernel/src/drivers/intel_engine_prepare.c $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -DSRVROS_INTEL_PREPARE_RESET -Ikernel/include $< kernel/diagnostics/intel_held_interval.c kernel/diagnostics/intel_engine_held_reset.c kernel/src/drivers/intel_engine_prepare.c kernel/src/drivers/intel_takeover_preflight.c kernel/src/drivers/intel_completion_audit.c kernel/src/drivers/intel_gt_access.c -o $@

INTEL_HELD_RESET_FLAGS := -DSRVROS_INTEL_WAKE_TRIAL -DSRVROS_INTEL_ENGINE_TRIAL -DSRVROS_INTEL_COMPLETION_TRIAL -DSRVROS_INTEL_TAKEOVER_PREFLIGHT -DSRVROS_INTEL_HELD_REQUESTER -DSRVROS_INTEL_ENGINE_PREPARE -DSRVROS_INTEL_PREPARE_RESET
INTEL_HELD_RESET_BASE := $(filter-out build/kernel/src/drivers/intel_engine_prepare.c.o build/kernel/src/main.c.o,$(INTEL_WAKE_BASE))
build/kernel/src/main.c.o build/ap-probe/main.o build/air61-read-window/main.o build/air61-register-sample/main.o: kernel/src/boot_system_init.inc
build/intel-held-reset/main.o: kernel/src/main.c kernel/src/boot_system_init.inc $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(INTEL_HELD_RESET_FLAGS) -c $< -o $@
build/intel-held-reset/probe.o: kernel/src/drivers/intel_display_probe.c kernel/src/drivers/intel_gt_wake.inc kernel/src/drivers/intel_takeover_trial.inc kernel/src/drivers/intel_engine_prepare_trial.inc kernel/src/drivers/intel_pci_held_trial.inc kernel/src/drivers/intel_engine_held_reset_trial.inc kernel/src/drivers/intel_completion_trial.inc $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -DSRVROS_AIR71_HELD_RESET $(INTEL_HELD_RESET_FLAGS) -c $< -o $@
build/intel-held-reset/requests.o: kernel/src/limine_requests.c $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(INTEL_HELD_RESET_FLAGS) -c $< -o $@
build/intel-held-reset/prepare.o: kernel/src/drivers/intel_engine_prepare.c $(ZIG) $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -DSRVROS_INTEL_PREPARE_RESET -c $< -o $@
build/intel-held-reset/reset.o: kernel/diagnostics/intel_engine_held_reset.c $(ZIG) $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -DSRVROS_INTEL_PREPARE_RESET -c $< -o $@
build/intel-held-reset/srvros.elf: build/intel-held-reset/main.o build/intel-held-reset/probe.o build/intel-held-reset/requests.o build/intel-held-reset/prepare.o build/intel-held-reset/reset.o $(INTEL_HELD_RESET_BASE) kernel/linker.ld
	$(LD) $(LDFLAGS) build/intel-held-reset/main.o build/intel-held-reset/probe.o build/intel-held-reset/requests.o build/intel-held-reset/prepare.o build/intel-held-reset/reset.o $(INTEL_HELD_RESET_BASE) -o $@

# Separate one-page RO GGTT source binding in the original post-reset hold.
INTEL_HELD_INTERVAL_FLAGS := $(INTEL_HELD_RESET_FLAGS) -DSRVROS_INTEL_HELD_INTERVAL
build/intel-held-interval/main.o: kernel/src/main.c kernel/src/boot_system_init.inc $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(INTEL_HELD_INTERVAL_FLAGS) -c $< -o $@
build/intel-held-interval/probe.o: kernel/src/drivers/intel_display_probe.c kernel/src/drivers/intel_gt_wake.inc kernel/src/drivers/intel_takeover_trial.inc kernel/src/drivers/intel_engine_prepare_trial.inc kernel/src/drivers/intel_pci_held_trial.inc kernel/src/drivers/intel_engine_held_reset_trial.inc kernel/src/drivers/intel_held_interval_trial.inc kernel/src/drivers/intel_completion_trial.inc $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -DSRVROS_AIR71_INTERVAL $(INTEL_HELD_INTERVAL_FLAGS) -c $< -o $@
build/intel-held-interval/requests.o: kernel/src/limine_requests.c $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(INTEL_HELD_INTERVAL_FLAGS) -c $< -o $@
build/intel-held-interval/interval.o: kernel/diagnostics/intel_held_interval.c $(ZIG) $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -c $< -o $@
build/intel-held-interval/srvros.elf: build/intel-held-interval/main.o build/intel-held-interval/probe.o build/intel-held-interval/requests.o build/intel-held-interval/interval.o build/intel-held-reset/prepare.o build/intel-held-reset/reset.o $(INTEL_HELD_RESET_BASE) kernel/linker.ld
	$(LD) $(LDFLAGS) $(filter %.o,$^) -o $@


build/tests/boot-system-init$(HOST_EXE): tools/test_boot_system_init.c kernel/src/boot_system_init.inc kernel/src/drivers/intel_gt_boot.c $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -Ikernel/include $< kernel/src/drivers/intel_gt_boot.c -o $@
build/tests/boot-held-reset-init$(HOST_EXE): tools/test_boot_system_init.c kernel/src/boot_system_init.inc kernel/src/drivers/intel_gt_boot.c $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(HOST_CC) -DSRVROS_INTEL_PREPARE_RESET -std=c11 -O2 -Wall -Wextra -Werror -Ikernel/include $< kernel/src/drivers/intel_gt_boot.c -o $@
.PHONY: test-boot-system-init
test-boot-system-init: build/tests/boot-system-init$(HOST_EXE) build/tests/boot-held-reset-init$(HOST_EXE)
	build/tests/boot-system-init$(HOST_EXE)
	build/tests/boot-held-reset-init$(HOST_EXE)
test-intel-held-reset: test-boot-system-init
build/tests/intel-engine-held-reset$(HOST_EXE): tools/test_intel_engine_held_reset.c tools/test_intel_engine_prepare.c kernel/diagnostics/intel_engine_held_reset.c kernel/src/drivers/intel_engine_prepare.c $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(HOST_CC) -DSRVROS_INTEL_PREPARE_RESET -std=c11 -O2 -Wall -Wextra -Werror -Ikernel/include $< kernel/diagnostics/intel_engine_held_reset.c kernel/src/drivers/intel_engine_prepare.c kernel/src/drivers/intel_takeover_preflight.c kernel/src/drivers/intel_completion_audit.c kernel/src/drivers/intel_gt_access.c -o $@
build/tests/intel-held-reset-adapter$(HOST_EXE): tools/test_intel_display_probe.c kernel/src/drivers/intel_display_probe.c kernel/src/drivers/intel_gt_wake.inc kernel/src/drivers/intel_gt_boot.c kernel/src/drivers/intel_gt_access.c kernel/src/drivers/intel_engine_census.c kernel/src/drivers/intel_completion_trial.inc kernel/src/drivers/intel_completion_audit.c kernel/src/drivers/intel_takeover_preflight.c kernel/src/drivers/intel_engine_prepare.c kernel/src/drivers/intel_pci_held.c kernel/src/drivers/intel_pci_requester.c kernel/diagnostics/intel_engine_held_reset.c $(KERNEL_HEADERS) $(LIMINE_PROTOCOL_DIR)/.ready
	@mkdir -p $(@D)
	$(HOST_CC) -DSRVROS_AIR71_HELD_RESET -DSRVROS_INTEL_WAKE_TRIAL -DSRVROS_INTEL_ENGINE_TRIAL -DSRVROS_INTEL_COMPLETION_TRIAL -DSRVROS_INTEL_TAKEOVER_PREFLIGHT -DSRVROS_INTEL_PREPARE_RESET -DSRVROS_INTEL_HELD_REQUESTER -DSRVROS_INTEL_ENGINE_PREPARE -std=c11 -O2 -Wall -Wextra -Werror -I shared/include -I kernel/include -I $(LIMINE_PROTOCOL_DIR)/include $< kernel/src/drivers/intel_display_capture.c kernel/src/drivers/intel_display_backing.c kernel/src/drivers/intel_dma_observe.c kernel/src/drivers/intel_ggtt_window.c kernel/src/drivers/intel_gt_preflight.c kernel/src/drivers/intel_gt_firmware.c kernel/src/drivers/intel_gt_boot.c kernel/src/drivers/intel_gt_access.c kernel/src/drivers/intel_engine_census.c kernel/src/drivers/intel_completion_audit.c kernel/src/drivers/intel_takeover_preflight.c kernel/src/drivers/intel_engine_prepare.c kernel/src/drivers/intel_pci_held.c kernel/src/drivers/intel_pci_requester.c kernel/diagnostics/intel_engine_held_reset.c kernel/diagnostics/package_audit_core.c -o $@

build/tests/intel-held-reset-adapter$(HOST_EXE): kernel/src/drivers/intel_engine_held_reset_trial.inc kernel/src/drivers/intel_pci_held_trial.inc kernel/src/drivers/intel_engine_prepare_trial.inc kernel/src/drivers/intel_takeover_trial.inc
build/tests/intel-held-interval-adapter$(HOST_EXE): tools/test_intel_display_probe.c kernel/src/drivers/intel_display_probe.c kernel/src/drivers/intel_gt_wake.inc kernel/src/drivers/intel_gt_boot.c kernel/src/drivers/intel_gt_access.c kernel/src/drivers/intel_engine_census.c kernel/src/drivers/intel_completion_trial.inc kernel/src/drivers/intel_completion_audit.c kernel/src/drivers/intel_takeover_preflight.c kernel/src/drivers/intel_engine_prepare.c kernel/src/drivers/intel_pci_held.c kernel/src/drivers/intel_pci_requester.c kernel/diagnostics/intel_engine_held_reset.c kernel/diagnostics/intel_held_interval.c $(KERNEL_HEADERS) $(LIMINE_PROTOCOL_DIR)/.ready
	@mkdir -p $(@D)
	$(HOST_CC) -DSRVROS_AIR71_INTERVAL -DSRVROS_INTEL_WAKE_TRIAL -DSRVROS_INTEL_ENGINE_TRIAL -DSRVROS_INTEL_COMPLETION_TRIAL -DSRVROS_INTEL_TAKEOVER_PREFLIGHT -DSRVROS_INTEL_PREPARE_RESET -DSRVROS_INTEL_HELD_INTERVAL -DSRVROS_INTEL_HELD_REQUESTER -DSRVROS_INTEL_ENGINE_PREPARE -std=c11 -O2 -Wall -Wextra -Werror -I shared/include -I kernel/include -I $(LIMINE_PROTOCOL_DIR)/include $< kernel/src/drivers/intel_display_capture.c kernel/src/drivers/intel_display_backing.c kernel/src/drivers/intel_dma_observe.c kernel/src/drivers/intel_ggtt_window.c kernel/src/drivers/intel_gt_preflight.c kernel/src/drivers/intel_gt_firmware.c kernel/src/drivers/intel_gt_boot.c kernel/src/drivers/intel_gt_access.c kernel/src/drivers/intel_engine_census.c kernel/src/drivers/intel_completion_audit.c kernel/src/drivers/intel_takeover_preflight.c kernel/src/drivers/intel_engine_prepare.c kernel/src/drivers/intel_pci_held.c kernel/src/drivers/intel_pci_requester.c kernel/diagnostics/intel_engine_held_reset.c kernel/diagnostics/intel_held_interval.c kernel/diagnostics/package_audit_core.c -o $@

build/tests/intel-held-interval-adapter$(HOST_EXE): kernel/src/drivers/intel_engine_held_reset_trial.inc kernel/src/drivers/intel_pci_held_trial.inc kernel/src/drivers/intel_engine_prepare_trial.inc kernel/src/drivers/intel_takeover_trial.inc
build/tests/intel-held-interval-adapter$(HOST_EXE): kernel/src/drivers/intel_held_interval_trial.inc

.PHONY: test-intel-held-reset
test-core: test-intel-held-reset
test-intel-held-reset: build/tests/intel-engine-held-reset$(HOST_EXE) build/tests/intel-held-reset-adapter$(HOST_EXE) build/tests/intel-gt-boot$(HOST_EXE) build/tests/intel-cache-probe$(HOST_EXE) build/tests/intel-handoff-probe$(HOST_EXE)
	build/tests/intel-held-reset-adapter$(HOST_EXE) --range-endpoint
	$(PYTHON) -m unittest discover -s tools -p test_intel_engine_held_reset.py
	$(PYTHON) -m unittest discover -s tools -p test_intel_held_reset_adapter.py
	$(PYTHON) -m unittest discover -s tools -p test_intel_held_reset_staging.py
	$(PYTHON) -m unittest discover -s tools -p test_intel_held_reset_receipts.py
	$(PYTHON) -m unittest discover -s tools -p test_intel_held_reset_firmware.py
	$(PYTHON) -m unittest discover -s tools -p test_intel_admission.py

.PHONY: test-vmm-diagnostic-range
test-core: test-vmm-diagnostic-range
test-vmm-diagnostic-range: build/tests/vmm-diagnostic-range$(HOST_EXE)
	$<
build/tests/vmm-diagnostic-range$(HOST_EXE): tools/test_vmm_diagnostic_range.c tools/test_vmm_user_range.c kernel/src/memory/vmm.c $(KERNEL_HEADERS) $(LIMINE_PROTOCOL_DIR)/.ready
	mkdir -p build/tests
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -ffunction-sections -fdata-sections -I kernel/include -I $(LIMINE_PROTOCOL_DIR)/include $< -Wl,--gc-sections -o $@

# Post-reset BCS re-arm and original-source child lifetime, isolated from old images.
.PHONY: test-intel-engine-rehold
test-core: test-intel-engine-rehold
test-intel-engine-rehold: build/tests/intel-engine-rehold$(HOST_EXE)
	$(PYTHON) -m unittest discover -s tools -p test_intel_engine_rehold.py
build/tests/intel-engine-rehold$(HOST_EXE): tools/test_intel_engine_rehold.c tools/test_intel_held_interval.c tools/test_intel_engine_held_reset.c tools/test_intel_engine_prepare.c kernel/diagnostics/intel_engine_rehold.c $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -DSRVROS_INTEL_PREPARE_RESET -Ikernel/include $< kernel/diagnostics/intel_engine_rehold.c kernel/diagnostics/intel_held_interval.c kernel/diagnostics/intel_engine_held_reset.c kernel/src/drivers/intel_engine_prepare.c kernel/src/drivers/intel_takeover_preflight.c kernel/src/drivers/intel_completion_audit.c kernel/src/drivers/intel_gt_access.c -o $@

# Exact post-reset BCS re-arm image; older images never link its core.
INTEL_REHOLD_FLAGS := $(INTEL_HELD_INTERVAL_FLAGS) -DSRVROS_INTEL_REHOLD
build/intel-rehold/main.o: kernel/src/main.c kernel/src/boot_system_init.inc $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(INTEL_REHOLD_FLAGS) -c $< -o $@
build/intel-rehold/probe.o: kernel/src/drivers/intel_display_probe.c kernel/src/drivers/intel_engine_rehold_trial.inc kernel/src/drivers/intel_gt_wake.inc kernel/src/drivers/intel_takeover_trial.inc kernel/src/drivers/intel_engine_prepare_trial.inc kernel/src/drivers/intel_pci_held_trial.inc kernel/src/drivers/intel_engine_held_reset_trial.inc kernel/src/drivers/intel_held_interval_trial.inc kernel/src/drivers/intel_completion_trial.inc $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -DSRVROS_AIR71_REHOLD $(INTEL_REHOLD_FLAGS) -c $< -o $@
build/intel-rehold/requests.o: kernel/src/limine_requests.c $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(INTEL_REHOLD_FLAGS) -c $< -o $@
build/intel-rehold/interval.o: kernel/diagnostics/intel_held_interval.c $(ZIG) $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -c $< -o $@
build/intel-rehold/rehold.o: kernel/diagnostics/intel_engine_rehold.c $(ZIG) $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -c $< -o $@
build/intel-rehold/srvros.elf: build/intel-rehold/rehold.o build/intel-rehold/main.o build/intel-rehold/probe.o build/intel-rehold/requests.o build/intel-rehold/interval.o build/intel-held-reset/prepare.o build/intel-held-reset/reset.o $(INTEL_HELD_RESET_BASE) kernel/linker.ld
	$(LD) $(LDFLAGS) $(filter %.o,$^) -o $@


build/tests/intel-rehold-adapter$(HOST_EXE): tools/test_intel_display_probe.c kernel/src/drivers/intel_display_probe.c kernel/src/drivers/intel_gt_wake.inc kernel/src/drivers/intel_gt_boot.c kernel/src/drivers/intel_gt_access.c kernel/src/drivers/intel_engine_census.c kernel/src/drivers/intel_completion_trial.inc kernel/src/drivers/intel_completion_audit.c kernel/src/drivers/intel_takeover_preflight.c kernel/src/drivers/intel_engine_prepare.c kernel/src/drivers/intel_pci_held.c kernel/src/drivers/intel_pci_requester.c kernel/diagnostics/intel_engine_held_reset.c kernel/diagnostics/intel_held_interval.c kernel/diagnostics/intel_engine_rehold.c $(KERNEL_HEADERS) $(LIMINE_PROTOCOL_DIR)/.ready
	@mkdir -p $(@D)
	$(HOST_CC) -DSRVROS_AIR71_REHOLD -DSRVROS_INTEL_WAKE_TRIAL -DSRVROS_INTEL_ENGINE_TRIAL -DSRVROS_INTEL_COMPLETION_TRIAL -DSRVROS_INTEL_TAKEOVER_PREFLIGHT -DSRVROS_INTEL_PREPARE_RESET -DSRVROS_INTEL_HELD_INTERVAL -DSRVROS_INTEL_REHOLD -DSRVROS_INTEL_HELD_REQUESTER -DSRVROS_INTEL_ENGINE_PREPARE -std=c11 -O2 -Wall -Wextra -Werror -I shared/include -I kernel/include -I $(LIMINE_PROTOCOL_DIR)/include $< kernel/src/drivers/intel_display_capture.c kernel/src/drivers/intel_display_backing.c kernel/src/drivers/intel_dma_observe.c kernel/src/drivers/intel_ggtt_window.c kernel/src/drivers/intel_gt_preflight.c kernel/src/drivers/intel_gt_firmware.c kernel/src/drivers/intel_gt_boot.c kernel/src/drivers/intel_gt_access.c kernel/src/drivers/intel_engine_census.c kernel/src/drivers/intel_completion_audit.c kernel/src/drivers/intel_takeover_preflight.c kernel/src/drivers/intel_engine_prepare.c kernel/src/drivers/intel_pci_held.c kernel/src/drivers/intel_pci_requester.c kernel/diagnostics/intel_engine_held_reset.c kernel/diagnostics/intel_held_interval.c kernel/diagnostics/intel_engine_rehold.c kernel/diagnostics/package_audit_core.c -o $@

build/tests/intel-rehold-adapter$(HOST_EXE): kernel/src/drivers/intel_engine_rehold_trial.inc kernel/src/drivers/intel_held_interval_trial.inc kernel/src/drivers/intel_engine_held_reset_trial.inc kernel/src/drivers/intel_engine_prepare_trial.inc

build/tests/boot-rehold$(HOST_EXE): tools/test_boot_rehold.c tools/test_boot_system_init.c kernel/src/boot_system_init.inc kernel/src/drivers/intel_gt_boot.c $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -DSRVROS_INTEL_PREPARE_RESET -DSRVROS_INTEL_HELD_INTERVAL -DSRVROS_INTEL_REHOLD -Ikernel/include $< kernel/src/drivers/intel_gt_boot.c -o $@
.PHONY: test-intel-rehold
test-intel-rehold: test-intel-engine-rehold build/tests/intel-rehold-adapter$(HOST_EXE) build/tests/intel-held-interval-adapter$(HOST_EXE) build/tests/intel-gt-boot$(HOST_EXE) build/tests/boot-rehold$(HOST_EXE) build/tests/intel-handoff-probe$(HOST_EXE) build/tests/intel-cache-probe$(HOST_EXE)
	$(PYTHON) -m unittest discover -s tools -p test_intel_rehold_adapter.py
	build/tests/boot-rehold$(HOST_EXE)
test-core: test-intel-rehold

# Read-only interval source lifetime; only the separate joint image links the claim.
INTEL_INTERVAL_CLAIM_SOURCES := kernel/diagnostics/intel_bdw_ggtt.c kernel/diagnostics/intel_interval_claim.c kernel/diagnostics/intel_engine_rehold.c kernel/diagnostics/intel_held_interval.c kernel/diagnostics/intel_engine_held_reset.c kernel/src/drivers/intel_engine_prepare.c kernel/src/drivers/intel_takeover_preflight.c kernel/src/drivers/intel_completion_audit.c kernel/src/drivers/intel_gt_access.c kernel/src/scanout_transfer.c kernel/src/scanout_space.c
INTEL_INTERVAL_CLAIM_FIXTURES := tools/test_intel_engine_rehold.c tools/test_intel_held_interval.c tools/test_intel_engine_held_reset.c tools/test_intel_engine_prepare.c tools/test_intel_takeover.c tools/test_intel_completion_audit.c kernel/src/display_access.c
.PHONY: test-intel-bdw-ggtt
test-core: test-intel-bdw-ggtt
test-intel-bdw-ggtt: build/tests/intel-bdw-ggtt$(HOST_EXE)
	build/tests/intel-bdw-ggtt$(HOST_EXE)
build/tests/intel-bdw-ggtt$(HOST_EXE): tools/test_intel_bdw_ggtt.c kernel/diagnostics/intel_bdw_ggtt.c $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -Ikernel/include $< kernel/diagnostics/intel_bdw_ggtt.c -o $@
.PHONY: test-intel-interval-claim
test-core: test-intel-interval-claim
test-intel-interval-claim: build/tests/intel-interval-claim$(HOST_EXE)
	$(PYTHON) -m unittest discover -s tools -p test_intel_interval_claim.py
build/tests/intel-interval-claim$(HOST_EXE): tools/test_intel_interval_claim.c $(INTEL_INTERVAL_CLAIM_SOURCES) $(INTEL_INTERVAL_CLAIM_FIXTURES) $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -DSRVROS_INTEL_PREPARE_RESET -Ikernel/include $< $(INTEL_INTERVAL_CLAIM_SOURCES) -o $@

.PHONY: test-intel-hda-registry
test-core: test-intel-hda-registry
test-intel-hda-registry: build/tests/intel-hda-registry$(HOST_EXE)
	$(PYTHON) -m unittest discover -s tools -p test_intel_hda_registry.py
build/tests/intel-hda-registry$(HOST_EXE): tools/test_intel_hda_registry.c tools/test_intel_hda_owner.c kernel/src/drivers/intel_hda_owner.c kernel/src/drivers/intel_display_hda.c $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -Ikernel/include $< kernel/src/drivers/intel_hda_owner.c kernel/src/drivers/intel_display_hda.c -o $@

INTEL_HDA_GPU_SOURCES := kernel/diagnostics/intel_hda_gpu.c kernel/src/drivers/intel_hda_owner.c kernel/src/drivers/intel_display_hda.c $(INTEL_INTERVAL_CLAIM_SOURCES)
.PHONY: test-intel-hda-gpu
test-core: test-intel-hda-gpu
test-intel-hda-gpu: build/tests/intel-hda-gpu$(HOST_EXE)
	$(PYTHON) -m unittest discover -s tools -p test_intel_hda_gpu.py
build/tests/intel-hda-gpu$(HOST_EXE): tools/test_intel_hda_gpu.c tools/test_intel_interval_claim.c $(INTEL_INTERVAL_CLAIM_FIXTURES) $(INTEL_HDA_GPU_SOURCES) $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -DSRVROS_INTEL_PREPARE_RESET -Ikernel/include $< $(INTEL_HDA_GPU_SOURCES) -o $@

# Separate native HDA/GPU composition; no ordinary image enables it.
INTEL_JOINT_FLAGS := $(INTEL_REHOLD_FLAGS) -DSRVROS_INTEL_JOINT
build/intel-joint/main.o: kernel/src/main.c kernel/src/boot_system_init.inc $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(INTEL_JOINT_FLAGS) -c $< -o $@
build/intel-joint/probe.o: kernel/src/drivers/intel_display_probe.c kernel/src/drivers/intel_joint_trial.inc kernel/src/drivers/intel_hda_observer.inc kernel/src/drivers/intel_engine_rehold_trial.inc kernel/src/drivers/intel_gt_wake.inc kernel/src/drivers/intel_takeover_trial.inc kernel/src/drivers/intel_engine_prepare_trial.inc kernel/src/drivers/intel_pci_held_trial.inc kernel/src/drivers/intel_engine_held_reset_trial.inc kernel/src/drivers/intel_held_interval_trial.inc kernel/src/drivers/intel_completion_trial.inc $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -DSRVROS_AIR71_JOINT $(INTEL_JOINT_FLAGS) -c $< -o $@
build/intel-joint/requests.o: kernel/src/limine_requests.c $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(INTEL_JOINT_FLAGS) -c $< -o $@
build/intel-joint/interval.o: kernel/diagnostics/intel_held_interval.c $(ZIG) $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -c $< -o $@
build/intel-joint/rehold.o: kernel/diagnostics/intel_engine_rehold.c $(ZIG) $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -c $< -o $@
build/intel-joint/claim.o: kernel/diagnostics/intel_interval_claim.c $(ZIG) $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -c $< -o $@
build/intel-joint/joint.o: kernel/diagnostics/intel_hda_gpu.c $(ZIG) $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -c $< -o $@
build/intel-joint/page.o: kernel/diagnostics/intel_bdw_ggtt.c $(ZIG) $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -c $< -o $@

build/intel-joint/srvros.elf: build/intel-joint/page.o build/intel-joint/claim.o build/intel-joint/joint.o build/intel-joint/rehold.o build/intel-joint/main.o build/intel-joint/probe.o build/intel-joint/requests.o build/intel-joint/interval.o build/intel-held-reset/prepare.o build/intel-held-reset/reset.o build/intel-hda-owner/owner.o $(filter-out build/kernel/src/drivers/intel_hda_owner.c.o,$(INTEL_HELD_RESET_BASE)) kernel/linker.ld
	$(LD) $(LDFLAGS) $(filter %.o,$^) -o $@


build/tests/intel-joint-adapter$(HOST_EXE): tools/test_intel_joint_adapter.c tools/test_intel_display_probe.c kernel/src/drivers/intel_display_probe.c kernel/src/drivers/intel_gt_wake.inc kernel/src/drivers/intel_gt_boot.c kernel/src/drivers/intel_gt_access.c kernel/src/drivers/intel_engine_census.c kernel/src/drivers/intel_completion_trial.inc kernel/src/drivers/intel_completion_audit.c kernel/src/drivers/intel_takeover_preflight.c kernel/src/drivers/intel_engine_prepare.c kernel/src/drivers/intel_pci_held.c kernel/src/drivers/intel_pci_requester.c kernel/diagnostics/intel_engine_held_reset.c kernel/diagnostics/intel_held_interval.c kernel/diagnostics/intel_engine_rehold.c kernel/src/drivers/intel_joint_trial.inc kernel/diagnostics/intel_bdw_ggtt.c kernel/diagnostics/intel_interval_claim.c kernel/diagnostics/intel_hda_gpu.c kernel/src/drivers/intel_display_hda.c kernel/src/drivers/intel_hda_owner.c $(KERNEL_HEADERS) $(LIMINE_PROTOCOL_DIR)/.ready
	@mkdir -p $(@D)
	$(HOST_CC) -DSRVROS_AIR71_JOINT -DSRVROS_AIR71_HDA_OWNER -DSRVROS_INTEL_JOINT -DSRVROS_INTEL_WAKE_TRIAL -DSRVROS_INTEL_ENGINE_TRIAL -DSRVROS_INTEL_COMPLETION_TRIAL -DSRVROS_INTEL_TAKEOVER_PREFLIGHT -DSRVROS_INTEL_PREPARE_RESET -DSRVROS_INTEL_HELD_INTERVAL -DSRVROS_INTEL_REHOLD -DSRVROS_INTEL_HELD_REQUESTER -DSRVROS_INTEL_ENGINE_PREPARE -std=c11 -O2 -Wall -Wextra -Werror -I shared/include -I kernel/include -I $(LIMINE_PROTOCOL_DIR)/include $< kernel/src/drivers/intel_display_capture.c kernel/src/drivers/intel_display_backing.c kernel/src/drivers/intel_dma_observe.c kernel/src/drivers/intel_ggtt_window.c kernel/src/drivers/intel_gt_preflight.c kernel/src/drivers/intel_gt_firmware.c kernel/src/drivers/intel_gt_boot.c kernel/src/drivers/intel_gt_access.c kernel/src/drivers/intel_engine_census.c kernel/src/drivers/intel_completion_audit.c kernel/src/drivers/intel_takeover_preflight.c kernel/src/drivers/intel_engine_prepare.c kernel/src/drivers/intel_pci_held.c kernel/src/drivers/intel_pci_requester.c kernel/diagnostics/intel_engine_held_reset.c kernel/diagnostics/intel_held_interval.c kernel/diagnostics/intel_engine_rehold.c kernel/diagnostics/package_audit_core.c kernel/diagnostics/intel_bdw_ggtt.c kernel/diagnostics/intel_interval_claim.c kernel/diagnostics/intel_hda_gpu.c kernel/src/drivers/intel_display_hda.c kernel/src/drivers/intel_hda_owner.c -o $@

build/tests/boot-joint$(HOST_EXE): tools/test_boot_rehold.c tools/test_boot_system_init.c kernel/src/boot_system_init.inc kernel/src/drivers/intel_gt_boot.c $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -DSRVROS_INTEL_PREPARE_RESET -DSRVROS_INTEL_HELD_INTERVAL -DSRVROS_INTEL_REHOLD -DSRVROS_INTEL_JOINT -Ikernel/include $< kernel/src/drivers/intel_gt_boot.c -o $@

.PHONY: test-intel-joint
test-core: test-intel-joint
test-intel-joint: build/tests/intel-cache-probe$(HOST_EXE) build/tests/intel-handoff-probe$(HOST_EXE) build/tests/intel-joint-adapter$(HOST_EXE) build/tests/boot-joint$(HOST_EXE) build/tests/intel-gt-boot$(HOST_EXE)
	$(PYTHON) -m unittest discover -s tools -p test_intel_joint.py
	build/tests/boot-joint$(HOST_EXE)

# One original-claim GPU requester hold, separate from address transfer.
INTEL_GPU_HOLD_SOURCES := kernel/diagnostics/intel_gpu_requester_hold.c kernel/src/drivers/intel_pci_requester.c $(INTEL_INTERVAL_CLAIM_SOURCES)
.PHONY: test-intel-gpu-hold
test-core: test-intel-gpu-hold
build/tests/intel-gpu-hold$(HOST_EXE): tools/test_intel_gpu_hold.c tools/test_intel_interval_claim.c $(INTEL_INTERVAL_CLAIM_FIXTURES) $(INTEL_GPU_HOLD_SOURCES) $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -DSRVROS_INTEL_PREPARE_RESET -Ikernel/include $< $(INTEL_GPU_HOLD_SOURCES) -o $@
test-intel-gpu-hold: build/tests/intel-gpu-hold$(HOST_EXE)
	$(PYTHON) -m unittest discover -s tools -p test_intel_gpu_hold.py

build/tests/intel-gpu-hold-adapter$(HOST_EXE): tools/test_intel_gpu_hold_adapter.c tools/test_intel_joint_adapter.c tools/test_intel_display_probe.c kernel/src/drivers/intel_display_probe.c kernel/src/drivers/intel_gt_wake.inc kernel/src/drivers/intel_gt_boot.c kernel/src/drivers/intel_gt_access.c kernel/src/drivers/intel_engine_census.c kernel/src/drivers/intel_completion_trial.inc kernel/src/drivers/intel_completion_audit.c kernel/src/drivers/intel_takeover_preflight.c kernel/src/drivers/intel_engine_prepare.c kernel/src/drivers/intel_pci_held.c kernel/src/drivers/intel_pci_requester.c kernel/diagnostics/intel_engine_held_reset.c kernel/diagnostics/intel_held_interval.c kernel/diagnostics/intel_engine_rehold.c kernel/src/drivers/intel_gpu_hold_trial.inc kernel/src/drivers/intel_joint_trial.inc kernel/diagnostics/intel_bdw_ggtt.c kernel/diagnostics/intel_gpu_requester_hold.c kernel/diagnostics/intel_interval_claim.c kernel/diagnostics/intel_hda_gpu.c kernel/src/drivers/intel_display_hda.c kernel/src/drivers/intel_hda_owner.c $(KERNEL_HEADERS) $(LIMINE_PROTOCOL_DIR)/.ready
	@mkdir -p $(@D)
	$(HOST_CC) -DSRVROS_AIR71_JOINT -DSRVROS_AIR71_GPU_HOLD -DSRVROS_AIR71_HDA_OWNER -DSRVROS_INTEL_GPU_HOLD -DSRVROS_INTEL_JOINT -DSRVROS_INTEL_WAKE_TRIAL -DSRVROS_INTEL_ENGINE_TRIAL -DSRVROS_INTEL_COMPLETION_TRIAL -DSRVROS_INTEL_TAKEOVER_PREFLIGHT -DSRVROS_INTEL_PREPARE_RESET -DSRVROS_INTEL_HELD_INTERVAL -DSRVROS_INTEL_REHOLD -DSRVROS_INTEL_HELD_REQUESTER -DSRVROS_INTEL_ENGINE_PREPARE -std=c11 -O2 -Wall -Wextra -Werror -I shared/include -I kernel/include -I $(LIMINE_PROTOCOL_DIR)/include $< kernel/src/drivers/intel_display_capture.c kernel/src/drivers/intel_display_backing.c kernel/src/drivers/intel_dma_observe.c kernel/src/drivers/intel_ggtt_window.c kernel/src/drivers/intel_gt_preflight.c kernel/src/drivers/intel_gt_firmware.c kernel/src/drivers/intel_gt_boot.c kernel/src/drivers/intel_gt_access.c kernel/src/drivers/intel_engine_census.c kernel/src/drivers/intel_completion_audit.c kernel/src/drivers/intel_takeover_preflight.c kernel/src/drivers/intel_engine_prepare.c kernel/src/drivers/intel_pci_held.c kernel/src/drivers/intel_pci_requester.c kernel/diagnostics/intel_engine_held_reset.c kernel/diagnostics/intel_held_interval.c kernel/diagnostics/intel_engine_rehold.c kernel/diagnostics/package_audit_core.c kernel/diagnostics/intel_bdw_ggtt.c kernel/diagnostics/intel_gpu_requester_hold.c kernel/diagnostics/intel_interval_claim.c kernel/diagnostics/intel_hda_gpu.c kernel/src/drivers/intel_display_hda.c kernel/src/drivers/intel_hda_owner.c -o $@


INTEL_GPU_HOLD_FLAGS := $(INTEL_JOINT_FLAGS) -DSRVROS_INTEL_GPU_HOLD
build/intel-gpu-hold/main.o: kernel/src/main.c kernel/src/boot_system_init.inc $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(INTEL_GPU_HOLD_FLAGS) -c $< -o $@
build/intel-gpu-hold/probe.o: kernel/src/drivers/intel_display_probe.c kernel/src/drivers/intel_gpu_hold_trial.inc $(wildcard kernel/src/drivers/*.inc) $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -DSRVROS_AIR71_JOINT -DSRVROS_AIR71_GPU_HOLD $(INTEL_GPU_HOLD_FLAGS) -c $< -o $@
build/intel-gpu-hold/requests.o: kernel/src/limine_requests.c $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(INTEL_GPU_HOLD_FLAGS) -c $< -o $@
build/intel-gpu-hold/hold.o: kernel/diagnostics/intel_gpu_requester_hold.c $(ZIG) $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -c $< -o $@
build/intel-gpu-hold/srvros.elf: build/intel-gpu-hold/main.o build/intel-gpu-hold/probe.o build/intel-gpu-hold/requests.o build/intel-gpu-hold/hold.o build/intel-joint/page.o build/intel-joint/claim.o build/intel-joint/joint.o build/intel-joint/rehold.o build/intel-joint/interval.o build/intel-held-reset/prepare.o build/intel-held-reset/reset.o build/intel-hda-owner/owner.o $(filter-out build/kernel/src/drivers/intel_hda_owner.c.o,$(INTEL_HELD_RESET_BASE)) kernel/linker.ld
	$(LD) $(LDFLAGS) $(filter %.o,$^) -o $@
.PHONY: test-intel-gpu-hold-adapter
test-core: test-intel-gpu-hold-adapter
test-intel-gpu-hold-adapter: build/tests/intel-cache-probe$(HOST_EXE) build/tests/intel-handoff-probe$(HOST_EXE) build/tests/intel-gpu-hold-adapter$(HOST_EXE) build/tests/boot-gpu-hold$(HOST_EXE)
	$(PYTHON) -m unittest discover -s tools -p test_intel_gpu_hold_adapter.py
	build/tests/boot-gpu-hold$(HOST_EXE)

build/tests/boot-gpu-hold$(HOST_EXE): tools/test_boot_rehold.c tools/test_boot_system_init.c kernel/src/boot_system_init.inc kernel/src/drivers/intel_gt_boot.c $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -DSRVROS_INTEL_PREPARE_RESET -DSRVROS_INTEL_HELD_INTERVAL -DSRVROS_INTEL_REHOLD -DSRVROS_INTEL_JOINT -DSRVROS_INTEL_GPU_HOLD -Ikernel/include $< kernel/src/drivers/intel_gt_boot.c -o $@

# Separate original-HDA-owner BCS shutdown, without interval/reset/requester writers.
INTEL_HDA_SHUTDOWN_FLAGS := -DSRVROS_INTEL_HDA_SHUTDOWN -DSRVROS_INTEL_WAKE_TRIAL -DSRVROS_INTEL_ENGINE_TRIAL -DSRVROS_INTEL_BLITTER_TRIAL -DSRVROS_INTEL_SHUTDOWN_TRIAL
build/intel-hda-shutdown/main.o: kernel/src/main.c kernel/src/boot_system_init.inc $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(INTEL_HDA_SHUTDOWN_FLAGS) -c $< -o $@
build/intel-hda-shutdown/probe.o: kernel/src/drivers/intel_display_probe.c $(wildcard kernel/src/drivers/*.inc) $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(INTEL_HDA_SHUTDOWN_FLAGS) -c $< -o $@
build/intel-hda-shutdown/requests.o: kernel/src/limine_requests.c $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(INTEL_HDA_SHUTDOWN_FLAGS) -c $< -o $@
build/intel-hda-shutdown/srvros.elf: build/intel-hda-shutdown/main.o build/intel-hda-shutdown/probe.o build/intel-hda-shutdown/requests.o build/intel-joint/joint.o $(filter-out build/kernel/src/main.c.o,$(INTEL_WAKE_BASE)) kernel/linker.ld
	$(LD) $(LDFLAGS) $(filter %.o,$^) -o $@
INTEL_HDA_SHUTDOWN_HOST_SOURCES := kernel/src/drivers/intel_display_capture.c kernel/src/drivers/intel_display_backing.c kernel/src/drivers/intel_dma_observe.c kernel/src/drivers/intel_ggtt_window.c kernel/src/drivers/intel_gt_preflight.c kernel/src/drivers/intel_gt_firmware.c kernel/src/drivers/intel_gt_boot.c kernel/src/drivers/intel_gt_access.c kernel/src/drivers/intel_engine_census.c kernel/src/drivers/intel_blitter.c kernel/diagnostics/package_audit_core.c kernel/diagnostics/intel_hda_gpu.c kernel/src/drivers/intel_display_hda.c kernel/src/drivers/intel_hda_owner.c
build/tests/intel-hda-shutdown-adapter$(HOST_EXE): tools/test_intel_hda_shutdown_adapter.c tools/test_intel_display_probe.c kernel/src/drivers/intel_display_probe.c $(wildcard kernel/src/drivers/*.inc) $(INTEL_HDA_SHUTDOWN_HOST_SOURCES) $(KERNEL_HEADERS) $(LIMINE_PROTOCOL_DIR)/.ready
	@mkdir -p $(@D)
	$(HOST_CC) -DSRVROS_INTEL_HDA_SHUTDOWN -DSRVROS_INTEL_WAKE_TRIAL -DSRVROS_INTEL_ENGINE_TRIAL -DSRVROS_INTEL_BLITTER_TRIAL -DSRVROS_INTEL_SHUTDOWN_TRIAL -std=c11 -O2 -Wall -Wextra -Werror -I shared/include -I kernel/include -I $(LIMINE_PROTOCOL_DIR)/include $< $(INTEL_HDA_SHUTDOWN_HOST_SOURCES) -o $@

.PHONY: test-intel-hda-shutdown
test-core: test-intel-hda-shutdown
build/tests/boot-hda-shutdown$(HOST_EXE): tools/test_boot_hda_shutdown.c tools/test_boot_system_init.c kernel/src/boot_system_init.inc kernel/src/drivers/intel_gt_boot.c $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -DSRVROS_INTEL_HDA_SHUTDOWN -Ikernel/include $< kernel/src/drivers/intel_gt_boot.c -o $@
test-intel-hda-shutdown: build/tests/intel-hda-shutdown-adapter$(HOST_EXE) build/tests/boot-hda-shutdown$(HOST_EXE) build/tests/intel-gt-boot$(HOST_EXE) build/tests/intel-cache-probe$(HOST_EXE) build/tests/intel-handoff-probe$(HOST_EXE)
	$(PYTHON) -m unittest discover -s tools -p test_intel_hda_shutdown.py
	build/tests/boot-hda-shutdown$(HOST_EXE)


# Same original owner: zero-store BCS child before existing reset admission.
INTEL_JOINT_ADMIT_FLAGS := $(INTEL_JOINT_FLAGS) -DSRVROS_INTEL_JOINT_ADMIT
build/intel-joint-admit/main.o: kernel/src/main.c kernel/src/boot_system_init.inc $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(INTEL_JOINT_ADMIT_FLAGS) -c $< -o $@
build/intel-joint-admit/probe.o: kernel/src/drivers/intel_display_probe.c $(wildcard kernel/src/drivers/*.inc) $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(INTEL_JOINT_ADMIT_FLAGS) -c $< -o $@
build/intel-joint-admit/requests.o: kernel/src/limine_requests.c $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(INTEL_JOINT_ADMIT_FLAGS) -c $< -o $@
build/intel-joint-admit/entry.o: kernel/diagnostics/intel_entry_admit.c $(ZIG) $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -c $< -o $@
build/intel-joint-admit/srvros.elf: build/intel-joint-admit/main.o build/intel-joint-admit/probe.o build/intel-joint-admit/requests.o build/intel-joint-admit/entry.o build/intel-joint/page.o build/intel-joint/claim.o build/intel-joint/joint.o build/intel-joint/rehold.o build/intel-joint/interval.o build/intel-held-reset/prepare.o build/intel-held-reset/reset.o $(INTEL_HELD_RESET_BASE) kernel/linker.ld
	$(LD) $(LDFLAGS) $(filter %.o,$^) -o $@
INTEL_JOINT_ADMIT_HOST_SOURCES := kernel/diagnostics/intel_entry_admit.c kernel/src/drivers/intel_blitter.c kernel/src/drivers/intel_display_capture.c kernel/src/drivers/intel_display_backing.c kernel/src/drivers/intel_dma_observe.c kernel/src/drivers/intel_ggtt_window.c kernel/src/drivers/intel_gt_preflight.c kernel/src/drivers/intel_gt_firmware.c kernel/src/drivers/intel_gt_boot.c kernel/src/drivers/intel_gt_access.c kernel/src/drivers/intel_engine_census.c kernel/src/drivers/intel_completion_audit.c kernel/src/drivers/intel_takeover_preflight.c kernel/src/drivers/intel_engine_prepare.c kernel/src/drivers/intel_pci_held.c kernel/src/drivers/intel_pci_requester.c kernel/diagnostics/intel_engine_held_reset.c kernel/diagnostics/intel_held_interval.c kernel/diagnostics/intel_engine_rehold.c kernel/diagnostics/package_audit_core.c kernel/diagnostics/intel_bdw_ggtt.c kernel/diagnostics/intel_interval_claim.c kernel/diagnostics/intel_hda_gpu.c kernel/src/drivers/intel_display_hda.c kernel/src/drivers/intel_hda_owner.c
build/tests/intel-joint-admit-adapter$(HOST_EXE): tools/test_intel_joint_admit_adapter.c tools/test_intel_joint_adapter.c tools/test_intel_display_probe.c kernel/src/drivers/intel_display_probe.c $(wildcard kernel/src/drivers/*.inc) $(INTEL_JOINT_ADMIT_HOST_SOURCES) $(KERNEL_HEADERS) $(LIMINE_PROTOCOL_DIR)/.ready
	@mkdir -p $(@D)
	$(HOST_CC) -DSRVROS_INTEL_JOINT_ADMIT -DSRVROS_INTEL_JOINT -DSRVROS_INTEL_WAKE_TRIAL -DSRVROS_INTEL_ENGINE_TRIAL -DSRVROS_INTEL_COMPLETION_TRIAL -DSRVROS_INTEL_TAKEOVER_PREFLIGHT -DSRVROS_INTEL_PREPARE_RESET -DSRVROS_INTEL_HELD_INTERVAL -DSRVROS_INTEL_REHOLD -DSRVROS_INTEL_HELD_REQUESTER -DSRVROS_INTEL_ENGINE_PREPARE -std=c11 -O2 -Wall -Wextra -Werror -I shared/include -I kernel/include -I $(LIMINE_PROTOCOL_DIR)/include $< $(INTEL_JOINT_ADMIT_HOST_SOURCES) -o $@

.PHONY: test-intel-joint-admit
test-core: test-intel-joint-admit
build/tests/boot-joint-admit$(HOST_EXE): tools/test_boot_rehold.c tools/test_boot_system_init.c kernel/src/boot_system_init.inc kernel/src/drivers/intel_gt_boot.c $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror $(INTEL_JOINT_ADMIT_FLAGS) -Ikernel/include $< kernel/src/drivers/intel_gt_boot.c -o $@
test-intel-joint-admit: build/tests/intel-joint-admit-adapter$(HOST_EXE) build/tests/boot-joint-admit$(HOST_EXE) build/tests/intel-gt-boot$(HOST_EXE)
	$(PYTHON) -m unittest discover -s tools -p test_intel_entry_admission.py
	build/tests/boot-joint-admit$(HOST_EXE)


# Original HDA owner, actual enabled BCS transition, fresh full census; no reset.
INTEL_RING_TRANSITION_FLAGS := -DSRVROS_INTEL_RING_TRANSITION -DSRVROS_INTEL_WAKE_TRIAL -DSRVROS_INTEL_ENGINE_TRIAL -DSRVROS_INTEL_COMPLETION_TRIAL
build/intel-ring-transition/main.o: kernel/src/main.c kernel/src/boot_system_init.inc $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(INTEL_RING_TRANSITION_FLAGS) -c $< -o $@
build/intel-ring-transition/probe.o: kernel/src/drivers/intel_display_probe.c $(wildcard kernel/src/drivers/*.inc) $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(INTEL_RING_TRANSITION_FLAGS) -c $< -o $@
build/intel-ring-transition/requests.o: kernel/src/limine_requests.c $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(INTEL_RING_TRANSITION_FLAGS) -c $< -o $@
build/intel-ring-transition/transition.o: kernel/diagnostics/intel_ring_transition.c $(ZIG) $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -c $< -o $@
build/intel-ring-transition/srvros.elf: build/intel-ring-transition/main.o build/intel-ring-transition/probe.o build/intel-ring-transition/requests.o build/intel-ring-transition/transition.o build/intel-joint/joint.o $(filter-out build/kernel/src/main.c.o,$(INTEL_WAKE_BASE)) kernel/linker.ld
	$(LD) $(LDFLAGS) $(filter %.o,$^) -o $@
INTEL_RING_TRANSITION_HOST_SOURCES := $(INTEL_HDA_SHUTDOWN_HOST_SOURCES) kernel/src/drivers/intel_completion_audit.c kernel/diagnostics/intel_ring_transition.c
build/tests/intel-ring-transition-adapter$(HOST_EXE): tools/test_intel_ring_transition_adapter.c tools/test_intel_display_probe.c kernel/src/drivers/intel_display_probe.c $(wildcard kernel/src/drivers/*.inc) $(INTEL_RING_TRANSITION_HOST_SOURCES) $(KERNEL_HEADERS) $(LIMINE_PROTOCOL_DIR)/.ready
	@mkdir -p $(@D)
	$(HOST_CC) $(INTEL_RING_TRANSITION_FLAGS) -std=c11 -O2 -Wall -Wextra -Werror -I shared/include -I kernel/include -I $(LIMINE_PROTOCOL_DIR)/include $< $(INTEL_RING_TRANSITION_HOST_SOURCES) -o $@
build/tests/boot-ring-transition$(HOST_EXE): tools/test_boot_ring_transition.c tools/test_boot_system_init.c kernel/src/boot_system_init.inc kernel/src/drivers/intel_gt_boot.c $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(HOST_CC) $(INTEL_RING_TRANSITION_FLAGS) -std=c11 -O2 -Wall -Wextra -Werror -Ikernel/include $< kernel/src/drivers/intel_gt_boot.c -o $@
.PHONY: test-intel-ring-transition
test-core: test-intel-ring-transition
test-intel-ring-transition: build/tests/intel-ring-transition-adapter$(HOST_EXE) build/tests/boot-ring-transition$(HOST_EXE) build/tests/intel-gt-boot$(HOST_EXE)
	$(PYTHON) -m unittest discover -s tools -p test_intel_ring_transition.py
	build/tests/boot-ring-transition$(HOST_EXE)

# Distinct state-aware entry: branch-specific observation vs enabled writer.
INTEL_RING_ENTRY_FLAGS := $(INTEL_RING_TRANSITION_FLAGS) -DSRVROS_INTEL_RING_ENTRY
build/intel-ring-entry/main.o: kernel/src/main.c kernel/src/boot_system_init.inc $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(INTEL_RING_ENTRY_FLAGS) -c $< -o $@
build/intel-ring-entry/probe.o: kernel/src/drivers/intel_display_probe.c $(wildcard kernel/src/drivers/*.inc) $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -DSRVROS_AIR71_RING_ENTRY $(INTEL_RING_ENTRY_FLAGS) -c $< -o $@
build/intel-ring-entry/requests.o: kernel/src/limine_requests.c $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(INTEL_RING_ENTRY_FLAGS) -c $< -o $@
build/intel-ring-entry/srvros.elf: build/intel-ring-entry/main.o build/intel-ring-entry/probe.o build/intel-ring-entry/requests.o build/intel-ring-transition/transition.o build/intel-joint/joint.o build/intel-hda-owner/owner.o $(filter-out build/kernel/src/main.c.o,$(HDA_OWNER_BASE)) kernel/linker.ld
	$(LD) $(LDFLAGS) $(filter %.o,$^) -o $@
build/tests/intel-ring-entry-adapter$(HOST_EXE): tools/test_intel_ring_transition_adapter.c tools/test_intel_display_probe.c kernel/src/drivers/intel_display_probe.c $(wildcard kernel/src/drivers/*.inc) $(INTEL_RING_TRANSITION_HOST_SOURCES) $(KERNEL_HEADERS) $(LIMINE_PROTOCOL_DIR)/.ready
	@mkdir -p $(@D)
	$(HOST_CC) -DSRVROS_AIR71_RING_ENTRY -DSRVROS_AIR71_HDA_OWNER $(INTEL_RING_ENTRY_FLAGS) -std=c11 -O2 -Wall -Wextra -Werror -I shared/include -I kernel/include -I $(LIMINE_PROTOCOL_DIR)/include $< $(INTEL_RING_TRANSITION_HOST_SOURCES) -o $@
build/tests/boot-ring-entry$(HOST_EXE): tools/test_boot_ring_entry.c tools/test_boot_system_init.c kernel/src/boot_system_init.inc kernel/src/drivers/intel_gt_boot.c $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(HOST_CC) $(INTEL_RING_ENTRY_FLAGS) -std=c11 -O2 -Wall -Wextra -Werror -Ikernel/include $< kernel/src/drivers/intel_gt_boot.c -o $@
.PHONY: test-intel-ring-entry
test-core: test-intel-ring-entry
test-intel-ring-entry: build/tests/intel-ring-entry-adapter$(HOST_EXE) build/tests/boot-ring-entry$(HOST_EXE) build/tests/intel-gt-boot$(HOST_EXE) build/tests/intel-cache-probe$(HOST_EXE) build/tests/intel-handoff-probe$(HOST_EXE)
	$(PYTHON) -m unittest discover -s tools -p test_intel_ring_entry.py
	build/tests/boot-ring-entry$(HOST_EXE)

# State-aware entry then existing zero-geometry reset under the original owner.
INTEL_RING_RESET_FLAGS := $(INTEL_JOINT_FLAGS) -DSRVROS_INTEL_RING_RESET
build/intel-ring-reset/main.o: kernel/src/main.c kernel/src/boot_system_init.inc $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(INTEL_RING_RESET_FLAGS) -c $< -o $@
build/intel-ring-reset/probe.o: kernel/src/drivers/intel_display_probe.c $(wildcard kernel/src/drivers/*.inc) $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(INTEL_RING_RESET_FLAGS) -c $< -o $@
build/intel-ring-reset/requests.o: kernel/src/limine_requests.c $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(INTEL_RING_RESET_FLAGS) -c $< -o $@
build/intel-ring-reset/handoff.o: kernel/diagnostics/intel_ring_reset.c $(ZIG) $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -c $< -o $@
build/intel-ring-reset/srvros.elf: build/intel-ring-reset/main.o build/intel-ring-reset/probe.o build/intel-ring-reset/requests.o build/intel-ring-reset/handoff.o build/intel-ring-transition/transition.o build/intel-joint/page.o build/intel-joint/claim.o build/intel-joint/joint.o build/intel-joint/rehold.o build/intel-joint/interval.o build/intel-held-reset/prepare.o build/intel-held-reset/reset.o $(INTEL_HELD_RESET_BASE) kernel/linker.ld
	$(LD) $(LDFLAGS) $(filter %.o,$^) -o $@

INTEL_RING_RESET_HOST_SOURCES := $(filter-out kernel/diagnostics/intel_entry_admit.c,$(INTEL_JOINT_ADMIT_HOST_SOURCES)) kernel/diagnostics/intel_ring_transition.c kernel/diagnostics/intel_ring_reset.c
build/tests/intel-ring-reset-adapter$(HOST_EXE): tools/test_intel_ring_reset_adapter.c tools/test_intel_ring_transition_adapter.c tools/test_intel_joint_adapter.c tools/test_intel_display_probe.c kernel/src/drivers/intel_display_probe.c $(wildcard kernel/src/drivers/*.inc) $(INTEL_RING_RESET_HOST_SOURCES) $(KERNEL_HEADERS) $(LIMINE_PROTOCOL_DIR)/.ready
	@mkdir -p $(@D)
	$(HOST_CC) $(INTEL_RING_RESET_FLAGS) -std=c11 -O2 -Wall -Wextra -Werror -I shared/include -I kernel/include -I $(LIMINE_PROTOCOL_DIR)/include $< $(INTEL_RING_RESET_HOST_SOURCES) -o $@
build/tests/boot-ring-reset$(HOST_EXE): tools/test_boot_ring_reset.c tools/test_boot_system_init.c kernel/src/boot_system_init.inc kernel/src/drivers/intel_gt_boot.c $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(HOST_CC) $(INTEL_RING_RESET_FLAGS) -std=c11 -O2 -Wall -Wextra -Werror -Ikernel/include $< kernel/src/drivers/intel_gt_boot.c -o $@
.PHONY: test-intel-ring-reset
test-core: test-intel-ring-reset
test-intel-ring-reset: build/tests/intel-ring-reset-adapter$(HOST_EXE) build/tests/boot-ring-reset$(HOST_EXE) build/tests/intel-gt-boot$(HOST_EXE) build/tests/intel-cache-probe$(HOST_EXE) build/tests/intel-handoff-probe$(HOST_EXE)
	$(PYTHON) -m unittest discover -s tools -p test_intel_ring_reset.py
	build/tests/boot-ring-reset$(HOST_EXE)


# Original entry/reset plus original-claim requester inhibition/restoration.
INTEL_ENTRY_REQUESTER_FLAGS := $(INTEL_RING_RESET_FLAGS) -DSRVROS_INTEL_ENTRY_REQUESTER -DSRVROS_INTEL_GPU_HOLD
build/intel-entry-requester/main.o: kernel/src/main.c kernel/src/boot_system_init.inc $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(INTEL_ENTRY_REQUESTER_FLAGS) -c $< -o $@
build/intel-entry-requester/probe.o: kernel/src/drivers/intel_display_probe.c $(wildcard kernel/src/drivers/*.inc) $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(INTEL_ENTRY_REQUESTER_FLAGS) -c $< -o $@
build/intel-entry-requester/requests.o: kernel/src/limine_requests.c $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(INTEL_ENTRY_REQUESTER_FLAGS) -c $< -o $@
build/intel-entry-requester/srvros.elf: build/intel-entry-requester/main.o build/intel-entry-requester/probe.o build/intel-entry-requester/requests.o build/intel-ring-reset/handoff.o build/intel-ring-transition/transition.o build/intel-gpu-hold/hold.o build/intel-joint/page.o build/intel-joint/claim.o build/intel-joint/joint.o build/intel-joint/rehold.o build/intel-joint/interval.o build/intel-held-reset/prepare.o build/intel-held-reset/reset.o $(INTEL_HELD_RESET_BASE) kernel/linker.ld
	$(LD) $(LDFLAGS) $(filter %.o,$^) -o $@
build/tests/intel-entry-requester-adapter$(HOST_EXE): tools/test_intel_entry_requester_adapter.c tools/test_intel_ring_reset_adapter.c tools/test_intel_ring_transition_adapter.c tools/test_intel_joint_adapter.c tools/test_intel_display_probe.c kernel/src/drivers/intel_display_probe.c $(wildcard kernel/src/drivers/*.inc) $(INTEL_RING_RESET_HOST_SOURCES) kernel/diagnostics/intel_gpu_requester_hold.c $(KERNEL_HEADERS) $(LIMINE_PROTOCOL_DIR)/.ready
	@mkdir -p $(@D)
	$(HOST_CC) $(INTEL_ENTRY_REQUESTER_FLAGS) -std=c11 -O2 -Wall -Wextra -Werror -I shared/include -I kernel/include -I $(LIMINE_PROTOCOL_DIR)/include $< $(INTEL_RING_RESET_HOST_SOURCES) kernel/diagnostics/intel_gpu_requester_hold.c -o $@

build/tests/boot-entry-requester$(HOST_EXE): tools/test_boot_entry_requester.c tools/test_boot_system_init.c kernel/src/boot_system_init.inc kernel/src/drivers/intel_gt_boot.c $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(HOST_CC) $(INTEL_ENTRY_REQUESTER_FLAGS) -std=c11 -O2 -Wall -Wextra -Werror -Ikernel/include $< kernel/src/drivers/intel_gt_boot.c -o $@
.PHONY: test-intel-entry-requester
test-core: test-intel-entry-requester
test-intel-entry-requester: build/tests/intel-entry-requester-adapter$(HOST_EXE) build/tests/boot-entry-requester$(HOST_EXE) build/tests/intel-gt-boot$(HOST_EXE) build/tests/intel-cache-probe$(HOST_EXE) build/tests/intel-handoff-probe$(HOST_EXE)
	$(PYTHON) -m unittest discover -s tools -p test_intel_entry_requester.py
	build/tests/boot-entry-requester$(HOST_EXE)

# Separate original nonzero-geometry reset lifetime; legacy gates unchanged.
INTEL_NONZERO_RESET_FLAGS := $(INTEL_RING_ENTRY_FLAGS) -DSRVROS_INTEL_NONZERO_RESET
build/intel-nonzero-reset/main.o: kernel/src/main.c kernel/src/boot_system_init.inc $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(INTEL_NONZERO_RESET_FLAGS) -c $< -o $@
build/intel-nonzero-reset/probe.o: kernel/src/drivers/intel_display_probe.c $(wildcard kernel/src/drivers/*.inc) $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(INTEL_NONZERO_RESET_FLAGS) -c $< -o $@
build/intel-nonzero-reset/requests.o: kernel/src/limine_requests.c $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(INTEL_NONZERO_RESET_FLAGS) -c $< -o $@
build/intel-nonzero-reset/reset.o: kernel/diagnostics/intel_nonzero_reset.c $(ZIG) $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -c $< -o $@
build/intel-nonzero-reset/srvros.elf: build/intel-nonzero-reset/main.o build/intel-nonzero-reset/probe.o build/intel-nonzero-reset/requests.o build/intel-nonzero-reset/reset.o build/intel-ring-transition/transition.o build/intel-joint/joint.o $(filter-out build/kernel/src/main.c.o,$(INTEL_WAKE_BASE)) kernel/linker.ld
	$(LD) $(LDFLAGS) $(filter %.o,$^) -o $@
build/tests/intel-nonzero-reset-adapter$(HOST_EXE): tools/test_intel_nonzero_reset_adapter.c tools/test_intel_ring_transition_adapter.c tools/test_intel_display_probe.c kernel/src/drivers/intel_display_probe.c $(wildcard kernel/src/drivers/*.inc) $(INTEL_RING_TRANSITION_HOST_SOURCES) kernel/diagnostics/intel_nonzero_reset.c $(KERNEL_HEADERS) $(LIMINE_PROTOCOL_DIR)/.ready
	@mkdir -p $(@D)
	$(HOST_CC) $(INTEL_NONZERO_RESET_FLAGS) -std=c11 -O2 -Wall -Wextra -Werror -I shared/include -I kernel/include -I $(LIMINE_PROTOCOL_DIR)/include $< $(INTEL_RING_TRANSITION_HOST_SOURCES) kernel/diagnostics/intel_nonzero_reset.c -o $@

build/tests/boot-nonzero-reset$(HOST_EXE): tools/test_boot_nonzero_reset.c tools/test_boot_system_init.c kernel/src/boot_system_init.inc kernel/src/drivers/intel_gt_boot.c $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(HOST_CC) $(INTEL_NONZERO_RESET_FLAGS) -std=c11 -O2 -Wall -Wextra -Werror -Ikernel/include $< kernel/src/drivers/intel_gt_boot.c -o $@
.PHONY: test-intel-nonzero-reset
test-core: test-intel-nonzero-reset
test-intel-nonzero-reset: build/tests/intel-nonzero-reset-adapter$(HOST_EXE) build/tests/boot-nonzero-reset$(HOST_EXE)
	$(PYTHON) -m unittest discover -s tools -p test_intel_nonzero_reset.py
	build/tests/boot-nonzero-reset$(HOST_EXE)

# Separate original nonzero-geometry reset lifetime; legacy gates unchanged.
INTEL_NONZERO_SOURCE_FLAGS := $(INTEL_NONZERO_RESET_FLAGS) -DSRVROS_INTEL_NONZERO_SOURCE
build/intel-nonzero-source/main.o: kernel/src/main.c kernel/src/boot_system_init.inc $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(INTEL_NONZERO_SOURCE_FLAGS) -c $< -o $@
build/intel-nonzero-source/probe.o: kernel/src/drivers/intel_display_probe.c $(wildcard kernel/src/drivers/*.inc) $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(INTEL_NONZERO_SOURCE_FLAGS) -c $< -o $@
build/intel-nonzero-source/requests.o: kernel/src/limine_requests.c $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(INTEL_NONZERO_SOURCE_FLAGS) -c $< -o $@
build/intel-nonzero-source/reset.o: kernel/diagnostics/intel_nonzero_reset.c $(ZIG) $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -c $< -o $@
build/intel-nonzero-source/srvros.elf: build/intel-nonzero-source/main.o build/intel-nonzero-source/probe.o build/intel-nonzero-source/requests.o build/intel-nonzero-source/reset.o build/intel-nonzero-source/source.o build/intel-ring-transition/transition.o build/intel-joint/joint.o $(filter-out build/kernel/src/main.c.o,$(INTEL_WAKE_BASE)) kernel/linker.ld
	$(LD) $(LDFLAGS) $(filter %.o,$^) -o $@
build/tests/intel-nonzero-source-adapter$(HOST_EXE): tools/test_intel_nonzero_source_adapter.c tools/test_intel_nonzero_reset_adapter.c tools/test_intel_ring_transition_adapter.c tools/test_intel_display_probe.c kernel/src/drivers/intel_display_probe.c $(wildcard kernel/src/drivers/*.inc) $(INTEL_RING_TRANSITION_HOST_SOURCES) kernel/diagnostics/intel_nonzero_reset.c kernel/diagnostics/intel_nonzero_source.c $(KERNEL_HEADERS) $(LIMINE_PROTOCOL_DIR)/.ready
	@mkdir -p $(@D)
	$(HOST_CC) $(INTEL_NONZERO_SOURCE_FLAGS) -std=c11 -O2 -Wall -Wextra -Werror -I shared/include -I kernel/include -I $(LIMINE_PROTOCOL_DIR)/include $< $(INTEL_RING_TRANSITION_HOST_SOURCES) kernel/diagnostics/intel_nonzero_reset.c kernel/diagnostics/intel_nonzero_source.c -o $@

build/tests/boot-nonzero-source$(HOST_EXE): tools/test_boot_nonzero_source.c tools/test_boot_system_init.c kernel/src/boot_system_init.inc kernel/src/drivers/intel_gt_boot.c $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(HOST_CC) $(INTEL_NONZERO_SOURCE_FLAGS) -std=c11 -O2 -Wall -Wextra -Werror -Ikernel/include $< kernel/src/drivers/intel_gt_boot.c -o $@
.PHONY: test-intel-nonzero-source
test-core: test-intel-nonzero-source
test-intel-nonzero-source: build/tests/intel-nonzero-source-adapter$(HOST_EXE) build/tests/boot-nonzero-source$(HOST_EXE)
	$(PYTHON) -m unittest discover -s tools -p test_intel_nonzero_source.py
	build/tests/boot-nonzero-source$(HOST_EXE)

build/intel-nonzero-source/source.o: kernel/diagnostics/intel_nonzero_source.c $(ZIG) $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -c $< -o $@


# Own state-aware startup image; no legacy gate is compiled with this mode.
INTEL_STARTUP_SOURCE_FLAGS := $(INTEL_NONZERO_SOURCE_FLAGS) -DSRVROS_INTEL_STARTUP_SOURCE
build/intel-startup-source/main.o: kernel/src/main.c kernel/src/boot_system_init.inc $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(INTEL_STARTUP_SOURCE_FLAGS) -c $< -o $@
build/intel-startup-source/probe.o: kernel/src/drivers/intel_display_probe.c $(wildcard kernel/src/drivers/*.inc) $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(INTEL_STARTUP_SOURCE_FLAGS) -c $< -o $@
build/intel-startup-source/requests.o: kernel/src/limine_requests.c $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(INTEL_STARTUP_SOURCE_FLAGS) -c $< -o $@
build/intel-startup-source/reset.o: kernel/diagnostics/intel_nonzero_reset.c $(ZIG) $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(INTEL_STARTUP_SOURCE_FLAGS) -c $< -o $@
build/intel-startup-source/source.o: kernel/diagnostics/intel_nonzero_source.c $(ZIG) $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(INTEL_STARTUP_SOURCE_FLAGS) -c $< -o $@
build/intel-startup-source/srvros.elf: build/intel-startup-source/main.o build/intel-startup-source/probe.o build/intel-startup-source/requests.o build/intel-startup-source/reset.o build/intel-startup-source/source.o build/intel-ring-transition/transition.o build/intel-joint/joint.o $(filter-out build/kernel/src/main.c.o,$(INTEL_WAKE_BASE)) kernel/linker.ld
	$(LD) $(LDFLAGS) $(filter %.o,$^) -o $@
build/tests/intel-startup-source-adapter$(HOST_EXE): tools/test_intel_startup_source_adapter.c tools/test_intel_nonzero_source_adapter.c tools/test_intel_nonzero_reset_adapter.c tools/test_intel_ring_transition_adapter.c tools/test_intel_display_probe.c kernel/src/drivers/intel_display_probe.c $(wildcard kernel/src/drivers/*.inc) $(INTEL_RING_TRANSITION_HOST_SOURCES) kernel/diagnostics/intel_nonzero_reset.c kernel/diagnostics/intel_nonzero_source.c $(KERNEL_HEADERS) $(LIMINE_PROTOCOL_DIR)/.ready
	@mkdir -p $(@D)
	$(HOST_CC) $(INTEL_STARTUP_SOURCE_FLAGS) -std=c11 -O2 -Wall -Wextra -Werror -I shared/include -I kernel/include -I $(LIMINE_PROTOCOL_DIR)/include $< $(INTEL_RING_TRANSITION_HOST_SOURCES) kernel/diagnostics/intel_nonzero_reset.c kernel/diagnostics/intel_nonzero_source.c -o $@

build/tests/boot-startup-source$(HOST_EXE): tools/test_boot_startup_source.c tools/test_boot_system_init.c kernel/src/boot_system_init.inc kernel/src/drivers/intel_gt_boot.c $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(HOST_CC) $(INTEL_STARTUP_SOURCE_FLAGS) -std=c11 -O2 -Wall -Wextra -Werror -Ikernel/include $< kernel/src/drivers/intel_gt_boot.c -o $@
.PHONY: test-intel-startup-source
test-core: test-intel-startup-source
test-intel-startup-source: build/tests/intel-startup-source-adapter$(HOST_EXE) build/tests/boot-startup-source$(HOST_EXE)
	$(PYTHON) -m unittest discover -f -s tools -p test_intel_startup_source.py
	build/tests/boot-startup-source$(HOST_EXE)

.PHONY: test-scanout-memory-hold
test-core: test-scanout-memory-hold
test-scanout-memory-hold: build/tests/scanout-memory-hold$(HOST_EXE)
	$<
build/tests/scanout-memory-hold$(HOST_EXE): tools/test_scanout_memory_hold.c tools/test_scanout_memory.c kernel/src/scanout_memory.c kernel/src/scanout_publish.c kernel/src/scanout_space.c $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -Ikernel/include $< kernel/src/scanout_memory.c kernel/src/scanout_publish.c kernel/src/scanout_space.c -o $@

INTEL_STARTUP_BUFFERS_FLAGS := $(INTEL_STARTUP_SOURCE_FLAGS) -DSRVROS_INTEL_STARTUP_BUFFERS
INTEL_STARTUP_BUFFERS_HOST_EXTRA := kernel/diagnostics/intel_source_buffers.c kernel/diagnostics/intel_bdw_ggtt.c kernel/src/scanout_memory.c kernel/src/scanout_publish.c kernel/src/scanout_space.c kernel/src/scanout_transfer.c
build/intel-startup-buffers/main.o: kernel/src/main.c kernel/src/boot_system_init.inc $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(INTEL_STARTUP_BUFFERS_FLAGS) -c $< -o $@
build/intel-startup-buffers/probe.o: kernel/src/drivers/intel_display_probe.c $(wildcard kernel/src/drivers/*.inc) $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(INTEL_STARTUP_BUFFERS_FLAGS) -c $< -o $@
build/intel-startup-buffers/requests.o: kernel/src/limine_requests.c $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(INTEL_STARTUP_BUFFERS_FLAGS) -c $< -o $@
build/intel-startup-buffers/reset.o: kernel/diagnostics/intel_nonzero_reset.c $(ZIG) $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(INTEL_STARTUP_BUFFERS_FLAGS) -c $< -o $@
build/intel-startup-buffers/source.o: kernel/diagnostics/intel_nonzero_source.c $(ZIG) $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(INTEL_STARTUP_BUFFERS_FLAGS) -c $< -o $@
build/intel-startup-buffers/srvros.elf: build/intel-startup-buffers/buffers.o build/intel-joint/page.o build/intel-startup-buffers/main.o build/intel-startup-buffers/probe.o build/intel-startup-buffers/requests.o build/intel-startup-buffers/reset.o build/intel-startup-buffers/source.o build/intel-ring-transition/transition.o build/intel-joint/joint.o $(filter-out build/kernel/src/main.c.o,$(INTEL_WAKE_BASE)) kernel/linker.ld
	$(LD) $(LDFLAGS) $(filter %.o,$^) -o $@
build/tests/intel-startup-buffers-adapter$(HOST_EXE): tools/test_intel_startup_buffers_adapter.c tools/test_intel_nonzero_source_adapter.c tools/test_intel_nonzero_reset_adapter.c tools/test_intel_ring_transition_adapter.c tools/test_intel_display_probe.c kernel/src/drivers/intel_display_probe.c $(wildcard kernel/src/drivers/*.inc) $(INTEL_RING_TRANSITION_HOST_SOURCES) $(INTEL_STARTUP_BUFFERS_HOST_EXTRA) kernel/diagnostics/intel_nonzero_reset.c kernel/diagnostics/intel_nonzero_source.c $(KERNEL_HEADERS) $(LIMINE_PROTOCOL_DIR)/.ready
	@mkdir -p $(@D)
	$(HOST_CC) $(INTEL_STARTUP_BUFFERS_FLAGS) -std=c11 -O2 -Wall -Wextra -Werror -I shared/include -I kernel/include -I $(LIMINE_PROTOCOL_DIR)/include $< $(INTEL_RING_TRANSITION_HOST_SOURCES) $(INTEL_STARTUP_BUFFERS_HOST_EXTRA) kernel/diagnostics/intel_nonzero_reset.c kernel/diagnostics/intel_nonzero_source.c -o $@

build/tests/boot-startup-buffers$(HOST_EXE): tools/test_boot_startup_buffers.c tools/test_boot_system_init.c kernel/src/boot_system_init.inc kernel/src/drivers/intel_gt_boot.c $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(HOST_CC) $(INTEL_STARTUP_BUFFERS_FLAGS) -std=c11 -O2 -Wall -Wextra -Werror -Ikernel/include $< kernel/src/drivers/intel_gt_boot.c -o $@

build/intel-startup-buffers/buffers.o: kernel/diagnostics/intel_source_buffers.c $(ZIG) $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(INTEL_STARTUP_BUFFERS_FLAGS) -c $< -o $@
.PHONY: test-intel-startup-buffers
test-core: test-intel-startup-buffers
test-intel-startup-buffers: build/tests/intel-startup-buffers-adapter$(HOST_EXE) build/tests/boot-startup-buffers$(HOST_EXE)
	$(PYTHON) -m unittest discover -f -s tools -p test_intel_startup_buffers.py
	build/tests/boot-startup-buffers$(HOST_EXE)

INTEL_STARTUP_TRANSFER_FLAGS := $(INTEL_STARTUP_BUFFERS_FLAGS) -DSRVROS_INTEL_SOURCE_TRANSFER
INTEL_STARTUP_TRANSFER_HOST_EXTRA := kernel/diagnostics/intel_source_transfer.c kernel/diagnostics/intel_source_buffers.c kernel/diagnostics/intel_bdw_ggtt.c kernel/src/scanout_memory.c kernel/src/scanout_publish.c kernel/src/scanout_space.c kernel/src/scanout_transfer.c
build/intel-startup-transfer/main.o: kernel/src/main.c kernel/src/boot_system_init.inc $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(INTEL_STARTUP_TRANSFER_FLAGS) -c $< -o $@
build/intel-startup-transfer/probe.o: kernel/src/drivers/intel_display_probe.c $(wildcard kernel/src/drivers/*.inc) $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(INTEL_STARTUP_TRANSFER_FLAGS) -c $< -o $@
build/intel-startup-transfer/requests.o: kernel/src/limine_requests.c $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(INTEL_STARTUP_TRANSFER_FLAGS) -c $< -o $@
build/intel-startup-transfer/reset.o: kernel/diagnostics/intel_nonzero_reset.c $(ZIG) $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(INTEL_STARTUP_TRANSFER_FLAGS) -c $< -o $@
build/intel-startup-transfer/source.o: kernel/diagnostics/intel_nonzero_source.c $(ZIG) $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(INTEL_STARTUP_TRANSFER_FLAGS) -c $< -o $@
build/intel-startup-transfer/transfer.o: kernel/diagnostics/intel_source_transfer.c $(ZIG) $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(INTEL_STARTUP_TRANSFER_FLAGS) -c $< -o $@
build/intel-startup-transfer/srvros.elf: build/intel-startup-transfer/transfer.o build/intel-startup-transfer/buffers.o build/intel-joint/page.o build/intel-startup-transfer/main.o build/intel-startup-transfer/probe.o build/intel-startup-transfer/requests.o build/intel-startup-transfer/reset.o build/intel-startup-transfer/source.o build/intel-ring-transition/transition.o build/intel-joint/joint.o $(filter-out build/kernel/src/main.c.o,$(INTEL_WAKE_BASE)) kernel/linker.ld
	$(LD) $(LDFLAGS) $(filter %.o,$^) -o $@
build/tests/intel-startup-transfer-adapter$(HOST_EXE): tools/test_intel_startup_transfer_adapter.c tools/test_intel_nonzero_source_adapter.c tools/test_intel_nonzero_reset_adapter.c tools/test_intel_ring_transition_adapter.c tools/test_intel_display_probe.c kernel/src/drivers/intel_display_probe.c $(wildcard kernel/src/drivers/*.inc) $(INTEL_RING_TRANSITION_HOST_SOURCES) $(INTEL_STARTUP_TRANSFER_HOST_EXTRA) kernel/diagnostics/intel_nonzero_reset.c kernel/diagnostics/intel_nonzero_source.c $(KERNEL_HEADERS) $(LIMINE_PROTOCOL_DIR)/.ready
	@mkdir -p $(@D)
	$(HOST_CC) $(INTEL_STARTUP_TRANSFER_FLAGS) -std=c11 -O2 -Wall -Wextra -Werror -I shared/include -I kernel/include -I $(LIMINE_PROTOCOL_DIR)/include $< $(INTEL_RING_TRANSITION_HOST_SOURCES) $(INTEL_STARTUP_TRANSFER_HOST_EXTRA) kernel/diagnostics/intel_nonzero_reset.c kernel/diagnostics/intel_nonzero_source.c -o $@

build/tests/boot-startup-transfer$(HOST_EXE): tools/test_boot_startup_transfer.c tools/test_boot_system_init.c kernel/src/boot_system_init.inc kernel/src/drivers/intel_gt_boot.c $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(HOST_CC) $(INTEL_STARTUP_TRANSFER_FLAGS) -std=c11 -O2 -Wall -Wextra -Werror -Ikernel/include $< kernel/src/drivers/intel_gt_boot.c -o $@

build/intel-startup-transfer/buffers.o: kernel/diagnostics/intel_source_buffers.c $(ZIG) $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(INTEL_STARTUP_TRANSFER_FLAGS) -c $< -o $@
.PHONY: test-intel-startup-transfer
test-core: test-intel-startup-transfer
test-intel-startup-transfer: build/tests/intel-startup-transfer-adapter$(HOST_EXE) build/tests/boot-startup-transfer$(HOST_EXE)
	$(PYTHON) -m unittest discover -f -s tools -p test_intel_startup_transfer.py
	build/tests/boot-startup-transfer$(HOST_EXE)


INTEL_SOURCE_REQUESTER_FLAGS := $(INTEL_STARTUP_TRANSFER_FLAGS) -DSRVROS_INTEL_SOURCE_REQUESTER
build/tests/intel-source-requester-adapter$(HOST_EXE): tools/test_intel_source_requester_adapter.c tools/test_intel_startup_transfer_adapter.c tools/test_intel_nonzero_source_adapter.c tools/test_intel_nonzero_reset_adapter.c tools/test_intel_ring_transition_adapter.c tools/test_intel_display_probe.c kernel/src/drivers/intel_display_probe.c $(wildcard kernel/src/drivers/*.inc) $(INTEL_RING_TRANSITION_HOST_SOURCES) $(INTEL_STARTUP_TRANSFER_HOST_EXTRA) kernel/diagnostics/intel_source_requester.c kernel/src/drivers/intel_pci_requester.c kernel/diagnostics/intel_nonzero_reset.c kernel/diagnostics/intel_nonzero_source.c $(KERNEL_HEADERS) $(LIMINE_PROTOCOL_DIR)/.ready
	@mkdir -p $(@D)
	$(HOST_CC) $(INTEL_SOURCE_REQUESTER_FLAGS) -std=c11 -O2 -Wall -Wextra -Werror -I shared/include -I kernel/include -I $(LIMINE_PROTOCOL_DIR)/include $< $(INTEL_RING_TRANSITION_HOST_SOURCES) $(INTEL_STARTUP_TRANSFER_HOST_EXTRA) kernel/diagnostics/intel_source_requester.c kernel/src/drivers/intel_pci_requester.c kernel/diagnostics/intel_nonzero_reset.c kernel/diagnostics/intel_nonzero_source.c -o $@

build/intel-source-requester/main.o: kernel/src/main.c kernel/src/boot_system_init.inc $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(INTEL_SOURCE_REQUESTER_FLAGS) -c $< -o $@
build/intel-source-requester/probe.o: kernel/src/drivers/intel_display_probe.c $(wildcard kernel/src/drivers/*.inc) $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(INTEL_SOURCE_REQUESTER_FLAGS) -c $< -o $@
build/intel-source-requester/requests.o: kernel/src/limine_requests.c $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(INTEL_SOURCE_REQUESTER_FLAGS) -c $< -o $@
build/intel-source-requester/reset.o: kernel/diagnostics/intel_nonzero_reset.c $(ZIG) $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(INTEL_SOURCE_REQUESTER_FLAGS) -c $< -o $@
build/intel-source-requester/source.o: kernel/diagnostics/intel_nonzero_source.c $(ZIG) $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(INTEL_SOURCE_REQUESTER_FLAGS) -c $< -o $@
build/intel-source-requester/transfer.o: kernel/diagnostics/intel_source_transfer.c $(ZIG) $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(INTEL_SOURCE_REQUESTER_FLAGS) -c $< -o $@
build/intel-source-requester/srvros.elf: build/intel-source-requester/requester.o build/kernel/src/drivers/intel_pci_requester.c.o build/intel-source-requester/transfer.o build/intel-source-requester/buffers.o build/intel-joint/page.o build/intel-source-requester/main.o build/intel-source-requester/probe.o build/intel-source-requester/requests.o build/intel-source-requester/reset.o build/intel-source-requester/source.o build/intel-ring-transition/transition.o build/intel-joint/joint.o $(filter-out build/kernel/src/main.c.o,$(INTEL_WAKE_BASE)) kernel/linker.ld
	$(LD) $(LDFLAGS) $(filter %.o,$^) -o $@

build/intel-source-requester/requester.o: kernel/diagnostics/intel_source_requester.c $(ZIG) $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(INTEL_SOURCE_REQUESTER_FLAGS) -c $< -o $@

build/intel-source-requester/buffers.o: kernel/diagnostics/intel_source_buffers.c $(ZIG) $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(INTEL_SOURCE_REQUESTER_FLAGS) -c $< -o $@

build/tests/boot-source-requester$(HOST_EXE): tools/test_boot_source_requester.c tools/test_boot_system_init.c kernel/src/boot_system_init.inc kernel/src/drivers/intel_gt_boot.c $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(HOST_CC) $(INTEL_SOURCE_REQUESTER_FLAGS) -std=c11 -O2 -Wall -Wextra -Werror -Ikernel/include $< kernel/src/drivers/intel_gt_boot.c -o $@

.PHONY: test-intel-source-requester
test-core: test-intel-source-requester
test-intel-source-requester: build/tests/intel-source-requester-adapter$(HOST_EXE) build/tests/boot-source-requester$(HOST_EXE) build/tests/intel-cache-probe$(HOST_EXE) build/tests/intel-handoff-probe$(HOST_EXE)
	$(PYTHON) -m unittest discover -f -s tools -p test_intel_source_requester.py
	build/tests/boot-source-requester$(HOST_EXE)


INTEL_SOURCE_ENGINES_FLAGS := $(INTEL_SOURCE_REQUESTER_FLAGS) -DSRVROS_INTEL_SOURCE_ENGINES
build/tests/intel-source-engines-adapter$(HOST_EXE): tools/test_intel_source_engines_adapter.c tools/test_intel_startup_transfer_adapter.c tools/test_intel_nonzero_source_adapter.c tools/test_intel_nonzero_reset_adapter.c tools/test_intel_ring_transition_adapter.c tools/test_intel_display_probe.c kernel/src/drivers/intel_display_probe.c $(wildcard kernel/src/drivers/*.inc) $(INTEL_RING_TRANSITION_HOST_SOURCES) $(INTEL_STARTUP_TRANSFER_HOST_EXTRA) kernel/diagnostics/intel_source_requester.c kernel/diagnostics/intel_source_engines.c kernel/src/drivers/intel_pci_requester.c kernel/diagnostics/intel_nonzero_reset.c kernel/diagnostics/intel_nonzero_source.c $(KERNEL_HEADERS) $(LIMINE_PROTOCOL_DIR)/.ready
	@mkdir -p $(@D)
	$(HOST_CC) $(INTEL_SOURCE_ENGINES_FLAGS) -std=c11 -O2 -Wall -Wextra -Werror -I shared/include -I kernel/include -I $(LIMINE_PROTOCOL_DIR)/include $< $(INTEL_RING_TRANSITION_HOST_SOURCES) $(INTEL_STARTUP_TRANSFER_HOST_EXTRA) kernel/diagnostics/intel_source_requester.c kernel/diagnostics/intel_source_engines.c kernel/src/drivers/intel_pci_requester.c kernel/diagnostics/intel_nonzero_reset.c kernel/diagnostics/intel_nonzero_source.c -o $@

build/intel-source-engines/main.o: kernel/src/main.c kernel/src/boot_system_init.inc $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(INTEL_SOURCE_ENGINES_FLAGS) -c $< -o $@
build/intel-source-engines/probe.o: kernel/src/drivers/intel_display_probe.c $(wildcard kernel/src/drivers/*.inc) $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(INTEL_SOURCE_ENGINES_FLAGS) -c $< -o $@
build/intel-source-engines/requests.o: kernel/src/limine_requests.c $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(INTEL_SOURCE_ENGINES_FLAGS) -c $< -o $@
build/intel-source-engines/reset.o: kernel/diagnostics/intel_nonzero_reset.c $(ZIG) $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(INTEL_SOURCE_ENGINES_FLAGS) -c $< -o $@
build/intel-source-engines/source.o: kernel/diagnostics/intel_nonzero_source.c $(ZIG) $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(INTEL_SOURCE_ENGINES_FLAGS) -c $< -o $@
build/intel-source-engines/transfer.o: kernel/diagnostics/intel_source_transfer.c $(ZIG) $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(INTEL_SOURCE_ENGINES_FLAGS) -c $< -o $@
build/intel-source-engines/srvros.elf: build/intel-source-engines/engines.o build/intel-source-engines/requester.o build/kernel/src/drivers/intel_pci_requester.c.o build/intel-source-engines/transfer.o build/intel-source-engines/buffers.o build/intel-joint/page.o build/intel-source-engines/main.o build/intel-source-engines/probe.o build/intel-source-engines/requests.o build/intel-source-engines/reset.o build/intel-source-engines/source.o build/intel-ring-transition/transition.o build/intel-joint/joint.o $(filter-out build/kernel/src/main.c.o,$(INTEL_WAKE_BASE)) kernel/linker.ld
	$(LD) $(LDFLAGS) $(filter %.o,$^) -o $@

build/intel-source-engines/requester.o: kernel/diagnostics/intel_source_requester.c $(ZIG) $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(INTEL_SOURCE_ENGINES_FLAGS) -c $< -o $@

build/intel-source-engines/buffers.o: kernel/diagnostics/intel_source_buffers.c $(ZIG) $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(INTEL_SOURCE_ENGINES_FLAGS) -c $< -o $@

build/tests/boot-source-engines$(HOST_EXE): tools/test_boot_source_engines.c tools/test_boot_system_init.c kernel/src/boot_system_init.inc kernel/src/drivers/intel_gt_boot.c $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(HOST_CC) $(INTEL_SOURCE_ENGINES_FLAGS) -std=c11 -O2 -Wall -Wextra -Werror -Ikernel/include $< kernel/src/drivers/intel_gt_boot.c -o $@

.PHONY: test-intel-source-engines
test-core: test-intel-source-engines
test-intel-source-engines: build/tests/intel-source-engines-adapter$(HOST_EXE) build/tests/boot-source-engines$(HOST_EXE) build/tests/intel-cache-probe$(HOST_EXE) build/tests/intel-handoff-probe$(HOST_EXE)
	$(PYTHON) -m unittest discover -f -s tools -p test_intel_source_engines.py
	build/tests/boot-source-engines$(HOST_EXE)

build/intel-source-engines/engines.o: kernel/diagnostics/intel_source_engines.c $(ZIG) $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(INTEL_SOURCE_ENGINES_FLAGS) -c $< -o $@
build/tests/intel-source-engines-adapter$(HOST_EXE): tools/test_intel_source_requester_adapter.c


INTEL_SOURCE_AUDIT_FLAGS := $(INTEL_SOURCE_ENGINES_FLAGS) -DSRVROS_INTEL_SOURCE_AUDIT
build/tests/intel-source-audit-adapter$(HOST_EXE): tools/fixture_server.h
build/tests/intel-source-audit-adapter$(HOST_EXE): tools/test_intel_source_audit_adapter.c kernel/src/x86_cache.c tools/test_intel_startup_transfer_adapter.c tools/test_intel_nonzero_source_adapter.c tools/test_intel_nonzero_reset_adapter.c tools/test_intel_ring_transition_adapter.c tools/test_intel_display_probe.c kernel/src/drivers/intel_display_probe.c $(wildcard kernel/src/drivers/*.inc) $(INTEL_RING_TRANSITION_HOST_SOURCES) $(INTEL_STARTUP_TRANSFER_HOST_EXTRA) kernel/diagnostics/intel_source_requester.c kernel/diagnostics/intel_source_engines.c kernel/src/drivers/intel_pci_requester.c kernel/diagnostics/intel_nonzero_reset.c kernel/diagnostics/intel_nonzero_source.c $(KERNEL_HEADERS) $(LIMINE_PROTOCOL_DIR)/.ready
	@mkdir -p $(@D)
	$(HOST_CC) $(INTEL_SOURCE_AUDIT_FLAGS) -std=c11 -O2 -Wall -Wextra -Werror -I shared/include -I kernel/include -I $(LIMINE_PROTOCOL_DIR)/include $< kernel/src/x86_cache.c $(INTEL_RING_TRANSITION_HOST_SOURCES) $(INTEL_STARTUP_TRANSFER_HOST_EXTRA) kernel/diagnostics/intel_source_requester.c kernel/diagnostics/intel_source_engines.c kernel/src/drivers/intel_pci_requester.c kernel/diagnostics/intel_nonzero_reset.c kernel/diagnostics/intel_nonzero_source.c -o $@

build/intel-source-audit/main.o: kernel/src/main.c kernel/src/boot_system_init.inc $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(INTEL_SOURCE_AUDIT_FLAGS) -c $< -o $@
build/intel-source-audit/probe.o: kernel/src/drivers/intel_display_probe.c $(wildcard kernel/src/drivers/*.inc) $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(INTEL_SOURCE_AUDIT_FLAGS) -c $< -o $@
build/intel-source-audit/requests.o: kernel/src/limine_requests.c $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(INTEL_SOURCE_AUDIT_FLAGS) -c $< -o $@
build/intel-source-audit/reset.o: kernel/diagnostics/intel_nonzero_reset.c $(ZIG) $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(INTEL_SOURCE_AUDIT_FLAGS) -c $< -o $@
build/intel-source-audit/source.o: kernel/diagnostics/intel_nonzero_source.c $(ZIG) $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(INTEL_SOURCE_AUDIT_FLAGS) -c $< -o $@
build/intel-source-audit/transfer.o: kernel/diagnostics/intel_source_transfer.c $(ZIG) $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(INTEL_SOURCE_AUDIT_FLAGS) -c $< -o $@
build/intel-source-audit/srvros.elf: build/intel-source-audit/engines.o build/intel-source-audit/requester.o build/kernel/src/drivers/intel_pci_requester.c.o build/intel-source-audit/transfer.o build/intel-source-audit/buffers.o build/intel-joint/page.o build/intel-source-audit/main.o build/intel-source-audit/probe.o build/intel-source-audit/requests.o build/intel-source-audit/reset.o build/intel-source-audit/source.o build/intel-ring-transition/transition.o build/intel-joint/joint.o $(filter-out build/kernel/src/main.c.o,$(INTEL_WAKE_BASE)) kernel/linker.ld
	$(LD) $(LDFLAGS) $(filter %.o,$^) -o $@

build/intel-source-audit/requester.o: kernel/diagnostics/intel_source_requester.c $(ZIG) $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(INTEL_SOURCE_AUDIT_FLAGS) -c $< -o $@

build/intel-source-audit/buffers.o: kernel/diagnostics/intel_source_buffers.c $(ZIG) $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(INTEL_SOURCE_AUDIT_FLAGS) -c $< -o $@

build/tests/boot-source-audit$(HOST_EXE): tools/test_boot_source_audit.c tools/test_boot_system_init.c kernel/src/boot_system_init.inc kernel/src/drivers/intel_gt_boot.c $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(HOST_CC) $(INTEL_SOURCE_AUDIT_FLAGS) -std=c11 -O2 -Wall -Wextra -Werror -Ikernel/include $< kernel/src/drivers/intel_gt_boot.c -o $@

.PHONY: test-intel-source-audit
.PHONY: test-intel-bdw-tlb
test-core: test-intel-bdw-tlb
build/tests/intel-bdw-tlb$(HOST_EXE): tools/test_intel_bdw_tlb.c kernel/diagnostics/intel_bdw_tlb.c $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -Ikernel/include tools/test_intel_bdw_tlb.c kernel/diagnostics/intel_bdw_tlb.c -o $@
test-intel-bdw-tlb: build/tests/intel-bdw-tlb$(HOST_EXE)
	PYTHONPATH=tools $(PYTHON) -m unittest -v test_intel_bdw_tlb
.PHONY: test-device-workflow test-fixture-tools test-intel-source-audit-fast
test-device-workflow:
	PYTHONPATH=tools $(PYTHON) -m unittest -v test_device_workflow
test-fixture-tools:
	PYTHONPATH=tools $(PYTHON) -m unittest -v test_fixture_tools
test-intel-source-audit-fast:
	$(PYTHON) tools/fixture_compile.py build/tests/intel-source-audit-adapter$(HOST_EXE) build/tests/boot-source-audit$(HOST_EXE) build/tests/intel-cache-probe$(HOST_EXE) build/tests/intel-handoff-probe$(HOST_EXE)
	PYTHONPATH=tools $(PYTHON) -m unittest -v test_intel_source_audit
	build/tests/boot-source-audit$(HOST_EXE)
test-core: test-intel-source-audit
test-intel-source-audit: build/tests/intel-source-audit-adapter$(HOST_EXE) build/tests/boot-source-audit$(HOST_EXE) build/tests/intel-cache-probe$(HOST_EXE) build/tests/intel-handoff-probe$(HOST_EXE)
	$(PYTHON) -m unittest discover -f -s tools -p test_intel_source_audit.py
	build/tests/boot-source-audit$(HOST_EXE)

build/intel-source-audit/engines.o: kernel/diagnostics/intel_source_engines.c $(ZIG) $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(INTEL_SOURCE_AUDIT_FLAGS) -c $< -o $@
build/tests/intel-source-audit-adapter$(HOST_EXE): tools/test_intel_source_requester_adapter.c



.PHONY: test-vmm-kernel-alias
test-core: test-vmm-kernel-alias
test-vmm-kernel-alias: build/tests/vmm-kernel-alias$(HOST_EXE)
	$<
build/tests/vmm-kernel-alias$(HOST_EXE): tools/test_vmm_kernel_alias.c tools/test_vmm_user_range.c kernel/src/memory/vmm.c $(KERNEL_HEADERS) $(LIMINE_PROTOCOL_DIR)/.ready
	mkdir -p build/tests
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -ffunction-sections -fdata-sections -I kernel/include -I $(LIMINE_PROTOCOL_DIR)/include $< -Wl,--gc-sections -o $@

# Optional timings only; functional assertions still use the actual walker.
.PHONY: bench-vmm-diagnostic-range
bench-vmm-diagnostic-range: build/tests/bench-vmm-diagnostic-range$(HOST_EXE)
	$< translation-4k 10000
	$< translation-large 10000
	$< alias-4k 10000
	$< alias-large 10000
build/tests/bench-vmm-diagnostic-range$(HOST_EXE): tools/bench_vmm_diagnostic_range.c tools/test_vmm_user_range.c kernel/src/memory/vmm.c $(KERNEL_HEADERS) $(LIMINE_PROTOCOL_DIR)/.ready
	mkdir -p build/tests
	$(HOST_CC) -std=c11 -O2 -UNDEBUG -Wall -Wextra -Werror -ffunction-sections -fdata-sections -I kernel/include -I $(LIMINE_PROTOCOL_DIR)/include $< -Wl,--gc-sections -o $@

.PHONY: test-intel-backing-hash
test-core: test-intel-backing-hash
test-intel-backing-hash: build/tests/intel-backing-hash$(HOST_EXE)
	$<
build/tests/intel-backing-hash$(HOST_EXE): tools/test_intel_backing_hash.c kernel/src/drivers/intel_display_backing.c kernel/include/srvros/intel_display_backing.h
	mkdir -p build/tests
	$(HOST_CC) -std=c11 -O2 -UNDEBUG -Wall -Wextra -Werror -ffunction-sections -fdata-sections -I kernel/include $< -Wl,--gc-sections -o $@

.PHONY: test-intel-admission-cost
test-core: test-intel-admission-cost
test-intel-admission-cost: build/tests/intel-admission-cost$(HOST_EXE)
	$<
build/tests/intel-admission-cost$(HOST_EXE): tools/test_intel_admission_cost.c kernel/src/drivers/intel_admission_cost.inc $(KERNEL_HEADERS)
	mkdir -p build/tests
	$(HOST_CC) -std=gnu11 -O2 -UNDEBUG -Wall -Wextra -Werror -I kernel/include $< -o $@

# The private census recorder participates only in the v35 diagnostic image.
build/intel-source-audit/probe.o build/tests/intel-source-audit-adapter$(HOST_EXE): kernel/src/drivers/intel_admission_cost.inc

.PHONY: test-vmm-alias-inventory
test-core: test-vmm-alias-inventory
test-vmm-alias-inventory: build/tests/vmm-alias-inventory$(HOST_EXE)
	$<
build/tests/vmm-alias-inventory$(HOST_EXE): tools/test_vmm_alias_inventory.c tools/test_vmm_user_range.c kernel/src/memory/vmm.c kernel/src/memory/vmm_alias_inventory.inc $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -UNDEBUG -Wall -Wextra -Werror -ffunction-sections -fdata-sections -Ikernel/include -I$(LIMINE_PROTOCOL_DIR)/include $< -Wl,--gc-sections -o $@

.PHONY: test-x86-private-clean
build/tests/x86-private-clean$(HOST_EXE): tools/test_x86_private_clean.c kernel/src/drivers/x86_private_clean.inc
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -I kernel/include $< -o $@
test-x86-private-clean: build/tests/x86-private-clean$(HOST_EXE)
	./build/tests/x86-private-clean$(HOST_EXE)
test-core: test-x86-private-clean

.PHONY: test-intel-vtd-drain
build/tests/intel-vtd-drain$(HOST_EXE): tools/test_intel_vtd_drain.c kernel/diagnostics/intel_vtd_drain.c $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -UNDEBUG -Wall -Wextra -Werror -I kernel/include tools/test_intel_vtd_drain.c kernel/diagnostics/intel_vtd_drain.c -o $@
test-intel-vtd-drain: build/tests/intel-vtd-drain$(HOST_EXE)
	$(PYTHON) -m unittest discover -f -s tools -p test_intel_vtd_drain.py
test-core: test-intel-vtd-drain

# v36 keeps the complete v35 lifetime and adds one disabled-state VT-d drain.
INTEL_VTD_DRAIN_FLAGS := $(INTEL_SOURCE_AUDIT_FLAGS) -DSRVROS_INTEL_VTD_DRAIN
build/tests/intel-vtd-native$(HOST_EXE): tools/test_intel_vtd_native.c kernel/src/x86_cache.c tools/test_intel_startup_transfer_adapter.c tools/test_intel_nonzero_source_adapter.c tools/test_intel_nonzero_reset_adapter.c tools/test_intel_ring_transition_adapter.c tools/test_intel_display_probe.c kernel/src/drivers/intel_display_probe.c $(wildcard kernel/src/drivers/*.inc) $(INTEL_RING_TRANSITION_HOST_SOURCES) $(INTEL_STARTUP_TRANSFER_HOST_EXTRA) kernel/diagnostics/intel_source_requester.c kernel/diagnostics/intel_source_engines.c kernel/src/drivers/intel_pci_requester.c kernel/diagnostics/intel_nonzero_reset.c kernel/diagnostics/intel_nonzero_source.c $(KERNEL_HEADERS) $(LIMINE_PROTOCOL_DIR)/.ready kernel/diagnostics/intel_vtd_drain.c
	@mkdir -p $(@D)
	$(HOST_CC) $(INTEL_VTD_DRAIN_FLAGS) -std=c11 -O2 -Wall -Wextra -Werror -I shared/include -I kernel/include -I $(LIMINE_PROTOCOL_DIR)/include $< kernel/src/x86_cache.c $(INTEL_RING_TRANSITION_HOST_SOURCES) $(INTEL_STARTUP_TRANSFER_HOST_EXTRA) kernel/diagnostics/intel_source_requester.c kernel/diagnostics/intel_source_engines.c kernel/src/drivers/intel_pci_requester.c kernel/diagnostics/intel_nonzero_reset.c kernel/diagnostics/intel_nonzero_source.c kernel/diagnostics/intel_vtd_drain.c -o $@
build/intel-vtd-drain/main.o: kernel/src/main.c $(wildcard kernel/src/drivers/*.inc) $(ZIG) $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(INTEL_VTD_DRAIN_FLAGS) -Wframe-larger-than=2048 -c $< -o $@
build/intel-vtd-drain/probe.o: kernel/src/drivers/intel_display_probe.c $(wildcard kernel/src/drivers/*.inc) $(ZIG) $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(INTEL_VTD_DRAIN_FLAGS) -Wframe-larger-than=2048 -c $< -o $@
build/intel-vtd-drain/requests.o: kernel/src/limine_requests.c $(wildcard kernel/src/drivers/*.inc) $(ZIG) $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(INTEL_VTD_DRAIN_FLAGS) -Wframe-larger-than=2048 -c $< -o $@
build/intel-vtd-drain/drain.o: kernel/diagnostics/intel_vtd_drain.c $(wildcard kernel/src/drivers/*.inc) $(ZIG) $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(INTEL_VTD_DRAIN_FLAGS) -Wframe-larger-than=2048 -c $< -o $@
build/intel-vtd-drain/srvros.elf: build/intel-vtd-drain/drain.o build/intel-vtd-drain/engines.o build/intel-vtd-drain/requester.o build/kernel/src/drivers/intel_pci_requester.c.o build/intel-vtd-drain/transfer.o build/intel-vtd-drain/buffers.o build/intel-joint/page.o build/intel-vtd-drain/main.o build/intel-vtd-drain/probe.o build/intel-vtd-drain/requests.o build/intel-vtd-drain/reset.o build/intel-vtd-drain/source.o build/intel-ring-transition/transition.o build/intel-joint/joint.o $(filter-out build/kernel/src/main.c.o,$(INTEL_WAKE_BASE)) kernel/linker.ld
	$(LD) $(LDFLAGS) $(filter %.o,$^) -o $@
build/tests/boot-vtd-drain$(HOST_EXE): tools/test_boot_vtd_drain.c tools/test_boot_system_init.c kernel/src/boot_system_init.inc kernel/src/drivers/intel_gt_boot.c $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(HOST_CC) $(INTEL_VTD_DRAIN_FLAGS) -std=c11 -O2 -Wall -Wextra -Werror -Ikernel/include $< kernel/src/drivers/intel_gt_boot.c -o $@
.PHONY: test-intel-vtd-native
test-intel-vtd-native: build/tests/intel-vtd-native$(HOST_EXE) build/tests/boot-vtd-drain$(HOST_EXE)
	PYTHONPATH=tools $(PYTHON) -m unittest -v test_intel_vtd_native
	build/tests/boot-vtd-drain$(HOST_EXE)
test-core: test-intel-vtd-native

# Independent Air engine-held dual DRHD image. Never replace the single-unit recipe.
INTEL_DUAL_FLAGS := $(INTEL_VTD_DRAIN_FLAGS) -DSRVROS_INTEL_DUAL_DRAIN
build/intel-dual-drain/probe.o: kernel/src/drivers/intel_display_probe.c $(wildcard kernel/src/drivers/*.inc) $(ZIG) $(KERNEL_HEADERS)
build/intel-dual-drain/boot.o: kernel/src/drivers/intel_gt_boot.c $(ZIG) $(KERNEL_HEADERS)
build/intel-dual-drain/control.o: kernel/diagnostics/intel_peer_dma_control.c $(ZIG) $(KERNEL_HEADERS)
build/intel-dual-drain/probe.o build/intel-dual-drain/boot.o build/intel-dual-drain/control.o:
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(INTEL_DUAL_FLAGS) -Wframe-larger-than=2048 -c $< -o $@
build/intel-dual-drain/srvros.elf: build/intel-dual-drain/boot.o build/intel-dual-drain/control.o build/intel-vtd-drain/drain.o build/intel-vtd-drain/engines.o build/intel-vtd-drain/requester.o build/kernel/src/drivers/intel_pci_requester.c.o build/intel-vtd-drain/transfer.o build/intel-vtd-drain/buffers.o build/intel-joint/page.o build/intel-vtd-drain/main.o build/intel-dual-drain/probe.o build/intel-vtd-drain/requests.o build/intel-vtd-drain/reset.o build/intel-vtd-drain/source.o build/intel-ring-transition/transition.o build/intel-joint/joint.o $(filter-out build/kernel/src/main.c.o build/kernel/src/drivers/intel_gt_boot.c.o,$(INTEL_WAKE_BASE)) kernel/linker.ld
	$(LD) $(LDFLAGS) $(filter %.o,$^) -o $@
build/tests/intel-dual-drain$(HOST_EXE): tools/test_intel_dual_drain.c kernel/diagnostics/intel_peer_dma_control.c tools/test_intel_vtd_native.c kernel/src/x86_cache.c tools/test_intel_startup_transfer_adapter.c tools/test_intel_nonzero_source_adapter.c tools/test_intel_nonzero_reset_adapter.c tools/test_intel_ring_transition_adapter.c tools/test_intel_display_probe.c kernel/src/drivers/intel_display_probe.c $(wildcard kernel/src/drivers/*.inc) $(INTEL_RING_TRANSITION_HOST_SOURCES) $(INTEL_STARTUP_TRANSFER_HOST_EXTRA) kernel/diagnostics/intel_source_requester.c kernel/diagnostics/intel_source_engines.c kernel/src/drivers/intel_pci_requester.c kernel/diagnostics/intel_nonzero_reset.c kernel/diagnostics/intel_nonzero_source.c $(KERNEL_HEADERS) $(LIMINE_PROTOCOL_DIR)/.ready kernel/diagnostics/intel_vtd_drain.c
	@mkdir -p $(@D)
	$(HOST_CC) $(INTEL_DUAL_FLAGS) -std=c11 -O2 -Wall -Wextra -Werror -I shared/include -I kernel/include -I $(LIMINE_PROTOCOL_DIR)/include $< kernel/src/x86_cache.c $(INTEL_RING_TRANSITION_HOST_SOURCES) $(INTEL_STARTUP_TRANSFER_HOST_EXTRA) kernel/diagnostics/intel_source_requester.c kernel/diagnostics/intel_source_engines.c kernel/src/drivers/intel_pci_requester.c kernel/diagnostics/intel_nonzero_reset.c kernel/diagnostics/intel_nonzero_source.c kernel/diagnostics/intel_vtd_drain.c kernel/diagnostics/intel_peer_dma_control.c -o $@

build/tests/intel-vtd-native$(HOST_EXE) build/tests/intel-dual-drain$(HOST_EXE): tools/test_intel_source_audit_adapter.c tools/fixture_server.h
.PHONY: test-intel-dual-drain
build/tests/boot-dual-drain$(HOST_EXE): tools/test_boot_vtd_drain.c tools/test_boot_system_init.c kernel/src/boot_system_init.inc kernel/src/drivers/intel_gt_boot.c $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(HOST_CC) $(INTEL_DUAL_FLAGS) -std=c11 -O2 -Wall -Wextra -Werror -Ikernel/include $< kernel/src/drivers/intel_gt_boot.c -o $@
test-intel-dual-drain: build/tests/intel-dual-drain$(HOST_EXE) build/tests/boot-dual-drain$(HOST_EXE)
	build/tests/boot-dual-drain$(HOST_EXE)
	PYTHONPATH=tools $(PYTHON) -m unittest -v test_intel_dual_drain
test-core: test-intel-dual-drain

build/intel-vtd-drain/engines.o: kernel/diagnostics/intel_source_engines.c $(ZIG) $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(INTEL_VTD_DRAIN_FLAGS) -Wframe-larger-than=2048 -c $< -o $@

build/intel-vtd-drain/requester.o: kernel/diagnostics/intel_source_requester.c $(ZIG) $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(INTEL_VTD_DRAIN_FLAGS) -Wframe-larger-than=2048 -c $< -o $@

build/intel-vtd-drain/transfer.o: kernel/diagnostics/intel_source_transfer.c $(ZIG) $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(INTEL_VTD_DRAIN_FLAGS) -Wframe-larger-than=2048 -c $< -o $@

build/intel-vtd-drain/buffers.o: kernel/diagnostics/intel_source_buffers.c $(ZIG) $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(INTEL_VTD_DRAIN_FLAGS) -Wframe-larger-than=2048 -c $< -o $@

build/intel-vtd-drain/reset.o: kernel/diagnostics/intel_nonzero_reset.c $(ZIG) $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(INTEL_VTD_DRAIN_FLAGS) -Wframe-larger-than=2048 -c $< -o $@

build/intel-vtd-drain/source.o: kernel/diagnostics/intel_nonzero_source.c $(ZIG) $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(INTEL_VTD_DRAIN_FLAGS) -Wframe-larger-than=2048 -c $< -o $@

# The legacy core fixture remains100ms; separately exercise the explicit150ms image policy.
build/tests/intel-vtd-drain-policy$(HOST_EXE): tools/test_intel_vtd_drain.c kernel/diagnostics/intel_vtd_drain.c $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(HOST_CC) -DSRVROS_INTEL_VTD_DRAIN -std=c11 -O2 -Wall -Wextra -Werror -Ikernel/include $< kernel/diagnostics/intel_vtd_drain.c -o $@

# Isolated System Agent GGTT invalidation protocol; no native image caller.
.PHONY: test-intel-ggtt-invalidate
build/tests/intel-ggtt-invalidate$(HOST_EXE): tools/test_intel_ggtt_invalidate.c kernel/diagnostics/intel_ggtt_invalidate.c $(KERNEL_HEADERS)
	@mkdir -p $(dir $@)
	$(HOST_CC) -std=c11 -O2 -UNDEBUG -Wall -Wextra -Werror -I kernel/include $< kernel/diagnostics/intel_ggtt_invalidate.c -o $@
build/tests/intel-ggtt-invalidate-policy$(HOST_EXE): tools/test_intel_ggtt_invalidate.c kernel/diagnostics/intel_ggtt_invalidate.c $(KERNEL_HEADERS)
	@mkdir -p $(dir $@)
	$(HOST_CC) -DSRVROS_INTEL_VTD_DRAIN -std=c11 -O2 -UNDEBUG -Wall -Wextra -Werror -I kernel/include $< kernel/diagnostics/intel_ggtt_invalidate.c -o $@
test-intel-ggtt-invalidate: build/tests/intel-ggtt-invalidate$(HOST_EXE) build/tests/intel-ggtt-invalidate-policy$(HOST_EXE)
	PYTHONPATH=tools $(PYTHON) -m unittest -v test_intel_ggtt_invalidate
test-core: test-intel-ggtt-invalidate

# Pure owned BCS flush/completion protocol. No native provider or image caller.
.PHONY: test-intel-bdw-bcs-flush
build/tests/intel-bdw-bcs-flush$(HOST_EXE): tools/test_intel_bdw_bcs_flush.c kernel/diagnostics/intel_bdw_bcs_flush.c $(KERNEL_HEADERS)
	@mkdir -p $(dir $@)
	$(HOST_CC) -std=c11 -O2 -UNDEBUG -Wall -Wextra -Werror -I kernel/include $< kernel/diagnostics/intel_bdw_bcs_flush.c -o $@
build/tests/intel-bdw-bcs-flush-policy$(HOST_EXE): tools/test_intel_bdw_bcs_flush.c kernel/diagnostics/intel_bdw_bcs_flush.c $(KERNEL_HEADERS)
	@mkdir -p $(dir $@)
	$(HOST_CC) -DSRVROS_INTEL_VTD_DRAIN -std=c11 -O2 -UNDEBUG -Wall -Wextra -Werror -I kernel/include $< kernel/diagnostics/intel_bdw_bcs_flush.c -o $@
build/tests/intel-bdw-bcs-flush-practical$(HOST_EXE): tools/test_intel_bdw_bcs_flush.c kernel/diagnostics/intel_bdw_bcs_flush.c $(KERNEL_HEADERS)
	@mkdir -p $(dir $@)
	$(HOST_CC) -DSRVROS_INTEL_GT_BOOTSTRAP_NATIVE -DSRVROS_INTEL_GT_PRACTICAL -std=c11 -O2 -UNDEBUG -Wall -Wextra -Werror -I kernel/include $< kernel/diagnostics/intel_bdw_bcs_flush.c -o $@
test-intel-bdw-bcs-flush: $(ZIG) build/tests/intel-bdw-bcs-flush$(HOST_EXE) build/tests/intel-bdw-bcs-flush-policy$(HOST_EXE) build/tests/intel-bdw-bcs-flush-practical$(HOST_EXE)
	PYTHONPATH=tools $(PYTHON) -m unittest -v test_intel_bdw_bcs_flush
test-core: test-intel-bdw-bcs-flush

# Trusted-provider BCS submit port; no native adapter, image or implicit owner.
BCS_SUBMIT_HOST_SOURCES := kernel/diagnostics/intel_bdw_bcs_submit.c kernel/diagnostics/intel_bdw_bcs_port.c
build/tests/intel-bdw-bcs-submit$(HOST_EXE): tools/test_intel_bdw_bcs_submit.c $(BCS_SUBMIT_HOST_SOURCES) $(KERNEL_HEADERS)
	@mkdir -p $(dir $@)
	$(HOST_CC) -DSRVROS_BCS_SUBMIT_HOST_TEST -std=c11 -O2 -UNDEBUG -Wall -Wextra -Werror -I kernel/include $< $(BCS_SUBMIT_HOST_SOURCES) -o $@
build/tests/intel-bdw-bcs-submit-policy$(HOST_EXE): tools/test_intel_bdw_bcs_submit.c $(BCS_SUBMIT_HOST_SOURCES) $(KERNEL_HEADERS)
	@mkdir -p $(dir $@)
	$(HOST_CC) -DSRVROS_BCS_SUBMIT_HOST_TEST -DSRVROS_INTEL_VTD_DRAIN -std=c11 -O2 -UNDEBUG -Wall -Wextra -Werror -I kernel/include $< $(BCS_SUBMIT_HOST_SOURCES) -o $@
build/tests/intel-bdw-bcs-submit-practical$(HOST_EXE): tools/test_intel_bdw_bcs_submit.c $(BCS_SUBMIT_HOST_SOURCES) $(KERNEL_HEADERS)
	@mkdir -p $(dir $@)
	$(HOST_CC) -DSRVROS_BCS_SUBMIT_HOST_TEST -DSRVROS_INTEL_GT_BOOTSTRAP_NATIVE -DSRVROS_INTEL_GT_PRACTICAL -std=c11 -O2 -UNDEBUG -Wall -Wextra -Werror -I kernel/include $< $(BCS_SUBMIT_HOST_SOURCES) -o $@
.PHONY: test-intel-bdw-bcs-submit
build/tests/intel-bdw-bcs-flush-submit$(HOST_EXE): tools/test_intel_bdw_bcs_submit_flush.c $(BCS_SUBMIT_HOST_SOURCES) kernel/diagnostics/intel_bdw_bcs_flush.c $(KERNEL_HEADERS)
	@mkdir -p $(dir $@)
	$(HOST_CC) -DSRVROS_BCS_SUBMIT_HOST_TEST -std=c11 -O2 -UNDEBUG -Wall -Wextra -Werror -I kernel/include $< $(BCS_SUBMIT_HOST_SOURCES) kernel/diagnostics/intel_bdw_bcs_flush.c -o $@
build/tests/intel-bdw-bcs-flush-submit-policy$(HOST_EXE): tools/test_intel_bdw_bcs_submit_flush.c $(BCS_SUBMIT_HOST_SOURCES) kernel/diagnostics/intel_bdw_bcs_flush.c $(KERNEL_HEADERS)
	@mkdir -p $(dir $@)
	$(HOST_CC) -DSRVROS_BCS_SUBMIT_HOST_TEST -DSRVROS_INTEL_VTD_DRAIN -std=c11 -O2 -UNDEBUG -Wall -Wextra -Werror -I kernel/include $< $(BCS_SUBMIT_HOST_SOURCES) kernel/diagnostics/intel_bdw_bcs_flush.c -o $@
build/tests/intel-bdw-bcs-flush-submit-practical$(HOST_EXE): tools/test_intel_bdw_bcs_submit_flush.c $(BCS_SUBMIT_HOST_SOURCES) kernel/diagnostics/intel_bdw_bcs_flush.c $(KERNEL_HEADERS)
	@mkdir -p $(dir $@)
	$(HOST_CC) -DSRVROS_BCS_SUBMIT_HOST_TEST -DSRVROS_INTEL_GT_BOOTSTRAP_NATIVE -DSRVROS_INTEL_GT_PRACTICAL -std=c11 -O2 -UNDEBUG -Wall -Wextra -Werror -I kernel/include $< $(BCS_SUBMIT_HOST_SOURCES) kernel/diagnostics/intel_bdw_bcs_flush.c -o $@
test-intel-bdw-bcs-submit: $(ZIG) build/tests/intel-bdw-bcs-submit$(HOST_EXE) build/tests/intel-bdw-bcs-submit-policy$(HOST_EXE) build/tests/intel-bdw-bcs-submit-practical$(HOST_EXE) build/tests/intel-bdw-bcs-flush-submit$(HOST_EXE) build/tests/intel-bdw-bcs-flush-submit-policy$(HOST_EXE) build/tests/intel-bdw-bcs-flush-submit-practical$(HOST_EXE)
	PYTHONPATH=tools $(PYTHON) -m unittest -v test_intel_bdw_bcs_submit
test-core: test-intel-bdw-bcs-submit

# Host-qualified command arena/GPU interval composition; no native provider.
COMMAND_MAPPING_HOST_SOURCES := kernel/diagnostics/intel_bdw_bcs_port.c kernel/diagnostics/intel_bdw_stolen_scanout.c kernel/diagnostics/intel_bdw_scanout_mapping.c kernel/diagnostics/intel_command_mapping.c kernel/diagnostics/intel_command_memory.c kernel/diagnostics/intel_bdw_ggtt.c kernel/src/scanout_transfer.c kernel/src/scanout_memory.c kernel/src/scanout_publish.c kernel/src/scanout_space.c kernel/src/display_access.c
.PHONY: test-intel-command-mapping
build/tests/intel-command-mapping$(HOST_EXE): tools/test_intel_command_mapping.c tools/fixture_server.h $(COMMAND_MAPPING_HOST_SOURCES) $(KERNEL_HEADERS)
	@mkdir -p $(dir $@)
	$(HOST_CC) -std=c11 -O2 -UNDEBUG -Wall -Wextra -Werror -I kernel/include $< $(COMMAND_MAPPING_HOST_SOURCES) -o $@
build/tests/intel-command-mapping-policy$(HOST_EXE): tools/test_intel_command_mapping.c tools/fixture_server.h $(COMMAND_MAPPING_HOST_SOURCES) $(KERNEL_HEADERS)
	@mkdir -p $(dir $@)
	$(HOST_CC) -DSRVROS_INTEL_VTD_DRAIN -std=c11 -O2 -UNDEBUG -Wall -Wextra -Werror -I kernel/include $< $(COMMAND_MAPPING_HOST_SOURCES) -o $@
build/tests/intel-command-mapping-practical$(HOST_EXE): tools/test_intel_command_mapping.c tools/fixture_server.h $(COMMAND_MAPPING_HOST_SOURCES) $(KERNEL_HEADERS)
	@mkdir -p $(dir $@)
	$(HOST_CC) -DSRVROS_INTEL_GT_BOOTSTRAP_NATIVE -DSRVROS_INTEL_GT_PRACTICAL -std=c11 -O2 -UNDEBUG -Wall -Wextra -Werror -I kernel/include $< $(COMMAND_MAPPING_HOST_SOURCES) -o $@
test-intel-command-mapping: build/tests/intel-command-mapping$(HOST_EXE) build/tests/intel-command-mapping-policy$(HOST_EXE) build/tests/intel-command-mapping-practical$(HOST_EXE)
	PYTHONPATH=tools $(PYTHON) -m unittest -v test_intel_command_mapping
test-core: test-intel-command-mapping

# Pure Broadwell primary address envelope; no native mapping/transfer caller.
PRIMARY_RANGE_HOST_SOURCES := kernel/diagnostics/intel_bdw_primary_range.c
build/tests/intel-bdw-primary-range$(HOST_EXE): tools/test_intel_bdw_primary_range.c $(PRIMARY_RANGE_HOST_SOURCES) $(KERNEL_HEADERS)
	@mkdir -p $(dir $@)
	$(HOST_CC) -std=c11 -O2 -UNDEBUG -Wall -Wextra -Werror -I kernel/include $< $(PRIMARY_RANGE_HOST_SOURCES) -o $@
.PHONY: test-intel-bdw-primary-range
test-intel-bdw-primary-range: build/tests/intel-bdw-primary-range$(HOST_EXE)
	PYTHONPATH=tools $(PYTHON) -m unittest -v test_intel_bdw_primary_range
test-core: test-intel-bdw-primary-range

# Synchronous primary-A arm/live-latch protocol; no native image or writer.
build/tests/intel-bdw-primary-flip$(HOST_EXE): tools/test_intel_bdw_primary_flip.c $(PRIMARY_FLIP_HOST_SOURCES) $(KERNEL_HEADERS)
	@mkdir -p $(dir $@)
	$(HOST_CC) -std=c11 -O2 -UNDEBUG -Wall -Wextra -Werror -I kernel/include $< $(PRIMARY_FLIP_HOST_SOURCES) -o $@
.PHONY: test-intel-bdw-primary-flip
test-intel-bdw-primary-flip: build/tests/intel-bdw-primary-flip$(HOST_EXE)
	PYTHONPATH=tools $(PYTHON) -m unittest -v test_intel_bdw_primary_flip
test-core: test-intel-bdw-primary-flip

# Fixed Broadwell eDP recovery and joined takeover with modeled MMIO.
BDW_EDP_RECOVERY_SOURCES := kernel/diagnostics/intel_bdw_edp.c kernel/diagnostics/intel_bdw_edp_source.c kernel/diagnostics/intel_bdw_edp_baseline.c kernel/diagnostics/intel_bdw_edp_platform.c kernel/diagnostics/intel_bdw_flr.c kernel/diagnostics/intel_vtd_drain.c kernel/diagnostics/intel_bdw_pci_hold.c
BDW_EDP_HOST_SOURCES := $(BDW_EDP_RECOVERY_SOURCES) kernel/diagnostics/intel_bdw_display_takeover.c kernel/diagnostics/intel_bdw_boot_scanout.c kernel/diagnostics/intel_bdw_ggtt.c kernel/src/scanout_space.c kernel/src/scanout_publish.c kernel/src/display_access.c
BDW_EDP_TAKEOVER_CASES := takeover-roundtrip takeover-range-protected takeover-reset-declined takeover-traffic-open takeover-bad-crc takeover-no-grant takeover-overlap takeover-foreign-lease takeover-epoch-replay takeover-root-drift takeover-bar-drift takeover-stale-epoch takeover-stale-rollback takeover-l3-before takeover-l3-held takeover-l3-selector takeover-drain-io takeover-drain-sequence takeover-drain-completion takeover-drain-result-owner
BDW_EDP_TAKEOVER_CASES += takeover-rmrr-scratch takeover-rmrr-private
BDW_EDP_TAKEOVER_CASES += takeover-framebuffer-alias takeover-late-framebuffer-alias takeover-dark-read-error
BDW_EDP_TAKEOVER_CASES += takeover-backing-scratch takeover-backing-private
BDW_EDP_TAKEOVER_CASES += takeover-requester-open takeover-requester-after-seed takeover-completion-after-seed
BDW_EDP_TAKEOVER_CASES += takeover-alias-seed takeover-alias-no-yield
BDW_EDP_TAKEOVER_CASES += takeover-probe-roundtrip takeover-probe-occupied takeover-probe-no-owner takeover-probe-reader-reopens
BDW_EDP_TAKEOVER_CASES += takeover-probe-owner-lost takeover-probe-epoch-lost takeover-probe-pte-drift takeover-probe-bad-crc
BDW_EDP_TAKEOVER_CASES += takeover-probe-dark-epoch-lost takeover-probe-dark-reissued-loan
BDW_EDP_TAKEOVER_CASES += takeover-write-no-dark-owner takeover-write-owner-lost
BDW_EDP_TAKEOVER_CASES += takeover-write-proxy-after-seed takeover-write-firmware-after-rollback
BDW_EDP_TAKEOVER_CASES += takeover-l3-before-engines
BDW_EDP_TAKEOVER_CASES += takeover-peer-provider-missing takeover-peer-pending takeover-peer-hold-lost takeover-l3-before-peer
BDW_EDP_TAKEOVER_CASES += takeover-probe-upper takeover-probe-upper-short-ggtt takeover-probe-upper-capacity-drift
BDW_EDP_TAKEOVER_CASES += takeover-probe-upper-outside takeover-probe-upper-no-size takeover-write-upper-refused
BDW_EDP_GUEST_OBJECTS := $(addprefix $(SCANOUT_GUEST_DIR)/,$(patsubst %.c,%.o,tools/test_intel_bdw_edp.c $(BDW_EDP_HOST_SOURCES)))
build/tests/intel-bdw-edp$(HOST_EXE): tools/test_intel_bdw_edp.c $(BDW_EDP_HOST_SOURCES) $(KERNEL_HEADERS)
	@mkdir -p $(dir $@)
	$(HOST_CC) -std=c11 -O2 -UNDEBUG -Wall -Wextra -Werror -I kernel/include $< $(BDW_EDP_HOST_SOURCES) -o $@
.PHONY: test-intel-bdw-edp
test-intel-bdw-edp: build/tests/intel-bdw-edp$(HOST_EXE)
	$<
	@for mode in $(BDW_EDP_TAKEOVER_CASES); do $< "$$mode" || exit; done
test-core: test-intel-bdw-edp

$(SCANOUT_GUEST_DIR)/edptakeover: $(BDW_EDP_GUEST_OBJECTS) $(USER_CRT0_OBJ) $(USER_LIB_A) userspace/app.ld
	$(LD) $(USER_APP_LDFLAGS) $(USER_CRT0_OBJ) $(BDW_EDP_GUEST_OBJECTS) $(USER_LIB_A) -o $@
.PHONY: smoke-intel-bdw-display-takeover
smoke-intel-bdw-display-takeover: $(SCANOUT_GUEST_DIR)/edptakeover $(KERNEL) $(USER_INIT) $(LIMINE_DIR)/.ready
	$(PYTHON) tools/scanout_owned_page_smoke.py --qemu $(QEMU) --takeover $(BDW_EDP_TAKEOVER_CASES)

INTEL_EDP_BASELINE_FLAGS := -DSRVROS_INTEL_EDP_BASELINE
INTEL_EDP_BASELINE_BASE := $(filter-out build/kernel/src/main.c.o build/kernel/src/drivers/intel_display_probe.c.o,$(KERNEL_OBJ))
INTEL_EDP_BASELINE_SOURCE := kernel/diagnostics/intel_bdw_edp_baseline.c
INTEL_EDP_PLATFORM_SOURCE := kernel/diagnostics/intel_bdw_edp_platform.c
build/intel-edp-baseline/boot.o: kernel/src/main.c kernel/src/boot_system_init.inc $(KERNEL_HEADERS) $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(INTEL_EDP_BASELINE_FLAGS) -c $< -o $@
build/intel-edp-baseline/probe.o: kernel/src/drivers/intel_display_probe.c $(wildcard kernel/src/drivers/*.inc) $(KERNEL_HEADERS) $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(INTEL_EDP_BASELINE_FLAGS) -Wframe-larger-than=2048 -c $< -o $@
build/intel-edp-baseline/core.o: $(INTEL_EDP_BASELINE_SOURCE) $(KERNEL_HEADERS) $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -Wframe-larger-than=2048 -c $< -o $@
build/intel-edp-baseline/platform.o: $(INTEL_EDP_PLATFORM_SOURCE) $(KERNEL_HEADERS) $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -Wframe-larger-than=2048 -c $< -o $@
build/intel-edp-baseline/recovery.o: kernel/diagnostics/intel_bdw_edp.c $(KERNEL_HEADERS) $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -Wframe-larger-than=2048 -c $< -o $@
build/intel-edp-baseline/source.o: kernel/diagnostics/intel_bdw_edp_source.c $(KERNEL_HEADERS) $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -Wframe-larger-than=2048 -c $< -o $@
build/intel-edp-baseline/pci-hold.o: kernel/diagnostics/intel_bdw_pci_hold.c $(KERNEL_HEADERS) $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -Wframe-larger-than=2048 -c $< -o $@
build/intel-edp-baseline/srvros.elf: build/intel-edp-baseline/boot.o build/intel-edp-baseline/probe.o build/intel-edp-baseline/core.o build/intel-edp-baseline/platform.o build/intel-edp-baseline/recovery.o build/intel-edp-baseline/source.o build/intel-edp-baseline/pci-hold.o build/intel-joint/page.o $(INTEL_EDP_BASELINE_BASE) kernel/linker.ld
	$(LD) $(LDFLAGS) $(filter-out kernel/linker.ld,$^) -o $@
INTEL_EDP_SPAN_DRAIN_FLAGS := $(INTEL_EDP_BASELINE_FLAGS) -DSRVROS_INTEL_EDP_SPAN_DRAIN
build/intel-edp-span-drain/boot.o: kernel/src/main.c kernel/src/boot_system_init.inc $(KERNEL_HEADERS) $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(INTEL_EDP_SPAN_DRAIN_FLAGS) -c $< -o $@
build/intel-edp-span-drain/probe.o: kernel/src/drivers/intel_display_probe.c $(wildcard kernel/src/drivers/*.inc) $(KERNEL_HEADERS) $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(INTEL_EDP_SPAN_DRAIN_FLAGS) -Wframe-larger-than=2048 -c $< -o $@
build/intel-edp-span-drain/vtd.o: kernel/diagnostics/intel_vtd_drain.c $(ZIG) $(KERNEL_HEADERS)
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -c $< -o $@
build/intel-edp-span-drain/srvros.elf: build/intel-edp-span-drain/boot.o build/intel-edp-span-drain/probe.o build/intel-edp-span-drain/vtd.o build/intel-edp-baseline/core.o build/intel-edp-baseline/platform.o build/intel-edp-baseline/recovery.o build/intel-edp-baseline/source.o build/intel-edp-baseline/pci-hold.o build/intel-joint/page.o $(INTEL_EDP_BASELINE_BASE) kernel/linker.ld
	$(LD) $(LDFLAGS) $(filter-out kernel/linker.ld,$^) -o $@
INTEL_EDP_ALIAS_FLIP_FLAGS := $(INTEL_EDP_BASELINE_FLAGS) -DSRVROS_INTEL_EDP_ALIAS_FLIP
build/intel-edp-alias-flip/boot.o: kernel/src/main.c kernel/src/boot_system_init.inc $(KERNEL_HEADERS) $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(INTEL_EDP_ALIAS_FLIP_FLAGS) -c $< -o $@
build/intel-edp-alias-flip/probe.o: kernel/src/drivers/intel_display_probe.c $(wildcard kernel/src/drivers/*.inc) $(KERNEL_HEADERS) $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(INTEL_EDP_ALIAS_FLIP_FLAGS) -Wframe-larger-than=2048 -c $< -o $@
build/intel-edp-alias-flip/%.o: kernel/diagnostics/%.c $(KERNEL_HEADERS) $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -Wframe-larger-than=2048 -c $< -o $@
build/intel-edp-alias-flip/srvros.elf: build/intel-edp-alias-flip/boot.o build/intel-edp-alias-flip/probe.o build/intel-edp-alias-flip/intel_bdw_primary_flip.o build/intel-edp-alias-flip/intel_bdw_flip_trial.o build/intel-edp-baseline/core.o build/intel-edp-baseline/platform.o build/intel-edp-baseline/recovery.o build/intel-edp-baseline/source.o build/intel-edp-baseline/pci-hold.o build/intel-joint/page.o $(INTEL_EDP_BASELINE_BASE) kernel/linker.ld
	$(LD) $(LDFLAGS) $(filter-out kernel/linker.ld,$^) -o $@
INTEL_EDP_PEER_DMA_FLAGS := $(INTEL_EDP_BASELINE_FLAGS) -DSRVROS_INTEL_PEER_DMA
build/intel-edp-peer-dma/boot.o: kernel/src/main.c kernel/src/boot_system_init.inc $(KERNEL_HEADERS) $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(INTEL_EDP_PEER_DMA_FLAGS) -c $< -o $@
build/intel-edp-peer-dma/probe.o: kernel/src/drivers/intel_display_probe.c $(wildcard kernel/src/drivers/*.inc) $(KERNEL_HEADERS) $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(INTEL_EDP_PEER_DMA_FLAGS) -Wframe-larger-than=2048 -c $< -o $@
build/intel-edp-peer-dma/%.o: kernel/diagnostics/%.c $(KERNEL_HEADERS) $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -Wframe-larger-than=2048 -c $< -o $@
build/intel-edp-peer-dma/requests.o: kernel/src/limine_requests.c $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(INTEL_EDP_PEER_DMA_FLAGS) -c $< -o $@
build/intel-edp-peer-dma/vmm.o: kernel/src/memory/vmm.c $(wildcard kernel/src/memory/vmm*.inc) $(KERNEL_HEADERS) $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -DSRVROS_AIR_SPLIT -c $< -o $@
build/intel-edp-peer-dma/srvros.elf: build/intel-edp-peer-dma/intel_bdw_vm.o build/intel-edp-peer-dma/intel_bdw_render.o build/intel-edp-peer-dma/intel_bdw_bcs_flush.o build/intel-edp-peer-dma/intel_bdw_bcs_context.o build/intel-edp-peer-dma/intel_bdw_private_frame.o build/intel-edp-peer-dma/intel_bdw_scanout_mapping.o build/intel-edp-peer-dma/boot.o build/intel-edp-peer-dma/probe.o build/intel-edp-peer-dma/air_efi_peer.o build/intel-edp-peer-dma/requests.o build/intel-edp-peer-dma/intel_peer_dma_control.o build/intel-edp-peer-dma/intel_peer_dma_tables.o build/intel-edp-peer-dma/intel_peer_pci_hold.o build/intel-edp-peer-dma/intel_vtd_drain.o build/intel-edp-baseline/core.o build/intel-edp-baseline/platform.o build/intel-edp-baseline/recovery.o build/intel-edp-baseline/source.o build/intel-edp-baseline/pci-hold.o build/intel-joint/page.o build/intel-edp-peer-dma/vmm.o $(filter-out build/kernel/src/limine_requests.c.o build/kernel/src/memory/vmm.c.o,$(INTEL_EDP_BASELINE_BASE)) kernel/linker.ld | build/intel-air-peer-preflight/AIRPEER.EFI
	$(LD) $(LDFLAGS) $(filter-out kernel/linker.ld,$^) -o $@
build/tests/intel-bdw-edp-baseline$(HOST_EXE): tools/test_intel_bdw_edp_baseline.c $(INTEL_EDP_BASELINE_SOURCE) $(INTEL_EDP_PLATFORM_SOURCE) $(KERNEL_HEADERS)
	@mkdir -p $(dir $@)
	$(HOST_CC) -std=c11 -O2 -UNDEBUG -Wall -Wextra -Werror -I kernel/include $< $(INTEL_EDP_BASELINE_SOURCE) $(INTEL_EDP_PLATFORM_SOURCE) -o $@
build/tests/intel-peer-color$(HOST_EXE): tools/test_intel_peer_color.c kernel/src/display_access.c kernel/diagnostics/intel_bdw_edp_baseline.c kernel/src/drivers/intel_peer_color.inc $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -UNDEBUG -Wall -Wextra -Werror -Ikernel/include $(filter %.c,$^) -o $@
.PHONY: test-intel-peer-color
test-intel-peer-color: build/tests/intel-peer-color$(HOST_EXE)
	@set -e; for mode in ok pitch foreign refused retained drift restore stale; do $< $$mode; echo "PASS color $$mode"; done
test-core: test-intel-peer-color

.PHONY: test-intel-bdw-edp-baseline
test-intel-bdw-edp-baseline: build/tests/intel-bdw-edp-baseline$(HOST_EXE)
	$<
build/tests/boot-edp-pci-hold$(HOST_EXE): tools/test_boot_edp_pci_hold.c tools/test_boot_system_init.c kernel/src/boot_system_init.inc
	@mkdir -p $(dir $@)
	$(HOST_CC) -std=c11 -O2 -UNDEBUG -Wall -Wextra -Werror $(INTEL_EDP_BASELINE_FLAGS) -I kernel/include $< -o $@
.PHONY: test-boot-edp-pci-hold
test-boot-edp-pci-hold: build/tests/boot-edp-pci-hold$(HOST_EXE)
	$<
build/tests/boot-edp-span-drain$(HOST_EXE): tools/test_boot_edp_pci_hold.c tools/test_boot_system_init.c kernel/src/boot_system_init.inc
	@mkdir -p $(dir $@)
	$(HOST_CC) -std=c11 -O2 -UNDEBUG -Wall -Wextra -Werror $(INTEL_EDP_SPAN_DRAIN_FLAGS) -I kernel/include $< -o $@
.PHONY: test-boot-edp-span-drain
test-boot-edp-span-drain: build/tests/boot-edp-span-drain$(HOST_EXE)
	$<
build/tests/boot-edp-alias-flip$(HOST_EXE): tools/test_boot_edp_pci_hold.c tools/test_boot_system_init.c kernel/src/boot_system_init.inc
	@mkdir -p $(dir $@)
	$(HOST_CC) -std=c11 -O2 -UNDEBUG -Wall -Wextra -Werror $(INTEL_EDP_ALIAS_FLIP_FLAGS) -I kernel/include $< -o $@
.PHONY: test-boot-edp-alias-flip
test-boot-edp-alias-flip: build/tests/boot-edp-alias-flip$(HOST_EXE)
	$<
test-core: test-intel-bdw-edp-baseline test-boot-edp-pci-hold

STOLEN_SCANOUT_HOST_SOURCES := kernel/diagnostics/intel_bdw_stolen_scanout.c
build/tests/intel-bdw-stolen-scanout$(HOST_EXE): tools/test_intel_bdw_stolen_scanout.c $(STOLEN_SCANOUT_HOST_SOURCES) $(KERNEL_HEADERS)
	@mkdir -p $(dir $@)
	$(HOST_CC) -std=c11 -O2 -UNDEBUG -Wall -Wextra -Werror -I kernel/include $< $(STOLEN_SCANOUT_HOST_SOURCES) -o $@
.PHONY: test-intel-bdw-stolen-scanout
test-intel-bdw-stolen-scanout: build/tests/intel-bdw-stolen-scanout$(HOST_EXE)
	PYTHONPATH=tools $(PYTHON) -m unittest -v test_intel_bdw_stolen_scanout
test-core: test-intel-bdw-stolen-scanout

build/intel-stolen/main.o: kernel/src/main.c kernel/src/boot_system_init.inc $(KERNEL_HEADERS) $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -DSRVROS_INTEL_STOLEN_CAPTURE -c $< -o $@
build/intel-stolen/probe.o: kernel/src/drivers/intel_stolen_probe.c $(KERNEL_HEADERS) $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -DSRVROS_INTEL_STOLEN_CAPTURE -c $< -o $@
build/intel-stolen/layout.o: kernel/diagnostics/intel_bdw_stolen_scanout.c $(KERNEL_HEADERS) $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -c $< -o $@
build/intel-stolen/%.o: kernel/diagnostics/intel_bdw_%.c $(KERNEL_HEADERS) $(ZIG)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -c $< -o $@
INTEL_STOLEN_BASE := $(filter-out build/kernel/src/main.c.o build/kernel/src/drivers/intel_stolen_probe.c.o,$(KERNEL_OBJ))
build/intel-stolen/srvros.elf: build/intel-stolen/main.o build/intel-stolen/probe.o build/intel-stolen/layout.o build/intel-bcs-context/context.o build/intel-joint/page.o build/intel-stolen/private_vm.o build/intel-stolen/bcs_flush.o build/intel-stolen/bcs_submit.o build/intel-stolen/bcs_port.o $(INTEL_STOLEN_BASE) kernel/linker.ld
	$(LD) $(LDFLAGS) build/intel-stolen/main.o build/intel-stolen/probe.o build/intel-stolen/layout.o build/intel-bcs-context/context.o build/intel-joint/page.o build/intel-stolen/private_vm.o build/intel-stolen/bcs_flush.o build/intel-stolen/bcs_submit.o build/intel-stolen/bcs_port.o $(INTEL_STOLEN_BASE) -o $@

# Isolated full-GT reset/fence-preservation protocol. Host only: no native
# image/adapter is enabled by this target or by the existing BCS8-only writer.
.PHONY: test-intel-bdw-gt-bootstrap
build/tests/intel-bdw-gt-bootstrap$(HOST_EXE): tools/test_intel_bdw_gt_bootstrap.c kernel/diagnostics/intel_bdw_gt_bootstrap.c $(KERNEL_HEADERS)
	@mkdir -p $(dir $@)
	$(HOST_CC) -std=c11 -O2 -UNDEBUG -Wall -Wextra -Werror -I kernel/include $< kernel/diagnostics/intel_bdw_gt_bootstrap.c -o $@
build/tests/intel-bdw-gt-bootstrap-policy$(HOST_EXE): tools/test_intel_bdw_gt_bootstrap.c kernel/diagnostics/intel_bdw_gt_bootstrap.c $(KERNEL_HEADERS)
	@mkdir -p $(dir $@)
	$(HOST_CC) -DSRVROS_INTEL_VTD_DRAIN -std=c11 -O2 -UNDEBUG -Wall -Wextra -Werror -I kernel/include $< kernel/diagnostics/intel_bdw_gt_bootstrap.c -o $@
test-intel-bdw-gt-bootstrap: build/tests/intel-bdw-gt-bootstrap$(HOST_EXE) build/tests/intel-bdw-gt-bootstrap-policy$(HOST_EXE)
	PYTHONPATH=tools $(PYTHON) -m unittest -v test_intel_bdw_gt_bootstrap

# Combined v36 original-held remapper + System Agent invalidation diagnostic.
INTEL_GGTT_NATIVE_FLAGS := $(INTEL_VTD_DRAIN_FLAGS) -DSRVROS_INTEL_GGTT_NATIVE
build/intel-ggtt-native/main.o: kernel/src/main.c $(wildcard kernel/src/drivers/*.inc) $(ZIG) $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(INTEL_GGTT_NATIVE_FLAGS) -Wframe-larger-than=2048 -c $< -o $@
build/intel-ggtt-native/probe.o: kernel/src/drivers/intel_display_probe.c $(wildcard kernel/src/drivers/*.inc) $(ZIG) $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(INTEL_GGTT_NATIVE_FLAGS) -Wframe-larger-than=2048 -c $< -o $@
build/intel-ggtt-native/requests.o: kernel/src/limine_requests.c $(wildcard kernel/src/drivers/*.inc) $(ZIG) $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(INTEL_GGTT_NATIVE_FLAGS) -Wframe-larger-than=2048 -c $< -o $@
build/intel-ggtt-native/invalidate.o: kernel/diagnostics/intel_ggtt_invalidate.c $(wildcard kernel/src/drivers/*.inc) $(ZIG) $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(INTEL_GGTT_NATIVE_FLAGS) -Wframe-larger-than=2048 -c $< -o $@
build/intel-ggtt-native/srvros.elf: build/intel-ggtt-native/invalidate.o build/intel-vtd-drain/drain.o build/intel-vtd-drain/engines.o build/intel-vtd-drain/requester.o build/kernel/src/drivers/intel_pci_requester.c.o build/intel-vtd-drain/transfer.o build/intel-vtd-drain/buffers.o build/intel-joint/page.o build/intel-ggtt-native/main.o build/intel-ggtt-native/probe.o build/intel-ggtt-native/requests.o build/intel-vtd-drain/reset.o build/intel-vtd-drain/source.o build/intel-ring-transition/transition.o build/intel-joint/joint.o $(filter-out build/kernel/src/main.c.o,$(INTEL_WAKE_BASE)) kernel/linker.ld
	$(LD) $(LDFLAGS) $(filter %.o,$^) -o $@
build/tests/intel-ggtt-native$(HOST_EXE): tools/test_intel_ggtt_native.c kernel/src/x86_cache.c tools/test_intel_startup_transfer_adapter.c tools/test_intel_nonzero_source_adapter.c tools/test_intel_nonzero_reset_adapter.c tools/test_intel_ring_transition_adapter.c tools/test_intel_display_probe.c kernel/src/drivers/intel_display_probe.c $(wildcard kernel/src/drivers/*.inc) $(INTEL_RING_TRANSITION_HOST_SOURCES) $(INTEL_STARTUP_TRANSFER_HOST_EXTRA) kernel/diagnostics/intel_source_requester.c kernel/diagnostics/intel_source_engines.c kernel/src/drivers/intel_pci_requester.c kernel/diagnostics/intel_nonzero_reset.c kernel/diagnostics/intel_nonzero_source.c $(KERNEL_HEADERS) $(LIMINE_PROTOCOL_DIR)/.ready kernel/diagnostics/intel_vtd_drain.c tools/test_intel_vtd_native.c kernel/diagnostics/intel_ggtt_invalidate.c
	@mkdir -p $(@D)
	$(HOST_CC) $(INTEL_GGTT_NATIVE_FLAGS) -std=c11 -O2 -Wall -Wextra -Werror -I shared/include -I kernel/include -I $(LIMINE_PROTOCOL_DIR)/include $< kernel/src/x86_cache.c $(INTEL_RING_TRANSITION_HOST_SOURCES) $(INTEL_STARTUP_TRANSFER_HOST_EXTRA) kernel/diagnostics/intel_source_requester.c kernel/diagnostics/intel_source_engines.c kernel/src/drivers/intel_pci_requester.c kernel/diagnostics/intel_nonzero_reset.c kernel/diagnostics/intel_nonzero_source.c kernel/diagnostics/intel_vtd_drain.c kernel/diagnostics/intel_ggtt_invalidate.c -o $@


# Separate CPU-owned private command-memory lifetime; no GPU submission.
INTEL_COMMAND_MEMORY_FLAGS := $(INTEL_GGTT_NATIVE_FLAGS) -DSRVROS_INTEL_COMMAND_MEMORY
build/intel-command-memory/main.o: kernel/src/main.c $(wildcard kernel/src/drivers/*.inc) $(ZIG) $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(INTEL_COMMAND_MEMORY_FLAGS) -Wframe-larger-than=2048 -c $< -o $@
build/intel-command-memory/probe.o: kernel/src/drivers/intel_display_probe.c $(wildcard kernel/src/drivers/*.inc) $(ZIG) $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(INTEL_COMMAND_MEMORY_FLAGS) -Wframe-larger-than=2048 -c $< -o $@
build/intel-command-memory/requests.o: kernel/src/limine_requests.c $(wildcard kernel/src/drivers/*.inc) $(ZIG) $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(INTEL_COMMAND_MEMORY_FLAGS) -Wframe-larger-than=2048 -c $< -o $@
build/intel-command-memory/owner.o: kernel/diagnostics/intel_command_memory.c $(ZIG) $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(INTEL_COMMAND_MEMORY_FLAGS) -Wframe-larger-than=2048 -c $< -o $@
build/intel-command-memory/srvros.elf: build/intel-command-memory/owner.o build/intel-ggtt-native/invalidate.o build/intel-vtd-drain/drain.o build/intel-vtd-drain/engines.o build/intel-vtd-drain/requester.o build/kernel/src/drivers/intel_pci_requester.c.o build/intel-vtd-drain/transfer.o build/intel-vtd-drain/buffers.o build/intel-joint/page.o build/intel-command-memory/main.o build/intel-command-memory/probe.o build/intel-command-memory/requests.o build/intel-vtd-drain/reset.o build/intel-vtd-drain/source.o build/intel-ring-transition/transition.o build/intel-joint/joint.o $(filter-out build/kernel/src/main.c.o,$(INTEL_WAKE_BASE)) kernel/linker.ld
	$(LD) $(LDFLAGS) $(filter %.o,$^) -o $@
build/tests/intel-command-native$(HOST_EXE): tools/test_intel_command_native.c tools/test_intel_source_audit_adapter.c tools/test_intel_source_engines_adapter.c tools/test_intel_source_requester_adapter.c tools/test_intel_startup_source_adapter.c tools/fixture_server.h  kernel/src/x86_cache.c tools/test_intel_startup_transfer_adapter.c tools/test_intel_nonzero_source_adapter.c tools/test_intel_nonzero_reset_adapter.c tools/test_intel_ring_transition_adapter.c tools/test_intel_display_probe.c kernel/src/drivers/intel_display_probe.c $(wildcard kernel/src/drivers/*.inc) $(INTEL_RING_TRANSITION_HOST_SOURCES) $(INTEL_STARTUP_TRANSFER_HOST_EXTRA) kernel/diagnostics/intel_source_requester.c kernel/diagnostics/intel_source_engines.c kernel/src/drivers/intel_pci_requester.c kernel/diagnostics/intel_nonzero_reset.c kernel/diagnostics/intel_nonzero_source.c $(KERNEL_HEADERS) $(LIMINE_PROTOCOL_DIR)/.ready kernel/diagnostics/intel_vtd_drain.c tools/test_intel_vtd_native.c kernel/diagnostics/intel_ggtt_invalidate.c tools/test_intel_ggtt_native.c kernel/diagnostics/intel_command_memory.c
	@mkdir -p $(@D)
	$(HOST_CC) $(INTEL_COMMAND_MEMORY_FLAGS) -std=c11 -O2 -Wall -Wextra -Werror -I shared/include -I kernel/include -I $(LIMINE_PROTOCOL_DIR)/include $< kernel/src/x86_cache.c $(INTEL_RING_TRANSITION_HOST_SOURCES) $(INTEL_STARTUP_TRANSFER_HOST_EXTRA) kernel/diagnostics/intel_source_requester.c kernel/diagnostics/intel_source_engines.c kernel/src/drivers/intel_pci_requester.c kernel/diagnostics/intel_nonzero_reset.c kernel/diagnostics/intel_nonzero_source.c kernel/diagnostics/intel_vtd_drain.c kernel/diagnostics/intel_ggtt_invalidate.c kernel/diagnostics/intel_command_memory.c -o $@

# Paired native ownership prerequisites; no GPU publication or submission.
INTEL_COMMAND_OWNERSHIP_FLAGS := $(INTEL_COMMAND_MEMORY_FLAGS) -DSRVROS_INTEL_COMMAND_OWNERSHIP
build/intel-command-ownership/main.o: kernel/src/main.c $(wildcard kernel/src/drivers/*.inc) $(ZIG) $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(INTEL_COMMAND_OWNERSHIP_FLAGS) -Wframe-larger-than=2048 -c $< -o $@
build/intel-command-ownership/probe.o: kernel/src/drivers/intel_display_probe.c $(wildcard kernel/src/drivers/*.inc) $(ZIG) $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(INTEL_COMMAND_OWNERSHIP_FLAGS) -Wframe-larger-than=2048 -c $< -o $@
build/intel-command-ownership/requests.o: kernel/src/limine_requests.c $(wildcard kernel/src/drivers/*.inc) $(ZIG) $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(INTEL_COMMAND_OWNERSHIP_FLAGS) -Wframe-larger-than=2048 -c $< -o $@
build/intel-command-ownership/srvros.elf: build/intel-command-memory/owner.o build/intel-ggtt-native/invalidate.o build/intel-vtd-drain/drain.o build/intel-vtd-drain/engines.o build/intel-vtd-drain/requester.o build/kernel/src/drivers/intel_pci_requester.c.o build/intel-vtd-drain/transfer.o build/intel-vtd-drain/buffers.o build/intel-joint/page.o build/intel-command-ownership/main.o build/intel-command-ownership/probe.o build/intel-command-ownership/requests.o build/intel-vtd-drain/reset.o build/intel-vtd-drain/source.o build/intel-ring-transition/transition.o build/intel-joint/joint.o build/intel-command-ownership/log-ring.o build/intel-command-ownership/log-save.o $(filter-out build/kernel/src/main.c.o build/kernel/src/bootlog.c.o build/kernel/src/workspace_log.c.o,$(INTEL_WAKE_BASE)) kernel/linker.ld
	$(LD) $(LDFLAGS) $(filter %.o,$^) -o $@

build/tests/intel-command-ownership$(HOST_EXE): tools/test_intel_command_ownership.c tools/test_intel_command_native.c tools/test_intel_source_audit_adapter.c tools/test_intel_source_engines_adapter.c tools/test_intel_source_requester_adapter.c tools/test_intel_startup_source_adapter.c tools/fixture_server.h  kernel/src/x86_cache.c tools/test_intel_startup_transfer_adapter.c tools/test_intel_nonzero_source_adapter.c tools/test_intel_nonzero_reset_adapter.c tools/test_intel_ring_transition_adapter.c tools/test_intel_display_probe.c kernel/src/drivers/intel_display_probe.c $(wildcard kernel/src/drivers/*.inc) $(INTEL_RING_TRANSITION_HOST_SOURCES) $(INTEL_STARTUP_TRANSFER_HOST_EXTRA) kernel/diagnostics/intel_source_requester.c kernel/diagnostics/intel_source_engines.c kernel/src/drivers/intel_pci_requester.c kernel/diagnostics/intel_nonzero_reset.c kernel/diagnostics/intel_nonzero_source.c $(KERNEL_HEADERS) $(LIMINE_PROTOCOL_DIR)/.ready kernel/diagnostics/intel_vtd_drain.c tools/test_intel_vtd_native.c kernel/diagnostics/intel_ggtt_invalidate.c tools/test_intel_ggtt_native.c kernel/diagnostics/intel_command_memory.c
	@mkdir -p $(@D)
	$(HOST_CC) $(INTEL_COMMAND_OWNERSHIP_FLAGS) -std=c11 -O2 -Wall -Wextra -Werror -I shared/include -I kernel/include -I $(LIMINE_PROTOCOL_DIR)/include $< kernel/src/x86_cache.c $(INTEL_RING_TRANSITION_HOST_SOURCES) $(INTEL_STARTUP_TRANSFER_HOST_EXTRA) kernel/diagnostics/intel_source_requester.c kernel/diagnostics/intel_source_engines.c kernel/src/drivers/intel_pci_requester.c kernel/diagnostics/intel_nonzero_reset.c kernel/diagnostics/intel_nonzero_source.c kernel/diagnostics/intel_vtd_drain.c kernel/diagnostics/intel_ggtt_invalidate.c kernel/diagnostics/intel_command_memory.c -o $@

.PHONY: test-intel-command-ownership
test-intel-command-ownership: build/tests/intel-command-ownership$(HOST_EXE) build/intel-command-ownership/probe.o build/tests/bootlog-ownership$(HOST_EXE) build/tests/workspace-log-ownership$(HOST_EXE)
	PYTHONPATH=tools $(PYTHON) -m unittest -v test_intel_command_ownership

build/intel-command-ownership/log-ring.o: kernel/src/bootlog.c $(ZIG) $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(INTEL_COMMAND_OWNERSHIP_FLAGS) -Wframe-larger-than=2048 -c $< -o $@
build/intel-command-ownership/log-save.o: kernel/src/workspace_log.c $(ZIG) $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(INTEL_COMMAND_OWNERSHIP_FLAGS) -Wframe-larger-than=36864 -c $< -o $@
build/tests/bootlog-ownership$(HOST_EXE): tools/test_bootlog.c kernel/src/bootlog.c kernel/include/srvros/bootlog.h
	@mkdir -p $(@D)
	$(HOST_CC) -DSRVROS_INTEL_COMMAND_OWNERSHIP -std=c11 -O2 -Wall -Wextra -Werror -I shared/include -I kernel/include $< -o $@
build/tests/workspace-log-ownership$(HOST_EXE): tools/test_workspace_log.c kernel/src/workspace_log.c $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(HOST_CC) -DSRVROS_INTEL_COMMAND_OWNERSHIP -std=c11 -O2 -Wall -Wextra -Werror -I shared/include -I kernel/include $< -o $@

# Separate original full-GT reset/fence/new-epoch diagnostic. No legacy reset.
INTEL_GT_BOOTSTRAP_FLAGS := $(INTEL_RING_ENTRY_FLAGS) -DSRVROS_INTEL_GT_BOOTSTRAP_NATIVE
build/intel-gt-bootstrap/main.o: kernel/src/main.c kernel/src/boot_system_init.inc $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(INTEL_GT_BOOTSTRAP_FLAGS) -Wframe-larger-than=2048 -c $< -o $@
build/intel-gt-bootstrap/probe.o: kernel/src/drivers/intel_display_probe.c $(wildcard kernel/src/drivers/*.inc) $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(INTEL_GT_BOOTSTRAP_FLAGS) -Wframe-larger-than=2048 -c $< -o $@
build/intel-gt-bootstrap/requests.o: kernel/src/limine_requests.c $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(INTEL_GT_BOOTSTRAP_FLAGS) -Wframe-larger-than=2048 -c $< -o $@
build/intel-gt-bootstrap/bootstrap.o: kernel/diagnostics/intel_bdw_gt_bootstrap.c $(ZIG) $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(INTEL_GT_BOOTSTRAP_FLAGS) -Wframe-larger-than=2048 -c $< -o $@
build/intel-gt-bootstrap/srvros.elf: build/intel-gt-bootstrap/main.o build/intel-gt-bootstrap/probe.o build/intel-gt-bootstrap/requests.o build/intel-gt-bootstrap/bootstrap.o build/intel-gt-bootstrap/log-ring.o build/intel-gt-bootstrap/log-save.o build/kernel/src/drivers/intel_pci_requester.c.o build/intel-ring-transition/transition.o build/intel-joint/joint.o $(filter-out build/kernel/src/main.c.o build/kernel/src/bootlog.c.o build/kernel/src/workspace_log.c.o,$(INTEL_WAKE_BASE)) kernel/linker.ld
	$(LD) $(LDFLAGS) $(filter %.o,$^) -o $@
build/tests/intel-gt-bootstrap-adapter$(HOST_EXE): tools/test_intel_gt_bootstrap_adapter.c tools/test_intel_ring_transition_adapter.c tools/test_intel_display_probe.c kernel/src/drivers/intel_display_probe.c $(wildcard kernel/src/drivers/*.inc) $(INTEL_RING_TRANSITION_HOST_SOURCES) kernel/diagnostics/intel_bdw_gt_bootstrap.c kernel/src/drivers/intel_pci_requester.c kernel/src/x86_cache.c $(KERNEL_HEADERS) $(LIMINE_PROTOCOL_DIR)/.ready
	@mkdir -p $(@D)
	$(HOST_CC) $(INTEL_GT_BOOTSTRAP_FLAGS) -std=c11 -O2 -Wall -Wextra -Werror -I shared/include -I kernel/include -I $(LIMINE_PROTOCOL_DIR)/include $< $(INTEL_RING_TRANSITION_HOST_SOURCES) kernel/diagnostics/intel_bdw_gt_bootstrap.c kernel/src/drivers/intel_pci_requester.c kernel/src/x86_cache.c -o $@

build/intel-gt-bootstrap/log-ring.o: kernel/src/bootlog.c $(ZIG) $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(INTEL_GT_BOOTSTRAP_FLAGS) -Wframe-larger-than=2048 -c $< -o $@
build/intel-gt-bootstrap/log-save.o: kernel/src/workspace_log.c $(ZIG) $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(INTEL_GT_BOOTSTRAP_FLAGS) -Wframe-larger-than=36864 -c $< -o $@
.PHONY: test-intel-gt-bootstrap-native
test-intel-gt-bootstrap-native: build/tests/intel-gt-bootstrap-adapter build/tests/intel-gt-boot build/intel-gt-bootstrap/probe.o
	PYTHONPATH=tools $(PYTHON) -m unittest -v test_intel_gt_bootstrap_native

build/tests/boot-gt-bootstrap$(HOST_EXE): tools/test_boot_gt_bootstrap.c tools/test_boot_system_init.c kernel/src/boot_system_init.inc kernel/src/drivers/intel_gt_boot.c $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(HOST_CC) $(INTEL_GT_BOOTSTRAP_FLAGS) -std=c11 -O2 -Wall -Wextra -Werror -Ikernel/include $< kernel/src/drivers/intel_gt_boot.c -o $@

build/tests/bootlog-bootstrap$(HOST_EXE): tools/test_bootlog.c kernel/src/bootlog.c kernel/include/srvros/bootlog.h
	@mkdir -p $(@D)
	$(HOST_CC) -DSRVROS_INTEL_GT_BOOTSTRAP_NATIVE -std=c11 -O2 -Wall -Wextra -Werror -I shared/include -I kernel/include $< -o $@
build/tests/workspace-log-bootstrap$(HOST_EXE): tools/test_workspace_log.c kernel/src/workspace_log.c $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(HOST_CC) -DSRVROS_INTEL_GT_BOOTSTRAP_NATIVE -std=c11 -O2 -Wall -Wextra -Werror -I shared/include -I kernel/include $< -o $@

# Explicit user-requested wide software-budget diagnostic. Never default objects.
INTEL_GT_SECONDS_FLAGS := $(INTEL_GT_BOOTSTRAP_FLAGS) -DSRVROS_INTEL_GT_SECONDS
build/intel-gt-seconds/main.o: kernel/src/main.c $(wildcard kernel/src/drivers/*.inc) $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(INTEL_GT_SECONDS_FLAGS) -Wframe-larger-than=2048 -c $< -o $@
build/intel-gt-seconds/probe.o: kernel/src/drivers/intel_display_probe.c $(wildcard kernel/src/drivers/*.inc) $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(INTEL_GT_SECONDS_FLAGS) -Wframe-larger-than=2048 -c $< -o $@
build/intel-gt-seconds/requests.o: kernel/src/limine_requests.c $(wildcard kernel/src/drivers/*.inc) $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(INTEL_GT_SECONDS_FLAGS) -Wframe-larger-than=2048 -c $< -o $@
build/intel-gt-seconds/bootstrap.o: kernel/diagnostics/intel_bdw_gt_bootstrap.c $(wildcard kernel/src/drivers/*.inc) $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(INTEL_GT_SECONDS_FLAGS) -Wframe-larger-than=2048 -c $< -o $@
build/intel-gt-seconds/joint.o: kernel/diagnostics/intel_hda_gpu.c $(wildcard kernel/src/drivers/*.inc) $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(INTEL_GT_SECONDS_FLAGS) -Wframe-larger-than=2048 -c $< -o $@
build/intel-gt-seconds/gt-access.o: kernel/src/drivers/intel_gt_access.c $(wildcard kernel/src/drivers/*.inc) $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(INTEL_GT_SECONDS_FLAGS) -Wframe-larger-than=2048 -c $< -o $@
build/intel-gt-seconds/hda-owner.o: kernel/src/drivers/intel_hda_owner.c $(wildcard kernel/src/drivers/*.inc) $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(INTEL_GT_SECONDS_FLAGS) -Wframe-larger-than=2048 -c $< -o $@
build/intel-gt-seconds/boot.o: kernel/src/drivers/intel_gt_boot.c $(wildcard kernel/src/drivers/*.inc) $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(INTEL_GT_SECONDS_FLAGS) -Wframe-larger-than=2048 -c $< -o $@
build/intel-gt-seconds/log-ring.o: kernel/src/bootlog.c $(wildcard kernel/src/drivers/*.inc) $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(INTEL_GT_SECONDS_FLAGS) -Wframe-larger-than=2048 -c $< -o $@
build/intel-gt-seconds/log-save.o: kernel/src/workspace_log.c $(wildcard kernel/src/drivers/*.inc) $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(INTEL_GT_SECONDS_FLAGS) -Wframe-larger-than=36864 -c $< -o $@
INTEL_GT_SECONDS_EXCLUDE := build/kernel/src/main.c.o build/kernel/src/bootlog.c.o build/kernel/src/workspace_log.c.o build/kernel/src/drivers/intel_gt_access.c.o build/kernel/src/drivers/intel_hda_owner.c.o build/kernel/src/drivers/intel_gt_boot.c.o
build/intel-gt-seconds/srvros.elf: build/intel-gt-seconds/main.o build/intel-gt-seconds/probe.o build/intel-gt-seconds/requests.o build/intel-gt-seconds/bootstrap.o build/intel-gt-seconds/joint.o build/intel-gt-seconds/gt-access.o build/intel-gt-seconds/hda-owner.o build/intel-gt-seconds/boot.o build/intel-gt-seconds/log-ring.o build/intel-gt-seconds/log-save.o build/kernel/src/drivers/intel_pci_requester.c.o build/intel-ring-transition/transition.o $(filter-out $(INTEL_GT_SECONDS_EXCLUDE),$(INTEL_WAKE_BASE)) kernel/linker.ld
	$(LD) $(LDFLAGS) $(filter %.o,$^) -o $@
build/tests/intel-gt-seconds-adapter$(HOST_EXE): tools/test_intel_gt_bootstrap_adapter.c $(wildcard tools/test_intel*adapter.c) tools/test_intel_display_probe.c $(wildcard kernel/src/drivers/*.inc) $(INTEL_RING_TRANSITION_HOST_SOURCES) kernel/diagnostics/intel_bdw_gt_bootstrap.c kernel/src/drivers/intel_pci_requester.c kernel/src/x86_cache.c $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(HOST_CC) $(INTEL_GT_SECONDS_FLAGS) -std=c11 -O2 -Wall -Wextra -Werror -I shared/include -I kernel/include -I $(LIMINE_PROTOCOL_DIR)/include $< $(INTEL_RING_TRANSITION_HOST_SOURCES) kernel/diagnostics/intel_bdw_gt_bootstrap.c kernel/src/drivers/intel_pci_requester.c kernel/src/x86_cache.c -o $@
build/tests/intel-gt-seconds-boot$(HOST_EXE): tools/test_intel_gt_boot.c kernel/src/drivers/intel_gt_boot.c $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(HOST_CC) $(INTEL_GT_SECONDS_FLAGS) -std=c11 -O2 -Wall -Wextra -Werror -I kernel/include $< kernel/src/drivers/intel_gt_boot.c -o $@

# Separate practical aggregate policy selected from three native timing samples.
INTEL_GT_PRACTICAL_FLAGS := $(INTEL_GT_BOOTSTRAP_FLAGS) -DSRVROS_INTEL_GT_PRACTICAL
build/intel-gt-practical/main.o: kernel/src/main.c $(wildcard kernel/src/drivers/*.inc) $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(INTEL_GT_PRACTICAL_FLAGS) -Wframe-larger-than=2048 -c $< -o $@
build/intel-gt-practical/probe.o: kernel/src/drivers/intel_display_probe.c $(wildcard kernel/src/drivers/*.inc) $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(INTEL_GT_PRACTICAL_FLAGS) -Wframe-larger-than=2048 -c $< -o $@
build/intel-gt-practical/requests.o: kernel/src/limine_requests.c $(wildcard kernel/src/drivers/*.inc) $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(INTEL_GT_PRACTICAL_FLAGS) -Wframe-larger-than=2048 -c $< -o $@
build/intel-gt-practical/bootstrap.o: kernel/diagnostics/intel_bdw_gt_bootstrap.c $(wildcard kernel/src/drivers/*.inc) $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(INTEL_GT_PRACTICAL_FLAGS) -Wframe-larger-than=2048 -c $< -o $@
build/intel-gt-practical/joint.o: kernel/diagnostics/intel_hda_gpu.c $(wildcard kernel/src/drivers/*.inc) $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(INTEL_GT_PRACTICAL_FLAGS) -Wframe-larger-than=2048 -c $< -o $@
build/intel-gt-practical/gt-access.o: kernel/src/drivers/intel_gt_access.c $(wildcard kernel/src/drivers/*.inc) $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(INTEL_GT_PRACTICAL_FLAGS) -Wframe-larger-than=2048 -c $< -o $@
build/intel-gt-practical/hda-owner.o: kernel/src/drivers/intel_hda_owner.c $(wildcard kernel/src/drivers/*.inc) $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(INTEL_GT_PRACTICAL_FLAGS) -Wframe-larger-than=2048 -c $< -o $@
build/intel-gt-practical/boot.o: kernel/src/drivers/intel_gt_boot.c $(wildcard kernel/src/drivers/*.inc) $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(INTEL_GT_PRACTICAL_FLAGS) -Wframe-larger-than=2048 -c $< -o $@
build/intel-gt-practical/log-ring.o: kernel/src/bootlog.c $(wildcard kernel/src/drivers/*.inc) $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(INTEL_GT_PRACTICAL_FLAGS) -Wframe-larger-than=2048 -c $< -o $@
build/intel-gt-practical/log-save.o: kernel/src/workspace_log.c $(wildcard kernel/src/drivers/*.inc) $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(INTEL_GT_PRACTICAL_FLAGS) -Wframe-larger-than=36864 -c $< -o $@
INTEL_GT_PRACTICAL_EXCLUDE := build/kernel/src/main.c.o build/kernel/src/bootlog.c.o build/kernel/src/workspace_log.c.o build/kernel/src/drivers/intel_gt_access.c.o build/kernel/src/drivers/intel_hda_owner.c.o build/kernel/src/drivers/intel_gt_boot.c.o
build/intel-gt-practical/srvros.elf: build/intel-gt-practical/main.o build/intel-gt-practical/probe.o build/intel-gt-practical/requests.o build/intel-gt-practical/bootstrap.o build/intel-gt-practical/joint.o build/intel-gt-practical/gt-access.o build/intel-gt-practical/hda-owner.o build/intel-gt-practical/boot.o build/intel-gt-practical/log-ring.o build/intel-gt-practical/log-save.o build/kernel/src/drivers/intel_pci_requester.c.o build/intel-ring-transition/transition.o $(filter-out $(INTEL_GT_PRACTICAL_EXCLUDE),$(INTEL_WAKE_BASE)) kernel/linker.ld
	$(LD) $(LDFLAGS) $(filter %.o,$^) -o $@
build/tests/intel-gt-practical-adapter$(HOST_EXE): tools/test_intel_gt_bootstrap_adapter.c $(wildcard tools/test_intel*adapter.c) tools/test_intel_display_probe.c $(wildcard kernel/src/drivers/*.inc) $(INTEL_RING_TRANSITION_HOST_SOURCES) kernel/diagnostics/intel_bdw_gt_bootstrap.c kernel/src/drivers/intel_pci_requester.c kernel/src/x86_cache.c $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(HOST_CC) $(INTEL_GT_PRACTICAL_FLAGS) -std=c11 -O2 -Wall -Wextra -Werror -I shared/include -I kernel/include -I $(LIMINE_PROTOCOL_DIR)/include $< $(INTEL_RING_TRANSITION_HOST_SOURCES) kernel/diagnostics/intel_bdw_gt_bootstrap.c kernel/src/drivers/intel_pci_requester.c kernel/src/x86_cache.c -o $@
build/tests/intel-gt-practical-boot$(HOST_EXE): tools/test_intel_gt_boot.c kernel/src/drivers/intel_gt_boot.c $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(HOST_CC) $(INTEL_GT_PRACTICAL_FLAGS) -std=c11 -O2 -Wall -Wextra -Werror -I kernel/include $< kernel/src/drivers/intel_gt_boot.c -o $@

# Original full-GT post-reset memory child; isolated from legacy BCS owners.
INTEL_GT_MEMORY_FLAGS := $(INTEL_GT_PRACTICAL_FLAGS) -DSRVROS_INTEL_GT_MEMORY_PREPARE
build/intel-gt-memory/main.o: kernel/src/main.c $(wildcard kernel/src/drivers/*.inc) $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(INTEL_GT_MEMORY_FLAGS) -Wframe-larger-than=2048 -c $< -o $@
build/intel-gt-memory/probe.o: kernel/src/drivers/intel_display_probe.c $(wildcard kernel/src/drivers/*.inc) $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(INTEL_GT_MEMORY_FLAGS) -Wframe-larger-than=2048 -c $< -o $@
build/intel-gt-memory/requests.o: kernel/src/limine_requests.c $(wildcard kernel/src/drivers/*.inc) $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(INTEL_GT_MEMORY_FLAGS) -Wframe-larger-than=2048 -c $< -o $@
build/intel-gt-memory/bootstrap.o: kernel/diagnostics/intel_bdw_gt_bootstrap.c $(wildcard kernel/src/drivers/*.inc) $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(INTEL_GT_MEMORY_FLAGS) -Wframe-larger-than=2048 -c $< -o $@
build/intel-gt-memory/joint.o: kernel/diagnostics/intel_hda_gpu.c $(wildcard kernel/src/drivers/*.inc) $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(INTEL_GT_MEMORY_FLAGS) -Wframe-larger-than=2048 -c $< -o $@
build/intel-gt-memory/gt-access.o: kernel/src/drivers/intel_gt_access.c $(wildcard kernel/src/drivers/*.inc) $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(INTEL_GT_MEMORY_FLAGS) -Wframe-larger-than=2048 -c $< -o $@
build/intel-gt-memory/hda-owner.o: kernel/src/drivers/intel_hda_owner.c $(wildcard kernel/src/drivers/*.inc) $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(INTEL_GT_MEMORY_FLAGS) -Wframe-larger-than=2048 -c $< -o $@
build/intel-gt-memory/boot.o: kernel/src/drivers/intel_gt_boot.c $(wildcard kernel/src/drivers/*.inc) $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(INTEL_GT_MEMORY_FLAGS) -Wframe-larger-than=2048 -c $< -o $@
build/intel-gt-memory/log-ring.o: kernel/src/bootlog.c $(wildcard kernel/src/drivers/*.inc) $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(INTEL_GT_MEMORY_FLAGS) -Wframe-larger-than=2048 -c $< -o $@
build/intel-gt-memory/log-save.o: kernel/src/workspace_log.c $(wildcard kernel/src/drivers/*.inc) $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(INTEL_GT_MEMORY_FLAGS) -Wframe-larger-than=36864 -c $< -o $@
INTEL_GT_MEMORY_EXCLUDE := build/kernel/src/main.c.o build/kernel/src/bootlog.c.o build/kernel/src/workspace_log.c.o build/kernel/src/drivers/intel_gt_access.c.o build/kernel/src/drivers/intel_hda_owner.c.o build/kernel/src/drivers/intel_gt_boot.c.o
build/intel-gt-memory/vtd.o: kernel/diagnostics/intel_vtd_drain.c $(ZIG) $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(INTEL_GT_MEMORY_FLAGS) -Wframe-larger-than=4096 -c $< -o $@
build/intel-gt-memory/ggtt.o: kernel/diagnostics/intel_ggtt_invalidate.c $(ZIG) $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(INTEL_GT_MEMORY_FLAGS) -Wframe-larger-than=2048 -c $< -o $@
INTEL_GT_MEMORY_HEAD := build/intel-gt-memory/vtd.o build/intel-gt-memory/ggtt.o build/intel-gt-memory/main.o
INTEL_GT_MEMORY_OWNER := build/intel-gt-memory/requests.o build/intel-gt-memory/bootstrap.o build/intel-gt-memory/joint.o build/intel-gt-memory/gt-access.o build/intel-gt-memory/hda-owner.o
INTEL_GT_MEMORY_BASE := build/intel-gt-memory/log-ring.o build/intel-gt-memory/log-save.o build/kernel/src/drivers/intel_pci_requester.c.o build/intel-ring-transition/transition.o $(filter-out $(INTEL_GT_MEMORY_EXCLUDE),$(INTEL_WAKE_BASE))
build/intel-gt-memory/srvros.elf: $(INTEL_GT_MEMORY_HEAD) build/intel-gt-memory/probe.o $(INTEL_GT_MEMORY_OWNER) build/intel-gt-memory/boot.o $(INTEL_GT_MEMORY_BASE) kernel/linker.ld
	$(LD) $(LDFLAGS) $(filter %.o,$^) -o $@
build/tests/intel-gt-memory-adapter$(HOST_EXE): tools/test_intel_gt_bootstrap_adapter.c tools/intel_air_scanout_fixture.inc tools/test_intel_gt_memory_model.inc kernel/diagnostics/intel_vtd_drain.c kernel/diagnostics/intel_ggtt_invalidate.c $(wildcard tools/test_intel*adapter.c) tools/test_intel_display_probe.c $(wildcard kernel/src/drivers/*.inc) $(INTEL_RING_TRANSITION_HOST_SOURCES) kernel/diagnostics/intel_bdw_gt_bootstrap.c kernel/src/drivers/intel_pci_requester.c kernel/src/x86_cache.c $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(HOST_CC) $(INTEL_GT_MEMORY_FLAGS) -std=c11 -O2 -Wall -Wextra -Werror -I shared/include -I kernel/include -I $(LIMINE_PROTOCOL_DIR)/include $< kernel/diagnostics/intel_vtd_drain.c kernel/diagnostics/intel_ggtt_invalidate.c $(INTEL_RING_TRANSITION_HOST_SOURCES) kernel/diagnostics/intel_bdw_gt_bootstrap.c kernel/src/drivers/intel_pci_requester.c kernel/src/x86_cache.c -o $@
build/tests/intel-gt-memory-boot$(HOST_EXE): tools/test_intel_gt_boot.c kernel/src/drivers/intel_gt_boot.c $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(HOST_CC) $(INTEL_GT_MEMORY_FLAGS) -std=c11 -O2 -Wall -Wextra -Werror -I kernel/include $< kernel/src/drivers/intel_gt_boot.c -o $@

# Isolated read-only tail and candidate observation under the full-GT owner.
INTEL_GT_RANGE_FLAGS := $(INTEL_GT_MEMORY_FLAGS) -DSRVROS_INTEL_GT_RANGE
build/intel-gt-range/probe.o: kernel/src/drivers/intel_display_probe.c $(wildcard kernel/src/drivers/*.inc) $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(INTEL_GT_RANGE_FLAGS) -DSRVROS_INTEL_GT_SLOT -Wframe-larger-than=2048 -c $< -o $@
build/intel-gt-range/boot.o: kernel/src/drivers/intel_gt_boot.c $(ZIG) $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(INTEL_GT_RANGE_FLAGS) -Wframe-larger-than=2048 -c $< -o $@
build/intel-gt-range/srvros.elf: $(INTEL_GT_MEMORY_HEAD) build/intel-gt-range/probe.o $(INTEL_GT_MEMORY_OWNER) build/intel-gt-range/boot.o $(INTEL_GT_MEMORY_BASE) kernel/linker.ld
	$(LD) $(LDFLAGS) $(filter %.o,$^) -o $@
build/tests/intel-gt-range-adapter$(HOST_EXE): tools/test_intel_gt_bootstrap_adapter.c kernel/src/scanout_space.c kernel/src/scanout_transfer.c tools/test_intel_gt_memory_model.inc kernel/diagnostics/intel_vtd_drain.c kernel/diagnostics/intel_ggtt_invalidate.c $(wildcard tools/test_intel*adapter.c) tools/test_intel_display_probe.c $(wildcard kernel/src/drivers/*.inc) $(INTEL_RING_TRANSITION_HOST_SOURCES) kernel/diagnostics/intel_bdw_gt_bootstrap.c kernel/src/drivers/intel_pci_requester.c kernel/src/x86_cache.c $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(HOST_CC) $(INTEL_GT_RANGE_FLAGS) -DSRVROS_INTEL_GT_SLOT -std=c11 -O2 -Wall -Wextra -Werror -I shared/include -I kernel/include -I $(LIMINE_PROTOCOL_DIR)/include $< kernel/src/scanout_space.c kernel/src/scanout_transfer.c kernel/diagnostics/intel_vtd_drain.c kernel/diagnostics/intel_ggtt_invalidate.c $(INTEL_RING_TRANSITION_HOST_SOURCES) kernel/diagnostics/intel_bdw_gt_bootstrap.c kernel/src/drivers/intel_pci_requester.c kernel/src/x86_cache.c -o $@
build/tests/intel-gt-range-boot$(HOST_EXE): tools/test_intel_gt_boot.c kernel/src/drivers/intel_gt_boot.c $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(HOST_CC) $(INTEL_GT_RANGE_FLAGS) -std=c11 -O2 -Wall -Wextra -Werror -I kernel/include $< kernel/src/drivers/intel_gt_boot.c -o $@
.PHONY: test-intel-gt-range
test-intel-gt-range: build/tests/intel-gt-range-adapter$(HOST_EXE) build/tests/intel-gt-range-boot$(HOST_EXE) build/tests/intel-gt-memory-boot$(HOST_EXE)
	PYTHONPATH=tools $(PYTHON) -m unittest -v test_intel_gt_range
test-core: test-intel-gt-range

# Isolated live primary geometry after the original post-reset memory child.
INTEL_GT_PRIMARY_FLAGS := $(INTEL_GT_RANGE_FLAGS) -DSRVROS_INTEL_GT_PRIMARY
INTEL_GT_AUX_FLAGS := $(INTEL_GT_PRIMARY_FLAGS) -DSRVROS_INTEL_GT_AUX
INTEL_GT_FLUSH_FLAGS := $(INTEL_GT_AUX_FLAGS) -DSRVROS_INTEL_GT_FLUSH -DSRVROS_INTEL_GT_SLOT
INTEL_GT_PAGE_FLAGS := $(INTEL_GT_FLUSH_FLAGS) -DSRVROS_INTEL_GT_PAGE
build/tests/intel-gt-page-adapter$(HOST_EXE): private GT_DISPLAY_TEST_FLAGS := $(INTEL_GT_PAGE_FLAGS)
build/intel-gt-primary/probe.o: kernel/src/drivers/intel_display_probe.c $(wildcard kernel/src/drivers/*.inc) $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(INTEL_GT_PRIMARY_FLAGS) -Wframe-larger-than=2048 -c $< -o $@
build/intel-gt-primary/boot.o: kernel/src/drivers/intel_gt_boot.c $(ZIG) $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(INTEL_GT_PRIMARY_FLAGS) -Wframe-larger-than=2048 -c $< -o $@
build/intel-gt-primary/range.o: $(PRIMARY_RANGE_HOST_SOURCES) $(ZIG) $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(INTEL_GT_PRIMARY_FLAGS) -Wframe-larger-than=2048 -c $< -o $@
build/intel-gt-primary/srvros.elf: $(INTEL_GT_MEMORY_HEAD) build/intel-gt-primary/probe.o $(INTEL_GT_MEMORY_OWNER) build/intel-gt-primary/boot.o build/intel-gt-primary/range.o $(INTEL_GT_MEMORY_BASE) kernel/linker.ld
	$(LD) $(LDFLAGS) $(filter %.o,$^) -o $@
build/tests/intel-gt-primary-adapter$(HOST_EXE): private GT_DISPLAY_TEST_FLAGS := $(INTEL_GT_PRIMARY_FLAGS)
build/tests/intel-gt-aux-adapter$(HOST_EXE): private GT_DISPLAY_TEST_FLAGS := $(INTEL_GT_AUX_FLAGS)
BDW_COMMAND_IMAGE_SOURCES := kernel/src/drivers/intel_bdw_blitter_image.c kernel/diagnostics/intel_bdw_private_vm.c kernel/diagnostics/intel_bdw_bcs_flush.c kernel/diagnostics/intel_bdw_bcs_context.c
build/tests/intel-gt-flush-adapter$(HOST_EXE): private GT_SLOT_TEST_SOURCES := $(BDW_COMMAND_IMAGE_SOURCES) kernel/diagnostics/intel_bdw_bcs_port.c kernel/diagnostics/intel_bdw_ggtt.c kernel/src/scanout_space.c kernel/src/scanout_transfer.c
build/tests/intel-gt-page-adapter$(HOST_EXE): private GT_SLOT_TEST_SOURCES := kernel/diagnostics/intel_bdw_rcs_seed.c kernel/diagnostics/intel_bdw_render.c $(BDW_COMMAND_IMAGE_SOURCES) kernel/diagnostics/intel_bdw_bcs_port.c kernel/diagnostics/intel_bdw_ggtt.c kernel/src/scanout_space.c kernel/src/scanout_transfer.c kernel/diagnostics/intel_bdw_boot_window.c kernel/diagnostics/intel_peer_pci_hold.c kernel/diagnostics/intel_peer_dma_control.c -ffunction-sections -Wl,--gc-sections
build/tests/intel-gt-flush-adapter$(HOST_EXE): private GT_DISPLAY_TEST_FLAGS := $(INTEL_GT_FLUSH_FLAGS)
INTEL_GT_SEED_FLAGS := $(INTEL_GT_PAGE_FLAGS) -DSRVROS_INTEL_GT_SEED_DMA
build/tests/intel-gt-seed-adapter$(HOST_EXE): private GT_DISPLAY_TEST_FLAGS := $(INTEL_GT_SEED_FLAGS)
build/tests/intel-gt-seed-adapter$(HOST_EXE): private GT_SLOT_TEST_SOURCES := kernel/diagnostics/intel_peer_dma_tables.c kernel/diagnostics/intel_bdw_rcs_seed.c kernel/diagnostics/intel_bdw_render.c $(BDW_COMMAND_IMAGE_SOURCES) kernel/diagnostics/intel_bdw_bcs_port.c kernel/diagnostics/intel_bdw_ggtt.c kernel/src/scanout_space.c kernel/src/scanout_transfer.c kernel/diagnostics/intel_bdw_boot_window.c kernel/diagnostics/intel_peer_pci_hold.c kernel/diagnostics/intel_peer_dma_control.c -ffunction-sections -Wl,--gc-sections
build/tests/intel-gt-seed-adapter$(HOST_EXE): kernel/diagnostics/intel_peer_dma_tables.c kernel/diagnostics/intel_bdw_rcs_seed.c kernel/diagnostics/intel_bdw_render.c kernel/diagnostics/intel_bdw_boot_window.c kernel/diagnostics/intel_peer_pci_hold.c kernel/diagnostics/intel_peer_dma_control.c tools/intel_air_pci_fixture.inc
build/intel-gt-seed/probe.o: kernel/src/drivers/intel_display_probe.c $(wildcard kernel/src/drivers/*.inc) $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(INTEL_GT_SEED_FLAGS) -Wframe-larger-than=2048 -c $< -o $@
build/intel-gt-seed/boot.o: kernel/src/drivers/intel_gt_boot.c $(ZIG) $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(INTEL_GT_SEED_FLAGS) -Wframe-larger-than=2048 -c $< -o $@
build/intel-gt-seed/srvros.elf: build/intel-edp-peer-dma/intel_bdw_rcs_seed.o build/intel-edp-peer-dma/intel_bdw_render.o build/intel-gt-page/window.o build/intel-edp-peer-dma/intel_peer_dma_tables.o build/intel-edp-peer-dma/intel_peer_dma_control.o build/intel-edp-peer-dma/intel_peer_pci_hold.o build/intel-stolen/private_vm.o build/intel-stolen/bcs_flush.o build/intel-bcs-context/context.o build/intel-gt-flush/bcs-port.o build/intel-joint/page.o $(INTEL_GT_MEMORY_HEAD) build/intel-gt-seed/probe.o $(INTEL_GT_MEMORY_OWNER) build/intel-gt-seed/boot.o build/intel-gt-primary/range.o $(INTEL_GT_MEMORY_BASE) kernel/linker.ld
	$(LD) $(LDFLAGS) $(filter %.o,$^) -o $@

# Post-EFI boot CPU takeover before framebuffer attachment and device startup.
INTEL_GT_EARLY_FLAGS := $(INTEL_GT_SEED_FLAGS) -DSRVROS_INTEL_GT_EARLY
# Post-EFI display-only takeover. Reuse the normal early handoff, with a distinct kernel recipe.
INTEL_GT_SCANOUT_FLAGS := $(filter-out -DSRVROS_INTEL_GT_PRACTICAL,$(INTEL_GT_EARLY_FLAGS)) -DSRVROS_INTEL_GT_SECONDS -DSRVROS_INTEL_GT_SCANOUT -DSRVROS_INTEL_GT_PRESENT
INTEL_SCANOUT_SOURCES := $(INTEL_EDP_BASELINE_SOURCE) kernel/src/scanout_memory.c kernel/diagnostics/intel_bdw_primary_flip.c kernel/diagnostics/intel_bdw_private_frame.c kernel/diagnostics/intel_bdw_scanout_mapping.c
build/intel-gt-scanout/main.o: kernel/src/main.c kernel/src/boot_system_init.inc kernel/src/drivers/intel_gt_early.inc $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(INTEL_GT_SCANOUT_FLAGS) -Wframe-larger-than=2048 -c $< -o $@
build/intel-gt-scanout/access.o: kernel/src/display_access.c $(ZIG) $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(INTEL_GT_SCANOUT_FLAGS) -c $< -o $@
build/intel-gt-scanout/probe.o: kernel/src/drivers/intel_display_probe.c $(wildcard kernel/src/drivers/*.inc) $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(INTEL_GT_SCANOUT_FLAGS) -Wframe-larger-than=2048 -c $< -o $@
build/intel-gt-scanout/boot.o: kernel/src/drivers/intel_gt_boot.c $(ZIG) $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(INTEL_GT_SCANOUT_FLAGS) -Wframe-larger-than=2048 -c $< -o $@
INTEL_GT_HANDOFF_FLAGS := $(filter-out -DSRVROS_INTEL_GT_PRESENT,$(INTEL_GT_SCANOUT_FLAGS)) -DSRVROS_INTEL_GT_HANDOFF_ONLY
INTEL_GT_CENSUS_FLAGS := $(INTEL_GT_HANDOFF_FLAGS) -DSRVROS_INTEL_GT_WAKE_ONLY
build/intel-gt-handoff/%.o: private OBSERVATION_FLAGS := $(INTEL_GT_HANDOFF_FLAGS)
INTEL_GT_ENTRY_CHECK_FLAGS := $(INTEL_GT_CENSUS_FLAGS) -DSRVROS_INTEL_GT_ENTRY_CHECK
INTEL_GT_RING_CHECK_FLAGS := $(INTEL_GT_ENTRY_CHECK_FLAGS) -DSRVROS_INTEL_GT_RING_CHECK
build/tests/air72-desktop-boot$(HOST_EXE): private HOME_FLAGS := -DSRVROS_AIR_DESKTOP
build/tests/air72-bcm4360-boot$(HOST_EXE): private HOME_FLAGS := -DSRVROS_AIR_DESKTOP -DSRVROS_AIR_BCM4360
build/tests/air72-park-boot$(HOST_EXE): private HOME_FLAGS := -DSRVROS_AIR_DESKTOP -DSRVROS_AIR_BCM4360 -DSRVROS_AIR72_PARK
build/tests/air72-idle-boot$(HOST_EXE): private HOME_FLAGS := -DSRVROS_AIR_DESKTOP -DSRVROS_AIR_BCM4360 -DSRVROS_AIR72_PARK -DSRVROS_AIR72_IDLE
build/tests/air72-rc6-boot$(HOST_EXE): private HOME_FLAGS := -DSRVROS_AIR_DESKTOP -DSRVROS_AIR_BCM4360 -DSRVROS_AIR72_RC6
build/tests/air72-rc6-boot$(HOST_EXE) build/tests/air72-idle-boot$(HOST_EXE) build/tests/air72-park-boot$(HOST_EXE) build/tests/air72-bcm4360-boot$(HOST_EXE) build/tests/air72-desktop-boot$(HOST_EXE) build/tests/intel-gt-desktop-boot$(HOST_EXE): tools/test_intel_gt_boot.c kernel/src/drivers/intel_gt_boot.c $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(HOST_CC) $(INTEL_GT_SCANOUT_FLAGS) -DSRVROS_INTEL_GT_DESKTOP $(HOME_FLAGS) -std=c11 -O2 -Wall -Wextra -Werror -I kernel/include $< kernel/src/drivers/intel_gt_boot.c -o $@
build/air72-desktop/%.o: private OBSERVATION_FLAGS := $(INTEL_GT_SCANOUT_FLAGS) -DSRVROS_INTEL_GT_DESKTOP -DSRVROS_AIR_DESKTOP
build/intel-gt-desktop/%.o: private OBSERVATION_FLAGS := $(INTEL_GT_SCANOUT_FLAGS) -DSRVROS_INTEL_GT_DESKTOP
INTEL_GT_AIR71_SCANOUT_FLAGS := $(INTEL_GT_SCANOUT_FLAGS) -DSRVROS_AIR71_EFI_WAKE -DSRVROS_AIR71_SCANOUT
INTEL_AIR71_HOME_FLAGS := $(INTEL_GT_AIR71_SCANOUT_FLAGS) -DSRVROS_INTEL_GT_DESKTOP -DSRVROS_AIR_DESKTOP -DSRVROS_AIR71_HOME
build/air71-desktop/%.o: private OBSERVATION_FLAGS := $(INTEL_AIR71_HOME_FLAGS)
build/intel-gt-air71-desktop/%.o: private OBSERVATION_FLAGS := $(INTEL_GT_AIR71_SCANOUT_FLAGS) -DSRVROS_INTEL_GT_DESKTOP -DSRVROS_AIR71_DESKTOP_TRIAL
build/intel-gt-air71-scanout/%.o: private OBSERVATION_FLAGS := $(INTEL_GT_AIR71_SCANOUT_FLAGS)
build/intel-gt-ring-check/%.o: private OBSERVATION_FLAGS := $(INTEL_GT_RING_CHECK_FLAGS) -DSRVROS_AIR71_EFI_WAKE
build/intel-gt-entry-check/%.o: private OBSERVATION_FLAGS := $(INTEL_GT_ENTRY_CHECK_FLAGS)
build/air71-desktop/main.o build/air72-desktop/main.o: kernel/src/air_home_wifi.inc
build/intel-gt-wake-check-vcs1-d3idle/%.o: private OBSERVATION_FLAGS := $(INTEL_GT_CENSUS_FLAGS) -DSRVROS_AIR71_EFI_WAKE -DSRVROS_AIR71_VCS1 -DSRVROS_AIR71_VCS1_RTC -DSRVROS_AIR71_DEPTH -DSRVROS_AIR71_C7S -DSRVROS_AIR71_PCH -DSRVROS_AIR71_BCS_IDLE -DSRVROS_AIR71_CODEC -DSRVROS_AIR71_ROUTES -DSRVROS_AIR71_RESTART -DSRVROS_AIR71_CRST -DSRVROS_AIR71_PREACK -DSRVROS_AIR71_D3HOT -DSRVROS_AIR71_D3IDLE
build/intel-gt-wake-check-vcs1-d3hot/%.o: private OBSERVATION_FLAGS := $(INTEL_GT_CENSUS_FLAGS) -DSRVROS_AIR71_EFI_WAKE -DSRVROS_AIR71_VCS1 -DSRVROS_AIR71_VCS1_RTC -DSRVROS_AIR71_DEPTH -DSRVROS_AIR71_C7S -DSRVROS_AIR71_PCH -DSRVROS_AIR71_BCS_IDLE -DSRVROS_AIR71_CODEC -DSRVROS_AIR71_ROUTES -DSRVROS_AIR71_RESTART -DSRVROS_AIR71_CRST -DSRVROS_AIR71_PREACK -DSRVROS_AIR71_D3HOT
build/intel-gt-wake-check-vcs1-preack/%.o: private OBSERVATION_FLAGS := $(INTEL_GT_CENSUS_FLAGS) -DSRVROS_AIR71_EFI_WAKE -DSRVROS_AIR71_VCS1 -DSRVROS_AIR71_VCS1_RTC -DSRVROS_AIR71_DEPTH -DSRVROS_AIR71_C7S -DSRVROS_AIR71_PCH -DSRVROS_AIR71_BCS_IDLE -DSRVROS_AIR71_CODEC -DSRVROS_AIR71_ROUTES -DSRVROS_AIR71_RESTART -DSRVROS_AIR71_CRST -DSRVROS_AIR71_PREACK
build/intel-gt-wake-check-vcs1-crst/%.o: private OBSERVATION_FLAGS := $(INTEL_GT_CENSUS_FLAGS) -DSRVROS_AIR71_EFI_WAKE -DSRVROS_AIR71_VCS1 -DSRVROS_AIR71_VCS1_RTC -DSRVROS_AIR71_DEPTH -DSRVROS_AIR71_C7S -DSRVROS_AIR71_PCH -DSRVROS_AIR71_BCS_IDLE -DSRVROS_AIR71_CODEC -DSRVROS_AIR71_ROUTES -DSRVROS_AIR71_RESTART -DSRVROS_AIR71_CRST
build/intel-gt-wake-check-vcs1-restart/%.o: private OBSERVATION_FLAGS := $(INTEL_GT_CENSUS_FLAGS) -DSRVROS_AIR71_EFI_WAKE -DSRVROS_AIR71_VCS1 -DSRVROS_AIR71_VCS1_RTC -DSRVROS_AIR71_DEPTH -DSRVROS_AIR71_C7S -DSRVROS_AIR71_PCH -DSRVROS_AIR71_BCS_IDLE -DSRVROS_AIR71_CODEC -DSRVROS_AIR71_ROUTES -DSRVROS_AIR71_RESTART
build/intel-gt-wake-check-vcs1-routes/%.o: private OBSERVATION_FLAGS := $(INTEL_GT_CENSUS_FLAGS) -DSRVROS_AIR71_EFI_WAKE -DSRVROS_AIR71_VCS1 -DSRVROS_AIR71_VCS1_RTC -DSRVROS_AIR71_DEPTH -DSRVROS_AIR71_C7S -DSRVROS_AIR71_PCH -DSRVROS_AIR71_BCS_IDLE -DSRVROS_AIR71_CODEC -DSRVROS_AIR71_ROUTES
build/intel-gt-wake-check-vcs1-codec/%.o: private OBSERVATION_FLAGS := $(INTEL_GT_CENSUS_FLAGS) -DSRVROS_AIR71_EFI_WAKE -DSRVROS_AIR71_VCS1 -DSRVROS_AIR71_VCS1_RTC -DSRVROS_AIR71_DEPTH -DSRVROS_AIR71_C7S -DSRVROS_AIR71_PCH -DSRVROS_AIR71_BCS_IDLE -DSRVROS_AIR71_CODEC
build/intel-gt-wake-check-vcs1-wpulse/main.o: kernel/src/drivers/air71_marker.inc
build/intel-gt-wake-check-vcs1-hreset/main.o: kernel/src/drivers/air71_marker.inc
build/intel-gt-wake-check-vcs1-hwake/main.o: kernel/src/drivers/air71_marker.inc
build/intel-gt-wake-check-vcs1-widget/main.o: kernel/src/drivers/air71_marker.inc
build/intel-gt-wake-check-vcs1-vendor/main.o: kernel/src/drivers/air71_marker.inc
build/intel-gt-wake-check-vcs1-transfer/main.o: kernel/src/drivers/air71_marker.inc
build/intel-gt-wake-check-vcs1-wpulse/probe.o: kernel/src/drivers/air71_display_power.inc kernel/src/drivers/air71_well_audio.inc kernel/src/drivers/air71_display_vendor.inc kernel/src/drivers/air71_hdmi_widgets.inc kernel/src/drivers/air71_hdmi_wake.inc kernel/src/drivers/air71_hdmi_reset.inc kernel/src/drivers/air71_well_pulse.inc kernel/src/drivers/air71_hdmi_marker.inc shared/include/srvros/font5x7.h
build/intel-gt-wake-check-vcs1-hreset/probe.o: kernel/src/drivers/air71_display_power.inc kernel/src/drivers/air71_well_audio.inc kernel/src/drivers/air71_display_vendor.inc kernel/src/drivers/air71_hdmi_widgets.inc kernel/src/drivers/air71_hdmi_wake.inc kernel/src/drivers/air71_hdmi_reset.inc kernel/src/drivers/air71_hdmi_marker.inc shared/include/srvros/font5x7.h
build/intel-gt-wake-check-vcs1-hwake/probe.o: kernel/src/drivers/air71_display_power.inc kernel/src/drivers/air71_well_audio.inc kernel/src/drivers/air71_display_vendor.inc kernel/src/drivers/air71_hdmi_widgets.inc kernel/src/drivers/air71_hdmi_wake.inc
build/intel-gt-wake-check-vcs1-widget/probe.o: kernel/src/drivers/air71_display_power.inc kernel/src/drivers/air71_well_audio.inc kernel/src/drivers/air71_display_vendor.inc kernel/src/drivers/air71_hdmi_widgets.inc
build/intel-gt-wake-check-vcs1-vendor/probe.o: kernel/src/drivers/air71_display_power.inc kernel/src/drivers/air71_well_audio.inc kernel/src/drivers/air71_display_vendor.inc
build/intel-gt-wake-check-vcs1-transfer/probe.o: kernel/src/drivers/air71_display_power.inc kernel/src/drivers/air71_well_audio.inc
build/intel-gt-wake-check-vcs1-bcs/probe.o: kernel/src/drivers/air71_display_power.inc
build/intel-gt-wake-check-vcs1-wpulse/%.o: private OBSERVATION_FLAGS := $(INTEL_GT_CENSUS_FLAGS) -DSRVROS_AIR71_EFI_WAKE -DSRVROS_AIR71_VCS1 -DSRVROS_AIR71_VCS1_RTC -DSRVROS_AIR71_DEPTH -DSRVROS_AIR71_C7S -DSRVROS_AIR71_PCH -DSRVROS_AIR71_BCS_IDLE -DSRVROS_AIR71_CONSTRAINTS -DSRVROS_AIR71_TRANSFER -DSRVROS_AIR71_VENDOR -DSRVROS_AIR71_WIDGET -DSRVROS_AIR71_HWAKE -DSRVROS_AIR71_HRESET -DSRVROS_AIR71_WPULSE
build/intel-gt-wake-check-vcs1-hreset/%.o: private OBSERVATION_FLAGS := $(INTEL_GT_CENSUS_FLAGS) -DSRVROS_AIR71_EFI_WAKE -DSRVROS_AIR71_VCS1 -DSRVROS_AIR71_VCS1_RTC -DSRVROS_AIR71_DEPTH -DSRVROS_AIR71_C7S -DSRVROS_AIR71_PCH -DSRVROS_AIR71_BCS_IDLE -DSRVROS_AIR71_CONSTRAINTS -DSRVROS_AIR71_TRANSFER -DSRVROS_AIR71_VENDOR -DSRVROS_AIR71_WIDGET -DSRVROS_AIR71_HWAKE -DSRVROS_AIR71_HRESET
build/intel-gt-wake-check-vcs1-hwake/%.o: private OBSERVATION_FLAGS := $(INTEL_GT_CENSUS_FLAGS) -DSRVROS_AIR71_EFI_WAKE -DSRVROS_AIR71_VCS1 -DSRVROS_AIR71_VCS1_RTC -DSRVROS_AIR71_DEPTH -DSRVROS_AIR71_C7S -DSRVROS_AIR71_PCH -DSRVROS_AIR71_BCS_IDLE -DSRVROS_AIR71_CONSTRAINTS -DSRVROS_AIR71_TRANSFER -DSRVROS_AIR71_VENDOR -DSRVROS_AIR71_WIDGET -DSRVROS_AIR71_HWAKE
build/intel-gt-wake-check-vcs1-widget/%.o: private OBSERVATION_FLAGS := $(INTEL_GT_CENSUS_FLAGS) -DSRVROS_AIR71_EFI_WAKE -DSRVROS_AIR71_VCS1 -DSRVROS_AIR71_VCS1_RTC -DSRVROS_AIR71_DEPTH -DSRVROS_AIR71_C7S -DSRVROS_AIR71_PCH -DSRVROS_AIR71_BCS_IDLE -DSRVROS_AIR71_CONSTRAINTS -DSRVROS_AIR71_TRANSFER -DSRVROS_AIR71_VENDOR -DSRVROS_AIR71_WIDGET
build/intel-gt-wake-check-vcs1-vendor/%.o: private OBSERVATION_FLAGS := $(INTEL_GT_CENSUS_FLAGS) -DSRVROS_AIR71_EFI_WAKE -DSRVROS_AIR71_VCS1 -DSRVROS_AIR71_VCS1_RTC -DSRVROS_AIR71_DEPTH -DSRVROS_AIR71_C7S -DSRVROS_AIR71_PCH -DSRVROS_AIR71_BCS_IDLE -DSRVROS_AIR71_CONSTRAINTS -DSRVROS_AIR71_TRANSFER -DSRVROS_AIR71_VENDOR
build/intel-gt-wake-check-vcs1-transfer/%.o: private OBSERVATION_FLAGS := $(INTEL_GT_CENSUS_FLAGS) -DSRVROS_AIR71_EFI_WAKE -DSRVROS_AIR71_VCS1 -DSRVROS_AIR71_VCS1_RTC -DSRVROS_AIR71_DEPTH -DSRVROS_AIR71_C7S -DSRVROS_AIR71_PCH -DSRVROS_AIR71_BCS_IDLE -DSRVROS_AIR71_CONSTRAINTS -DSRVROS_AIR71_TRANSFER
build/intel-gt-wake-check-vcs1-bcs/%.o: private OBSERVATION_FLAGS := $(INTEL_GT_CENSUS_FLAGS) -DSRVROS_AIR71_EFI_WAKE -DSRVROS_AIR71_VCS1 -DSRVROS_AIR71_VCS1_RTC -DSRVROS_AIR71_DEPTH -DSRVROS_AIR71_C7S -DSRVROS_AIR71_PCH -DSRVROS_AIR71_BCS_IDLE -DSRVROS_AIR71_CONSTRAINTS
build/intel-gt-wake-check-vcs1-pch/%.o: private OBSERVATION_FLAGS := $(INTEL_GT_CENSUS_FLAGS) -DSRVROS_AIR71_EFI_WAKE -DSRVROS_AIR71_VCS1 -DSRVROS_AIR71_VCS1_RTC -DSRVROS_AIR71_DEPTH -DSRVROS_AIR71_C7S -DSRVROS_AIR71_PCH
build/intel-gt-wake-check-vcs1-c7s/%.o: private OBSERVATION_FLAGS := $(INTEL_GT_CENSUS_FLAGS) -DSRVROS_AIR71_EFI_WAKE -DSRVROS_AIR71_VCS1 -DSRVROS_AIR71_VCS1_RTC -DSRVROS_AIR71_DEPTH -DSRVROS_AIR71_C7S
build/intel-gt-wake-check-vcs1-depth/%.o: private OBSERVATION_FLAGS := $(INTEL_GT_CENSUS_FLAGS) -DSRVROS_AIR71_EFI_WAKE -DSRVROS_AIR71_VCS1 -DSRVROS_AIR71_VCS1_RTC -DSRVROS_AIR71_DEPTH
build/intel-gt-wake-check-vcs1-rtc/%.o: private OBSERVATION_FLAGS := $(INTEL_GT_CENSUS_FLAGS) -DSRVROS_AIR71_EFI_WAKE -DSRVROS_AIR71_VCS1 -DSRVROS_AIR71_VCS1_RTC
build/intel-gt-wake-check-rc6-idle/%.o: private OBSERVATION_FLAGS := $(INTEL_GT_CENSUS_FLAGS) -DSRVROS_AIR71_EFI_WAKE -DSRVROS_AIR71_RC6_IDLE
build/intel-gt-wake-check-vcs1-c3/%.o: private OBSERVATION_FLAGS := $(INTEL_GT_CENSUS_FLAGS) -DSRVROS_AIR71_EFI_WAKE -DSRVROS_AIR71_VCS1 -DSRVROS_AIR71_JOINT_IDLE
build/intel-gt-wake-check-vcs1/%.o: private OBSERVATION_FLAGS := $(INTEL_GT_CENSUS_FLAGS) -DSRVROS_AIR71_EFI_WAKE -DSRVROS_AIR71_VCS1
build/intel-gt-wake-check/%.o: private OBSERVATION_FLAGS := $(INTEL_GT_CENSUS_FLAGS) -DSRVROS_AIR71_EFI_WAKE
build/air71-desktop/main.o build/air72-desktop/main.o build/intel-gt-air71-desktop/main.o build/intel-gt-air71-scanout/main.o build/intel-gt-desktop/main.o build/intel-gt-ring-check/main.o build/intel-gt-entry-check/main.o build/intel-gt-wake-check-vcs1-d3idle/main.o build/intel-gt-wake-check-vcs1-d3hot/main.o build/intel-gt-wake-check-vcs1-preack/main.o build/intel-gt-wake-check-vcs1-crst/main.o build/intel-gt-wake-check-vcs1-restart/main.o build/intel-gt-wake-check-vcs1-routes/main.o build/intel-gt-wake-check-vcs1-codec/main.o build/intel-gt-wake-check-vcs1-wpulse/main.o build/intel-gt-wake-check-vcs1-hreset/main.o build/intel-gt-wake-check-vcs1-hwake/main.o build/intel-gt-wake-check-vcs1-widget/main.o build/intel-gt-wake-check-vcs1-vendor/main.o build/intel-gt-wake-check-vcs1-transfer/main.o build/intel-gt-wake-check-vcs1-bcs/main.o build/intel-gt-wake-check-vcs1-pch/main.o build/intel-gt-wake-check-vcs1-c7s/main.o build/intel-gt-wake-check-vcs1-depth/main.o build/intel-gt-wake-check-vcs1-rtc/main.o build/intel-gt-wake-check-rc6-idle/main.o build/intel-gt-wake-check-vcs1-c3/main.o build/intel-gt-wake-check-vcs1/main.o build/intel-gt-wake-check/main.o build/intel-gt-handoff/main.o: kernel/src/main.c kernel/src/boot_system_init.inc kernel/src/drivers/intel_gt_early.inc $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(OBSERVATION_FLAGS) -Wframe-larger-than=2048 -c $< -o $@
build/air71-desktop/access.o build/air72-desktop/access.o build/intel-gt-air71-desktop/access.o build/intel-gt-air71-scanout/access.o build/intel-gt-desktop/access.o build/intel-gt-ring-check/access.o build/intel-gt-entry-check/access.o build/intel-gt-wake-check-vcs1-d3idle/access.o build/intel-gt-wake-check-vcs1-d3hot/access.o build/intel-gt-wake-check-vcs1-preack/access.o build/intel-gt-wake-check-vcs1-crst/access.o build/intel-gt-wake-check-vcs1-restart/access.o build/intel-gt-wake-check-vcs1-routes/access.o build/intel-gt-wake-check-vcs1-codec/access.o build/intel-gt-wake-check-vcs1-wpulse/access.o build/intel-gt-wake-check-vcs1-hreset/access.o build/intel-gt-wake-check-vcs1-hwake/access.o build/intel-gt-wake-check-vcs1-widget/access.o build/intel-gt-wake-check-vcs1-vendor/access.o build/intel-gt-wake-check-vcs1-transfer/access.o build/intel-gt-wake-check-vcs1-bcs/access.o build/intel-gt-wake-check-vcs1-pch/access.o build/intel-gt-wake-check-vcs1-c7s/access.o build/intel-gt-wake-check-vcs1-depth/access.o build/intel-gt-wake-check-vcs1-rtc/access.o build/intel-gt-wake-check-rc6-idle/access.o build/intel-gt-wake-check-vcs1-c3/access.o build/intel-gt-wake-check-vcs1/access.o build/intel-gt-wake-check/access.o build/intel-gt-handoff/access.o: kernel/src/display_access.c $(ZIG) $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(OBSERVATION_FLAGS) -c $< -o $@
build/air71-desktop/probe.o build/air72-desktop/probe.o build/intel-gt-air71-desktop/probe.o build/intel-gt-air71-scanout/probe.o build/intel-gt-desktop/probe.o build/intel-gt-ring-check/probe.o build/intel-gt-entry-check/probe.o build/intel-gt-wake-check-vcs1-d3idle/probe.o build/intel-gt-wake-check-vcs1-d3hot/probe.o build/intel-gt-wake-check-vcs1-preack/probe.o build/intel-gt-wake-check-vcs1-crst/probe.o build/intel-gt-wake-check-vcs1-restart/probe.o build/intel-gt-wake-check-vcs1-routes/probe.o build/intel-gt-wake-check-vcs1-codec/probe.o build/intel-gt-wake-check-vcs1-wpulse/probe.o build/intel-gt-wake-check-vcs1-hreset/probe.o build/intel-gt-wake-check-vcs1-hwake/probe.o build/intel-gt-wake-check-vcs1-widget/probe.o build/intel-gt-wake-check-vcs1-vendor/probe.o build/intel-gt-wake-check-vcs1-transfer/probe.o build/intel-gt-wake-check-vcs1-bcs/probe.o build/intel-gt-wake-check-vcs1-pch/probe.o build/intel-gt-wake-check-vcs1-c7s/probe.o build/intel-gt-wake-check-vcs1-depth/probe.o build/intel-gt-wake-check-vcs1-rtc/probe.o build/intel-gt-wake-check-rc6-idle/probe.o build/intel-gt-wake-check-vcs1-c3/probe.o build/intel-gt-wake-check-vcs1/probe.o build/intel-gt-wake-check/probe.o build/intel-gt-handoff/probe.o: kernel/src/drivers/intel_display_probe.c $(wildcard kernel/src/drivers/*.inc) $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(OBSERVATION_FLAGS) -Wframe-larger-than=2048 -c $< -o $@
build/air71-desktop/boot.o build/air72-desktop/boot.o build/intel-gt-air71-desktop/boot.o build/intel-gt-air71-scanout/boot.o build/intel-gt-desktop/boot.o build/intel-gt-ring-check/boot.o build/intel-gt-entry-check/boot.o build/intel-gt-wake-check-vcs1-d3idle/boot.o build/intel-gt-wake-check-vcs1-d3hot/boot.o build/intel-gt-wake-check-vcs1-preack/boot.o build/intel-gt-wake-check-vcs1-crst/boot.o build/intel-gt-wake-check-vcs1-restart/boot.o build/intel-gt-wake-check-vcs1-routes/boot.o build/intel-gt-wake-check-vcs1-codec/boot.o build/intel-gt-wake-check-vcs1-wpulse/boot.o build/intel-gt-wake-check-vcs1-hreset/boot.o build/intel-gt-wake-check-vcs1-hwake/boot.o build/intel-gt-wake-check-vcs1-widget/boot.o build/intel-gt-wake-check-vcs1-vendor/boot.o build/intel-gt-wake-check-vcs1-transfer/boot.o build/intel-gt-wake-check-vcs1-bcs/boot.o build/intel-gt-wake-check-vcs1-pch/boot.o build/intel-gt-wake-check-vcs1-c7s/boot.o build/intel-gt-wake-check-vcs1-depth/boot.o build/intel-gt-wake-check-vcs1-rtc/boot.o build/intel-gt-wake-check-rc6-idle/boot.o build/intel-gt-wake-check-vcs1-c3/boot.o build/intel-gt-wake-check-vcs1/boot.o build/intel-gt-wake-check/boot.o build/intel-gt-handoff/boot.o: kernel/src/drivers/intel_gt_boot.c $(ZIG) $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(OBSERVATION_FLAGS) -Wframe-larger-than=2048 -c $< -o $@
INTEL_GT_SCANOUT_DEPS := build/intel-edp-baseline/core.o build/intel-edp-alias-flip/intel_bdw_primary_flip.o build/intel-edp-peer-dma/intel_bdw_private_frame.o build/intel-edp-peer-dma/intel_bdw_scanout_mapping.o build/intel-edp-peer-dma/intel_bdw_rcs_seed.o build/intel-edp-peer-dma/intel_bdw_render.o build/intel-gt-page/window.o build/intel-edp-peer-dma/intel_peer_dma_tables.o build/intel-edp-peer-dma/intel_peer_dma_control.o build/intel-edp-peer-dma/intel_peer_pci_hold.o build/intel-stolen/private_vm.o build/intel-stolen/bcs_flush.o build/intel-bcs-context/context.o build/intel-gt-flush/bcs-port.o build/intel-joint/page.o $(filter-out build/intel-gt-memory/main.o,$(INTEL_GT_MEMORY_HEAD)) build/intel-gt-scanout/main.o build/intel-gt-scanout/access.o build/intel-gt-scanout/probe.o $(subst intel-gt-memory,intel-gt-seconds,$(INTEL_GT_MEMORY_OWNER)) build/intel-gt-scanout/boot.o build/intel-gt-primary/range.o $(filter-out build/kernel/src/display_access.c.o,$(INTEL_GT_MEMORY_BASE)) kernel/linker.ld
# Normal Home uses the same early ownership protocol and the native battery provider.
.PHONY: air72-desktop air71-desktop
# Keep the automatically selected local desktop payload current when
# building normally. The generic ISO and other hosts keep their kernel.
ifeq ($(strip $(shell cat /sys/class/dmi/id/product_name 2>/dev/null)),MacBookAir7,2)
all hardware-stage: air72-desktop
# Keep the selected private kernel in sync with the ordinary Home payload.
# An explicit offline build must also work after removal of the STA package.
ifneq ($(wildcard build/air72-bcm4360/home.enabled),)
all hardware-stage: air72-bcm4360
endif
else ifeq ($(strip $(shell cat /sys/class/dmi/id/product_name 2>/dev/null)),MacBookAir7,1)
all hardware-stage: air71-desktop
endif
air71-desktop: build/air71-desktop/srvros.elf build/intel-gt-air71/AIRBOOT.EFI $(INITRAMFS) $(LIMINE_DIR)/BOOTX64.EFI
air72-desktop: build/air72-desktop/srvros.elf build/intel-gt-early/AIRBOOT.EFI $(INITRAMFS) $(LIMINE_DIR)/BOOTX64.EFI
AIR72_DESKTOP_OBJECTS := $(filter-out $(UACPI_KERNEL_OBJ),$(subst intel-gt-scanout/,air72-desktop/,$(INTEL_GT_SCANOUT_DEPS))) $(UACPI_WORK_NATIVE_OBJ) $(UACPI_BATTERY_OBJ) build/acpi-battery/ports/srvros/uacpi/runtime/battery_native_platform.c.o
build/air72-desktop/srvros.elf: $(AIR72_DESKTOP_OBJECTS)
	$(LD) $(LDFLAGS) $(filter %.o,$^) -o $@
# The private image is local to this Air. Keep the generic desktop link
# independent of the locally installed Broadcom object.
BCM4360_STA ?= /usr/src/broadcom-sta-6.30.223.271/lib/wlc_hybrid.o_amd64
BCM4360_DIR := build/air72-bcm4360
.PHONY: air72-home-wifi air72-home-offline
air72-home-wifi: air72-bcm4360
	@touch $(BCM4360_DIR)/home.enabled
air72-home-offline: air72-desktop
	@rm -f $(BCM4360_DIR)/home.enabled

.PHONY: air72-bcm4360 test-air72-bcm4360
air72-bcm4360: $(BCM4360_DIR)/srvros.elf build/intel-gt-early/AIRBOOT.EFI $(INITRAMFS) $(LIMINE_DIR)/BOOTX64.EFI
$(BCM4360_DIR)/sta.o: $(BCM4360_STA) Makefile
	@mkdir -p $(@D)
	@echo "352a6e349f74c69b78e76f68c63752c99b8f6b22dc942af531b754211d7f4743  $<" | sha256sum -c -
	cp "$<" $@
$(BCM4360_DIR)/boot.o: kernel/src/drivers/intel_gt_boot.c
$(BCM4360_DIR)/main.o: kernel/src/main.c kernel/src/air_home_wifi.inc kernel/src/boot_system_init.inc kernel/src/drivers/intel_gt_early.inc
$(BCM4360_DIR)/main.o $(BCM4360_DIR)/boot.o: $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(INTEL_GT_SCANOUT_FLAGS) -DSRVROS_INTEL_GT_DESKTOP -DSRVROS_AIR_DESKTOP -DSRVROS_AIR_BCM4360 -Wframe-larger-than=2048 -c $(filter %.c,$^) -o $@
$(BCM4360_DIR)/%.o: kernel/diagnostics/%.c kernel/diagnostics/bcm4360_sta.h $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -Wno-unused-parameter -Wframe-larger-than=2048 -c $< -o $@
-include $(addprefix $(BCM4360_DIR)/,main.d boot.d bcm4360_sta.d air_bcm4360.d bcm4360_watch.d)
# The radio controller opens Home itself. Use the kernel's SMC-backed
# battery_service_status and unavailable control mailbox in this image.
# No second (AML) battery provider or EC/SCI lifetime is needed here.
AIR72_RADIO_OBJECTS := $(subst intel-gt-scanout/,air72-desktop/,$(INTEL_GT_SCANOUT_DEPS))
$(BCM4360_DIR)/display.o: kernel/src/drivers/intel_display_probe.c $(wildcard kernel/src/drivers/*.inc) $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(INTEL_GT_SCANOUT_FLAGS) -DSRVROS_INTEL_GT_DESKTOP -DSRVROS_AIR_DESKTOP -DSRVROS_AIR72_DIM -Wframe-larger-than=2048 -c $< -o $@
$(BCM4360_DIR)/srvros.elf: $(filter-out build/air72-desktop/main.o build/air72-desktop/boot.o build/air72-desktop/probe.o,$(AIR72_RADIO_OBJECTS)) $(BCM4360_DIR)/display.o $(addprefix $(BCM4360_DIR)/,main.o boot.o bcm4360_sta.o air_bcm4360.o bcm4360_watch.o sta.o) kernel/linker.ld tools/air_bcm4360_key.py
	@umask 077; $(PYTHON) -B tools/air_bcm4360_key.py --compiler-input | $(CC) -target x86_64-freestanding-none -x c -c - -o $(BCM4360_DIR)/trial-key.o
	@umask 077; $(LD) $(LDFLAGS) --wrap=isr_dispatch $(filter %.o,$^) $(BCM4360_DIR)/trial-key.o -o $@ && chmod 600 $@

# MP requests are private to the two explicit connected comparisons.
PARK_DIR := build/air72-park
IDLE_DIR := build/air72-idle
RC6_DIR := build/air72-rc6
PARK_OBJECTS := main.o boot.o probe.o entry.o
PARK_COMMON := $(filter-out build/air72-desktop/main.o build/air72-desktop/boot.o build/intel-gt-seconds/requests.o build/kernel/src/scheduler.c.o,$(AIR72_DESKTOP_OBJECTS)) \
        $(PARK_DIR)/requests.o $(addprefix $(BCM4360_DIR)/,bcm4360_sta.o air_bcm4360.o bcm4360_watch.o sta.o) kernel/linker.ld tools/air_bcm4360_key.py
.PHONY: air72-home-park air72-home-idle air72-home-rc6
air72-home-park: $(PARK_DIR)/srvros.elf
air72-home-idle: $(IDLE_DIR)/srvros.elf
air72-home-rc6: $(RC6_DIR)/srvros.elf
air72-home-park air72-home-idle air72-home-rc6: build/intel-gt-early/AIRBOOT.EFI $(INITRAMFS) $(LIMINE_DIR)/BOOTX64.EFI
$(addprefix $(IDLE_DIR)/,$(PARK_OBJECTS)): private IDLE_FLAGS := -DSRVROS_AIR72_IDLE
$(addprefix $(RC6_DIR)/,boot.o main.o probe.o): private IDLE_FLAGS := -DSRVROS_AIR72_IDLE -DSRVROS_AIR72_RC6
$(RC6_DIR)/display.o: kernel/src/drivers/intel_display_probe.c $(wildcard kernel/src/drivers/*.inc) $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(INTEL_GT_SCANOUT_FLAGS) -DSRVROS_INTEL_GT_DESKTOP -DSRVROS_AIR_DESKTOP -DSRVROS_AIR72_RC6 -Wframe-larger-than=2048 -c $< -o $@
$(PARK_DIR)/boot.o $(IDLE_DIR)/boot.o $(RC6_DIR)/boot.o: kernel/src/drivers/intel_gt_boot.c
$(PARK_DIR)/main.o $(IDLE_DIR)/main.o $(RC6_DIR)/main.o: kernel/src/main.c
$(BCM4360_DIR)/main.o $(PARK_DIR)/main.o $(IDLE_DIR)/main.o $(RC6_DIR)/main.o: kernel/src/air_bcm4360_home.inc kernel/src/air_bcm4360_owner.inc kernel/src/air72_connected_power.inc kernel/src/air72_discharge.inc
$(PARK_DIR)/main.o $(PARK_DIR)/boot.o $(IDLE_DIR)/main.o $(IDLE_DIR)/boot.o $(RC6_DIR)/main.o $(RC6_DIR)/boot.o: $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(INTEL_GT_SCANOUT_FLAGS) -DSRVROS_INTEL_GT_DESKTOP -DSRVROS_AIR_DESKTOP -DSRVROS_AIR_BCM4360 -DSRVROS_AIR72_PARK $(IDLE_FLAGS) -Wframe-larger-than=2048 -c $(filter %.c,$^) -o $@
$(PARK_DIR)/requests.o: kernel/src/limine_requests.c $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(INTEL_GT_SECONDS_FLAGS) -DSRVROS_AP_PROBE -c $< -o $@
$(IDLE_DIR)/scheduler.o: kernel/src/scheduler.c $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -DSRVROS_AIR72_IDLE -c $< -o $@
$(PARK_DIR)/probe.o $(IDLE_DIR)/probe.o $(RC6_DIR)/probe.o: kernel/diagnostics/ap_probe.c $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -DSRVROS_AP_PROBE -DSRVROS_AIR72_PEER -DSRVROS_AIR72_PARK $(IDLE_FLAGS) -mno-sse -mno-sse2 -c $< -o $@
$(PARK_DIR)/entry.o $(IDLE_DIR)/entry.o: kernel/diagnostics/ap_probe.S $(ZIG)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -DSRVROS_AIR72_PEER -DSRVROS_AIR72_PARK $(IDLE_FLAGS) -c $< -o $@
-include $(addprefix $(PARK_DIR)/,$(PARK_OBJECTS:.o=.d) requests.d)
-include $(addprefix $(IDLE_DIR)/,$(PARK_OBJECTS:.o=.d) scheduler.d)
$(PARK_DIR)/srvros.elf: $(PARK_COMMON) $(addprefix $(PARK_DIR)/,$(PARK_OBJECTS)) build/kernel/src/scheduler.c.o
$(IDLE_DIR)/srvros.elf: $(PARK_COMMON) $(addprefix $(IDLE_DIR)/,$(PARK_OBJECTS) scheduler.o)
-include $(addprefix $(RC6_DIR)/,main.d boot.d display.d probe.d)
$(RC6_DIR)/srvros.elf: $(filter-out build/air72-desktop/probe.o,$(PARK_COMMON)) \
        $(addprefix $(RC6_DIR)/,main.o boot.o display.o probe.o) $(IDLE_DIR)/entry.o $(IDLE_DIR)/scheduler.o
$(PARK_DIR)/srvros.elf $(IDLE_DIR)/srvros.elf $(RC6_DIR)/srvros.elf:
	@umask 077; $(PYTHON) -B tools/air_bcm4360_key.py --compiler-input | $(CC) -target x86_64-freestanding-none -x c -c - -o $(@D)/trial-key.o
	@umask 077; $(LD) $(LDFLAGS) --wrap=isr_dispatch $(filter %.o,$^) $(@D)/trial-key.o -o $@ && chmod 600 $@

build/intel-gt-desktop/srvros.elf: $(subst intel-gt-scanout/,intel-gt-desktop/,$(INTEL_GT_SCANOUT_DEPS))
	$(LD) $(LDFLAGS) $(filter %.o,$^) -o $@
# The Air7,1 scanout owner and both translation children share the same
# absolute clocks. The standalone memory trial uses shorter aggregate limits.
build/intel-gt-air71-scanout/vtd.o: kernel/diagnostics/intel_vtd_drain.c $(ZIG) $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(OBSERVATION_FLAGS) -Wframe-larger-than=4096 -c $< -o $@
build/intel-gt-air71-scanout/ggtt.o: kernel/diagnostics/intel_ggtt_invalidate.c $(ZIG) $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(OBSERVATION_FLAGS) -Wframe-larger-than=2048 -c $< -o $@
INTEL_GT_AIR71_SCANOUT_DEPS := $(subst intel-gt-scanout/,intel-gt-air71-scanout/,$(INTEL_GT_SCANOUT_DEPS))
# The live HDA guard runs on every bootstrap check, including VT-d polls.
# Keep the standalone Air7,1 endpoint policy and the scanout clock origins.
# Bind each Air owner to its image's timing policy. The standalone owner
# has a 400 ms aggregate deadline, shorter than this RTC measurement plus rollback.
build/intel-gt-wake-check-vcs1-d3idle/hda-owner.o build/intel-gt-wake-check-vcs1-d3hot/hda-owner.o build/intel-gt-wake-check-vcs1-preack/hda-owner.o build/intel-gt-wake-check-vcs1-crst/hda-owner.o build/intel-gt-wake-check-vcs1-restart/hda-owner.o build/intel-gt-wake-check-vcs1-routes/hda-owner.o build/intel-gt-wake-check-vcs1-codec/hda-owner.o build/intel-gt-wake-check-vcs1-wpulse/hda-owner.o build/intel-gt-wake-check-vcs1-hreset/hda-owner.o build/intel-gt-wake-check-vcs1-hwake/hda-owner.o build/intel-gt-wake-check-vcs1-widget/hda-owner.o build/intel-gt-wake-check-vcs1-vendor/hda-owner.o build/intel-gt-wake-check-vcs1-transfer/hda-owner.o build/intel-gt-wake-check-vcs1-bcs/hda-owner.o build/intel-gt-wake-check-vcs1-pch/hda-owner.o build/intel-gt-wake-check-vcs1-c7s/hda-owner.o build/intel-gt-wake-check-vcs1-depth/hda-owner.o build/intel-gt-wake-check-vcs1-rtc/hda-owner.o build/intel-gt-air71-scanout/hda-owner.o: kernel/src/drivers/intel_hda_owner.c $(ZIG) $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(OBSERVATION_FLAGS) -DSRVROS_AIR71_HDA_OWNER -Wframe-larger-than=2048 -c $< -o $@
# Specialize the single-register leaf walk only for this diagnostic.
build/intel-gt-air71-scanout/vmm.o: kernel/src/memory/vmm.c $(wildcard kernel/src/memory/vmm*.inc) $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -DSRVROS_AIR71_SCANOUT -c $< -o $@
INTEL_GT_AIR71_QUALIFIED := build/intel-gt-air71-scanout/vmm.o build/intel-gt-air71-scanout/hda-owner.o build/intel-gt-air71-scanout/vtd.o build/intel-gt-air71-scanout/ggtt.o $(filter-out build/kernel/src/memory/vmm.c.o build/intel-gt-seconds/hda-owner.o $(INTEL_GT_MEMORY_HEAD),$(INTEL_GT_AIR71_SCANOUT_DEPS))
# The desktop hands the same command to the boot and display parsers.
# Keep the interactive recipe out of the shared capture object.
build/air71-desktop/capture.o build/intel-gt-air71-desktop/capture.o: kernel/src/drivers/intel_display_capture.c $(ZIG) $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(OBSERVATION_FLAGS) -c $< -o $@
INTEL_AIR71_DESKTOP_DEPS := build/intel-gt-air71-desktop/capture.o $(foreach obj,$(filter-out build/kernel/src/drivers/intel_display_capture.c.o,$(INTEL_GT_AIR71_QUALIFIED)),$(if $(filter main.o access.o probe.o boot.o,$(notdir $(obj))),$(subst intel-gt-air71-scanout/,intel-gt-air71-desktop/,$(obj)),$(obj)))
AIR71_HOME_OBJ := $(filter-out $(UACPI_KERNEL_OBJ),$(subst intel-gt-air71-desktop/,air71-desktop/,$(INTEL_AIR71_DESKTOP_DEPS))) $(UACPI_WORK_NATIVE_OBJ) $(UACPI_BATTERY_OBJ)
build/air71-desktop/vm.elf: $(AIR71_HOME_OBJ) build/acpi-air71-battery/battery_vm_platform.o
	$(LD) $(LDFLAGS) $(filter %.o,$^) -o $@
build/air71-desktop/srvros.elf: $(AIR71_HOME_OBJ) build/acpi-air71-battery/battery_native_platform.o
	$(LD) $(LDFLAGS) $(filter %.o,$^) -o $@
build/intel-gt-air71-desktop/srvros.elf: $(INTEL_AIR71_DESKTOP_DEPS)
	$(LD) $(LDFLAGS) $(filter %.o,$^) -o $@
build/intel-gt-air71-scanout/srvros.elf: $(INTEL_GT_AIR71_QUALIFIED)
	$(LD) $(LDFLAGS) $(filter %.o,$^) -o $@
build/intel-gt-ring-check/srvros.elf: build/intel-hda-owner/owner.o $(filter-out build/intel-gt-seconds/hda-owner.o,$(subst intel-gt-scanout/,intel-gt-ring-check/,$(INTEL_GT_SCANOUT_DEPS)))
	$(LD) $(LDFLAGS) $(filter %.o,$^) -o $@
.PHONY: test-intel-gt-ring-check test-intel-gt-ring-check-q35
test-intel-gt-ring-check: build/tests/intel-gt-ring-check-adapter$(HOST_EXE)
	$(PYTHON) tools/test_intel_gt_entry_check.py $< --ring-check
test-intel-gt-ring-check-q35: build/intel-gt-early/AIRBOOT.EFI build/intel-gt-ring-check/srvros.elf build/intel-gt-scanout/initramfs.tar $(LIMINE_DIR)/BOOTX64.EFI
	$(PYTHON) tools/test_intel_gt_early_q35.py --ring-check
build/intel-gt-entry-check/srvros.elf: $(subst intel-gt-scanout/,intel-gt-entry-check/,$(INTEL_GT_SCANOUT_DEPS))
	$(LD) $(LDFLAGS) $(filter %.o,$^) -o $@
.PHONY: test-intel-gt-entry-check test-intel-gt-entry-check-q35
test-intel-gt-entry-check: build/tests/intel-gt-entry-check-adapter$(HOST_EXE)
	$(PYTHON) tools/test_intel_gt_entry_check.py $<
test-intel-gt-entry-check-q35: build/intel-gt-early/AIRBOOT.EFI build/intel-gt-entry-check/srvros.elf build/intel-gt-scanout/initramfs.tar $(LIMINE_DIR)/BOOTX64.EFI
	$(PYTHON) tools/test_intel_gt_early_q35.py --entry-check
JOINT_DIR := build/intel-gt-wake-check-vcs1-c3
$(JOINT_DIR)/cpu.o: kernel/diagnostics/ap_probe.c kernel/diagnostics/air71_joint_idle.inc kernel/diagnostics/air71_private_timer.inc $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -DSRVROS_AP_PROBE -DSRVROS_AIR71_C3 -DSRVROS_AIR71_JOINT_IDLE -mno-sse -mno-sse2 -c $< -o $@
$(JOINT_DIR)/requests.o: kernel/src/limine_requests.c $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(INTEL_GT_SECONDS_FLAGS) -DSRVROS_AP_PROBE -c $< -o $@
$(JOINT_DIR)/idt.o: kernel/src/arch/x86_64/idt.c $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -DSRVROS_AIR71_JOINT_IDLE -c $< -o $@
build/intel-gt-wake-check-vcs1-d3idle/entry.o: kernel/diagnostics/ap_probe.S $(ZIG)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -DSRVROS_AIR71_DEPTH -DSRVROS_AIR71_C7S -DSRVROS_AIR71_PCH -DSRVROS_AIR71_BCS_IDLE -DSRVROS_AIR71_CODEC -DSRVROS_AIR71_ROUTES -DSRVROS_AIR71_RESTART -DSRVROS_AIR71_CRST -DSRVROS_AIR71_PREACK -DSRVROS_AIR71_D3HOT -DSRVROS_AIR71_D3IDLE -c $< -o $@
build/intel-gt-wake-check-vcs1-d3hot/entry.o: kernel/diagnostics/ap_probe.S $(ZIG)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -DSRVROS_AIR71_DEPTH -DSRVROS_AIR71_C7S -DSRVROS_AIR71_PCH -DSRVROS_AIR71_BCS_IDLE -DSRVROS_AIR71_CODEC -DSRVROS_AIR71_ROUTES -DSRVROS_AIR71_RESTART -DSRVROS_AIR71_CRST -DSRVROS_AIR71_PREACK -DSRVROS_AIR71_D3HOT -c $< -o $@
build/intel-gt-wake-check-vcs1-preack/entry.o: kernel/diagnostics/ap_probe.S $(ZIG)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -DSRVROS_AIR71_DEPTH -DSRVROS_AIR71_C7S -DSRVROS_AIR71_PCH -DSRVROS_AIR71_BCS_IDLE -DSRVROS_AIR71_CODEC -DSRVROS_AIR71_ROUTES -DSRVROS_AIR71_RESTART -DSRVROS_AIR71_CRST -DSRVROS_AIR71_PREACK -c $< -o $@
build/intel-gt-wake-check-vcs1-crst/entry.o: kernel/diagnostics/ap_probe.S $(ZIG)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -DSRVROS_AIR71_DEPTH -DSRVROS_AIR71_C7S -DSRVROS_AIR71_PCH -DSRVROS_AIR71_BCS_IDLE -DSRVROS_AIR71_CODEC -DSRVROS_AIR71_ROUTES -DSRVROS_AIR71_RESTART -DSRVROS_AIR71_CRST -c $< -o $@
build/intel-gt-wake-check-vcs1-restart/entry.o: kernel/diagnostics/ap_probe.S $(ZIG)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -DSRVROS_AIR71_DEPTH -DSRVROS_AIR71_C7S -DSRVROS_AIR71_PCH -DSRVROS_AIR71_BCS_IDLE -DSRVROS_AIR71_CODEC -DSRVROS_AIR71_ROUTES -DSRVROS_AIR71_RESTART -c $< -o $@
build/intel-gt-wake-check-vcs1-routes/entry.o: kernel/diagnostics/ap_probe.S $(ZIG)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -DSRVROS_AIR71_DEPTH -DSRVROS_AIR71_C7S -DSRVROS_AIR71_PCH -DSRVROS_AIR71_BCS_IDLE -DSRVROS_AIR71_CODEC -DSRVROS_AIR71_ROUTES -c $< -o $@
build/intel-gt-wake-check-vcs1-codec/entry.o: kernel/diagnostics/ap_probe.S $(ZIG)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -DSRVROS_AIR71_DEPTH -DSRVROS_AIR71_C7S -DSRVROS_AIR71_PCH -DSRVROS_AIR71_BCS_IDLE -DSRVROS_AIR71_CODEC -c $< -o $@
build/intel-gt-wake-check-vcs1-wpulse/entry.o: kernel/diagnostics/ap_probe.S $(ZIG)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -DSRVROS_AIR71_DEPTH -DSRVROS_AIR71_C7S -DSRVROS_AIR71_PCH -DSRVROS_AIR71_BCS_IDLE -c $< -o $@
build/intel-gt-wake-check-vcs1-hreset/entry.o: kernel/diagnostics/ap_probe.S $(ZIG)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -DSRVROS_AIR71_DEPTH -DSRVROS_AIR71_C7S -DSRVROS_AIR71_PCH -DSRVROS_AIR71_BCS_IDLE -c $< -o $@
build/intel-gt-wake-check-vcs1-hwake/entry.o: kernel/diagnostics/ap_probe.S $(ZIG)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -DSRVROS_AIR71_DEPTH -DSRVROS_AIR71_C7S -DSRVROS_AIR71_PCH -DSRVROS_AIR71_BCS_IDLE -c $< -o $@
build/intel-gt-wake-check-vcs1-widget/entry.o: kernel/diagnostics/ap_probe.S $(ZIG)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -DSRVROS_AIR71_DEPTH -DSRVROS_AIR71_C7S -DSRVROS_AIR71_PCH -DSRVROS_AIR71_BCS_IDLE -c $< -o $@
build/intel-gt-wake-check-vcs1-vendor/entry.o: kernel/diagnostics/ap_probe.S $(ZIG)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -DSRVROS_AIR71_DEPTH -DSRVROS_AIR71_C7S -DSRVROS_AIR71_PCH -DSRVROS_AIR71_BCS_IDLE -c $< -o $@
build/intel-gt-wake-check-vcs1-transfer/entry.o: kernel/diagnostics/ap_probe.S $(ZIG)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -DSRVROS_AIR71_DEPTH -DSRVROS_AIR71_C7S -DSRVROS_AIR71_PCH -DSRVROS_AIR71_BCS_IDLE -c $< -o $@
build/intel-gt-wake-check-vcs1-bcs/entry.o: kernel/diagnostics/ap_probe.S $(ZIG)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -DSRVROS_AIR71_DEPTH -DSRVROS_AIR71_C7S -DSRVROS_AIR71_PCH -DSRVROS_AIR71_BCS_IDLE -c $< -o $@
build/intel-gt-wake-check-vcs1-d3idle/proc.o: kernel/diagnostics/ap_probe.c kernel/diagnostics/air71_d3idle.inc kernel/diagnostics/air71_pci_prep.inc kernel/diagnostics/air71_ready.inc kernel/diagnostics/air71_latency.inc kernel/diagnostics/air71_private_timer.inc kernel/diagnostics/air71_allidle.inc kernel/diagnostics/early_rtc.inc kernel/diagnostics/air71_mwait_caps.inc kernel/diagnostics/air71_rc6_idle.inc $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -DSRVROS_AP_PROBE -DSRVROS_AIR71_AP_OWNER -DSRVROS_AIR71_AP_TIMER -DSRVROS_AIR71_ALLIDLE -DSRVROS_AIR71_VCS1_RTC -DSRVROS_AIR71_DEPTH -DSRVROS_AIR71_C7S -DSRVROS_AIR71_PCH -DSRVROS_AIR71_BCS_IDLE -DSRVROS_AIR71_CODEC -DSRVROS_AIR71_ROUTES -DSRVROS_AIR71_RESTART -DSRVROS_AIR71_CRST -DSRVROS_AIR71_PREACK -DSRVROS_AIR71_D3HOT -DSRVROS_AIR71_D3IDLE -mno-sse -mno-sse2 -c $< -o $@
build/intel-gt-wake-check-vcs1-d3hot/proc.o: kernel/diagnostics/ap_probe.c kernel/diagnostics/air71_pci_prep.inc kernel/diagnostics/air71_ready.inc kernel/diagnostics/air71_latency.inc kernel/diagnostics/air71_private_timer.inc kernel/diagnostics/air71_allidle.inc kernel/diagnostics/early_rtc.inc kernel/diagnostics/air71_mwait_caps.inc kernel/diagnostics/air71_rc6_idle.inc $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -DSRVROS_AP_PROBE -DSRVROS_AIR71_AP_OWNER -DSRVROS_AIR71_AP_TIMER -DSRVROS_AIR71_ALLIDLE -DSRVROS_AIR71_VCS1_RTC -DSRVROS_AIR71_DEPTH -DSRVROS_AIR71_C7S -DSRVROS_AIR71_PCH -DSRVROS_AIR71_BCS_IDLE -DSRVROS_AIR71_CODEC -DSRVROS_AIR71_ROUTES -DSRVROS_AIR71_RESTART -DSRVROS_AIR71_CRST -DSRVROS_AIR71_PREACK -DSRVROS_AIR71_D3HOT -mno-sse -mno-sse2 -c $< -o $@
build/intel-gt-wake-check-vcs1-preack/proc.o: kernel/diagnostics/ap_probe.c kernel/diagnostics/air71_pci_prep.inc kernel/diagnostics/air71_ready.inc kernel/diagnostics/air71_latency.inc kernel/diagnostics/air71_private_timer.inc kernel/diagnostics/air71_allidle.inc kernel/diagnostics/early_rtc.inc kernel/diagnostics/air71_mwait_caps.inc kernel/diagnostics/air71_rc6_idle.inc $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -DSRVROS_AP_PROBE -DSRVROS_AIR71_AP_OWNER -DSRVROS_AIR71_AP_TIMER -DSRVROS_AIR71_ALLIDLE -DSRVROS_AIR71_VCS1_RTC -DSRVROS_AIR71_DEPTH -DSRVROS_AIR71_C7S -DSRVROS_AIR71_PCH -DSRVROS_AIR71_BCS_IDLE -DSRVROS_AIR71_CODEC -DSRVROS_AIR71_ROUTES -DSRVROS_AIR71_RESTART -DSRVROS_AIR71_CRST -DSRVROS_AIR71_PREACK -mno-sse -mno-sse2 -c $< -o $@
build/intel-gt-wake-check-vcs1-crst/proc.o: kernel/diagnostics/ap_probe.c kernel/diagnostics/air71_pci_prep.inc kernel/diagnostics/air71_ready.inc kernel/diagnostics/air71_latency.inc kernel/diagnostics/air71_private_timer.inc kernel/diagnostics/air71_allidle.inc kernel/diagnostics/early_rtc.inc kernel/diagnostics/air71_mwait_caps.inc kernel/diagnostics/air71_rc6_idle.inc $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -DSRVROS_AP_PROBE -DSRVROS_AIR71_AP_OWNER -DSRVROS_AIR71_AP_TIMER -DSRVROS_AIR71_ALLIDLE -DSRVROS_AIR71_VCS1_RTC -DSRVROS_AIR71_DEPTH -DSRVROS_AIR71_C7S -DSRVROS_AIR71_PCH -DSRVROS_AIR71_BCS_IDLE -DSRVROS_AIR71_CODEC -DSRVROS_AIR71_ROUTES -DSRVROS_AIR71_RESTART -DSRVROS_AIR71_CRST -mno-sse -mno-sse2 -c $< -o $@
build/intel-gt-wake-check-vcs1-restart/proc.o: kernel/diagnostics/ap_probe.c kernel/diagnostics/air71_pci_prep.inc kernel/diagnostics/air71_ready.inc kernel/diagnostics/air71_latency.inc kernel/diagnostics/air71_private_timer.inc kernel/diagnostics/air71_allidle.inc kernel/diagnostics/early_rtc.inc kernel/diagnostics/air71_mwait_caps.inc kernel/diagnostics/air71_rc6_idle.inc $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -DSRVROS_AP_PROBE -DSRVROS_AIR71_AP_OWNER -DSRVROS_AIR71_AP_TIMER -DSRVROS_AIR71_ALLIDLE -DSRVROS_AIR71_VCS1_RTC -DSRVROS_AIR71_DEPTH -DSRVROS_AIR71_C7S -DSRVROS_AIR71_PCH -DSRVROS_AIR71_BCS_IDLE -DSRVROS_AIR71_CODEC -DSRVROS_AIR71_ROUTES -DSRVROS_AIR71_RESTART -mno-sse -mno-sse2 -c $< -o $@
build/intel-gt-wake-check-vcs1-routes/proc.o: kernel/diagnostics/ap_probe.c kernel/diagnostics/air71_pci_prep.inc kernel/diagnostics/air71_ready.inc kernel/diagnostics/air71_latency.inc kernel/diagnostics/air71_private_timer.inc kernel/diagnostics/air71_allidle.inc kernel/diagnostics/early_rtc.inc kernel/diagnostics/air71_mwait_caps.inc kernel/diagnostics/air71_rc6_idle.inc $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -DSRVROS_AP_PROBE -DSRVROS_AIR71_AP_OWNER -DSRVROS_AIR71_AP_TIMER -DSRVROS_AIR71_ALLIDLE -DSRVROS_AIR71_VCS1_RTC -DSRVROS_AIR71_DEPTH -DSRVROS_AIR71_C7S -DSRVROS_AIR71_PCH -DSRVROS_AIR71_BCS_IDLE -DSRVROS_AIR71_CODEC -DSRVROS_AIR71_ROUTES -mno-sse -mno-sse2 -c $< -o $@
build/intel-gt-wake-check-vcs1-codec/proc.o: kernel/diagnostics/ap_probe.c kernel/diagnostics/air71_pci_prep.inc kernel/diagnostics/air71_ready.inc kernel/diagnostics/air71_latency.inc kernel/diagnostics/air71_private_timer.inc kernel/diagnostics/air71_allidle.inc kernel/diagnostics/early_rtc.inc kernel/diagnostics/air71_mwait_caps.inc kernel/diagnostics/air71_rc6_idle.inc $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -DSRVROS_AP_PROBE -DSRVROS_AIR71_AP_OWNER -DSRVROS_AIR71_AP_TIMER -DSRVROS_AIR71_ALLIDLE -DSRVROS_AIR71_VCS1_RTC -DSRVROS_AIR71_DEPTH -DSRVROS_AIR71_C7S -DSRVROS_AIR71_PCH -DSRVROS_AIR71_BCS_IDLE -DSRVROS_AIR71_CODEC -mno-sse -mno-sse2 -c $< -o $@
build/intel-gt-wake-check-vcs1-wpulse/proc.o: kernel/diagnostics/ap_probe.c kernel/diagnostics/air71_pci_prep.inc kernel/diagnostics/air71_ready.inc kernel/diagnostics/air71_latency.inc kernel/diagnostics/air71_private_timer.inc kernel/diagnostics/air71_allidle.inc kernel/diagnostics/early_rtc.inc kernel/diagnostics/air71_mwait_caps.inc kernel/diagnostics/air71_rc6_idle.inc $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -DSRVROS_AIR71_CONSTRAINTS -DSRVROS_AIR71_TRANSFER -DSRVROS_AIR71_VENDOR -DSRVROS_AIR71_WIDGET -DSRVROS_AIR71_HWAKE -DSRVROS_AIR71_HRESET -DSRVROS_AIR71_WPULSE -DSRVROS_AP_PROBE -DSRVROS_AIR71_AP_OWNER -DSRVROS_AIR71_AP_TIMER -DSRVROS_AIR71_ALLIDLE -DSRVROS_AIR71_VCS1_RTC -DSRVROS_AIR71_DEPTH -DSRVROS_AIR71_C7S -DSRVROS_AIR71_PCH -DSRVROS_AIR71_BCS_IDLE -mno-sse -mno-sse2 -c $< -o $@
build/intel-gt-wake-check-vcs1-hreset/proc.o: kernel/diagnostics/ap_probe.c kernel/diagnostics/air71_pci_prep.inc kernel/diagnostics/air71_ready.inc kernel/diagnostics/air71_latency.inc kernel/diagnostics/air71_private_timer.inc kernel/diagnostics/air71_allidle.inc kernel/diagnostics/early_rtc.inc kernel/diagnostics/air71_mwait_caps.inc kernel/diagnostics/air71_rc6_idle.inc $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -DSRVROS_AIR71_CONSTRAINTS -DSRVROS_AIR71_TRANSFER -DSRVROS_AIR71_VENDOR -DSRVROS_AIR71_WIDGET -DSRVROS_AIR71_HWAKE -DSRVROS_AIR71_HRESET -DSRVROS_AP_PROBE -DSRVROS_AIR71_AP_OWNER -DSRVROS_AIR71_AP_TIMER -DSRVROS_AIR71_ALLIDLE -DSRVROS_AIR71_VCS1_RTC -DSRVROS_AIR71_DEPTH -DSRVROS_AIR71_C7S -DSRVROS_AIR71_PCH -DSRVROS_AIR71_BCS_IDLE -mno-sse -mno-sse2 -c $< -o $@
build/intel-gt-wake-check-vcs1-hwake/proc.o: kernel/diagnostics/ap_probe.c kernel/diagnostics/air71_pci_prep.inc kernel/diagnostics/air71_ready.inc kernel/diagnostics/air71_latency.inc kernel/diagnostics/air71_private_timer.inc kernel/diagnostics/air71_allidle.inc kernel/diagnostics/early_rtc.inc kernel/diagnostics/air71_mwait_caps.inc kernel/diagnostics/air71_rc6_idle.inc $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -DSRVROS_AIR71_CONSTRAINTS -DSRVROS_AIR71_TRANSFER -DSRVROS_AIR71_VENDOR -DSRVROS_AIR71_WIDGET -DSRVROS_AIR71_HWAKE -DSRVROS_AP_PROBE -DSRVROS_AIR71_AP_OWNER -DSRVROS_AIR71_AP_TIMER -DSRVROS_AIR71_ALLIDLE -DSRVROS_AIR71_VCS1_RTC -DSRVROS_AIR71_DEPTH -DSRVROS_AIR71_C7S -DSRVROS_AIR71_PCH -DSRVROS_AIR71_BCS_IDLE -mno-sse -mno-sse2 -c $< -o $@
build/intel-gt-wake-check-vcs1-widget/proc.o: kernel/diagnostics/ap_probe.c kernel/diagnostics/air71_pci_prep.inc kernel/diagnostics/air71_ready.inc kernel/diagnostics/air71_latency.inc kernel/diagnostics/air71_private_timer.inc kernel/diagnostics/air71_allidle.inc kernel/diagnostics/early_rtc.inc kernel/diagnostics/air71_mwait_caps.inc kernel/diagnostics/air71_rc6_idle.inc $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -DSRVROS_AIR71_CONSTRAINTS -DSRVROS_AIR71_TRANSFER -DSRVROS_AIR71_VENDOR -DSRVROS_AIR71_WIDGET -DSRVROS_AP_PROBE -DSRVROS_AIR71_AP_OWNER -DSRVROS_AIR71_AP_TIMER -DSRVROS_AIR71_ALLIDLE -DSRVROS_AIR71_VCS1_RTC -DSRVROS_AIR71_DEPTH -DSRVROS_AIR71_C7S -DSRVROS_AIR71_PCH -DSRVROS_AIR71_BCS_IDLE -mno-sse -mno-sse2 -c $< -o $@
build/intel-gt-wake-check-vcs1-vendor/proc.o: kernel/diagnostics/ap_probe.c kernel/diagnostics/air71_pci_prep.inc kernel/diagnostics/air71_ready.inc kernel/diagnostics/air71_latency.inc kernel/diagnostics/air71_private_timer.inc kernel/diagnostics/air71_allidle.inc kernel/diagnostics/early_rtc.inc kernel/diagnostics/air71_mwait_caps.inc kernel/diagnostics/air71_rc6_idle.inc $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -DSRVROS_AIR71_CONSTRAINTS -DSRVROS_AIR71_TRANSFER -DSRVROS_AIR71_VENDOR -DSRVROS_AP_PROBE -DSRVROS_AIR71_AP_OWNER -DSRVROS_AIR71_AP_TIMER -DSRVROS_AIR71_ALLIDLE -DSRVROS_AIR71_VCS1_RTC -DSRVROS_AIR71_DEPTH -DSRVROS_AIR71_C7S -DSRVROS_AIR71_PCH -DSRVROS_AIR71_BCS_IDLE -mno-sse -mno-sse2 -c $< -o $@
build/intel-gt-wake-check-vcs1-transfer/proc.o: kernel/diagnostics/ap_probe.c kernel/diagnostics/air71_pci_prep.inc kernel/diagnostics/air71_ready.inc kernel/diagnostics/air71_latency.inc kernel/diagnostics/air71_private_timer.inc kernel/diagnostics/air71_allidle.inc kernel/diagnostics/early_rtc.inc kernel/diagnostics/air71_mwait_caps.inc kernel/diagnostics/air71_rc6_idle.inc $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -DSRVROS_AIR71_CONSTRAINTS -DSRVROS_AIR71_TRANSFER -DSRVROS_AP_PROBE -DSRVROS_AIR71_AP_OWNER -DSRVROS_AIR71_AP_TIMER -DSRVROS_AIR71_ALLIDLE -DSRVROS_AIR71_VCS1_RTC -DSRVROS_AIR71_DEPTH -DSRVROS_AIR71_C7S -DSRVROS_AIR71_PCH -DSRVROS_AIR71_BCS_IDLE -mno-sse -mno-sse2 -c $< -o $@
build/intel-gt-wake-check-vcs1-bcs/proc.o: kernel/diagnostics/ap_probe.c kernel/diagnostics/air71_pci_prep.inc kernel/diagnostics/air71_ready.inc kernel/diagnostics/air71_latency.inc kernel/diagnostics/air71_private_timer.inc kernel/diagnostics/air71_allidle.inc kernel/diagnostics/early_rtc.inc kernel/diagnostics/air71_mwait_caps.inc kernel/diagnostics/air71_rc6_idle.inc $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -DSRVROS_AIR71_CONSTRAINTS -DSRVROS_AP_PROBE -DSRVROS_AIR71_AP_OWNER -DSRVROS_AIR71_AP_TIMER -DSRVROS_AIR71_ALLIDLE -DSRVROS_AIR71_VCS1_RTC -DSRVROS_AIR71_DEPTH -DSRVROS_AIR71_C7S -DSRVROS_AIR71_PCH -DSRVROS_AIR71_BCS_IDLE -mno-sse -mno-sse2 -c $< -o $@
build/intel-gt-wake-check-vcs1-pch/entry.o: kernel/diagnostics/ap_probe.S $(ZIG)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -DSRVROS_AIR71_DEPTH -DSRVROS_AIR71_C7S -DSRVROS_AIR71_PCH -c $< -o $@
build/intel-gt-wake-check-vcs1-pch/proc.o: kernel/diagnostics/ap_probe.c kernel/diagnostics/air71_latency.inc kernel/diagnostics/air71_private_timer.inc kernel/diagnostics/air71_allidle.inc kernel/diagnostics/early_rtc.inc kernel/diagnostics/air71_mwait_caps.inc kernel/diagnostics/air71_rc6_idle.inc $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -DSRVROS_AP_PROBE -DSRVROS_AIR71_AP_OWNER -DSRVROS_AIR71_AP_TIMER -DSRVROS_AIR71_ALLIDLE -DSRVROS_AIR71_VCS1_RTC -DSRVROS_AIR71_DEPTH -DSRVROS_AIR71_C7S -DSRVROS_AIR71_PCH -mno-sse -mno-sse2 -c $< -o $@
build/intel-gt-wake-check-vcs1-c7s/entry.o: kernel/diagnostics/ap_probe.S $(ZIG)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -DSRVROS_AIR71_DEPTH -DSRVROS_AIR71_C7S -c $< -o $@
build/intel-gt-wake-check-vcs1-c7s/proc.o: kernel/diagnostics/ap_probe.c kernel/diagnostics/air71_latency.inc kernel/diagnostics/air71_private_timer.inc kernel/diagnostics/air71_allidle.inc kernel/diagnostics/early_rtc.inc kernel/diagnostics/air71_mwait_caps.inc kernel/diagnostics/air71_rc6_idle.inc $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -DSRVROS_AP_PROBE -DSRVROS_AIR71_AP_OWNER -DSRVROS_AIR71_AP_TIMER -DSRVROS_AIR71_ALLIDLE -DSRVROS_AIR71_VCS1_RTC -DSRVROS_AIR71_DEPTH -DSRVROS_AIR71_C7S -mno-sse -mno-sse2 -c $< -o $@
build/intel-gt-wake-check-vcs1-depth/entry.o: kernel/diagnostics/ap_probe.S $(ZIG)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -DSRVROS_AIR71_DEPTH -c $< -o $@
build/intel-gt-wake-check-vcs1-depth/proc.o: kernel/diagnostics/ap_probe.c kernel/diagnostics/air71_private_timer.inc kernel/diagnostics/air71_allidle.inc kernel/diagnostics/early_rtc.inc kernel/diagnostics/air71_mwait_caps.inc kernel/diagnostics/air71_rc6_idle.inc $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -DSRVROS_AP_PROBE -DSRVROS_AIR71_AP_OWNER -DSRVROS_AIR71_AP_TIMER -DSRVROS_AIR71_ALLIDLE -DSRVROS_AIR71_VCS1_RTC -DSRVROS_AIR71_DEPTH -mno-sse -mno-sse2 -c $< -o $@
build/intel-gt-wake-check-vcs1-rtc/proc.o: kernel/diagnostics/ap_probe.c kernel/diagnostics/air71_private_timer.inc kernel/diagnostics/air71_allidle.inc kernel/diagnostics/early_rtc.inc kernel/diagnostics/air71_mwait_caps.inc kernel/diagnostics/air71_rc6_idle.inc $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -DSRVROS_AP_PROBE -DSRVROS_AIR71_AP_OWNER -DSRVROS_AIR71_AP_TIMER -DSRVROS_AIR71_ALLIDLE -DSRVROS_AIR71_VCS1_RTC -mno-sse -mno-sse2 -c $< -o $@
build/intel-gt-wake-check-rc6-idle/proc.o: kernel/diagnostics/ap_probe.c kernel/diagnostics/air71_private_timer.inc kernel/diagnostics/air71_allidle.inc kernel/diagnostics/early_rtc.inc kernel/diagnostics/air71_mwait_caps.inc kernel/diagnostics/air71_rc6_idle.inc kernel/diagnostics/air71_gpu_ready.inc $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -DSRVROS_AP_PROBE -DSRVROS_AIR71_AP_OWNER -DSRVROS_AIR71_AP_TIMER -DSRVROS_AIR71_ALLIDLE -DSRVROS_AIR71_RC6_IDLE -mno-sse -mno-sse2 -c $< -o $@
build/intel-gt-wake-check-vcs1-d3idle/srvros.elf: build/intel-gt-wake-check-vcs1-d3idle/hda-owner.o build/intel-gt-wake-check-vcs1-d3idle/proc.o build/ap-probe/platform.o $(JOINT_DIR)/requests.o build/air71-allidle/idt.o build/intel-gt-wake-check-vcs1-d3idle/entry.o $(filter-out build/kernel/src/arch/x86_64/idt.c.o build/intel-gt-seconds/requests.o build/intel-gt-seconds/hda-owner.o,$(subst intel-gt-scanout/,intel-gt-wake-check-vcs1-d3idle/,$(INTEL_GT_SCANOUT_DEPS)))
	$(LD) $(LDFLAGS) $(filter %.o,$^) -o $@
build/intel-gt-wake-check-vcs1-d3hot/srvros.elf: build/intel-gt-wake-check-vcs1-d3hot/hda-owner.o build/intel-gt-wake-check-vcs1-d3hot/proc.o build/ap-probe/platform.o $(JOINT_DIR)/requests.o build/air71-allidle/idt.o build/intel-gt-wake-check-vcs1-d3hot/entry.o $(filter-out build/kernel/src/arch/x86_64/idt.c.o build/intel-gt-seconds/requests.o build/intel-gt-seconds/hda-owner.o,$(subst intel-gt-scanout/,intel-gt-wake-check-vcs1-d3hot/,$(INTEL_GT_SCANOUT_DEPS)))
	$(LD) $(LDFLAGS) $(filter %.o,$^) -o $@
build/intel-gt-wake-check-vcs1-preack/srvros.elf: build/intel-gt-wake-check-vcs1-preack/hda-owner.o build/intel-gt-wake-check-vcs1-preack/proc.o build/ap-probe/platform.o $(JOINT_DIR)/requests.o build/air71-allidle/idt.o build/intel-gt-wake-check-vcs1-preack/entry.o $(filter-out build/kernel/src/arch/x86_64/idt.c.o build/intel-gt-seconds/requests.o build/intel-gt-seconds/hda-owner.o,$(subst intel-gt-scanout/,intel-gt-wake-check-vcs1-preack/,$(INTEL_GT_SCANOUT_DEPS)))
	$(LD) $(LDFLAGS) $(filter %.o,$^) -o $@
build/intel-gt-wake-check-vcs1-crst/srvros.elf: build/intel-gt-wake-check-vcs1-crst/hda-owner.o build/intel-gt-wake-check-vcs1-crst/proc.o build/ap-probe/platform.o $(JOINT_DIR)/requests.o build/air71-allidle/idt.o build/intel-gt-wake-check-vcs1-crst/entry.o $(filter-out build/kernel/src/arch/x86_64/idt.c.o build/intel-gt-seconds/requests.o build/intel-gt-seconds/hda-owner.o,$(subst intel-gt-scanout/,intel-gt-wake-check-vcs1-crst/,$(INTEL_GT_SCANOUT_DEPS)))
	$(LD) $(LDFLAGS) $(filter %.o,$^) -o $@
build/intel-gt-wake-check-vcs1-restart/srvros.elf: build/intel-gt-wake-check-vcs1-restart/hda-owner.o build/intel-gt-wake-check-vcs1-restart/proc.o build/ap-probe/platform.o $(JOINT_DIR)/requests.o build/air71-allidle/idt.o build/intel-gt-wake-check-vcs1-restart/entry.o $(filter-out build/kernel/src/arch/x86_64/idt.c.o build/intel-gt-seconds/requests.o build/intel-gt-seconds/hda-owner.o,$(subst intel-gt-scanout/,intel-gt-wake-check-vcs1-restart/,$(INTEL_GT_SCANOUT_DEPS)))
	$(LD) $(LDFLAGS) $(filter %.o,$^) -o $@
build/intel-gt-wake-check-vcs1-routes/srvros.elf: build/intel-gt-wake-check-vcs1-routes/hda-owner.o build/intel-gt-wake-check-vcs1-routes/proc.o build/ap-probe/platform.o $(JOINT_DIR)/requests.o build/air71-allidle/idt.o build/intel-gt-wake-check-vcs1-routes/entry.o $(filter-out build/kernel/src/arch/x86_64/idt.c.o build/intel-gt-seconds/requests.o build/intel-gt-seconds/hda-owner.o,$(subst intel-gt-scanout/,intel-gt-wake-check-vcs1-routes/,$(INTEL_GT_SCANOUT_DEPS)))
	$(LD) $(LDFLAGS) $(filter %.o,$^) -o $@
build/intel-gt-wake-check-vcs1-codec/srvros.elf: build/intel-gt-wake-check-vcs1-codec/hda-owner.o build/intel-gt-wake-check-vcs1-codec/proc.o build/ap-probe/platform.o $(JOINT_DIR)/requests.o build/air71-allidle/idt.o build/intel-gt-wake-check-vcs1-codec/entry.o $(filter-out build/kernel/src/arch/x86_64/idt.c.o build/intel-gt-seconds/requests.o build/intel-gt-seconds/hda-owner.o,$(subst intel-gt-scanout/,intel-gt-wake-check-vcs1-codec/,$(INTEL_GT_SCANOUT_DEPS)))
	$(LD) $(LDFLAGS) $(filter %.o,$^) -o $@
build/intel-gt-wake-check-vcs1-wpulse/srvros.elf: build/intel-gt-wake-check-vcs1-wpulse/hda-owner.o build/intel-gt-wake-check-vcs1-wpulse/proc.o build/ap-probe/platform.o $(JOINT_DIR)/requests.o build/air71-allidle/idt.o build/intel-gt-wake-check-vcs1-wpulse/entry.o $(filter-out build/kernel/src/arch/x86_64/idt.c.o build/intel-gt-seconds/requests.o build/intel-gt-seconds/hda-owner.o,$(subst intel-gt-scanout/,intel-gt-wake-check-vcs1-wpulse/,$(INTEL_GT_SCANOUT_DEPS)))
	$(LD) $(LDFLAGS) $(filter %.o,$^) -o $@
build/intel-gt-wake-check-vcs1-hreset/srvros.elf: build/intel-gt-wake-check-vcs1-hreset/hda-owner.o build/intel-gt-wake-check-vcs1-hreset/proc.o build/ap-probe/platform.o $(JOINT_DIR)/requests.o build/air71-allidle/idt.o build/intel-gt-wake-check-vcs1-hreset/entry.o $(filter-out build/kernel/src/arch/x86_64/idt.c.o build/intel-gt-seconds/requests.o build/intel-gt-seconds/hda-owner.o,$(subst intel-gt-scanout/,intel-gt-wake-check-vcs1-hreset/,$(INTEL_GT_SCANOUT_DEPS)))
	$(LD) $(LDFLAGS) $(filter %.o,$^) -o $@
build/intel-gt-wake-check-vcs1-hwake/srvros.elf: build/intel-gt-wake-check-vcs1-hwake/hda-owner.o build/intel-gt-wake-check-vcs1-hwake/proc.o build/ap-probe/platform.o $(JOINT_DIR)/requests.o build/air71-allidle/idt.o build/intel-gt-wake-check-vcs1-hwake/entry.o $(filter-out build/kernel/src/arch/x86_64/idt.c.o build/intel-gt-seconds/requests.o build/intel-gt-seconds/hda-owner.o,$(subst intel-gt-scanout/,intel-gt-wake-check-vcs1-hwake/,$(INTEL_GT_SCANOUT_DEPS)))
	$(LD) $(LDFLAGS) $(filter %.o,$^) -o $@
build/intel-gt-wake-check-vcs1-widget/srvros.elf: build/intel-gt-wake-check-vcs1-widget/hda-owner.o build/intel-gt-wake-check-vcs1-widget/proc.o build/ap-probe/platform.o $(JOINT_DIR)/requests.o build/air71-allidle/idt.o build/intel-gt-wake-check-vcs1-widget/entry.o $(filter-out build/kernel/src/arch/x86_64/idt.c.o build/intel-gt-seconds/requests.o build/intel-gt-seconds/hda-owner.o,$(subst intel-gt-scanout/,intel-gt-wake-check-vcs1-widget/,$(INTEL_GT_SCANOUT_DEPS)))
	$(LD) $(LDFLAGS) $(filter %.o,$^) -o $@
build/intel-gt-wake-check-vcs1-vendor/srvros.elf: build/intel-gt-wake-check-vcs1-vendor/hda-owner.o build/intel-gt-wake-check-vcs1-vendor/proc.o build/ap-probe/platform.o $(JOINT_DIR)/requests.o build/air71-allidle/idt.o build/intel-gt-wake-check-vcs1-vendor/entry.o $(filter-out build/kernel/src/arch/x86_64/idt.c.o build/intel-gt-seconds/requests.o build/intel-gt-seconds/hda-owner.o,$(subst intel-gt-scanout/,intel-gt-wake-check-vcs1-vendor/,$(INTEL_GT_SCANOUT_DEPS)))
	$(LD) $(LDFLAGS) $(filter %.o,$^) -o $@
build/intel-gt-wake-check-vcs1-transfer/srvros.elf: build/intel-gt-wake-check-vcs1-transfer/hda-owner.o build/intel-gt-wake-check-vcs1-transfer/proc.o build/ap-probe/platform.o $(JOINT_DIR)/requests.o build/air71-allidle/idt.o build/intel-gt-wake-check-vcs1-transfer/entry.o $(filter-out build/kernel/src/arch/x86_64/idt.c.o build/intel-gt-seconds/requests.o build/intel-gt-seconds/hda-owner.o,$(subst intel-gt-scanout/,intel-gt-wake-check-vcs1-transfer/,$(INTEL_GT_SCANOUT_DEPS)))
	$(LD) $(LDFLAGS) $(filter %.o,$^) -o $@
build/intel-gt-wake-check-vcs1-bcs/srvros.elf: build/intel-gt-wake-check-vcs1-bcs/hda-owner.o build/intel-gt-wake-check-vcs1-bcs/proc.o build/ap-probe/platform.o $(JOINT_DIR)/requests.o build/air71-allidle/idt.o build/intel-gt-wake-check-vcs1-bcs/entry.o $(filter-out build/kernel/src/arch/x86_64/idt.c.o build/intel-gt-seconds/requests.o build/intel-gt-seconds/hda-owner.o,$(subst intel-gt-scanout/,intel-gt-wake-check-vcs1-bcs/,$(INTEL_GT_SCANOUT_DEPS)))
	$(LD) $(LDFLAGS) $(filter %.o,$^) -o $@
build/intel-gt-wake-check-vcs1-pch/srvros.elf: build/intel-gt-wake-check-vcs1-pch/hda-owner.o build/intel-gt-wake-check-vcs1-pch/proc.o build/ap-probe/platform.o $(JOINT_DIR)/requests.o build/air71-allidle/idt.o build/intel-gt-wake-check-vcs1-pch/entry.o $(filter-out build/kernel/src/arch/x86_64/idt.c.o build/intel-gt-seconds/requests.o build/intel-gt-seconds/hda-owner.o,$(subst intel-gt-scanout/,intel-gt-wake-check-vcs1-pch/,$(INTEL_GT_SCANOUT_DEPS)))
	$(LD) $(LDFLAGS) $(filter %.o,$^) -o $@
build/intel-gt-wake-check-vcs1-c7s/srvros.elf: build/intel-gt-wake-check-vcs1-c7s/hda-owner.o build/intel-gt-wake-check-vcs1-c7s/proc.o build/ap-probe/platform.o $(JOINT_DIR)/requests.o build/air71-allidle/idt.o build/intel-gt-wake-check-vcs1-c7s/entry.o $(filter-out build/kernel/src/arch/x86_64/idt.c.o build/intel-gt-seconds/requests.o build/intel-gt-seconds/hda-owner.o,$(subst intel-gt-scanout/,intel-gt-wake-check-vcs1-c7s/,$(INTEL_GT_SCANOUT_DEPS)))
	$(LD) $(LDFLAGS) $(filter %.o,$^) -o $@
build/intel-gt-wake-check-vcs1-depth/srvros.elf: build/intel-gt-wake-check-vcs1-depth/hda-owner.o build/intel-gt-wake-check-vcs1-depth/proc.o build/ap-probe/platform.o $(JOINT_DIR)/requests.o build/air71-allidle/idt.o build/intel-gt-wake-check-vcs1-depth/entry.o $(filter-out build/kernel/src/arch/x86_64/idt.c.o build/intel-gt-seconds/requests.o build/intel-gt-seconds/hda-owner.o,$(subst intel-gt-scanout/,intel-gt-wake-check-vcs1-depth/,$(INTEL_GT_SCANOUT_DEPS)))
	$(LD) $(LDFLAGS) $(filter %.o,$^) -o $@
build/intel-gt-wake-check-vcs1-rtc/srvros.elf: build/intel-gt-wake-check-vcs1-rtc/hda-owner.o build/intel-gt-wake-check-vcs1-rtc/proc.o build/ap-probe/platform.o $(JOINT_DIR)/requests.o build/air71-allidle/idt.o build/ap-probe/entry.o $(filter-out build/kernel/src/arch/x86_64/idt.c.o build/intel-gt-seconds/requests.o build/intel-gt-seconds/hda-owner.o,$(subst intel-gt-scanout/,intel-gt-wake-check-vcs1-rtc/,$(INTEL_GT_SCANOUT_DEPS)))
	$(LD) $(LDFLAGS) $(filter %.o,$^) -o $@
build/intel-gt-wake-check-rc6-idle/srvros.elf: build/intel-hda-owner/owner.o build/intel-gt-wake-check-rc6-idle/proc.o build/ap-probe/platform.o $(JOINT_DIR)/requests.o build/air71-allidle/idt.o build/ap-probe/entry.o $(filter-out build/kernel/src/arch/x86_64/idt.c.o build/intel-gt-seconds/requests.o build/intel-gt-seconds/hda-owner.o,$(subst intel-gt-scanout/,intel-gt-wake-check-rc6-idle/,$(INTEL_GT_SCANOUT_DEPS)))
	$(LD) $(LDFLAGS) $(filter %.o,$^) -o $@
build/intel-gt-wake-check-vcs1-c3/srvros.elf: build/intel-hda-owner/owner.o $(JOINT_DIR)/cpu.o $(JOINT_DIR)/requests.o $(JOINT_DIR)/idt.o build/air71-c3/entry.o $(filter-out build/kernel/src/arch/x86_64/idt.c.o build/intel-gt-seconds/requests.o build/intel-gt-seconds/hda-owner.o,$(subst intel-gt-scanout/,intel-gt-wake-check-vcs1-c3/,$(INTEL_GT_SCANOUT_DEPS)))
	$(LD) $(LDFLAGS) $(filter %.o,$^) -o $@
build/intel-gt-wake-check-vcs1/srvros.elf: build/intel-hda-owner/owner.o $(filter-out build/intel-gt-seconds/hda-owner.o,$(subst intel-gt-scanout/,intel-gt-wake-check-vcs1/,$(INTEL_GT_SCANOUT_DEPS)))
	$(LD) $(LDFLAGS) $(filter %.o,$^) -o $@
build/intel-gt-wake-check/srvros.elf: build/intel-hda-owner/owner.o $(filter-out build/intel-gt-seconds/hda-owner.o,$(subst intel-gt-scanout/,intel-gt-wake-check/,$(INTEL_GT_SCANOUT_DEPS)))
	$(LD) $(LDFLAGS) $(filter %.o,$^) -o $@
build/intel-gt-handoff/srvros.elf: $(subst intel-gt-scanout/,intel-gt-handoff/,$(INTEL_GT_SCANOUT_DEPS))
	$(LD) $(LDFLAGS) $(filter %.o,$^) -o $@
.PHONY: test-air71-vcs1
build/tests/air71-cadence$(HOST_EXE): tools/test_air71_cadence.c kernel/diagnostics/air71_rc6_idle.inc
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -Wall -Wextra -Werror $< -o $@
.PHONY: test-air71-cadence
test-air71-cadence: build/tests/air71-cadence$(HOST_EXE)
	@for mode in pass early invalid reset aggregate; do $< $$mode >/dev/null || exit 1; done
.PHONY: test-air71-vcs1-bcs
build/tests/air71-pci-prep$(HOST_EXE): tools/test_air71_pci_prep.c kernel/diagnostics/air71_pci_prep.inc
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -Wall -Wextra -Werror $< -o $@
build/tests/air71-ready$(HOST_EXE): tools/test_air71_ready.c kernel/diagnostics/air71_ready.inc
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -Wall -Wextra -Werror $< -o $@
test-air71-vcs1-bcs: build/tests/intel-gt-wake-check-vcs1-bcs-adapter$(HOST_EXE) build/tests/air71-ready$(HOST_EXE) build/tests/air71-pci-prep$(HOST_EXE)
	build/tests/air71-pci-prep$(HOST_EXE)
	build/tests/air71-ready$(HOST_EXE)
	$(PYTHON) tools/test_air71_vcs1.py $< --rtc --bcs
.PHONY: test-air71-vcs1-pch
test-air71-vcs1-pch: build/tests/intel-gt-wake-check-vcs1-pch-adapter$(HOST_EXE)
	$(PYTHON) tools/test_air71_vcs1.py $< --rtc
.PHONY: test-air71-vcs1-c7s
test-air71-vcs1-c7s: build/tests/intel-gt-wake-check-vcs1-c7s-adapter$(HOST_EXE)
	$(PYTHON) tools/test_air71_vcs1.py $< --rtc
.PHONY: test-air71-vcs1-depth
test-air71-vcs1-depth: build/tests/intel-gt-wake-check-vcs1-depth-adapter$(HOST_EXE)
	$(PYTHON) tools/test_air71_vcs1.py $< --rtc
.PHONY: test-air71-vcs1-rtc
test-air71-vcs1-rtc: build/tests/intel-gt-wake-check-vcs1-rtc-adapter$(HOST_EXE)
	$(PYTHON) tools/test_air71_vcs1.py $< --rtc
.PHONY: test-air71-rc6-idle
test-air71-rc6-idle: build/tests/intel-gt-wake-check-rc6-idle-adapter$(HOST_EXE)
	$(PYTHON) tools/test_intel_gt_wake_check.py $<
.PHONY: test-air71-vcs1-c3
test-air71-vcs1-c3: build/tests/intel-gt-wake-check-vcs1-c3-adapter$(HOST_EXE)
	$(PYTHON) tools/test_air71_vcs1.py $< --combined
test-air71-vcs1: build/tests/intel-gt-wake-check-vcs1-adapter$(HOST_EXE)
	$(PYTHON) tools/test_air71_vcs1.py $<

.PHONY: test-intel-gt-wake-check test-intel-gt-wake-check-q35
test-intel-gt-wake-check: build/tests/intel-gt-wake-check-adapter$(HOST_EXE)
	$(PYTHON) tools/test_intel_gt_wake_check.py $<
test-intel-gt-wake-check-q35: build/intel-gt-early/AIRBOOT.EFI build/intel-gt-wake-check/srvros.elf build/intel-gt-scanout/initramfs.tar $(LIMINE_DIR)/BOOTX64.EFI
	$(PYTHON) tools/test_intel_gt_early_q35.py --wake-check
.PHONY: test-intel-gt-handoff-q35
test-intel-gt-handoff-q35: build/intel-gt-early/AIRBOOT.EFI build/intel-gt-handoff/srvros.elf build/intel-gt-scanout/initramfs.tar $(LIMINE_DIR)/BOOTX64.EFI
	$(PYTHON) tools/test_intel_gt_early_q35.py --handoff
build/intel-gt-scanout/srvros.elf: $(INTEL_GT_SCANOUT_DEPS)
	$(LD) $(LDFLAGS) $(filter %.o,$^) -o $@
build/tests/intel-gt-air71-scanout-adapter$(HOST_EXE): private GT_DISPLAY_TEST_FLAGS := $(INTEL_GT_AIR71_SCANOUT_FLAGS) -DSRVROS_AIR71_HDA_OWNER
build/tests/air72-home-rc6-adapter$(HOST_EXE): private GT_DISPLAY_TEST_FLAGS := $(INTEL_GT_SCANOUT_FLAGS) -DSRVROS_AIR_DESKTOP -DSRVROS_AIR_BCM4360
build/tests/air72-rc6-adapter$(HOST_EXE): private GT_DISPLAY_TEST_FLAGS := $(INTEL_GT_SCANOUT_FLAGS) -DSRVROS_AIR72_RC6
build/tests/intel-gt-scanout-adapter$(HOST_EXE): private GT_DISPLAY_TEST_FLAGS := $(INTEL_GT_SCANOUT_FLAGS)
build/tests/intel-gt-ring-check-adapter$(HOST_EXE): private GT_DISPLAY_TEST_FLAGS := $(INTEL_GT_RING_CHECK_FLAGS) -DSRVROS_AIR71_EFI_WAKE -DSRVROS_AIR71_HDA_OWNER
build/tests/intel-gt-entry-check-adapter$(HOST_EXE): private GT_DISPLAY_TEST_FLAGS := $(INTEL_GT_ENTRY_CHECK_FLAGS)
build/tests/intel-gt-wake-check-vcs1-bcs-adapter$(HOST_EXE): private GT_DISPLAY_TEST_FLAGS := $(INTEL_GT_CENSUS_FLAGS) -DSRVROS_AIR71_EFI_WAKE -DSRVROS_AIR71_HDA_OWNER -DSRVROS_AIR71_VCS1 -DSRVROS_AIR71_VCS1_RTC -DSRVROS_AIR71_DEPTH -DSRVROS_AIR71_C7S -DSRVROS_AIR71_PCH -DSRVROS_AIR71_BCS_IDLE
build/tests/intel-gt-wake-check-vcs1-pch-adapter$(HOST_EXE): private GT_DISPLAY_TEST_FLAGS := $(INTEL_GT_CENSUS_FLAGS) -DSRVROS_AIR71_EFI_WAKE -DSRVROS_AIR71_HDA_OWNER -DSRVROS_AIR71_VCS1 -DSRVROS_AIR71_VCS1_RTC -DSRVROS_AIR71_DEPTH -DSRVROS_AIR71_C7S -DSRVROS_AIR71_PCH
build/tests/intel-gt-wake-check-vcs1-c7s-adapter$(HOST_EXE): private GT_DISPLAY_TEST_FLAGS := $(INTEL_GT_CENSUS_FLAGS) -DSRVROS_AIR71_EFI_WAKE -DSRVROS_AIR71_HDA_OWNER -DSRVROS_AIR71_VCS1 -DSRVROS_AIR71_VCS1_RTC -DSRVROS_AIR71_DEPTH -DSRVROS_AIR71_C7S
build/tests/intel-gt-wake-check-vcs1-depth-adapter$(HOST_EXE): private GT_DISPLAY_TEST_FLAGS := $(INTEL_GT_CENSUS_FLAGS) -DSRVROS_AIR71_EFI_WAKE -DSRVROS_AIR71_HDA_OWNER -DSRVROS_AIR71_VCS1 -DSRVROS_AIR71_VCS1_RTC -DSRVROS_AIR71_DEPTH
build/tests/intel-gt-wake-check-vcs1-rtc-adapter$(HOST_EXE): private GT_DISPLAY_TEST_FLAGS := $(INTEL_GT_CENSUS_FLAGS) -DSRVROS_AIR71_EFI_WAKE -DSRVROS_AIR71_HDA_OWNER -DSRVROS_AIR71_VCS1 -DSRVROS_AIR71_VCS1_RTC
build/tests/intel-gt-wake-check-rc6-idle-adapter$(HOST_EXE): private GT_DISPLAY_TEST_FLAGS := $(INTEL_GT_CENSUS_FLAGS) -DSRVROS_AIR71_EFI_WAKE -DSRVROS_AIR71_HDA_OWNER -DSRVROS_AIR71_RC6_IDLE
build/tests/intel-gt-wake-check-vcs1-c3-adapter$(HOST_EXE): private GT_DISPLAY_TEST_FLAGS := $(INTEL_GT_CENSUS_FLAGS) -DSRVROS_AIR71_EFI_WAKE -DSRVROS_AIR71_HDA_OWNER -DSRVROS_AIR71_VCS1 -DSRVROS_AIR71_JOINT_IDLE
build/tests/intel-gt-wake-check-vcs1-adapter$(HOST_EXE): private GT_DISPLAY_TEST_FLAGS := $(INTEL_GT_CENSUS_FLAGS) -DSRVROS_AIR71_EFI_WAKE -DSRVROS_AIR71_HDA_OWNER -DSRVROS_AIR71_VCS1
build/tests/intel-gt-wake-check-adapter$(HOST_EXE): private GT_DISPLAY_TEST_FLAGS := $(INTEL_GT_CENSUS_FLAGS) -DSRVROS_AIR71_EFI_WAKE -DSRVROS_AIR71_HDA_OWNER
build/tests/intel-gt-ring-check-adapter$(HOST_EXE) build/tests/intel-gt-entry-check-adapter$(HOST_EXE) build/tests/intel-gt-wake-check-vcs1-bcs-adapter$(HOST_EXE) build/tests/intel-gt-wake-check-vcs1-pch-adapter$(HOST_EXE) build/tests/intel-gt-air71-scanout-adapter$(HOST_EXE) build/tests/intel-gt-scanout-adapter$(HOST_EXE): private GT_SLOT_TEST_SOURCES := $(INTEL_SCANOUT_SOURCES) kernel/diagnostics/intel_peer_dma_tables.c kernel/diagnostics/intel_bdw_rcs_seed.c kernel/diagnostics/intel_bdw_render.c $(BDW_COMMAND_IMAGE_SOURCES) kernel/diagnostics/intel_bdw_bcs_port.c kernel/diagnostics/intel_bdw_ggtt.c kernel/src/scanout_space.c kernel/src/scanout_transfer.c kernel/diagnostics/intel_bdw_boot_window.c kernel/diagnostics/intel_peer_pci_hold.c kernel/diagnostics/intel_peer_dma_control.c -ffunction-sections -Wl,--gc-sections -DSRVROS_AIR71_VCS1 -DSRVROS_AIR71_VCS1_RTC -DSRVROS_AIR71_DEPTH -DSRVROS_AIR71_C7S -DSRVROS_AIR71_PCH
build/tests/intel-gt-ring-check-adapter$(HOST_EXE) build/tests/intel-gt-entry-check-adapter$(HOST_EXE) build/tests/intel-gt-wake-check-vcs1-c7s-adapter$(HOST_EXE) build/tests/intel-gt-air71-scanout-adapter$(HOST_EXE) build/tests/intel-gt-scanout-adapter$(HOST_EXE): private GT_SLOT_TEST_SOURCES := $(INTEL_SCANOUT_SOURCES) kernel/diagnostics/intel_peer_dma_tables.c kernel/diagnostics/intel_bdw_rcs_seed.c kernel/diagnostics/intel_bdw_render.c $(BDW_COMMAND_IMAGE_SOURCES) kernel/diagnostics/intel_bdw_bcs_port.c kernel/diagnostics/intel_bdw_ggtt.c kernel/src/scanout_space.c kernel/src/scanout_transfer.c kernel/diagnostics/intel_bdw_boot_window.c kernel/diagnostics/intel_peer_pci_hold.c kernel/diagnostics/intel_peer_dma_control.c -ffunction-sections -Wl,--gc-sections -DSRVROS_AIR71_VCS1 -DSRVROS_AIR71_VCS1_RTC -DSRVROS_AIR71_DEPTH -DSRVROS_AIR71_C7S
build/tests/intel-gt-ring-check-adapter$(HOST_EXE) build/tests/intel-gt-entry-check-adapter$(HOST_EXE) build/tests/intel-gt-wake-check-vcs1-depth-adapter$(HOST_EXE) build/tests/intel-gt-air71-scanout-adapter$(HOST_EXE) build/tests/intel-gt-scanout-adapter$(HOST_EXE): private GT_SLOT_TEST_SOURCES := $(INTEL_SCANOUT_SOURCES) kernel/diagnostics/intel_peer_dma_tables.c kernel/diagnostics/intel_bdw_rcs_seed.c kernel/diagnostics/intel_bdw_render.c $(BDW_COMMAND_IMAGE_SOURCES) kernel/diagnostics/intel_bdw_bcs_port.c kernel/diagnostics/intel_bdw_ggtt.c kernel/src/scanout_space.c kernel/src/scanout_transfer.c kernel/diagnostics/intel_bdw_boot_window.c kernel/diagnostics/intel_peer_pci_hold.c kernel/diagnostics/intel_peer_dma_control.c -ffunction-sections -Wl,--gc-sections -DSRVROS_AIR71_VCS1 -DSRVROS_AIR71_VCS1_RTC -DSRVROS_AIR71_DEPTH
build/tests/intel-gt-ring-check-adapter$(HOST_EXE) build/tests/intel-gt-entry-check-adapter$(HOST_EXE) build/tests/intel-gt-wake-check-vcs1-rtc-adapter$(HOST_EXE) build/tests/intel-gt-air71-scanout-adapter$(HOST_EXE) build/tests/intel-gt-scanout-adapter$(HOST_EXE): private GT_SLOT_TEST_SOURCES := $(INTEL_SCANOUT_SOURCES) kernel/diagnostics/intel_peer_dma_tables.c kernel/diagnostics/intel_bdw_rcs_seed.c kernel/diagnostics/intel_bdw_render.c $(BDW_COMMAND_IMAGE_SOURCES) kernel/diagnostics/intel_bdw_bcs_port.c kernel/diagnostics/intel_bdw_ggtt.c kernel/src/scanout_space.c kernel/src/scanout_transfer.c kernel/diagnostics/intel_bdw_boot_window.c kernel/diagnostics/intel_peer_pci_hold.c kernel/diagnostics/intel_peer_dma_control.c -ffunction-sections -Wl,--gc-sections -DSRVROS_AIR71_VCS1 -DSRVROS_AIR71_VCS1_RTC
build/tests/intel-gt-ring-check-adapter$(HOST_EXE) build/tests/intel-gt-entry-check-adapter$(HOST_EXE) build/tests/intel-gt-wake-check-rc6-idle-adapter$(HOST_EXE) build/tests/intel-gt-air71-scanout-adapter$(HOST_EXE) build/tests/intel-gt-scanout-adapter$(HOST_EXE): private GT_SLOT_TEST_SOURCES := $(INTEL_SCANOUT_SOURCES) kernel/diagnostics/intel_peer_dma_tables.c kernel/diagnostics/intel_bdw_rcs_seed.c kernel/diagnostics/intel_bdw_render.c $(BDW_COMMAND_IMAGE_SOURCES) kernel/diagnostics/intel_bdw_bcs_port.c kernel/diagnostics/intel_bdw_ggtt.c kernel/src/scanout_space.c kernel/src/scanout_transfer.c kernel/diagnostics/intel_bdw_boot_window.c kernel/diagnostics/intel_peer_pci_hold.c kernel/diagnostics/intel_peer_dma_control.c -ffunction-sections -Wl,--gc-sections -DSRVROS_AIR71_RC6_IDLE
build/tests/intel-gt-ring-check-adapter$(HOST_EXE) build/tests/intel-gt-entry-check-adapter$(HOST_EXE) build/tests/intel-gt-wake-check-vcs1-c3-adapter$(HOST_EXE) build/tests/intel-gt-air71-scanout-adapter$(HOST_EXE) build/tests/intel-gt-scanout-adapter$(HOST_EXE): private GT_SLOT_TEST_SOURCES := $(INTEL_SCANOUT_SOURCES) kernel/diagnostics/intel_peer_dma_tables.c kernel/diagnostics/intel_bdw_rcs_seed.c kernel/diagnostics/intel_bdw_render.c $(BDW_COMMAND_IMAGE_SOURCES) kernel/diagnostics/intel_bdw_bcs_port.c kernel/diagnostics/intel_bdw_ggtt.c kernel/src/scanout_space.c kernel/src/scanout_transfer.c kernel/diagnostics/intel_bdw_boot_window.c kernel/diagnostics/intel_peer_pci_hold.c kernel/diagnostics/intel_peer_dma_control.c -ffunction-sections -Wl,--gc-sections -DSRVROS_AIR71_VCS1 -DSRVROS_AIR71_JOINT_IDLE
build/tests/intel-gt-ring-check-adapter$(HOST_EXE) build/tests/intel-gt-entry-check-adapter$(HOST_EXE) build/tests/intel-gt-wake-check-vcs1-adapter$(HOST_EXE) build/tests/intel-gt-air71-scanout-adapter$(HOST_EXE) build/tests/intel-gt-scanout-adapter$(HOST_EXE): private GT_SLOT_TEST_SOURCES := $(INTEL_SCANOUT_SOURCES) kernel/diagnostics/intel_peer_dma_tables.c kernel/diagnostics/intel_bdw_rcs_seed.c kernel/diagnostics/intel_bdw_render.c $(BDW_COMMAND_IMAGE_SOURCES) kernel/diagnostics/intel_bdw_bcs_port.c kernel/diagnostics/intel_bdw_ggtt.c kernel/src/scanout_space.c kernel/src/scanout_transfer.c kernel/diagnostics/intel_bdw_boot_window.c kernel/diagnostics/intel_peer_pci_hold.c kernel/diagnostics/intel_peer_dma_control.c -ffunction-sections -Wl,--gc-sections -DSRVROS_AIR71_VCS1
build/tests/air72-home-rc6-adapter$(HOST_EXE) build/tests/air72-rc6-adapter$(HOST_EXE) build/tests/intel-gt-ring-check-adapter$(HOST_EXE) build/tests/intel-gt-entry-check-adapter$(HOST_EXE) build/tests/intel-gt-wake-check-adapter$(HOST_EXE) build/tests/intel-gt-air71-scanout-adapter$(HOST_EXE) build/tests/intel-gt-scanout-adapter$(HOST_EXE): private GT_SLOT_TEST_SOURCES := $(INTEL_SCANOUT_SOURCES) kernel/diagnostics/intel_peer_dma_tables.c kernel/diagnostics/intel_bdw_rcs_seed.c kernel/diagnostics/intel_bdw_render.c $(BDW_COMMAND_IMAGE_SOURCES) kernel/diagnostics/intel_bdw_bcs_port.c kernel/diagnostics/intel_bdw_ggtt.c kernel/src/scanout_space.c kernel/src/scanout_transfer.c kernel/diagnostics/intel_bdw_boot_window.c kernel/diagnostics/intel_peer_pci_hold.c kernel/diagnostics/intel_peer_dma_control.c -ffunction-sections -Wl,--gc-sections
build/tests/intel-gt-ring-check-adapter$(HOST_EXE) build/tests/intel-gt-entry-check-adapter$(HOST_EXE) build/tests/intel-gt-wake-check-vcs1-bcs-adapter$(HOST_EXE) build/tests/intel-gt-wake-check-vcs1-pch-adapter$(HOST_EXE) build/tests/intel-gt-wake-check-vcs1-c7s-adapter$(HOST_EXE) build/tests/intel-gt-wake-check-vcs1-depth-adapter$(HOST_EXE) build/tests/intel-gt-wake-check-vcs1-rtc-adapter$(HOST_EXE) build/tests/intel-gt-wake-check-rc6-idle-adapter$(HOST_EXE) build/tests/intel-gt-wake-check-vcs1-c3-adapter$(HOST_EXE) build/tests/intel-gt-wake-check-vcs1-adapter$(HOST_EXE) build/tests/intel-gt-wake-check-adapter$(HOST_EXE) build/tests/intel-gt-air71-scanout-adapter$(HOST_EXE) build/tests/intel-gt-scanout-adapter$(HOST_EXE): tools/intel_air_scanout_fixture.inc tools/intel_gt_scanout_model.inc $(INTEL_SCANOUT_SOURCES) kernel/diagnostics/intel_peer_dma_tables.c kernel/diagnostics/intel_bdw_rcs_seed.c kernel/diagnostics/intel_bdw_render.c kernel/diagnostics/intel_bdw_boot_window.c kernel/diagnostics/intel_peer_pci_hold.c kernel/diagnostics/intel_peer_dma_control.c tools/intel_air_pci_fixture.inc
.PHONY: test-air72-rc6
test-air72-rc6: build/tests/air72-rc6-adapter$(HOST_EXE) build/tests/air72-rc6-host$(HOST_EXE) build/tests/air72-home-rc6-adapter$(HOST_EXE)
	$(word 2,$^)
	$(PYTHON) -B tools/test_air72_rc6.py $<
	$(PYTHON) -B tools/test_air72_rc6.py $(word 3,$^) home
build/tests/air72-rc6-host$(HOST_EXE): tools/test_air72_rc6.c kernel/src/drivers/intel_air72_rc6.inc kernel/include/srvros/intel_gt_access.h
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -I kernel/include $< -o $@
.PHONY: test-intel-gt-scanout test-intel-gt-scanout-q35
.PHONY: test-intel-gt-air71-scanout
test-intel-gt-air71-scanout: build/tests/intel-gt-air71-scanout-adapter$(HOST_EXE)
	$(PYTHON) tools/test_intel_gt_air71_scanout.py $<
test-intel-gt-scanout: build/tests/intel-gt-scanout-adapter$(HOST_EXE)
	$(PYTHON) tools/test_intel_gt_scanout.py $<
build/intel-gt-scanout/initramfs.tar: tools/mk_exfat_image.py tools/audio_fixture.py tools/pack_runtime_elf.py
	@mkdir -p $(@D)/ram
	$(PYTHON) $< $(@D)/ram/srvros.exfat --capture-only
	tar --format=ustar --owner=0 --group=0 --numeric-owner --mtime=@0 -C $(@D)/ram -cf $@ ./srvros.exfat
test-intel-gt-scanout-q35: build/intel-gt-early/AIRBOOT.EFI build/intel-gt-scanout/srvros.elf build/intel-gt-scanout/initramfs.tar $(LIMINE_DIR)/BOOTX64.EFI
	$(PYTHON) tools/test_intel_gt_early_q35.py --scanout

build/intel-gt-early/main.o: kernel/src/main.c kernel/src/boot_system_init.inc kernel/src/drivers/intel_gt_early.inc $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(INTEL_GT_EARLY_FLAGS) -Wframe-larger-than=2048 -c $< -o $@
build/intel-gt-early/access.o: kernel/src/display_access.c $(ZIG) $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(INTEL_GT_EARLY_FLAGS) -c $< -o $@
build/intel-gt-early/probe.o: kernel/src/drivers/intel_display_probe.c $(wildcard kernel/src/drivers/*.inc) $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(INTEL_GT_EARLY_FLAGS) -Wframe-larger-than=2048 -c $< -o $@
build/intel-gt-early/boot.o: kernel/src/drivers/intel_gt_boot.c $(ZIG) $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(INTEL_GT_EARLY_FLAGS) -Wframe-larger-than=2048 -c $< -o $@
build/intel-gt-early/srvros.elf: build/intel-edp-peer-dma/intel_bdw_rcs_seed.o build/intel-edp-peer-dma/intel_bdw_render.o build/intel-gt-page/window.o build/intel-edp-peer-dma/intel_peer_dma_tables.o build/intel-edp-peer-dma/intel_peer_dma_control.o build/intel-edp-peer-dma/intel_peer_pci_hold.o build/intel-stolen/private_vm.o build/intel-stolen/bcs_flush.o build/intel-bcs-context/context.o build/intel-gt-flush/bcs-port.o build/intel-joint/page.o $(filter-out build/intel-gt-memory/main.o,$(INTEL_GT_MEMORY_HEAD)) build/intel-gt-early/main.o build/intel-gt-early/access.o build/intel-gt-early/probe.o $(INTEL_GT_MEMORY_OWNER) build/intel-gt-early/boot.o build/intel-gt-primary/range.o $(filter-out build/kernel/src/display_access.c.o,$(INTEL_GT_MEMORY_BASE)) kernel/linker.ld
	$(LD) $(LDFLAGS) $(filter %.o,$^) -o $@
build/tests/intel-gt-early-adapter$(HOST_EXE): private GT_DISPLAY_TEST_FLAGS := $(INTEL_GT_EARLY_FLAGS)
build/tests/intel-gt-early-adapter$(HOST_EXE): private GT_SLOT_TEST_SOURCES := kernel/diagnostics/intel_peer_dma_tables.c kernel/diagnostics/intel_bdw_rcs_seed.c kernel/diagnostics/intel_bdw_render.c $(BDW_COMMAND_IMAGE_SOURCES) kernel/diagnostics/intel_bdw_bcs_port.c kernel/diagnostics/intel_bdw_ggtt.c kernel/src/scanout_space.c kernel/src/scanout_transfer.c kernel/diagnostics/intel_bdw_boot_window.c kernel/diagnostics/intel_peer_pci_hold.c kernel/diagnostics/intel_peer_dma_control.c -ffunction-sections -Wl,--gc-sections
build/tests/intel-gt-early-adapter$(HOST_EXE): kernel/diagnostics/intel_peer_dma_tables.c kernel/diagnostics/intel_bdw_rcs_seed.c kernel/diagnostics/intel_bdw_render.c kernel/diagnostics/intel_bdw_boot_window.c kernel/diagnostics/intel_peer_pci_hold.c kernel/diagnostics/intel_peer_dma_control.c tools/intel_air_pci_fixture.inc
build/tests/intel-gt-early$(HOST_EXE): tools/test_intel_gt_early.c kernel/src/display_access.c kernel/src/intel_boot_claim.c kernel/src/drivers/intel_gt_boot.c kernel/src/drivers/intel_gt_early.inc $(KERNEL_HEADERS) | $(LIMINE_PROTOCOL_DIR)/.ready
	@mkdir -p $(@D)
	$(HOST_CC) $(INTEL_GT_EARLY_FLAGS) -DSRVROS_INTEL_DISPLAY_HOST_TEST -std=c11 -O2 -Wall -Wextra -Werror -I shared/include -I kernel/include -I $(LIMINE_PROTOCOL_DIR)/include $(filter %.c,$^) -o $@
build/tests/intel-gt-handoff$(HOST_EXE): tools/test_intel_gt_early.c kernel/src/display_access.c kernel/src/intel_boot_claim.c kernel/src/drivers/intel_gt_boot.c kernel/src/drivers/intel_gt_early.inc $(KERNEL_HEADERS) | $(LIMINE_PROTOCOL_DIR)/.ready
	@mkdir -p $(@D)
	$(HOST_CC) $(INTEL_GT_HANDOFF_FLAGS) -DSRVROS_INTEL_DISPLAY_HOST_TEST -std=c11 -O2 -Wall -Wextra -Werror -I shared/include -I kernel/include -I $(LIMINE_PROTOCOL_DIR)/include $(filter %.c,$^) -o $@
.PHONY: test-intel-gt-handoff
test-intel-gt-handoff: build/tests/intel-gt-handoff$(HOST_EXE)
	$(PYTHON) tools/test_intel_gt_early_q35.py --host-handoff $<
.PHONY: test-intel-gt-early test-intel-gt-early-q35
test-intel-gt-early: build/tests/intel-gt-early$(HOST_EXE) build/tests/intel-gt-early-adapter$(HOST_EXE) $(ZIG)
	$(ZIG) test -DSRVROS_INTEL_GT_EARLY -Ikernel/include boot/air-handoff/main.zig --test-filter 'early seed'
	$(PYTHON) tools/test_intel_gt_early_q35.py --host $<
	build/tests/intel-gt-early-adapter$(HOST_EXE) efi-import
	$(PYTHON) tools/test_intel_gt_seed_dma.py build/tests/intel-gt-early-adapter$(HOST_EXE)
test-intel-gt-early-q35: build/intel-gt-early/AIRBOOT.EFI build/intel-gt-early/srvros.elf build/initramfs.tar $(LIMINE_DIR)/BOOTX64.EFI
	$(PYTHON) tools/test_intel_gt_early_q35.py
.PHONY: test-intel-gt-seed
test-intel-gt-seed: build/tests/intel-gt-seed-adapter$(HOST_EXE)
	$(PYTHON) tools/test_intel_gt_seed_dma.py $<
test-core: test-intel-gt-seed
build/tests/intel-gt-page-adapter$(HOST_EXE) build/tests/intel-gt-primary-adapter$(HOST_EXE) build/tests/intel-gt-aux-adapter$(HOST_EXE) build/tests/intel-gt-flush-adapter$(HOST_EXE) build/tests/intel-gt-seed-adapter$(HOST_EXE) build/tests/intel-gt-early-adapter$(HOST_EXE) build/tests/intel-gt-air71-scanout-adapter$(HOST_EXE) build/tests/air72-home-rc6-adapter$(HOST_EXE) build/tests/air72-rc6-adapter$(HOST_EXE) build/tests/intel-gt-scanout-adapter$(HOST_EXE) build/tests/intel-gt-ring-check-adapter$(HOST_EXE) build/tests/intel-gt-entry-check-adapter$(HOST_EXE) build/tests/intel-gt-wake-check-vcs1-bcs-adapter$(HOST_EXE) build/tests/intel-gt-wake-check-vcs1-pch-adapter$(HOST_EXE) build/tests/intel-gt-wake-check-vcs1-c7s-adapter$(HOST_EXE) build/tests/intel-gt-wake-check-vcs1-depth-adapter$(HOST_EXE) build/tests/intel-gt-wake-check-vcs1-rtc-adapter$(HOST_EXE) build/tests/intel-gt-wake-check-rc6-idle-adapter$(HOST_EXE) build/tests/intel-gt-wake-check-vcs1-c3-adapter$(HOST_EXE) build/tests/intel-gt-wake-check-vcs1-adapter$(HOST_EXE) build/tests/intel-gt-wake-check-adapter$(HOST_EXE): tools/test_intel_gt_bootstrap_adapter.c tools/intel_air_scanout_fixture.inc tools/test_intel_gt_memory_model.inc kernel/src/drivers/intel_display_probe.c kernel/diagnostics/intel_vtd_drain.c kernel/diagnostics/intel_ggtt_invalidate.c $(wildcard tools/test_intel*adapter.c) tools/test_intel_display_probe.c $(wildcard kernel/src/drivers/*.inc) $(INTEL_RING_TRANSITION_HOST_SOURCES) kernel/diagnostics/intel_bdw_gt_bootstrap.c kernel/src/drivers/intel_pci_requester.c kernel/src/x86_cache.c $(PRIMARY_RANGE_HOST_SOURCES) $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(HOST_CC) $(GT_DISPLAY_TEST_FLAGS) -std=c11 -O2 -Wall -Wextra -Werror -I shared/include -I kernel/include -I $(LIMINE_PROTOCOL_DIR)/include $< $(GT_SLOT_TEST_SOURCES) kernel/diagnostics/intel_vtd_drain.c kernel/diagnostics/intel_ggtt_invalidate.c $(INTEL_RING_TRANSITION_HOST_SOURCES) kernel/diagnostics/intel_bdw_gt_bootstrap.c kernel/src/drivers/intel_pci_requester.c kernel/src/x86_cache.c $(PRIMARY_RANGE_HOST_SOURCES) -o $@
build/tests/intel-gt-page-adapter$(HOST_EXE): kernel/diagnostics/intel_bdw_rcs_seed.c kernel/diagnostics/intel_bdw_render.c kernel/diagnostics/intel_bdw_boot_window.c kernel/diagnostics/intel_peer_pci_hold.c kernel/diagnostics/intel_peer_dma_control.c tools/intel_air_pci_fixture.inc
build/tests/intel-gt-page-adapter$(HOST_EXE) build/tests/intel-gt-flush-adapter$(HOST_EXE) build/tests/intel-gt-seed-adapter$(HOST_EXE) build/tests/intel-gt-early-adapter$(HOST_EXE): $(BDW_COMMAND_IMAGE_SOURCES) kernel/diagnostics/intel_bdw_bcs_port.c kernel/diagnostics/intel_bdw_ggtt.c kernel/src/scanout_space.c kernel/src/scanout_transfer.c
build/tests/intel-gt-primary-boot$(HOST_EXE): tools/test_intel_gt_boot.c kernel/src/drivers/intel_gt_boot.c $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(HOST_CC) $(INTEL_GT_PRIMARY_FLAGS) -std=c11 -O2 -Wall -Wextra -Werror -I kernel/include $< kernel/src/drivers/intel_gt_boot.c -o $@
.PHONY: test-intel-gt-primary
test-intel-gt-primary: build/tests/intel-gt-primary-adapter$(HOST_EXE) build/tests/intel-gt-primary-boot$(HOST_EXE) build/tests/intel-gt-range-boot$(HOST_EXE)
	PYTHONPATH=tools $(PYTHON) -m unittest -v test_intel_gt_primary
test-core: test-intel-gt-primary

build/intel-gt-aux/probe.o: kernel/src/drivers/intel_display_probe.c $(wildcard kernel/src/drivers/*.inc) $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(INTEL_GT_AUX_FLAGS) -Wframe-larger-than=2048 -c $< -o $@
build/intel-gt-aux/boot.o: kernel/src/drivers/intel_gt_boot.c $(ZIG) $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(INTEL_GT_AUX_FLAGS) -Wframe-larger-than=2048 -c $< -o $@
build/intel-gt-aux/srvros.elf: $(INTEL_GT_MEMORY_HEAD) build/intel-gt-aux/probe.o $(INTEL_GT_MEMORY_OWNER) build/intel-gt-aux/boot.o build/intel-gt-primary/range.o $(INTEL_GT_MEMORY_BASE) kernel/linker.ld
	$(LD) $(LDFLAGS) $(filter %.o,$^) -o $@
build/tests/intel-gt-aux-boot$(HOST_EXE): tools/test_intel_gt_boot.c kernel/src/drivers/intel_gt_boot.c $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(HOST_CC) $(INTEL_GT_AUX_FLAGS) -std=c11 -O2 -Wall -Wextra -Werror -I kernel/include $< kernel/src/drivers/intel_gt_boot.c -o $@
.PHONY: test-intel-gt-aux
test-intel-gt-aux: build/tests/intel-gt-aux-adapter$(HOST_EXE) build/tests/intel-gt-aux-boot$(HOST_EXE) build/tests/intel-gt-primary-boot$(HOST_EXE)
	PYTHONPATH=tools $(PYTHON) -m unittest -v test_intel_gt_aux
test-core: test-intel-gt-aux

build/intel-gt-page/probe.o: kernel/src/drivers/intel_display_probe.c $(wildcard kernel/src/drivers/*.inc) $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(INTEL_GT_PAGE_FLAGS) -Wframe-larger-than=2048 -c $< -o $@
build/intel-gt-page/boot.o: kernel/src/drivers/intel_gt_boot.c $(ZIG) $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(INTEL_GT_PAGE_FLAGS) -Wframe-larger-than=2048 -c $< -o $@
build/intel-gt-page/window.o: kernel/diagnostics/intel_bdw_boot_window.c $(ZIG) $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(INTEL_GT_PAGE_FLAGS) -Wframe-larger-than=2048 -c $< -o $@
build/intel-gt-page/srvros.elf: build/intel-edp-peer-dma/intel_bdw_rcs_seed.o build/intel-edp-peer-dma/intel_bdw_render.o build/intel-gt-page/window.o build/intel-edp-peer-dma/intel_peer_dma_control.o build/intel-edp-peer-dma/intel_peer_pci_hold.o build/intel-stolen/private_vm.o build/intel-stolen/bcs_flush.o build/intel-bcs-context/context.o build/intel-gt-flush/bcs-port.o build/intel-joint/page.o $(INTEL_GT_MEMORY_HEAD) build/intel-gt-page/probe.o $(INTEL_GT_MEMORY_OWNER) build/intel-gt-page/boot.o build/intel-gt-primary/range.o $(INTEL_GT_MEMORY_BASE) kernel/linker.ld
	$(LD) $(LDFLAGS) $(filter %.o,$^) -o $@
build/intel-gt-flush/probe.o: kernel/src/drivers/intel_display_probe.c $(wildcard kernel/src/drivers/*.inc) $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(INTEL_GT_FLUSH_FLAGS) -Wframe-larger-than=2048 -c $< -o $@
build/intel-gt-flush/boot.o: kernel/src/drivers/intel_gt_boot.c $(ZIG) $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(INTEL_GT_FLUSH_FLAGS) -Wframe-larger-than=2048 -c $< -o $@
build/intel-gt-flush/bcs-port.o: kernel/diagnostics/intel_bdw_bcs_port.c $(ZIG) $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(INTEL_GT_FLUSH_FLAGS) -c $< -o $@
build/intel-gt-flush/srvros.elf: build/intel-stolen/private_vm.o build/intel-stolen/bcs_flush.o build/intel-bcs-context/context.o build/intel-gt-flush/bcs-port.o build/intel-joint/page.o $(INTEL_GT_MEMORY_HEAD) build/intel-gt-flush/probe.o $(INTEL_GT_MEMORY_OWNER) build/intel-gt-flush/boot.o build/intel-gt-primary/range.o $(INTEL_GT_MEMORY_BASE) kernel/linker.ld
	$(LD) $(LDFLAGS) $(filter %.o,$^) -o $@
build/tests/intel-gt-flush-boot$(HOST_EXE): tools/test_intel_gt_boot.c kernel/src/drivers/intel_gt_boot.c $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(HOST_CC) $(INTEL_GT_FLUSH_FLAGS) -std=c11 -O2 -Wall -Wextra -Werror -I kernel/include $< kernel/src/drivers/intel_gt_boot.c -o $@
.PHONY: test-intel-gt-page
build/tests/intel-bdw-rcs-seed$(HOST_EXE): tools/test_intel_bdw_rcs_seed.c kernel/src/scanout_space.c kernel/diagnostics/intel_bdw_rcs_seed.c kernel/diagnostics/intel_bdw_render.c kernel/diagnostics/intel_bdw_bcs_context.c kernel/diagnostics/intel_bdw_bcs_flush.c $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -UNDEBUG -Wall -Wextra -Werror -ffunction-sections -Wl,--gc-sections -I kernel/include -I shared/include $(filter %.c,$^) -o $@
.PHONY: test-intel-bdw-rcs-seed
test-intel-bdw-rcs-seed: build/tests/intel-bdw-rcs-seed$(HOST_EXE)
	build/tests/intel-bdw-rcs-seed$(HOST_EXE)

test-intel-gt-page: build/tests/intel-gt-page-adapter$(HOST_EXE) test-intel-bdw-rcs-seed
	PYTHONPATH=tools $(PYTHON) -m unittest -v test_intel_gt_page
test-core: test-intel-gt-page

.PHONY: test-intel-gt-flush
test-intel-gt-flush: build/tests/intel-gt-flush-adapter$(HOST_EXE) build/tests/intel-gt-flush-boot$(HOST_EXE) build/tests/intel-gt-aux-boot$(HOST_EXE)
	PYTHONPATH=tools $(PYTHON) -m unittest -v test_intel_gt_flush
test-core: test-intel-gt-flush

# Private CPU command arena bound to the same full-GT new epoch.
INTEL_GT_ARENA_FLAGS := $(INTEL_GT_MEMORY_FLAGS) -DSRVROS_INTEL_GT_ARENA
build/intel-gt-arena/main.o: kernel/src/main.c $(wildcard kernel/src/drivers/*.inc) $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(INTEL_GT_ARENA_FLAGS) -Wframe-larger-than=2048 -c $< -o $@
build/intel-gt-arena/probe.o: kernel/src/drivers/intel_display_probe.c $(wildcard kernel/src/drivers/*.inc) $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(INTEL_GT_ARENA_FLAGS) -Wframe-larger-than=2048 -c $< -o $@
build/intel-gt-arena/requests.o: kernel/src/limine_requests.c $(wildcard kernel/src/drivers/*.inc) $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(INTEL_GT_ARENA_FLAGS) -Wframe-larger-than=2048 -c $< -o $@
build/intel-gt-arena/bootstrap.o: kernel/diagnostics/intel_bdw_gt_bootstrap.c $(wildcard kernel/src/drivers/*.inc) $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(INTEL_GT_ARENA_FLAGS) -Wframe-larger-than=2048 -c $< -o $@
build/intel-gt-arena/joint.o: kernel/diagnostics/intel_hda_gpu.c $(wildcard kernel/src/drivers/*.inc) $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(INTEL_GT_ARENA_FLAGS) -Wframe-larger-than=2048 -c $< -o $@
build/intel-gt-arena/gt-access.o: kernel/src/drivers/intel_gt_access.c $(wildcard kernel/src/drivers/*.inc) $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(INTEL_GT_ARENA_FLAGS) -Wframe-larger-than=2048 -c $< -o $@
build/intel-gt-arena/hda-owner.o: kernel/src/drivers/intel_hda_owner.c $(wildcard kernel/src/drivers/*.inc) $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(INTEL_GT_ARENA_FLAGS) -Wframe-larger-than=2048 -c $< -o $@
build/intel-gt-arena/boot.o: kernel/src/drivers/intel_gt_boot.c $(wildcard kernel/src/drivers/*.inc) $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(INTEL_GT_ARENA_FLAGS) -Wframe-larger-than=2048 -c $< -o $@
build/intel-gt-arena/log-ring.o: kernel/src/bootlog.c $(wildcard kernel/src/drivers/*.inc) $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(INTEL_GT_ARENA_FLAGS) -Wframe-larger-than=2048 -c $< -o $@
build/intel-gt-arena/log-save.o: kernel/src/workspace_log.c $(wildcard kernel/src/drivers/*.inc) $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(INTEL_GT_ARENA_FLAGS) -Wframe-larger-than=36864 -c $< -o $@
INTEL_GT_ARENA_EXCLUDE := build/kernel/src/main.c.o build/kernel/src/bootlog.c.o build/kernel/src/workspace_log.c.o build/kernel/src/drivers/intel_gt_access.c.o build/kernel/src/drivers/intel_hda_owner.c.o build/kernel/src/drivers/intel_gt_boot.c.o
build/intel-gt-arena/vtd.o: kernel/diagnostics/intel_vtd_drain.c $(ZIG) $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(INTEL_GT_ARENA_FLAGS) -Wframe-larger-than=4096 -c $< -o $@
build/intel-gt-arena/ggtt.o: kernel/diagnostics/intel_ggtt_invalidate.c $(ZIG) $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(INTEL_GT_ARENA_FLAGS) -Wframe-larger-than=2048 -c $< -o $@
build/intel-gt-arena/srvros.elf: build/intel-gt-arena/arena.o build/intel-gt-arena/vtd.o build/intel-gt-arena/ggtt.o build/intel-gt-arena/main.o build/intel-gt-arena/probe.o build/intel-gt-arena/requests.o build/intel-gt-arena/bootstrap.o build/intel-gt-arena/joint.o build/intel-gt-arena/gt-access.o build/intel-gt-arena/hda-owner.o build/intel-gt-arena/boot.o build/intel-gt-arena/log-ring.o build/intel-gt-arena/log-save.o build/kernel/src/drivers/intel_pci_requester.c.o build/intel-ring-transition/transition.o $(filter-out $(INTEL_GT_ARENA_EXCLUDE),$(INTEL_WAKE_BASE)) kernel/linker.ld
	$(LD) $(LDFLAGS) $(filter %.o,$^) -o $@
build/tests/intel-gt-arena-adapter$(HOST_EXE): tools/test_intel_gt_bootstrap_adapter.c kernel/diagnostics/intel_command_memory.c kernel/src/scanout_memory.c kernel/src/scanout_publish.c kernel/src/scanout_space.c tools/test_intel_gt_memory_model.inc tools/test_intel_gt_arena_model.inc kernel/diagnostics/intel_vtd_drain.c kernel/diagnostics/intel_ggtt_invalidate.c $(wildcard tools/test_intel*adapter.c) tools/test_intel_display_probe.c $(wildcard kernel/src/drivers/*.inc) $(INTEL_RING_TRANSITION_HOST_SOURCES) kernel/diagnostics/intel_bdw_gt_bootstrap.c kernel/src/drivers/intel_pci_requester.c kernel/src/x86_cache.c $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(HOST_CC) $(INTEL_GT_ARENA_FLAGS) -std=c11 -O2 -Wall -Wextra -Werror -I shared/include -I kernel/include -I $(LIMINE_PROTOCOL_DIR)/include $< kernel/diagnostics/intel_command_memory.c kernel/src/scanout_memory.c kernel/src/scanout_publish.c kernel/src/scanout_space.c kernel/diagnostics/intel_vtd_drain.c kernel/diagnostics/intel_ggtt_invalidate.c $(INTEL_RING_TRANSITION_HOST_SOURCES) kernel/diagnostics/intel_bdw_gt_bootstrap.c kernel/src/drivers/intel_pci_requester.c kernel/src/x86_cache.c -o $@
build/tests/intel-gt-arena-boot$(HOST_EXE): tools/test_intel_gt_boot.c kernel/src/drivers/intel_gt_boot.c $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(HOST_CC) $(INTEL_GT_ARENA_FLAGS) -std=c11 -O2 -Wall -Wextra -Werror -I kernel/include $< kernel/src/drivers/intel_gt_boot.c -o $@
build/intel-gt-arena/arena.o: kernel/diagnostics/intel_command_memory.c $(ZIG) $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(INTEL_GT_ARENA_FLAGS) -Wframe-larger-than=2048 -c $< -o $@

# Private CPU context image: no implicit GPU mapping/submission authority.
BCS_CONTEXT_SOURCES := kernel/diagnostics/intel_bdw_bcs_context.c
build/tests/intel-bdw-bcs-context$(HOST_EXE): tools/test_intel_bdw_bcs_context.c $(BCS_CONTEXT_SOURCES) kernel/diagnostics/intel_bdw_bcs_flush.c $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -UNDEBUG -Wall -Wextra -Werror -I kernel/include $< $(BCS_CONTEXT_SOURCES) kernel/diagnostics/intel_bdw_bcs_flush.c -o $@
.PHONY: test-intel-bdw-bcs-context
test-intel-bdw-bcs-context: build/tests/intel-bdw-bcs-context$(HOST_EXE)
	PYTHONPATH=tools $(PYTHON) -m unittest -v test_intel_bdw_bcs_context
test-core: test-intel-bdw-bcs-context

# Isolated private CPU context materialization; prospective GPU addresses stay unmapped.
INTEL_BCS_CONTEXT_FLAGS := $(INTEL_GT_ARENA_FLAGS) -DSRVROS_INTEL_BCS_CONTEXT
build/intel-bcs-context/main.o: kernel/src/main.c $(wildcard kernel/src/drivers/*.inc) $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(INTEL_BCS_CONTEXT_FLAGS) -Wframe-larger-than=2048 -c $< -o $@
build/intel-bcs-context/probe.o: kernel/src/drivers/intel_display_probe.c $(wildcard kernel/src/drivers/*.inc) $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(INTEL_BCS_CONTEXT_FLAGS) -Wframe-larger-than=2048 -c $< -o $@
build/intel-bcs-context/requests.o: kernel/src/limine_requests.c $(wildcard kernel/src/drivers/*.inc) $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(INTEL_BCS_CONTEXT_FLAGS) -Wframe-larger-than=2048 -c $< -o $@
build/intel-bcs-context/bootstrap.o: kernel/diagnostics/intel_bdw_gt_bootstrap.c $(wildcard kernel/src/drivers/*.inc) $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(INTEL_BCS_CONTEXT_FLAGS) -Wframe-larger-than=2048 -c $< -o $@
build/intel-bcs-context/joint.o: kernel/diagnostics/intel_hda_gpu.c $(wildcard kernel/src/drivers/*.inc) $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(INTEL_BCS_CONTEXT_FLAGS) -Wframe-larger-than=2048 -c $< -o $@
build/intel-bcs-context/gt-access.o: kernel/src/drivers/intel_gt_access.c $(wildcard kernel/src/drivers/*.inc) $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(INTEL_BCS_CONTEXT_FLAGS) -Wframe-larger-than=2048 -c $< -o $@
build/intel-bcs-context/hda-owner.o: kernel/src/drivers/intel_hda_owner.c $(wildcard kernel/src/drivers/*.inc) $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(INTEL_BCS_CONTEXT_FLAGS) -Wframe-larger-than=2048 -c $< -o $@
build/intel-bcs-context/boot.o: kernel/src/drivers/intel_gt_boot.c $(wildcard kernel/src/drivers/*.inc) $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(INTEL_BCS_CONTEXT_FLAGS) -Wframe-larger-than=2048 -c $< -o $@
build/intel-bcs-context/log-ring.o: kernel/src/bootlog.c $(wildcard kernel/src/drivers/*.inc) $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(INTEL_BCS_CONTEXT_FLAGS) -Wframe-larger-than=2048 -c $< -o $@
build/intel-bcs-context/log-save.o: kernel/src/workspace_log.c $(wildcard kernel/src/drivers/*.inc) $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(INTEL_BCS_CONTEXT_FLAGS) -Wframe-larger-than=36864 -c $< -o $@
INTEL_BCS_CONTEXT_EXCLUDE := build/kernel/src/main.c.o build/kernel/src/bootlog.c.o build/kernel/src/workspace_log.c.o build/kernel/src/drivers/intel_gt_access.c.o build/kernel/src/drivers/intel_hda_owner.c.o build/kernel/src/drivers/intel_gt_boot.c.o
build/intel-bcs-context/vtd.o: kernel/diagnostics/intel_vtd_drain.c $(ZIG) $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(INTEL_BCS_CONTEXT_FLAGS) -Wframe-larger-than=4096 -c $< -o $@
build/intel-bcs-context/ggtt.o: kernel/diagnostics/intel_ggtt_invalidate.c $(ZIG) $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(INTEL_BCS_CONTEXT_FLAGS) -Wframe-larger-than=2048 -c $< -o $@
build/intel-bcs-context/srvros.elf: build/intel-bcs-context/context.o build/intel-bcs-context/arena.o build/intel-bcs-context/vtd.o build/intel-bcs-context/ggtt.o build/intel-bcs-context/main.o build/intel-bcs-context/probe.o build/intel-bcs-context/requests.o build/intel-bcs-context/bootstrap.o build/intel-bcs-context/joint.o build/intel-bcs-context/gt-access.o build/intel-bcs-context/hda-owner.o build/intel-bcs-context/boot.o build/intel-bcs-context/log-ring.o build/intel-bcs-context/log-save.o build/kernel/src/drivers/intel_pci_requester.c.o build/intel-ring-transition/transition.o $(filter-out $(INTEL_BCS_CONTEXT_EXCLUDE),$(INTEL_WAKE_BASE)) kernel/linker.ld
	$(LD) $(LDFLAGS) $(filter %.o,$^) -o $@
build/tests/intel-bcs-context-adapter$(HOST_EXE): tools/test_intel_gt_bootstrap_adapter.c kernel/diagnostics/intel_bdw_bcs_context.c kernel/diagnostics/intel_command_memory.c kernel/src/scanout_memory.c kernel/src/scanout_publish.c kernel/src/scanout_space.c tools/test_intel_gt_memory_model.inc tools/test_intel_gt_arena_model.inc kernel/diagnostics/intel_vtd_drain.c kernel/diagnostics/intel_ggtt_invalidate.c $(wildcard tools/test_intel*adapter.c) tools/test_intel_display_probe.c $(wildcard kernel/src/drivers/*.inc) $(INTEL_RING_TRANSITION_HOST_SOURCES) kernel/diagnostics/intel_bdw_gt_bootstrap.c kernel/src/drivers/intel_pci_requester.c kernel/src/x86_cache.c $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(HOST_CC) $(INTEL_BCS_CONTEXT_FLAGS) -std=c11 -O2 -Wall -Wextra -Werror -I shared/include -I kernel/include -I $(LIMINE_PROTOCOL_DIR)/include $< kernel/diagnostics/intel_bdw_bcs_context.c kernel/diagnostics/intel_command_memory.c kernel/src/scanout_memory.c kernel/src/scanout_publish.c kernel/src/scanout_space.c kernel/diagnostics/intel_vtd_drain.c kernel/diagnostics/intel_ggtt_invalidate.c $(INTEL_RING_TRANSITION_HOST_SOURCES) kernel/diagnostics/intel_bdw_gt_bootstrap.c kernel/src/drivers/intel_pci_requester.c kernel/src/x86_cache.c -o $@
build/tests/intel-bcs-context-boot$(HOST_EXE): tools/test_intel_gt_boot.c kernel/src/drivers/intel_gt_boot.c $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(HOST_CC) $(INTEL_BCS_CONTEXT_FLAGS) -std=c11 -O2 -Wall -Wextra -Werror -I kernel/include $< kernel/src/drivers/intel_gt_boot.c -o $@
build/intel-bcs-context/arena.o: kernel/diagnostics/intel_command_memory.c $(ZIG) $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(INTEL_BCS_CONTEXT_FLAGS) -Wframe-larger-than=2048 -c $< -o $@
build/intel-bcs-context/context.o: kernel/diagnostics/intel_bdw_bcs_context.c $(ZIG) $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(INTEL_BCS_CONTEXT_FLAGS) -Wframe-larger-than=2048 -c $< -o $@

STOLEN_ADAPTER_HOST_SOURCES := $(BDW_COMMAND_IMAGE_SOURCES) kernel/diagnostics/intel_bdw_ggtt.c kernel/src/scanout_space.c kernel/src/scanout_transfer.c kernel/src/scanout_memory.c kernel/diagnostics/intel_bdw_stolen_scanout.c kernel/src/x86_cache.c kernel/src/drivers/intel_reader_audit.c kernel/src/drivers/intel_pci_requester.c
build/tests/intel-stolen-probe$(HOST_EXE): tools/test_intel_stolen_probe.c kernel/src/drivers/intel_stolen_probe.c $(STOLEN_ADAPTER_HOST_SOURCES) $(KERNEL_HEADERS) $(LIMINE_PROTOCOL_DIR)/.ready
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -UNDEBUG -Wall -Wextra -Werror -ffunction-sections -I kernel/include -I $(LIMINE_PROTOCOL_DIR)/include $< $(STOLEN_ADAPTER_HOST_SOURCES) -Wl,--gc-sections -o $@
.PHONY: test-intel-stolen-probe
test-intel-stolen-probe: build/tests/intel-stolen-probe$(HOST_EXE)
	PYTHONPATH=tools $(PYTHON) -m unittest -v test_intel_stolen_probe
test-core: test-intel-stolen-probe

# Execute the real census recipe and boot-init dispatcher together.
build/tests/boot-stolen$(HOST_EXE): tools/test_boot_stolen.c tools/test_intel_stolen_probe.c kernel/src/boot_system_init.inc kernel/src/drivers/intel_stolen_probe.c $(STOLEN_ADAPTER_HOST_SOURCES) $(KERNEL_HEADERS) $(LIMINE_PROTOCOL_DIR)/.ready
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -UNDEBUG -Wall -Wextra -Werror -ffunction-sections -I shared/include -I kernel/include -I $(LIMINE_PROTOCOL_DIR)/include $< $(STOLEN_ADAPTER_HOST_SOURCES) -Wl,--gc-sections -o $@
.PHONY: test-boot-stolen
test-boot-stolen: build/tests/boot-stolen$(HOST_EXE)
	$<
test-core: test-boot-stolen

STOLEN_BORROW_HOST_SOURCES := kernel/diagnostics/intel_bdw_stolen_borrow.c kernel/diagnostics/intel_bdw_stolen_scanout.c kernel/src/scanout_memory.c kernel/src/scanout_publish.c kernel/src/scanout_space.c
build/tests/intel-bdw-stolen-borrow$(HOST_EXE): tools/test_intel_bdw_stolen_borrow.c kernel/src/display_access.c $(STOLEN_BORROW_HOST_SOURCES) $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -UNDEBUG -Wall -Wextra -Werror -I kernel/include $< $(STOLEN_BORROW_HOST_SOURCES) -o $@
.PHONY: test-intel-bdw-stolen-borrow
test-intel-bdw-stolen-borrow: build/tests/intel-bdw-stolen-borrow$(HOST_EXE)
	PYTHONPATH=tools $(PYTHON) -m unittest -v test_intel_bdw_stolen_borrow
test-core: test-intel-bdw-stolen-borrow

.PHONY: test-air-mailbox-split
test-air-mailbox-split: build/tests/air-mailbox-split$(HOST_EXE) build/tests/intel-peer-bar$(HOST_EXE)
	$<
	build/tests/intel-peer-bar$(HOST_EXE)
build/tests/air-mailbox-split$(HOST_EXE): tools/test_air_mailbox_split.c tools/test_vmm_alias_inventory.c tools/test_vmm_user_range.c kernel/src/memory/vmm.c $(wildcard kernel/src/memory/vmm*.inc) $(KERNEL_HEADERS)
	@mkdir -p $(dir $@)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -ffunction-sections -fdata-sections -I kernel/include -I $(LIMINE_PROTOCOL_DIR)/include $< -Wl,--gc-sections -o $@

build/tests/intel-peer-bar$(HOST_EXE): tools/test_intel_peer_bar.c kernel/src/drivers/intel_peer_bar.inc tools/test_vmm_alias_inventory.c tools/test_vmm_user_range.c kernel/src/memory/vmm.c $(wildcard kernel/src/memory/vmm*.inc) $(KERNEL_HEADERS)
	@mkdir -p $(dir $@)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -ffunction-sections -fdata-sections -I kernel/include -I $(LIMINE_PROTOCOL_DIR)/include $< -Wl,--gc-sections -o $@

.PHONY: test-vmm-physical-unmapped
test-core: test-vmm-physical-unmapped
test-vmm-physical-unmapped: build/tests/vmm-physical-unmapped$(HOST_EXE)
	PYTHONPATH=tools $(PYTHON) -m unittest -v test_vmm_physical_unmapped
build/tests/vmm-physical-unmapped$(HOST_EXE): tools/test_vmm_physical_unmapped.c tools/test_vmm_alias_inventory.c tools/test_vmm_user_range.c kernel/src/memory/vmm.c kernel/src/memory/vmm_alias_inventory.inc $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -ffunction-sections -fdata-sections -I kernel/include -I $(LIMINE_PROTOCOL_DIR)/include $< -Wl,--gc-sections -o $@

.PHONY: test-vmm-reserved-guard
test-core: test-vmm-reserved-guard
test-vmm-reserved-guard: build/tests/vmm-reserved-guard$(HOST_EXE)
	PYTHONPATH=tools $(PYTHON) -m unittest -v test_vmm_reserved_guard
build/tests/vmm-reserved-guard$(HOST_EXE): tools/test_vmm_reserved_guard.c tools/test_vmm_alias_inventory.c tools/test_vmm_user_range.c kernel/src/memory/vmm.c kernel/src/memory/vmm_alias_inventory.inc kernel/src/memory/vmm_reserved_guard.inc $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -ffunction-sections -fdata-sections -I kernel/include -I $(LIMINE_PROTOCOL_DIR)/include $< -Wl,--gc-sections -o $@

# These host fixtures include the actual VMM source; follow its private engine.
build/tests/vmm-user-range-host$(HOST_EXE) build/tests/vmm-prepare-host$(HOST_EXE) build/tests/vmm-diagnostic-range$(HOST_EXE) build/tests/vmm-kernel-alias$(HOST_EXE) build/tests/vmm-alias-inventory$(HOST_EXE) build/tests/vmm-physical-unmapped$(HOST_EXE): kernel/src/memory/vmm_reserved_guard.inc

BDW_BLITTER_SOURCES := kernel/src/drivers/intel_bdw_command_traffic.c kernel/diagnostics/intel_ggtt_invalidate.c kernel/src/drivers/intel_bdw_blitter.c $(BDW_COMMAND_IMAGE_SOURCES) kernel/diagnostics/intel_bdw_ggtt.c kernel/diagnostics/intel_bdw_tlb.c $(BCS_SUBMIT_HOST_SOURCES) kernel/src/scanout_publish.c kernel/src/scanout_space.c kernel/src/scanout_transfer.c kernel/src/display_access.c
build/tests/intel-bdw-blitter$(HOST_EXE): tools/test_intel_bdw_blitter.c $(BDW_BLITTER_SOURCES) $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -UNDEBUG -Wall -Wextra -Werror -DSRVROS_BCS_SUBMIT_HOST_TEST -Ikernel/include $< $(BDW_BLITTER_SOURCES) -o $@
.PHONY: test-intel-bdw-blitter
test-intel-bdw-blitter: build/tests/intel-bdw-blitter$(HOST_EXE)
	$<
	$< boot-command-image
	$< boot-command-rollback
	$< boot-command-stale-install
	$< boot-command-stale-rollback
	$< boot-command-lost-marker
	$< warm-lost-completion
	$< cold-init-fault
	$< cold-rollback-fault
	$< premature-marker
	$< premature-cursor
	$< premature-payload
	$< completion-device-lease
	$< completion-widi-lease
	$< completion-marker-changed
	$< completion-cursor-changed
	$< completion-widi-go
	$< completion-widi-reset
	$< completion-payload-changed
	$< stale-seventh
	$< swapped-translations
	$< unposted-invalidate
	$< stale-restore
	$< missing-engine-ack
	$< early-l3
	$< missing-l3
	$< widi-escapes
	$< changed-traffic-epoch
	$< moving-scanout
	$< missing-rollback-ack
	$< air-reset-reasons
	$< partial-gam-go
	$< unowned-widi-clock
	$< wireless-audio-reopens
	$< uncertain-release
	$< peer-missing
	$< peer-open
	$< peer-rollback
	$< peer-during-submit
	$< writer-alias
	$< writer-return
	$< device-lease-before-trigger
	$< widi-lease-before-trigger
	$< widi-cached
	$< widi-invalidate-race
	$< widi-cached-rollback
	$< flush-before-engine-go
	$< flush-before-engine-reply
	$< widi-go-reopens
	$< widi-go-before-trigger
	$< widi-go-during-rollback
	$< widi-go-at-reclose
	$< widi-go-in-drain-packet
	$< widi-prepare-at-execution
	$< widi-reset-before-trigger
	$< widi-reset-during-rollback
	$< widi-provider-refused
	$< widi-lease-no-ack
	$< widi-lease-during-install
test-core: test-intel-bdw-blitter

BDW_BLITTER_GUEST := build/tests/blitter-guest
BDW_BLITTER_GUEST_OBJECTS := $(addprefix $(BDW_BLITTER_GUEST)/,$(patsubst %.c,%.o,tools/test_intel_bdw_blitter.c $(BDW_BLITTER_SOURCES)))
$(BDW_BLITTER_GUEST)/%.o: %.c $(KERNEL_HEADERS) $(USER_SYSROOT_HEADERS) $(ZIG)
	@mkdir -p $(dir $@)
	$(CC) $(USER_CFLAGS) -UNDEBUG -DSRVROS_BCS_SUBMIT_HOST_TEST -Ikernel/include -c $< -o $@
$(SCANOUT_GUEST_DIR)/blitter: $(BDW_BLITTER_GUEST_OBJECTS) $(USER_CRT0_OBJ) $(USER_LIB_A) userspace/app.ld
	@mkdir -p $(@D)
	$(LD) $(USER_APP_LDFLAGS) $(USER_CRT0_OBJ) $(BDW_BLITTER_GUEST_OBJECTS) $(USER_LIB_A) -o $@
.PHONY: smoke-intel-bdw-blitter
smoke-intel-bdw-blitter: $(SCANOUT_GUEST_DIR)/blitter $(KERNEL) $(USER_INIT) $(LIMINE_DIR)/.ready
	$(PYTHON) tools/scanout_owned_page_smoke.py --qemu $(QEMU) --blitter

# The Air flush profile observes the firmware producer before Limine takes over.
$(LIMINE_DIR)/BOOTX64.EFI: | $(LIMINE_DIR)/.ready
	@test -f $@

AIR_EFI_PEER_SOURCES := boot/air-handoff/peer_root.zig boot/air-handoff/peer_audit.zig kernel/include/srvros/air_efi_peer.h kernel/include/srvros/intel_dma_observe.h kernel/include/srvros/intel_gt_access.h
build/intel-gt-air71/AIRBOOT.EFI: boot/air-handoff/main.zig $(AIR_EFI_PEER_SOURCES) kernel/include/srvros/air_gpu_boot.h $(ZIG)
	@mkdir -p $(@D)
	$(ZIG) build-exe -target x86_64-uefi -O ReleaseSmall -DSRVROS_INTEL_GT_EARLY -DSRVROS_AIR71_OBSERVER=1 -Ikernel/include -Mroot=$< -femit-bin=$@
build/intel-gt-early/AIRBOOT.EFI: boot/air-handoff/main.zig $(AIR_EFI_PEER_SOURCES) kernel/include/srvros/air_gpu_boot.h $(ZIG)
	@mkdir -p $(@D)
	$(ZIG) build-exe -target x86_64-uefi -O ReleaseSmall -DSRVROS_INTEL_GT_EARLY -Ikernel/include -Mroot=$< -femit-bin=$@
build/intel-gt-flush/AIRBOOT.EFI: boot/air-handoff/main.zig $(AIR_EFI_PEER_SOURCES) kernel/include/srvros/air_gpu_boot.h $(ZIG)
	@mkdir -p $(@D)
	$(ZIG) build-exe -target x86_64-uefi -O ReleaseSmall -Ikernel/include -Mroot=$< -femit-bin=$@

# Q35-only transport fixture. Never packaged in a native release.
build/tests/air-efi-vector.efi: tools/fixtures/air-efi/vector.zig boot/air-handoff/main.zig $(AIR_EFI_PEER_SOURCES) kernel/include/srvros/air_gpu_boot.h $(ZIG)
	@mkdir -p $(@D)
	$(ZIG) build-exe -target x86_64-uefi -O ReleaseSmall --dep handoff -Mroot=$< -Ikernel/include -Mhandoff=boot/air-handoff/main.zig -femit-bin=$@

AIR_LOADER_IOMMU_TEST := build/tests/air-loader-iommu
AIR_EFI_PEER_TABLES := build/tests/air-peer-tables.obj
$(AIR_EFI_PEER_TABLES): kernel/diagnostics/intel_peer_dma_tables.c kernel/include/srvros/intel_peer_dma_tables.h kernel/include/srvros/intel_bdw_render.h kernel/include/srvros/intel_dma_observe.h kernel/include/srvros/air_gpu_boot.h $(ZIG)
	@mkdir -p $(@D)
	$(CC) -target x86_64-windows-gnu -ffreestanding -fno-stack-protector -O2 -Werror -I kernel/include -c $< -o $@
$(AIR_LOADER_IOMMU_TEST)/preloader.efi: tools/fixtures/air-efi/iommu_loader.zig $(AIR_EFI_PEER_SOURCES) $(AIR_EFI_PEER_TABLES) $(ZIG)
	@mkdir -p $(@D)
	$(ZIG) build-exe -target x86_64-uefi -O ReleaseSmall $(AIR_EFI_PEER_TABLES) --dep peer_root -Mroot=$< -I kernel/include -Mpeer_root=boot/air-handoff/peer_root.zig -femit-bin=$@
build/intel-air-peer-preflight/AIRPEER.EFI: boot/air-handoff/peer_preflight.zig boot/air-handoff/main.zig $(AIR_EFI_PEER_SOURCES) $(AIR_EFI_PEER_TABLES) $(ZIG)
	@mkdir -p $(@D)
	$(ZIG) build-exe -target x86_64-uefi -O ReleaseSmall $(AIR_EFI_PEER_TABLES) -I kernel/include -Mroot=$< -femit-bin=$@
$(AIR_LOADER_IOMMU_TEST)/keep.elf: AIR_IOMMU_TEST_FLAG := -DSRVROS_AIR_KEEP_BOOT_IOMMU
$(AIR_LOADER_IOMMU_TEST)/peer.o: kernel/diagnostics/air_efi_peer.c kernel/include/srvros/air_efi_peer.h kernel/include/srvros/intel_dma_observe.h $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready
	@mkdir -p $(@D)
	$(CC) $(filter-out -MMD -MP,$(CFLAGS)) -c $< -o $@
$(AIR_LOADER_IOMMU_TEST)/keep.elf $(AIR_LOADER_IOMMU_TEST)/default.elf: tools/fixtures/air-efi/iommu_kernel.c kernel/include/srvros/air_efi_peer.h kernel/src/limine_requests.c kernel/linker.ld $(AIR_LOADER_IOMMU_TEST)/peer.o $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready
	@mkdir -p $(@D)
	$(CC) $(filter-out -MMD -MP,$(CFLAGS)) $(AIR_IOMMU_TEST_FLAG) -c $< -o $@.o
	$(CC) $(filter-out -MMD -MP,$(CFLAGS)) $(AIR_IOMMU_TEST_FLAG) -c kernel/src/limine_requests.c -o $@.requests.o
	$(LD) $(LDFLAGS) $@.o $@.requests.o $(AIR_LOADER_IOMMU_TEST)/peer.o -o $@
.PHONY: smoke-air-loader-iommu
smoke-air-loader-iommu: $(AIR_LOADER_IOMMU_TEST)/preloader.efi $(AIR_LOADER_IOMMU_TEST)/keep.elf $(AIR_LOADER_IOMMU_TEST)/default.elf $(LIMINE_DIR)/BOOTX64.EFI build/intel-air-peer-preflight/AIRPEER.EFI build/tests/intel-peer-dma-control$(HOST_EXE)
	$(PYTHON) tools/air_loader_iommu_smoke.py --qemu $(QEMU) $(AIR_LOADER_IOMMU_TEST) $(LIMINE_DIR)/BOOTX64.EFI build/intel-air-peer-preflight/AIRPEER.EFI build/tests/intel-peer-dma-control$(HOST_EXE)

# Standalone reset experiment. Deliberately outside image, USB and install targets.
RESET_DIR := build/reset-owner
RESET_FLAGS := -O2 -Wall -Wextra -Werror -ffreestanding -fno-stack-protector -fno-pie -m64 -mno-red-zone -mgeneral-regs-only -mcmodel=large -I kernel/include
$(RESET_DIR)/air72-entry.o: boot/reset-owner/entry.S
	@mkdir -p $(@D)
	$(HOST_CC) -m64 -c $< -o $@
$(RESET_DIR)/entry.o: boot/reset-owner/entry.S
	@mkdir -p $(@D)
	$(HOST_CC) -m64 -DSRVROS_RESET_Q35 -c $< -o $@
$(RESET_DIR)/memory.o: boot/reset-owner/q35.S
	@mkdir -p $(@D)
	$(HOST_CC) -m64 -c $< -o $@
$(RESET_DIR)/display.o: kernel/diagnostics/reset_display.c kernel/include/srvros/display_access.h
	@mkdir -p $(@D)
	$(HOST_CC) $(RESET_FLAGS) -c $< -o $@
$(RESET_DIR)/access.o: kernel/src/display_access.c kernel/include/srvros/display_access.h
	@mkdir -p $(@D)
	$(HOST_CC) $(RESET_FLAGS) -c $< -o $@
$(RESET_DIR)/owner.bin: $(addprefix $(RESET_DIR)/,entry.o memory.o display.o access.o) boot/reset-owner/q35.ld
	ld -m elf_x86_64 -z noexecstack -T boot/reset-owner/q35.ld $(filter %.o,$^) -o $(@D)/owner.elf
	objcopy -O binary $(@D)/owner.elf $@
.PHONY: test-reset-owner
test-reset-owner: $(RESET_DIR)/air72-entry.o $(RESET_DIR)/owner.bin
	$(PYTHON) tools/test_reset_owner.py $(RESET_DIR)

# Also support locally unpacked Python and native Unicorn packages.
RESET_EMULATOR := $(abspath $(RESET_DIR)/emulator/usr/lib)
ifneq ($(wildcard $(RESET_EMULATOR)/python3/dist-packages/unicorn),)
test-air-premem test-air72-stages: export PYTHONPATH := $(RESET_EMULATOR)/python3/dist-packages:$(PYTHONPATH)
test-air-premem test-air72-stages: export LD_LIBRARY_PATH := $(RESET_EMULATOR)/x86_64-linux-gnu:$(LD_LIBRARY_PATH)
endif
.PHONY: test-air-premem
test-air-premem: $(RESET_DIR)/air72-entry.o
	$(PYTHON) tools/test_air_premem.py $<

# Opt-in, isolated Air board diagnostics. Never part of a desktop or installation image.
.PHONY: air72-stages test-air72-stages
air72-stages:
	$(PYTHON) tools/build_air72.py --fetch
test-air72-stages: air72-stages
	$(PYTHON) tools/test_air72_stages.py build/air72/port
	$(PYTHON) tools/test_air72_mrc.py build/air72/port

.PHONY: test-air72-recovery test-air72-rehearsal
test-air72-recovery:
	$(PYTHON) tools/test_air72_recovery.py
AIR72_FLASHROM ?= $(if $(wildcard build/air72/flashrom/usr/sbin/flashrom),$(abspath build/air72/flashrom/usr/sbin/flashrom),flashrom)
test-air72-rehearsal: test-air72-recovery
	$(PYTHON) tools/test_air72_recovery.py --dummy "$(AIR72_FLASHROM)"

test-air72-bcm4360: build/tests/air72-bcm4360$(HOST_EXE) build/tests/air72-bcm4360-boot$(HOST_EXE) build/tests/air72-desktop-boot$(HOST_EXE) build/tests/air72-bcm4360-prompt$(HOST_EXE) build/tests/air72-park-boot$(HOST_EXE) build/tests/air72-idle-boot$(HOST_EXE) build/tests/air72-rc6-boot$(HOST_EXE)
	$(word 4,$^)
	$(PYTHON) tools/test_air_bcm4360_boot.py $(word 2,$^) $(word 3,$^) $(word 5,$^) $(word 6,$^) $(word 7,$^)
	@set -e; for t in air61-focus-retry air61-focus-absent air61attach air61prepare air61tx air61-rxscan air61-rxscantx air61-rxscan-stale air61-rxscan-sticky air61-rxscan-fatal air61-rxscan-late air61-rxscan-startup air61-rxscanfocustx air61-rxscanfocustxwrong air61-rxscanfocustxcancel air61-rxscanfocustxprobe air61-rxscanfocustxprobeaddr air61-rxscanfocustxprobestall air61-rxscanfocustxprobelink air61-rxscanfocustxprobelinkvendorwide air61-rxscanfocustxprobelinkreject air61-rxscanfocustxprobelinkleave air61-rxscanfocustxprobelinkvendorwideparkproof air61-rxscanfocustxprobelinkvendorwideparkproofpairbar air61-rxscanfocustxprobelinkvendorwideparkproofpairbarleaseclientwide air61-rxscanfocustxprobelinkvendorwideparkproofpairbarleaseclientmanual air61-rxscanfocustxprobelinkvendorwideparkproofpairbarleaseclientcrash air61-rxscanfocustxprobelinkvendorwideparkproofpairbarleaseclientstart air61both air61wrong air61live air61sub ok profile board homecatalog homepassword profilestore homeprofiles homebeaconloss homeexpiry homeendurance homeempty homeabsent cycle busy partial silicon failure master overflow leak wrong pending restore legacy truncated oldcore stale unlisted unaligned capability attach blocked upfail downpending duplicate length address repeat outside high mismatch changed delay deadline poll noirq spin batch split forged eot extension drift corrupt moved partialptr otherqueue txqueue missing stalequeue airbase rxok rxreader rxbusy rxforeign rxringdirect rxringretry rxringalias rxringreceive rxringshort rxringdirty rxringfreed rxother rxactive rxpartial rxholes rxholewrite rxholeshort rxholeextra rxholedrift rxholepci rxcorrupt rxdenied rxquiet rxmacoff rxpromisc rxmacdrift rxstale rxrewind rxlength rxlatebad rxpad rxburst rxwrap rxwrapcross rxwraplarge rxwrapstall rxwrapqueue rxwraplow rxwraphigh rxwrapadvance rxwrapstale rxwraphalf rxwrapsecond rxwrapdrift rxwrapdesc rxwrapmac rxwrapfilter rxwrapmixed rxwrapinherited rxwrapnoend rxwrapwrong rxwrapearly rxwrapalias rxwraprewind rxscan joinwire rxscanfocus rxscanfocusecho rxscanfocusconflict rxscanfocusmac rxscanfocusname rxscanfocusstale rxscanfocuschannel rxscanfocusopen rxscanfocuszero rxscanfocussame rxscanfocusauth rxscanfocusunsupported rxscanfocusbad rxscanfocusempty rxscanfocusabort rxscanfocusdirty rxscanfocustx rxscanfocustxlate rxscanfocustxfail rxscanfocustxwrong rxscanfocustxlength rxscanfocustxaddr rxscanfocustxflags rxscanfocustxrepeat rxscanfocustxdenied rxscanfocustxdrop rxscanfocustxpeer rxscanfocustxwatch rxscanfocustxcancel rxscanfocustxaway rxscanfocustxreturn rxscanfocustxprobe rxscanfocustxprobepad rxscanfocustxprobesilent rxscanfocustxprobefcs rxscanfocustxprobeaddr rxscanfocustxprobersn rxscanfocustxprobessid rxscanfocustxprobeie rxscanfocustxprobebad rxscanfocustxprobechannel rxscanfocustxprobechanged rxscanfocustxprobestall rxscanfocustxprobefault rxscanfocustxprobejump rxscanfocustxprobelink rxscanfocustxprobelinkleave rxscanfocustxprobelinkvendorwideparkleave rxscanfocustxprobelinkvendorwideparkproof rxscanfocustxprobelinkvendorwideparkproofshared rxscanfocustxprobelinkvendorwideparkproofplain rxscanfocustxprobelinkvendorwideparkproofmic rxscanfocustxprobelinkvendorwideparkproofbadkey rxscanfocustxprobelinkvendorwideparkproofreplay rxscanfocustxprobelinkvendorwideparkproofwrongpeer rxscanfocustxprobelinkvendorwideparkprooftimeout rxscanfocustxprobelinkvendorwideparkproofpeer rxscanfocustxprobelinkvendorwideparkproofdata rxscanfocustxprobelinkvendorwideparkproofqos rxscanfocustxprobelinkvendorwideparkproofpayload rxscanfocustxprobelinkvendorwideparkproofds rxscanfocustxprobelinkvendorwideparkproofchannel rxscanfocustxprobelinkvendorwideparkproofpair rxscanfocustxprobelinkvendorwideparkproofpairshared rxscanfocustxprobelinkvendorwideparkproofpairreverse rxscanfocustxprobelinkvendorwideparkproofpairlate rxscanfocustxprobelinkvendorwideparkproofpairalone rxscanfocustxprobelinkvendorwideparkproofpairaction rxscanfocustxprobelinkvendorwideparkproofpairtoken rxscanfocustxprobelinkvendorwideparkproofpairpeer rxscanfocustxprobelinkvendorwideparkproofpairfragment rxscanfocustxprobelinkvendorwideparkproofpairpolicy rxscanfocustxprobelinkvendorwideparkproofpairwindow rxscanfocustxprobelinkvendorwideparkproofpairtid rxscanfocustxprobelinkvendorwideparkproofpairpayload rxscanfocustxprobelinkvendorwideparkproofpairchannel rxscanfocustxprobelinkvendorwideparkproofpairbachannel rxscanfocustxprobelinkvendorwideparkproofpairrevise rxscanfocustxprobelinkvendorwideparkproofpairdescriptor rxscanfocustxprobelinkvendorwideparkproofpairthird rxscanfocustxprobelinkvendorwideparkproofpairbar rxscanfocustxprobelinkvendorwideparkproofpairbarsame rxscanfocustxprobelinkvendorwideparkproofpairbarwrap rxscanfocustxprobelinkvendorwideparkproofpairbartoken rxscanfocustxprobelinkvendorwideparkproofpairbarstatus rxscanfocustxprobelinkvendorwideparkproofpairbarpolicy rxscanfocustxprobelinkvendorwideparkproofpairbartid rxscanfocustxprobelinkvendorwideparkproofpairbarwindow rxscanfocustxprobelinkvendorwideparkproofpairbarother rxscanfocustxprobelinkvendorwideparkproofpairbarcrc rxscanfocustxprobelinkvendorwideparkproofpairbarframe rxscanfocustxprobelinkvendorwideparkproofpairbarpeer rxscanfocustxprobelinkvendorwideparkproofpairbaraddr rxscanfocustxprobelinkvendorwideparkproofpairbarcontrol rxscanfocustxprobelinkvendorwideparkproofpairbartraffic rxscanfocustxprobelinkvendorwideparkproofpairbarfragment rxscanfocustxprobelinkvendorwideparkproofpairbaradvance rxscanfocustxprobelinkvendorwideparkproofpairbarchannel rxscanfocustxprobelinkvendorwideparkproofpairbarchange rxscanfocustxprobelinkvendorwideparkproofpairbarrepeat rxscanfocustxprobelinkvendorwideparkproofpairbarrsne rxscanfocustxprobelinkvendorwideparkproofpairbarrsneshort rxscanfocustxprobelinkvendorwideparkproofpairbarrsnelong rxscanfocustxprobelinkvendorwideparkproofpairbarwire rxscanfocustxprobelinkvendorwideparkproofpairbarwireplain rxscanfocustxprobelinkvendorwideparkproofpairbarwireboth rxscanfocustxprobelinkvendorwideparkproofpairbarwirepeer rxscanfocustxprobelinkvendorwideparkproofpairbarwireds rxscanfocustxprobelinkvendorwideparkproofpairbarwirefragment rxscanfocustxprobelinkvendorwideparkproofpairbarwireamsdu rxscanfocustxprobelinkvendorwideparkproofpairbarwirecrc rxscanfocustxprobelinkvendorwideparkproofpairbarwiremic rxscanfocustxprobelinkvendorwideparkproofpairbarwireconflict rxscanfocustxprobelinkvendorwideparkproofpairbarwireexit rxscanfocustxprobelinkvendorwideparkproofpairbarlease rxscanfocustxprobelinkvendorwideparkproofpairbarleasegateway rxscanfocustxprobelinkvendorwideparkproofpairbarleasemax rxscanfocustxprobelinkvendorwideparkproofpairbarleasehttpmic rxscanfocustxprobelinkvendorwideparkproofpairbarleasehttppeer rxscanfocustxprobelinkvendorwideparkproofpairbarleasehttpstall rxscanfocustxprobelinkvendorwideparkproofpairbarleasehttpbad rxscanfocustxprobelinkvendorwideparkproofpairbarleasehttprelease rxscanfocustxprobelinkvendorwideparkproofpairbarleaseworkerspawn rxscanfocustxprobelinkvendorwideparkproofpairbarleaseworkersame rxscanfocustxprobelinkvendorwideparkproofpairbarleaseworkerstarve rxscanfocustxprobelinkvendorwideparkproofpairbarleasehomeexit rxscanfocustxprobelinkvendorwideparkproofpairbarleaseseriesexpired rxscanfocustxprobelinkvendorwideparkproofpairbarleaseseriesport rxscanfocustxprobelinkvendorwideparkproofpairbarleaseclient rxscanfocustxprobelinkvendorwideparkproofpairbarleaseclientwide rxscanfocustxprobelinkvendorwideparkproofpairbarleaseclientnonce rxscanfocustxprobelinkvendorwideparkproofpairbarleaseclientparkexit rxscanfocustxprobelinkvendorwideparkproofpairbarleaseclientparkpool rxscanfocustxprobelinkvendorwideparkproofpairbarleaseclientnooffer rxscanfocustxprobelinkvendorwideparkproofpairbarleaseclientnoack rxscanfocustxprobelinkvendorwideparkproofpairbarleaseclientmanual rxscanfocustxprobelinkvendorwideparkproofpairbarleaseclientlate rxscanfocustxprobelinkvendorwideparkproofpairbarleaseclientretry rxscanfocustxprobelinkvendorwideparkproofpairbarleaseclientreject rxscanfocustxprobelinkvendorwideparkproofpairbarleaseclientlost rxscanfocustxprobelinkvendorwideparkproofpairbarleaseclientchanged rxscanfocustxprobelinkvendorwideparkproofpairbarleaseclientpool rxscanfocustxprobelinkvendorwideparkproofpairbarleaseclientcrash rxscanfocustxprobelinkvendorwideparkproofpairbarleaseownerspawn rxscanfocustxprobelinkvendorwideparkproofpairbarleaseownerid rxscanfocustxprobelinkvendorwideparkproofpairbarleaseowneropen rxscanfocustxprobelinkvendorwideparkproofpairbarleaseclientsyncbad rxscanfocustxprobelinkvendorwideparkproofpairbarleaseclientchainbad rxscanfocustxprobelinkvendorwideparkproofpairbarleaseclientempty rxscanfocustxprobelinkvendorwideparkproofpairbarleaseclientdns rxscanfocustxprobelinkvendorwideparkproofpairbarleaseclientstart rxscanfocustxprobelinkvendorwideparkproofpairbarleaserejoin rxscanfocustxprobelinkvendorwideparkproofpairbarleaserejoinpool rxscanfocustxprobelinkvendorwideparkproofpairbarleaserejointag rxscanfocustxprobelinkvendorwideparkproofpairbarleaserejoinalias rxscanfocustxprobelinkvendorwideparkproofpairbarleaserejoinmic rxscanfocustxprobelinkvendorwideparkproofpairbarleaserejoinup rxscanfocustxprobelinkvendorwideparkproofpairbarleaserejoinsamenonce rxscanfocustxprobelinkvendorwideparkproofpairbarleaserejoinexit rxscanfocustxprobelinkvendorwideparkproofpairbarleaseseriesbad rxscanfocustxprobelinkvendorwideparkproofpairbarleaseseriesstall rxscanfocustxprobelinkvendorwideparkproofpairbarleasescanexit rxscanfocustxprobelinkvendorwideparkproofpairbarleasedmaearly rxscanfocustxprobelinkvendorwideparkproofpairbarleasedmaroot rxscanfocustxprobelinkvendorwideparkproofpairbarleasedmatag rxscanfocustxprobelinkvendorwideparkproofpairbarleasedmapat rxscanfocustxprobelinkvendorwideparkproofpairbarleasedmapool rxscanfocustxprobelinkvendorwideparkproofpairbarleasedmaram rxscanfocustxprobelinkvendorwideparkproofpairbarleasedmaregs rxscanfocustxprobelinkvendorwideparkproofpairbarleaserefill rxscanfocustxprobelinkvendorwideparkproofpairbarleaserefilllow rxscanfocustxprobelinkvendorwideparkproofpairbarleaserefillworker rxscanfocustxprobelinkvendorwideparkproofpairbarleaserefilladvance rxscanfocustxprobelinkvendorwideparkproofpairbarleaserefillstale rxscanfocustxprobelinkvendorwideparkproofpairbarleaserefillhigh rxscanfocustxprobelinkvendorwideparkproofpairbarleaserefillmixed rxscanfocustxprobelinkvendorwideparkproofpairbarleaserefilldesc rxscanfocustxprobelinkvendorwideparkproofpairbarleaserefillreader rxscanfocustxprobelinkvendorwideparkproofpairbarleaserxba rxscanfocustxprobelinkvendorwideparkproofpairbarleaserxbaaction rxscanfocustxprobelinkvendorwideparkproofpairbarleaserxbaearly rxscanfocustxprobelinkvendorwideparkproofpairbarleaserxbaburst rxscanfocustxprobelinkvendorwideparkproofpairbarleaserxba1 rxscanfocustxprobelinkvendorwideparkproofpairbarleaserxba4 rxscanfocustxprobelinkvendorwideparkproofpairbarleaserxba7 rxscanfocustxprobelinkvendorwideparkproofpairbarleaserxbaqueue rxscanfocustxprobelinkvendorwideparkproofpairbarleaserxbatoken rxscanfocustxprobelinkvendorwideparkproofpairbarleaserxbatid rxscanfocustxprobelinkvendorwideparkproofpairbarleaserxbapeer rxscanfocustxprobelinkvendorwideparkproofpairbarleaserxbastatus rxscanfocustxprobelinkvendorwideparkproofpairbarleaserxbawindow rxscanfocustxprobelinkvendorwideparkproofpairbarleaserxbachannel rxscanfocustxprobelinkvendorwideparkproofpairbarleaserxbadrift rxscanfocustxprobelinkvendorwideparkproofpairbarleaserxbaforeign rxscanfocustxprobelinkvendorwideparkproofpairbarleaserxbadelayed rxscanfocustxprobelinkvendorwideparkproofpairbarleaserxbacrc rxscanfocustxprobelinkvendorwideparkproofpairbarleasearp rxscanfocustxprobelinkvendorwideparkproofpairbarleasednsretry rxscanfocustxprobelinkvendorwideparkproofpairbarleasednspeer rxscanfocustxprobelinkvendorwideparkproofpairbarleasednsmic rxscanfocustxprobelinkvendorwideparkproofpairbarleasegroup rxscanfocustxprobelinkvendorwideparkproofpairbarleasewrong rxscanfocustxprobelinkvendorwideparkproofpairbarleaseretry rxscanfocustxprobelinkvendorwideparkproofpairbarleasemic rxscanfocustxprobelinkvendorwideparkproofpairbarleasecrc rxscanfocustxprobelinkvendorwideparkproofpairbarleasereplay rxscanfocustxprobelinkvendorwideparkproofpairbarleasetimeout rxscanfocustxprobelinkvendorwideparkproofpairbarleasestall rxscanfocustxprobelinkvendorwideparkproofpairbarleasequeue rxscanfocustxprobelinkvendorwideparkproofpairbarleasepeer rxscanfocustxprobelinkvendorwideparkproofpairbarleasesdu rxscanfocustxprobelinkvendorwideparkproofpairbarleasetid rxscanfocustxprobelinkvendorwideparkproofpairbarleasechannel rxscanfocustxprobelinkvendorwideparkproofpairbarfourquiet rxscanfocustxprobelinkvendorwideparkproofpairbarfourgroup rxscanfocustxprobelinkvendorwideparkproofpairbarfourforeign rxscanfocustxprobelinkvendorwideparkproofpairbarfourcrc rxscanfocustxprobelinkvendorwideparkproofpairbarfourmic rxscanfocustxprobelinkvendorwideparkproofpairbarfourrepeat rxscanfocustxprobelinkvendorwideparkproofpairbarfourbytes rxscanfocustxprobelinkvendorwideparkproofpairbarfourpeer rxscanfocustxprobelinkvendorwideparkproofpairbarfourqueue rxscanfocustxprobelinkvendorwideparkproofpairbarfourtid rxscanfocustxprobelinkvendorwideparkproofpairbarfourchannel rxscanfocustxprobelinkvendorwideparkproofpairbarfournone rxscanfocustxprobelinkvendorwideparkproofpairbarfourtimeout rxscanfocustxprobelinkvendorwideparkproofpairbarfourexit rxscanfocustxprobelinkleavedeauth rxscanfocustxprobelinkleavelate rxscanfocustxprobelinkleavemalformed rxscanfocustxprobelinkleavereason rxscanfocustxprobelinkleavedeauthbad rxscanfocustxprobelinkleavehigh rxscanfocustxprobelinkleavepeer rxscanfocustxprobelinkleavebssid rxscanfocustxprobelinkleaveaway rxscanfocustxprobelinkleavetimeout rxscanfocustxprobelinkwrong rxscanfocustxprobelinkdata rxscanfocustxprobelinkpeer rxscanfocustxprobelinkcrc rxscanfocustxprobelinkdenied rxscanfocustxprobelinkreject rxscanfocustxprobelinkrsn rxscanfocustxprobelinksilent rxscanfocustxprobelinkread rxscanfocustxprobelinkstall rxscanfocustxprobelinkswap rxscanfocustxprobelinkaway rxscanfocustxprobelinksplit authwire rxscanfocustxprobelinkvendor rxscanfocustxprobelinkvendoroui rxscanfocustxprobelinkvendorversion rxscanfocustxprobelinkvendorsize rxscanfocustxprobelinkvendorseq rxscanfocustxprobelinkvendoralg homewidth rxscanfocustxprobelinkvendorwide rxscanfocustxprobelinkvendorwidesix rxscanfocustxprobelinkvendorwidepark rxscanfocustxprobelinkvendorwideparkraw rxscanfocustxprobelinkvendorwideparkswitch rxscanfocustxprobelinkvendorwideparkstart rxscanfocustxprobelinkvendorwideparkerror rxscanfocustxprobelinkvendorwideparkother rxscanfocustxprobelinkvendorwideparktx rxscanfocustxprobelinkvendorwideparkshort rxscanfocustxprobelinkvendorwideparkampdu rxscanfocustxprobelinkvendorwideparkbytes rxscanfocustxprobelinkvendorwideparkprobe rxscanfocustxprobelinkvendorwideparkchange rxscanfocustxprobelinkvendorwideparknoreply rxscanfocustxprobelinkvendorwideparknosurvey rxscanfocustxprobelinkvendorwidestaletx rxscanfocustxprobelinkvendorwideforty rxscanfocustxprobelinkvendorwidelow rxscanfocustxprobelinkvendorwidemid rxscanfocustxprobelinkvendorwidehigh rxscanfocustxprobelinkvendorwideband rxscanfocustxprobelinkvendorwidecenter rxscanfocustxprobelinkvendorwideconflict rxscanfocustxprobelinkvendorwidesurvey rxscanfocustxprobelinkvendorwideretune rxscanfocustxprobelinkvendorwidescan rxscanfocustxprobelinkvendorwideunsupported rxscanfocustxprobelinkvendorwidenoreply rank rxscandense rxscanlinked rxscanrelink rxscanpolicydeny rxscancipherdeny rxscanreadback rxscannoauth rxscanrestore rxscanpolicytx rxscanpartial rxscanparttwice rxscanpartgap rxscanpartdone rxscanpartretry rxscanpartgrow rxscanpartaway rxscanpartfail rxscanpartlate rxscanpartbad rxscanshort rxscanneverready rxscannosupp rxscanquerytx rxscansparse rxscanfilter rxscanwake rxscanmuteentry rxscanmutedpc rxscanmuteheld rxscanmuteread rxscanmutebusy rxscanmutealias rxscanmuteptr rxscanmuteerror rxscanmutewidth rxscanmuteflush rxscanmutedisable rxscanmuteforeign rxscanmutepublish rxwrapmute rxscanband rxscanabort rxscanheld rxscanaway rxscanone rxscannohome rxscanread rxscanmac rxwrapwake rxscanswap rxscannoevent rxscanskip rxscandenied rxscanactive rxscanbusy rxscanwatch rxscantx rxscantimeout rxscanerror rxscanbadch rxscanlength rxscanoffset rxscanoverflow rxscanversion rxscancache rxscanmismatch rxscaninvalid rxscancount rxlive rxlivemore rxliveendless rxlivetimeout rxlivewatch rxlivealias rxlivemissing rxlivewrong rxliveforeign rxlivetx rxlivecfg rxlivectl rxlist rxchannel rxconflict rxhidden rxunclaimed rxfcs rxtruncated rxempty rxbadindex rxerror rxstuck; do $< $$t; done
.PHONY: test-air72-bcm4360-input
test-air72-bcm4360-input: build/tests/air72-bcm4360-input$(HOST_EXE)
	$(PYTHON) -B tools/test_air_bcm4360_key.py $<

build/tests/air72-bcm4360-input$(HOST_EXE): tools/test_air_bcm4360_input.c kernel/src/air_bcm4360_input.inc kernel/src/wpa2_keywrap.c kernel/src/wpa2_aes128.c kernel/include/srvros/wpa2_keywrap.h kernel/include/srvros/wpa2_aes128.h
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -I kernel/include -I shared/include $(filter %.c,$^) -o $@

build/tests/air72-bcm4360-prompt$(HOST_EXE): tools/test_air_bcm4360_prompt.c kernel/src/air_bcm4360_prompt.inc kernel/include/srvros/wpa2_nonce.h kernel/include/srvros/wpa2_crypto.h kernel/include/srvros/air_home_network.h
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -I kernel/include -I shared/include $< -o $@

BCM4360_TEST_WIFI := kernel/src/net.c kernel/src/net_device.c kernel/src/wpa2_ccmp.c kernel/src/wpa2_handshake.c kernel/src/wpa2_keywrap.c kernel/src/wpa2_aes128.c kernel/src/wpa2_crypto.c kernel/src/wifi_service.c kernel/src/drivers/mt76_selection.c kernel/src/drivers/mt76_rx.c kernel/src/drivers/mt76_rsn.c
build/tests/air72-bcm4360$(HOST_EXE): tools/test_air_bcm4360.c kernel/diagnostics/bcm4360_profiles.inc kernel/src/air_bcm4360_owner.inc userspace/init/http_trial.c userspace/init/http_trial.h userspace/deskd/wifi_check.h kernel/diagnostics/bcm4360_home.inc tools/fixtures/air-bcm4360-dhcp.h tools/fixtures/wpa2-ccmp-synthetic.h tools/fixtures/wpa2-handshake-synthetic.h $(BCM4360_TEST_WIFI) kernel/diagnostics/bcm4360_data.inc kernel/diagnostics/bcm4360_dhcp.inc kernel/diagnostics/bcm4360_discovery.inc kernel/diagnostics/bcm4360_scan.inc kernel/diagnostics/bcm4360_probe.inc kernel/diagnostics/bcm4360_link.inc kernel/diagnostics/bcm4360_proof.inc kernel/diagnostics/air_bcm4360.c kernel/diagnostics/bcm4360_sta.c kernel/diagnostics/bcm4360_sta.h $(KERNEL_HEADERS) $(LIMINE_PROTOCOL_DIR)/.ready
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -pthread -DSRVROS_NET_DEVICE_HOST_TEST -ffunction-sections -fdata-sections -Wl,--gc-sections -O2 -Wall -Wextra -Werror -Wno-unused-parameter -I shared/include -I kernel/include -I $(LIMINE_PROTOCOL_DIR)/include -idirafter userspace/lib/include $< userspace/init/http_trial.c $(BCM4360_TEST_WIFI) -o $@

.PHONY: test-air72-bcm4360-local
test-air72-bcm4360-local: $(BCM4360_DIR)/sta.o tools/test_air_bcm4360_local.c kernel/diagnostics/bcm4360_sta.c
	objcopy --globalize-symbol=prio2fifo $< $(BCM4360_DIR)/sta-test.o
	$(HOST_CC) -no-pie -std=c11 -O2 -Wall -Wextra -Werror -Wno-unused-parameter $(BCM4360_DIR)/sta-test.o $(filter %.c,$^) -o $(BCM4360_DIR)/test-sta
	timeout 5 $(BCM4360_DIR)/test-sta

# Linux-only non-PIE fixture uses host addresses as synthetic 39-bit table frames.
.PHONY: test-pro121-owner
test-pro121-owner: $(LIMINE_PROTOCOL_DIR)/include/limine.h
	@mkdir -p build/tests
	$(HOST_CC) -std=c11 -Wall -Wextra -Werror -O0 -fno-pie -no-pie -ffunction-sections -fdata-sections -I shared/include -I kernel/include -I $(LIMINE_PROTOCOL_DIR)/include tools/test_pro121_owner.c kernel/src/x86_cache.c -Wl,--gc-sections -o build/tests/pro121-owner
	build/tests/pro121-owner

.PHONY: test-pro121-private
test-core: test-pro121-private
test-pro121-private: build/tests/pro121-private$(HOST_EXE)
	$<
	@set -e; for mode in collision drift partial corrupt stale lost guard; do $< $$mode; done
build/tests/pro121-private$(HOST_EXE): tools/test_pro121_private.c kernel/src/drivers/pro121_pair.inc kernel/include/srvros/intel_bdw_surface.h kernel/src/drivers/pro121_private.inc kernel/src/drivers/pro121_tile.h kernel/src/drivers/pro121_fences.h kernel/src/drivers/pro121_backing.h kernel/src/scanout_memory.c kernel/src/scanout_space.c kernel/src/scanout_publish.c kernel/include/srvros/scanout_memory.h kernel/include/srvros/scanout_publish.h kernel/include/srvros/scanout_space.h $(LIMINE_PROTOCOL_DIR)/include/limine.h
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -I kernel/include -I $(LIMINE_PROTOCOL_DIR)/include $(filter %.c,$^) -o $@

# Pro12,1: simulated hardware only. Fresh process per case isolates retained faults.
.PHONY: test-pro121-mapping
test-core: test-pro121-mapping
test-pro121-mapping: build/tests/pro121-mapping$(HOST_EXE)
	@set -e; for mode in roundtrip wrong-restore no-post guard-drift no-reader stale-loan peer-pending plane-moved uncertain lost-epoch foreign stale-forward stale-restore lost-post middle-corrupt; do $< $$mode; done
build/tests/pro121-mapping$(HOST_EXE): tools/test_pro121_mapping.c kernel/src/scanout_memory.c kernel/src/scanout_publish.c kernel/src/scanout_space.c kernel/src/display_access.c kernel/diagnostics/intel_bdw_boot_scanout.c kernel/diagnostics/intel_bdw_ggtt.c $(KERNEL_HEADERS) $(LIMINE_PROTOCOL_DIR)/.ready
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -DSRVROS_SERVICE_WINDOW_HOST_TEST -Ikernel/include -I$(LIMINE_PROTOCOL_DIR)/include $(filter %.c,$^) -o $@

.PHONY: test-pro121-gt
test-core: test-pro121-gt
test-pro121-gt: build/tests/pro121-gt$(HOST_EXE)
	$<
build/tests/pro121-gt$(HOST_EXE): tools/test_pro121_gt.c kernel/src/drivers/pro121_gt.inc kernel/src/drivers/intel_gt_preflight.c kernel/src/drivers/intel_gt_firmware.c kernel/src/display_access.c $(KERNEL_HEADERS) $(LIMINE_PROTOCOL_DIR)/.ready
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -I kernel/include -I $(LIMINE_PROTOCOL_DIR)/include $(filter %.c,$^) -o $@

# A separate compositor and kernel keep unattended return out of manual trials.
PRO121_AUTO_DESK := $(filter-out build/userspace/deskd/deskd.c.o,$(DESKD_OBJ))
PRO121_AUTO_APPS := $(addprefix build/userspace/,$(addsuffix .elf,$(filter-out deskd,$(PRO81_RAM_APPS))))
build/pro121-auto/deskd.o: userspace/deskd/deskd.c $(ZIG) $(USER_SYSROOT_HEADERS) $(DESK_WIDGETS_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(USER_CFLAGS) -I $(DESK_WIDGETS_INCLUDE) -DSRVROS_PRO121_AUTO -c $< -o $@
build/pro121-auto/deskd.elf: build/pro121-auto/deskd.o $(USER_CRT0_OBJ) $(PRO121_AUTO_DESK) $(DESK_WIDGETS_A) $(CJSON_OBJ) $(USER_LIB_OBJ) userspace/app.ld
	$(LD) $(USER_APP_LDFLAGS) $(USER_CRT0_OBJ) $< $(PRO121_AUTO_DESK) $(DESK_WIDGETS_A) $(CJSON_OBJ) $(USER_LIB_OBJ) -o $@
build/pro121-auto/initramfs.tar: build/pro121-auto/deskd.elf $(USER_INIT) $(DESKTOP_BUNDLE_STAMPS) $(PRO121_AUTO_APPS) tools/mk_exfat_image.py tools/pack_runtime_elf.py
	@mkdir -p $(@D)/ram
	cp $(USER_INIT) $(@D)/ram/init
	$(PYTHON) tools/pack_runtime_elf.py $(@D)/ram
	$(PYTHON) tools/mk_exfat_image.py $(@D)/ram/srvros.exfat --compact-desktop $(addprefix --bundle=,$(DESKTOP_BUNDLES)) deskd=$< $(foreach app,$(filter-out deskd,$(PRO81_RAM_APPS)),$(app)=build/userspace/$(app).elf)
	tar --format=ustar --owner=0 --group=0 --numeric-owner --mtime=@0 -C $(@D)/ram -cf $@ ./init ./srvros.exfat
build/pro121-auto/main.o: kernel/src/main.c $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -DSRVROS_PRO121_AUTO -DSRVROS_PRO121_UPLOAD -c $< -o $@
build/pro121-auto/probe.o: kernel/src/drivers/intel_display_probe.c $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -DSRVROS_PRO121_WAKE -DSRVROS_PRO121_AUTO -DSRVROS_PRO121_UPLOAD -c $< -o $@
-include build/pro121-auto/main.d build/pro121-auto/probe.d build/pro121-auto/deskd.d
build/pro121-auto/bcs-port.o: kernel/diagnostics/intel_bdw_bcs_port.c $(ZIG) $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -c $< -o $@
-include build/pro121-auto/bcs-port.d
build/pro121-auto/capture.o: kernel/src/drivers/intel_display_capture.c kernel/src/drivers/pro121_scanline.inc $(ZIG) $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -DSRVROS_PRO121_AUTO -c $< -o $@
-include build/pro121-auto/capture.d
build/pro121-auto/syscall.o: kernel/src/arch/x86_64/syscall.c $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -DSRVROS_PRO121_UPLOAD -DSRVROS_PRO121_PACKED_BLIT -DSRVROS_PRO121_JITTER -DSRVROS_PRO121_SURFACE250 -c $< -o $@
-include build/pro121-auto/syscall.d
build/pro121-auto/idt.o: kernel/src/arch/x86_64/idt.c $(ZIG) $(KERNEL_HEADERS)
build/pro121-auto/latency.o: kernel/src/latency.c $(ZIG) $(KERNEL_HEADERS)
build/pro121-auto/scheduler.o: kernel/src/scheduler.c $(ZIG) $(KERNEL_HEADERS)
build/pro121-auto/idt.o build/pro121-auto/latency.o build/pro121-auto/scheduler.o:
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -DSRVROS_PRO121_JITTER -DSRVROS_PRO121_DEFER -DSRVROS_PRO121_FB250 -DSRVROS_PRO121_SURFACE250 -c $< -o $@
-include build/pro121-auto/scheduler.d build/pro121-auto/idt.d build/pro121-auto/latency.d
build/pro121-auto/irq.o: kernel/src/arch/x86_64/irq.c kernel/src/arch/x86_64/pro121_tick.inc $(ZIG) $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -DSRVROS_PRO121_AUTO -DSRVROS_PRO121_FB250 -c $< -o $@
-include build/pro121-auto/irq.d
build/pro121-auto/order-process.o: kernel/src/process.c $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready $(KERNEL_HEADERS)
build/pro121-auto/order-xhci.o: kernel/src/drivers/xhci.c $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready $(KERNEL_HEADERS)
build/pro121-auto/order-process.o build/pro121-auto/order-xhci.o:
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -DSRVROS_PRO121_ORDER -c $< -o $@
-include build/pro121-auto/order-process.d build/pro121-auto/order-xhci.d
PRO121_AUTO_LINK := build/pro121-auto/bcs-port.o build/pro121-auto/order-process.o build/pro121-auto/order-xhci.o build/pro121-auto/main.o build/pro121-auto/probe.o build/pro121-auto/capture.o build/pro121-auto/syscall.o build/pro121-auto/irq.o build/pro121-auto/idt.o build/pro121-auto/latency.o build/pro121-auto/scheduler.o $(filter-out build/kernel/src/scheduler.c.o build/kernel/src/process.c.o build/kernel/src/drivers/xhci.c.o build/kernel/src/arch/x86_64/idt.c.o build/kernel/src/latency.c.o build/kernel/src/arch/x86_64/irq.c.o build/kernel/src/arch/x86_64/syscall.c.o build/kernel/src/main.c.o build/kernel/src/drivers/intel_display_probe.c.o build/kernel/src/drivers/intel_display_capture.c.o,$(KERNEL_OBJ)) kernel/linker.ld
# Only the disposable VM test substitutes a synthetic RAM owner.
build/pro121-vm/owner.o: tools/pro121_vm_owner.c kernel/src/scheduler.c $(ZIG) $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -DSRVROS_PRO121_JITTER -DSRVROS_PRO121_DEFER -DSRVROS_PRO121_FB250 -DSRVROS_PRO121_SURFACE250 -c $< -o $@
-include build/pro121-vm/owner.d
build/pro121-vm/srvros.elf: $(subst build/pro121-auto/scheduler.o,build/pro121-vm/owner.o,$(PRO121_AUTO_LINK))
	$(LD) $(LDFLAGS) --wrap=uacpi_notify_all $(filter %.o,$^) -o $@

build/pro121-auto/srvros.elf: $(PRO121_AUTO_LINK)
	$(LD) $(LDFLAGS) --wrap=uacpi_notify_all $(filter %.o,$^) -o $@

build/pro121-wake/probe.o: kernel/src/drivers/intel_display_probe.c $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -DSRVROS_PRO121_WAKE -c $< -o $@
-include build/pro121-wake/probe.d
build/pro121-wake/srvros.elf: build/pro121-wake/probe.o $(filter-out build/kernel/src/drivers/intel_display_probe.c.o,$(KERNEL_OBJ)) kernel/linker.ld
	$(LD) $(LDFLAGS) --wrap=uacpi_notify_all $(filter %.o,$^) -o $@

.PHONY: test-pro121-pipeline
test-core: test-pro121-pipeline
test-pro121-pipeline: build/tests/pro121-pipeline$(HOST_EXE)
	$<
build/tests/pro121-pipeline$(HOST_EXE): tools/test_pro121_pipeline.c kernel/diagnostics/intel_bdw_bcs_port.c kernel/diagnostics/pro121_pipeline.h kernel/src/drivers/intel_completion_audit.c kernel/src/drivers/intel_gt_access.c kernel/src/display_access.c $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -I kernel/include $(filter %.c,$^) -o $@

.PHONY: test-pro121-wake
test-core: test-pro121-wake
test-pro121-wake: build/tests/pro121-wake$(HOST_EXE) build/tests/pro121-wake-adapter$(HOST_EXE)
	$<
	$(PYTHON) -m unittest discover -s tools -p test_pro121_completion.py
	$(PYTHON) -m unittest discover -s tools -p test_pro121_i915.py
build/tests/pro121-wake-adapter$(HOST_EXE): tools/test_pro121_wake_adapter.c kernel/src/drivers/pro121_routes.inc kernel/diagnostics/intel_bdw_bcs_port.c kernel/src/scanout_space.c kernel/src/drivers/pro121_init.inc kernel/src/drivers/pro121_timeline.inc kernel/src/drivers/pro121_traffic.inc kernel/src/drivers/pro121_completion.inc kernel/src/drivers/intel_completion_audit.c kernel/src/drivers/intel_reader_audit.c kernel/src/drivers/pro121_wake.inc kernel/src/drivers/pro121_wake_policy.h kernel/src/drivers/intel_gt_boot.c kernel/src/drivers/intel_gt_access.c kernel/src/drivers/intel_gt_firmware.c kernel/src/drivers/intel_engine_census.c kernel/src/display_access.c $(KERNEL_HEADERS) $(LIMINE_PROTOCOL_DIR)/.ready
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -I kernel/include -I $(LIMINE_PROTOCOL_DIR)/include $(filter %.c,$^) -o $@
build/tests/pro121-wake$(HOST_EXE): tools/test_pro121_wake.c kernel/src/drivers/intel_gt_boot.c kernel/src/drivers/intel_gt_access.c kernel/src/drivers/intel_engine_census.c kernel/src/display_access.c $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -I kernel/include $(filter %.c,$^) -o $@

.PHONY: test-pro121-illumination
test-core: test-pro121-illumination
test-pro121-illumination: test-smc test-power
	python3 tools/test_pro121_illumination.py

# Reuse the ordinary compact desktop app set without any Air trial options.
build/pro121-keys/initramfs.tar: $(USER_INIT) build/pro81-regular/srvros.exfat tools/pack_runtime_elf.py
	@mkdir -p $(@D)/ram
	cp $(USER_INIT) $(@D)/ram/init
	$(PYTHON) tools/pack_runtime_elf.py $(@D)/ram
	cp build/pro81-regular/srvros.exfat $(@D)/ram/srvros.exfat
	tar --format=ustar --owner=0 --group=0 --numeric-owner --mtime=@0 -C $(@D)/ram -cf $@ ./init ./srvros.exfat

.PHONY: test-pro121-events
test-core: test-pro121-events
test-pro121-events: build/tests/pro121-events$(HOST_EXE) test-syscall-sleep test-gui-wait build/tests/gui-host$(HOST_EXE)
	$<
	build/tests/gui-host$(HOST_EXE)
	$(PYTHON) tools/test_pro121_illumination.py
build/tests/pro121-events$(HOST_EXE): tools/test_pro121_events.c userspace/deskd/trial_wait.h
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror $< -o $@

# Dedicated idle BCS disable. Keep both writers out of the ordinary image.
AIR61_PARK_OBJ := $(filter-out build/ap-probe/main.o build/ap-probe/platform.o,$(AP_PROBE_OBJ)) build/air61-park/main.o build/air61-park/platform.o
.PHONY: air61-park-probe test-air61-park
air61-park-probe: build/air61-park/srvros.elf build/air61-slots/initramfs.tar
build/air61-park/main.o: kernel/src/main.c $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -DSRVROS_AP_PROBE -DSRVROS_AIR61_WAKE_ONCE -DSRVROS_AIR61_PARK_ONCE -c $< -o $@
build/air61-park/platform.o: kernel/diagnostics/platform_audit.c $(wildcard kernel/diagnostics/*.inc) kernel/diagnostics/haswell_wake_core.h kernel/diagnostics/haswell_park.inc kernel/src/drivers/air61_tiles.h kernel/src/drivers/intel_cache_cpu.inc $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -DSRVROS_AIR61_WAKE_ONCE -DSRVROS_AIR61_PARK_ONCE -c $< -o $@
build/air61-park/srvros.elf: $(AIR61_PARK_OBJ) $(AP_PROBE_BASE) kernel/linker.ld
	$(LD) $(LDFLAGS) --undefined=haswell_ecam_boot_prepare --undefined=haswell_ecam_boot_handoff --undefined=haswell_ecam_boot_retire --undefined=haswell_ecam_boot_gate_result --undefined=vmm_ecam_boot_result --undefined=vmm_air61_window_prepare --undefined=vmm_air61_window_retire $(AIR61_PARK_OBJ) $(AP_PROBE_BASE) -o $@
build/tests/air61-park-adapter$(HOST_EXE): tools/test_hsw_backing_adapter.c tools/test_platform_sample.c kernel/src/drivers/intel_gt_preflight.c kernel/src/drivers/intel_gt_firmware.c kernel/diagnostics/haswell_backing_core.c kernel/diagnostics/haswell_backing_adapter.inc kernel/diagnostics/haswell_gt.inc kernel/diagnostics/haswell_opregion.inc kernel/diagnostics/haswell_copy.inc kernel/diagnostics/haswell_flush.inc kernel/src/drivers/intel_cache_cpu.inc kernel/src/drivers/air61_tiles.h $(KERNEL_HEADERS) $(LIMINE_PROTOCOL_DIR)/.ready tools/test_air61_wake_mocks.inc kernel/diagnostics/haswell_wake.inc kernel/diagnostics/haswell_wake_core.h kernel/diagnostics/haswell_park.inc
	@mkdir -p $(@D)
	$(HOST_CC) -DSRVROS_AIR61_WAKE_ONCE -DSRVROS_AIR61_PARK_ONCE -std=c11 -O2 -Wall -Wextra -Werror -ffunction-sections -fdata-sections -I kernel/include -I shared/include -I $(LIMINE_PROTOCOL_DIR)/include tools/test_hsw_backing_adapter.c kernel/src/drivers/intel_gt_preflight.c kernel/src/drivers/intel_gt_firmware.c kernel/diagnostics/haswell_backing_core.c -Wl,--gc-sections -o $@
test-air61-park: build/tests/air61-park-adapter$(HOST_EXE)
	$(PYTHON) -m unittest discover -s tools -p test_air61_park.py
test-core: test-air61-park

# Single-slot rehearsal only. No surface or plane control writer.
AIR61_REHEARSE_OBJ := $(filter-out build/ap-probe/main.o build/ap-probe/platform.o,$(AP_PROBE_OBJ)) build/air61-rehearse/main.o build/air61-rehearse/platform.o
.PHONY: air61-rehearse-probe test-air61-rehearse
air61-rehearse-probe: build/air61-rehearse/srvros.elf build/air61-slots/initramfs.tar
build/air61-rehearse/main.o: kernel/src/main.c $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -DSRVROS_AP_PROBE -DSRVROS_AIR61_WAKE_ONCE -DSRVROS_AIR61_PARK_ONCE -DSRVROS_AIR61_REHEARSE -c $< -o $@
build/air61-rehearse/platform.o: kernel/diagnostics/platform_audit.c $(wildcard kernel/diagnostics/*.inc) kernel/diagnostics/haswell_wake_core.h kernel/diagnostics/haswell_park.inc kernel/diagnostics/haswell_rehearse.inc kernel/src/drivers/air61_tiles.h kernel/src/drivers/intel_cache_cpu.inc $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -DSRVROS_AIR61_WAKE_ONCE -DSRVROS_AIR61_PARK_ONCE -DSRVROS_AIR61_REHEARSE -c $< -o $@
build/air61-rehearse/srvros.elf: $(AIR61_REHEARSE_OBJ) $(AP_PROBE_BASE) kernel/linker.ld
	$(LD) $(LDFLAGS) --undefined=haswell_ecam_boot_prepare --undefined=haswell_ecam_boot_handoff --undefined=haswell_ecam_boot_retire --undefined=haswell_ecam_boot_gate_result --undefined=vmm_ecam_boot_result --undefined=vmm_air61_window_prepare --undefined=vmm_air61_window_retire $(AIR61_REHEARSE_OBJ) $(AP_PROBE_BASE) -o $@
build/tests/air61-rehearse-adapter$(HOST_EXE): tools/test_hsw_backing_adapter.c tools/test_platform_sample.c kernel/src/drivers/intel_gt_preflight.c kernel/src/drivers/intel_gt_firmware.c kernel/diagnostics/haswell_backing_core.c kernel/diagnostics/haswell_backing_adapter.inc kernel/diagnostics/haswell_gt.inc kernel/diagnostics/haswell_opregion.inc kernel/diagnostics/haswell_copy.inc kernel/diagnostics/haswell_flush.inc kernel/src/drivers/intel_cache_cpu.inc kernel/src/drivers/air61_tiles.h $(KERNEL_HEADERS) $(LIMINE_PROTOCOL_DIR)/.ready tools/test_air61_wake_mocks.inc kernel/diagnostics/haswell_wake.inc kernel/diagnostics/haswell_wake_core.h kernel/diagnostics/haswell_park.inc kernel/diagnostics/haswell_rehearse.inc
	@mkdir -p $(@D)
	$(HOST_CC) -DSRVROS_AIR61_WAKE_ONCE -DSRVROS_AIR61_PARK_ONCE -DSRVROS_AIR61_REHEARSE -std=c11 -O2 -Wall -Wextra -Werror -ffunction-sections -fdata-sections -I kernel/include -I shared/include -I $(LIMINE_PROTOCOL_DIR)/include tools/test_hsw_backing_adapter.c kernel/src/drivers/intel_gt_preflight.c kernel/src/drivers/intel_gt_firmware.c kernel/diagnostics/haswell_backing_core.c -Wl,--gc-sections -o $@
test-air61-rehearse: build/tests/air61-rehearse-adapter$(HOST_EXE)
	$(PYTHON) -m unittest discover -s tools -p test_air61_rehearse.py
test-core: test-air61-rehearse

# One visible pattern and return.
AIR61_FLIP_OBJ := $(filter-out build/ap-probe/main.o build/ap-probe/platform.o,$(AP_PROBE_OBJ)) build/air61-flip/main.o build/air61-flip/platform.o
.PHONY: air61-flip-probe test-air61-flip
air61-flip-probe: build/air61-flip/srvros.elf build/air61-slots/initramfs.tar
build/air61-flip/main.o: kernel/src/main.c $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -DSRVROS_AP_PROBE -DSRVROS_AIR61_WAKE_ONCE -DSRVROS_AIR61_PARK_ONCE -DSRVROS_AIR61_REHEARSE -DSRVROS_AIR61_FLIP_ONCE -c $< -o $@
build/air61-flip/platform.o: kernel/diagnostics/platform_audit.c $(wildcard kernel/diagnostics/*.inc) kernel/diagnostics/haswell_wake_core.h kernel/diagnostics/haswell_park.inc kernel/diagnostics/haswell_rehearse.inc kernel/diagnostics/haswell_flip.inc kernel/src/drivers/air61_tiles.h kernel/src/drivers/intel_cache_cpu.inc $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -DSRVROS_AIR61_WAKE_ONCE -DSRVROS_AIR61_PARK_ONCE -DSRVROS_AIR61_REHEARSE -DSRVROS_AIR61_FLIP_ONCE -c $< -o $@
build/air61-flip/srvros.elf: $(AIR61_FLIP_OBJ) $(AP_PROBE_BASE) kernel/linker.ld
	$(LD) $(LDFLAGS) --undefined=haswell_ecam_boot_prepare --undefined=haswell_ecam_boot_handoff --undefined=haswell_ecam_boot_retire --undefined=haswell_ecam_boot_gate_result --undefined=vmm_ecam_boot_result --undefined=vmm_air61_window_prepare --undefined=vmm_air61_window_retire $(AIR61_FLIP_OBJ) $(AP_PROBE_BASE) -o $@
build/tests/air61-flip-adapter$(HOST_EXE): tools/test_hsw_backing_adapter.c tools/test_platform_sample.c kernel/src/drivers/intel_gt_preflight.c kernel/src/drivers/intel_gt_firmware.c kernel/diagnostics/haswell_backing_core.c kernel/diagnostics/haswell_backing_adapter.inc kernel/diagnostics/haswell_gt.inc kernel/diagnostics/haswell_opregion.inc kernel/diagnostics/haswell_copy.inc kernel/diagnostics/haswell_flush.inc kernel/src/drivers/intel_cache_cpu.inc kernel/src/drivers/air61_tiles.h $(KERNEL_HEADERS) $(LIMINE_PROTOCOL_DIR)/.ready tools/test_air61_wake_mocks.inc kernel/diagnostics/haswell_wake.inc kernel/diagnostics/haswell_wake_core.h kernel/diagnostics/haswell_park.inc kernel/diagnostics/haswell_rehearse.inc kernel/diagnostics/haswell_flip.inc
	@mkdir -p $(@D)
	$(HOST_CC) -DSRVROS_AIR61_WAKE_ONCE -DSRVROS_AIR61_PARK_ONCE -DSRVROS_AIR61_REHEARSE -DSRVROS_AIR61_FLIP_ONCE -std=c11 -O2 -Wall -Wextra -Werror -ffunction-sections -fdata-sections -I kernel/include -I shared/include -I $(LIMINE_PROTOCOL_DIR)/include tools/test_hsw_backing_adapter.c kernel/src/drivers/intel_gt_preflight.c kernel/src/drivers/intel_gt_firmware.c kernel/diagnostics/haswell_backing_core.c -Wl,--gc-sections -o $@
test-air61-flip: build/tests/air61-flip-adapter$(HOST_EXE)
	$(PYTHON) -m unittest discover -s tools -p test_air61_flip.py
test-core: test-air61-flip

AIR61_STATIONARY_OBJ := $(filter-out build/ap-probe/main.o build/ap-probe/platform.o,$(AP_PROBE_OBJ)) build/air61-stationary/main.o build/air61-stationary/platform.o
.PHONY: air61-stationary-probe test-air61-stationary
air61-stationary-probe: build/air61-stationary/srvros.elf build/air61-slots/initramfs.tar
build/air61-stationary/main.o: kernel/src/main.c $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -DSRVROS_AP_PROBE -DSRVROS_AIR61_WAKE_ONCE -DSRVROS_AIR61_PARK_ONCE -DSRVROS_AIR61_REHEARSE -DSRVROS_AIR61_FLIP_ONCE -DSRVROS_AIR61_STATIONARY -c $< -o $@
build/air61-stationary/platform.o: kernel/diagnostics/platform_audit.c $(wildcard kernel/diagnostics/*.inc) kernel/diagnostics/haswell_wake_core.h kernel/diagnostics/haswell_park.inc kernel/diagnostics/haswell_rehearse.inc kernel/diagnostics/haswell_flip.inc kernel/diagnostics/haswell_stationary.inc kernel/src/drivers/air61_tiles.h kernel/src/drivers/intel_cache_cpu.inc $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -DSRVROS_AIR61_WAKE_ONCE -DSRVROS_AIR61_PARK_ONCE -DSRVROS_AIR61_REHEARSE -DSRVROS_AIR61_FLIP_ONCE -DSRVROS_AIR61_STATIONARY -c $< -o $@
build/air61-stationary/srvros.elf: $(AIR61_STATIONARY_OBJ) $(AP_PROBE_BASE) kernel/linker.ld
	$(LD) $(LDFLAGS) --undefined=haswell_ecam_boot_prepare --undefined=haswell_ecam_boot_handoff --undefined=haswell_ecam_boot_retire --undefined=haswell_ecam_boot_gate_result --undefined=vmm_ecam_boot_result --undefined=vmm_air61_window_prepare --undefined=vmm_air61_window_retire $(AIR61_STATIONARY_OBJ) $(AP_PROBE_BASE) -o $@
build/tests/air61-stationary-adapter$(HOST_EXE): tools/test_hsw_backing_adapter.c tools/test_platform_sample.c kernel/src/drivers/intel_gt_preflight.c kernel/src/drivers/intel_gt_firmware.c kernel/diagnostics/haswell_backing_core.c kernel/diagnostics/haswell_backing_adapter.inc kernel/diagnostics/haswell_gt.inc kernel/diagnostics/haswell_opregion.inc kernel/diagnostics/haswell_copy.inc kernel/diagnostics/haswell_flush.inc kernel/src/drivers/intel_cache_cpu.inc kernel/src/drivers/air61_tiles.h $(KERNEL_HEADERS) $(LIMINE_PROTOCOL_DIR)/.ready tools/test_air61_wake_mocks.inc kernel/diagnostics/haswell_wake.inc kernel/diagnostics/haswell_wake_core.h kernel/diagnostics/haswell_park.inc kernel/diagnostics/haswell_rehearse.inc kernel/diagnostics/haswell_flip.inc kernel/diagnostics/haswell_stationary.inc
	@mkdir -p $(@D)
	$(HOST_CC) -DSRVROS_AIR61_WAKE_ONCE -DSRVROS_AIR61_PARK_ONCE -DSRVROS_AIR61_REHEARSE -DSRVROS_AIR61_FLIP_ONCE -DSRVROS_AIR61_STATIONARY -std=c11 -O2 -Wall -Wextra -Werror -ffunction-sections -fdata-sections -I kernel/include -I shared/include -I $(LIMINE_PROTOCOL_DIR)/include tools/test_hsw_backing_adapter.c kernel/src/drivers/intel_gt_preflight.c kernel/src/drivers/intel_gt_firmware.c kernel/diagnostics/haswell_backing_core.c -Wl,--gc-sections -o $@
test-air61-stationary: build/tests/air61-stationary-adapter$(HOST_EXE)
	$(PYTHON) -m unittest discover -s tools -p test_air61_stationary.py
test-core: test-air61-stationary

# Two-buffer motion trial only.
AIR61_MOTION_OBJ := $(filter-out build/ap-probe/main.o build/ap-probe/platform.o,$(AP_PROBE_OBJ)) build/air61-motion/main.o build/air61-motion/platform.o
.PHONY: air61-motion-probe test-air61-motion
air61-motion-probe: build/air61-motion/srvros.elf build/air61-slots/initramfs.tar
build/air61-motion/main.o: kernel/src/main.c $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -DSRVROS_AP_PROBE -DSRVROS_AIR61_WAKE_ONCE -DSRVROS_AIR61_PARK_ONCE -DSRVROS_AIR61_REHEARSE -DSRVROS_AIR61_FLIP_ONCE -DSRVROS_AIR61_MOTION -c $< -o $@
build/air61-motion/platform.o: kernel/diagnostics/platform_audit.c $(wildcard kernel/diagnostics/*.inc) kernel/diagnostics/haswell_wake_core.h kernel/diagnostics/haswell_park.inc kernel/diagnostics/haswell_rehearse.inc kernel/diagnostics/haswell_flip.inc kernel/diagnostics/haswell_motion.inc kernel/src/drivers/air61_tiles.h kernel/src/drivers/intel_cache_cpu.inc $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -DSRVROS_AIR61_WAKE_ONCE -DSRVROS_AIR61_PARK_ONCE -DSRVROS_AIR61_REHEARSE -DSRVROS_AIR61_FLIP_ONCE -DSRVROS_AIR61_MOTION -c $< -o $@
build/air61-motion/srvros.elf: $(AIR61_MOTION_OBJ) $(AP_PROBE_BASE) kernel/linker.ld
	$(LD) $(LDFLAGS) --undefined=haswell_ecam_boot_prepare --undefined=haswell_ecam_boot_handoff --undefined=haswell_ecam_boot_retire --undefined=haswell_ecam_boot_gate_result --undefined=vmm_ecam_boot_result --undefined=vmm_air61_window_prepare --undefined=vmm_air61_window_retire $(AIR61_MOTION_OBJ) $(AP_PROBE_BASE) -o $@
build/tests/air61-motion-adapter$(HOST_EXE): tools/test_hsw_backing_adapter.c tools/test_platform_sample.c kernel/src/drivers/intel_gt_preflight.c kernel/src/drivers/intel_gt_firmware.c kernel/diagnostics/haswell_backing_core.c kernel/diagnostics/haswell_backing_adapter.inc kernel/diagnostics/haswell_gt.inc kernel/diagnostics/haswell_opregion.inc kernel/diagnostics/haswell_copy.inc kernel/diagnostics/haswell_flush.inc kernel/src/drivers/intel_cache_cpu.inc kernel/src/drivers/air61_tiles.h $(KERNEL_HEADERS) $(LIMINE_PROTOCOL_DIR)/.ready tools/test_air61_wake_mocks.inc kernel/diagnostics/haswell_wake.inc kernel/diagnostics/haswell_wake_core.h kernel/diagnostics/haswell_park.inc kernel/diagnostics/haswell_rehearse.inc kernel/diagnostics/haswell_flip.inc kernel/diagnostics/haswell_motion.inc
	@mkdir -p $(@D)
	$(HOST_CC) -DSRVROS_AIR61_WAKE_ONCE -DSRVROS_AIR61_PARK_ONCE -DSRVROS_AIR61_REHEARSE -DSRVROS_AIR61_FLIP_ONCE -DSRVROS_AIR61_MOTION -std=c11 -O2 -Wall -Wextra -Werror -ffunction-sections -fdata-sections -I kernel/include -I shared/include -I $(LIMINE_PROTOCOL_DIR)/include tools/test_hsw_backing_adapter.c kernel/src/drivers/intel_gt_preflight.c kernel/src/drivers/intel_gt_firmware.c kernel/diagnostics/haswell_backing_core.c -Wl,--gc-sections -o $@
test-air61-motion: build/tests/air61-motion-adapter$(HOST_EXE)
	$(PYTHON) -m unittest discover -s tools -p test_air61_motion.py
test-core: test-air61-motion

.PHONY: test-air61-present
test-core: test-air61-present
test-air61-present: build/tests/air61-present$(HOST_EXE)
	$<
build/tests/air61-present$(HOST_EXE): tools/test_air61_present.c kernel/src/drivers/air61_present.h kernel/src/drivers/air61_tiles.h kernel/src/display_present.c kernel/include/srvros/display_present.h $(LIMINE_PROTOCOL_DIR)/.ready kernel/src/display_access.c
	@mkdir -p build/tests
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror -I shared/include -I kernel/include -I $(LIMINE_PROTOCOL_DIR)/include $< kernel/src/display_access.c -o $@

AIR61_DESKTOP_OBJ := $(filter-out build/ap-probe/main.o build/ap-probe/platform.o,$(AP_PROBE_OBJ)) build/air61-desktop/main.o build/air61-desktop/platform.o
.PHONY: air61-desktop-probe test-air61-desktop
air61-desktop-probe: build/air61-desktop/srvros.elf build/air61-desktop/initramfs.tar
build/air61-desktop/main.o: kernel/src/main.c kernel/diagnostics/air61_client_fixture.inc kernel/src/drivers/air61_present.h kernel/src/drivers/air61_tiles.h $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -DSRVROS_AP_PROBE -DSRVROS_AIR61_WAKE_ONCE -DSRVROS_AIR61_PARK_ONCE -DSRVROS_AIR61_REHEARSE -DSRVROS_AIR61_FLIP_ONCE -DSRVROS_AIR61_MOTION -DSRVROS_AIR61_DESKTOP -c $< -o $@
build/air61-desktop/platform.o: kernel/diagnostics/platform_audit.c $(wildcard kernel/diagnostics/*.inc) kernel/diagnostics/haswell_wake_core.h kernel/diagnostics/haswell_park.inc kernel/diagnostics/haswell_rehearse.inc kernel/diagnostics/haswell_flip.inc kernel/diagnostics/haswell_motion.inc kernel/diagnostics/haswell_desktop.inc kernel/src/drivers/air61_present.h kernel/src/drivers/air61_tiles.h kernel/src/drivers/intel_cache_cpu.inc $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -DSRVROS_AIR61_WAKE_ONCE -DSRVROS_AIR61_PARK_ONCE -DSRVROS_AIR61_REHEARSE -DSRVROS_AIR61_FLIP_ONCE -DSRVROS_AIR61_MOTION -DSRVROS_AIR61_DESKTOP -c $< -o $@
build/air61-desktop/srvros.elf: $(AIR61_DESKTOP_OBJ) $(AP_PROBE_BASE) kernel/linker.ld
	$(LD) $(LDFLAGS) --undefined=haswell_ecam_boot_prepare --undefined=haswell_ecam_boot_handoff --undefined=haswell_ecam_boot_retire --undefined=haswell_ecam_boot_gate_result --undefined=vmm_ecam_boot_result --undefined=vmm_air61_window_prepare --undefined=vmm_air61_window_retire $(AIR61_DESKTOP_OBJ) $(AP_PROBE_BASE) -o $@
build/tests/air61-desktop-adapter$(HOST_EXE): kernel/src/display_present.c kernel/src/display_access.c tools/test_hsw_backing_adapter.c tools/test_platform_sample.c kernel/src/drivers/intel_gt_preflight.c kernel/src/drivers/intel_gt_firmware.c kernel/diagnostics/haswell_backing_core.c kernel/diagnostics/haswell_backing_adapter.inc kernel/diagnostics/haswell_gt.inc kernel/diagnostics/haswell_opregion.inc kernel/diagnostics/haswell_copy.inc kernel/diagnostics/haswell_flush.inc kernel/src/drivers/intel_cache_cpu.inc kernel/src/drivers/air61_present.h kernel/src/drivers/air61_tiles.h $(KERNEL_HEADERS) $(LIMINE_PROTOCOL_DIR)/.ready tools/test_air61_wake_mocks.inc kernel/diagnostics/haswell_wake.inc kernel/diagnostics/haswell_wake_core.h kernel/diagnostics/haswell_park.inc kernel/diagnostics/haswell_rehearse.inc kernel/diagnostics/haswell_flip.inc kernel/diagnostics/haswell_motion.inc kernel/diagnostics/haswell_desktop.inc
	@mkdir -p $(@D)
	$(HOST_CC) -DSRVROS_AIR61_WAKE_ONCE -DSRVROS_AIR61_PARK_ONCE -DSRVROS_AIR61_REHEARSE -DSRVROS_AIR61_FLIP_ONCE -DSRVROS_AIR61_MOTION -DSRVROS_AIR61_DESKTOP -std=c11 -O2 -Wall -Wextra -Werror -ffunction-sections -fdata-sections -I kernel/include -I shared/include -I $(LIMINE_PROTOCOL_DIR)/include tools/test_hsw_backing_adapter.c kernel/src/drivers/intel_gt_preflight.c kernel/src/drivers/intel_gt_firmware.c kernel/diagnostics/haswell_backing_core.c -DSRVROS_SERVICE_WINDOW_HOST_TEST kernel/src/display_present.c kernel/src/display_access.c -Wl,--gc-sections -o $@
test-air61-desktop: build/tests/air61-desktop-adapter$(HOST_EXE)
	$(PYTHON) -m unittest discover -s tools -p test_air61_desktop.py
test-core: test-air61-desktop

# deskd starts deskclient --launch-owner even when no windows are open.
AIR61_DESKTOP_APPS := $(AIR61_PROBE_APPS) deskd deskclient
build/air61-desktop/initramfs.tar: Makefile $(USER_INIT) $(addprefix build/userspace/,$(addsuffix .elf,$(AIR61_DESKTOP_APPS))) tools/mk_exfat_image.py tools/audio_fixture.py tools/pack_runtime_elf.py
	@mkdir -p $(@D)/ram
	cp $(USER_INIT) $(@D)/ram/init
	$(PYTHON) tools/mk_exfat_image.py $(@D)/ram/srvros.exfat --probe-userspace $(foreach app,$(AIR61_DESKTOP_APPS),$(app)=build/userspace/$(app).elf)
	tar --format=ustar --owner=0 --group=0 --numeric-owner --mtime=@0 -C $(@D)/ram -cf $@ ./init ./srvros.exfat

# Home uses the normal app bundles and service tree in a disposable RAM image.
AIR61_HOME_APPS := $(sort $(PRO81_RAM_APPS) $(AIR61_PROBE_APPS) playwav)
.PHONY: air61-home-probe
air61-home-probe: build/air61-desktop/srvros.elf build/air61-home/initramfs.tar
build/air61-services/main.o: kernel/src/main.c kernel/diagnostics/air61_client_fixture.inc kernel/src/drivers/air61_present.h kernel/src/drivers/air61_tiles.h $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -DSRVROS_AIR61_HOME_DEFAULT -DSRVROS_AIR61_HOME_IDLE -DSRVROS_AIR61_SERVICES -DSRVROS_AP_PROBE -DSRVROS_AIR61_WAKE_ONCE -DSRVROS_AIR61_PARK_ONCE -DSRVROS_AIR61_REHEARSE -DSRVROS_AIR61_FLIP_ONCE -DSRVROS_AIR61_MOTION -DSRVROS_AIR61_DESKTOP -c $< -o $@
AIR61_SERVICES_OBJ := $(filter-out build/air61-desktop/main.o build/air61-desktop/platform.o $(UACPI_KERNEL_OBJ),$(AIR61_DESKTOP_OBJ) $(AP_PROBE_BASE)) build/air61-services/main.o build/air61-idle/platform.o $(UACPI_WORK_NATIVE_OBJ) $(UACPI_BATTERY_OBJ) build/acpi-air61-battery/battery_native_platform.o
.PHONY: air61-services
air61-services: build/air61-services/srvros.elf build/air61-home/initramfs.tar
build/air61-services/srvros.elf: $(AIR61_SERVICES_OBJ) kernel/linker.ld
	$(LD) $(LDFLAGS) --undefined=haswell_ecam_boot_prepare --undefined=haswell_ecam_boot_handoff --undefined=haswell_ecam_boot_retire --undefined=haswell_ecam_boot_gate_result --undefined=vmm_ecam_boot_result --undefined=vmm_air61_window_prepare --undefined=vmm_air61_window_retire $(AIR61_SERVICES_OBJ) -o $@

# Private STA image only. Retain the Air6,1 display, battery and audio objects.
build/air61-wifi/main.o: kernel/src/main.c kernel/diagnostics/air61_client_fixture.inc kernel/src/drivers/air61_present.h kernel/src/drivers/air61_tiles.h $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -DSRVROS_AIR61_HOME_DEFAULT -DSRVROS_AIR61_HOME_IDLE -DSRVROS_AIR61_SERVICES -DSRVROS_AIR61_WIFI -DSRVROS_AP_PROBE -DSRVROS_AIR61_WAKE_ONCE -DSRVROS_AIR61_PARK_ONCE -DSRVROS_AIR61_REHEARSE -DSRVROS_AIR61_FLIP_ONCE -DSRVROS_AIR61_MOTION -DSRVROS_AIR61_DESKTOP -c $< -o $@
-include build/air61-wifi/main.d
AIR61_WIFI_OBJ := $(filter-out build/air61-services/main.o,$(AIR61_SERVICES_OBJ)) build/air61-wifi/main.o $(addprefix $(BCM4360_DIR)/,bcm4360_sta.o air_bcm4360.o bcm4360_watch.o sta.o)
.PHONY: air61-wifi test-air61-wifi
test-air61-wifi: build/tests/air61-wifi$(HOST_EXE)
	$<
build/tests/air61-wifi$(HOST_EXE): tools/test_air61_wifi.c kernel/src/air61_wifi.inc kernel/src/air_bcm4360_owner.inc kernel/diagnostics/bcm4360_sta.h
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -pthread -Wall -Wextra -Werror -O2 $< -o $@
air61-wifi: build/air61-wifi/srvros.elf build/air61-home/initramfs.tar
build/air61-wifi/srvros.elf: $(AIR61_WIFI_OBJ) kernel/linker.ld tools/air_bcm4360_key.py
	@umask 077; $(PYTHON) -B tools/air_bcm4360_key.py --compiler-input | $(CC) -target x86_64-freestanding-none -x c -c - -o $(@D)/trial-key.o
	@umask 077; $(LD) $(LDFLAGS) --wrap=isr_dispatch --undefined=haswell_ecam_boot_prepare --undefined=haswell_ecam_boot_handoff --undefined=haswell_ecam_boot_retire --undefined=haswell_ecam_boot_gate_result --undefined=vmm_ecam_boot_result --undefined=vmm_air61_window_prepare --undefined=vmm_air61_window_retire $(AIR61_WIFI_OBJ) $(@D)/trial-key.o -o $@ && chmod 600 $@
.PHONY: test-air61-idle
test-core: test-air61-idle
build/air61-idle/main.o: kernel/src/main.c kernel/diagnostics/air61_client_fixture.inc kernel/src/drivers/air61_present.h kernel/src/drivers/air61_tiles.h $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -DSRVROS_AIR61_SERVICES -DSRVROS_AP_PROBE -DSRVROS_AIR61_WAKE_ONCE -DSRVROS_AIR61_PARK_ONCE -DSRVROS_AIR61_REHEARSE -DSRVROS_AIR61_FLIP_ONCE -DSRVROS_AIR61_MOTION -DSRVROS_AIR61_DESKTOP -DSRVROS_AIR61_HOME_IDLE -c $< -o $@
build/air61-idle/platform.o: kernel/diagnostics/platform_audit.c $(wildcard kernel/diagnostics/*.inc) kernel/diagnostics/haswell_wake_core.h kernel/diagnostics/haswell_park.inc kernel/diagnostics/haswell_rehearse.inc kernel/diagnostics/haswell_flip.inc kernel/diagnostics/haswell_motion.inc kernel/diagnostics/haswell_desktop.inc kernel/diagnostics/haswell_home_idle.inc kernel/src/drivers/air61_present.h kernel/src/drivers/air61_tiles.h kernel/src/drivers/intel_cache_cpu.inc $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -DSRVROS_AIR61_WAKE_ONCE -DSRVROS_AIR61_PARK_ONCE -DSRVROS_AIR61_REHEARSE -DSRVROS_AIR61_FLIP_ONCE -DSRVROS_AIR61_MOTION -DSRVROS_AIR61_DESKTOP -DSRVROS_AIR61_HOME_IDLE -c $< -o $@
AIR61_IDLE_OBJ := $(filter-out build/air61-services/main.o,$(AIR61_SERVICES_OBJ)) build/air61-idle/main.o
.PHONY: air61-idle
air61-idle: build/air61-idle/srvros.elf build/air61-home/initramfs.tar
build/air61-idle/srvros.elf: $(AIR61_IDLE_OBJ) kernel/linker.ld
	$(LD) $(LDFLAGS) --undefined=haswell_ecam_boot_prepare --undefined=haswell_ecam_boot_handoff --undefined=haswell_ecam_boot_retire --undefined=haswell_ecam_boot_gate_result --undefined=vmm_ecam_boot_result --undefined=vmm_air61_window_prepare --undefined=vmm_air61_window_retire $(AIR61_IDLE_OBJ) -o $@
build/tests/air61-idle-adapter$(HOST_EXE): kernel/src/display_present.c kernel/src/display_access.c tools/test_hsw_backing_adapter.c tools/test_platform_sample.c kernel/src/drivers/intel_gt_preflight.c kernel/src/drivers/intel_gt_firmware.c kernel/diagnostics/haswell_backing_core.c kernel/diagnostics/haswell_backing_adapter.inc kernel/diagnostics/haswell_gt.inc kernel/diagnostics/haswell_opregion.inc kernel/diagnostics/haswell_copy.inc kernel/diagnostics/haswell_flush.inc kernel/src/drivers/intel_cache_cpu.inc kernel/src/drivers/air61_present.h kernel/src/drivers/air61_tiles.h $(KERNEL_HEADERS) $(LIMINE_PROTOCOL_DIR)/.ready tools/test_air61_wake_mocks.inc kernel/diagnostics/haswell_wake.inc kernel/diagnostics/haswell_wake_core.h kernel/diagnostics/haswell_park.inc kernel/diagnostics/haswell_rehearse.inc kernel/diagnostics/haswell_flip.inc kernel/diagnostics/haswell_motion.inc kernel/diagnostics/haswell_desktop.inc kernel/diagnostics/haswell_home_idle.inc
	@mkdir -p $(@D)
	$(HOST_CC) -DSRVROS_AIR61_WAKE_ONCE -DSRVROS_AIR61_PARK_ONCE -DSRVROS_AIR61_REHEARSE -DSRVROS_AIR61_FLIP_ONCE -DSRVROS_AIR61_MOTION -DSRVROS_AIR61_DESKTOP -DSRVROS_AIR61_HOME_IDLE -std=c11 -O2 -Wall -Wextra -Werror -ffunction-sections -fdata-sections -I kernel/include -I shared/include -I $(LIMINE_PROTOCOL_DIR)/include tools/test_hsw_backing_adapter.c kernel/src/drivers/intel_gt_preflight.c kernel/src/drivers/intel_gt_firmware.c kernel/diagnostics/haswell_backing_core.c -DSRVROS_SERVICE_WINDOW_HOST_TEST kernel/src/display_present.c kernel/src/display_access.c -Wl,--gc-sections -o $@
test-air61-idle: build/tests/air61-idle-adapter$(HOST_EXE)
	$(PYTHON) -m unittest discover -s tools -p test_air61_home_idle.py
build/air61-home/initramfs.tar: Makefile $(USER_INIT) $(DESKTOP_BUNDLE_STAMPS) $(addprefix build/userspace/,$(addsuffix .elf,$(AIR61_HOME_APPS))) tools/mk_exfat_image.py tools/pack_runtime_elf.py
	@mkdir -p $(@D)/ram
	cp $(USER_INIT) $(@D)/ram/init
	$(PYTHON) tools/mk_exfat_image.py $(@D)/ram/srvros.exfat --compact-desktop $(addprefix --bundle=,$(DESKTOP_BUNDLES)) $(foreach app,$(AIR61_HOME_APPS),$(app)=build/userspace/$(app).elf)
	tar --format=ustar --owner=0 --group=0 --numeric-owner --mtime=@0 -C $(@D)/ram -cf $@ ./init ./srvros.exfat

.PHONY: test-volume-append
test-volume-append: build/tests/volume-append-host$(HOST_EXE)
	$(PYTHON) tools/test_volume_append.py --driver $<
build/tests/volume-append-host$(HOST_EXE): tools/test_volume_append.c tools/exfat_host_driver.c $(FS_CORE) $(FS_HEADERS) kernel/src/fs/exfat.c kernel/src/fs/sidecar_audit.inc kernel/src/fs/exfat_stream.inc kernel/src/block_claim.c kernel/src/vfs.c kernel/src/vfs_namespace.c $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(HOST_CC) -DSRVROS_EXFAT_HOST_TEST -std=c11 -O2 -Wall -Wextra -Werror -ffunction-sections -fdata-sections -I shared/include -I kernel/include $< $(FS_CORE) kernel/src/fs/exfat.c kernel/src/vfs.c kernel/src/vfs_namespace.c -Wl,--gc-sections -o $@

.PHONY: test-air62-efi
test-fat: test-air62-efi
.PHONY: test-air62-ext4
test-ext4: test-air62-ext4
test-air62-ext4: build/tests/air62-efi-host$(HOST_EXE)
	$(PYTHON) tools/test_air62_ext4.py $<
test-air62-efi: build/tests/air62-efi-host$(HOST_EXE)
	$(PYTHON) tools/test_air62_efi.py $<
build/tests/air62-efi-host$(HOST_EXE): tools/test_air62_efi.c kernel/src/air62_files.h tools/exfat_host_driver.c kernel/src/air62_efi.c kernel/src/air62_ext4.c kernel/src/sha256.c $(FS_CORE) $(FS_HEADERS) kernel/src/fs/exfat.c kernel/src/fs/sidecar_audit.inc kernel/src/fs/exfat_stream.inc kernel/src/block_claim.c kernel/src/vfs.c kernel/src/vfs_namespace.c $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(HOST_CC) -DSRVROS_EXFAT_HOST_TEST -std=c11 -O2 -Wall -Wextra -Werror -ffunction-sections -fdata-sections -I shared/include -I kernel/include $< kernel/src/air62_efi.c kernel/src/air62_ext4.c kernel/src/sha256.c $(FS_CORE) kernel/src/fs/exfat.c kernel/src/vfs.c kernel/src/vfs_namespace.c -Wl,--gc-sections -o $@

.PHONY: test-air72-wifi-profiles
test-air72-wifi-profiles: build/tests/air72-wifi-profiles$(HOST_EXE) build/srvros.exfat
	$< build/srvros.exfat

AIR_PROFILE_TEST_SRC := tools/test_air_bcm4360_profiles.c kernel/src/fs/exfat.c $(FS_CORE) kernel/src/vfs.c kernel/src/autotest_storage.c kernel/src/wpa2_keywrap.c kernel/src/wpa2_aes128.c
build/tests/air72-wifi-profiles$(HOST_EXE): $(AIR_PROFILE_TEST_SRC) tools/exfat_host_driver.c kernel/diagnostics/bcm4360_profiles.inc kernel/diagnostics/bcm4360_sta.h $(FS_HEADERS) $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(HOST_CC) -DSRVROS_EXFAT_HOST_TEST -std=c11 -O2 -Wall -Wextra -Werror -ffunction-sections -fdata-sections -I shared/include -I kernel/include $(AIR_PROFILE_TEST_SRC) -Wl,--gc-sections -o $@
build/tests/pro112-live$(HOST_EXE): kernel/diagnostics/pro112_live.inc kernel/diagnostics/pro112_live.h
.PHONY: test-pro112-interactive
test-pro112-interactive: build/tests/pro112-interactive$(HOST_EXE) test-pro112-apps
	$<
.PHONY: test-pro112-apps
test-pro112-apps: build/tests/pro112-apps$(HOST_EXE) test-pro112-live build/tests/pro112-delta$(HOST_EXE)
	$<
	build/tests/pro112-delta$(HOST_EXE)
build/tests/pro112-delta$(HOST_EXE): tools/test_pro112_delta.c kernel/diagnostics/pro112_delta.h kernel/diagnostics/pro112_broker_tiles.h kernel/diagnostics/pro112_live_copy.inc kernel/diagnostics/pro112_limits.h
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror $< -o $@
build/tests/pro112-interactive$(HOST_EXE) build/tests/pro112-apps$(HOST_EXE) build/tests/pro112-live$(HOST_EXE): kernel/diagnostics/pro112_limits.h tools/test_pro112_flip.inc kernel/diagnostics/pro112_live.inc kernel/diagnostics/pro112_live.h
.PHONY: test-pro112-live
test-pro112-live: build/tests/pro112-live$(HOST_EXE) test-pro112-present
	$<

.PHONY: test-pro112-present
test-pro112-present: build/tests/pro112-present$(HOST_EXE) test-pro112-broker test-pro112-immediate test-pro112-composite
	$<
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror tools/test_pro112_queue.c -o build/tests/pro112-queue$(HOST_EXE)
	build/tests/pro112-queue$(HOST_EXE)

.PHONY: test-pro112-daily
test-pro112-daily: build/tests/pro112-daily$(HOST_EXE)
	$<
build/tests/pro112-daily$(HOST_EXE): tools/test_pro112_daily.c kernel/diagnostics/pro112_pointer.inc kernel/diagnostics/pro112_pointer.h
	@mkdir -p $(@D)
	$(HOST_CC) -std=c11 -O2 -Wall -Wextra -Werror $< -o $@

# Pro12,1 isolated four-CPU VM. Never linked into a hardware stage.
build/pro121-park/probe.o: kernel/diagnostics/pro121_park_vm.c kernel/diagnostics/ap_probe.c $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -DSRVROS_AP_PROBE -mno-sse -mno-sse2 -c $< -o $@
build/pro121-park/guest.elf: build/pro121-park/probe.o build/ap-probe/entry.o kernel/linker.ld
	$(LD) $(LDFLAGS) $(filter %.o,$^) -o $@
.PHONY: vm-pro121-park
vm-pro121-park: build/pro121-park/guest.elf $(LIMINE_DIR)/BOOTX64.EFI
	$(PYTHON) tools/pro121_park_vm.py
-include build/pro121-park/probe.d

# Guarded CPU diagnostic only. Never request secondary processors in normal images.
P121_CPU := build/pro121-cpu
P121_CPU_COMMON := $(P121_EFI)/import.o $(P121_EFI)/return.o $(P121_EFI)/snapshot.o build/ap-probe/entry.o
$(P121_CPU)/fixture.o: private CPU_FLAGS := -DPRO121_CPU_FIXTURE
$(P121_CPU)/cpu.o $(P121_CPU)/fixture.o: kernel/diagnostics/pro121_cpu.c kernel/diagnostics/ap_probe.c $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -DSRVROS_AP_PROBE $(CPU_FLAGS) -mno-sse -mno-sse2 -c $< -o $@
$(P121_CPU)/%.o: kernel/diagnostics/pro121_efi_%.c kernel/diagnostics/pro121_cpu.h $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -DPRO121_CPU_PARK -Wframe-larger-than=2048 -c $< -o $@
$(P121_CPU)/native.elf: $(P121_CPU_COMMON) $(P121_CPU)/native.o $(P121_CPU)/cpu.o $(P121_EFI)/port.o $(KERNEL_OBJ) kernel/linker.ld
	$(LD) $(LDFLAGS) --entry=pro121_efi_native_start $(filter %.o,$^) -o $@
$(P121_CPU)/vm.elf: $(P121_CPU_COMMON) $(P121_CPU)/vm.o $(P121_CPU)/fixture.o $(KERNEL_OBJ) kernel/linker.ld
	$(LD) $(LDFLAGS) --entry=pro121_efi_vm_start $(filter %.o,$^) -o $@
-include $(P121_CPU)/native.d $(P121_CPU)/vm.d $(P121_CPU)/cpu.d $(P121_CPU)/fixture.d
.PHONY: vm-pro121-cpu
vm-pro121-cpu: $(P121_CPU)/vm.elf $(LIMINE_DIR)/BOOTX64.EFI
	ZIG="$(ZIG)" bash tools/pro121_efi_vm.sh --cpu
$(P121_CPU)/PROBOOT.EFI: boot/pro121-handoff/cpu.zig boot/pro121-handoff/observer.zig $(ZIG)
	@mkdir -p $(@D)
	$(ZIG) build-exe -target x86_64-uefi -O ReleaseSmall $< -femit-bin=$@
.PHONY: test-pro121-cpu
test-pro121-cpu: $(P121_CPU)/PROBOOT.EFI $(P121_CPU)/native.elf
	$(ZIG) test -O ReleaseSafe boot/pro121-handoff/cpu.zig
	PYTHONPATH=tools $(PYTHON) -m unittest test_pro121_cpu test_pro121_efi_report test_pro121_park_vm

# Parked CPU power measurement. Reuse the normal tick, idle worker and xHCI.
P121_IDLE := build/pro121-residency
P121_IDLE_BASE := $(filter-out $(P121_EFI)/return.o,$(P121_CPU_COMMON)) $(P121_IDLE)/return.o
$(P121_IDLE)/native.o $(P121_IDLE)/return.o: $(P121_IDLE)/%.o: kernel/diagnostics/pro121_efi_%.c kernel/diagnostics/pro121_cpu.h $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -DPRO121_CPU_PARK -DPRO121_PARKED_POWER -Wframe-larger-than=2048 -c $< -o $@
$(P121_IDLE)/fixture.o: private SAMPLE_FLAGS := -DPRO121_CPU_FIXTURE
$(P121_IDLE)/fixture.o $(P121_IDLE)/measure.o: kernel/diagnostics/pro121_parked_power.c kernel/diagnostics/pro121_cpu.h $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(SAMPLE_FLAGS) -Wframe-larger-than=2048 -c $< -o $@
$(P121_IDLE)/native.elf: $(P121_IDLE_BASE) $(P121_IDLE)/native.o $(P121_IDLE)/measure.o $(P121_CPU)/cpu.o $(P121_EFI)/port.o $(KERNEL_OBJ) kernel/linker.ld
	$(LD) $(LDFLAGS) --entry=pro121_efi_native_start $(filter %.o,$^) -o $@
$(P121_IDLE)/vm.elf: $(P121_IDLE_BASE) $(P121_CPU)/vm.o $(P121_IDLE)/fixture.o $(P121_CPU)/fixture.o $(KERNEL_OBJ) kernel/linker.ld
	$(LD) $(LDFLAGS) --entry=pro121_efi_vm_start $(filter %.o,$^) -o $@
-include $(P121_IDLE)/native.d $(P121_IDLE)/return.d $(P121_IDLE)/measure.d $(P121_IDLE)/fixture.d
.PHONY: vm-pro121-residency
vm-pro121-residency: $(P121_IDLE)/vm.elf $(LIMINE_DIR)/BOOTX64.EFI
	ZIG="$(ZIG)" bash tools/pro121_efi_vm.sh --residency

# Dedicated secondary-only C3 trial. The existing Broadwell peer entry
# checks each AP's monitor capabilities before it accepts deep commands.
P121_PEER := build/pro121-peer
P121_PEER_BASE := $(filter-out build/ap-probe/entry.o,$(P121_CPU_COMMON)) build/air72-peer/entry.o
$(P121_PEER)/fixture.o: private PEER_FLAGS := -DPRO121_CPU_FIXTURE
$(P121_PEER)/fixture.o $(P121_PEER)/cpu.o: kernel/diagnostics/pro121_cpu.c kernel/diagnostics/pro121_peer_c3.inc kernel/diagnostics/ap_probe.c $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -DSRVROS_AP_PROBE -DPRO121_PEER_C3 $(PEER_FLAGS) -mno-sse -mno-sse2 -c $< -o $@
$(P121_PEER)/native.o: kernel/diagnostics/pro121_efi_native.c kernel/diagnostics/pro121_cpu.h $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -DPRO121_CPU_PARK -DPRO121_PEER_C3 -Wframe-larger-than=2048 -c $< -o $@
$(P121_PEER)/native.elf: $(P121_PEER_BASE) $(P121_PEER)/native.o $(P121_PEER)/cpu.o $(P121_EFI)/port.o $(KERNEL_OBJ) kernel/linker.ld
	$(LD) $(LDFLAGS) --entry=pro121_efi_native_start $(filter %.o,$^) -o $@
$(P121_PEER)/vm.elf: $(P121_PEER_BASE) $(P121_CPU)/vm.o $(P121_PEER)/fixture.o $(KERNEL_OBJ) kernel/linker.ld
	$(LD) $(LDFLAGS) --entry=pro121_efi_vm_start $(filter %.o,$^) -o $@
-include $(P121_PEER)/native.d $(P121_PEER)/cpu.d $(P121_PEER)/fixture.d
.PHONY: vm-pro121-peer
vm-pro121-peer: $(P121_PEER)/vm.elf $(LIMINE_DIR)/BOOTX64.EFI
	ZIG="$(ZIG)" bash tools/pro121_efi_vm.sh --peer
.PHONY: test-pro121-peer
test-pro121-peer: build/tests/pro121-peer$(HOST_EXE)
	$<
	PYTHONPATH=tools $(PYTHON) -m unittest test_pro121_peer test_pro121_cpu test_pro121_efi_report
build/tests/pro121-peer$(HOST_EXE): tools/test_pro121_peer.c kernel/diagnostics/package_audit_core.c kernel/diagnostics/pro121_cpu.c kernel/diagnostics/pro121_peer_c3.inc kernel/diagnostics/ap_probe.c $(KERNEL_HEADERS) $(LIMINE_PROTOCOL_DIR)/.ready
	@mkdir -p $(@D)
	$(HOST_CC) -std=gnu11 -O2 -ffunction-sections -fdata-sections -Wl,--gc-sections -Ikernel/include -I$(LIMINE_PROTOCOL_DIR)/include $< kernel/diagnostics/package_audit_core.c -o $@

P121_WAKE := build/pro121-cpu-wake
P121_WAKE_BASE := $(filter-out build/ap-probe/entry.o $(P121_EFI)/return.o build/kernel/src/arch/x86_64/idt.c.o,$(P121_CPU_COMMON) $(KERNEL_OBJ)) build/air71-cycles/entry.o build/intel-gt-wake-check-vcs1-c3/idt.o $(P121_WAKE)/return.o
$(P121_WAKE)/return.o: kernel/diagnostics/pro121_efi_return.c $(ZIG) $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -DPRO121_CPU_WAKE -c $< -o $@
$(P121_WAKE)/fixture.o: private WAKE_FLAGS := -DPRO121_CPU_FIXTURE
$(P121_WAKE)/fixture.o $(P121_WAKE)/cpu.o: kernel/diagnostics/pro121_cpu.c kernel/diagnostics/pro121_cpu_wake.inc kernel/diagnostics/ap_probe.c $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -DSRVROS_AP_PROBE -DPRO121_CPU_WAKE $(WAKE_FLAGS) -mno-sse -mno-sse2 -c $< -o $@
$(P121_WAKE)/native.o: kernel/diagnostics/pro121_efi_native.c kernel/diagnostics/pro121_cpu.h $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -DPRO121_CPU_PARK -DPRO121_CPU_WAKE -Wframe-larger-than=2048 -c $< -o $@
$(P121_WAKE)/native.elf: $(P121_WAKE_BASE) $(P121_WAKE)/native.o $(P121_WAKE)/cpu.o $(P121_EFI)/port.o kernel/linker.ld
	$(LD) $(LDFLAGS) --entry=pro121_efi_native_start $(filter %.o,$^) -o $@
$(P121_WAKE)/vm.elf: $(P121_WAKE_BASE) $(P121_CPU)/vm.o $(P121_WAKE)/fixture.o kernel/linker.ld
	$(LD) $(LDFLAGS) --entry=pro121_efi_vm_start $(filter %.o,$^) -o $@
-include $(P121_WAKE)/return.d $(P121_WAKE)/native.d $(P121_WAKE)/cpu.d $(P121_WAKE)/fixture.d
.PHONY: vm-pro121-cpu-wake
vm-pro121-cpu-wake: $(P121_WAKE)/vm.elf $(LIMINE_DIR)/BOOTX64.EFI
	ZIG="$(ZIG)" bash tools/pro121_efi_vm.sh --cpu-wake
.PHONY: test-pro121-cpu-wake
test-pro121-cpu-wake:
	PYTHONPATH=tools $(PYTHON) -m unittest test_pro121_cpu_wake test_pro121_peer test_pro121_cpu test_pro121_efi_report

P121_CYCLES := build/pro121-cpu-cycles
$(P121_CYCLES)/fixture.o: private WAKE_FLAGS := -DPRO121_CPU_FIXTURE
$(P121_CYCLES)/fixture.o $(P121_CYCLES)/cpu.o: kernel/diagnostics/pro121_cpu.c kernel/diagnostics/pro121_cpu_wake.inc kernel/diagnostics/ap_probe.c $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -DSRVROS_AP_PROBE -DPRO121_CPU_WAKE -DPRO121_CPU_CYCLES $(WAKE_FLAGS) -mno-sse -mno-sse2 -c $< -o $@
$(P121_CYCLES)/native.o: kernel/diagnostics/pro121_efi_native.c kernel/diagnostics/pro121_cpu.h $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -DPRO121_CPU_PARK -DPRO121_CPU_WAKE -DPRO121_CPU_CYCLES -Wframe-larger-than=2048 -c $< -o $@
$(P121_CYCLES)/native.elf: $(P121_WAKE_BASE) $(P121_CYCLES)/native.o $(P121_CYCLES)/cpu.o $(P121_EFI)/port.o kernel/linker.ld
	$(LD) $(LDFLAGS) --entry=pro121_efi_native_start $(filter %.o,$^) -o $@
$(P121_CYCLES)/vm.elf: $(P121_WAKE_BASE) $(P121_CPU)/vm.o $(P121_CYCLES)/fixture.o kernel/linker.ld
	$(LD) $(LDFLAGS) --entry=pro121_efi_vm_start $(filter %.o,$^) -o $@
-include $(P121_CYCLES)/native.d $(P121_CYCLES)/cpu.d $(P121_CYCLES)/fixture.d
.PHONY: vm-pro121-cpu-cycles
vm-pro121-cpu-cycles: $(P121_CYCLES)/vm.elf $(LIMINE_DIR)/BOOTX64.EFI
	ZIG="$(ZIG)" bash tools/pro121_efi_vm.sh --cpu-cycles

P121_PAIR := build/pro121-cpu-pair
P121_PAIR_BASE := $(filter-out build/air71-cycles/entry.o,$(P121_WAKE_BASE)) $(P121_PAIR)/entry.o
$(P121_PAIR)/entry.o: kernel/diagnostics/ap_probe.S $(ZIG)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -DSRVROS_AIR71_SINGLE -DSRVROS_AIR71_CYCLES -DSRVROS_AIR72_PEER -c $< -o $@
$(P121_PAIR)/fixture.o: private WAKE_FLAGS := -DPRO121_CPU_FIXTURE
$(P121_PAIR)/fixture.o $(P121_PAIR)/cpu.o: kernel/diagnostics/pro121_cpu.c kernel/diagnostics/pro121_cpu_wake.inc kernel/diagnostics/ap_probe.c $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -DSRVROS_AP_PROBE -DPRO121_CPU_WAKE -DPRO121_CPU_CYCLES -DPRO121_CPU_PAIR $(WAKE_FLAGS) -mno-sse -mno-sse2 -c $< -o $@
$(P121_PAIR)/native.o: kernel/diagnostics/pro121_efi_native.c kernel/diagnostics/pro121_cpu.h $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -DPRO121_CPU_PARK -DPRO121_CPU_WAKE -DPRO121_CPU_CYCLES -DPRO121_CPU_PAIR -Wframe-larger-than=2048 -c $< -o $@
$(P121_PAIR)/native.elf: $(P121_PAIR_BASE) $(P121_PAIR)/native.o $(P121_PAIR)/cpu.o $(P121_EFI)/port.o kernel/linker.ld
	$(LD) $(LDFLAGS) --entry=pro121_efi_native_start $(filter %.o,$^) -o $@
$(P121_PAIR)/vm.elf: $(P121_PAIR_BASE) $(P121_CPU)/vm.o $(P121_PAIR)/fixture.o kernel/linker.ld
	$(LD) $(LDFLAGS) --entry=pro121_efi_vm_start $(filter %.o,$^) -o $@
-include $(P121_PAIR)/native.d $(P121_PAIR)/cpu.d $(P121_PAIR)/fixture.d
.PHONY: vm-pro121-cpu-pair
vm-pro121-cpu-pair: $(P121_PAIR)/vm.elf $(LIMINE_DIR)/BOOTX64.EFI
	ZIG="$(ZIG)" bash tools/pro121_efi_vm.sh --cpu-pair

P121_RTC := build/pro121-cpu-rtc
P121_RTC_BASE := $(filter-out build/kernel/src/arch/x86_64/ioapic.c.o build/intel-gt-wake-check-vcs1-c3/idt.o,$(P121_PAIR_BASE)) build/air71-allidle/idt.o $(P121_RTC)/ioapic.o
$(P121_RTC)/ioapic.o: kernel/src/arch/x86_64/ioapic.c $(ZIG) $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -DPRO121_RTC -c $< -o $@
$(P121_RTC)/fixture.o: private WAKE_FLAGS := -DPRO121_CPU_FIXTURE
$(P121_RTC)/fixture.o $(P121_RTC)/cpu.o: kernel/diagnostics/pro121_cpu.c kernel/diagnostics/pro121_cpu_wake.inc kernel/diagnostics/pro121_rtc.inc kernel/diagnostics/early_rtc.inc kernel/diagnostics/ap_probe.c $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -DSRVROS_AP_PROBE -DPRO121_CPU_WAKE -DPRO121_CPU_CYCLES -DPRO121_CPU_PAIR -DPRO121_RTC $(WAKE_FLAGS) -mno-sse -mno-sse2 -c $< -o $@
$(P121_RTC)/native.o: kernel/diagnostics/pro121_efi_native.c kernel/diagnostics/pro121_cpu.h $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -DPRO121_CPU_PARK -DPRO121_CPU_WAKE -DPRO121_CPU_CYCLES -DPRO121_CPU_PAIR -DPRO121_RTC -Wframe-larger-than=2048 -c $< -o $@
$(P121_RTC)/native.elf: $(P121_RTC_BASE) $(P121_RTC)/native.o $(P121_RTC)/cpu.o $(P121_EFI)/port.o kernel/linker.ld
	$(LD) $(LDFLAGS) --entry=pro121_efi_native_start $(filter %.o,$^) -o $@
$(P121_RTC)/vm.elf: $(P121_RTC_BASE) $(P121_CPU)/vm.o $(P121_RTC)/fixture.o kernel/linker.ld
	$(LD) $(LDFLAGS) --entry=pro121_efi_vm_start $(filter %.o,$^) -o $@
-include $(P121_RTC)/ioapic.d $(P121_RTC)/native.d $(P121_RTC)/cpu.d $(P121_RTC)/fixture.d
.PHONY: vm-pro121-cpu-rtc
vm-pro121-cpu-rtc: $(P121_RTC)/vm.elf $(LIMINE_DIR)/BOOTX64.EFI
	ZIG="$(ZIG)" bash tools/pro121_efi_vm.sh --cpu-rtc

P121_ALL := build/pro121-cpu-all
P121_ALL_BASE := $(filter-out $(P121_PAIR)/entry.o,$(P121_RTC_BASE)) build/air72-peer/entry.o
$(P121_ALL)/fixture.o: private WAKE_FLAGS := -DPRO121_CPU_FIXTURE
$(P121_ALL)/fixture.o $(P121_ALL)/cpu.o: kernel/diagnostics/pro121_cpu.c kernel/diagnostics/pro121_all.inc kernel/diagnostics/pro121_peer_c3.inc kernel/diagnostics/early_rtc.inc kernel/diagnostics/ap_probe.c $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -DSRVROS_AP_PROBE -DPRO121_PEER_C3 -DPRO121_ALL $(WAKE_FLAGS) -mno-sse -mno-sse2 -c $< -o $@
$(P121_ALL)/native.o: kernel/diagnostics/pro121_efi_native.c kernel/diagnostics/pro121_cpu.h $(ZIG) $(LIMINE_PROTOCOL_DIR)/.ready $(KERNEL_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -DPRO121_CPU_PARK -DPRO121_PEER_C3 -DPRO121_ALL -Wframe-larger-than=2048 -c $< -o $@
$(P121_ALL)/native.elf: $(P121_ALL_BASE) $(P121_ALL)/native.o $(P121_ALL)/cpu.o $(P121_EFI)/port.o kernel/linker.ld
	$(LD) $(LDFLAGS) --entry=pro121_efi_native_start $(filter %.o,$^) -o $@
$(P121_ALL)/vm.elf: $(P121_ALL_BASE) $(P121_CPU)/vm.o $(P121_ALL)/fixture.o kernel/linker.ld
	$(LD) $(LDFLAGS) --entry=pro121_efi_vm_start $(filter %.o,$^) -o $@
-include $(P121_ALL)/native.d $(P121_ALL)/cpu.d $(P121_ALL)/fixture.d
.PHONY: vm-pro121-cpu-all
vm-pro121-cpu-all: $(P121_ALL)/vm.elf $(LIMINE_DIR)/BOOTX64.EFI
	ZIG="$(ZIG)" bash tools/pro121_efi_vm.sh --cpu-all
.PHONY: test-pro121-cpu-all
test-pro121-cpu-all: test-pro121-peer test-ioapic
	PYTHONPATH=tools $(PYTHON) -m unittest test_pro121_all test_pro121_cpu_wake
