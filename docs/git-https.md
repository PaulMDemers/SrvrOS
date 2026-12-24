# Git over HTTPS on SrvrOS

The self-hosted UEFI image includes `/fat/bin/git` with libcurl,
Mbed TLS and zlib linked in. It verifies peers with the live system's
`/etc/ssl/certs/ca-certificates.crt` by default. See
[Building SrvrOS from GitHub](#building-srvros-from-github) for a
fresh build using only the live image and empty writable volumes.

The optional network-enabled developer workspace uses the same read-only UEFI
image as the [offline developer disk](devkit.md) and a separate copy of
the consolidated 1 GiB disk. The copy includes Mbed TLS 3.6.8, libcurl
8.24.0 and a Smart HTTP v0 client integrated into Git 2.56.1. Changes
on the offline and online disks are independent.

Use a trusted, nonempty SHA-1 repository. The network profile
supports anonymous HTTPS and repository-specific credentials. A clone
downloads the selected history. On fetch and pull the current client
can offer the previous remote-tracking tip of that branch so the server
can omit objects already present. If the tip is missing or the server
does not recognize it, allow space for another full pack. The client
keeps indexed packs and supports pinned submodule clones. The existing combined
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
The separate live image builds `/fat/bin/curl` with the same TLS library.
The CLI defaults to `/etc/ssl/certs/ca-certificates.crt` and accepts
`--cacert FILE` for a specific trust bundle. With this profile, curl
initialization needs entropy even for `curl -q --version`. The QEMU
self-host targets supply virtio-rng for this check even when the
guest has no network adapter.

Headers, static archives, notices and a C example are installed in
`/devkit/sdk/curl` and `/devkit/sdk/mbedtls`. See the
[libcurl](../ports/srvros/curl/PORT.md) and
[Mbed TLS](../ports/srvros/mbedtls/PORT.md) build instructions.
Use the developer compiler from the sourced environment.

## Building SrvrOS from GitHub

Start with a self-hosted UEFI image containing `/fat/bin/git`, a
network connection, a working clock and entropy. For QEMU use 3 GiB
RAM, virtio-net with DHCP and virtio-rng. The two layouts below
use fresh writable exFAT volumes. The live image supplies Git and the SDK.

### One workspace

Use a kernel with the shared 32,768-node pool. Mount a fresh 1.5 GiB
work volume (created with `tools/mk_exfat_image.py FILE --work-disk-1536m`)
at `/out` using `mount exfat virtio0 /out`. Enter
`run /fat/bin/sh` and replace REVISION with the published commit ID.

```sh
export PATH=/fat/bin:/
dhcp
export revision=REVISION
git clone --revision=$revision https://github.com/PaulMDemers/SrvrOS.git /out/os
sh /out/os/tools/selfhost/native/fetch.sh single
sh /out/os/tools/selfhost/native/prepare.sh single
sh /build/sdk/rebuild.sh usb
/build/sdk/system/mkiso export-usb
sync
```

Check each step before continuing. After reboot, remount at `/out` and
resume from `prepare.sh single`. Preserve earlier exports before writing
`/out/srvros.img`. The matching host commands are `make smoke-git-selfhost-single`
and `make run-devkit-sources-single` using the variables below.
This volume leaves room for the release cache and installed programs
alongside the checkout and image. See the [live package guide](../tools/portkit/README.md)
to build from the same source volume after a fresh boot.

### Two workspaces

For compatibility with the 8,192-file limit on older images, use
512 MiB at `/devkit` for SrvrOS and 1 GiB at `/out` for SrvrPorts and
the finished image.

From the monitor, mount both disks and start the shell.

```sh
mount exfat virtio0 /devkit
mount exfat virtio1 /out
run /fat/bin/sh
```

In the SrvrOS shell, replace REVISION with the full 40-character ID of
a published SrvrOS commit containing the native build scripts.

```sh
export PATH=/fat/bin:/
git --version
dhcp
export revision=REVISION
git clone --revision=$revision https://github.com/PaulMDemers/SrvrOS.git /devkit/os
sh /devkit/os/tools/selfhost/native/fetch.sh
```

Wait for `NATIVE_FETCH_READY`. The checkout can be quiet for many minutes.
[fetch.sh](../tools/selfhost/native/fetch.sh) follows the parent gitlinks
for SrvrApps, SrvrUI, SrvrPorts, cJSON, linenoise, zlib, Lua and One True Awk. It also clones
the pinned Limine protocol header, libarchive/bzip2 and XZ Embedded
from GitHub. The Lua and Awk trees supply native package recipes.
Use trusted repositories. The guest compiles and executes their contents.

On a fresh boot with these checkouts already present, start here.
Run each command after the previous one succeeds. Export writes
`/out/srvros.img`. Preserve any earlier image before exporting.

```sh
/fat/bin/sh /devkit/os/tools/selfhost/native/prepare.sh
/fat/bin/sh /build/sdk/rebuild.sh usb
/build/sdk/system/mkiso export-usb
sync
```

[prepare.sh](../tools/selfhost/native/prepare.sh) builds the archive
decoders and SDK generator with the live compiler. The generator
verifies the pinned release SHA-256 values before unpacking TinyCC,
GNU Make, NASM, Limine, PicoEFI, Mbed TLS, curl and Git. It stages fresh sources
under the volatile `/build/sdk`, applies the port patches and
[TinyCC compatibility patch](../tools/selfhost/native/tinycc.patch),
and derives the compile, installation and source lists. It checks the
CA bundle against the checkout's notice. This profile uses the default
disabled CA update schedule. A policy file requires separate review.

Look for `NATIVE_SDK_READY`, `SELFHOST_GIT_HTTPS`, `SELFHOST_COMPLETE`
and `USB exported`.
The guest rebuilds the toolchain, libraries, bootloaders, kernel,
userspace and initramfs. The exported file is a complete raw GPT image.
The original live USB remains unchanged.

### Automated QEMU validation

Run from a clean checkout of the published revision. Choose a new
evidence directory. The seed image is read-only.

```sh
tools/host-env.sh make smoke-git-selfhost SELFHOST_KVM=1 \
  SELFHOST_USB_IMG=build/review/selfhost-usb/srvros.img \
  GIT_SELFHOST_DIR=build/review/native-github
```

The build VM starts with two freshly formatted data disks. The
host controls QEMU, supplies the checkout revision, and checks the
result. The smoke target has no source staging prerequisite. After
shutdown it checks the project and submodule files against Git,
compares compiler output to the guest's own manifests, checks the
onboard sources and system trust, and boots the exported USB alone
without networking. A final network boot of the exported image clones
the pinned cJSON revision into RAM with no data disks attached.
It compares a curl download against the checked-out license and checks
that curl rejects the connection with an unrelated trust root.
To additionally compare every onboard input to
an existing independent SDK, pass `--reference PATH` directly to
`tools/git_selfhost_smoke.py`. This option only reads the reference
after the build VM has shut down.

To reopen the workspace, use `tools/host-env.sh make run-devkit-sources
SELFHOST_KVM=1` with the same `GIT_SELFHOST_DIR`. Mount both volumes as
above. The following dated workspaces used the previous build workflow.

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
