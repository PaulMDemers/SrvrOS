# Build a Q35 kernel inside SrvrOS

The kernel developer disk adds a source project under `/fat/sdk/kernel`
to the [C developer disk](native-cc.md). This is an experimental x86-64
QEMU target. Keep it off physical boot media and use trusted local sources.

## Build and boot in two VMs

From the matched SrvrOS checkout, use the [host setup](development.md)
and run the following commands separately.

```sh
tools/host-env.sh make -j3 all kernel-dev-image
tools/host-env.sh make smoke-native-kernel
```

The first VM starts the normal kernel on a disposable copy of
`build/srvros-kernel.exfat`. In that session the test moves the seed runtime
aside, rebuilds the C libraries and TinyCC, and moves the seed compiler
aside. The rebuilt compiler creates `kbuild` and compiles the kernel.
`kbuild` links `/fat/sdk/kernel/srvros.elf` directly from the guest objects.
Expect several minutes of compiler output on the serial console.

The host copies the ELF unchanged into a Limine ISO alongside the existing
initramfs. The test extracts the kernel from the finished ISO and compares
its bytes before booting the second VM. It checks for the guest build
marker, the monitor prompt, successful execution of `/fat/bin/uname -a`,
and clean filesystem checks in both sessions.

The test writes into `build/review/native-kernel/`. Keep a separate copy
before running another test or cleaning the build tree.

| Output | Contents |
| --- | --- |
| `guest.exfat` | Guest compiler, sources, objects and linked kernel |
| `srvros.elf` | Exact kernel extracted from the guest |
| `srvros-native.iso` | Tested Q35 boot image |
| `build/serial.log` | Bootstrap, compiler invocations and link result |
| `boot/serial.log` | New kernel boot and userspace checks |

After the test, run `tools/host-env.sh make run-native-kernel` to boot the
kernel from that disk interactively with a temporary write snapshot.

## Build by hand in a persistent session

Start with an unused disk path. Keep this copy paired with the source
revision and boot image used to create it.

```sh
cp -n build/srvros-kernel.exfat "$HOME/srvros-kernel-work.exfat"
tools/host-env.sh python3 tools/qemu_run.py --display-device std -- \
  -M q35 -smp 1 -m 512M -boot d -serial stdio -no-reboot \
  -drive "if=none,id=work,file=$HOME/srvros-kernel-work.exfat,format=raw" \
  -device ich9-ahci,id=ahci -device ide-hd,drive=work,bus=ahci.0 \
  -device qemu-xhci,id=xhci -device usb-kbd,bus=xhci.0
```

At the monitor enter `run /fat/bin/sh`. In that shell, run

```sh
cd /fat/sdk/bootstrap
make
cd /fat/sdk/kernel
make
```

Check for the compiler version followed by the kernel compile list and
`LD srvros.elf`. The second Makefile selects the guest-built compiler by
absolute path. A plain `make` rebuilds all objects. Use `make link` only to
relink a complete set of matching objects after a linker edit. After the
shell has returned, exit the shell and close the VM before using its disk
in another session. From the host, run

```sh
tools/host-env.sh make run-native-kernel NATIVE_KERNEL_DISK="$HOME/srvros-kernel-work.exfat"
```

This reads your kernel from the persistent disk and boots with a snapshot.
Changes in this second session disappear on exit.

## Scope of the port

[Source staging](../tools/native_kernel/stage.py) uses the normal kernel
and uACPI input lists. The host supplies source adaptations, headers, the
initial seed toolchain and the boot environment. The guest performs all
kernel compilation, assembly, relocation and ELF generation. This workflow
does not rebuild the bootloader, kernel developer disk or initramfs inside
SrvrOS.
For a guest-built live CD including userspace and initramfs, use the
[system developer disk](native-system.md).

* The guest uses TinyCC's `-mno-sse` to avoid touching vector registers in
  early variadic console calls. The [compatibility header](../tools/native_kernel/kcompat.h)
  and [assembly routines](../tools/native_kernel/abi.S) implement the
  compiler builtins and instructions used by this profile. The xHCI
  initializers write directly into their destination to limit stack use.
* The [linker](../tools/native_kernel/kbuild.c) handles the matched static
  objects and four load segments at `0xffffffff80000000`. It places Limine
  markers around the requests, resolves the uACPI notification wrapper,
  and emits an executable without a debug symbol table. It is specific to
  this build and does not parse general linker scripts or libraries.
* The mixed-mode firmware sleep trampoline is unsupported. The Q35 profile
  [declines S3 requests](../tools/native_kernel/no_s3.c). It omits three
  unused Broadwell diagnostic units normally removed by section garbage
  collection. Hardware sleep, native GPU diagnostics and physical boot
  are outside this test.
