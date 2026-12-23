# Git over HTTPS on SrvrOS

The network-enabled developer workspace uses the same read-only UEFI
image as the [offline developer disk](devkit.md) and a separate copy of
the consolidated 1 GiB disk. The copy includes Mbed TLS 3.6.8, libcurl
8.24.0 and a Smart HTTP v0 client integrated into Git 2.56.1. Changes
on the offline and online disks are independent.

Use a trusted, nonempty SHA-1 repository. The network profile
supports anonymous HTTPS and repository-specific credentials. It fetches
one complete branch history at a time. New builds keep indexed packs and
support pinned submodule clones. The existing combined
disk has room for fewer than 1,000 additional files, including directories,
Git objects, refs and checked-out files. A fresh HTTPS build volume has
more file slots. For full source trees use the
[source build workspace](#building-srvros-from-github). SSH, LFS,
redirects, proxies and arbitrary refspecs are
outside this profile.

## Private GitHub repositories

Use a trusted, single-user guest. Create a short-lived
[fine-grained personal access token](https://docs.github.com/en/authentication/keeping-your-account-and-data-secure/managing-your-personal-access-tokens)
limited to the selected repository with Contents read and write. Branch
rules and organization approvals still apply. GitHub uses the token as
the HTTPS password. Keep it out of chat, the shell, repository URLs and
Git config.

Run the following on Linux from the SrvrOS checkout. Replace OWNER,
REPOSITORY and USERNAME. This launcher defaults to the new combined disk
at `.local/devkit/github.exfat`. Use `--volume PATH` to select another
Git 2.56.1 disk. It prompts with echo disabled and supplies the credential
through a temporary, read-only RAM volume. Only the project and toolchain
disk persists. The launcher does not use a saved GitHub CLI login.

```sh
python3 tools/run_git_private.py OWNER/REPOSITORY USERNAME --kvm
```

At the SrvrOS monitor, check that the first mount is writable and the
second is read-only.

```text
mount exfat virtio0 /devkit
mount exfat virtio1 /auth
run /fat/bin/deskd
```

In Terminal, set the credential path and clone using the exact HTTPS URL.
The example below fast-forwards the current branch and pushes any local
commits to its tracking branch. Configure `user.name` and `user.email`
and commit any desired changes before pushing.

```sh
source /devkit/sdk/env.sh
dhcp
export SRVR_GIT_CREDENTIAL_FILE=/auth/sdk/remote
mkdir -p /devkit/projects
cd /devkit/projects
git clone https://github.com/OWNER/REPOSITORY.git
cd REPOSITORY
git fetch
git pull --ff-only
git push
```

On later boots, reuse the checkout and omit the clone. The file contains
the exact URL, login and token. Other programs in this guest can read that
file. The URL check prevents accidental forwarding by this Git client but
doesn't restrict a token's actual account permissions. Avoid running
untrusted code in the session. Leave the desktop, run `fsck /devkit`
and `sync`, and shut the VM down when finished. This closes the RAM
volume. As with other process memory, a host may swap its contents.

## Anonymous HTTPS

Run from the SrvrOS checkout on Linux with KVM.

```sh
tools/host-env.sh make run-devkit-https SELFHOST_KVM=1 HTTPS_VOLUME=.local/devkit/github.exfat
```

At the monitor, verify the mount reports `mode=rw` and start the desktop.

```text
mount exfat virtio0 /devkit
run /fat/bin/deskd
```

In Terminal run the following commands. Replace the example URL with
your own trusted server. The remote must allow the requested operation.
A clone requires a new directory. The example assumes the server
advertises main as its default branch.

```sh
source /devkit/sdk/env.sh
dhcp
mkdir -p /devkit/projects
cd /devkit/projects
git clone https://git.example.org/project.git
cd project
git fetch
git pull
git log --oneline -5
```

Configure your name and email in the new repository before committing.
After committing and reviewing your changes, `git push` publishes the
current tracking branch. The explicit forms are `git fetch origin`,
`git pull --ff-only origin main` and `git push origin main`. Pull only
fast-forwards and push refuses to replace newer remote history. See the
[Git profile](../ports/srvros/git/PORT.md#optional-smart-https-client)
for limits on object counts, pack sizes and branches. On shutdown leave
the desktop, check `fsck /devkit` and run `sync`.

### Transport and trust

The network target adds QEMU user networking with a virtio-net
adapter plus virtio RNG. It enables outbound IPv4 connections and
provides no inbound port forwarding. Use `make run-devkit-all` for
the original offline workspace. Both launchers use the local UEFI image
at `.local/devkit/srvros.img`. The existing network target defaults to the earlier
`.local/devkit/https.exfat`. Set `HTTPS_VOLUME` as above for Git 2.56.1.

The default trust store is a snapshot of the build host's public CA
bundle at staging time. For a private CA, copy its public PEM file to a
trusted path on the disk and set `GIT_SSL_CAINFO` to that path in the
shell. Do not copy signing keys. The time and CA trust store need to
be current. The diagnostic `httpsget URL /devkit/sdk/certs.pem` uses
the same libcurl and Mbed TLS stack. This is a small GET/POST probe.
The full curl command-line interface is outside this profile.

Headers, static archives, notices and a C example are installed in
`/devkit/sdk/curl` and `/devkit/sdk/mbedtls`. See the
[libcurl](../ports/srvros/curl/PORT.md) and
[Mbed TLS](../ports/srvros/mbedtls/PORT.md) build instructions.
Use the developer compiler from the sourced environment.

## Building SrvrOS from GitHub

The opt-in build uses anonymous HTTPS and a fresh pair of persistent
exFAT disks. It requires the matched self-hosting USB seed, its SDK,
and the local Git objects for the pinned releases, including the
submodules below. Use a new evidence directory and allow several GiB
of free space. From the matched SrvrOS checkout on Linux, run

```sh
tools/host-env.sh make smoke-git-selfhost SELFHOST_KVM=1 SELFHOST_USB_IMG=.local/devkit/srvros.img
```

The default output is `build/review/git-selfhost`. Set
`GIT_SELFHOST_DIR` to select another directory. The host stages the
source kit for the HTTPS client, public trust roots, and a source
adaptation plan. Inside SrvrOS the first VM builds the client and
downloads full Git histories reachable from the following commits.

| Checkout | Revision | Guest directory |
| --- | --- | --- |
| SrvrOS | `63acb62eb0826ed156744b6cc8fe0abe8270f736` | `/devkit/os` |
| SrvrApps | `6815962d` | `/devkit/os/userspace/apps` |
| SrvrUI | `29001462` | `/devkit/os/userspace/widgets` |
| SrvrPorts | `88f7a4c4` | `/out/ports` |
| cJSON, linenoise, zlib | SrvrPorts gitlinks | `/out/ports/upstream/` |

The SrvrOS pin includes the app update, dependency management and package
cleanup changes that followed the CA and catalog refresh builds documented below.
The guest first builds the streaming Git client from a source kit
staged from the same SrvrPorts revision that SrvrOS pins. It then
clones SrvrOS from GitHub. Each parent commit supplies its child
revisions and URLs. Git initializes one fresh path at a time, including
only the nested dependencies used by the build. For example, in
`/devkit/os` the SrvrPorts command is
`git submodule update --init --directory=/out/ports ports`. The two
volumes keep each working tree within the per-mount entry limit.
Large checkouts can take many minutes without a new serial message.

The guest uses the streaming HTTPS profile to write incoming packs to
temporary files. It checks each pack before installing it. The checkout
streams large blobs through the exFAT append API. The harness checks
the guest's `git hash-object` results for the GCC, GDB and Python source
archives against the blobs recorded in SrvrPorts. Older installed Git
clients need a rebuild to use this path.

The host [checkout.py](../tools/selfhost/checkout.py) script compares
the pinned blobs with the staged SDK and emits copy ranges and inserted
bytes for the SDK's source adaptations. In the guest,
[checkout.c](../tools/selfhost/checkout.c) reads the cloned files,
applies the edits and checks sizes and CRCs before writing each file
under volatile `/build/sdk`. This includes the kernel, applications,
USB installer code, build recipes and image writers. The cloned trees
stay intact. The harness copies the bootstrap Makefile so the seed
compiler uses the new SDK headers during its first pass. It also copies
the kernel sources list, userspace commands, installation manifest,
SDK inputs list and CA service settings
to update older seeds. The seed provides a running OS, bootstrap compiler
and prepared sources for tools including TinyCC and Limine.

The package manager and CA worker share the Mbed TLS source kit used
to build Git. The guest checks the source files during preparation and
recompiles them with the rebuilt toolchain. The package manager reads
the [system CA bundle](software-packages.md#background-trust-refresh)
from the SrvrOS checkout. Git continues to use its separate SDK bundle.

The guest rebuilds the compiler and libraries, bootloaders, kernel,
userspace and initramfs, then writes the GPT USB image to
`/out/srvros.img`. After shutdown, the host verifies each checked-out file
against its committed blob, extracts the image unmodified and boots it
offline in a second UEFI VM with neither source disk attached. The test
compares the installed trust files and onboard SDK with the staged inputs,
checks the CA service configuration and exercises the catalog controls
in a temporary profile. It does not contact an update server. See
`serial.log` and `boot/serial.log` in the evidence directory.

To return to the source workspace, run
`tools/host-env.sh make run-devkit-sources SELFHOST_KVM=1` with the
same `GIT_SELFHOST_DIR`. From the monitor, run

```sh
mount exfat virtio0 /devkit
mount exfat virtio1 /out
run /fat/bin/sh
```

In the shell, use the existing checkouts for another matched build.
The preparation step expects unchanged inputs and overwrites volatile
SDK files. It verifies the resulting sizes and CRCs.

```sh
source /devkit/sdk/env.sh
/devkit/apply-sdk /devkit/sdk/checkout.edits
cp /devkit/sdk/checkout.Makefile /build/sdk/bootstrap/Makefile
cp /devkit/sdk/checkout.sources /build/sdk/kernel/sources
cp /devkit/sdk/checkout.commands /build/sdk/system/commands
cp /devkit/sdk/checkout.inputs /build/sdk/system/inputs
cp /devkit/sdk/checkout.files /build/sdk/system/files
cp /devkit/sdk/checkout.ca-refresh.svc /build/sdk/system/ca-refresh.svc
/fat/bin/sh /build/sdk/rebuild.sh usb
```

The result is `/build/sdk/system/srvros.img`. The export command
`/build/sdk/system/mkiso export-usb` needs a free destination name.
Preserve or rename the previous `/out/srvros.img` before exporting again.
Exit the shell and run `sync` at the monitor before closing the VM.

### Verified workspace

On 2026-12-22 two fresh Q35 KVM builds cloned SrvrOS `5419d5b93`
and the six pinned submodules above. Each verified 11,312 Git blobs.
The first used the merged build recipes. Its image booted but omitted
the system trust snapshot and CA worker, and `srvpkg` lacked HTTPS.
That baseline remains in `.local/devkit/baseline-5419d5b93`.

The second run booted that baseline, cloned the same revisions again
and applied the updated self-host build recipes. It prepared 1,710
checkout inputs and 250 Mbed TLS inputs, ran 253 kernel and 132
userspace commands and exported a 208 MiB UEFI USB image with SHA-256
`895c38e97ddcf312bb6ff965fdec6b8be300377a4769f6c4366238bf0dc701f1`.
Both source disks passed guest and host filesystem checks. All 2,486
onboard SDK files matched the staged inputs.

The image booted offline, validated the CA service configuration,
compiled and ran C and opened Terminal and Sketch. A separate boot of
the same image rejected a local HTTPS mirror's untrusted certificate.
After the test profile selected the mirror's public CA, desktop login
refreshed the signed catalog from generation 1 to 2 without installing
packages. The service stayed disabled on the saved image because no
CA update policy was provisioned.

The saved image also built a disposable child with a local test CA and
an explicit update policy. Its worker retried after an unavailable
timestamp, activated the signed CA generation once, scheduled the next
check for six hours later and stopped on disable. The test CA and policy
were confined to that fixture. Both saved source volumes reopened
read-write in a separate VM using temporary disk snapshots.

To reopen the workspace on the development machine, run

```sh
tools/host-env.sh make run-devkit-sources SELFHOST_KVM=1 GIT_SELFHOST_DIR=.local/devkit/validated-5419d5b93
```

### Streaming Git validation

On 2026-12-22 the guest booted the previous `merged-sources` image and
cloned SrvrOS `0b5f15296` and the six submodule revisions listed above
over HTTPS. The SrvrPorts pack
was 155,326,405 bytes. All 11,304 checked-out files matched their Git
blobs. The guest prepared 1,704 SDK inputs from 29,327,712 source bytes,
ran all 253 kernel and 113 userspace commands and exported a 208 MiB
UEFI USB image. Both source volumes passed guest and host checks.
The exported image has SHA-256
`42d71e122635e469a1a32c3047ce18bfd719f14062a6d3dbec538b83f9df7a5f`.

An offline QEMU boot from this image compiled and ran a C program,
launched Terminal and opened Sketch with its welcome resource.
The development machine retains the image, both source disks, logs
and screenshots in the directory used by this command.

```sh
tools/host-env.sh make run-devkit-sources SELFHOST_KVM=1 GIT_SELFHOST_DIR=.local/devkit/validated-0b5f15296
```

### Previous seed

The earlier 2026-12-22 validation used SrvrOS `3f191f990` and SrvrUI `4c05fc09`
before the package repository changes. The guest downloaded seven packs, including the
155,307,064-byte SrvrPorts pack. All 11,296 checked-out files matched
their Git blobs. The guest prepared 1,699 SDK inputs using 29,292,748
bytes copied from the checkouts and ran all 253 kernel and 112 userspace
manifest commands. The 208 MiB image had SHA-256
`a13ad0f172bd0986b4274a4e2ace8316ba90e333059f84ed967cf94b7a40470e`.
An offline QEMU boot compiled and ran a C program and launched Sketch
with its bundled resource. Both writable source volumes passed guest
and host filesystem checks.

A persistent copy on the development machine is available with

```sh
tools/host-env.sh make run-devkit-sources SELFHOST_KVM=1 GIT_SELFHOST_DIR=.local/devkit/merged-sources
```

The earlier `.local/devkit/sources` workspace uses the pre-merge revisions
and client. Its image has SHA-256
`7ee7f13b7a7c83820f81af3d2b0d936f2f994ae689a4f54ef855200a52b5aa09`.

## Repeat the test

Use fresh output directories. Linux host prerequisites include Python 3,
OpenSSL CLI, Git with http-backend, exfatprogs and the normal SrvrOS QEMU
tooling. The host Git command creates an isolated bare repository, commits
test data and serves Smart HTTP on 127.0.0.1 through a temporary TLS
server. The public test CA goes into volatile guest storage. A temporary
read-only volume supplies a random test credential. The private keys and the test server disappear at shutdown.

```sh
tools/host-env.sh make smoke-git-https SELFHOST_KVM=1 \
  SELFHOST_USB_IMG=.local/devkit/srvros.img \
  HTTPS_EVIDENCE=build/review/git-https
```

The guest builds its developer compiler, TLS libraries, libcurl, probe
and Git. It checks certificate and name rejection, anonymous denial,
credential URL matching, authenticated clone, fetch tracking without
changing HEAD, fast-forward pull, push and stale push refusal. The server
checks the new commit, its parent and contents with system Git and runs
`git fsck --strict --full`. The guest reopens the checkout after reboot.
The checkout's remote URL is temporary and will no longer work.
The local test used a default Debian-style CA bundle. For other systems
override `HTTPS_CA` with a public PEM bundle.

To repeat just the portable Git checks with a host C compiler and Linux
libcurl.so.4 run `python3 tools/test_git_https.py`. To create a source
disk for manual builds after `make selfhost-sources`, run
`python3 tools/devkit/https.py build/https-src.exfat`. Attach it with
`HTTPS_VOLUME=build/https-src.exfat`, mount it at `/devkit` and run
`run /fat/bin/sh /devkit/sdk/build.sh` at the monitor.

### Install on the consolidated disk

Use a previous successful 24-package smoke image and the matching
native HTTPS build. The installer copies the offline image, attaches
a temporary package volume and performs the installation inside
SrvrOS. It verifies the SDK, installed files and filesystem. The second
test uses a private copy of just the new disk. Keep the working copy
outside `build/` so that `make distclean` preserves it.

```sh
python3 tools/install_devkit_https.py .local/devkit/srvros.img \
  build/review/devkit-all/work.exfat build/review/git-https/work.exfat \
  build/review/git-combined --kvm
python3 tools/git_https_smoke.py .local/devkit/srvros.img \
  build/review/git-combined-check --kvm \
  --installed build/review/git-combined/work.exfat
```

Copy `build/review/git-combined/work.exfat` to a **new** working file
and launch with `HTTPS_VOLUME` set to that file. The local-only Git is
retained as `/devkit/sdk/bin/git-local`. The original Git build recipe
on the combined disk still targets the offline profile. Rebuilding
that recipe replaces the network client. Use the dedicated HTTPS
source disk for a fresh network build.

## Opt-in private GitHub check

`tools/git_github_smoke.py` is a separate live test for an **owned,
disposable private repository** named `OWNER/srvros-https-test-XXXXXXXXXX`
with ten lowercase hex digits, initialized on main. Running it writes
two commits to that repository. It uses the active GitHub CLI credential,
which can have broader permissions than a single repository. Only run
it with an explicitly authorized login and trusted boot image, disk and
host. Use a fresh evidence directory for each run.

```sh
python3 tools/git_github_smoke.py .local/devkit/srvros.img \
  .local/devkit/github.exfat build/review/private-check --kvm \
  --write-private-test-repo OWNER/srvros-https-test-XXXXXXXXXX
```

The test copies the disk, uses a private Unix serial socket without a
transcript and boots the UEFI image. SrvrOS must first receive an
anonymous denial, then clone over verified TLS. The host adds a test
file through the GitHub API so the guest can fetch without moving HEAD,
fast-forward and verify the file. SrvrOS commits a second file and pushes.
The host checks the resulting GitHub commit ID, parent and file contents.
The credential volume closes on VM exit. The copied disk retains the test
checkout, so treat the evidence directory as private.
