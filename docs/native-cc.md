# Build an app inside SrvrOS

The optional developer disk includes TinyCC 0.9.27 as `/fat/bin/cc`, the
matching C headers and runtime in `/fat/sdk`, and editable source
projects for [Hello](../examples/hello-bundle/hello.c) and
[Sketch](../userspace/apps/desksketch/desksketch.c). The ordinary system disk
does not include this SDK.

## Try the example

From the SrvrOS checkout on the Ubuntu build host, use the normal
[development setup](development.md) with GNU patch and Python 3.12 or newer.

```sh
tools/host-env.sh make -j3 all dev-image
tools/host-env.sh make run-dev
```

This QEMU session uses a snapshot of `build/srvros-dev.exfat`. **Changes
disappear when the VM exits.** Keep your project source outside the snapshot.
To work persistently, copy the developer disk once to a new file outside
`build/` and attach that copy as the writable AHCI drive instead. For example,
choose an unused disk path and run the following from the host checkout.

```sh
cp -n build/srvros-dev.exfat "$HOME/srvros-work.exfat"
tools/host-env.sh python3 tools/qemu_run.py --display-device std -- \
  -M q35 -m 512M -boot d -serial stdio -no-reboot \
  -drive "if=none,id=work,file=$HOME/srvros-work.exfat,format=raw" \
  -device ich9-ahci,id=ahci -device ide-hd,drive=work,bus=ahci.0
```

Keep that disk paired with the build that created it. A later build can
change the ABI. Copy your projects to a fresh developer disk before upgrading.

At the guest monitor enter `run /fat/bin/deskd`, then open Terminal.

```sh
cd /fat/sdk/hello
make check
srvapp open ./Hello.app
```

The [guest Makefile](../examples/hello-bundle/Makefile) compiles `hello.c` to
an object, links it into `Hello.app/Contents/bin/hello`, copies the manifest
and greeting, and validates the finished bundle with `srvapp inspect`.
The check runs the entry with `--check` and prints the greeting loaded through
the bundle resource API. The desktop launch displays it in a window.

Close the window, edit `greeting.txt` or `hello.c`, and use `make open` to
rebuild and launch. When starting another project, change the ID and name in
[manifest.json](../examples/hello-bundle/manifest.json) and keep the entry path
in sync with your Makefile. See [application bundles](application-bundles.md)
for profile installation, resource paths and desktop identity.

## Build the SrvrApps Sketch bundle

From Terminal on the developer disk, run

```sh
cd /fat/sdk/desksketch
make open
```

The [guest Makefile](../userspace/apps/desksketch/Makefile) builds the same
`desksketch.c` that the system image uses. The SDK supplies startup code,
libc, desktop support and SrvrUI. The source directory starts with the
Makefile, C file and two bundle inputs. Guest `cc` produces `desksketch.o`
and links `Sketch.app/Contents/bin/sketch`. Guest `cp` stages the original
manifest and `resources/welcome.txt`. The recipe validates the bundle
with `srvapp inspect` before requesting the desktop launch.

Use `make` alone to build and inspect without launching. To try a change,
close Sketch, edit the C source or `bundle/welcome.txt`, then run `make open`
again. The recipe rebuilds every time. To launch the last successful build
without recompiling, run `srvapp open ./Sketch.app` in the project directory.

The app retains its release ID `srvros.sketch`. Use the local path for
testing. ID lookup selects the installed system copy. The build leaves
`/fat/apps/Sketch.app` untouched.

## Rebuild TinyCC and the C libraries in SrvrOS

Start in a fresh Terminal on the developer disk. The first `make` uses the
seed compiler at `/fat/bin/cc`. It assembles startup code and builds libc,
the desktop runtime, SrvrUI rendering and widgets, and TinyCC's runtime
helpers from the sources under `/fat/sdk/bootstrap`. It then builds TinyCC
itself and links it against the new `runtime.o`. This step never links in
`/fat/sdk/runtime.o`.

```sh
cd /fat/sdk/bootstrap
make
export CC_PREFIX=/fat/sdk/bootstrap/
cd /fat/sdk/desksketch
make open
```

Check for the compiler version at the end of the first build. Sketch's two
compiler commands should both start with `/fat/sdk/bootstrap/cc`. That
compiler uses `/fat/sdk/bootstrap/runtime.o` for every normal link. The
`CC_PREFIX` setting includes the trailing slash and applies to these guest
Makefiles. Use `unset CC_PREFIX` to return to the seed, or invoke
`/fat/sdk/bootstrap/cc` directly for other projects.

For a second compiler generation, run the following **after** the first
bootstrap, before building Sketch. It keeps the first compiler in a separate
directory while it rebuilds all the libraries and links its successor.

```sh
cd /fat/sdk/bootstrap
mkdir -p stage1
cp cc stage1/cc
cp runtime.o stage1/runtime.o
export CC_PREFIX=/fat/sdk/bootstrap/stage1/
make
cmp stage1/cc cc
cmp stage1/runtime.o runtime.o
export CC_PREFIX=/fat/sdk/bootstrap/
```

Both comparisons should finish silently. A clean bootstrap takes several
minutes under software emulation. The host still prepares the boot image,
seed compiler, headers and adapted sources. The guest build covers the
static x86-64 C toolchain for apps. See the separate [kernel developer
disk](native-kernel.md) to build and boot a Q35 kernel with this compiler.
The build utilities, C++ runtime and dynamic linking remain outside the
compiler bootstrap.

## Compile other C programs

```sh
cc -o hello hello.c
cc -Iinclude -DDEBUG=1 -c -o util.o util.c
cc -o myapp main.c util.o
```

Use trusted source and object files. The driver takes an explicit output
path and accepts multiple C or TinyCC object inputs. It stages output next
to the destination and replaces it only after a successful link or compile.
Use `-r` to combine C, preprocessed assembly (`.S`) and object inputs into
a relocatable object. Normal executables include the entire runtime and
widget code. Use `-nostdlib` only when supplying the complete startup and
runtime explicitly.

## Regression checks

Run `make test-native-cc` on the host, then `make smoke-native-cc` for a
disposable Q35 guest. Inspect `build/review/native-cc/serial.log` and
`hello.ppm`. The [port notes](../ports/srvros/tinycc/PORT.md) describe
the source archive, linker changes and limitations.

For Sketch, use `make test-sketch-app` for the host behavior checks and
`make smoke-native-sketch` for the end-to-end Terminal test. The latter needs
Pillow and a disposable copy of the developer disk. It compares the staged
sources with SrvrApps, types `make open` in Terminal, checks the launch path
and resource log, and verifies every pixel of a BMP saved after undo and redo.
It also checks the original installed executable and runs guest fsck.
Look under `build/review/native-sketch/` for the extracted `Sketch.app`,
`build.png`, `drawing.png`, `native-sketch.bmp` and `serial.log`.

For the full bootstrap test, run `make smoke-native-bootstrap`. The test moves
the seed runtime aside on a private disk, builds a compiler and runtime in
SrvrOS, moves the seed compiler aside, and rebuilds both with the first guest
compiler. It compares the two generations byte for byte and exercises the
same Sketch workflow with the second one. The disk, serial log, compiler,
runtime, bundle and screenshots are under `build/review/native-bootstrap/`.
