# Apple Silicon macOS build host

## Account-owned console profile migration

The `device/apple-silicon/account-owned-console-migration` branch starts from
main `77893321a`. It extracts the console import and recovery from draft
[SrvrOS #550](https://github.com/PaulMDemers/SrvrOS/pull/550). The checked
filesystem operations and the console profile command are in SrvrOS. The
published Ports, Apps, and UI pins come from the base.

Build the standard image and the `build/userspace/test_local_signin_session.elf`
diagnostic. Run `tools/local_signin_smoke.py --account-profile-only` with the
local x86_64 OVMF templates. The fixture uses one disposable installed disk
and two accounts to verify reviewed input, interrupted copy, recovery,
ownership and exact bytes after reboot. The [console profile guide](../portable-profiles.md#import-into-a-signed-in-console-account)
describes the operator workflow. The production desktop supervisor and
graphical Profiles app remain tracked in #550.

## Installed console authentication

`device/apple-silicon/installed-console-auth` qualified clean source
`9ef1de427f0310c5bcf84b7122a9ed5060f89e8c` on main `ddc37b8f`. The
identity-bound installer generated a normal EFI entry for console sign-in
and an administrator-controlled recovery configuration for the same root.
The [installation guide](../disk-installation.md#install-with-console-sign-in)
describes first enrollment and recovery.

All 34 host installer, inspection, and recovery tests passed, along with
the macOS cross-build, local-auth crypto test, and docs check. The full
`tools/local_signin_smoke.py` run passed 21 cases on a single disposable
QEMU installation. The normal EFI entry reached sign-in after enrollment.
Missing and malformed stores stopped before the login prompt or privileged
monitor. Explicit recovery restored the exact committed store. On the next
normal boot, both users read their original private file bytes with their
original owners and mode `0600`. Cross-user reads, writes, and metadata
lookups were denied in both directions. The suite also passed the existing
interrupted reset, interrupted re-enable, and account-store cleanup cases.

The local evidence is `build/review/local-signin/proof-oxkr51qv/receipt.json`
(SHA-256 `0af1cd3197bfacac60a52f7fdcbc4b3ed0ed2f6baf73f4e8c5c46e5eee9a6818`).
The stopped disk and EFI hashes were independently checked. Qualification
covers the disposable VM and simulated interruption cases.

## Console account-store recovery

`device/apple-silicon/console-account-recovery` starts from `1f4f73b3`.
The scope is read-only administrator inspection and explicit cleanup of
pending console account transactions. It builds on the reset and re-enable
checkpoints from #529 and #532. Qualification uses one disposable installed
VM to check committed-store preservation, live-update and malformed-store
refusals, and both users' file permissions after reboot.

Boot the installed disk with `srvros.auth=recovery` and inspect the store
with `run /fat/bin/local-enroll recover-store`. This reports the committed
account names and enabled states, plus the presence of staged data and the
transaction lock.

After inspecting a known interrupted update, run
`run /fat/bin/local-enroll recover-store --clear-pending`. The command
validates the committed store and pending markers, excludes live account
updates, and discards staged data before clearing the lock. The committed
account file remains byte-for-byte intact. If validation fails, leave the
pending state in place and resolve the account-store or filesystem problem
in recovery. Reboot using `srvros.auth=local` to use the committed account
state.

Runtime `58115385` on main `b5187cdd` passed the matched build,
authentication crypto checks, and all 19 sign-in cases on one disposable
installed QEMU disk. The inspection check waited for startup metadata
activity to settle, then compared the paused data partition and QEMU write
counters around the command. Inspection reported committed account state and
marker presence with zero block writes. Explicit cleanup preserved the
committed bytes before and after replacement for both reset and re-enable.
Both recovery modes refused a live writer and a malformed committed store
without writing. After reboot, both users retained exact file contents,
ownership, modes, and cross-user restrictions. The receipt and logs are
under `build/review/local-signin/proof-ddwd5970/`.

Merge review integrated #535 and rebuilt runtime `9e313cb3` on main
`e77f468f`. The process, syscall, crypto, and documentation checks passed.
All 19 cases passed again on one fresh disposable installation. The
matching receipt and logs are under
`build/review/local-signin/proof-15bvpps6/`.

## Re-enable suspended console accounts

`device/apple-silicon/console-account-enable` starts from `66fbf299`.
The scope is administrator re-enabling through the installed recovery
console and the locked local account store qualified by #529. The checkpoint
is restored access after reboot, unchanged file bytes and permissions for
both users, and recovery from a process interruption on either side of
account-store replacement on one disposable installation.

From the `srvros.auth=recovery` administrator console, run
`run /fat/bin/local-enroll enable NAME`, then reboot with
`srvros.auth=local`. The account keeps its current password, numeric
identity, and private home. A password reset performed while suspended
takes effect at sign-in after an explicit enable.

If enable was interrupted, reboot into explicit recovery and use
[account-store recovery](#console-account-store-recovery). Keep the
committed account store. If replacement had yet to occur, the account
will stay suspended until the administrator retries enable. If replacement
completed, clearing the pending markers lets the committed enabled state take
effect.

Runtime `0e2e377a` passed the matched build, authentication crypto checks and
all 17 sign-in cases on one disposable installed QEMU disk. Stock enable
changed only the enabled flag and restored access after reboot with the
password set while suspended. The diagnostic process stopped on each side
of account-store replacement. Pending markers blocked both users until
administrator recovery. The before-replacement case required an explicit
enable retry. Both users retained exact file bytes, owners and modes after
reboot, and cross-user access remained denied. The matched receipt and logs
are under `build/review/local-signin/proof-e3nhqeyz/`.

## Console password reset

`device/apple-silicon/console-password-reset` starts from `54b1596c`.
The scope covers the administrator enrollment command, account-store
replacement and its one-VM proof. The checkpoint is a password reset
on the same enrolled identity, both users' file bytes and permissions
after reboot, and recovery from an interruption on either side of
account-store replacement. It uses the recovery boot, account lock and
strict installed-root admission already qualified by #512 and #526.

In the `srvros.auth=recovery` administrator console, run
`run /fat/bin/local-enroll reset-password NAME`. Enter the new password
twice at the hidden prompts. A successful reset leaves the user's numeric
identity, home, and enabled state in place.

If the reset process stops before reporting success, restart into explicit
recovery on the same installed disk and use
[account-store recovery](#console-account-store-recovery). The committed
store contains the old credential if replacement had yet to occur and the
new credential if replacement completed. The next boot with
`srvros.auth=local` uses the committed store.

Runtime `fdbb2567` passed the matched build, authentication crypto checks and
all 14 sign-in cases on one disposable installed QEMU disk. The stock tool
replaced the password and kept a disabled account disabled. The diagnostic
tool stopped the reset process immediately before or after account-store
replacement. Pending markers blocked sign-in in both cases. Recovery kept
the committed store byte-for-byte and restored the appropriate credential.
After each recovery boot both users retained their exact file contents,
owners and modes, and cross-user access remained denied. The matched receipt
and logs are under `build/review/local-signin/proof-lcl_x1yy/`.

Merge review rebuilt runtime `1793cbee` on main `8c5565d4` after #528
changed the packaged system image. All 14 cases passed again on one fresh
disposable installation. The matching receipt and logs are under
`build/review/local-signin/proof-p72hjw9j/`.

## Interactive isolated console

`device/apple-silicon/interactive-console-session` started from `4c95594e`
and qualified on main `5a83f3b0`. It builds on installed-root permissions
from SrvrOS #509 and local sign-in from #512.

Boot the installed system with `srvros.auth=local` and sign in with an
enrolled account. The console starts in that account's private home.
Type `help` for `pwd`, `write PATH TEXT`, `read PATH`, `stat PATH`, and
`logout`. Writes accept bounded printable text and sync before reporting
success. Ctrl-C ends the current session. The broker releases the private
terminal and waits for every process in the session to retire before prompting
for another login, including after a session fault.

Runtime `859de6e6` passed the full local sign-in suite on one disposable QEMU
installation. Both users saved files with mode `0600` and distinct owners.
Two subsequent boots verified the owners and modes in the guest and checked
the exact bytes from the stopped disk. Both users were refused cross-user
reads, writes, and metadata access. Each user logged out and recovered from
a deliberate fault with a live worker, and sign-in resumed after all workers
retired. The shipped program also passed the Ctrl-C recovery and command
length checks. Desktop login and profile migration are separate.

Build with
`sh tools/macos/build.sh -j2 all build/userspace/test_local_signin_session.elf build/userspace/test_local_auth_reset.elf`.
Run `python3 tools/local_signin_smoke.py --ovmf <code.fd> --ovmf-vars <vars.fd>`
with the local EFI firmware templates. The matched receipt and redacted
logs are under `build/review/local-signin/proof-o6gc2m2e/`.

Merge review on main `c853aaf2` retained SrvrOS #527's targeted GNU tool links.
Runtime `43a05597` passed the matched build, focused host checks, and all 11
local sign-in cases. The privileged broker now survives Ctrl-C during a
failed sign-in delay. Each private session still responds to Ctrl-C and the
broker returns to the login prompt after retirement. The review receipt and
logs are under `build/review/local-signin/proof-16qea41t/`.

## Offline v2 export from a used installation — November 22, 2026

OS #504 delivered offline streaming export and fresh-B restoration. Its
end-to-end source A was provisioned offline, while separate host fixtures
covered used-image admission. This proof extends the same harness to boot A,
modify a selected document and write a cache sentinel from the guest, then
stop A before any export. The native read-only gate must report A as used and
consistent. Four refusal cases, interrupted export, explicit reconciliation
and the two B boots all consume the same stopped image and preserved baseline.
The [installation guide](../disk-installation.md#recoverable-offline-export-publication)
describes the existing export workflow.

The [qualification manifest](../assets/evidence/offline-used-profile-v2-export/manifest.json)
records the matched guest proof at `6b0c504e` on main `e2b463d8`, including OS #512.
A changed a selected document from its installed root and shut down before
native inspection. Inspection reported zero writes and flushes. Wrong UUID,
missing document, existing output and a held image lock all refused without
changing A or the output namespace. Reconciliation published the export after
an interruption at `written`. Two fresh-B EFI boots preserved all three
selected documents byte for byte, including the guest edit and a 16 MiB file.
B retained its own local binding and omitted the unselected document and cache
sentinel.

The matched build and all 33 native export and publication tests passed.
The proof used the default installed-boot path and separate synthetic EFI
images on internal APFS. It held at least 6.6 GiB free against a 4 GiB
evidence reserve and a 2 GiB host temporary-storage reserve. All owned guests
exited and the prior evidence receipts retained their hashes.

The [November 30 integration refresh](../assets/evidence/offline-used-profile-v2-export/closeout-2026-11-30.json)
qualified source `c5e5d592c` on main `cb6a61b37` with the current filesystem
and profile code and companion pins. The matched build, 99 installation tests, 12
portable-profile tests, root selector, and native exFAT admission passed.
The optional exhaustive I/O fault matrix was skipped. The default installed
boot proof again verified stopped A's sealed image and baseline, four
read-only refusals, reconciliation of a private export, and exact restoration
of the three selected documents across both fresh-B boots. The separate disposable
APFS volume held its disk reserves.

## Local console sign-in

`device/apple-silicon/local-console-signin` starts from `b95bc096`, the
merged kernel isolation milestone. It covers opt-in installed boot,
administrator enrollment, console authentication and a restricted session
in a disposable VM. The checkpoint is two accounts signing in on consecutive
boots of the same installation, with wrong, unknown, disabled and damaged
account cases refused. This work uses the existing kernel credential drop.
Portable profile migration continues on its own path.

Use `srvros.auth=recovery` on the EFI entry for the same installed root to
provision accounts. From its administrator monitor, run
`run /fat/bin/local-enroll add NAME UID GID` and enter a 15–128 character
printable ASCII password twice. `run /fat/bin/local-enroll disable NAME`
disables the account. The store lives at `/fat/etc/local-auth/accounts`.
Enrollment uses an exclusive lock and publishes a synced replacement. An
interrupted enrollment can leave a lock, staged store, or private home for
the administrator to inspect in recovery. Sign-in refuses an outstanding
lock or staged store until that inspection is complete.

Use `srvros.auth=local` on the installed EFI entry to reach sign-in. The
boot mode assumes a trusted EFI configuration and administrator control of
recovery. It requires complete, preexisting exFAT ownership metadata for
installed-root admission and a private, administrator-provisioned account
store. The original sign-in VM qualification used synthetic credentials,
a disposable image, and a diagnostic session executable.

Runtime `5e8014a8` passed enrollment, two consecutive sign-in boots on one
installed data disk, and controlled damage through explicit recovery. Both
users reached only their assigned homes. Wrong, unknown and disabled
credentials and the damaged store produced refusals. Separate boots refused
a writable sign-in executable and a writable executable directory. The host
Argon2id vector, allocation and wipe checks passed. Serial transcripts
contained none of the fixture passwords.

The review refresh for [SrvrOS #512](https://github.com/PaulMDemers/SrvrOS/pull/512)
qualified runtime `7ce2f85d` with current libc and CLI tools. Both users
passed on consecutive boots. A staged account database or enrollment lock
blocked valid credentials until cleared in recovery. Missing and incomplete
exFAT metadata refused installed-root admission without changing the disk.
Explicit administrator recovery still opened the missing-metadata fixture.
The damaged store and writable launcher controls also passed.

Build with
`sh tools/macos/build.sh -j2 all build/userspace/test_local_signin_session.elf build/userspace/test_local_auth_reset.elf`.
Run `python3 tools/local_signin_smoke.py --ovmf <code.fd> --ovmf-vars <vars.fd>`
with the local EFI firmware templates. Receipts and redacted console logs
are saved under `build/review/local-signin/`.

## Local kernel isolation

`device/apple-silicon/kernel-local-isolation` starts from integrated main
`e186c911` after the portable-profile merges. Its scope is kernel process
credentials, checked pathname operations, durable exFAT ownership, and a
two-user proof in a disposable installed x86_64 guest on this host. A trusted
test launcher provisions both identities. The fixture exercises initial boot
and reboot using the same owned disk. Authentication, profile migration and
physical boot are separate work.

Runtime `3eb669c7` on main `60d8bd68` passed both QEMU EFI boots. UID/GID
1001 and 1002 persisted through fork and exec. Each identity read and wrote its
own files and streams and was refused access to the other's private home,
including through namespace aliases and parent traversal. A reboot preserved
the exact file bytes, UID/GID and permission modes for both identities. Both
exFAT filesystems passed the guest allocation checks on each boot. Restricted
storage access requires the clean installed volume and its metadata. The
isolated execution path uses a trusted launcher and a limited syscall set.

[SrvrOS #509](https://github.com/PaulMDemers/SrvrOS/pull/509) review added a
guard against credential drops by the designated system reaper. Host tests
verified that the reaper retains its credentials and ordinary children can
still drop theirs. The clean runtime at `948a5332` passed both EFI boots and
the focused host checks on the same main baseline.

To reproduce on this host, build with
`sh tools/macos/build.sh -j2 all build/userspace/test_local_isolation.elf`.
Run `python3 tools/local_isolation_smoke.py --ovmf <code.fd> --ovmf-vars <vars.fd>`
with the local x86_64 EFI firmware templates. The harness writes its receipt
and guest logs under `build/review/local-isolation/`.

## V2-only portable profiles

The current follow-up to OS #504 consolidates Profiles, the guest command, the
host codec and offline installation tooling on the v2 wire format. The scope
includes the matching Apps pin and v2 recovery at every current entry point.
Keep prior qualification receipts attributable to their original commits.
Authentication and permission enforcement remain separate.

The matched current-main proof at `de748bb0` with Apps pin `1531a154` passes
both the offline export-to-reboot round trip and the graphical export, import
interruption, and chooser recovery workflow. The independent byte audit
verified seven archived exFAT snapshots. See the
[v2-only qualification](../assets/evidence/portable-v2-only/manifest.json).

Merge review brought the four GCC guard fixes already in the tested Apps source
into [Apps #13](https://github.com/PaulMDemers/SrvrApps/pull/13). OS pins
`13c0d502`, which contains the reviewed Apps head `9d07ee28` and has the same
complete application tree as the qualified pin `1531a154`.

## Original opt-in offline v2 profile export proof

On `device/apple-silicon/offline-export-v2`, source `d5476ffd` uses the merged
OS #502 restore path and the OS #367 wire format. The matched `d4b09b4d`
runtime artifact hashes, source tree IDs and submodule pins match the disposable
proof. The export driver was built from the new source. Default v1 bytes match
the canonical fixture. Host checks cover all eight publication checkpoints.

A real v2 export stopped at `written` and reported a private `prepared` attempt.
A fresh reconciliation process published it. Two EFI boots of the restored
installation preserved all three documents, including a 16 MiB file, with the
new local binding and distinct machine preferences. An independent audit
compared exact bytes across A, the export, and B before and after both boots.
Used-image inspection attempted zero source writes and flushes. Both owned
guests stopped. See the
[qualification manifest](../assets/evidence/offline-profile-v2-export/manifest.json).
Authentication and permission enforcement remain separate.

## Preview JPEG orientation — November 22, 2026

The isolated `app/preview-exif` candidate `41c33fec` uses SrvrApps
`778998d0` for the matching Help update. The host regression reproduced
the original mirror pixel mismatch and now passes all eight orientations in
both EXIF byte orders, including fallback for invalid metadata. Focused
desktop checks, ASan/UBSan and the ordinary image build pass.

A disposable 1280×800 QEMU guest passed the Preview stress smoke, including
cancellation and reopen at the maximum pixel count, compact layout, and
opening from Files. Exact displayed RGB comparisons passed for rotation,
mirroring, and invalid-orientation fallback. The acceptance receipt is under
`.local/app-proof/preview-exif/` in the isolated checkout.

## Offline streaming-v2 installation restore — November 22, 2026

Installation checkout `SrvrOS-installation-stream-v2` starts from integrated
main `b275e57d`, which includes the qualified [PR367](https://github.com/PaulMDemers/SrvrOS/pull/367)
stream codec and bounded exFAT runtime. This milestone owns host plan admission,
the native private-image adapter and a fresh-installed reboot proof. It uses a
new synthetic bundle and new disposable images. The WebCore checkout, previous
installation evidence and other tasks' guests remain outside the work scope.
The [installation guide](../disk-installation.md#restore-a-streaming-v2-bundle-into-a-fresh-image)
documents the operator flow and refusal boundaries.

Matched source `afb305b6` passes 95 installation tests with one optional skip,
43 workspace tests, v1 bundle and profile image checks, and the full build.
Two sequential EFI boots restore and reopen the same profile at a new HOME
with its six preferences, local bindings and exact selected documents. The
filesystem reviewer verifies the exact bytes in both saved partitions,
including a 16 MiB document and a valid filename containing `.profile-import`.
The audit also verifies 166 installed binaries and all three allocation
snapshots. Used-image inspection passes with zero writes and flushes. The
synthetic input, base template and regions outside the installed data partition
retain their hashes. Both owned VMs stopped with over 10 GiB of free space.
A separate fresh v1 EFI boot with the same writer also passes exact selected
document, identity, preference, allocation and preservation checks.

The first proof at `c09edb67` failed installed-root admission because its native
writer assigned exFAT entries inode IDs already in use by the guest's `/` and
`/init`. The corrected writer models those bootstrap identities and treats
journal-like names under Documents as ordinary files.
Both results retain their source attribution in the
[manifest](../assets/screenshots/installation-stream-restore-manifest.json).
Verified [reboot screenshot](../assets/screenshots/installation-stream-restore-b2.png).
The proof is limited to synthetic installed images and a 16 MiB selected
document. The profile admission and copy audit measured Python heap allocation
separately from the native driver and whole-image assembly.

## GLib platform prerequisite probe — November 22, 2026

The browser audit branch incorporates actual OS main `b275e57d` at `14edc87b`.
The rebuilt SDK and normal diskless guest execute the pthread, pipe, timer,
eventfd and GUI wait prerequisites twice. Both cases exit successfully and
QEMU stops. Installed GLib 2.90.1 verifies the main-context handoff on the Mac.
Stock target GLib configure stops on its `sys/poll.h` check. A disposable
`poll.h` diagnostic passes the poll and thread checks and stops at `iconv`.
The source pin, exact procedure and evidence are in the
[GLib prerequisite record](../browser-glib-prereq.md).

Runtime coordination and review used the same checked-out SDK. The independent
native experiment and the browser fixture were consolidated into one guest
runner. The tested scope is native SDK prerequisites and host GLib behavior.
Target GLib and the GUI integration remain gated on the dependency and wait
work described in the probe record. The build and VM slot was returned to
integration for the CLI queue.

## GLib PCRE2 and libffi dependencies — November 22, 2026

The browser topic starts from OS main `28eb6291` plus the verified PCRE2
commit `9172c3d9`. It uses the same SDK, normal kernel and Limine bytes as
the original prerequisite probe. Static PCRE2 10.49 and libffi 3.8.0 pass
in the diskless x86-64 guest. Both libffi probes cover call and callback
ABI, legacy raw callbacks, thread publication and 128-slot exhaustion
and reuse. The fixture's exact ELF has RX stubs and RW/NX dispatch data.
All eight runs exit 0, QEMU stops, and the browser VM window is returned
to integration. The PCRE2/libffi changes are limited to browser build
recipes, fixtures and the libffi source patch. Target GLib configure
reaches zlib. See the [GLib prerequisite record](../browser-glib-prereq.md).

## GLib zlib dependency — November 22, 2026

The browser topic starts at main `7373d4d5` and uses the same matched SDK
and normal boot inputs. Browser-local zlib 1.4 passes the checksum, streaming
gzip and pipe I/O probe twice in a diskless x86-64 guest. All ten fixture
runs exit 0. The guest stops and the VM window is returned to integration.
GLib detects the target zlib package and stops at the `intl` fallback.
See the [zlib receipt](../assets/evidence/glib-zlib/receipt.json).

## GLib proxy-libintl fallback — November 22, 2026

The combined topic uses the zlib change rebased onto OS main `288886bd`
and retains the verified SDK and normal guest boot inputs. Meson builds the
exact proxy-libintl 0.5 wrap source with `STUB_ONLY` for the target probe.
The guest checks message, plural and domain behavior. All twelve fixture
runs exit 0. The guest stops and the VM window returns to integration.
GLib selects the internal fallback and stops at GIO's `C_IN` header
check. See the [proxy-libintl receipt](../assets/evidence/glib-proxy-intl/receipt.json).

## GIO resolver header — November 22, 2026

Main `e186c911` supplies the verified dependency set. The browser topic
exports `<arpa/nameser.h>` with `C_IN = 1`. The rebuilt SDK passes strict
target C and C++ checks, and its runtime inputs match the prior hashes.
The rerun passes GIO's primary `C_IN` compile check and stops at
`res_query()`. The VM window stays available. See the
[GIO header receipt](../assets/evidence/gio-nameser/receipt.json).

## GIO resolver guest — November 22, 2026

PR #511 at `c7c06f15` restored 161 SDK and boot files from the verified
browser checkpoint and matched the pinned Zig binary. One diskless,
single-CPU Q35 guest passed both platform and both resolver runs. The private
DNS peer handled 24 queries. The guest returned to its monitor after each
probe, and both processes stopped. Kernel, init and probe bytes were verified
by reading the boot ISO. The VM window was returned to integration.
See the [resolver receipt](../assets/evidence/gio-res-query/receipt.json).

## GIO DNS decoding — November 22, 2026

The browser topic extends the tested PR #511 SDK with the DNS wire declarations
and bounded name expansion used by GLib 2.90.1. The scope is the public
nameser and resolver headers, userspace decoder, and resolver guest probe.
Kernel networking and the DNS exchange use the verified baseline. Four
fixture runs passed in the private diskless Q35 guest and the window was
returned to integration. The GIO resolver object compiles. The first static
GLib/GIO build failure is missing `ELOOP` in `gfileutils.c`. See the
[wire decoder receipt](../assets/evidence/gio-dns-wire/receipt.json).

## GLib file open policy — November 22, 2026

The browser topic starts from merged PR #515. The scope is the SDK
`ELOOP` declaration and the existing link-free `O_NOFOLLOW` contract for
initramfs and exFAT. The filesystem owner approved the contract. Two
file-policy and two platform probes exited 0 with an initramfs archive-link
fixture and private exFAT workspace. QEMU stopped and the window returned
to integration. GLib's `gfileutils.c` object compiles. The first static build
failure is `_POSIX_HOST_NAME_MAX` in `ghostutils.c`. See the
[file-policy receipt](../assets/evidence/glib-file-policy/receipt.json).

## GLib hostname utilities — November 22, 2026

The browser topic extends merged PR #517 by supplying the existing SDK
`<limits.h>` to the pinned GLib C build. The native platform fixture
checked the SDK hostname limit, `gethostname()` and `uname()` in two
diskless Q35 executions. QEMU stopped and the window was released.
The exact GLib hostname object compiled. The static build stops at
`NSIG` and `SA_NOCLDSTOP` in `gmain.c`. See the
[hostname receipt](../assets/evidence/glib-hostname/receipt.json).

## GLib Unix child watches — November 22, 2026

The browser topic starts from main after PR #520. The scope is pinned
GLib's signal indexing, registration flags and failed watch creation.
Integration found no active signal-runtime owner or overlapping change.
The implementation uses the existing SDK signal and wait APIs. A matched
diskless Q35 guest passed both child-watch and both platform runs. The
browser window returned to integration. The GLib main-loop and wakeup
objects compile. That static build stopped at `creat()`. The independent
`glib-unix.c` PID and descriptor-path gates also block the linked GLib
watch test. See the [Unix watch receipt](../assets/evidence/glib-unix-watch/receipt.json).

## GLib file creation — November 22, 2026

The browser topic adds the filesystem owner's reviewed SDK `creat()`
wrapper to the existing file-open path. A private Q35 exFAT guest passed
two file-policy and two platform runs, then stopped and released the VM
window. The pinned `gstdio.c` object compiles. The static GLib/GIO build
stops at the PID layout and descriptor-path gates in `glib-unix.c`.
See the [file creation receipt](../assets/evidence/glib-creat/receipt.json).

## Linked GLib child watch — November 22, 2026

The browser topic starts from merged PR #522 at `577ffcd1` and uses its
verified SDK and boot inputs. The filesystem owner reviewed the
descriptor-path boundary. Pinned GLib now matches the existing SDK PID
ABI and returns `G_FILE_ERROR_NOSYS` for descriptor paths.

The private diskless Q35 guest completed both native platform, both native
child-watch and both linked GLib child-watch runs, with six zero exits.
ISO readback matched all packed executables and the kernel. The guest
stopped and released the VM window. Static GLib, GObject and GModule
archives built. That static GIO build stopped at missing `<fnmatch.h>`.
See the [linked child-watch receipt](../assets/evidence/glib-unix-abi/receipt.json).

## GLib MIME pattern matching — November 22, 2026

The browser topic starts from merged PR #523 at `50f1978a`. The SDK
adds C-locale `fnmatch()`. Both platform and both matcher probes passed
in a private diskless guest, and readback matched the boot ISO payloads.
QEMU stopped and the VM window was released. The earlier #523 evidence
retains its verified hashes. Five XDG MIME object compiles passed. The
pinned static GIO build at that point stopped in the auto-selected inotify backend
on `FIONREAD` and `inotify_init()`.
See the [fnmatch receipt](../assets/evidence/glib-fnmatch/receipt.json).

## GIO file monitoring — November 22, 2026

The browser topic starts from merged PR #524 at `4c95594e`. It selects
GIO's own file polling fallback for SrvrOS. A one-CPU 512 MiB guest
with a private exFAT disk passed the real GLocalFile polling lifecycle
and directory refusal twice, with two passing platform controls.
The filesystem owner independently verified the stopped guest and ISO
readback. The VM window was released. That local-file-only link faults on
unavailable unrelated services. That full static GIO build stopped in
`ginetaddress.c` on `AI_NUMERICHOST` and missing IPv6 address declarations.
See the [polling receipt](../assets/evidence/gio-poll-monitor/receipt.json).

## GIO address declarations — November 22, 2026

PR #527 restored the bundled matchers in GNU Grep and Diff. Integration
verified full builds at `c853aaf2` and `54b1596c`. The browser topic
rebuilds the SDK, kernel and init on `54b1596c`. All 55 socket checks passed,
including the zero-DNS-call check for numeric IPv4 lookup. A diskless
Q35 guest passed both address probes and both platform runs. ISO readback
matched the exact kernel and three executables, and the guest stopped.
Pinned static GIO compiles `ginetaddress.c` and stops at missing `IP_TOS`.
[Address receipt](../assets/evidence/gio-inet-address/receipt.json)

## GIO IPv4 traffic class messages — November 22, 2026

Merged OS #528 at `8c5565d4` is the baseline. The GIO change includes the
existing SDK header and leaves shared runtime source unchanged. A private,
single-CPU 512 MiB diskless guest with an isolated NIC verified the linked
codec and the SDK's UDP option refusal twice. Both platform controls passed,
ISO readback matched, and the VM window was released. The pinned static
build compiled `giptosmessage.c`. Static GIO next stops at `IPV6_TCLASS` in `gipv6tclassmessage.c`.
See the [codec receipt](../assets/evidence/gio-ip-tos/receipt.json).

## GIO IPv6 traffic class messages — November 22, 2026

The topic starts at merged OS #530 (`66fbf299`). GIO uses the existing
SDK header and constant. Both codec runs and both platform controls passed
in the private diskless guest, including `EAFNOSUPPORT` for IPv6 UDP and TCP
sockets. ISO readback matched and the guest stopped. The standard static
graph compiled `gipv6tclassmessage.c`. Static GIO next stops at undeclared `inet_aton()` in `gresolver.c`.
[Verification receipt](../assets/evidence/gio-ipv6-tclass/receipt.json)

## GIO IPv4 numbers-and-dots parsing — November 22, 2026

The topic starts at merged OS #531 (`0117e6cf`). The SDK archive and
normal boot inputs were rebuilt for the `inet_aton()` change. The linked
public GResolver and SDK parser probes each passed twice, along with both
platform controls. The stopped diskless guest matched ISO readback and
released its VM window. Static GIO compiled `gresolver.c` and stopped in
`gsocket.c`, starting at `SOCK_SEQPACKET`.
[Verification receipt](../assets/evidence/gio-inet-aton/receipt.json)

## GIO Unix sequenced-packet pairs — November 22, 2026

The topic starts at merged OS #534 (`b5187cdd`). The matched kernel, init and
SDK built. The private diskless guest passed both native packet probes and
both platform controls, with exact ISO readback. The guest stopped and its
VM window was released. Host stream and rights regressions passed using
ARM64 or Rosetta as required. Pinned static GIO reached `EPROTOTYPE` in
`gsocket.c`.
[Verification receipt](../assets/evidence/gio-seqpacket/receipt.json)

## GIO socket protocol/type errno — November 23, 2026

The topic starts from merged OS #535 at `e77f468f`. The rebuilt SDK and
normal boot inputs passed both errno runs, both packet-pair controls and
both platform controls. Exact ISO readback matched. QEMU stopped and the
VM window was released. Fresh static GIO advanced to undeclared
`SOMAXCONN` in `gsocket.c`.
[Verification receipt](../assets/evidence/gio-eprototype/receipt.json)

## GIO Unix listener backlog — November 23, 2026

Merged OS #537 at `028404c2` is the baseline. The kernel and SDK share
the Unix listener ceiling of 16. The matched diskless guest passed both
backlog, both packet-pair and both platform probes. ISO readback matched.
The guest stopped and the VM window was released. Fresh static GIO next
stops at undeclared `IP_TTL` in `gsocket.c`.
[Verification receipt](../assets/evidence/gio-somaxconn/receipt.json)

## GIO IPv4 unicast TTL — November 23, 2026

Merged OS #538 at `ee3c9db3` is the baseline. The rebuilt SDK and kernel
passed both IPv4 TTL and both platform probes on a private diskless guest.
The e1000 peer captured verified UDP and TCP wire TTL values, including a
TCP SYN retransmission and listener SYN-ACK. ISO readback matched, the guest
and peer stopped, and the VM window was released. The fresh standard static
GIO build stops at undeclared `IPV6_UNICAST_HOPS` in `gsocket.c:1686`.
[Verification receipt](../assets/evidence/gio-ip-ttl/receipt.json)

## GIO IPv6 unicast hop-limit declaration — November 23, 2026

Merged OS #539 at `d0a4ada4` is the baseline. The rebuilt SDK exports
`IPV6_UNICAST_HOPS` through `<netinet/in.h>`. Both boundary probes and
both platform controls passed in a private diskless guest with no NIC.
The probe verified IPv6 socket and option refusal and the working IPv4 TTL
control. ISO readback matched. Integration coordinated the window, and the
guest stopped and released it. The previous IPv4 TTL artifacts are preserved.
Fresh pinned GLib configuration passed. Static GIO next stops at undeclared
`SO_BROADCAST` in `gsocket.c:1765`.
[Verification receipt](../assets/evidence/gio-ipv6-unicast-hops/receipt.json)

## GIO IPv4 UDP broadcast — November 23, 2026

Merged OS #540 at `53f18cff` is the baseline. Integration reviewed the UDP
send-time gate for limited and local `/24` broadcast. The matched SDK and
kernel passed both broadcast and both platform probes in a private diskless
guest. ISO readback matched. The Ethernet peer and capture verified eight
broadcast frames, two unicast controls and no denied traffic or broadcast ARP.
The guest and peer stopped and the VM window was released. Fresh pinned GLib
configuration passed. Static GIO first fails at `IP_MULTICAST_LOOP` in
`gsocket.c:1830`.
[Verification receipt](../assets/evidence/gio-so-broadcast/receipt.json)

## GIO IPv4 multicast-loop declaration — November 23, 2026

Merged OS #541 at `4663140d` is the baseline. Integration reviewed the SDK
declaration and the existing multicast boundary. Both multicast option
probes and both platform controls passed in a private diskless guest with an
idle e1000 socketpair. The probe verified UDP `ENOSYS` and the existing IPv4 TTL
and broadcast settings. ISO readback matched. The guest stopped and released
the window. The prior broadcast ISO, serial and capture hashes match.
Fresh pinned GLib configuration passed. Static GIO next stops at
`IPV6_MULTICAST_LOOP` in `gsocket.c:1835`.
[Verification receipt](../assets/evidence/gio-ip-multicast-loop/receipt.json)

## GIO IPv6 multicast-loop declaration — November 23, 2026

Merged OS #542 at `9a9501a4` is the baseline. Integration reviewed the SDK
declaration and IPv6 socket boundary. Two expanded IPv6 option runs and two
platform controls passed in a diskless guest with no NIC. ISO readback matched,
and the prior IPv4 multicast proof remains intact. The guest stopped and
released its window. Fresh pinned GLib configuration passed. Static GIO next
stops at undeclared `IP_MULTICAST_TTL` in `gsocket.c:1919`.
[Verification receipt](../assets/evidence/gio-ipv6-multicast-loop/receipt.json)

## GIO multicast TTL declarations — November 23, 2026

Merged OS #543 at `07879c52` is the baseline. Integration reviewed the SDK
declarations and coordinated a private idle-e1000 diskless guest. The two
socket probes and the platform controls passed twice each. ISO readback
matched, and the earlier IPv6 multicast-loop ISO and serial hashes match.
The guest stopped and released its window. Fresh pinned GLib configuration
passed. Static GIO next stops at incomplete `struct ip_mreq` in
`gsocket.c:2495`.
[Verification receipt](../assets/evidence/gio-multicast-ttl/receipt.json)

## GIO multicast membership declarations — November 23, 2026

Merged OS #544 at `b5847586` is the baseline. Integration reviewed the SDK
membership layouts and option identifiers and coordinated an isolated diskless
guest. The UDP probe confirmed the layouts and the existing runtime refusal.
Both socket probes and the platform control passed twice each. ISO readback
matched, and the guest stopped and released its window. Fresh pinned GLib
configuration passed. Static GIO first stops at undeclared `FIONREAD` in
`gsocket.c:3327`.
[Verification receipt](../assets/evidence/gio-multicast-membership/receipt.json)

## GIO Unix mount enumeration — November 23, 2026

Merged OS #545 at `ddc37b8f` is the baseline. The topic includes the reviewed
GIO socket and metadata groundwork from the GTK branch. Integration and
Filesystem reviewed the scoped snapshot of ready mounts and active system
namespace projections. Pinned GLib 2.90.1 configured and completed all
390 static build steps. Both linked GioUnix probes passed twice in
private guests. The diskless boot reported only the base VFS. The
mounted boot reported `/fat` and its four live projections. The ISO
readbacks and host filesystem and signal-admission checks passed. Both
guests stopped and released their windows.
[Verification receipt](../assets/evidence/gio-unix-mounts/receipt.json)

## WebCore dependency and software-backend audit — November 5, 2026

The user resumed browser work with a source/configuration audit and backend
design review. Baseline is clean actual main88bdc382, Ports89f22a96, UI3a695ce5
and Apps24bc4541. Dedicated branch: device/apple-silicon/webcore-audit. Scope is
the checksum-pinned WPEWebKit2.54.2 dependency/configuration graph and a proposed
CPU-rendered local-page integration contract. This does not authorize a WebCore
port, runtime/UI implementation, production signal-capability changes, native
GPU work, full engine build, VM or hardware acceptance.

Integration/runtime and SrvrUI read-only reviews are complete. The
[durable audit](../browser-webcore-audit.md) records the dependency matrix and
real noncomposited-Skia/SHM source path, without target rendering acceptance.
The pinned archive and31 source-file hashes plus15 local contract hashes were
verified; an isolated no-compiler FindGLib probe stops at missing glib-2.0.
The initial collector diagnostic mismatch is preserved. Full WPE configure,
compile, VM and hardware checks were not run.

Owner findings correct release-versus-publication and WPE notification lifetime
assumptions, and specify dirty/retry/resize/input/density and bounded wait gates.
MAP_SHARED/IPC, honest frame outcomes/cancellation and GLib wait integration
remain separately owned implementation dependencies. No shared code changed.
The sole checkout is reused; bounded generated inputs are under ignored
build/browser-webcore-audit. The next proposed slice is a pinned GLib
prerequisite probe, not work started by this audit.

## Final integration and source-only workspace reset — November 4, 2026

The local closeout includes the experimental no-JIT milestone through Ports #9
and OS #334, plus the proof-storage helper in OS #375. Final tested source
`a7f71411` incorporates actual main `f11ce344`; Ports is `af1421b`, Apps
`24bc4541`, UI `3a695ce5`. Later evidence, dependency-pin and status commits add
publication records without changing the tested runtime sources. The
[browser record](../browser-port.md) links the source-attributed portable evidence.

After the late-main cache diagnostics arrived, focused cache/admission/lifecycle
checks and both kernels were rebuilt. All 715 retained SDK/dependency/JSC input
and output bytes match the prior fresh build. Four new paired browser guests
pass in 28.022 seconds on normal kernel `da470d92` and experimental kernel
`796fe409`, including JavaScript output 42 and GC root checks. Page-quota fallback
diagnostics remain; production capabilities remain disabled. This accepts no
full browser, native signal ABI, SMP or physical hardware.

Root's final normal build and two integration guests pass in 104.210 seconds:
full build 4.93, desktop shutdown 81.72 and session scope 13.43. The generated
fixture verifies cancel-exit, cancel-save-picker, save-and-exit and discard of an
existing prompt; five saved files, pre/post image structure, offline allocation
and restoration of the process baseline all pass. An independent filesystem
checker was not run for this generated fixture. The live-init session check runs
scopeprobe twice, lifetime, PTY and syscall probes; all pass. Root inspected the
raw completion markers and the rendered unsaved-work prompt. Every owned process
group retired. These are disposable QEMU checks, not installed-disk migration or
new physical acceptance. The published [normal supervisor receipt](../assets/evidence/pr334-integrated-smoke/sanitized/normal-os/supervisor.json)
and [evidence manifest](../assets/evidence/pr334-integrated-smoke/manifest.json)
retain the exact results and original/published hashes after workspace cleanup.

Earlier final-normal attempts stopped at an uninitialized-submodule preflight,
a split host-compiler argument, an old ISO-output symlink and a missing Pillow
import. They remain failed in the evidence history. Exact pinned modules, an
absolute executable compiler wrapper, removal of only the ISO symlink, and a
disposable Python 3.14.6 / Pillow 13.0.0 environment resolve those host setup
issues. No OS runtime change was needed. The [macOS guide](../macos-development.md)
now records the screenshot-test dependency.

The user selected one fresh `SrvrOS` main checkout and its 11 recursive pinned
submodules, with no build artifacts. The reset removes the 20 old checkouts,
workspace `.local`, generated VM/build state, compatibility wrappers and stale
root notes after source/ref, merge and documentation verification. Workspace
image mounts are detached before deleting their mountpoint directories; backing
images and accepted archives under external volumes remain outside the deletion
scope. Dated local evidence paths below are historical and are not retained by
this reset. Physical PRs #301/#19 remain remote unfinished work with their own
acceptance gates. Hosted Actions remain disabled.

## Proof-storage retention — delivered November 4, 2026

The user chose to finish the previously unpublished automatic proof cleanup
prototype before the workspace reset. [PR375](https://github.com/PaulMDemers/SrvrOS/pull/375)
merged as `d10a4e10`; its tree matches reviewed source `2a25a49c`.
The chooser and installation-recovery harnesses now enforce cooperative storage
budgets and retain at least two managed successful runs. Only inventoried,
unchanged disposable images from older successes qualify for pruning; failed,
incomplete, legacy, pinned, modified, linked and open proof data stays protected.
See the [policy and usage](../macos-development.md).

All 19 host-only temporary-fixture regressions, Python compilation, whitespace
checks and 1,030 local documentation links pass. Independent implementation and
integration review passed after correcting the nested-mount documentation.
Imported chooser VM consumers remain compatible without storage arguments. This
is host tooling acceptance; no VM or installed-media rerun is claimed. The older
uncommitted prototype and its 16-test note are superseded by this reviewed
replacement, rather than additional work to preserve in the reset workspace.

## Larger-document migration — qualified closeout November 4, 2026

The bounded Apps11 → OS367 milestone passes its required native, matched-build,
31-guest transfer/recovery, independent content/rendered and durable-backup gates.
The [current profile guide](../portable-profiles.md) and
[evidence manifest](../assets/screenshots/profile-stream-manifest.json) distinguish
guest v2 streaming from canonical offline installation export/recovery v1.
Offline v2 admission/export remains deferred. Authentication and permission
enforcement remain separate; no follow-on account milestone is started.

Production core is independently native-qualified at `9f5816a5`. Necessary
syscall168 supplies process-owned opaque bounded stream handles without raising
the ordinary 16 MiB buffered-write cap. Kernel/shared/userspace trees are exact
matches at full qualified source `0e2bac73`, which incorporates actual main
`3e327513` after Ports12/OS370 and PR366. Pins: Apps `24bc4541`, UI `3a695ce5`,
Ports `6ff5edad`. The real matched build passes in 46.67 seconds; kernel and eight
core/application ELF hashes match the previous qualified baseline. Only the
expected merged-port/data changes affect initramfs/exFAT payloads.

The normal clone `/Volumes/SrvrOSProfileStream/SrvrOS` uses the owned regular
18 GiB APFS backing image under
`/Volumes/miniTB/SrvrOS-profile-stream-20261104-145109`. Full proof
`build/review/profile-stream/proof-ybopi3tu` passes 31 sequential 1 GiB, one-CPU,
no-NIC guest lifetimes. Total watched gate: 2878.96 seconds; sampled whole-group
peak RSS 3,558,211,584 bytes; owned process group empty at completion. This is
host resource accounting, not guest profile-memory evidence. Actual guest mapped
peak is 2,461,696 bytes, growth 65,536 bytes from the small workload, including
64 MiB total export/import across four 16 MiB documents. Native engine allocation
and backend metadata/payload accounting remain separately recorded.

All seven interrupted-import checkpoints, low-space refusal/journal recovery,
v1 compatibility, both host/guest interoperability directions, unchanged-input
protections, remembered B startup, Text/Preview readback and 640×480 workflow pass.
Independent content audit passes; 96 compressed image streams and 14 captured
rendered views are verified. Root's independent nine-view review and both
conversion receipts are retained with the accepted proof. Linux exfatprogs
hardening/append suites are unrun on this macOS host; external runtime-owner peer
acceptance remains unverified. Local independent native and real guest evidence
are the recorded acceptance, with no physical-device or arbitrary power-cut claim.

The first full run `proof-wf_5uifj` remains FAILED: its test mutation opened an
existing 19 MB bundle through ordinary buffered writes, correctly refused at
the existing cap before truncation. Corrected focused and full fixtures preserve
the original by metadata rename, replace it with valid v1 and visibly receive
`profile: bundle changed since review`. Original failed/raw images were never
modified, deleted or repaired by closeout.

The complete accepted and failed evidence survives build cleanup in
`/Volumes/miniTB/SrvrOS-profile-stream-20261104-145109/final-evidence-9eif7dh7/`.
Its 1,032,274,981-byte archive has 626 independently read-back member hashes and
SHA256 `df99dcf8590d02147009570b4f25bf1750340a9b8de42abee4bba14f0d1be34a`.
Closed content/backup guard receipts are separately copied and readback-verified
beside it. All task-owned heavy jobs are stopped and the resource slot released.
Original accepted static build/session audit records remain unchanged. The three
historical review VM PIDs are absent with unknown cause; their original paths
and evidence are retained and no restart is requested.

## PR366 offline GUID selector — closeout November 4, 2026

Current bounded topic is complete through [PR366](https://github.com/PaulMDemers/SrvrOS/pull/366).
Independent hosted source review at `7fac0705` finds no blocker. Integrated actual
main `db95fc9b` as `44d3375a`; relevant implementation/parser sources match the
original qualified `710f1b15`. Fresh 43 selector and 19 installation groups,
storage lease/workspace/USB, documentation and whitespace checks pass. All 43
selector groups pass ASan/UBSan (`halt_on_error=1`, `detect_leaks=0`).
The first compile failure and corrected command are retained separately:
Darwin declarations belong on the inspector builds, while the existing storage
fixture uses its POSIX namespace. No source correction was needed.

Native slot released after 133.28 seconds; owned group empty, peak RSS
554,909,696 bytes and external backing 25,825,280 bytes, within its budgets/floors.
Evidence is in `.local/filesystem-evidence/pr366-review/`, with private synthetic
outputs on the external APFS review volume. Original media was not opened;
all five recorded identity/permission/time stamps match. Previous original-image
hashes remain historical rather than a fresh closeout content check.
Review VM PIDs 61610/6233/85869 were absent before this work's native gate, cause
unknown; no restart or VM operation was attempted. Preserve their disks and old
receipts without claiming current running-state preservation. No OS build,
new VM, physical-media, repair or writable admission; Actions remain disabled.

The separate streaming backend contribution is complete at `9f5816a5`, including
the read-only `dd2f45c2` test-only equivalence assessment. Its frozen report and
qualification packet remain in `.local/filesystem-evidence/stream-implementation-review/`.
This closeout does not reopen it or take ownership of Profiles' streaming work.
No new filesystem backlog milestone is opened.

## Explicit GPT workspace GUID selection — host qualified

User authorizes offline partition-GUID selection, PR317 coordination and
wrong-GUID/ambiguity qualification while preserving review VMs and uncertain
media. Isolated filesystem checkout, base actual main `5f4f6fc6` (merged PR317),
branch `device/apple-silicon/filesystem-guid-selection`. Reuse Python UUID
`bytes_le` conversion already used by installation verification, and unchanged
native map validation. Extend only host selector/wrapper/helper/tests: canonical
nonzero GUID input, exactly one matching Basic Data partition after complete
primary/backup checks, no fallback on mismatch or failed workspace inspection.
Automatic ambiguity refusal and paired-offset compatibility remain. No production
process/block/USB, writable capability/admission, repair/replay or content export.
Verify synthetic multi-volume behavior and original whole-file hashes/full
permission/identity stamps on retained inputs.

Implementation `0a7901e5` passes 43 selection/diagnostic groups, 19 existing
installation-inspection groups and storage regressions. Both valid workspaces in
a disposable multi-volume image select correctly by GUID; default ambiguity,
wrong/malformed/type/duplicate GUIDs, corrupt maps and failed selected workspaces
refuse without fallback. Python independently checks the returned identity.
ASan/UBSan with halt-on-error and macOS detect_leaks=0 passes all 43 and a preserved
uncertain input. A forced first-partition native counterfactual is detected.
All five retained inputs match recorded hashes/full identity/permission stamps,
correct GUID and explicit/automatic metadata, and each refuses a valid wrong GUID.
Uncertain modes remain `0444`; control remains `0644`. Evidence survives outside build
at `.local/filesystem-evidence/guid-workspace-selection/`. PR317 reports no overlap;
independent source review remains separate. Review VMs were running/untouched at
that original qualification;
no production source, new OS/VM or physical/live-media acceptance is claimed.

## PR364 integrated-main merge review — qualified November 4, 2026

User authorizes review and merge if ready. Clean tested `bb43b8b2` incorporates
latest main `88a95f9a`, Apps `7d72518a`, Widgets `3a695ce5`, Ports `fc51ddb4`.
Source review finds no blocker or unresolved review thread. V1
filesystem/profile/native export contracts are unchanged; consumed Apps/Widgets
advanced, so a new clean matched runtime and full proof were required.

Fresh local checks pass 88 installation tests plus one optional exhaustive skip,
27 workspace groups, 25 profile CLI groups, 13 bundle and seven image groups,
17 publication and 16 native export groups, storage/session/desktop/fsync/docs.
The matched `all` build passes. New `export-publication-review/proof-apgpwd4j`
passes all 109 fresh-process steps, eight I/O modes, 22 refusal commands,
18 complete publications and two actual fresh-B boots. Raw independent audit
verifies 166 base files, exact text/binary/defaults/UUID/local binding and
HOME/XDG/cwd, exclusions, clean allocation/protected regions, used-B inspection
with zero writes/flushes and byte-identical B re-export. B2 rendered review
confirms the exact selected document at the destination HOME. Sources, receipts,
matched artifacts and scripts survive outside build in the mounted evidence
volume; the older proof keeps its original source attribution.

Original A, all prior source-proof raw A/B/transport and baselines retain their
paths/device/inodes/full hashes; A/baseline metadata stays unchanged throughout.
Review VM full commands 61610/6233/85869 match preflight. Both owned guests stop.
The finite resource slice is explicitly released; no further build/VM is planned.
Proof minimum reserves: internal/temp 5.87 GiB, output 6.89 GiB, backing 11.36 GiB,
external private temp/cache 7.36 GiB, above the 2/4 GiB floors. Output starts at
8.45 GiB. Original internal caches remain retained; working caches/temp use a
private external APFS directory. Only the earlier completed recovery transport
was losslessly archived after exact round-trip verification; its original inode
is historical and is never adopted. Original A/source disks and raw B stay raw.

The [review manifest](../assets/screenshots/installation-export-recovery-review.json)
records exact sources, hashes, reserve minima and the new receipt/audit. Follow-up
changes documentation/evidence only. Ready for authorized merge; no physical
media, arbitrary power-loss or authentication acceptance is implied. Next
bounded proposal: offline streaming-v2 admission and fresh-install restoration,
after frozen/qualified profile-stream and bounded range-I/O contracts. It needs a
new bounded installation adapter; existing v1 helpers and export recovery stay
unchanged. See the installation guide for dependencies and acceptance.

## Offline export-publication recovery — qualified for review

User authorizes scoped implementation, interruption/reconciliation/refusal and
fresh-B restore/reboot proof, then PR publication. Reuse isolated
`SrvrOS-installation-io`, branch `device/apple-silicon/export-publication-recovery`,
initial main `5f670602`, integrated main `a90bf57e` before qualification. Own
new host export-publication module, optional
`export-profile --publication-dir`, read-only `inspect-export`, explicit
`reconcile-export`, focused tests/proof and installation docs. Keep the v1 codec,
source admission and guest/filesystem/profile implementations unchanged.

The export-specific immutable intent binds directory/file identity, exact bundle
hash/size and historical source observation outside the installation stage.
Reconcile only complete owned v1 bytes with the original destination identity;
validate recorded transient aliases and refuse additional links, partial/torn or
conflicting state. Inspection performs no writes/flushes; reconciliation never
rereads or repairs the source. CLI state/error paths follow an expert UX walkthrough;
no representative-user study is claimed. Preserve original A baseline/current
image paths/device/inodes, final earlier images, review VMs 61610/6233/85869 and
the mounted APFS evidence image on miniTB. One build/harness here, no physical
media, host reboot, Actions or merge. Clean matched proof source `1a62be92` passes 109 fresh-process
interruption/I/O/reconciliation/refusal steps and both fresh-B restore/reboot
lifetimes. Full host checks on `bc6c6dd4` pass 17 publication and 16 native
export groups, 88 installation tests (one optional skip), 27 workspace groups
and profile/session/desktop/storage/fsync/docs checks. Final `1a62be92` repeats
17 publication groups/native integration and a matched build with all three
complete guest payloads unchanged. I/O faults are Python boundary injection. Raw audit verifies 18 complete publications,
three gzip streams, 166 installed base files and unchanged original A/B/transport
plus baselines. B uses `recovered_b`, UID/GID 3050/3051 and its own machine state;
used-B native inspection and byte-identical re-export pass. Original source
paths/device/inodes/times/hashes stay intact. All owned compile/guests stopped;
heavy slot returned through profiles coordinator. Full evidence survives in the
mounted APFS image under `export-publication/proof-mn6magg7`; committed manifest
and restored screenshot link from the installation guide. PR364 is scoped for
review, no merge requested. Later main `8c891b20` leaves installation/profile/
native-export sources unchanged; runtime proof attribution remains `1a62be92`.

## PR360 current-main merge review — ready

User authorizes review and merge if ready, preserving uncertain media and review
VMs and coordinating PR317. Reviewed `faf760d5` with no blocking finding and
integrated actual main `5f670602` as `ce5dd654`. The main delta adds Haswell audit
tooling/documentation; native block/claim/exFAT/VFS, inspector, wrapper and tests
match the qualified source. Production/runtime code is unchanged by this PR.

Verified the frozen 44-file archive and all 15 captured sources against the
immutable commit. Independently reviewed PR317 receipt/log hashes confirm its
27 strict and 27 ASan/UBSan synthetic groups and successful omitted-backup
negative control. Its initial exFAT fixture run could not preserve mode/hardlink
semantics; the APFS rerun passes. macOS LeakSanitizer is unsupported: its supported
sanitizer pass uses `detect_leaks=0`, with no leak-sanitizer acceptance claimed.
The independent reviewer did not reread uncertain media or operate review VMs.

Fresh current-main 27 diagnostic/selection groups, storage lease/workspace/USB
regressions and documentation/whitespace checks pass. Reinspection of all three
uncertain images, fault backup and clean control matches the original full-image
SHA-256 and device/inode/ownership/link-count/mode/size/mtime/ctime stamps, plus
PR349 explicit-range and PR360 GPT metadata. Diagnostic writes/flushes remain
zero, uncertain images stay `0444`, and control stays `0644`. Review VMs
61610/6233/85869 stay running and untouched. No new OS/VM or live/physical-media
acceptance is claimed for this host-only change. Review evidence survives in
`.local/filesystem-evidence/pr360-review/` outside `build`.

PR317 owner confirms no new contract/lifetime overlap at `649e34df`, keeping
scope coordination distinct from its independent source review. Published
storage failure remains sticky; GPT/marker observations grant no authentication,
repair, replay, transport recovery, remount or writable-admission authority.
512-byte sectors, conservative native attribute policy and exactly one Basic
Data candidate remain explicit limits. Review is ready for authorized merge.

The merge guard subsequently held delivery when main advanced. Integrated
Files folder-picker main `bc3d4933` as `f4769af5`, synchronizing Apps `b2b93f65`
and Widgets `b3fa806a` and preserving its host record. All qualified native/tool
sources remain identical. Fresh 27-group checks and retained-media comparisons
pass again; no new runtime/UI acceptance is claimed by this host-only review.

Next proposed bounded milestone: **explicit partition-GUID selection for offline
multi-volume workspace images**. Add a caller-supplied GUID option which requires
one matching Basic Data partition in the already validated primary/backup map,
then retains the existing workspace marker/metadata inspection. This addresses
the current conservative refusal of all multiple-Basic-Data images. Preserve
that automatic ambiguity refusal; never select a first/alternate partition on
missing/wrong GUID, unsupported type, corrupt map or failed workspace inspection.
Research reuse of native GUID/map handling first, coordinate with PR317, and
verify wrong/missing/duplicate identities plus multi-volume fixtures and unchanged
retained-image hashes/permissions. No writable admission, repair, replay or
source/orphan export. This proposal is not implemented by PR360.


## GPT-aware workspace diagnostics — host qualified

User authorizes native GPT reuse review, offline read-only selection and
corrupt/ambiguous-map qualification. Base `f4ea0ccb`, isolated filesystem checkout,
branch `device/apple-silicon/filesystem-gpt-inspection`. Reuse `block_gpt_scan`
in a separate host adapter; native primary validation remains unchanged. Add
host-only backup agreement checks and conservative single Basic Data selection
before the existing native workspace inspector. No production block/process/USB
changes, writable admission, repair or replay. Coordinate with PR317; preserve
review VMs 61610/6233/85869 and all uncertain media. Prove matching explicit-range
reports, corrupt/ambiguous refusals and unchanged whole-image hashes/permissions.

Implementation `c2daff82` reuses unchanged native primary parsing and adds only
host backup agreement/selection. All five retained inputs match PR349 ranges,
metadata, whole-file hashes and full identity/permission stamps. Uncertain inputs
remain `0444` and dirty/four-leak; clean control remains `0644`. 27 selection/diagnostic
groups, storage lease/workspace/USB regressions and halt-on-error ASan/UBSan pass.
An omitted-backup-check negative control is detected. Logical sectors are 512;
multiple Basic Data candidates are conservatively refused, and the native
read-only-attribute refusal policy is retained. Explicit paired ranges stay
compatible; mixed selector/explicit arguments refuse. No source/orphan export,
sidecar replay or production runtime changes. Evidence is retained outside build
at `.local/filesystem-evidence/gpt-workspace-inspection/`. Review VMs remain live
and untouched; PR317 reports no overlap, with independent source review separate.
No fresh OS/VM/physical-media acceptance is claimed for this host-only change.

## Session switching — delivered and verified November 4, 2026

User authorized cooperative session ending, no-reboot profile switching,
coordination, verification and merge. Coordinator used isolated
`SrvrOS-migration-review`; Profiles owner supplied OS/Apps changes in
`SrvrOS-profile-326-review`; runtime owner independently reviewed scope ownership.
Runtime PR354 merged as `f58e0725`. Apps9 (`2a8bc2d9`) merged as `c3ad11b1`,
then OS355 (`c750e02d`) as `82face72`. Both merge trees equal reviewed heads. UI pin
`586bd002`, Ports `d760e541` and actual main `f58e0725` are preserved.

Ordinary desktop source is `c55a26da`; `3658d8fd` changes only opt-in lifetimeprobe
console logging and is the matched full graphical proof source. Later `919524bd`
changes proof tools only, and all three build payload hashes are identical.
Current source passes focused actual-source host checks, including supervisor,
preferences flush/retirement, Files/picker and desktop app-failure/Alt-Tab cases.
Runtime, supervisor, preferences and desktop-session ASan/UBSan checks pass.
On Darwin the desktop fixture needs `_DARWIN_C_SOURCE`, `-dead_strip` and an
expanded 65520 KiB stack for its ASan-instrumented large frame; the initial
8176 KiB stack failure remains recorded. `test-profile-switch` covers supervisor
and preferences; also run `test-desktop` for compositor regressions.

The accepted composite contains three disposable QEMU lifetimes. Original
`build/review/profile-switch/proof-_b3okkzh` completes graphical A→B→A plus
640×480 keyboard Cancel/switch and all storage checks reached before env audit.
Its receipt remains FAIL because the shell builtin env ignored redirection.
`build/review/profile-switch-context/proof-x_3cf1z2` is a separate PASS: independent
copies of the stopped original disks, exact same guest payloads, real external
env/pwd captures, A→B→A and all six variables/cwd without duplicate keys. The
owner independently audited originals, copies, ten installed binaries, protected
regions, identities/preferences/bindings, 16 MiB copy, 1 MiB export, saved Text
and Sketch, machine settings and both normal/640 rendered states. Original hashes
remain unchanged; prior FAIL receipts are never rewritten. See the
[composite receipt](../assets/screenshots/profile-switch-review.json).

The actual journey verifies successful/canceled/failed save, partial close plus
Cancel, accepted work finishing before commit, direct app error cancellation and
explicit retry, and a held orphan blocking release until natural exit. The
supervisor requires root exit, successful revoke, authoritative zero membership
and release before the fresh chooser; unknown/error states never claim completion.
New launches pause while ending, but Alt-Tab among existing windows remains
available. Cancel retains the profile; queued app closes may finish.

Parent build uses a task-owned 16 GiB regular-file APFS image on miniTB, mounted
at `.local/session-switch-review/runtime-volume`; build is a symlink. Accepted
payloads, source snapshots, receipts, raw images and rendered evidence are
stream-verified outside build in the external task backup recorded by the
composite receipt. Earlier creation/installation evidence paths/inodes and review
VMs remain untouched. All task proof guests stopped; the heavy window is released
to browser work. Actions remain disabled. No physical-media, power-loss,
authentication, permission-enforcement or concurrent-session acceptance is added.
Actual OS main pins reviewed Apps `2a8bc2d9`, whose tree equals merged Apps main.
Final comparison confirms only proof tools/docs changed after guest source
`3658d8fd`; retained three payload and relevant host source hashes still match.
No new VM run is claimed for the docs-only delivery record. No further work is
required for this target.

## Desktop profile creation — integration delivered November 4, 2026

Coordinator used `SrvrOS-migration-review` on
`device/apple-silicon/profile-create-review` for independent source, rendered-state
and retained-image review; no duplicate VM run or runtime edit. Apps #8 merged
first as `f4017137`, then OS #348 as `0fb4ed6c`; both merge trees equal their
reviewed heads (`0bf8e137` and `d63369d5`). Actual main is integrated locally,
with both implementation and filesystem owner records preserved.

The accepted `1ef0ccdd` proof passes all 20 VM lifetimes, five recovery boundaries,
creation through both entry points, remembered reboot selection and migration to
second installed B. Parent independently read initial/final A/B and every stopped
and recovered profile, verified all 37 archive streams and all 380 backup members,
and reviewed app/chooser/640 × 480/refusal/recovery/document screenshots.
Matched build, 25 CLI groups and focused host/sanitizer checks pass as recorded
by the implementation owner. Host-only main integration preserves the original
runtime proof attribution; no new guest build/run is claimed.

The [review receipt](../assets/screenshots/profile-create-review.json) records
exact sources, merges, hashes and limits. Audit results remain outside build at
`.local/profile-create-review/`; owner evidence remains at
`SrvrOS-profile-326-review/.local/profile-create/proof-hhj_ogf8/`. Original raw
A/B/transport/baselines and existing review VMs remain untouched. Creation task
VMs stopped and resources handed back to the installation owner for its separately
authorized fresh-v2-B proof. Actions remain disabled. This QEMU milestone is
complete; physical-media, arbitrary power-loss and account-security acceptance
remain separate.

## Desktop profile creation — qualified for coordinated review

User authorizes chooser/Profiles creation, recovery, remembered reboot and
migration to a second installation. Coordinator owns independent review and
Apps-first/OS-second merges. Isolated checkout `SrvrOS-profile-326-review`, OS
`device/apple-silicon/profile-create`; accepted clean source `1ef0ccdd` includes
actual main `6225e4d1`, Apps `0bf8e137` (Files `2ddea66`), UI `586bd002` and
Ports `d760e541`. Apps8 precedes OS348. Final follow-up changes evidence/docs only.

Matched build and profile/catalog/desktop/fsync/docs checks pass. All 25 CLI
groups and real-CLI catalog recovery tests pass under ASan/UBSan. The final
`build/review/profile-create/proof-hhj_ogf8/receipt.json` records PASS for all 20
VM lifetimes: both entry points, empty/default state, dynamic distinct UUIDs,
remembered A, selected Text/binary save and graphical migration to independently
installed B, B selection/reboot/readback, all five interrupted creation/recovery
boundaries including published-journal reconciliation, invalid/occupied/capacity
refusals, and 640 × 480 Ctrl-A/Undo/Redo/Tab. Exact data/defaults/identity,
local/machine/legacy/unselected state, binaries, allocation and protected regions
pass. Parent independently verified all 37 archive streams and actual A/B plus
all stopped/recovered images. Portable manifest/screenshots live in the profile
guide; full evidence/matched artifacts/sources survive outside build cleanup at
`.local/profile-create/proof-hhj_ogf8/`. Keep primary raw images and baselines for
audit/follow-up. Sampled busy frames are not labeled as completion evidence.

Creation uses a checked random UUID metadata identifier and self-contained
create-v1 journal in the existing transaction engine; import-v1 is preserved.
Random may use its existing PRNG fallback. Authentication/permission enforcement
remain separate. Legacy startup/current app homes are unchanged; no forced
onboarding or security/kernel/filesystem architecture changes. No physical,
real power-loss or Actions qualification. Review VMs 6233/61610/85869 remain
untouched. Implementation is complete; hand exact heads/evidence to coordinator
for independent merge, then release resources for the installation owner's
separately authorized fresh-v2-B four-boot proof.

Actual main `ba35d16c` is subsequently merged (`dcf69557`) with both unit records
preserved. Only host-test-guarded exFAT/inspector code, a host target and docs are
added. Actual production preprocessing proves identical guest exFAT input; all
148 retained build artifacts/metadata and proof tools remain byte-identical.
The integration receipt preserves original proof attribution without a new
build/VM claim. Final follow-up records integration evidence and docs only.

## PR349 current-main merge review — ready

User authorizes review and merge if ready, preserving uncertain media and review
VMs and coordinating PR317. Reviewed `7b40686a` with no blocking finding. Merged
actual main `6225e4d1` as `e853ef90`, preserving Files/profile and Air6,1 records;
Apps `2ddea666`, Widgets `586bd002`, Ports `d760e541` are synchronized. Inspector,
shim, Python contracts and native exFAT/VFS sources match the qualified head.
Production-preprocessed exFAT tokens match current main exactly. No new runtime
filesystem/process/transport or admission-policy change is introduced.

Fresh 14 diagnostic groups, 19 strict-inspection regression groups, storage
lease/workspace/USB regressions and matched OS build pass on the integrated
source. The unchanged-source ASan/UBSan and omitted-blocking negative-control
evidence is verified and retained. Before/after whole-file SHA-256 and full
identity/ownership/mode stamps for all three uncertain images, accepted fault
backup and clean control match their original qualification. All diagnostic
write/flush counts remain zero; uncertain images remain mode `0444`. Review VMs
61610/6233/85869 stay running and untouched. Complete review evidence survives
outside build in `.local/filesystem-evidence/pr349-review/`.

PR317 owner confirms no new overlap or lifetime constraint at current published
head `ae3b39b9`; this is scope coordination, not an independent diff review.
Published-storage failure stays sticky; diagnostics confer no replay, transport
recovery, repair, remount or writable-admission authority. No live/physical media,
new VM, reboot or hosted Actions. Current-main review is ready for authorized
merge; explicit ranges and unauthenticated marker syntax remain documented limits.

Next proposed bounded milestone: **GPT-aware read-only workspace selection**.
Remove manual offset entry for preserved whole-disk images by researching reuse
of the existing native GPT map and host validation before adding an adapter.
Require valid bounded partition metadata and one unambiguous workspace candidate;
refuse corrupt/overlapping/ambiguous maps. Compare reports against the existing
explicit-range results on retained clean/uncertain images; verify unchanged
whole-file hashes/permissions and malformed-map refusals on disposable fixtures.
Preserve strict admission, metadata-only output, review VMs and uncertain media;
coordinate any block/GPT boundary with PR317. No repair, writable admission or
source/orphan export. This proposal is not implemented by PR349.


## Uncertain workspace read-only inspection — host qualified

User authorizes offline read-only inspection in `SrvrOS-filesystem`, branch
`device/apple-silicon/filesystem-uncertain-inspection`, base `83e5d1ad`. Reuse
the native installation inspector and inherited O_RDONLY regular-file shim;
add only a host-test diagnostic entry in exfat.c, forcing write blocking before
sidecar loading. No process.c, USB/BOT, live transport or production runtime
change. PR317 owner through `04b82bdd` confirms no lifetime overlap; published-storage
failure remains sticky and diagnostic output cannot authorize repair/remount.
Preserve all uncertain images and review VMs 61610/6233/85869. Qualify bounded
metadata-only output, explicit ranges, unchanged hashes/identity/permissions,
default strict admission and malformed/refusal cases before draft delivery.

Implementation `859342b2` integrates main `5ed7f015` as `787c8daa`;
Ports is synchronized to `d760e541`. Matched OS build, 14 diagnostic and 19
existing inspector groups, storage regressions and halt-on-error ASan/UBSan pass.
Production-preprocessed exFAT tokens equal the baseline. Removing forced
blocking makes the clean diagnostic qualification fail as expected. All three
uncertain images and the accepted fault backup retain whole-image hashes,
identity/ownership/mode `0444`; clean control remains `0644`. Dirty inputs report
four leaked clusters and a 28-byte source entry; clean control has no allocation
errors and source size 12,289. No source content or orphan export. Evidence is
backed up under `.local/filesystem-evidence/workspace-inspection/`; see the
filesystem guide for explicit-range, metadata and admission limits. No fresh VM
is needed for a host-only path; existing review guests stay untouched.

## Graphical profile transfer — qualified for review

User authorized the Profiles app, reviewed export/import and disposable two-VM
qualification; authentication and permission enforcement remain separate. Work
uses `SrvrOS-profile-326-review`, branch `device/apple-silicon/profile-transfer`.
Final GUI proof source `f2360267` includes main `7ed98371`, Apps `b2220909`, UI
`9eaaa74e` and Ports `747cca28`. Receipt `proof-yuylqeu1/receipt.json` records
PASS across all 19 VM lifetimes, including all five recovery checkpoints,
interrupted export, full identity/six preferences/exact selected bytes, four
exclusion fixtures, chooser/reboot/Text and real 640 × 480 scrolling review.
Host and ASan/UBSan checks pass; full evidence, matched artifacts and sources are
byte-verified outside `build` in `.local/profile-transfer/final-proof-yuylqeu1/`.
The portable-profile guide and committed screenshot manifest record exact hashes,
checks, preservation and qualification limits.

Latest main `a64661e9` is integrated after proof. Clean source `13a0ca82` passes
a fresh matched build, focused checks and installed-root/export suite (70 pass,
one optional skip). Of 144 payloads, 143 are identical;
only sysabi diagnostics change and bc is added. Profile/GUI/proof-tool sources
are unchanged. The committed integration receipt preserves both source
attributions and all hashes. Host image helper functions used by the proof are
unchanged; only its CLI export dispatcher is added. Apps PR6 has merged first;
OS PR333 is ready for the coordinator.
The coordinator owns independent combined review and merging; hold these merges.
The installation owner separately proves offline used-image export and fresh
restoration. Preserve the primary checkout and review VMs 6233/61610/85869. No
physical media/reboot or Actions; one build/harness at a time. Completed proof
snapshots are losslessly compressed only after byte verification and last use,
with a bounded archive budget and retained restore mapping.
## PR342 integrated-main merge review — ready

User authorizes review and merge if ready. Reuse isolated
`SrvrOS-installation-io` and the export branch, initial head `1a19e2c6`;
actual main `7ef140ef` (bc integration) is merged as `e5088ac2`, Ports
`78fb8184`. Own review, affected verification and continuity only. Inspect
current filesystem/profile contracts and retain the source-attributed export
proof; unmerged desktop-transfer PR333 remains independently scoped. Preserve
review VMs 61610/6233/85869, existing evidence and other checkouts. One build or
harness here, no physical media/reboot/Actions. Start with bounded host checks
and streamed retained evidence under shared disk pressure, then determine which
runtime proof is affected before the authorized merge.

No material finding or unresolved thread. Fresh combined checks pass (70 passing
installation tests, one optional skip, 15 export and 19 inspection groups), plus
profile/guest and documentation checks. Clean matched build `87c5b786` preserves
all ten proof-consumed artifacts. Complete base payload comparison adds only bc
aliases and the previously reviewed sysabi fixture differences; native read-only
admission passes. Streamed seven compressed images, verified 16 screenshots/11
artifacts and all 33 original proof steps. No changed runtime contract invalidates
the source-attributed four-boot proof, so no new VM is needed. Review VMs stay
live and untouched. Evidence survives at `.local/installation-evidence/pr342-review`.
Inactive inspection/fsync images retain verified compressed bytes and historical
inode mappings. Ready for authorized merge. Next proposal: export-publication
inspection/reconciliation for retained complete output after interruption or
uncertain sync; reuse current codec/source/fresh-install and host-publication
contracts, with no dependency on unmerged desktop-transfer UI.

## Offline selected-profile export — qualified

User authorizes implementation, fresh-install restoration/refusal proof and a
scoped PR. Reuse isolated `SrvrOS-installation-io`, branch
`device/apple-silicon/installed-profile-export`, integrated main `a37eb7b2`.
Own separate host export command, bounded inherited-read-only-fd document reader,
focused tests, proof and installation docs. Reuse PR336 inspection, strict v1
portable bundle rules, existing v2 fresh installation plans and integrated clean
filesystem/profile contracts. No kernel, account, mount, recovery or profile-policy
implementation; PR333 desktop transfer remains independent and PR338's managed
salvage qualification changes no export policy. Export only explicit Documents
files and portable identity/settings;
exclude implicit local/machine/session state. Refuse uncertain source/output
without replacement; preserve historical receipts. Acceptance is A edit/save/
reboot, direct stopped-image export, fresh B with different disk/home/local
bindings and reboot/readback, plus read-only/refusal snapshots and provenance.
Preserve VMs 61610/6233/85869 and primary/other checkouts; one build/harness here,
no physical media, host reboot, Actions or merge requested.

Clean `ca90437a` consumes main `f0c88a6d`/PR337 and Ports `747cca28`.
Matched build, 70 passing installation tests with one default skip (15 export,
19 inspection groups), profile/guest checks and real boundary/fault tests pass.
Four installed-only EFI lifetimes prove A saved/reopened data, two identical
direct exports, fresh B with different disk/home/local binding and machine
settings, then B reboot/readback. B preboot checks exclusions. Sixteen matched
export refusals, five used inspections and ten strict publication refusals
preserve source/stage/output bytes and historical receipts. All task VMs stopped;
review VMs stay live. The 67-file raw proof and matched artifacts are byte-verified
outside cleanup at `.local/installation-evidence/export-proof-r29pmoja`.
Reopened B Text was visually checked. Original proof target paths/inodes remain
recorded as history. Superseded IO images retain exact bytes in verified
gzip archives with compression manifests; no earlier evidence was discarded.
Status: proof complete, scoped draft publication; no merge requested.

Final refresh consumes main `819956be`/PR338/339/340. Fresh host checks and matched
build pass. All consumed artifact/tool/native-source hashes stay identical;
complete base payload comparison changes only `sysabi` and its legacy alias.
The new base passes native read-only admission with zero writes/flushes. The
four-boot proof retains its clean `ca90437a` attribution, with refresh evidence
recorded separately in the portable receipt and accepted archive.
Post-publication headroom cleanup preserved seven inactive proof image pairs as
verified gzip streams. Receipts/screenshots keep their paths, matched artifacts
stay uncompressed, and the compression mapping records exact restoration hashes
and historical-only inode identities. The EOF whitespace trim changes no native
tokens. PR342 remains held for independent review; no new build/VM proof is
started pending merged profile-transfer dependency identities.

## PR338 managed filesystem merge review

Review consumes main `a37eb7b2`, then `f0c88a6d` and `b78e3ed5`, preserving all
host notices. Revalidated all 154 original evidence hashes. After jq changed the
runtime image, matched `1e83ee2c` passes fresh three-boot managed USB qualification
and all 11 canonical/CLI cases. Complete fresh proof backups are independently
cloned/hashed (154 files) at `.local/filesystem-evidence/pr338-review/`. Focused
host checks and 19 installation-inspection tests pass using the documented Darwin
feature macro. PR317 owner reports no current blocker; explicit slot/terminal
work stays separate. Review VMs 61610, 6233 and 85869 remain untouched; all review
guests stopped. See the [filesystem contract](../filesystem-layout.md) for limits
and the next proposed late-flush proof. User authorized merge if ready.

## Managed USB workspace filesystem proof

Isolated `SrvrOS-filesystem`, branch
`device/apple-silicon/filesystem-managed-salvage`, consumes main `5634cd9d` and
subsequently `62b0708e`. PR317 lifetime review precedes the fixture-only BOT fault;
no terminal stop/reclaim or production process/block/driver changes. Matched
`3c480516` passes clean control, retained-reader salvage/failed retirement and
restart readback through actual workspace commands; canonical compatibility
passes all 11 cases. Combined `351eb986` produces identical tested payloads.
The [filesystem contract](../filesystem-layout.md) records exact limits and
154-file SHA-256-verified backups outside build cleanup. All task VMs stopped;
review VMs 61610, 6233 and 85869 and primary checkout remain untouched. Delivery
is a scoped draft PR; no physical trial, hosted Actions or merge requested.

## PR336 integrated-main merge review — ready

User authorizes review and merge if ready. Reuse the isolated
`SrvrOS-installation-io` checkout and existing inspection branch at `b3c6a694`;
fetched main remains `62b0708e`. Own review/tests, proof-equivalence receipt and
installation continuity documentation only. Inspect filesystem/profile contracts
and pending PR333 without consuming unmerged changes. Preserve review VMs
61610/6233/85869, primary checkout and prior evidence; one build/harness here,
no physical media, host reboot or Actions.

Review finds no material blocker or unresolved thread. Fresh installation checks
pass (55 passing and one default skip, including 19 inspection groups), as do
profile/guest and documentation checks. All accepted artifact/tool/native-source
and build-output hashes match; the retained used stage matches its final proof
snapshot. Two fresh read-only used inspections pass and strict publication
inspection/reconciliation still refuse, preserving stage/source/receipt bytes.
Unchanged main/runtime inputs preserve the source-attributed two-boot and refusal
proof; no new VM is needed. Review receipt/logs/script survive at
`.local/installation-evidence/pr336-review`. Ready for the authorized merge.
Next proposal: read-only selected-profile export directly from a used image,
using a bounded read-only document reader, strict portable bundle codec and
fresh-install restoration proof. Dependencies and acceptance are in the
installation guide; no dependency on unmerged desktop-transfer/salvage work.

## Read-only used-installation inspection — qualified

User authorized a scoped PR with used-image and refusal proof. Reuse isolated
`SrvrOS-installation-io`, branch `device/apple-silicon/installed-state-inspection`,
main `5634cd9d`. Inspect current filesystem/profile contracts; own the separate
host inspector, inherited-read-only-fd native metadata reader, CLI/tests and proof.
Original publication/reconciliation rules remain unchanged; receipts stay
historical after guest use. No kernel/provisioning/profile-policy implementation.
Validate boot/root identity, current allocation/admission and bounded profile
metadata; refuse uncertain state without cleanup. Preserve review VMs
61610/6233/85869 and primary checkout, one build/harness at a time, no physical
media/reboot/Actions. Acceptance/evidence are recorded in the installation guide.

Clean `ff974bdf` passes the matched build, 19 new inspection groups and combined
installation/profile checks. The real two-boot proof records six successful
pristine/used inspections, 23 mutation refusals plus a busy lock, four unchanged
publication refusals and exact source/stage/receipt preservation. Guest profile
identity/preferences/data/env/apps and protected regions pass; native writes and
flushes stay zero. Reopened Text was visually checked. Raw proof and artifacts
are byte-verified outside build cleanup at
`.local/installation-evidence/used-proof-4k419y9m`. Review VMs remain live and
untouched; task VMs stopped. Publish a scoped draft PR; no merge requested.
Used v2 needs its retained profile snapshot, used v1 its exact old data source.
On-disk consistency is not authentication, live health or physical durability.
Final publication refresh integrates main `62b0708e`/PR335, an unrelated
host-only Haswell audit. Fresh combined host and documentation checks pass;
all proof tool/native-source and matched artifact hashes remain unchanged.
The accepted VM evidence retains its original clean-source attribution.

## PR330 merge review

Final refresh consumes main `10890eed`/PR329 as `740869f0`. Fresh file-fsync,
installation/profile/chooser/guest checks and the matched build pass; the full
seven-error/two-boot production proof was rerun because guest save uses the
changed syscall. All matrix component hashes still match. Verified raw proof
and artifacts survive at `.local/installation-evidence/pr330-fsync-review`.
This supersedes the earlier unchanged-main runtime-equivalence assessment.
Review VMs remain live and untouched; ready for authorized merge.

Initial review, authorized to merge if ready: main `c90f3522` was already
integrated in `5d0fa39e`; independent review finds no material blocker or unresolved
thread. Fresh installation/profile/chooser/guest checks and the matched build
pass. All matrix/smoke tool and artifact hashes, receipt hashes and the final raw
stage snapshot match accepted evidence, preserving the 436-case/seven-refusal/
two-negative-control/seven-production-error/two-boot proof without another VM.
Review logs and build metadata survive at `.local/installation-evidence/pr330-review`.
Original review VMs remain live and untouched; no physical work or Actions.
Ready for authorized merge. Next proposal is read-only post-boot installed-state
inspection with the existing filesystem/profile refusal boundaries and a bounded
read-only metadata reader; see the installation guide for dependencies/acceptance.

## Host publication I/O-failure qualification — complete

User authorized a scoped PR with write/sync/link/unlink failure, reconciliation
and refusal proof in isolated `SrvrOS-installation-io`, branch
`device/apple-silicon/install-publication-io-qualification`, main `c90f3522`.
Own host publication tool/fault fixtures and installation docs only. Latest
integrated filesystem/profile contracts, including PR326's identity metadata and
PR327/328 salvage boundaries, are inspected and consumed. Separate storage-guard
work stays intact in the earlier checkout, with private build outputs here. Reconciliation
must re-establish verified stage-file and namespace syncs after uncertain errors,
including an already visible ready receipt. No guest or kernel policy changes.
Preserve review VMs 61610, 6233 and 85869, primary checkout and accepted evidence.
One build/harness at a time; no physical media, reboot or Actions. Acceptance
and exact evidence are recorded in `docs/disk-installation.md`.

Clean `3eae3223` passes 436 bounded host fault cases, seven refusal controls and
two source-mutant negative controls. Every recorded matrix component hash still
matches after consuming `c90f3522`/Ports `ca749517`. Fresh host checks and the
matched full build pass at `b6ffb556`; the production image/driver proof reports
all seven selected errors, reconciles identical candidate bytes, and passes
two edit/save/reboot/readback boots. Source/profile/machine/protected-region
and allocation checks pass; guest-used images refuse recovery without mutation.
Reopened Text was visually checked. Byte-verified raw evidence and artifacts:
`.local/installation-evidence/io-proof-j8xbfmgc`. Original task VMs stopped;
review VMs remain live and untouched. Publish a scoped draft; no merge requested.
Power loss, media/device faults and automatic repair remain outside acceptance.

## PR326 merge review — complete

User authorized review, fixes and merge after passing checks. Review the chooser,
remembered selection and read-only recovery preflight, integrating main `1f177761`
(PR327's salvage helper) after starting from `4b5ddb7c`,
preserving guest import ownership, filesystem policy, authentication and
permission enforcement as separate concerns. The branch is conflict-free and
has no existing review findings. Review found no blocker within the documented
transaction/selection scope; preserve both test targets in the Makefile merge
conflict. Fresh host checks, 29 installation tests, ASan/UBSan CLI/catalog checks
and the full matched build pass. Because the rebuilt kernel/bootstrap differ
from the earlier proof, clean `115899c3` passes a fresh complete 14-lifetime VM
proof, with small-screen and recovery screenshots inspected. Exact receipt and
scope are in [portable profiles](../portable-profiles.md#pr326-merge-review).
Evidence/artifacts are verified outside build cleanup at
`.local/profile-326-review/proof-yrfw5f6o/`. Ready for authorized merge.
A bounded additional Escape/Enter guest probe passed without
starting a selection write or recovery. Only disposable copies were touched.
Use isolated `SrvrOS-profile-326-review` because separate proof-storage work is
active in `SrvrOS-profiles`; preserve its uncommitted files. Primary checkout and
review VMs remain untouched, with no Actions or physical trial requested.

## Desktop profile chooser — proof complete

User authorized the desktop chooser, installation-local remembered selection
and recovery status with two disposable VM installations. Isolated checkout
`SrvrOS-profiles`, branch `device/apple-silicon/profile-chooser`, consumes merged
main `4f5edb0e`, Apps `3cf32af2`, UI `9eaaa74e` and Ports `5e994f53`. Own startup
chooser/catalog, local choice persistence, shared read-only guest recovery
preflight, host tests and the new proof harness. Existing import ownership,
filesystem writeback/salvage policy, authentication and permission enforcement
remain separate. Installation publication recovery PR325 is independently owned.

Clean implementation `3f9c225a` passes the full matched build, focused host checks
and 14 VM lifetimes covering independent remembered choices, guest migration,
640 × 480 interaction, interrupted import recovery and blocked-state preservation.
Prior unchanged code also passes the desktop host suite and ASan/UBSan. The
legacy installed desktop and installation-profile regressions pass. Exact source,
receipt, screenshots, limits and reproduction are in
[portable profiles](../portable-profiles.md#desktop-chooser-milestone--complete-for-review).
Evidence and matched artifacts are byte-verified outside build cleanup at
`.local/profile-chooser-evidence/proof-3zcf8_ih/`; earlier failed proof attempts
remain retained. Final acceptance changes only documentation/screenshots.

All task VMs are stopped. Review VMs 61610, 6233 and 85869 remain running and
untouched, with the primary checkout preserved. No physical media, reboot,
Actions or merge requested. Delivery is a scoped draft PR for review.

Published as [PR326](https://github.com/PaulMDemers/SrvrOS/pull/326). Main
`4b5ddb7c` (PR325) is now integrated, preserving both unit-record sections.
Guest runtime trees and all recorded build payload hashes are identical to the
accepted chooser proof; its source attribution stays unchanged. Fresh combined
29 installation and chooser/profile host checks pass. The portable-profile
integration receipt records exact source/hash equivalence and host-tool changes.

## PR325 merge review

User authorized review and merge if ready. Candidate `8b4619b6` integrates main
`4f5edb0e` and PR323's host-only salvage qualification. Independent review finds
no blocker in the bounded recovery contract. Fresh 35 installation tests and
profile/session/bundle/adapter checks pass. The accepted sequential full build
and unchanged tools reproduce all original proof input hashes, preserving the
nine-interruption/sixteen-refusal/two-restart/two-boot evidence without another
VM. Review receipt/logs survive at `.local/installation-evidence/pr325-review`;
see the installation guide for the portable receipt and equivalence details.
Review PIDs 61610, 6233 and 85869 remain live and untouched; primary checkout
preserved. Ready for authorized merge. Next proposal is bounded host publication
I/O-failure qualification, retaining filesystem/profile refusal contracts.

## Interrupted publication recovery — proof complete

User authorized a scoped inspect/reconcile PR and interruption/refusal proof in
`SrvrOS-installation`, branch `device/apple-silicon/install-publication-recovery`.
Base main `0cba30a1` includes PR321 and the inspected test-only PR322 failure
qualification. Profile guest PR320's pending-import/unknown-state rules remain
separate. Own installation publication API/CLI/tests and a new proof; no guest,
kernel, filesystem or profile policy edits. Reconcile only previously verified
unbooted output; uncertain state is preserved. Process-restart boundaries are
qualified, not power cuts or transport-failure repair.

Preserve VMs 61610, 6233 and 85869 and accepted evidence. Run one build/harness
at a time. No physical media, reboot or Actions. Current acceptance and exact
evidence are recorded in `docs/disk-installation.md`.

Clean `291f469e` passes the matched full build, eight recovery host groups plus
existing installation/profile regressions, and nine actual apply-interruption
boundaries. Three early states refuse untouched; six verified states reconcile
without candidate-byte changes. Two reconciliation interruptions restart safely;
16 corruption/refusal cases preserve state. A reconciled profile image passes
edit/save and reboot/readback; subsequent guest writes cause reconciliation to
refuse while retaining its ready receipt. Verified raw evidence and artifacts:
`.local/installation-evidence/recovery-d86be75i`. Task VMs stopped; original
review PIDs remain live. Delivery is a scoped draft PR; no merge requested.

## PR321 merge review

Final candidate `d0910498` consumes newer main `a8e1fca1` and PR320's guest import
startup guard. Fresh full build, profile/installation/guest host checks and the
complete four-boot/12-refusal proof pass. Verified evidence and matching artifacts
survive at `.local/installation-evidence/pr321-current-tkf2agxs`. Task VMs stopped;
review VMs 61610, 6233 and 85869 remain live and untouched. This refresh supersedes
the initial equivalence-only readiness assessment below.

User authorized review/merge of profile plans. Candidate `6de308a1` integrates
current main `805519b2`; focused installation/profile host checks and full build
pass. Runtime equivalence preserves the four-boot/12-refusal acceptance from
`bf6efeb2`: only unused sysabi fixture payloads changed, including their archive
copies; kernel, minimal bootstrap, drivers and all exercised apps/data match.
Evidence/logs are retained at `.local/installation-evidence/pr321-review`.
No additional VM was required; review VMs 61610, 6233 and 85869 remain untouched.
See PR321 for merge state and the installation document for the proposed bounded
interrupted-publication inspection/recovery checkpoint.

## Profile-aware installation plans — proof complete

User authorized a scoped PR and two-installation persistence/refusal proof in
`SrvrOS-installation`, branch `device/apple-silicon/profile-install-plans`, main
`c7be6574`. Consume merged profile PR309/314, namespace PR313 and acceptance PR318;
Apps pin `3cf32af2`, Ports pin `5e994f53`. Own installation plans/tests and new
proof harness; shared profile preflight is extracted from the existing adapter.
The existing installed/canonical harnesses and guest namespace files remain the
filesystem owner's active scope. Preserve VMs 61610, 6233 and 85869; run one
build/harness at a time. No physical media, reboot or Actions. Current acceptance
and exact evidence are recorded in `docs/disk-installation.md`.

Clean `bf6efeb2` passes the matched build, four boots across two version-2 planned
EFI installations, 12 installation refusals and 12 invalid session selections.
Profile UUID/text/binary/preferences persist from A to B; disk GUID, home and
local bindings differ; both machine settings remain exact. Allocation/protected
region and source-preservation checks pass. Host checks include 27 installation
tests, profile/session checks, 13 bundle groups and seven adapter tests. Retained
evidence/artifacts are verified at
`.local/installation-evidence/profile-plans-l1_8_9zl`. The earlier v1 trial is
compressed and retained separately; v2 prevents older apply tools ignoring the
profile. PR319's optional filesystem fixture landed independently during proof.
Task VMs are stopped; the three original review VMs remain live. Delivery is a
scoped draft PR; no merge is requested by this milestone.

## PR315 merge review

Current-main `56e1f950` includes filesystem PR313 and profile-desktop PR314.
Clean reviewed candidate `57fcf482` rebuilt and passed all 11 canonical installed
VM cases after replacing the early Text startup-log wait with window-publication
readiness. Exact save/reopen and no-write recovery requirements remain enforced.
Focused installation, namespace and profile host checks pass. Evidence/artifacts
are verified outside build at `.local/installation-evidence/pr315-5wv8f9vm`.
All task VMs are stopped; original review PIDs 61610, 6233 and 85869 are preserved.
The user authorized merge if ready; see PR315 for the final state and the
installation document for the next profile-aware installation-plan scope.

## Canonical-path installation — proof complete

User authorized a scoped installed-boot PR with reordered-disk persistence and
recovery evidence. Integration branch `device/apple-silicon/installed-canonical-paths` in
`SrvrOS-installation` combines merged main `8f47f196` with exact filesystem PR313
`06d5a416` by local merge, retaining PR252 and SrvrPorts `0f51ba9`. The dependency
PR remains separately under review. Installation owns the fixture/harness and
`docs/disk-installation.md`; no competing namespace or profile implementation.
Latest profile contracts: PR309 `fa9717ad`, desktop PR314 `814aee20`; preserve
the existing home binding without activating that independent work.

Preserve primary QEMU PIDs 61610, 6233 and 85869. Only disposable task VMs run
here, one build/harness at a time; no physical media, reboot or Actions.

Clean `3e479119` with filesystem dependency `06d5a416` and merged profile
foundation main `9d642c75` passes the matched build and all 11 canonical installed
VM cases. Target and independent `/work` swap AHCI positions; canonical/raw
identity and persistence pass, Text reopens through `/home`, and nine recovery
cases retain both disk hashes before any alias/init startup. Protected regions
and both filesystems' allocation checks pass. Focused host/process checks and
133 filesystem/namespace sanitizer cases pass. The earlier `b8da407c` run was
superseded when dependency review fixes arrived, not accepted as final evidence.
Retained exact artifacts and byte-verified evidence:
`.local/installation-evidence/canonical-e5t4y5zz`. Task VMs are stopped; original
review VMs remain live. Delivery is a scoped draft PR, with dependency integration
and any later merge separate from this user's proof/publication request.
The delivery branch `device/apple-silicon/canonical-install-proof` contains only
the installation harness/evidence changes and remains dependent on open PR313;
the exact combined source stays available on the published integration branch.

## Installation identity milestone — November 3, 2026

The isolated `SrvrOS-installation` clone, branch
`device/apple-silicon/installed-root-identity`, builds on merged PR311
`3db1a1d3`. Scope: opt-in GPT identity/format/role selection, halted no-write
recovery, image manifests and a disposable two-disk proof. Shared block/exFAT
admission changes require filesystem-owner review; PR308 `88ea5524` owns
generic namespace attachment and PR309 `fa9717ad` owns portable profiles.
Neither profile activation nor physical installation is included. Main's boot
selection is independent of PR301's display hooks and PR252's lifetime work.

Primary review QEMU PIDs 61610, 6233 and 85869 remain running and untouched.
Only this clone's own short-lived test VMs may be stopped. One build/harness
runs at a time here. Acceptance and exact evidence are recorded in
[disk installation](../disk-installation.md); this is emulated x86_64 evidence,
not native ARM64 or physical boot acceptance.

Completed at clean source `9989878c`: matched full build, selector sanitizer,
21 image/provenance tests, real clean-mount zero-write checks, storage and exFAT
regressions, and all 11 two-disk VM cases. Same GUID selects `ahci0p2` then
`ahci1p2`, with Text/preferences restored and the decoy unchanged. Nine halted
recovery cases preserve both whole-disk hashes. Evidence and exact artifacts are
byte-verified under `.local/installation-evidence/proof-p0_hk8ic`. OVMF can repair
a bad primary GPT from a valid backup before kernel entry; the invalid-map case
damages both copies, and the earlier repair observation is retained separately.
All task-owned test VMs are stopped; the three original review VMs remain live.
The initial scoped PR was draft pending review. User subsequently authorized
review/merge of PR312: current PR308/PR313/PR309 contracts are compatible with the
bounded selector; retained evidence hashes and fresh focused host checks pass.
No implementation change or new VM run was needed. See the integration review
and next canonical-path installed-boot checkpoint in the installation document;
PR313's PR252/SrvrPorts dependencies remain separate integration work.

## Earlier host-tool milestone

Updated: 2026-10-25. This is a development host running an emulated x86_64
guest, not a native SrvrOS hardware target. Observed host model: MacBookPro18,2.

## Active scope

Branch `device/apple-silicon/macos-build-docs`, based on freshly fetched
`origin/main` at `eda8bfbc`. Move the working workspace macOS helpers into
`tools/macos/`, make installation and VM state paths portable, and audit the
current documentation against implementation and named acceptance records.
Touched areas: host tool bootstrap/checks, macOS VM tooling, current guides and
documentation audit notes. No kernel, driver, firmware or application behavior
changes are planned. The only open PR at scope inspection was Pro11,2 PR19,
which retains USB Wi-Fi ownership and does not overlap this host-tool work.

## Initial evidence

At source `46f6212f`, the complete ordinary image built with native ARM64 Zig
0.15.2, GNU Make 4.4.1, GNU tar and xorriso. QEMU 11.1.2 TCG ran one x86_64 CPU,
1 GiB RAM, Q35, AHCI, USB input, e1000 and HDA/CoreAudio at 1440×900. The desktop
ready marker appeared 6.61 seconds after launch. Rendering and injected typing
were observed; the user subsequently reported opening, running and testing it
successfully. That report is qualitative and does not establish a performance,
filesystem durability or audio-endurance bound. The automated Save As check was
not completed; it is not a save/readback pass.

This host has no native SrvrOS installation, physical USB acceptance or recovery
payload. No reboot is needed for this scope. Prior guest disks and evidence must
be retained during migration and excluded from Git; required VM state must
survive `make distclean`. Local logs identify their original source and paths.

## Completed host validation

The repo now owns the build/VM helpers and the [reproduction guide](../macos-development.md).
Previous workspace entry points forward to them. Existing VM disks moved to
`.local/macos-vm/` with before/after SHA-256 equality; historical manifests were
preserved. This state survives `distclean` and is ignored by Git.

Validation on baseline `eda8bfbc` with local host/docs changes:

- Fresh checksum-pinned ARM64 Zig bootstrap into an isolated test directory: pass.
- `sh tools/macos/build.sh check-host`: pass.
- `sh tools/macos/build.sh -j2 all`: pass; matched manifest written.
- `python3 tools/test_macos_host.py -v`: five tests pass, including provenance,
  disk preservation/failure, PID refusal and simulated-build refusal.
- `sh tools/macos/build.sh check-docs` and `git diff --check`: pass.
- Separate headless Q35/TCG VM with a long, spaced state path: console at 4.88 s,
  desktop/first frame at 5.13 s, QMP running, 1440×900 Text/desktop screenshot
  visually inspected. That disposable VM was stopped via its own QMP socket.

Local bootstrap/build logs, VM manifest and screenshot are under
`build/review/macos-host/` and `build/macos-build.log`. The session manifest
contains artifact hashes; runtime source and later documentation changes are
not conflated with another machine's native acceptance. The prior interactive
VM was already stopped before migration. No VM is intentionally left running
by this validation, and no native boot/install was performed.

## Audit checkpoint and next scope

The [first-pass audit](../code-docs-audit-2026-10-25.md) records current-guide
corrections and source references. Unresolved work includes condition-variable
clock attributes, Air6,1 native lifecycle latency, Node source-history recovery,
macOS test-suite portability and deeper subsystem review. The Linux host/core,
full desktop/VM suites, physical save durability, UEFI boot and audio endurance
were not accepted by this Mac build/boot check. Keep those gates separate.

## Continued audit scope — 2026-10-25 evening

PR175 publishes the first pass. The continued audit consumes `origin/main`
`aa7b7392` (PR173 adds three failed/incomplete Air6,1 timing attempts; no runtime
change). PR174 owns process startup/worker retirement under disk contention;
PR172 owns shared desktop application dispatch; PR19 retains Wi-Fi diagnostics.
This pass audits libc synchronization/stack contracts, creates bounded host
reproducers, and corrects current documentation. It does not implement changes
in those active runtime scopes or claim new native acceptance.

The continued pass confirms three defect categories in the
[synchronization audit](../synchronization-audit-2026-10-25.md): supplied-stack
bounds (two cases), selected condition clocks and semaphore count overflow.
`tools/audit_sync_contracts.py` compiles real library sources with prefixed
symbols and modeled OS services; no threads or VM are started. Default mode
exits 1 for the known defects; `--expect-known-defects` exits 0 for all four
observations. Separate JSON receipts under `build/review/sync-audit/default`
and `build/review/sync-audit/known` retain source/header hashes and output.
The exact-size stack and ordinary semaphore operations are positive controls.
This is source-level host evidence, not a full thread/concurrency suite. Current
guides exclude the affected contracts and distinguish libc from libuv semaphore
coverage. Documentation links and whitespace validation pass. Runtime corrections
remain follow-up work; no kernel/library implementation was changed.

## Synchronization corrections — active scope

The user authorized fixes for the three confirmed findings and continued audit.
Base is `a90ac149` with `origin/main` still at `aa7b7392`; inspected PR172/174/19
retain desktop dispatch, process admission and Wi-Fi ownership respectively.
This block owns libc supplied-stack bounds, condition clock retention/deadlines,
semaphore count bounds, focused host and guest regressions, and current-guide/PR
updates. Rebuild matched userspace after the condition-variable layout change.
No native hardware trial or expansion of those independent PR scopes is planned.

The three fixes are implemented. The positive host suite passes; all three
isolated reintroduced-defect controls fail as intended. Matched `all` rebuild,
targeted live guest synchronization cases, the complete thread suite and complete
libuv consumer suite pass. Logs and hashes are retained under
`build/review/sync-fixes/`; no physical boot occurred. `pthread_cond_t` is now
8 bytes and all consumers were rebuilt. Supplied stacks preserve exact bounds;
condition clocks/deadlines are honored; semaphore counts use an atomic checked
maximum. Process-sharing/timed semaphore support is not added.

Continued guest audit confirms a separate `pthread_getattr_np(self)` metadata
failure: a 64 KiB supplied stack is reported as a guessed 2 MiB region. The
explicit `stack-inspection-audit` mode returns a failure receipt and is excluded
from the passing `all` suite. See the synchronization report for exact output,
next correction scope and remaining publication/lifetime questions. No claim of
fixing that fourth finding accompanies the three completed corrections.

## Self-stack inspection correction — active scope

The user authorized the fourth confirmed fix, regressions, documentation/PR
updates and continued audit. This block consumes main `1eb60b8f` (merged
PR174/176 scheduler retirement work) into this branch. PR172/19 retain shared
desktop dispatch and Wi-Fi scope. Work is bounded to libc thread metadata,
focused host/guest inspection tests and current documentation. Worker metadata
must exist before the user callback, including when the child runs before
`pthread_create` returns. Initial-process stack reporting retains the kernel's
two fixed layouts; unknown raw-thread stacks must not receive guessed bounds.
Next checkpoint is a matched build, sequential guest thread/libuv checks and a
bounded audit of adjacent thread lifecycle contracts. No physical boot is armed.

The self-stack correction is implemented with private TLS start metadata and
atomic detach-state reads/updates. Host early-child regressions pass; removing
metadata installation in an isolated negative control produces exit 1. Matched
`all` build, targeted inspection, final complete thread suite and full libuv
consumer suite pass on this ARM64 host's x86_64 QEMU. The merged timing parser's
three Python tests also pass. Documentation validation checks 634 local links
with zero errors; whitespace checks pass. The complete Linux/core suite was not
run, and no native acceptance is added. Evidence, exact build manifest and source/
log hashes are under `build/review/stack-inspection/`. Disposable guests exited.

Continued audit's deterministic host model finds early self-detach returning
`EINVAL` before the parent publishes its record. That separate explicit audit
exits 1 and remains outside the passing regression gate; no live race frequency
is inferred. Next scope is record publication/lifecycle ownership, including
reaping. Current status also reconciles PR176's failed Air6,1 native trial; worker
pipe admission is still only a candidate explanation. This block is complete;
no VM or physical boot is left running/armed.

## Early self-detach correction — active scope

The user authorized the publication-order fix, regressions, docs/PR updates and
continued audit. Base is `d9b1e710`, consuming main `aa931093` (merged PR172 shared
Text/Preview runtime). PR19 retains Wi-Fi diagnostics; no overlapping libc edits
were found. This block owns libc pthread record publication and cleanup ownership,
focused host/guest lifecycle tests and documentation. Install the record before
callbacks, retain creator ownership until create returns, and serialize join/reap
claims without holding the table lock across kernel waits or memory teardown.
Next checkpoint is deterministic early-child/parent-resume coverage, matched
build and sequential thread/libuv guest suites. No native trial is armed.

The early-detach fix is complete. Child publication precedes callbacks; creator
reservations prevent early cleanup, and exclusive join/reap claims serialize
teardown without blocking under the table lock. Self-join returns `EDEADLK`.
Failed queries/joins retain ownership for retry. No public ABI change is added.

Matched `all`, positive host regressions (40 forced early detached lifetimes plus
ordinary join failure/interruption retry), ASan/UBSan, targeted guest self-detach
(96 lifetimes/three concurrent creators), full thread suite and full libuv suite
pass. The newly merged desktop-runtime host target passes on this Mac as well.
Four isolated lifecycle negative controls each fail with exit 1. Documentation
checks 639 local links with zero errors and whitespace checks pass. Host native
pthread execution forces ordering; it does not replace guest kernel validation.
Raw logs, manifests and source hashes remain under `build/review/self-detach/`.
All disposable VMs stopped; no native boot was performed or armed.

Continued audit confirms nonportable thread-name APIs are stubs: setting
`audit-worker` succeeds but reading returns `srvros-thread`. A separate explicit
host audit exits 1; current guides exclude real naming. Source review also
corrected the fork limit to include exited-but-unreaped workers. The next
bounded work can address naming storage/error semantics; abnormal once-initializer
exit remains an unconfirmed audit area. Detached cleanup is still lazy and raw
kernel lifecycle operations must not be mixed with libc-owned workers.

## Thread-name correction — active scope

The user authorized name storage/error semantics, regression tests, docs/PR
updates and continued audit. Base is `b095d9b4`, consuming main `fa5a6cc1`'s
Air7,2 shared-runtime acceptance documentation; runtime remains `aa931093`.
PR19 retains Wi-Fi scope. This block owns libc pthread names, focused host/guest
regressions and current docs. Use protected record storage plus an initial-thread
name, bounded 15-byte payloads, explicit range errors and lifecycle-aware lookup.
This does not add kernel scheduler/UI naming. Next checkpoint is deterministic
pre-parent worker naming, concurrent guest round trips, matched build and the
thread/libuv suites. No physical boot is armed.

The thread-name fix is complete: independent protected initial-thread/worker
storage, 15-byte maximum plus NUL, explicit range errors without partial writes,
errno preservation and cleanup-aware lookup. Default names reset with each record;
exited-but-unreaped workers retain their names. Kernel task labels are unchanged.

Matched build, default host regressions, ASan/UBSan and targeted name VM tests
pass. Three isolated negative controls each fail with exit 1. Host tests force
naming before parent completion and across 40 worker lifetimes; the guest covers
24 alternating joinable/detached lifetimes and 600 concurrent naming operations.
The final complete thread and libuv suites pass sequentially. Documentation
checks 641 local links with zero errors; whitespace checks pass. Exact manifests,
source/log hashes and receipts are under `build/review/thread-names/`. No full
Linux/core or physical acceptance is claimed; disposable VMs have stopped.

Continued audit confirms initial-thread `pthread_exit` kills a live worker:
`main-exit-audit` logs the initial exit, then process status 0 without the worker
survival/completion markers; harness exit 3. This separate failed audit is
excluded from `all`. The next correction needs kernel initial-thread/process
lifetime and last-thread retirement ownership. Once-initializer abnormal exit
remains unconfirmed. Current guides also consume Air7,2's new shared-runtime
acceptance without extending its scope to native playback or all UI edge cases.
No VM or physical boot is left running/armed.

## Initial-thread exit correction — active scope

The user authorized the initial-thread exit fix, regressions, docs/PR updates
and continued audit. Base is `2ba7edce`; fetched main remains `fa5a6cc1`.
PR19's current Wi-Fi branch is `58f68fe4`, with no overlapping pthread scope.
This block owns kernel initial-thread retirement, the libc last-thread cleanup
handoff, focused host/guest tests and current documentation. Retain the initial
kernel continuation and process resources while workers live; preserve explicit
process exit/fatal signals and run normal libc cleanup after the last thread.
Next checkpoint is matched-image subprocess regression coverage and sequential
full thread/libuv suites. No native boot is armed.


The initial-thread exit correction is complete. The retained kernel continuation
waits for active workers, then returns only to libc's `exit(0)` cleanup path.
Initial-thread pointer values do not become process status; explicit process
exit and fatal signals retain their behavior. Dead initial-thread signal targets
cannot terminate survivors. This syscall handoff requires matched kernel/libc.

Matched build, host synchronization regressions, ASan/UBSan, targeted 30-lifetime
initial-exit guest coverage, final full thread suite and final full libuv suite
pass. Kernel premature-teardown and libc cleanup-skipping negative controls
fail with exit 3 and 1 respectively. The corrected kernel was restored and
rebuilt before final suites. Documentation checks 641 local links with zero
errors; whitespace checks pass. Logs, source hashes and manifests are retained
in `build/review/initial-exit/`. No full Linux/core or native acceptance is claimed.

Continued guest audit confirms that joining the initial thread returns `EINVAL`
(22), with no return value, then the audit exits status 1 (harness exit 3).
`main-join-audit` is excluded from `all`; initial-thread join/detach remains
explicitly unsupported. The next bounded work is initial-thread joinability and
return-value/cleanup ownership. Once-initializer abnormal exit remains
unconfirmed. All disposable VMs have stopped; no native boot is armed.

## Initial-thread join correction — active scope

The user authorized initial-thread join, regression tests, docs/PR updates and
continued audit. Base is `b75fc79a`; fetched main remains `fa5a6cc1`, and PR19
remains at `58f68fe4` with Wi-Fi scope. This block owns initial-thread lifecycle
records in libc/kernel, retained return values, join/detach claims, wakeups and
focused tests. Preserve the initial kernel continuation and last-thread cleanup
even after its public pthread handle is collected. Next checkpoint is waiting
and late joins, detach/error ownership and matched full thread/libuv VM suites.
No physical trial is armed.


The initial-thread join correction is complete. A separate static libc record
uses exclusive claims and lazy detached collection. The kernel retains the
pointer return value and wakes waiting joiners; collecting the public handle
preserves the process-owned stack/TLS and last-thread cleanup continuation.
Self-inspection reports detach state, and names/signals reject collected handles.

Matched build, final host regressions and ASan/UBSan, targeted 24-lifetime
initial-join guest coverage, complete final thread suite and complete final
libuv suite pass. The libc initial-join refusal and kernel discarded-value
negative controls fail with exit 1 and 3; the fixed kernel was restored before
final suites. Documentation checks 641 local links with zero errors; whitespace
checks pass. Evidence is retained in `build/review/initial-join/`. No full
Linux/core, general SMP or native acceptance is claimed.

Continued source/host audit confirms that a valid negative absolute condition
deadline returns `EINVAL` (22) rather than `ETIMEDOUT` (110). The explicit
`--audit-negative-deadline` mode fails with exit 1 and is excluded from default
positive tests. Current guides state this edge case; the next bounded work is
absolute-deadline validation and timeout-path regressions. Once-initializer
abnormal exit remains unconfirmed. Disposable VMs stopped; no physical boot is
armed.

## Negative absolute condition deadline correction — active scope

The user authorized deadline validation, regression tests, docs/PR updates and
continued audit. Base is `cc955159`; fetched main remains `fa5a6cc1`. PR19 has
advanced to `b68df8cd` with bounded Wi-Fi diagnostics, without overlapping libc
scope. This block owns absolute condition-deadline validation and focused
host/guest tests. Preserve signed seconds, reject invalid nanoseconds, and route
expired deadlines through mutex release/reacquisition. Next checkpoint is
boundary/control cases, matched build and sequential thread/libuv VM suites.
No physical boot is armed.

The negative absolute condition deadline correction is complete. Signed seconds
reach the selected-clock comparison and normal mutex release/reacquisition path;
invalid nanoseconds remain rejected before unlocking. No layout/syscall change
is introduced.

Matched build, host regressions, ASan/UBSan, targeted guest coverage (15 expired
and six invalid deadlines), final full thread suite and final full libuv suite
pass. Two isolated host negative controls fail with exit 1: restored negative
seconds rejection and a timeout shortcut that skips the mutex transition.
Documentation checks 641 local links with zero errors; whitespace checks pass.
Evidence is retained in `build/review/absolute-deadlines/`. No full Linux/core,
general SMP or native acceptance is claimed.

Continued guest audit confirms that `clock_getres(clock, NULL)` incorrectly
returns `EINVAL` for realtime/monotonic clocks; CPU-clock probes and non-null
outputs succeed. The explicit `clock-resolution-audit` fails with guest status 1
and harness exit 3 and is excluded from `all`. Current guides document a real
output buffer as the workaround. Optional-output validation is the next bounded
correction. Once-initializer abnormal exit remains unconfirmed. All disposable
VMs have stopped; no physical boot is armed.

## Clock resolution optional output correction — active scope

The user authorized null-output clock resolution, regression tests, docs/PR
updates and continued audit. Base is `86498be3`; fetched main remains `fa5a6cc1`
and PR19 remains `b68df8cd` with separate Wi-Fi scope. This block owns libc
`clock_getres` validation and focused host/guest timing tests. Preserve unknown
clock errors, realtime/CPU source failures and existing resolution values. The
next checkpoint is modeled source/fallback tests, matched build and sequential
thread/libuv VM suites. No physical boot is armed.

The optional-output correction is complete. Realtime/monotonic resolution
queries accept null output while retaining unknown-clock and source errors;
CPU queries and resolution values are unchanged. No layout/syscall change.

Matched build, host timing/synchronization targets, final timing ASan/UBSan,
targeted clock-resolution guest group, complete thread suite and full libuv
suite pass. Three source-copy negative controls fail with exit 1 (original
rejection, unconditional null success, skipped realtime validation). Docs check
641 local links with zero errors; whitespace checks pass. Evidence, source
hashes and manifests are retained in `build/review/clock-resolution/`. No full
Linux/core, general SMP or native acceptance is claimed.

Continued source/host audit confirms a `times()` fallback defect: with the
high-resolution reference unavailable, 50 advancing modeled ticks produce a
zero elapsed return delta. Reference-enabled `times()` and fallback monotonic
`clock_gettime` controls pass. The explicit `--audit-times-fallback` fails with
exit 1 and is excluded from default positive checks. This configuration has
not been reproduced in the default VM or on native hardware. Current guides
state the monotonic-clock workaround. The next bounded correction is elapsed
source selection/fallback. Once-initializer abnormal exit remains unconfirmed.
Disposable VMs stopped; no physical boot is armed.

## times elapsed fallback correction — active scope

The user authorized `times()` fallback, regression tests, docs/PR updates and
continued audit. Base is `cb8985e6`; fetched main remains `fa5a6cc1` and PR19
remains `b68df8cd` with separate Wi-Fi scope. This block owns libc elapsed source
selection and focused host/guest timing tests. Preserve CPU accounting units,
usage errors and output ownership. Next checkpoint is reference/fallback and
boundary controls, matched build and sequential thread/libuv VM suites. No
physical boot is armed.

The `times()` elapsed fallback correction is complete. Valid reference readings
convert to 100 Hz ticks; unavailable reference time selects kernel ticks
directly. CPU accounting fields, optional output, error propagation and failure
output ownership are preserved. No layout/syscall or kernel change.

Matched build, host timing/synchronization targets, timing ASan/UBSan, targeted
`times` guest group, complete thread suite and full libuv suite pass. Three
source-copy negative controls fail with exit 1 (frozen return, wrong fallback
scaling, wrong CPU units). Docs check 641 local links with zero errors;
whitespace checks pass. Source/log hashes, manifests and receipts are retained
in `build/review/times-fallback/`. Guest targeted/full runs report the reference
source; absent-reference tests remain host-modeled. No full Linux/core, general
SMP, native or fallback-VM acceptance is claimed.

The bounded adjacent timing/accounting and timestamp-conversion review adds no
confirmed finding. Next audit scope is deterministic sleep interruption and
remainder behavior with unavailable clocks and boundary values. Abnormal
once-initializer exit remains unconfirmed; broader profile exclusions remain.
All disposable VMs stopped; no physical boot is armed.

## Sleep interruption and remainder audit — active scope

The user requested an audit, regression tests for confirmed issues, docs/PR
updates and continued review. Base is `820c1c3e`; fetched main remains `fa5a6cc1`
and PR19 remains `b68df8cd` with separate Wi-Fi scope. This block owns host/guest
sleep probes and documentation of observed contracts. Trace signal dispatch,
aliasing, remaining-time arithmetic, source fallback and boundary errors through
libc/kernel. Keep confirmed failing probes separate from positive default gates.
Next checkpoint is deterministic host cases and a matched guest reproduction for
any practical failure. No physical boot is armed.

The sleep audit confirms two pending remainder defects. P2: handler execution
is deducted from relative unslept time (24/24 modeled cases and six guest cases).
Guest signals arrived 25.553–32.760 ms into 500 ms requests; 600 ms handlers
left zero remainder. P3: extreme fallback tick scaling wraps (six modeled cases,
roughly 584,000 years; no VM/native occurrence). Libc/kernel runtime is unchanged.

Matched build, final host timing/synchronization tests, final timing ASan/UBSan
and complete positive thread suite pass, including six fast-handler remainder
controls. Explicit host handler/overflow audits fail with exit 1; the guest
handler audit returns status 1/harness exit 3. These are failure receipts and
are excluded from positive defaults. Docs check 641 local links with zero
errors; whitespace checks pass. Evidence is retained in `build/review/sleep-audit/`.
Prior libuv validation remains historical; no new full Linux/core, general SMP,
native or absent-reference VM acceptance is claimed.

Continued kernel wait/source and boundary review adds no third confirmed issue.
Next corrections are capturing suspension end before handlers, then splitting
fallback ticks before scaling. Once-initializer abnormal exit remains unconfirmed.
All disposable VMs stopped; no physical boot is armed.

## Sleep remainder corrections — active scope

The user authorized the signal-handler remainder fix and the P3 arithmetic fix
if bounded, regression tests, docs/PR updates and continued audit. Base is
`bd300e28`; fetched main remains `fa5a6cc1` and PR19 remains `b68df8cd` with
separate Wi-Fi scope. This block owns libc suspension-end capture and remainder
conversion plus focused timing tests. Preserve aliasing, pre-wait interruption,
error/errno and absolute-output semantics. The P3 fix is a small quotient/
remainder conversion in the same path. Next checkpoint is positive former
reproducers, boundary/reentrant controls and matched sequential guest suites.
No physical boot is armed.


Both sleep remainder corrections are complete. `nanosleep` captures unslept time
before post-wait handlers and retains the full request on pre-wait interruption;
a local snapshot survives nested sleeps and handler buffer changes. Tick fallback
splits seconds/fractions before scaling. Alias/error/absolute-output behavior
is preserved, with no layout/syscall or kernel change.


Validation of both corrections on ARM64 macOS/x86_64 QEMU TCG: matched build,
host timing/synchronization checks, timing ASan/UBSan, all 18 targeted sleep
remainder cases, the complete thread suite on retry and full libuv suite pass.
The targeted long/nested handlers retained 461818000–472246000 ns from interrupted
500 ms requests. Three isolated source-copy negative controls each exit 1:
restored old runtime, overflowing conversion and pre-wait handler subtraction.

The first full thread run failed before the sleep cases: an AHCI read command
reported the disk offline and the rename test returned EIO. A fresh disposable
VM using the same build passed the full suite. Both logs are retained; the
storage failure's cause is unresolved and a retry does not erase that failure.
Docs check 641 local links with zero errors; whitespace checks pass. Source/log
hashes, build manifest and test receipts are in `build/review/sleep-fixes/`.
No full Linux/core, general SMP, native or absent-reference VM acceptance is
claimed. All disposable VMs stopped; no physical boot is armed.

Continued bounded review covered wrapper rounding/errors, nested dispatch,
source/output ownership and initial futex wait/wake paths. No additional defect
was confirmed. Next scope is deterministic futex interruption/wake race coverage;
abnormal once-initializer exit remains unconfirmed. The observed AHCI failure
also remains an unresolved validation event, with both failure and retry receipts.

## Deterministic futex interruption and wake audit — active scope

User authorized deterministic race coverage, confirmed fixes, docs/PR updates and
continued review. Base `5503804e`; fetched main remains `fa5a6cc1`, and PR19's
`b68df8cd` retains separate Wi-Fi scope. Own the process futex wait/wake lifetime
and focused kernel/libc/guest regressions; inspect scheduler membership without
assuming general SMP acceptance. Next checkpoint is deterministic interruption,
pre-enqueue/re-wait queue reuse and wake ownership probes. No physical boot armed.


The bounded futex correction is complete. The deterministic fixture confirms
entry reuse could change the process/address binding while a syscall owned its
queue. Counted reservations now cover pre-enqueue and post-wake gaps, all return
paths and process-exit propagation. Final cleanup follows forced sibling
retirement. Wake lookup/count is IRQ-serialized as defensive hardening; the
current syscall gate already masks IRQs. No public layout/syscall change.

Full validation also confirmed a harness defect: child exit messages prematurely
ended the enclosing suite. The reader now waits for test completion/failure or
the monitor's top-level run receipt; five host regressions protect that behavior.


Final validation: matched build, host futex/synchronization/timing targets, five
smoke-reader tests, futex ASan/UBSan, targeted futex and main-join VM groups,
complete thread suite with the corrected harness and full libuv suite pass.
Three kernel source-copy controls abort at the intended assertions (old runtime,
restored wake gap and Boolean reservation); the old smoke reader fails its host
regressions. Docs check 641 local inline links with zero errors; whitespace
checks pass. Source/log hashes and build/test receipts are retained in
`build/review/futex-audit/`.

Retained unsuccessful runs: two full captures were truncated by the old harness;
a subsequent corrected-harness run encountered an AHCI read failure/disk offline
during fork, before the futex group. The fresh-VM retry passed. The storage
failure remains unresolved, consistent with the preceding sleep-fix checkpoint;
a retry is not evidence that it is fixed. Earlier test-development build and
signal-poll expectation errors are retained locally with the final passing runs.
No full Linux/core, general SMP or physical-hardware acceptance is claimed.
All disposable VMs stopped; no physical boot is armed.

Continued review traced syscall entry, condition recomputation, scheduler queue
removal and process-exit ownership without another confirmed runtime finding.
Next scope is raw futex timeout overflow and mapped-address lifetime. Abnormal
once-initializer exit and broader exclusions remain open; the AHCI fault is still
an unresolved validation event.

## Futex deadline and mapped-address audit — active scope

User authorized overflow/lifetime checks, confirmed fixes, tests and docs/PR
updates. Base `cca88cc0`; fetched main remains `fa5a6cc1`. PR19 advanced to
`44f41e72` with separate channel1 Wi-Fi candidate scope. Own futex deadline
arithmetic and safe word access/invalidation across mapping changes, plus focused
host/guest tests. Next checkpoint is boundary and removal/reprotection/remap
reproductions. Keep the current CPU0 IRQ model explicit; no physical boot armed.


Completed scope: reject overflowing relative futex deadlines before reservation;
validate/load words with CPU0 IRQ exclusion; invalidate and wake old bindings on
page removal or successful user-access revocation. Old calls fault even after
address replacement/restoration; readable or failed protection changes preserve
waits. No public layout/syscall-number change. Host regressions cover boundary
arithmetic and exact mutation interleavings; guest tests cover 20 mapping lifetimes.


Final validation for the deadline/lifetime correction: matched kernel/userspace
build; host futex, synchronization and timing contracts; five smoke-reader tests;
futex ASan/UBSan; targeted futex-lifetime guest; complete thread suite; and full
libuv consumer suite all pass. The full thread suite passed on its first run,
without recurrence of the historical AHCI failure. Both pre-fix probes fail and
all five source-copy controls compile then abort at their intended assertions.
Docs check 641 local inline links with zero errors; whitespace checks pass.
Build/test receipts and source/log hashes remain in `build/review/futex-lifetime/`.
No full Linux/core, general SMP or physical-hardware acceptance is claimed.
All disposable guests stopped; no physical boot is armed.

Continued review covered page removal/protection callers, mapping refresh and
rollback, MAP_FIXED refusal of live-region replacement, libc storage assumptions
and exec's refusal while worker records exist. No further confirmed defect.
Next checkpoint: futex table saturation/fairness and once-initializer exit.
The prior AHCI disk-offline event remains unresolved.


## Synchronization audit closeout — active scope

User authorizes completion of the documented synchronization audit, confirmed
fixes/regressions, docs/PR updates and merge of PR175 after validation. Base
`f5f6328f`; fetched main remains `fa5a6cc1`, Pro PR19 remains `44f41e72` with
separate Wi-Fi scope. Own futex saturation/fairness verification, once-initializer
exit recovery and a final pass over supported pthread/timing contracts and the
PR diff. Broader filesystem/network/native investigations remain separate from
this bounded audit. Next checkpoint: failing once-exit probe, saturation and
scheduler wake-policy evidence. No physical boot armed.


Completed closeout: fixed once-initializer exit with a private TLS frame chain,
reset/wake before destructors and nested/initial-thread coverage. Final review
also confirmed and fixed recursive mutex depth overflow and false semaphore
try-wait failure after a concurrent post. Capacity tests preserve existing futex
bindings across process pressure; scheduler tests characterize slot-order wakes
without promising FIFO or starvation freedom. No new public layout/syscall ABI.


Final closeout validation: matched build, host synchronization/futex/timing
contracts, five smoke-reader tests, synchronization/futex ASan+UBSan, x86_64
scheduler fixture under Rosetta, targeted once-exit guest, complete thread suite
and full libuv suite all pass. Five source-copy negative controls compile and
fail their intended assertions. Three pre-fix probes reproduce the new findings.
The complete thread suite passed first time; the historical AHCI disk-offline
failure did not recur and remains unresolved. Docs check 645 local inline links
with zero errors; whitespace checks pass. Source/log hashes, matched image hashes
and receipts remain under `build/review/sync-closeout/`.

Retained unsuccessful attempts: the first once guest used an incorrect subprocess
path (fixed to `/fat/bin/threadstress`); native ARM64 scheduler compilation rejected
existing x86 instructions, and an initial x86 command omitted the Limine include
path. The explicit x86_64/Rosetta fixture passes. None is recorded as a guest
runtime regression or full Mac test-core acceptance. All disposable VMs stopped.
No full Linux/core, general SMP or physical-hardware acceptance is claimed.

The bounded build/docs and synchronization/stack/timing audit is complete, with
nineteen corrected runtime findings and the smoke-reader correction. Broader
filesystem/network/native issues, Node recovery and Mac test-core portability
remain separate tracked work, as specified in the audit closeout matrix. PR175
is ready for the user-authorized merge after publishing this validated commit.
No physical boot or installation is armed; Actions remain disabled by policy.


## Historical AHCI disk-offline investigation — active scope

User authorizes reproductions, confirmed fixes, regression coverage, docs and a
new draft PR. Branch `device/apple-silicon/ahci-offline` starts at merged main
`f0cd6409`; PR19 at `44f41e72` retains separate Wi-Fi ownership. Review the two
retained READ DMA EXT failures during full thread runs, AHCI polling/deadlines,
service handoff and completion/error ownership. Use disposable x86_64 QEMU guests
and host driver models; do not change native gates or persistent VM disks.
Next checkpoint: classify the historical evidence and obtain a directed failing
reproduction before changing runtime behavior. No physical boot armed.


Two diagnostic-only full-thread runs passed without spontaneous offline. The
host driver model confirmed a stale completion/readiness decision at bounds and
carryover of the pre-submission service budget. The candidate rechecks phase
state once at bounds, preserves the final TFES check and resets the completion
phase's budget. Genuine failures keep the existing quarantine/pinned DMA policy;
limits and native gates are unchanged. New diagnostics record phase, reason,
sector, last elapsed sample, counters and port registers.

AHCI and block/cache host tests and AHCI ASan/UBSan pass under x86_64 Rosetta.
Four source-copy controls compile and fail the intended assertions. The
storage-service VM passes throttled I/O, USB input, cancellation, copy comparison,
fsck, three executable relaunch cycles and forced timeout/quarantine. Its genuine
pending write times out at 2,000,000 us with CI=1, IS=0, TFD=0x50 and SERR=0;
one failure is counted and later storage is refused. Historical READ DMA EXT
failures remain unattributed; these reproductions do not establish their cause.
Evidence is retained in `build/review/ahci-offline/`; no physical trial is armed.


Final candidate full-thread suite passes on its first run, with no spontaneous
AHCI failure. Documentation checks 648 local inline links with zero errors;
whitespace checks pass. Matched build, AHCI/block host checks, sanitizer and
storage-service receipts are saved with source/image/log hashes. The initial
diagnostic build rejected duplicate unused local declarations introduced while
adding diagnostics; those were removed before VM tests. That failed attempt is
retained alongside the passing build. All disposable VMs are stopped.


## AHCI repeat campaign — active scope (2026-10-26)

User authorizes repeated diagnostic VM tests and confirmed fixes on draft PR178.
Source is `8f7a9434`, based on `origin/main` `f0cd6409`; fetched remote refs and
open PRs show PR19 retains separate Wi-Fi work. Run six full-thread guests, two
complete storage-service guests (including deliberate timeout injection) and one
ten-cycle fsck/relaunch/comparison guest, sequentially on disposable disks.
Retain per-run logs and source/image hashes under `build/review/ahci-repeat/`.
Stop to classify any failure before changing code. If all runs stay clean, shelve
the historical incident as non-reproduced, preserve confirmed fixes and evidence,
and update investigation/status docs and draft PR178. No native trial is armed.

Repeat campaign complete: all nine fresh guests pass (six full-thread, two full
storage-service, one ten-cycle relaunch). No spontaneous offline event occurred.
Both deliberate write timeouts have completion/deadline receipts, pending CI=1,
IS=0, TFD=0x50, SERR=0 and exactly one failure each; subsequent sync is refused
and the shell remains responsive. All guests stopped and template hashes remain
unchanged. No new runtime finding or additional regression case was confirmed.

Active historical investigation is shelved as non-reproduced at the user's
direction, with cause still unknown. Preserve the existing corrections/tests,
original failed runs and the new per-run evidence under `build/review/ahci-repeat/`.
Update draft PR178 with this documentation-only checkpoint; no merge requested.
Next step is other project work unless new diagnostics justify reopening AHCI.
No physical trial is armed; Actions remain disabled.


## Eventfd/epoll audit — active scope (2026-10-26)

PR178 merged as `8bd43adc`; the clean checkout fast-forwarded to that baseline.
Branch `device/apple-silicon/eventfd-epoll-audit` takes the deferred experimental
descriptor-adapter review. PR19 retains independent Wi-Fi ownership. Scope is
`posix_node_compat.c`, libc descriptor close integration, focused host probes and
current-profile documentation: first establish lifecycle, wait and counter-bound
behavior with deterministic executable evidence. This is an audit checkpoint,
not acceptance of the full Linux API or Node port. Preserve native and Node
recovery work as separate follow-ups. No physical trial or Actions run is armed.

Audit checkpoint: three unfixed finding groups are confirmed by seven directed
host probes (all exit 1 at the intended assertion): epoll lifetime/reuse, immediate
wait timeouts and eventfd counter bounds. Real adapter code and public close are
compiled with modeled native services. Positive controls and ASan/UBSan pass;
no runtime changed and no new guest acceptance is claimed. Current profile/status
and the dedicated audit report now state these concrete limitations. Next bounded
correction is epoll ownership across close, duplication and descriptor reuse.
Evidence is in `build/review/event-adapters{,-audit,-sanitized}/`. No VM is running
from this work, no physical boot is armed, and Actions remain disabled.

Validation: `sh tools/macos/build.sh test-event-adapters` passes; sanitized
controls pass without diagnostics; explicit `--audit all` exits 1 with seven
intended failed contract assertions. Documentation checks 653 local inline links
with zero errors, and whitespace checks pass. Publish this audit-only checkpoint
in a new draft PR; it does not contain runtime corrections.


## Epoll lifetime correction — active scope (2026-10-26)

User authorizes close/duplication/reuse fixes, regression tests, docs and draft
PR179 update, then continued audit. Baseline is `526b6353` on merged main
`8bd43adc`; fetched PR179 matches and PR19 retains separate Wi-Fi ownership.
Scope: libc event adapter and close/dup/F_DUPFD integration, identity/alias
tracking and wait snapshots, host and matched-guest regressions. No new public
syscall ABI is planned. Preserve the separate unfixed wait/counter findings.
Next checkpoint: positive lifetime tests including duplicate-before-registration,
replacement, failure rollback and concurrent wait/control interleavings.

Lifetime correction implemented: protected libc identities cover native dup,
dup2, dup3 and F_DUPFD*, final-alias retirement, close-error cleanup and number
reuse. Wait snapshots validate instance/watch/descriptor identity after polling.
The original three lifetime probes and four broader lifetime modes pass with
ordinary controls and ASan/UBSan. Targeted and full-thread guests pass, including
concurrent lifetimes and post-cleanup fork. Four source-copy negative controls
compile and fail the intended assertions. Continued audit adds a fifth remaining
wait/counter failure: an eventfd post during the modeled sleep is missed.
No kernel/syscall ABI or native gate change; raw descriptor mutations, rights
transfer and general Linux epoll semantics are outside this bounded acceptance.


Final revision validation: matched build, eight positive host modes and their
ASan/UBSan runs, complete thread guest (including epoll lifetime), libuv guest
and five smoke-reader tests all pass. Four negative controls compile and fail
the intended assertions. The five explicit remaining wait/counter probes fail
as documented. Documentation checks 653 local inline links with zero errors;
whitespace checks pass. Source/build/log hashes and all directed receipts are
retained under `build/review/epoll-lifetime/`. All disposable guests stopped.
No physical trial is armed and Actions remain disabled. Draft PR179 now carries
the lifetime correction; the next bounded item is wait/notification handling.

## Epoll wait correction — active scope (2026-10-26)

User authorized proceeding with the wait/notification findings. Baseline is
`b51143cb`; fetched main remains `8bd43adc`, PR179 is draft at this branch head,
and PR19 retains separate Wi-Fi ownership. This block owns the libc epoll wait
loop, monotonic timeout accounting, rechecking synthetic readiness and control
changes, focused host/guest regressions and current docs/PR updates. Preserve
identity/revision validation and keep signal delivery outside the lifecycle lock.
Use bounded native poll intervals for synthetic state, since it has no kernel
notification source; document this latency/efficiency limitation. Counter bounds,
full Linux epoll semantics and native acceptance remain separate. Next checkpoint
is deterministic wait/deadline/interruption coverage, then a matched build and
sequential guest thread/libuv checks. No physical trial or Actions run is armed.


Final wait validation: matched `all` build, sixteen positive host modes and
ASan/UBSan, targeted epoll-wait guest, complete thread guest, full libuv consumer
guest and five smoke-reader tests pass. Five compiled negative controls restore
zero-timeout sleeping, ready-event delay, premature infinite-wait return, missing
deadline clamping or stale counter readiness; each fails its intended assertion.
Three explicit counter probes fail as documented, including the new full-counter
writable case. Local manifests, source/log hashes and receipts are retained under
`build/review/epoll-wait/`. All disposable VMs stopped. No kernel/syscall ABI,
physical acceptance or Actions setting changed. PR179 remains draft; next bounded
correction is eventfd counter bounds and matching writable readiness.

## Eventfd counter correction — active scope (2026-10-26)

User authorized proceeding with counter bounds and writable readiness. Base is
`1f83d29f`; fetched main remains `8bd43adc`, PR179 is draft at this branch head,
and PR19 retains separate Wi-Fi ownership. Scope: checked eventfd addition,
reserved-value rejection and matching EPOLLOUT capacity, host boundary/error
regressions, concurrent public-API guest coverage and current docs/PR updates.
Keep the existing lifecycle mutex and wait behavior. Blocking I/O, semaphore
mode and flag semantics remain separate audit areas; no new kernel ABI or native
acceptance is planned. Next checkpoint is preservation/readiness boundary tests,
then matched build and sequential thread/libuv VMs. Actions remain disabled.


Final counter validation: matched `all` build, twenty-one positive host modes
and ASan/UBSan, targeted eventfd-counter VM, complete thread suite and full libuv
consumer VM pass. Four compiled negative controls break reserved-value rejection,
capacity enforcement, writable readiness or failed-write preservation; all fail
their intended assertions. Five smoke-reader tests pass. Documentation checks
655 local links with zero errors; whitespace checks pass. Baseline three-counter
failures and two newly confirmed semaphore/flag failures are preserved separately.
Local source/build/log hashes and receipts are under `build/review/eventfd-counter/`.
All disposable guests stopped; no physical trial, ABI or Actions setting changed.
PR179 remains draft. Next bounded scope is eventfd semaphore mode and creation
flag validation; blocking I/O and broader Linux adapter semantics remain separate.

## Eventfd semaphore/flags correction — active scope (2026-10-26)

User authorized proceeding with semaphore reads and creation-flag validation.
Base is `e37213bf`; fetched main remains `8bd43adc`, PR179 matches and stays draft,
and PR19 retains Wi-Fi ownership. Scope: private eventfd mode storage, one-token
reads under the existing mutex, validation before slot allocation, host tests for
flag combinations/lifetime/readiness and concurrent guest consumption. Update
current guides and PR179, then continue the bounded adapter audit. Blocking I/O
and kernel notification remain separate; no new ABI or physical acceptance.
Next checkpoint is host regressions and matched sequential thread/libuv VMs.
Actions remain disabled and historical failed evidence must be retained.


Final mode/flag validation: matched `all` build, twenty-five positive host modes
and ASan/UBSan, targeted eventfd-modes VM, complete thread suite and full libuv
consumer VM pass. Four compiled negative controls break flag rejection, mode
storage, one-token subtraction or fcntl mode independence; each fails its intended
assertion. Five smoke-reader tests pass. Documentation checks 655 local links with
zero errors; whitespace checks pass. The baseline's two semaphore/flag failures
and the two new fairness/hangup failures are retained separately, under
`build/review/eventfd-modes/`, with source/build/log hashes. All disposable guests
stopped. PR179 remains draft; next bounded scope is epoll ready-set rotation and
zero-interest native error/hangup reporting. Blocking I/O, kernel notification,
physical acceptance and Actions settings remain unchanged.

## Epoll rotation/hangup correction — active scope (2026-10-26)

User authorized proceeding with ready-set fairness and zero-interest hangups.
Base is `87c48440`; fetched main remains `8bd43adc`, draft PR179 matches, and PR19
retains separate Wi-Fi scope. Own libc epoll delivery rotation and unconditional
native HUP/ERR observation, host stable-set/alias/control regressions and matched
guest coverage. Keep lifetime/revision validation and monotonic wait deadlines.
Use a per-instance cursor shared by aliases, advance only on delivered events,
and select against its current value under the lifecycle mutex. Snapshot all
watches so native/synthetic ordering cannot bias delivery. No new ABI, hardware
trial or Actions run. Next checkpoint: deterministic regressions, then matched
build and sequential thread/libuv VMs; continue auditing adjacent adapter modes.


Final rotation/hangup validation: matched `all` build, twenty-nine positive host
modes and ASan/UBSan, targeted epoll-rotation VM, complete thread suite and full
libuv consumer VM pass. Four compiled negative controls break cursor advancement,
full snapshot scanning, empty-mask polling or current-cursor selection; each
fails its intended assertion. Five smoke-reader tests pass. Documentation checks
655 local links with zero errors; whitespace checks pass. Baseline failures,
initial fixture corrections and two new one-shot/priority failures are retained
under `build/review/epoll-rotation/` with source/build/log hashes. All disposable
VMs stopped. PR179 remains draft. Next bounded scope is one-shot disabling/rearm
and native priority-bit conversion; broader event modes, signal masks and blocking
eventfd I/O remain separate. No physical acceptance or Actions setting changed.

## Epoll one-shot/priority correction — active scope (2026-10-26)

User authorized proceeding with one-shot disabling/rearming and priority mapping.
Base is `9a0f51a9`; fetched main remains `8bd43adc`, draft PR179 matches, and PR19
retains separate Wi-Fi scope. Own private per-registration armed state, delivery
serialization with overlapping waits, MOD rearming/revision checks, and both
EPOLLPRI/POLLPRI conversions. Add deterministic host and matched guest regressions,
update current docs/PR179, then continue the adapter audit. Preserve rotation,
timeouts and descriptor identities. Priority mapping tests model a native source;
no unsupported device/urgent-data capability is implied. Edge delivery, signal
masks and blocking eventfd I/O remain separate. No ABI/hardware/Actions changes.


Final one-shot/priority validation: matched `all` build, thirty-three positive
host modes and ASan/UBSan, targeted epoll-oneshot VM, complete thread suite and
full libuv consumer VM pass. Six compiled negative controls break disarming,
MOD rearming, disabled snapshot/delivery checks or either priority conversion;
each fails its intended assertion. Five smoke-reader tests pass. Documentation
checks 655 local links with zero errors; whitespace checks pass. Baseline failures
and the new EPOLLET failure remain separate under `build/review/epoll-oneshot/`,
with source/build/log hashes. All disposable VMs stopped. PR179 remains draft.
Next bounded scope is an honest edge-mode contract; blocking eventfd I/O, signal
masks, kernel notifications and native priority-source support remain separate.
No public ABI, physical acceptance or Actions setting changed.

## Epoll edge-mode contract — active scope (2026-10-26)

User authorized fixing the confirmed EPOLLET defect, regressions, docs/PR179 and
continued audit with a coverage inventory. Base `aba0999a`; fetched main remains
`8bd43adc`, draft PR179 matches and PR19 retains separate Wi-Fi ownership. Reject
EPOLLET on ADD/MOD with EOPNOTSUPP before mutating identity/watch state; preserve
level and one-shot behavior, including failed MOD on a disabled watch. Own only
the adapter, host/guest regressions and current audit documentation. Validate
sequentially with host/sanitizers, matched build and disposable thread/libuv VMs.
Actual edge notifications, signal-mask waits and blocking eventfd remain separate.
No ABI, hardware acceptance or Actions changes.

Final edge-contract validation: all 34 host modes pass normally and with
ASan/UBSan. Four compiled negative controls fail the intended refusal or
state-preservation assertions. Matched `all` build, targeted epoll-edge VM,
complete thread suite and full libuv consumer VM pass sequentially. Five
smoke-reader tests pass; docs check 664 local links with zero errors and
whitespace checks pass. Baseline failure, source/build hashes and logs are
retained under `build/review/epoll-edge/`. All disposable guests stopped.
The current audit inventory separates completed bounded work from the event
adapter queue and broader OS reviews. Next scope is epoll_pwait mask semantics;
edge delivery remains explicitly unsupported. PR179 stays draft; no physical
acceptance, public ABI or Actions setting changed.

## Event-adapter completion and merge — active scope (2026-10-26)

User authorizes completing the bounded event-adapter audit and merging PR179.
Base `c98dcded`; fetched main remains `8bd43adc`. PR179 is mergeable with no
required checks reported; Actions remain disabled. PR19 retains separate Wi-Fi
ownership and is not part of this merge. Use the WNP development completion
criteria in the existing audit inventory. Required: correct epoll_pwait masks,
blocking eventfd and native poll integration; check remaining event/control
contracts and ownership boundaries, rejecting unsupported modes explicitly.
Own libc event/poll glue, regression fixtures/guests and current docs. Preserve
public syscall ABI and device gates. Sequential host/sanitizer, matched build,
thread/libuv VM gates and final PR review precede merge. Actual edge notifications,
cross-process adapter sharing and full Linux parity are outside this target.

Closeout ownership review also covers process/rights glue: refuse adapter-handle
SCM_RIGHTS export and exec/spawn inheritance of non-CLOEXEC adapters, rather than
allowing a kernel placeholder with lost libc state. Pseudo-socket epoll registration
is explicitly refused until its connect/listener transitions share lifecycle
serialization; native socketpair readiness remains covered. Raw syscalls and
native watched descriptors transferred before/after registration remain outside
the process-local ownership contract. No general transfer-tracking ABI is added.

## Closeout validation and delivery

The bounded process-local event-adapter audit is complete. All 46 host modes pass
normally and under ASan/UBSan. Ten compiled negative controls fail their intended
mask entry/restoration, blocking retry/generation, signal dispatch/restart, poll
identity/immediacy, normal-event-bit or export-guard assertions. Native poll/select
host regressions and five smoke-reader tests pass. The matched x86_64 build,
corrected targeted event-adapter-final guest, complete thread suite (all eight
event-adapter groups) and full libuv consumer suite pass sequentially. Docs check
664 local links with zero errors; whitespace checks pass. No unresolved confirmed
defect remains within this selected contract. Failed diagnostic runs remain
separate evidence, not passes.

Source/build/log hashes and the validation receipt are retained under
`build/review/event-adapter-closeout/`. All disposable guests stopped. Delivery is
[PR179](https://github.com/PaulMDemers/SrvrOS/pull/179), whose GitHub record is the
source of the final merge state/SHA. The user authorized merge after these gates;
PR19 remains separate Wi-Fi work. No kernel/syscall ABI, native-hardware acceptance
or Actions setting changed. Broader filesystem/network/process/security reviews
and optional adapter capabilities remain in the current audit inventory.

## Broader audit: exFAT import contracts — active scope (2026-10-26)

User requests resuming the broader system audit. Main is `dfd63fef`; PR181 owns
desktop lifecycle work, PR180 owns Air6,1 retest/poll evidence and PR19 Wi-Fi.
This branch owns kernel exFAT import validation and initialized-data reads, host
fixtures, current docs and disposable VM validation. Source review identifies
unchecked boot shift/geometry fields and ignored ValidDataLength. First checkpoint:
reproduce both, correct confirmed defects with mount/read/rename/remount coverage,
then publish a draft PR. Preserve mutation ordering/quarantine and existing
hardware gates. No changes to the other agents' poll/UI/device implementations.
Acceptance: bounded source-level host tests/sanitizers, matched build and relevant
thread/libuv VMs, documentation checks and explicit remaining audit queue. Full
filesystem/security/crash consistency certification and native trials are excluded.

### Import-contract checkpoint results

The [filesystem audit](../filesystem-audit-2026-10-26.md) now records two fixes:
checked single-FAT boot geometry and zero-filled reads beyond imported
`ValidDataLength`, including rename/replacement preservation and overwrite cache
publication. Baseline: one control passed and thirteen directed modes failed.
Final: sixteen host modes pass normally and under ASan/UBSan; six independently
compiled negative controls fail their intended runtime assertions. The existing
entry-layout test passes with ARM host-test/Darwin linker options.

The matched build, dedicated imported-data VM and complete thread suite pass.
The libuv run with its default ten-second completion budget ended after
`fs poll ok` (exit 3); the failed log is retained. A fresh 60-second-budget run
passed all required markers. Evidence, source/output hashes and receipts live in
`build/review/filesystem-audit/`. No physical trial or Linux exfatprogs crash
campaign is claimed. GitHub Actions remain disabled.

During closeout PR180 merged into `main` (`afc8bb67`); its header/test/documentation
changes do not overlap this scope and were fast-forwarded into this branch.
PR181 and PR19 remain separate. The next checkpoint is entry integrity and
parser structure: source inspection plus a read-only fixture check confirms that
the generated disk's 169 root entries have unset checksums, while mount accepts
them. Allocation ownership, unmount lifetime and crash recovery follow; the
broader OS audit remains open.

The post-PR180 matched rebuild and all three VMs pass: dedicated import (16.47 s),
complete threads (39.69 s), libuv with the 60-second completion budget (10.01 s
including boot). `integrated-vms.json`, the integrated build receipt and runtime
hash inventory distinguish these runs from the earlier baseline. Documentation
link/gallery and whitespace checks pass. This checkpoint is ready for draft PR
review; the listed follow-up defects are not represented as fixed.

Published runtime commit `a8d1617b` in [draft PR182](https://github.com/PaulMDemers/SrvrOS/pull/182).
The broader audit remains active at the next entry-integrity checkpoint.

### Entry-integrity audit — active scope (2026-10-26)

User authorized the next checkpoint on PR182. Base is `352f9b0d` with main at
`afc8bb67`; refreshed PR181 remains desktop lifecycle and PR19 Wi-Fi. This pass
owns exFAT entry-set integrity/structure, bounded ASCII name import, generated
image entries and directed host/VM fixtures. Reproduce corrupt-checksum acceptance,
malformed stream/name layouts and unsafe names before correction. Fix the packer
and parser together; retain explicit unsupported-format refusal and document the
need to rebuild older generated disks. Acceptance: actual driver regressions and
sanitizers, independent generated-entry checks, matched build, import/thread/libuv
VMs and docs. Allocation cross-link ownership, unmount lifetime, full Unicode,
boot-region recovery and crash consistency remain subsequent checkpoints.

### Entry-integrity checkpoint results

The generator now emits correct file-entry checksums, name hashes and allocation
flags, and avoids allocating empty streams. The driver checks basic stream/name
layout, checksum, ASCII name identity/hash and empty-stream flags before
publication. Additional secondary extensions and unsupported names are refused.
Directory scans now reject traversed cycles, invalid FAT successors and chains
shorter than their declared directory data. Older generated disks must be rebuilt
with the matching kernel; persistent workspace/recovery media were not modified.

Ten new modes failed on the previous implementation. All 29 current host modes
pass normally and under ASan/UBSan; seven new compiled negative controls are
caught. Four generator groups and an independent recursive check of all 372 sets
in 16 directories pass. The existing entry-layout test, matched build and all
four VMs pass sequentially: import 16.48 s, corrupt-entry/fallback 16.35 s,
complete threads 40.39 s, libuv 10.22 s (60-second completion budget).

The first corruption harness wrongly assumed refusal prevented all application
startup. Its retained failure showed the intended clean initramfs fallback. The
corrected `exfat-refused` guest test verifies rejected paths are absent and the
fallback remains readable, alongside explicit mount-refusal/fallback diagnostics.
No timeout is counted as a pass. Evidence and tested source/output hashes are in
`build/review/exfat-entry-audit/`; documentation and whitespace checks pass.

PR182 remains the delivery branch. Next: allocation/cross-link ownership,
duplicate paths, bitmap/FAT disagreement and unmount/open-reference lifetime.
Source review confirms monitor and workspace callers have busy guards; trace
those against the direct filesystem teardown and other callers before declaring
a lifetime defect. Boot/upcase recovery, full Unicode and power-loss atomicity
remain outside this checkpoint. No physical tests or Actions dispatch occurred.

### Allocation/namespace audit — active scope (2026-10-26)

User authorized the next PR182 checkpoint. Base is `0ba50fe9`; refreshed main
`9f18d7d6` adds the Air6,1 failed stress report only. PR184 owns worker-pipe
admission, PR181 desktop lifecycle and PR19 Wi-Fi. This pass owns exFAT namespace
admission, imported allocation checks and exact-alias release, plus focused
host/VM evidence and docs. Reproduce duplicate-name and overlapping-mount damage,
shared-allocation release and writable acceptance of inconsistent ownership.
Preserve generated exact aliases; quarantine unsupported/corrupt allocation
layouts before mutation. Inspect open-reference teardown callers without assuming
a defect merely because the low-level unmount API lacks its own process check.
Acceptance: directed actual-driver tests, sanitizers/negative controls, matched
build and disposable guest consumers. Cross-device physical aliasing, general
hot-unplug, power-loss recovery and other agents' process admission code are out
of scope. No hardware or Actions dispatch is requested.

### Allocation/namespace checkpoint results

All thirteen initial modes reproduced defects at the previous runtime: duplicate
names were accepted, overlapping/occupied mounts could remove unrelated VFS
entries, surviving exact aliases lost data/allocation ownership, and inconsistent
allocation maps remained writable. The driver now admits exclusive canonical
mount namespaces, rejects duplicate imported names, retains published aliases'
extents until last-owner retirement, and checks supported allocation maps before
allowing mutation. Checker failures/inconsistencies latch read-only mode.

All 47 host modes pass normally and under ASan/UBSan; eight new compiled negative
controls are detected. Fault cases cover mount allocation retry, checker I/O/OOM,
pre-publication overwrite cleanup and uncertain-write quarantine. The initial
fault test's clean-map expectation after a metadata-write failure was incorrect:
existing quarantine deliberately retains the uncertain new allocation. Its failed
log is preserved; separate read/write failure tests now verify both contracts.

The matched build, independent 372-entry image check and existing entry-layout
test pass. Six sequential disposable VMs pass: exact aliases 16.52 s, corrupted
bitmap quarantine 16.43 s, import 16.53 s, corrupt-entry fallback 16.41 s, complete
threads 40.35 s, and libuv 10.17 s (60-second completion budget). Evidence and
source/output hashes are in `build/review/exfat-ownership-audit/`. Docs/whitespace
checks pass. Main's documentation-only PR183 was merged into this branch before
implementation; no other agent's runtime changes were incorporated.

The normal monitor/workspace/workspace-image busy guards cover retained linked
file/directory descriptions and current directories. Unlinked/replaced snapshots
are promoted to process-owned storage and detached from backend nodes. No new
open-reference defect was confirmed by this trace; no process-admission edits
were made. Caller serialization, overlapping physical device views, raw leases
and removal remain next, followed by recovery/crash consistency. This is bounded
source/host/VM acceptance, not a complete filesystem or hardware audit.

### Allocation checkpoint integration verification

After checkpoint `28bdb374` was pushed, main `0858e8e6` incorporated PR181's
desktop lifecycle and PR185's UART/startup trace updates. The only merge conflict
was the appended Makefile test targets; both target groups were preserved.
No filesystem implementation/test source changed during integration. The matched
build, 47 exFAT host modes, four generator groups, 40-case shared-window host test
and 372-entry image check pass against that baseline.

Six integrated VMs pass sequentially: aliases 16.46 s, bitmap quarantine 16.39 s,
import 16.45 s, corrupt-entry fallback 16.33 s, complete threads 39.89 s and libuv
10.06 s. Integrated logs, VM receipts and source/output hashes are retained in
`build/review/exfat-ownership-audit/`. PR184/19 runtime work remains separate.
No desktop UI, physical hardware or Actions acceptance is claimed by these runs.
The remaining queue is unchanged: overlapping device views, raw leases,
serialization/removal and recovery/crash consistency.

### Device-view/raw-lease audit — active scope (2026-10-26)

Continue PR182 from `0654615b`, integrating actual main `5bcd061c` (PR184
worker-pipe admission) before implementation. Own block range identity/claims,
exFAT mount admission and workspace scratch/image lease handoff, with directed
host regressions and matched disposable VMs. PR19 Wi-Fi work stays separate.
Reproduce overlapping mounts and raw-lease remounts, preserve disjoint partition
mounts and the authorized inner-image mount, and test release/failure/retry.
No hardware, Actions dispatch, general hot-unplug or crash-repair work is requested.

### Device-view/raw-lease checkpoint results

Confirmed overlapping block mounts and a parked outer-volume remount during an
active image lease against the previous runtime. Declared physical view identity
and range claims now reject overlap before media reads. Raw scratch/image leases
reserve the entire transport, delegate only the designated image view, reject
sibling-mount handoff and retain poisoned exclusion until reboot. Clean
refusal/close releases claims; stale tokens cannot release later owners.

All 51 import modes pass normally and under ASan/UBSan. The real block/partition,
workspace and USB callback tests pass; seven synthetic real image-adapter runs
cover successful mutation, two pause points, partial-write/flush quarantine and
two clean refusals/retries with outer-byte preservation. Block/workspace/image
adapters pass sanitizers. Six compiled negative controls are detected. Existing
AHCI host tests pass under x86_64 host execution. The first alias probe had an
incorrect assertion placement; only the corrected overlap failure is counted.
Unrelated aggregate Mac linker/assembly/sync-command failures are retained; the
focused Darwin/x86 wrapper recipe is in the Mac guide. No full Linux host-suite
or exfatprogs fault-sweep acceptance is claimed.

Matched build and 372-entry image validation pass. Six sequential VMs pass:
aliases 16.57 s, bitmap quarantine 16.42 s, imports 16.43 s, corrupt-entry fallback
16.40 s, complete threads 39.75 s and libuv 10.13 s. Evidence is retained in
`build/review/storage-claims/`, including tested hashes and build/VM receipts.
The checkout includes main `5bcd061c`/PR184. PR19's workspace-log changes were
inspected for overlap and remain separate; no logging files were changed here.

Follow-on source tracing found registered USB/AHCI devices are quarantined and
retained on failure, with no general runtime unregister/reuse path. No additional
device use-after-free was confirmed. Hot removal/generation changes, caller
serialization and mutation recovery/crash consistency remain next. No native
hardware, battery/EC trial or Actions dispatch occurred.

### Identity invalidation/teardown audit — active scope (2026-10-26)

Continue PR182 from `a35e2c33`; integrate main `19a6fe05` (PR186's Air6,1
documentation) before implementation. Inspect runtime media identity failures,
cache admission after quarantine, and exFAT operation/teardown serialization.
Registered-device reuse/hot-plug remains unsupported; add no recovery/rebind API
without a confirmed need. Own block/USB/AHCI health propagation, filesystem
lifecycle guards and focused host/VM evidence. PR187 desktop timing and PR19
Wi-Fi/workspace logging are separate. No hardware or Actions dispatch.

### Identity invalidation/teardown checkpoint results

Five original probes confirmed teardown during foreign ownership, read/write
callbacks, mount scans and checks. The filesystem now holds CPU0 storage
ownership for each complete backend operation, rejects same-owner callback
teardown and rechecks process files/directories/cwds under the teardown owner.
Boot-time fallback and normal nested metadata operations remain supported.

A published USB failed-command status previously allowed later writes using the
old geometry. Read/write/flush probes reproduce it. Runtime status/transport
failures now invalidate the block lineage, as do AHCI uncertain completions.
Cached aliases, writes/flushes, claims and parked-workspace admission cannot bypass
terminal invalidation. Published USB storage objects also refuse repeated attach
before any probe; the old entry point accepted unsupported republication. No
runtime rebind/generation recovery is added; descriptors/DMA stay pinned.

All 61 import/lifecycle modes pass normally and under ASan/UBSan. Actual block,
USB, AHCI and workspace tests cover invalidation and balanced admission; seven
synthetic real image-adapter cases still pass. Block/workspace/image fixtures
also pass sanitizers. Eight compiled negative controls are detected. The matched
build, four generator groups and 372-entry image check pass. Six sequential VMs
pass: aliases 16.55 s, bitmap quarantine 16.40 s, imports 16.55 s, corrupt-entry
fallback 16.40 s, complete threads 40.08 s and libuv 10.06 s. Evidence, tested
hashes and build/VM receipts are in `build/review/storage-lifetime/`.

The checkout includes main `19a6fe05`; PR187 desktop timing and PR19 Wi-Fi/logging
remain separate. Further tracing confirms dirty marking and uncertain-write
quarantine are not a journal. Next: namespace/sidecar interruption and durable
rename/replacement recovery. Live media replacement, arbitrary retained kernel
pointers and hardware hot-unplug remain unaccepted. No physical trial or Actions
dispatch occurred.

### Lifetime checkpoint integration verification

Checkpoint `801ac9ca` was then integrated with main `4d195e25`/PR187's desktop
loop diagnostics. The merge was clean; all 19 storage source/test manifest files
are unchanged. The integrated storage host gate, 61 modes, three loop-timing
tests, matched build and 372-entry generated-image check pass. Six VMs pass again:
aliases 16.52 s, bitmap quarantine 16.46 s, imports 16.45 s, corrupt-entry fallback
16.44 s, complete threads 40.03 s and libuv 10.06 s. Integrated logs, tested hashes
and build/VM receipts remain under `build/review/storage-lifetime/`. PR19 remains
separate. These runs do not extend native desktop or hardware acceptance.

### Rename/sidecar audit — active scope (2026-10-26)

Continue PR182 from `3c0c84a7`, including main `4d195e25`. Review namespace
replacement ordering, sidecar validation/promotion and interrupted mutation
quarantine. Add portable deterministic write/flush interruption probes and
focused parser regressions; retain the distinction between quarantine and
journaled recovery. PR19 Wi-Fi/workspace logging has no storage-file overlap.
Own exFAT, VFS metadata persistence results, host fixtures and related documentation. No physical trial,
Actions dispatch, live media rebind or automatic offline repair is in scope.


### Rename/sidecar checkpoint results

Nine directed before/after probes reproduce partial or out-of-mount sidecar
application, numeric overflow, truncated/NUL records, dirty-media replay,
destructive cleanup after temporary-read failure, and hidden chmod/time sync
failures. Sidecars now validate wholly from one buffer, stay within the mount,
and are not replayed on quarantined media. Unreadable temporary files survive
mount for retry. VFS metadata mutations propagate persistence failure and restore
live metadata. The original file-backed source also fails the committed-sidecar
presence assertion; sync/promotion now replace the committed file before retiring
the temporary record.

All 72 modes pass normally and under ASan/UBSan. The portable synthetic-volume
sweep passes 144 write/flush/failure/half-write boundaries across rename,
replacement and promotion. Storage/lease/VFS host tests, the matched build and
372-entry generator check pass. Six VMs pass: aliases 17.20 s, quarantine
16.71 s, imports 17.16 s, corrupt entry 16.70 s, complete threads 40.77 s and
libuv 10.74 s. Logs, source hashes, original failures, harness corrections and
build/VM receipts are retained in `build/review/rename-sidecar/`.

Main remains `4d195e25`; PR19 was refreshed at `35041be0` and its Wi-Fi/logging
and separate Make targets do not overlap exFAT/VFS. No native media or Actions
were used. The fault model covers ordered persisted prefixes; it does not accept
controller reordering, sector atomicity, journaled rename or physical power-loss
recovery. Follow-on tracing identifies boot-region/backup and system-stream
validation as the next bounded audit; full-format conformance remains open.

### Boot/system-stream audit — active scope (2026-10-26)

Continue PR182 from `bc024735`, including main `4d195e25`. Validate boot checksums
and backup handling before trusting geometry, then root bitmap/upcase descriptors
and their streams before metadata recovery or mutation. Own exFAT, generated
images, portable fixtures and related documentation. Refresh PR19 at `f70ee542`:
its Wi-Fi/logging changes and separate Make targets do not overlap this runtime
scope. Preserve offline recovery boundaries; no automatic boot repair, native
media trial, Actions dispatch or new Unicode filename support is planned.


### Boot/system-stream checkpoint results

Nineteen initial directed probes reproduce missing boot-region validation and
system-stream defects; the subsequent unknown-critical-entry probe also fails
against the previous behavior. Boot checks now cover complete regions and all
checksum words, required fields/signatures and exact header snapshots. A unique
valid backup can provide read-only fallback even with a damaged primary sector
size; ambiguous candidates are refused. A damaged or disagreeing backup also
prevents writes through a valid primary. No automatic repair is added.

Imports require single root bitmap/upcase descriptors, the correct bitmap
identity, exact system FAT chains, and valid upcase checksum, coverage and ASCII
mappings. Fragmented system allocations are followed correctly. Generated images
now contain both boot regions and a complete compressed upcase table; older
unchecked images must be rebuilt. Follow-on probes reproduce teardown during
statfs and truncated multi-cluster bitmap counts. Statistics now hold storage
ownership and traverse complete chains. Multi-cluster mutation/graph checking
remain unsupported. A suspected bitmap overread was ruled out and is not counted
as a confirmed defect; that evidence is retained.

All 100 directed modes and the 29-case sector-size/backup/bitmap matrix pass
normally and under ASan/UBSan. The 144 interruption boundaries, storage/lease host
gates, matched build, six generator groups and 372-entry image check pass. Six
VMs pass: aliases 16.44 s, quarantine 16.51 s, imports 16.67 s, corrupt entry
16.53 s, complete threads 41.49 s and libuv 10.84 s. Evidence and tested hashes
are retained under `build/review/boot-system/`.

The final refresh still has main `4d195e25` and PR19 `f70ee542`; no new runtime
overlap or integration dependency appeared. No Actions, native media test or
physical recovery was performed. Follow-on tracing reaches allocation exhaustion
and directory-growth rollback; full Unicode, automatic repair and physical
power-loss guarantees remain outside the accepted profile.

### Allocation/growth audit — active scope (2026-10-26)

Continue PR182 from `16b81077`, including main `4d195e25`. Inspect allocation
exhaustion, size bounds, directory extension and failure ordering. Own exFAT,
focused host fault fixtures and related documentation. PR19 remains `f70ee542`;
its Wi-Fi/logging and separate Make targets do not overlap this runtime scope.
Distinguish clean refusal before mutation from uncertain-write quarantine; add
no journal, native-media trial, Actions dispatch or automatic repair.


### Allocation/growth checkpoint results

Out-of-space and allocator-refusal probes reproduced premature directory tail
writes and quarantine. Oversized payloads/entry sets also reached mutation work.
The writer now selects space and initializes an extension before retiring end
markers; impossible requests are refused before dirty marking or scratch
allocation. Cluster rounding is overflow-safe and allocator counts are bounded.

Stale `ghost` records following an end marker reappeared after insertion and
remount, both within the same cluster and in later allocated directory clusters.
The writer now respects the logical end across the chain and clears undefined
records before publication. UBSan additionally caught signed overflow in the
long-name hash rotation; its bit-15 rotation is now bounded.

All 108 directed modes pass normally and under ASan/UBSan. The 193 root/subdirectory
growth fault boundaries pass normally and under sanitizers, alongside the
existing 144 rename/sidecar boundaries, 29 boot-sector cases, storage/lease gates,
six generator groups and 372-entry image check. The matched build and six VMs
pass: aliases 16.96 s, quarantine 16.98 s, imports 17.02 s, corrupt entry 16.63 s,
complete threads 40.39 s and libuv 10.72 s. Evidence, original failures, corrected
harness assumptions and tested hashes remain in `build/review/allocation-growth/`.

The publication refresh found main `ee5468f6` (PR188/189), changing only the Air6,1
machine record. The runtime was tested above on the `4d195e25` integration base;
the clean documentation merge and refreshed-build check are recorded next.
PR19 remains separate. Follow-on tracing reaches deletion/truncation retirement
and low-space sidecar updates. Partial mutations still quarantine; this adds no
compound space reservation, journal, new errno contract or native acceptance.


### Allocation checkpoint integration verification

Runtime checkpoint `497e2e6d` was merged cleanly with main `ee5468f6` (PR188/189).
The incoming change is confined to the Air6,1 machine record. Every tested source
and output hash is unchanged; `all` needed no recompilation and refreshed the
matched-build receipt. A fresh disposable import VM passes in 17.00 s. The full
six-VM results above remain evidence for the identical runtime artifacts.
`integrated-build.log`, `integrated-macos-build.json` and `integrated-result.json`
retain this verification under `build/review/allocation-growth/`.

## Deletion/truncation retirement — active scope

Continue PR182 from `91a4f594` on integration base `ee5468f6`. Audit exFAT
retirement ordering and low-space sidecar updates using healthy allocation
fixtures and write/flush interruption sweeps. Touched areas are exFAT, its host
fixtures, test targets and current storage guides; process unlink reconciliation
is inspected with its existing regressions. PR190 (`4c0b3fb7`) owns scheduler
wait attribution; PR19 (`3cb0a338`) owns USB Wi-Fi. Their actual diffs have no
exFAT implementation overlap; preserve their separate Makefile targets. Next
checkpoint is reproduced defects, bounded fixes, sanitized host checks and
matched disposable VM results. No physical install, native acceptance or merge
is planned.

### Retirement checkpoint verification

All 116 import modes pass normally and under ASan/UBSan; all 323 retirement fault
boundaries pass normally and under ASan/UBSan. The current 161 growth boundaries,
144 rename/promotion boundaries, 29 boot matrix cases, storage/lease tests and
process open-content/orphan tests pass. The matched build, six generator groups
and recursive 372-entry image check pass. Six sequential disposable VMs pass:
aliases 17.06 s, quarantine 16.60 s, imports 16.99 s, corrupt-entry 16.68 s, threads 40.18 s, libuv 10.61 s.

Evidence and source/artifact hashes are retained under
`build/review/retirement-sidecar/`; the two original regression failures match
`91a4f594` byte-for-byte for the backend source. The compiler-stub failure is
retained separately and is not a test pass. Main remains `ee5468f6`; refreshed
PR190 (`f1587a2f`) and PR19 (`9a50f4dc`) remain separate with no exFAT overlap.
Documentation/link and whitespace checks pass. No native hardware test or
Actions dispatch was performed.

The confirmed full-volume truncate/shrink defect is corrected and PR182 remains
a draft. Follow-on snapshot/teardown tracing confirmed no further defect. Next
bounded question: process writeback retry after a clean backend space refusal,
which currently shares the failed-content latch used for uncertain I/O. Native
unregister/rebind, physical power-loss recovery and broader subsystem coverage
remain open.


### Retirement checkpoint integration — active scope

After publishing `d34fcc97`, main advanced to `4ee18f69` with PR190's scheduler
wait attribution and desktop diagnostic ABI. The only textual conflict is the
Makefile tail: preserve both `test-storage-leases` and `test-scheduler-trace`.
No exFAT implementation conflict exists. Rebuild matched artifacts and rerun
the affected scheduler/syscall/desktop host checks, storage gates and six VMs
before republishing. The pre-integration evidence above remains tied to its
original runtime. PR19 remains separate at `9a50f4dc`.

### Retirement checkpoint integrated verification

Integration `9510ce8c` includes main `4ee18f69` (PR190). The Makefile conflict
was resolved by preserving both test targets; exFAT source was unchanged.
The scheduler admission/trace/syscall gates, five loop-timing tests, six scheduler
activity tests and desktop-session fixture pass. The latter uses the documented
Darwin wrapper with `-Wno-error=array-bounds` for only
`build/tests/desktop-session-host`: Clang diagnoses the unselected inline-array
branch at index 31 after asserted dynamic growth to 32/128 slots. Both warnings
remain visible, and the original strict compile failure is retained; no desktop
implementation was changed to silence it.

The rebuilt 116-mode import suite, 323 retirement boundaries, storage/lease and
process tests pass. The matched full build, six generator groups and recursive
372-entry image check pass. A fresh six-VM pass on the integrated artifacts gives:
aliases 16.53 s, quarantine 16.44 s, imports 16.51 s, corrupt-entry 16.38 s, threads 40.02 s, libuv 10.11 s.

Commands, failures, passing reruns, build receipt and tested source/artifact
hashes are under `build/review/retirement-sidecar/integration/`. The earlier
ASan/UBSan evidence still covers the unchanged exFAT implementation and fixtures;
it is distinct from the new integrated guest evidence. This final record changes
documentation only. PR182 remains draft; the next audit question is process
writeback retry after clean space refusal.

## Process writeback retry — active scope

Continue PR182 from `834fbff0` on main `4ee18f69`. Audit clean writeback refusal
versus irreversible/uncertain failure, including retained content, shared opens,
retry, close and process-exit reporting. Touched areas: process writeback, an
exFAT outcome contract, focused host fixtures and storage guides. Refreshed PR19
at `e04e2dc0` retains Wi-Fi ownership and has no process/exFAT/VFS overlap; keep
its Makefile additions separate. Next checkpoint is an original-source retry
reproducer, atomic backend outcome coverage, process regressions and matched
VM validation. No native install or PR merge is planned.

### Writeback findings and correction

Two confirmed defects are corrected: clean exFAT refusal no longer permanently
poisons shared process content, and global sync includes dirty reader-only
survivors after failed writer close, once per content object. Retry eligibility
is captured under filesystem ownership after proven clean refusal; partial or
uncertain mutations remain sticky. Original process source `834fbff0` fails the
real full-volume bridge, and a separate process regression reproduces the sync
omission. The new backend tests include reservation OOM and failed clean-marker
write/flush controls. Final-close and exit failure reporting remain intact.

### Writeback checkpoint verification

All 123 import modes, the real process/exFAT bridge and public process-output
regressions pass normally and under ASan/UBSan. The 323 retirement, 161 growth,
144 rename/promotion and 29 boot-matrix boundaries/cases pass normally, along
with storage/lease gates. The matched build, six generator groups and recursive
372-entry image check pass. Six sequential disposable VMs pass:
aliases 16.53 s, quarantine 16.47 s, imports 16.50 s, corrupt-entry 16.41 s, threads 40.53 s, libuv 10.18 s.

Evidence, original failures, harness corrections and tested hashes remain under
`build/review/writeback-retry/`. Main remains `4ee18f69`; PR19 at `e04e2dc0` has
no process/exFAT/VFS overlap. Documentation/link and whitespace checks pass.
No native install, Actions dispatch or PR merge occurred. Follow-on syscall/libc
tracing confirmed no further defect; descriptor inheritance and delayed-error
ownership across process exit are next.

## Descriptor inheritance and exit errors — active scope (2026-10-28)

Continue PR182 from `2a091597`, integrating fetched main `5a94d755` through
PR230 before implementation. Audit inherited file references, close-on-exec,
spawn/fork setup rollback and ownership of delayed writeback errors at exit.
Touched areas: process lifecycle/file descriptions, focused host regressions,
current storage/process guides and this host record. Main's spawn-image,
directory and scheduler changes are included rather than duplicated. Air6,1 and
Air7,2 branches are merged; PR19 at `114dee34` retains separate Wi-Fi scope with
no process/exFAT/VFS changes. Preserve its Makefile work. Next checkpoint is
bounded reproducers, fixes for confirmed defects and matched host/VM evidence.
No native install, hardware acceptance or PR merge is planned.

### Inheritance audit result

The scope above is complete at the production file-helper level. No new runtime
defect was confirmed. Added actual inheritance regressions cover both exit orders,
shared offsets, clean/sticky error ownership, explicit exit status, CLOEXEC/reuse,
partial clone failure, stdio snapshot rollback and reader-only survival after
parent exit. The supported profile now documents that nonstandard inherited files
may remain buffered after a process exits successfully. Main `5a94d755` was merged
cleanly in `647ee564`; the matched build and validation include it.

### Inheritance checkpoint verification

All directed inheritance cases pass without a production-code change. The final
process-output fixture and real process/exFAT bridge pass normally and under
ASan/UBSan. Normal storage validation passes all 123 import modes, 323 retirement,
161 growth, 144 rename/promotion and 29 boot-matrix boundaries/cases, plus storage
and lease gates. Integrated-main checks pass for process lifetime/service/events,
lifecycle waits, I/O scheduler, scheduler trace/activity and syscall I/O.

The matched OS build, six generator groups and 372-entry generated-image check
pass. Seven sequential disposable VM gates pass: aliases 16.80 s, quarantine 16.47 s, imports 16.55 s, corrupt-entry 16.50 s, threads 40.33 s, libuv 10.20 s, lifetime 22.95 s.
The lifetime gate covers two runs, 256 sequential apps, 32 competing-waiter pairs
and PTY/job-control regression. Documentation checks resolve 692 local links;
whitespace checks pass. Evidence, source/artifact hashes and VM receipts are under
`build/review/inheritance-exit/`. Earlier broader sanitizer evidence remains dated
under previous checkpoints; full Linux test-core and native hardware acceptance
are not claimed. No Actions dispatch or PR merge occurred.

Follow-on tracing reached socket references and creator cleanup. The next bounded
scope is queued TCP output/FIN completion across final close and creator versus
inheritor exit. No networking defect is claimed yet; full concurrent fork/exec/kill
fault injection and hot unregister/rebind remain outside completed coverage.

## TCP close and process exit — active scope (2026-10-28)

Continue PR182 from `98fb56ff` on unchanged main `5a94d755`. Audit outstanding
TCP transmissions, deferred FIN, creator/inheritor exit and listener backlog
ownership. Touched areas: `kernel/src/net.c`, focused host/network VM fixtures,
Makefile and current networking/audit guides. PR19 at `b8d63682` retains Wi-Fi
bring-up work without `net.c` or process-lifecycle changes; preserve its Makefile
additions. Air6,1 diagnostic AP ownership and Air7,2 native desktop evidence stay
separate. Next checkpoint is deterministic original-source reproductions,
bounded fixes and matched host/VM validation. No native install or PR merge.

### TCP exit audit result

The scoped audit confirms five related defects: creator cleanup erased outstanding
TCP data/FIN and inherited listener backlog; deferred FIN lacked the normal close
deadline and ignored send failure; peer FIN could prematurely retire a local FIN
that was not acknowledged. Final close now transfers pending work to protocol
ownership, inherited backlog clears stale creator pointers, and deferred/error/
simultaneous-close transitions retain bounded lifetime. See the
[TCP lifetime report](../tcp-lifetime-audit-2026-10-28.md).

## Verification

All eight new host modes pass on x86_64/Rosetta and under native ARM64 ASan/UBSan.
Original-source verification against `98fb56ff` fails seven modes, with abort
controls passing. Existing TCP accept, e1000 receive, network worker/device,
process output/lifetime and syscall I/O host gates pass. The packet accept
fixture's preexisting `kmalloc(uint64_t)` stub conflicted with the production
`size_t` declaration on macOS; matching the declaration fixes the harness build.
The failed build log is retained separately from final results.

The matched kernel/userspace build, six generator groups and 372-entry generated
image check pass. Six sequential disposable VMs pass: tcp-ready 11.17 s, tcp-stress 47.79 s, netabi 10.05 s, libuv 10.68 s, threads 40.00 s, lifetime 23.59 s.
TCP stress uses 12 clients. The lifetime gate repeats 256 sequential apps and
32 competing-waiter pairs over two iterations, followed by PTY checks. Current
source/artifact hashes, original failures, final host/sanitizer results and guest
receipts are retained under `build/review/tcp-exit/`. Earlier storage matrices
remain dated evidence; they were not rerun for this network-only production fix.
Documentation/link and whitespace checks pass. No native hardware acceptance,
Actions dispatch or PR merge occurred.

Next bounded question: established-state ACK bounds, sequence wrap and stale/
closing socket handles. No complete TCP or broad-system audit is claimed.

## TCP ACK admission and stale handles — active scope (2026-10-28)

Continue PR182 from `29df1192` on unchanged main `5a94d755`. Audit established
ACK admission, sequence wrap, FIN/data retirement and application references to
closing/reused TCP slots. Touched areas: `kernel/src/net.c`, focused packet/host
regressions, Makefile and current networking/audit guides. PR19 remains at
`b8d63682` with separate Wi-Fi work and no net/process overlap. Other machine
scopes remain the recorded AP diagnostic and native desktop work. Next checkpoint
is deterministic before/after evidence, bounded fixes and matched VM checks.
No native install, hardware qualification or PR merge is planned.

### ACK/handle audit result

Corrected unsent-data ACK retirement, invalid outbound SYN-ACK completion and
retired-handle application access. Reference checks cover hold, I/O, endpoint/
error queries, shutdown and readiness; final close wakes blocked I/O while
protocol-owned slots retain retransmission. Wrap and slot-reuse controls passed
without a runtime correction. The HTTP helper accepts an explicit bounded port
for the local outbound integration gate. See the
[TCP audit](../tcp-lifetime-audit-2026-10-28.md).

### ACK/handle verification

All fifteen modes pass under x86_64/Rosetta and native ARM64 ASan/UBSan. The
seven new modes reproduce five failures on original source `29df1192`; wrap and
slot-reuse/saturation controls pass. Existing TCP accept, e1000 receive, network
worker/device, process output/lifetime and syscall I/O host checks pass. The
matched kernel/userspace build, six generator groups and recursive 372-entry
image check pass.

Seven sequential disposable VMs pass: tcp-ready 11.08 s, tcp-stress 47.38 s, netabi 10.29 s, libuv 10.21 s, threads 40.17 s, lifetime 23.51 s, outbound-local 10.58 s.
TCP stress uses twelve clients. The outbound gate uses a temporary localhost
HTTP server, verifying `/ack-check` and the exact response body; no public web
service is required. The helper's new `--port` default is 80, with invalid bounds
refused before VM launch. Documentation/link and whitespace checks pass.

Current logs, original failures, sanitizer results and tested source/artifact
hashes are retained under `build/review/tcp-ack/`. Earlier storage matrices are
dated evidence and were not rerun for this network-core change. No native
hardware qualification, Actions dispatch or PR merge occurred.

Next bounded question: RST/receive-sequence admission and retained descriptor
errors after terminal expiry. Complete TCP conformance, handle-ID-space
exhaustion and concurrent fork/exec/kill remain outside the completed scope.

## TCP reset, receive admission and terminal errors — active scope (2026-10-28)

Continue PR182 from `8aa5999a` on unchanged main `5a94d755`. Audit reset/receive
sequence admission, duplicate/control packets and descriptor ownership after
terminal timers or TIME-WAIT pressure. Touched areas: `kernel/src/net.c`, focused
host/packet regressions, Makefile and current audit/network guides. Refreshed
PR19 is `a0f4f951`, with no net/process-core overlap; its Wi-Fi and Makefile work
remain separate. Air6,1 AP diagnostics and Air7,2 native evidence are unchanged.
Next checkpoint is original-source failure evidence, bounded corrections and
matched host/VM validation. No native install or PR merge is planned.

### Receive/terminal audit result

Corrected reset/receive admission, repeated-SYN sequence handling and loss of
referenced terminal errors/EOF under expiry or TIME-WAIT pressure. Retained
`CLOSED` state is application-only and frees on final close; diagnostic state 9
is named without changing information layout. The first candidate's SYN retry
assumption was corrected after an explicit initial transport-refusal probe.
See the [TCP audit](../tcp-lifetime-audit-2026-10-28.md).

### Receive/terminal verification

All 23 modes pass on x86_64/Rosetta and under native ARM64 ASan/UBSan. Against
original source `8aa5999a`, seven of eight added modes fail and the duplicate/
overlap control passes. The candidate initial-SYN-send-refusal probe fails before
its correction and passes in the final repeat-SYN mode. Existing TCP accept,
e1000 receive, network worker/device, process output/lifetime and syscall I/O
host gates pass. The matched build, six generator groups and recursive
372-entry image validation pass.

Seven sequential disposable VMs pass against the final source: tcp-ready 10.92 s, tcp-stress 47.35 s, netabi 10.29 s, libuv 10.13 s, threads 39.87 s, lifetime 23.86 s, outbound-local 10.57 s.
TCP stress uses twelve clients; the outbound gate checks `/receive-check` and
its exact response from a temporary localhost HTTP server. The first candidate
VM set remains separate under `vms-before-syn-retry/`. Current final logs,
original/candidate failures and tested hashes are under `build/review/tcp-receive/`.
Documentation/link and whitespace checks pass. Earlier storage matrices remain
dated evidence; no native hardware acceptance, Actions dispatch or PR merge.

Next bounded question: receive-buffer allocation failure and partial-ACK
retransmission, including overlap recovery. Full TCP conformance, identifier
exhaustion and concurrent fork/exec/kill remain outside completed coverage.

## TCP receive allocation and partial ACK — active scope (2026-10-28)

Continue PR182 from `903030ef`, integrating fetched main `7b0cc468` through
PR233 before implementation. Audit receive-allocation refusal, buffered-data/
descriptor survival, partial-ACK retransmission and overlap recovery. Touched
areas: `kernel/src/net.c`, packet/allocator host regressions, Makefile and current
network/audit guides. PR19 at `52e47a10` has no net/process-core overlap; preserve
its Wi-Fi and Makefile work. Air7,2's `0cbbb275` adds only separate parity/machine
evidence beyond main; Air6,1's AP diagnostic work is included in main and its
next coordinated C3 trial remains separately gated. Next checkpoint is bounded
reproductions, fixes and matched host/VM validation. No native install or merge.


### Allocation/partial-ACK result

Integrated main in `b36bb072`. Corrected receive-allocation lifetime loss and
inbound HTTP injection, partial-ACK outstanding-byte/retransmission accounting,
and duplicate-prefix overlap recovery. Thirty host modes retain earlier TCP
coverage. Original-source failures and candidate fixture corrections are retained
in `build/review/tcp-retry/`; see the [TCP audit](../tcp-lifetime-audit-2026-10-28.md).
Next bounded question is peer-window update ordering and zero-window recovery,
including lost reopening updates. Broader TCP conformance remains unqualified.


### Allocation/partial-ACK verification

All 30 lifetime modes pass on x86_64/Rosetta and under native ARM64 ASan/UBSan.
Eight directed new/updated cases fail against original network source `903030ef`;
close and future-ACK controls pass. Related TCP accept, e1000 receive, network
worker/device, process output/lifetime and syscall I/O host gates pass. The newly
integrated power, AP receipt/owner and lifecycle-wait gates also pass. The matched
build, six generator groups and recursive 372-entry/16-directory image check pass.

Seven sequential disposable VMs pass: tcp-ready 11.21 s, tcp-stress 47.85 s, netabi 10.21 s, libuv 10.75 s, threads 31.07 s, lifetime 22.95 s, outbound-local 10.82 s.
TCP stress uses twelve clients; outbound HTTP verifies `/retry-check` and the
exact local-server body. Logs, original failures, candidate fixture correction,
source diff and source/artifact hashes are under `build/review/tcp-retry/`.
Documentation/link and whitespace checks pass. Earlier storage fault matrices
remain dated evidence; no physical adapter/native AP acceptance, Actions dispatch
or PR merge is claimed. PR182 remains draft.


## TCP peer-window ordering and persist recovery — active scope (2026-10-28)

Continue PR182 from `1d1e106a`, integrating main `45b8647a` through PR234
(two device-evidence documents only). Audit stale window advertisements, original
segment sequence after overlap trimming, probe responses after a lost reopening
update, and responsive versus silent zero-window peers. Scope: network core,
packet/timer regressions, Makefile and current guides. PR19 `52e47a10` remains
separate Wi-Fi work. Air6,1 `c9639988` has opt-in coordinated-C3 diagnostics beyond
main; no network-core overlap and no native qualification is implied here.
Next checkpoint: original-source failures, bounded fixes and matched host/VM
validation. Keep PR182 draft; no Actions, native install or merge is planned.


### Peer-window/persist result

Integrated main in `82aecaf5`. Corrected stale window publication (including
original sequence after overlap), invalid passive-handshake mutation, ineffective
probes and premature timeout of responsive zero-window peers. Silent peer and
local close bounds remain. The 38-mode fixture includes a two-endpoint lost-update
exchange with refused probe send and sequence wrap. Evidence is under
`build/review/tcp-window/`; see the [TCP audit](../tcp-lifetime-audit-2026-10-28.md).
Next bounded question is IPv4/TCP packet-boundary validation, fragment admission
and option/MSS handling. No native C3/adapter or full TCP qualification is implied.


### Peer-window/persist verification

All 38 lifetime modes pass on x86_64/Rosetta and under native ARM64 ASan/UBSan.
Six added modes fail against original network source `1d1e106a`; silent-peer and
close-deadline controls pass. Existing TCP accept, e1000 receive, network
worker/device, process output/lifetime and syscall I/O host gates pass. The
matched build, six generator groups and recursive 372-entry/16-directory image
check pass. The integrated PR234 baseline changes only device-evidence docs.

Seven sequential disposable VMs pass: tcp-ready 11.36 s, tcp-stress 47.87 s, netabi 10.5 s, libuv 10.77 s, threads 30.99 s, lifetime 22.75 s, outbound-local 10.84 s.
Stress uses twelve clients; outbound HTTP verifies `/window-check` and the exact
local-server body. Logs, original failures, the candidate compile correction,
source diff and tested source/artifact hashes are under `build/review/tcp-window/`.
Documentation/link and whitespace checks pass. Earlier storage matrices and
native-device acceptance remain dated evidence; no Actions dispatch, physical
install or PR merge occurred. PR182 remains draft.


## IPv4 admission and TCP options/MSS — active scope (2026-10-28)

Continue PR182 from `811c4685`, integrating main `6cbfedab` through PR237.
Audit fragment admission, packet/header boundaries, TCP option lengths and
negotiated/default MSS. Scope: network core, host packet regressions, Makefile
and current network/audit docs. Main adds quiescent-I/O fairness, isolated AP C3
diagnostics and device evidence; rerun affected host checks with matched images.
PR19 `7ac6b0e6` remains separate Wi-Fi work without net.c overlap. Air7,2
`4f1ca2a1` records a bounded desktop-worker follow-up; preserve its ownership.
Next checkpoint: directed original-source failures, bounded fixes and sequential
host/VM checks. PR182 stays draft; no native install, Actions or merge is planned.


### IPv4/TCP parser result

Integrated main in `57d8f80a`. Refused fragments/reserved IPv4 flags before
transport dispatch, validated TCP option lengths before mutation, and added
negotiated/default MSS transmit caps with SYN/retry advertisement. Forty-six
modes include six original-source failures and two boundary/unknown-option
controls. Evidence is under `build/review/tcp-parser/`; see the
[TCP audit](../tcp-lifetime-audit-2026-10-28.md). The next bounded audit is UDP/ICMP
receive validation, datagram queue pressure/truncation and endpoint lifetimes.
Native-device results remain owned by their machine records.


### IPv4/TCP parser verification

All 46 lifetime modes pass on x86_64/Rosetta and under native ARM64 ASan/UBSan.
Six added modes fail on original network source `811c4685`; packet-boundary and
well-formed-option controls pass. TCP accept, e1000 receive, network worker/device,
process output/lifetime and syscall I/O host gates pass. The integrated baseline's
I/O scheduler/fairness, AP receipt/owner/C3 parser and lifecycle-wait gates pass.
The matched build, six generator groups and recursive 372-entry/16-directory
image check pass.

Eight sequential disposable VMs pass: tcp-ready 11.38 s, tcp-stress 47.84 s, netabi 10.43 s, libuv 10.84 s, threads 40.59 s, lifetime 22.72 s, web-segmented 19.34 s, outbound-local 11.1 s.
Stress uses twelve clients; web smoke includes a segmented static response;
outbound HTTP verifies `/parser-check` and the exact localhost-server body.
Logs, original failures, source diff and source/artifact hashes are retained
under `build/review/tcp-parser/`. Documentation/link and whitespace checks pass.
Earlier storage matrices and native-device acceptance remain dated evidence;
no Actions dispatch, physical install or PR merge occurred. PR182 remains draft.


## UDP/ICMP validation and endpoint ownership — active scope (2026-10-28)

Continue PR182 from `950a4ee0`, integrating main `2c34a460` through PR238
(desktop lifecycle-worker/capture changes). Audit UDP lengths/checksums, bounded
queue overflow and truncation, zero-length datagrams, ICMP echo validation, bind
identity, blocked-send/receive close/reuse and inherited endpoint ownership.
Include libc datagram recvmsg behavior if directed tests confirm a mismatch.
Scope: net.c, socket adapter/headers as needed, host/guest regressions, Makefile
and current guides. PR19 `7ac6b0e6` remains separate Wi-Fi work; main contains the
Air7,2 worker changes and Air6,1 C3 evidence. No network-core overlap was found.
Next checkpoint: original-source failures, bounded fixes and sequential matched
validation. Keep PR182 draft; no Actions, native install or merge is planned.


### UDP/ICMP and datagram result

Main is integrated in `300cbcb7`. Corrected ICMP echo checksum/code admission,
UDP ARP-wait endpoint reuse and rebinding, failed-bind cached-port publication,
recvmsg truncation/zero-capacity consumption and short source-address reporting.
Ten kernel and six libc modes include five and four original-source failures
against `950a4ee0`; all sixteen pass with x86_64/Rosetta and native ARM64
ASan/UBSan. Queue/drop, ordinary kernel truncation, blocked close/held-reference
cleanup and empty/OOM controls retain their behavior. The separate 46-mode TCP
suite plus TCP accept, network worker/device, process output/lifetime and syscall
I/O gates pass. Integrated lifecycle-wait, capture and desktop-session checks
pass with the documented Darwin feature/Clang warning accommodations. See the
[datagram audit](../datagram-audit-2026-10-28.md).

The matched build, six generator groups and recursive 372-entry/16-directory
image check pass. Eight sequential disposable VMs pass: tcp-ready 10.88 s, tcp-stress 47.35 s, netabi 9.87 s, libuv 10.18 s, threads 30.22 s, lifetime 23.09 s, web-segmented 18.72 s, outbound-local 10.6 s.
The guest confirms the new UDP netabi marker; outbound HTTP verifies
`/datagram-check` and the exact localhost-server body. Logs, original failures,
source diff and source/artifact hashes are retained in `build/review/datagram/`.
Documentation links and whitespace checks pass. PR182 remains draft; no Actions,
native install or merge occurred. PR19 `7ac6b0e6` retains independent Wi-Fi scope.
Earlier storage/native evidence remains dated separately. Continued tracing
reaches shared ARP/DNS query ownership and connected-UDP peer filtering/libc
close-reuse; directed overlap/filter tests are the next bounded checkpoint.


## Resolver and connected-UDP ownership — active scope (2026-10-28)

Continue PR182 from `c43a1749`, integrating main `4ae360ef` through PR243.
Audit shared ARP/DNS query state across blocking waits, connected UDP peer
filtering and libc receive/close/reuse and flag restoration. Scope: network
core, socket adapter, directed host/guest regressions, Makefile and current
guides. Main adds desktop pool-drain/scheduler attribution and opt-in read-only
package/platform diagnostics; rerun affected integration checks. PR19 now at
`88a2408a` remains separate Wi-Fi bring-up, without network-core overlap.
Next checkpoint: original-source failures, bounded fixes and sequential matched
validation. PR182 remains draft; no native install, Actions or merge planned.


### Resolver and connected-UDP ownership result

Integrated main `4ae360ef` through PR243 in `9f427171`, preserving both appended
Makefile test groups. ARP waits now consume only their own target's cached
mapping; unknown opcodes cannot update the cache. Native DNS holds one owner
through ARP/retries/completion, refuses overlap with `SRV_ERR_AGAIN`, checks the
configured source server, and releases on exit/failure/success. UDP receives share
connected-peer filtering and support unconnected recv; pseudo-slot generations
prevent close/reuse from redirecting retries or flag restoration. See the
[datagram audit](../datagram-audit-2026-10-28.md) for contracts and limits.

Thirteen query and twelve libc modes pass on x86_64/Rosetta and native ARM64
ASan/UBSan; eight and nine respectively fail against original source `c43a1749`.
The prior 46 TCP and sixteen datagram modes pass normally and under sanitizers.
TCP accept, network worker/device, process output/lifetime, syscall I/O and
lifecycle-wait pass. Integrated package/platform diagnostic, PCI, tool timing and
file-pool host checks pass. The matched build, six generator groups and recursive
372-entry/16-directory image check pass.

Eight sequential disposable VMs pass: tcp-ready 11.28 s, tcp-stress 47.76 s, netabi 9.95 s, libuv 10.63 s, threads 40.41 s, lifetime 23.1 s, web-segmented 19.21 s, outbound-local 10.94 s.
Netabi confirms connected filtering/unconnected receive as well as the earlier
truncation/queue group. Local outbound HTTP verifies `/query-check` and the exact
body. Original failures, final logs, candidate diff and tested source/artifact
hashes are retained under `build/review/query-ownership/`. Documentation links
and whitespace checks pass; PR182 stays draft. No Actions dispatch, native
installation or merge occurred. PR19 `88a2408a` retains independent Wi-Fi scope.
Continued tracing reaches DNS question/answer identity and compressed names,
libc resolver source/error handling, same-live-FD flag isolation and TCP
connect/accept publication after close/reuse. These need directed tests next;
full DNS/network and arbitrary SMP conformance are not claimed.


## DNS parsing and socket call ownership — active scope (2026-10-28)

Continue PR182 from `4cef0949`, integrating main `46b60b24` through PR246.
Audit native/libc DNS response identity and compressed names, per-call
nonblocking isolation and TCP connect/accept close/reuse. Scope: shared bounded
DNS parsing, network/socket adapters, a native nonblocking socket I/O entry if
needed, pipe nonblocking helpers, host/guest tests and current docs. Existing
syscall interfaces remain available; rebuild matched kernel/libc if adding the
new entry. Main adds clock-only logging and opt-in diagnostic corrections;
rerun their affected host gates. PR19 `5556641f` retains independent Wi-Fi scope.
Next checkpoint: original-source failures, focused fixes, sequential matched
verification and draft PR update. No Actions, native install or merge planned.


### DNS parsing and socket call ownership result

Main `46b60b24` through PR246 is integrated in `39210341`. Shared DNS parsing now
validates question/response identity, complete packet extents, bounded compressed
names and relevant A/CNAME answers. Libc retains immutable retry bytes, filters
the configured UDP peer, rejects truncation and maps native resolver contention
to EAI_AGAIN. MSG_DONTWAIT uses new per-call syscall 155 without shared flag
mutation, including UDP sends and pipe-backed socketpairs. Connect/accept
revalidate pseudo generations after waits/restarts; native accept retains a
CLOEXEC listener duplicate and captured options. See the
[DNS/socket report](../dns-socket-audit-2026-10-28.md) for limits and ABI details.

Forty-six parser cases, seventeen libc modes and the syscall dispatch matrix
pass on x86_64/Rosetta. The parser/libc and prior UDP/query matrices pass native
ARM64 ASan/UBSan; syscall dispatch uses x86_64 sanitizers for its inline assembly.
Original `4cef0949` fails fifteen kernel-parser and seventeen libc-parser modes;
fifteen of the seventeen initial socket modes differ, including the new
raw-accept descriptor-pressure contract. Stream modes additionally verify signal
checkpoints and EPIPE preservation. The prior 46 TCP modes pass normally and
under sanitizers. Pipe pressure/flags, TCP accept, network worker/device, process
output/lifetime, syscall I/O and lifecycle-wait pass. Integrated package/platform,
clock/clock-app, workspace-log and PCI gates pass. Matched build, six generator
groups and recursive validation of 372 entries in 16 directories pass.

Eight sequential disposable VMs pass: tcp-ready 10.88 s, tcp-stress 47.74 s, netabi 10.32 s, libuv 10.21 s, threads 40.5 s, lifetime 23.54 s, web-segmented 18.84 s, outbound-local 10.51 s.
Netabi confirms signal delivery, per-call flags/alias/pressure/recovery and both
earlier UDP groups. Local outbound HTTP verifies `/dns-socket-check` and the
exact `srvros-local-outbound-dns-socket` body. Resolver malformed-packet and
close/reuse schedules remain deterministic host evidence, not VM concurrency
claims.

Final source and image hashes, original failures and logs are retained under
`build/review/dns-socket/`; intermediate candidate runs are retained separately
from the final image. PR182 remains draft. No native install,
Actions dispatch or merge occurred. PR19 `5556641f` remains independent Wi-Fi
work. Continued tracing reaches resolver retry/deadline policy, duplicated
pseudo-socket peer/options state and remaining native-FD I/O continuations;
these need separate directed coverage before claiming a broader socket profile.


## Modular desktop overhaul — 2026-11-02

Scope: `overhaul/modular-desktop` from fetched main `74d38d59`; split native
widgets, desktop applications and ports into pinned repositories, update build
references, then shared widget and compositor appearance. PR19 retains unrelated
USB Wi-Fi work; no other open PR was found at inspection. This host runs local
builds and sequential disposable QEMU checks only. No physical boot, Actions
dispatch or device-acceptance expansion is planned. Next checkpoint is a matched
submodule build and recursive clone before theme implementation.

### Modular desktop verification result

Runtime source `e65e5938`; SrvrUI `4fdf91a`, SrvrApps `d386386`, SrvrPorts
`0494ae2`. Public repository creation, recursive clone and clean full build pass.
All upstream pins and port source hashes are retained. Full desktop/widget/I/O
host targets pass with the Darwin wrapper, plus theme ASan/UBSan, Python host
and boundary checks. The application workflow and compositor VMs pass, including
file readback and abrupt-owner console recovery. Final 1440×900 desktop and
widget-state images were inspected; disposable VMs stopped.

Evidence and limitations: [repository milestone](../repository-organization.md),
`build/review/modular-desktop/`, `build/review/desktop-apps/` and
`build/review/desktop-1280x800/`. This supersedes no physical acceptance. OS branch
awaits integration review; no main merge or Actions dispatch occurred. Next:
review the published submodule integration; application/port work can branch
from these documented boundaries.


## Glass and global appearance — 2026-11-02

Continuing `overhaul/modular-desktop` from completed `3b286e0`, main `74d38d59`.
Scope: SrvrUI resolver/glass primitives, compositor chrome and ordered presentation,
shared preference protocol/runtime, SrvrApps Appearance controls and live updates.
Required evidence is matched host/build and sequential VM checks with real images.
PR280 owns this work. PR278 `f11cbf8` overlaps desktop/application dispatch files
for Open With and descriptors; preserve that separate implementation at integration.
PR252 `badfeb3` owns process/I/O kernel audit work; this milestone changes no kernel
or framebuffer driver. PR19 retains USB Wi-Fi work. No physical trial or Actions.
Next checkpoint: host regression suite and live theme/persistence VM checks.


### Glass/theme verification result

Runtime `db89892768c34dd7c79e9b37ad1f8207806fe43d`; published SrvrUI `df2e311`,
SrvrApps `e4b9235`, unchanged SrvrPorts `0494ae2`. Matched full image build and
complete desktop/widget/I/O host targets pass. Native ARM64 ASan/UBSan theme
blending/clipping passes. Dynamic preserved-buffer old/new window drag and lower
client-content changes match fresh full rendering for all three glass levels.
Opaque-body culling matches the unculled oracle, including randomized overlap,
small/stale caches and 128-window stress. Composition completes before any upload.

Final-source application VM verifies existing/new Text selection colors, saved
Teal/Clear appearance and a new desktop process loading it, alongside file and
clipboard workflows. Final compositor VM verifies drag, resize, scrolling/capture,
client death and console recovery. The separate Settings VM passes clock,
wallpaper, pointer controls and config reload; it ran before the final title-frost
visual adjustment, which is covered by final host/app/compositor checks.

Evidence: `build/review/theme-global-*.log`, matched
`build/review/theme-global-manifest.json`, `build/review/desktop-apps/`,
`build/review/desktop-settings/`, `build/review/desktop-1280x800/`, and tracked
[images/provenance](../assets/screenshots/glass-manifest.json). All disposable VMs
stopped. Theme CPU stress cost and lack of physical tear-free evidence are explicit
in [the theme contract](../desktop-theme.md) and [driver plan](../display-presentation.md).
No native install, Actions dispatch or main merge. Next: PR280 integration review;
no further work is required for this scoped theme/presentation investigation.


## QEMU display transport probe — active scope 2026-11-03

Branch `device/apple-silicon/virtio-display-probe`, stacked on completed UI
`0b6b5e53`; fetched main remains `74d38d59`. The user requested proceeding toward
the remaining display work. QEMU is the initial target in this workspace.
Scope: boot-only opt-in VirtIO GPU probe on a separate modern PCI device, bounded
capability/queue/fence validation and safe reset/DMA retirement. The inherited
standard VGA display remains the boot/desktop owner; there is no scanout handoff.

Inspecting PR278 `f11cbf8`, PR252 `badfeb3`, and PR19 `71e7d4c` found separate
app-dispatch, kernel/process/I/O, and Wi-Fi work. This implementation uses new
probe files and a small explicit main boot-token hook; it does not alter syscall,
process lifetime, native Intel or firmware ownership policy. Main integration
must preserve other opt-in captures. No physical trial, Actions or main merge.

Implementation prerequisites: require a unique modern non-VGA VirtIO GPU and
exact inherited framebuffer base match to standard VGA; use validated PCI_CFG
access to confirm inactive device status before BAR sizing/ownership. The probe
runs once immediately after PCI initialization in kernel CR3, maps/unmaps only
that address space, and never consumes the kernel mapping registry (which lacks
a capacity/retirement API). Require reset completion before freeing DMA; uncertain
retirement retains allocations and reports failure. Next checkpoint: host fake
hardware tests, matched build and sequential positive/absent/disabled VM boots.


### Confirmed presentation scope

The user explicitly selected QEMU-first VirtIO presentation. Continue through an
opt-in primary `virtio-vga` backend with two resources, fenced transfer/scanout,
a desktop-owned presentation lease and console recovery. Additive graphics
syscalls and console retirement hooks are now included; preserve PR252's existing
copy bounds/checkpoint and process cleanup behavior. No process lifetime rewrite
or native modeset is included. The probe is an intermediate checkpoint, not the
completed user target. All three probe VM cases passed with a live shell and
nonblank inherited display; local evidence is `build/review/virtio-gpu-probe/`.


### QEMU presentation verified and published

Runtime `a8c21344367883edd07f5ee051caa9edc6cd8308` is locally verified and published
in draft [PR281](https://github.com/PaulMDemers/SrvrOS/pull/281), based on PR280's
UI branch. The final matched build and kernel/framebuffer image hashes are in
[the presentation manifest](../assets/screenshots/virtio-manifest.json). QEMU
11.1.2 primary scanout passes glass desktop/drag, scrolling, normal console
recovery, abrupt owner termination and reacquisition. The separate transport
harness passes all three opt-in/absent/disabled cases, including a standard VGA
desktop fallback. Final VM runs identify clean runtime `a8c21344`.

Transport/lease, PCI, console, graphics copy/service, I/O scheduler, syscall
cancellation and full desktop/widget host regressions pass. Driver/lease
ASan/UBSan pass. The final review fixes bound partial-copy service intervals and
block staging writes immediately when a failed frame cannot prove reset/restore.
Details and inspected screenshot are in [display presentation](../display-presentation.md).
All test VMs stopped; working runtime is complete for this opt-in QEMU target.
Next is review/integration after PR280, preserving PR252's independent lifetime
work. No main merge, hosted Actions, native modeset or physical acceptance.


### Desktop integration completed — 2026-11-03

The user authorized both merges. PR280 merged as `624e5e8f`; PR281 was retargeted
from the UI branch to `main` and merged as `1c0896e7`. The combined tree exactly
matches tested head `29bd1986`; all SrvrUI/SrvrApps/SrvrPorts pins remain the
published remote main heads. A matched build and the primary VirtIO presentation
VM pass on clean merged runtime `1c0896e7`, including drag, scroll, normal console
recovery, forced desktop exit and restart. Raw post-merge results are in
`build/review/desktop-merge/` and `build/review/virtio-gpu-present/`.

The workspace is being returned to current `main`; no test VM remains running.
Actions and native acceptance remain unchanged. The repository/theme and opt-in
presentation milestones are delivered. Next is an attended visible comparison
of VGA and VirtIO dragging/scrolling, with responsiveness measurements and no
assumption that command fences establish host-monitor vblank.


### VGA / VirtIO smoothness comparison — active scope 2026-11-03

The user authorized the next comparison after both milestones merged. Base is
`bfb6d2a7`; inspected PR278/252/19 retain their separate application/lifetime/Wi-Fi
scopes. This block owns a disposable sequential QEMU comparison harness and
measurement/reporting only. Hold resolution, scale, CPU, memory, source image and
input workload constant while changing the display backend. Reuse the existing
software cursor/frame timers, require actual VirtIO acquisition, and distinguish
software/fenced-completion timing from Cocoa/physical presentation. Inspect the
visible window separately. No native driver change or default-backend change is
accepted without evidence; no physical boot or Actions run is planned.


### Smoothness comparison completed

The user observed smooth dragging with no obvious tearing under VirtIO, followed
by visibly worse dragging under VGA in the 1440×900 Cocoa desktop. Six automated
runs (three per backend, alternating order; two fresh sessions per run) pass
verified 300-pixel drags, reversing scrollbar movement and normal teardown.
Median per-run frame-work means: VGA/VirtIO drag 7.953/14.354 ms; scroll
6.995/16.619 ms. Final scroll pixels match below the menu bar. These whole-session
software samples include startup/menu work and do not measure physical scanout.
See the [report](../display-presentation.md#visible-smoothness-comparison--november-3-2026)
and [manifest](../assets/screenshots/smoothness-manifest.json). No runtime/default
backend changes were made. The full-frame copy cost is an optional optimization
candidate. Automated VMs are stopped; the attended VirtIO desktop is restored for
continued user review using `.local/smoothness-visible-virtio/`.


### VirtIO QEMU baseline — active scope 2026-11-03

The user authorized making VirtIO presentation the QEMU default, reducing its
full-frame copy cost while preserving fenced complete frames, then implementing
input, RNG, block storage and networking. Base is measurement source `d643d2b8`
(PR283) over merged `bfb6d2a7`. PR252 retains independent process/I/O lifetime work,
PR278 app dispatch and PR19 Wi-Fi. This branch owns additive modern VirtIO drivers,
QEMU launcher defaults, GPU dirty-region ownership and focused host/VM evidence.
Keep legacy/native launch paths available; do not alter physical acceptance or
boot/limine.conf/native USB capture policy. Stage and run one matched VM at a time.

Acceptance: damage-aware alternating GPU resources equal full reference frames
and improve measured copy/transfer cost; QEMU defaults exercise the backend with
explicit VGA fallback; VirtIO input delivers keys/releases, motion/buttons/wheel;
RNG, block and network integrate with their existing kernel interfaces and pass
bounded malformed/failure/reset tests plus disposable QEMU positive/fallback runs.
Shared transport requires strict PCI/feature/queue validation and reset-before-free.
Device defaults advance only with their matching end-to-end evidence.

### VirtIO baseline accepted — November 3, 2026

Runtime `986c16e82f19f4da518190b092d84b27df0dc0bf` is clean and published in
[PR284](https://github.com/PaulMDemers/SrvrOS/pull/284), based on measurement PR283.
Its matched rebuild reproduces the accepted kernel SHA-256
`f32535f07875d7e951ec2e0d87613d7ce4008eeea311b832957f74f4e51b486d` exactly.
Submodules remain on their previous published pins; native boot settings and
physical acceptance are unchanged. Actions were not enabled or dispatched.

Verified: protocol host tests and sanitizers; keyboard/mouse, storage, network
provider/worker, graphics/lease/console, scheduler/cancellation and full desktop
host suites; docs checks; three repeated Cocoa damage workloads; two-boot modern
VirtIO VM with PS/2 disabled; explicit legacy launcher; default Cocoa launcher.
The modern VM types in the monitor and Text, saves a document, drags a window,
scrolls Help by a real wheel event, consumes entropy, changes link state,
completes DHCP and 4/4 pings, releases the presenter, flushes/reboots and reads
back its persistent marker. Observed firmware block admission is 15 with reset
proof. No device failures/quarantines occurred in the accepted run.

Copy/transfer volume falls 64–67% in the repeated drag/scroll workloads, while
median draw/present time falls 27–33%; host vblank remains unmeasured. The default
launcher uses VirtIO graphics/input/RNG/block/network; explicit legacy fallback
remains available. See [the driver contract](../virtio-baseline.md),
[measurement receipt](../assets/screenshots/virtio-damage-manifest.json) and
[acceptance receipt](../assets/screenshots/virtio-baseline-manifest.json).

All automated verification VMs are stopped. One attended default Cocoa desktop
from this clean runtime is left open at `.local/macos-vm/virtio-baseline-review/`;
its `current.json` identifies the owned process, disk, sockets and logs. Exit via
SrvrOS → Return to console before closing QEMU. Required work for this baseline
is complete; interrupt-driven queues, tablets and offloads remain optional.

### Active tablet scope — November 3, 2026

User authorized VirtIO tablet support, QEMU default selection, verification of
automatic cursor release, and merge. Branch `device/apple-silicon/virtio-tablet`
is based on freshly fetched main `f3f9a3c2`. Owns the input tablet profile,
normalized absolute pointer queue/ABI semantics, desktop pointer consumers,
QEMU launch defaults and focused tests. PR252 retains process/I/O lifetime work,
PR278 application dispatch, PR19 Wi-Fi; no overlapping driver work was found.

Acceptance: exact endpoints and scaling at supported desktop sizes; no jump on
first full sample or re-entry; ordinary relative devices still work; press/drag/
release and wheel preserved; automatic release on leaving the Cocoa VM window
and re-entry without a release shortcut; clean matched build, protocol/queue/
consumer regressions and VM evidence. Publish and merge after these checks.
Native boot settings, physical acceptance and repository boundaries are unchanged.

### Tablet verification — November 3, 2026

Clean runtime `0779dd72` built successfully and passed input, pointer/ABI,
keyboard and desktop host tests, launcher unit tests, both absolute-tablet VM
modes (1280×800 scale 1 and 1920×1080 scale 2), and the original two-boot relative
VirtIO baseline. All runs match kernel/exFAT hashes in the
[tablet receipt](../assets/screenshots/virtio-tablet-manifest.json).

The default Cocoa desktop is open in `.local/macos-vm/virtio-tablet-review/` and
reports the tablet as its active absolute pointer. First app frame: 4.32 seconds.
The user confirmed automatic host cursor release/re-entry without a shortcut and
outside-release/re-entry without a stuck drag, completing acceptance for PR285.
The former VM was exited cleanly,
with its unsaved blank Text document saved as `/fat/tablet-restart-recovery.txt`
on the retained `.local/macos-vm/virtio-baseline-review/` disk. Submodule pins and
native hardware acceptance are unchanged.

### Active theme profiles — November 3, 2026

User authorized complete Aero-inspired and Aqua-inspired presets, live Appearance
previews, application-wide switching/persistence, and rendering/performance
verification. Branch `device/apple-silicon/theme-profiles` starts at merged tablet
PR285 (`087029b4`). Owns SrvrUI style rendering, SrvrApps Settings, the shared
preference protocol/resolver, compositor chrome and focused tests. PR278 owns app
dispatch, PR252 process/I/O lifetimes, PR19 Wi-Fi; those scopes remain separate.
Retain Silver as the compatible default, accent/glass controls, content state,
input geometry and current device profiles. Extend the existing authoritative
preference path rather than introducing per-app stores. One shared build/VM owner;
publish child repository commits before OS pins. Native acceptance is unchanged.

### Theme profiles accepted — November 3, 2026

Clean runtime `50389359` pins published SrvrUI `89fb6d9` and SrvrApps `d245fe2`.
Full image build and desktop/widget host suite pass, including style migration,
live window/dialog updates and clipped/full redraw equality during drag/scroll.
Both profile and existing Settings/application VMs pass; the compact 280×240
Appearance fix has a focused host test and inspected render. The final matched
profile VM preserves selected Text content, updates existing/new windows, renders
dialogs and menus, drags/scrolls, saves Aqua and restores it after desktop restart.
See the [receipt](../assets/screenshots/theme-profiles-manifest.json) and
[rendered examples](../desktop-theme.md#profile-acceptance--november-3-2026).

The controlled host frame-paint medians are 334/334/283 µs for Silver/Aero/Aqua;
title-damage costs are 121/121/70 µs and cursor costs 4/4/4 µs. No host-vblank or
native-device claim is made. The previous tablet VM and its idle Terminal exited
cleanly, retaining its disk. The new default Cocoa VM is open in
`.local/macos-vm/theme-profiles-review/`, reached its first app frame in 4.37 s,
and shows Appearance with Aero selected. Integration is PR286 with SrvrUI PR1
and SrvrApps PR1; subsequent acceptance commits change documentation only.
No further feature is required for the approved profiles milestone.


### Files recovery — active isolated scope, November 3, 2026

User authorized reproducing and fixing Files mutation/refresh recovery in
`SrvrOS-app-quality`, an independent recursive checkout on `app/files-recovery`
from fetched main `e376669c`. The shared integration checkout and attended review
VM are untouched. This block owns SrvrApps `desktools/files_app.c` and focused OS
host/VM regressions; no widget, ABI, filesystem or worker-lifetime redesign.
PR278 and SrvrApps PR2 retain Open With ownership; their Files/test overlap must
be reconciled before integration. PR252 retains process/I/O, PR19 USB Wi-Fi.

Acceptance: reproduce stale selection and success-notice carryover; keep failed
mutation state from later refresh/navigation; accurately report successful
mutation plus failed refresh; preserve selection/history, keyboard/pointer,
independent windows, Text save/readback and live Silver/Aero/Aqua themes. Run
focused and desktop/widget/IO host checks, matched build and sequential disposable
VM checks in this checkout only. No hosted Actions or native acceptance.
Next checkpoint: failing focused regressions before runtime edits.


### Files recovery verified — November 3, 2026

SrvrApps `3aea2a95` fixes stale selection and success notices after failed Files
operations, tested against OS base `e376669c`, SrvrUI `89fb6d9` and SrvrPorts
`0494ae2`. All seven upstream pins remain unchanged. Failure cleanup is local to
Files: it retires the pending destination/notice, retains the current folder and
history, and distinguishes a completed mutation from its failed refresh. No shared
control, transport, filesystem, ABI or process-lifetime behavior changed.

Both defects reproduced against original SrvrApps `d245fe2`: the focused
`files-host selection` invocation aborted on a wrong selected inode after a
rename collision/refresh; `files-host notice` aborted when Copy verified leaked
into another folder after refresh start refusal. These negative controls are
retained in `build/review/files-recovery/baseline-failures.json`. The fixed tests
cover rename/copy collisions followed by refresh/navigation, refresh start
refusal, I/O failure, invalid listing, worker loss, original selection/history
retention and compound success/refresh-failure feedback.

Verification in the independent `SrvrOS-app-quality` checkout:

- Focused Files regression and ASan/UBSan app fixture: pass.
- Documented macOS `test-desktop test-desktop-io widget-theme-preview`: pass,
  110 PASS records. Added worker-loss cases also pass the focused rerun.
- Full matched image build: pass; recursive revisions/diff hashes are in
  `build/macos-build.json`.
- `TMPDIR=/tmp python3 tools/desktop_files_smoke.py`: pass, including actual
  Rename and Duplicate collision/refresh followed by a Rename prompt proving
  the original source remains selected, cancellation, history and saved bytes.
- `TMPDIR=/tmp python3 tools/desktop_apps_smoke.py`: pass, including Open/Save/
  Save As, replacement cancel/verified overwrite, unsaved cancel, clipboard/cut/
  undo, empty save, document routing, text-size/theme broadcasts and window menus.
- `TMPDIR=/tmp python3 tools/desktop_theme_profiles_smoke.py`: pass with VirtIO
  tablet input, one Files process with independent sibling history/close,
  selected filename retained across live Silver/Aero/Aqua and exact 722/600-pixel
  outer-width resizes, plus existing Text/theme/restart/readback checks. All six
  Files captures and the shared control specimen were visually inspected.

The first theme run also passed; its root-directory selection was offscreen in
the captures. That receipt remains under `build/review/files-recovery/themes-first-pass/`.
The final fixture saves in Home so the selected row is visible at both sizes.
Rare refresh/worker failures use deterministic host injection; they are not
claimed as device-fault VM trials. The Linux-only multi-Files exfatprogs harness
was not run on macOS; the focused sibling/history check above covers this scoped
workflow. No native acceptance or hosted Actions run is implied.

Evidence is under `build/review/files-recovery/`, `build/review/desktop-files/`,
`build/review/desktop-apps/` and `build/review/desktop-theme-profiles/`. All disposable
VMs exited; the shared integration checkout and its attended review VM were not
modified. Implementation and acceptance are complete for this milestone. Next:
integration review, reconciling the Files/test overlap with PR278/SrvrApps PR2;
no merge or broader app-suite work is included.


### Files recovery / Open With integration — active November 3, 2026

The user authorized reviewing and reconciling Apps PR3 / OS PR288 with Open With
without accessing the shared checkout or attended VM. All work remains in the
independent `SrvrOS-app-quality` checkout. Fetched main is OS `adc25965`, Apps
`d54b6cf`; inspected Open With is Apps `ff6c8dec` / OS `7bfa0e47`. Merge those
branches into the owned recovery branches without rewriting published history;
stack the recovery reviews on their Open With dependencies so the final review
diff stays bounded. Preserve PR278's SDK, runtime consumers and original tests.

App hunks merge cleanly; resolve the OS app gitlink to the combined app commit
and retain both Files fixture controls (failure injection and expected launch
app/path). Add explicit collision/refresh/navigation-to-Open-With checks. Verify
the combined host suites, build and owned/refused Open With consumer workflows,
including unsaved Text retention and file readback. A clearly labeled generated
disk fixture mode will permit the existing consumer harness on macOS without
claiming Linux exfatprogs validation. No main merge, hosted Actions, hardware
trial, or PR252 process/I/O / PR19 Wi-Fi work is included.

### Files recovery / Open With integration verified — November 3, 2026

Reconciled the recovery branches with Apps PR2 `efd9dba3`, OS PR278 `1454f9e5`
and main's merged SrvrUI renderer extraction (`5b2bf3c7`). The combined published
app is `4f2f3425`, UI is `76deeb30`, and Ports remains `0494ae2`; all seven upstream
pins are unchanged. Relative to the Open With app branch, only the 18-addition /
6-deletion Files recovery fix remains. Preserve both the failure-injection and
expected app/path fixture controls, the combined app gitlink, and both Makefile
rules: QMP input validation and canonical renderer dependencies. No Open With
SDK, runtime consumer, or existing assertion was removed.

The combined checks prove collision/refresh/navigation recovery followed by
Open With cancellation and captured-source routing, plus successful-copy
selection. The Files VM opens the recovered source in Text, saves it, and checks
both files byte for byte. Owned and refused-dialog lifecycle VMs retain unsaved
siblings, reuse existing Text/Preview processes, exercise default and explicit
handlers with keyboard/pointer input, verify exact file contents and restore the
process baseline. An explicit `--generated-fixture` mode preserves the complete
matched disk and checks generator metadata and offline allocation before/after;
the default Linux exfatprogs fixture remains unchanged. Independent exfatprogs
fsck was not run on this macOS host.

Validation in `SrvrOS-app-quality`:

- Original negative controls remain in `build/review/files-recovery/`.
- Desktop/widget/I/O plus QMP input checks: 112 PASS records; focused Files
  ASan/UBSan, matched full build, Python syntax and documentation checks pass.
- Clean `ebbe54e8` passes the owned Open With, refused-dialog Open With and
  Files action/recovery VMs sequentially with the above app/UI/Ports tuple.
- The first theme run exposed interleaved serial logging: the sibling closed,
  but compositor trace lines split its closure message. The failure log and
  screenshot remain in `build/review/files-open-with/theme-interleaved-failure/`.
  Reuse the existing `desktop_progress_end` matcher, preserving exact application
  bytes and raw offsets. Its four tests and replay of the captured failure pass.
- Clean `2fad3a65` passes the theme VM after that harness-only correction. All
  three kernel/initramfs/disk hashes are identical to the other three VM runs.
  Sibling Files history/close, selected filename, live Silver/Aero/Aqua, exact
  722/600-pixel outer widths, Text, restart and readback remain covered. Both
  chooser forms and all six Files profile/size captures were inspected.

The latest PR278 merge only updated its physical-trial record because its Help
app pin was already an ancestor of the combined app. Main `a89632eb` subsequently
adds Air6,1 design documentation only. Final clean-build identity and matching
runtime hashes are recorded in `build/review/files-open-with/receipt.json`;
the earlier integration round remains under `pre-main-refresh/`. All disposable
VMs stopped. The shared checkout and attended review VM were untouched. No hosted
Actions, native acceptance or main merge is claimed.

Integration preparation is complete for [Apps PR3](https://github.com/PaulMDemers/SrvrApps/pull/3)
and [OS PR288](https://github.com/PaulMDemers/SrvrOS/pull/288). This supersedes the
initial plan to stack both reviews: Apps PR3 targets the Apps PR2 branch for a
recovery-only diff; OS PR288 stays on main because main already contains the
renderer extraction. Merge the Open With pair (Apps PR2 then OS PR278) first;
retarget Apps PR3 to main and merge it before OS PR288. Do not merge recovery into
the Open With feature branch. The child dependency was published before the OS
pin. The reviews are ready for integration review, not merged by this task.


### Edge and corner resizing — active scope November 3, 2026

User authorized implementation, verification and merge. Branch
`device/apple-silicon/edge-resize` starts from fetched main `5b2bf3c7`, including
merged SrvrUI host/render separation PR289. This block owns compositor resize
hit testing, anchored geometry, directional software cursors and focused
host/VM verification. SrvrUI/SrvrApps/ports interfaces and pins are unchanged.
PR278 retains application registry/dispatch work in deskd; PR252 owns lifetime
work. PR288 Files recovery and PR291 awk retain their separate scopes.

Interaction: hover identifies the available resize direction; pressing an edge
or corner does not jump the window; dragging keeps the opposite edge fixed;
release ends capture. Minimum/client maximum bounds and reachable titlebars
remain enforced. Modal parents, maximized windows, overlays and application
controls must not accidentally start resizing. Failed reservations or application
refusal preserve usable prior geometry/content. Cursor changes must invalidate
both old and new pixels, including changes without pointer movement.

Acceptance: geometry and failure/lifetime host regressions, exact partial/full
render comparisons for every cursor, full desktop suite, matched OS build, and
actual Text/tablet resize checks at 1x and 2x with content retained and clean GPU
retirement. QMP tests do not establish host-monitor vblank or physical input
acceptance. The existing attended review VM/disk is preserved; disposable test
VMs run sequentially. Hosted Actions remain disabled. Next: implement and inspect
these transitions, verify the exact candidate, then publish and merge its PR.

### Pinned awk port — active isolated scope, November 3, 2026

User authorized a separate-checkout awk milestone. Base `e376669c`, branch
`ports/awk`, checkout `SrvrOS-ports-awk`; SrvrPorts branch `port/awk` starts at
`0494ae2`. Independent Git/submodule directories, build caches, staging and VM
disks preserve the integration checkout and attended review VM. This scope owns
the pinned One True Awk adapter, image wiring and focused host/guest tests.
PR278 remains application descriptors/Open With; PR252 remains process and I/O
lifetimes, PR19 USB Wi-Fi. The integration chat has been notified. Any shared
libc/kernel defect requires coordination before implementation.

Target: upstream awk `5739fd79bcfc75ba7526773d0cf634521f8aca3c` (20260426)
processes saved CSV in Terminal, writes a report and preserves exact output
after guest disk reopen. Acceptance includes selected unchanged upstream cases,
errors/status, pipe completion, two clean reproducible executable builds, matched
image provenance and existing ports regression. C-locale/ASCII is the initial
case-conversion contract; no full Unicode locale, POSIX certification or native
hardware claim. Keep upstream clean and adaptations under `ports/srvros/awk`.
No hosted Actions or physical boot is authorized by this scope.


### Awk milestone verified — November 3, 2026

Implementation `f563020a` pins published SrvrPorts `5e30ecd`. Two clean full builds
(after removing generated port objects/sources as well as `make clean`) pass.
Both produce awk ELF SHA-256
`4823d7df393bb56797db40f4b2d4f01d7d37ea2201bb26766cb6fda7e0be5963`
and identical preparation manifests/generated text. Kernel and exFAT hashes also
match; initramfs archives do not. This is executable/source reproducibility,
not a deterministic-whole-image claim. Bison 2.3 and the native host compiler
only produce build-time parser tables; target code uses pinned Zig 0.15.2.

The final matched guest run passes real Terminal quoted/multiline CSV reporting,
fields/arrays/regex/substitution/math/random, stdin pipes, subprocess/status,
three unchanged upstream regression programs, error/nonzero status and recovery,
process-baseline restoration, exact offline contents, and second-boot readback.
Guest fsck and offline allocation checks pass on both boots; external fsck.exfat
is unavailable on this host. Existing staged-ports smoke also passes. Host tests
compare two fresh preparations and reject modified source. Docs and whitespace
checks pass. No full upstream-suite or native acceptance is claimed.

The initial fixture run failed because shell quoted-token parsing consumed
backslashes in printf input; all other files/statuses matched. Its disk/logs are
preserved. The corrected fixture pipes a staged file and passes. This shell issue
was reported separately to integration/PR252 ownership and is not changed here.
The first host allocation-check build used a Linux linker flag; rerunning with
the documented Darwin wrapper passes. Failures were not relabeled as passes.

Raw evidence: `build/review/awk/`, final guest `20261103-145438-ov9g6a_o`.
[Portable hashes and screenshot](../assets/screenshots/awk-manifest.json) retain
source identities and limits. All task-owned VMs stopped; integration checkout
and attended review VM untouched. Main advanced to `105077d7` with Air6,1 HDA
work; read-only merge-tree validation reports no conflict, but the tested runtime
remains based on `e376669c`. Delivery is linked draft PRs, beginning with
[SrvrPorts PR1](https://github.com/PaulMDemers/SrvrPorts/pull/1); merge acceptance
remains with integration. No merge or Actions run.


### Awk draft integration reconciled — November 3, 2026

[SrvrOS draft291](https://github.com/PaulMDemers/SrvrOS/pull/291) and
[SrvrPorts draft1](https://github.com/PaulMDemers/SrvrPorts/pull/1) are published.
Main advanced again to `5b2bf3c7` (SrvrUI host extraction). Merge `6d1ae527`
resolves the sole Makefile EOF conflict by retaining both the awk include and
SrvrUI renderer dependencies; it consumes published SrvrUI `76deeb3`. No separate
libc/kernel fix was introduced. The final diff against main is the awk integration.

Two new clean full builds on merged runtime `6d1ae527` pass with identical
generated sources/tool manifests and debug awk ELF SHA-256
`4c51140ea29050172beb4b68a0564a7c1d2442efa5fee3f04df75361749db430`.
The packed runtime awk remains byte-identical to the pre-merge guest-tested one;
the debug ELF reflects relocated renderer source metadata. Kernel and exFAT
images match across these two builds; initramfs archives still differ. Final
matched Terminal, upstream/profile, errors, retirement, offline allocation and
second-boot persistence all pass again; staged-ports smoke passes again.
Integrated guest evidence is `20261103-150115-46mpl5g7`; earlier runs remain retained.
The portable manifest and screenshot now identify this merged runtime. Follow-up
commits change evidence/docs only. Task-owned VMs stopped; review VM untouched.


### Files integration delivery — active November 3, 2026

The user authorized merging the documented dependency sequence: Apps PR2,
OS PR278, retarget Apps PR3 to main and merge it, then OS PR288. Work and all
verification remain in the independent `SrvrOS-app-quality` checkout; the shared
checkout and review VM must remain untouched. Main `c609207b` adds the already
accepted awk integration. Resolve the Makefile tail by retaining QMP input
validation, the SrvrPorts awk include and canonical SrvrUI renderer dependencies;
preserve both host journal entries and main's Ports pin. The merged Open With
prerequisite will receive host/build checks before publication, and the final
merged Files candidate will receive matched host/build and sequential disposable
VM checks. Preserve source-specific evidence; do not enable hosted Actions or
claim native acceptance. No unrelated feature work is included.


### Edge resize verification — November 3, 2026

Runtime `bb7f9b17` passes the full desktop and desktop-I/O host suites, including
anchored geometry, all cursor partial/full redraw states, resize refusal and
capture invalidation. Clean candidate `d0053c89` differs only in harness/docs
and passes the matched build, actual Text/VirtIO tablet runs at 1280×800 scale 1
and 1920×1080 scale 2, plus the existing live theme/profile regression. All eight
edges/corners, no-jump presses, minimums, selection/saved bytes, Escape, modal
blocking (including opening a picker while held), edge release/re-entry and clean
GPU reset pass. Directional cursor and minimum-size screenshots were inspected.

Independent review found and resolved a queued-motion/modal race before final
verification: capture eligibility is checked before each resize, and after the
input batch. Initial harness failures are retained in ignored evidence: a modal
probe hit the dialog, a requested 2560×1600 mode fell back, and scale-2 outward
travel overlapped the dock. Final fixtures target the exposed parent, use the
established display mode, and leave room above the dock; no acceptance was waived.

[Portable receipt](../assets/screenshots/edge-resize-manifest.json) and screenshots
retain source/hash evidence. Raw results are under `build/review/edge-resize`,
`build/review/desktop-resize` and `build/review/desktop-theme-profiles`. Test VMs
are stopped. Merged awk PR291 is now included, retaining both independent scope
records and the published ports pin. The final combined source `84478be4` builds cleanly; kernel and compositor ELF
hashes equal the accepted runtime. Its default Cocoa desktop opens in 4.32 s
and commits a 40×25 corner enlargement to a 762×550 frame. This review VM is
left open at `.local/macos-vm/edge-resize-review/current.json`; the prior review
VM had already stopped and its persistent disk is retained. Required verification
is complete for [PR292](https://github.com/PaulMDemers/SrvrOS/pull/292). Native
acceptance and Actions are unchanged.


### Files integration sequence — November 3, 2026

Apps PR2 merged as `45cbd585`; OS PR278 merged as `c0fa8d90` after preserving
main's renderer/awk rules and edge-resize integration. Both intermediate matched
host/build candidates passed. Apps PR3 was then retargeted to main and merged as
`ae56bf71`; its tree exactly matches reviewed `4f2f3425`. OS PR288 now pins that
merged app and incorporates current main, preserving the Files regressions and
all host journal entries. The theme fixture uses the new outer right-edge halo
and anchored pointer delta, retaining exact 722/600-pixel width assertions.

Next: merge OS PR288 after host/build checks, then verify the actual merged main
with host/sanitizer checks and sequential owned/refused Open With, Files, theme
and awk VMs. Evidence belongs in `build/review/files-merged/`. Shared checkout
and review VM remain untouched; native acceptance and hosted Actions unchanged.

### Files integration delivered and verified — November 3, 2026

The authorized dependency sequence is merged: Apps PR2 `45cbd585` at 20:16 UTC,
OS PR278 `c0fa8d90` at 20:21, Apps PR3 `ae56bf71` at 20:21, then OS PR288
`eaf11488` at 20:23. The actual clean OS merge `eaf11488` was checked out in
`SrvrOS-app-quality` and tested with Apps `ae56bf71`, UI `76deeb30`, Ports
`5e30ecd3` and upstream awk `5739fd79`; the other seven upstream pins are
unchanged. Main's awk and edge-resize work is retained. The merged tree and its
kernel/initramfs/disk hashes match the prepared integration candidate.

Fresh verification on the actual merged source passes:

- Desktop/widget/I/O and QMP host checks: 112 PASS records; awk host smoke,
  Files ASan/UBSan, full matched build and documentation checks also pass.
- Owned and refused-dialog Open With VMs: cancellation, default/explicit routing,
  unsaved siblings, existing Text/Preview reuse, exact saved bytes, restored
  process baseline and pre/post generator/allocation checks.
- Files VM: collision/refresh selection recovery, chooser cancel/reopen, source
  routing through Text, exact source/output bytes and navigation/history.
- Theme VM: selected Files row, independent sibling history/close, all three
  live profiles and exact 722/600-pixel widths using the new outer resize edge,
  plus Text selection, persistence and restart/readback. Both chooser forms and
  all six Files theme/size captures were inspected.
- Awk VM: selected upstream regressions, Terminal workflow, errors, process
  commands, offline byte verification and reboot persistence. This is not the
  full upstream awk suite; independent exfatprogs fsck is unavailable here.

Evidence and exact recursive identities are in `build/review/files-merged/`,
including `tested-build.json`, merge timestamps and the final `receipt.json`.
The previous acceptance captures are preserved under its `prior-acceptance/`;
earlier failing controls and interleaved-log evidence remain retained. Every
disposable VM stopped. The shared checkout and attended review VM were untouched;
no hosted Actions or new native acceptance. Remaining changes in this closeout
are documentation only. The requested integration is delivered and verified;
no further implementation is required for this target.


### Window snapping — active scope November 3, 2026

User authorized Windows 7-style snapping, placement previews, verification and
merge. Branch `device/apple-silicon/window-snap` starts at fetched main
`da0db066`, retaining merged Files recovery/Open With, SrvrUI host extraction,
awk and edge resizing. This scope owns compositor titlebar drag placement and
preview rendering, transaction/capture tests and matched QEMU acceptance.
PR296 retains Air6,1 adoption diagnostics, PR252 lifetime work, and PR19 Wi-Fi.
No submodule, kernel, physical driver or hosted Actions change is planned.

Interaction: drag a titlebar toward a side for half-workarea placement or toward
the top for maximize; show the exact themed target before release. Move away or
cancel to remove the preview. A small drag threshold on an already placed window
restores its prior dimensions under the pointer, while a stationary click keeps
it placed. Preserve original restore geometry across side changes and existing
keyboard Arrange commands. Modal/focus/lifetime changes invalidate capture before
queued input can move a blocked window. Failed placement retains usable content
and geometry through the existing configure/refusal transaction.

Acceptance: geometry and capture/failure host fixtures, exact preview partial/full
redraw equality for all themes, complete desktop suites and matched build; actual
Text/VirtIO tablet preview/snap/restore/cancel/modal/content checks at 1x and 2x,
plus affected resize/theme regressions. The current review VM and persistent disk
are preserved; automated test VMs remain disposable and sequential. QMP evidence
is guest behavior, not new native or physical scanout acceptance.

Implementation `8d9e47fc` passes the complete desktop/I/O host suites, matched
build, snapping and resize VMs at 1280×800/1× and 1920×1080/2×. Preview-only
movement, exact release placement, direct side changes, stationary clicks,
drag restoration, Escape/modal cancellation, selection/save readback and GPU
presenter reset pass. Accepted preview/placement captures and hashes are in
[the evidence receipt](../assets/screenshots/window-snap-manifest.json).

Combined source `db713e6b` consumes merged PR296/main `fa8e503f`. Its clean
build produces byte-identical kernel, initramfs and disk artifacts to the
accepted snap runtime; display-owner, package/platform and CPU receipt tests
pass. Live theme/persistence and offscreen/dock recovery VMs also pass on this
combined image. The old free-drag fixture now releases at x=12, outside the
eight-pixel snap zone. Its macOS fallback uses a generated disposable image
with generator/allocation checks; independent exfatprogs fsck is unavailable.
The final fsck-only branch refinement does not change that exercised host path.

A new attended review VM starts in 4.37 seconds and completes preview/release
to frame 8,52,708,768 with a matching 706×723 Text client commit. It remains
open under `.local/macos-vm/window-snap-review/current.json`; the previous
edge-resize review VM and disk are preserved. Logs are in
`build/review/window-snap/`, `desktop-snap/`, `desktop-resize/`,
`desktop-theme-profiles/` and `desktop-window-dock/`.

[PR297](https://github.com/PaulMDemers/SrvrOS/pull/297) records delivery. The
requested behavior and acceptance are complete; no further implementation
is required. No native boot/install or hosted Actions change.

### SQLite CLI port — active scope November 3, 2026

Branch `ports/sqlite` starts at runtime `0fd0c5fc`. This isolated checkout owns
the SQLite 3.53.1 CLI adapter, static build/image integration and bounded guest
checks for single-connection exclusive-access SQL scripts and CSV import, query,
export and reopen. It depends on the pinned SrvrPorts SQLite amalgamation; the
existing `sqlitedemo` keeps its own engine configuration. WAL, process commands,
loadable extensions and readline are excluded. Full build, host VFS tests, guest ownership/temp/error probe and two-boot CSV
workflow pass. Two clean CLI builds match SHA256
`a23d90c8e8b49f7e36ff996e8cf009eee5ab7537faea6edabbe7a34cfd873b2f`.
Raw receipts are under `build/sqlite-cli-smoke/` and `build/review/sqlite/`;
external fsck is unavailable, while guest fsck and offline allocation pass.
No full-image reproducibility or power-loss durability claim is made;
the integration checkout and existing review VMs are preserved. No physical
boot or native acceptance is part of this scope.


### HiDPI and display settings — active scope November 3, 2026

User authorized native-density 1×/2× rendering, persisted display scale, resolution
selection/switching in Settings, coordination with the UI portability chat,
verification and merge. Branch `device/apple-silicon/hidpi-display` starts at
main `d5822348`; PR297 snapping remains complete. PR301 owns read-only inherited
Intel capture, PR299 Terminal quoting, PR252 process/I/O lifetime, PR19 Wi-Fi.

SrvrUI's separate portability checkout owns renderer/font/widget density APIs.
This integration owns logical-to-physical client surfaces, compositor copies,
presentation, desktop protocol/preferences and Settings; a bounded VirtIO driver
path adds real mode switching. Native and standard VGA remain inherited-mode
only. Existing review VMs and disks are preserved. No native boot or hosted
Actions is authorized by these QEMU changes.

Journey: open Display settings, inspect actual resolution/scale and available
backend presets, select a supported combination, Apply, then Keep or Revert.
The compositor owns a 15-second rollback deadline and client-disconnect recovery.
Only confirmed settings persist; saved-file status is distinct from active mode.
Keep unsaved application state, logical input coordinates and anchored placement.
Resource failure must preserve or explicitly report recovered actual geometry;
uncertain GPU reset retains/quarantines potentially owned memory.

Required evidence: native-density font/clip/damage tests, logical/physical
surface bounds and cache accounting, preference migration, apply/revert/timeout/
unsupported/failure host checks, full desktop suites and matched build, QEMU
resolution/scale switching with retained Text content, restart persistence,
resize/snap/theme regressions and measured memory/presentation cost. Coordinate
published child revisions before OS pins. The implementation and required
verification are now complete; delivery is recorded below.


Implementation `e613f8f0` consumes merged SrvrUI PR3 (`9eaaa74e`) and SrvrApps
PR4 (`edb51dc1`) on integration main `0fd0c5fc`. Its clean matched build and full
desktop/I/O, console/presentation/VirtIO, package/platform and CPU receipt suites
pass. QEMU applies and keeps 1920×1080 at 2×, trials 2560×1440, reverts on timeout
with Alt-Tab held, explicit Revert and Settings close, preserves selected/saved
Text bytes, and restores confirmed settings on a fresh desktop launch. Menus
and clock layout update immediately; overlay closure restores input focus.

Snapping and edge resizing pass at 1280×800/1× and 1920×1080/2×; live theme
changes, persistence and restart pass. Those regressions used the preceding
`b5eb540f` image; the final display-only fixes and integrated diagnostic changes
received the complete host suite and extended display VM. All exact build,
result and capture identities are in the
[acceptance receipt](../assets/screenshots/hidpi-display-manifest.json). The UI
portability chat owns the separately merged logical-canvas/physical-backing API
and native font atlas. At fixed logical size, 2× uses four times the pixel bytes;
the host full-scene sample measured 555/2231 µs at 1×/2×. This is drawing cost, not
a vblank or native latency claim.

The Settings form's control-capacity and trial-visibility defects found in live
verification are fixed and covered by actual host pointer routing. Older review
VMs/disks remain untouched. No physical boot/install, native modesetting or
hosted Actions change. [PR303](https://github.com/PaulMDemers/SrvrOS/pull/303)
records the requested integration; no further implementation is required for
this target.


Final combined runtime `6af9cfda` includes merged Terminal quoting PR299/main
`bfdcab65`. Its 56 quoting host checks, clean matched build and the extended
display VM pass again, including actual saved-document and preference readback
through the updated shell. The renderer, driver and Settings implementation is
unchanged from the preceding accepted run.

A new attended Aero review VM (PID 61610, separate persistent disk under
`.local/macos-vm/hidpi-display-review/`) reaches desktop in 4.38 seconds and
keeps/saves 1920×1080 at 2× through Settings. The native-resolution
[Aero capture](../assets/screenshots/hidpi-display-aero.png) was inspected.
Prior resize/snap review PIDs 85869/6233 and their disks are preserved.


### Terminal quoting recovery — completed November 3, 2026

User authorized reproducing/fixing quoted backslash handling and acceptance in
the independent `SrvrOS-app-quality` checkout, branch
`device/apple-silicon/terminal-quoting`, from fetched main `585ad8e5`. The shared
checkout and review VM remain untouched. Scope: `userspace/sh/sh.c` quote-aware
scanning/argument decoding, focused host/guest fixtures and shell documentation.
PR252 `badfeb37` changes arithmetic overflow and short-circuit evaluation in the
same shell file; it does not alter quoted-backslash handling. Preserve that
separate implementation and verify patch compatibility rather than merging its
broader kernel/I/O work. No cross-task messaging or native acceptance is included.

Acceptance: record failing exact-byte controls before edits; preserve single-
quoted backslashes and double-quoted ordinary backslashes while respecting
escaped quote/dollar/backslash behavior. Exercise inline awk/printf, empty and
spaced arguments, pipelines, redirection and script-file compatibility; run
focused host/sanitizer, matched build, CLI and Terminal/awk guest checks. Keep
existing limits; no general shell-language redesign or main merge is implied.
The original shell fails 27 of 40 focused checks; exact guest bytes confirm
`'left\nright'` becomes `leftnright`. Quote-aware scanners and argument/path
decoding now share one escape rule. Expansion values retain literal quote and
backslash bytes through the later decoder; parameter defaults preserve quoted
word boundaries and store raw assignment values. Expanded commands refuse
capacity overflow instead of silently losing closing syntax. The CLI sed case
now sends one backslash per backreference rather than compensating for the bug.

The focused host suite passes 56 checks with ASan/UBSan. PR252's unchanged
`badfeb37` shell/CLI patch applies cleanly to the corrected source in ignored
fixture storage; 63 combined checks include its arithmetic limits, overflow and
short-circuit behavior. This does not resolve or accept its wider kernel/I/O
conflicts. The shell/CLI patches also apply cleanly in the reverse order.

Clean runtime `d2fdc17d` passes all 482 CLI commands, the shell editing/history
regression, and 35 exact-byte quoting/boundary cases in the actual Terminal.
Keyboard-typed quoting, inline awk and existing program-file regressions,
process retirement, guest fsck, offline allocation checks and second-boot
persistence pass. Documentation links, Python compilation and three CLI-harness
checks pass. Independent `fsck.exfat` is unavailable on this host and is explicitly
skipped. Existing nested parameter/quote grammar limits remain; this milestone
does not claim general POSIX shell conformance.

[PR299](https://github.com/PaulMDemers/SrvrOS/pull/299) contains the reviewable
change. The final documentation head builds identical kernel, initramfs and disk
artifacts to the tested clean runtime. Source identities, recursive pins, hashes,
negative controls and check results are in local
`build/review/terminal-quoting/receipt.json`; Terminal evidence is in
`build/review/awk/20261103-163846-r5l071hz/`. All task VMs are stopped. The shared
checkout and review VM remain untouched; no main merge was performed.

### Terminal quoting integration — completed November 3, 2026

User authorized integrating PR299 and verifying merged main in the independent
`SrvrOS-app-quality` checkout. Current main `0fd0c5fc` adds Air6,1 platform
backing diagnostics and tooling; its Makefile additions combine cleanly with the
quoting fixture. Merge main into the PR branch, preserve both test targets, then
merge the reviewed PR and verify clean merged source with host checks, a matched
build, Terminal persistence and the full CLI suite. Shared checkout and review VM
remain untouched. Prior native-device and PR252 acceptance boundaries remain.

PR299 merged as `bfdcab65716c846645ef80fb7a4c3620308f4e27`. The isolated
checkout verified that exact clean source: 56 quoting host checks, package-audit
and platform-sample C fixtures, 3 package/22 platform/7 backing Python checks,
a matched build, all 35 Terminal quoting/boundary cases, keyboard input,
second-boot persistence, process retirement, guest fsck and offline allocation
checks. All 482 CLI commands and the editing/history regression pass. External
`fsck.exfat` remains unavailable and is explicitly skipped. An independent
read-only review confirmed both Makefile test groups and dependencies survived.

Concurrent PR303 landed before the documentation closeout, producing combined
main `3e9a045f` with Apps `edb51dc1` and UI `9eaaa74e`. After updating those pins
in this isolated checkout, its clean matched build, host checks, 35 Terminal
cases, persistence, all 482 CLI commands and editing/history regression passed
again. The final documentation-only update preserves this combined runtime.
Merged-runtime identities, hashes and results are retained in local
`build/review/terminal-quoting/integration-receipt.json`; Terminal evidence is in
`build/review/awk/20261103-170330-z6kf_bun/` for PR299 and
`build/review/awk/20261103-171352-3ik016sz/` for combined main. All task VMs are stopped; the shared
checkout and review VM remain untouched. Delivered and verified; no further work
is required for this integration target.
## Resolver and socket audit continuation, October 31

PR182 merged into main at `198c6a1c`. Its integration head `d7b2290c`
includes PR251 and retains both the network audit and platform diagnostic
Makefile targets. Storage lease, workspace log, scheduler, power, package,
query and socket host tests passed on the integrated tree. The matched x86_64
guest build and network ABI smoke also passed.

The Apple Silicon host continues on `device/apple-silicon/resolver-socket-audit`
from that merge. First, use the deterministic kernel query fixture to check
whether an answer accepted in the last poll survives the timeout decision.
Check the number of outgoing queries, the answer value, and the ordinary silent
timeout. The next boundaries are libc resolver retry deadlines, peer and option
state across duplicated sockets, and native descriptor I/O resumed after reuse.
PR19 tracks the Wi-Fi device work separately.

The first PR252 checkpoint reproduced both boundary failures against merged
main `198c6a1c`. A valid answer accepted during the last poll or final wait
was discarded when the caller observed the deadline. Checking the published
answer before starting another attempt fixes both schedules. All 15 query
modes and 46 parser cases passed. The two boundary cases, silent timeout and
exit also passed under native ARM64 ASan/UBSan. The matched guest built and
passed the network ABI smoke in QEMU. Logs are in
`build/review/resolver-deadline/`.

## November 2 resolver and socket continuation

PR252 resumes from `6f202ae5` with main through PR271 (`c9235491`).
Scope covers libc resolver polling and retry deadlines, socket state shared by
duplicate descriptors, and read/write continuations across signal dispatch and
descriptor reuse. Directed host fixtures and a matched QEMU guest will exercise
confirmed fixes. The desktop lifecycle and Wi-Fi branches retain their own work.

Implementation and regressions are in `34cb8ca5`. Against main `c9235491`,
six DNS injections failed their poll-budget or retry-count checks. The silent
server control passed. After a UDP connect through a duplicate, the original
descriptor reported `ENOTCONN`. A restarted read issued a second native read
against the replacement descriptor and returned three bytes in the host model.

The candidate passed all 33 socket-call modes, the alias and I/O restart
fixtures, 15 native query modes, 46 DNS parser cases, 12 UDP ownership modes
and 46 event-adapter cases. The new fixtures also passed native ARM64 ASan/UBSan.
The socket-call, alias and restart fixtures cross-linked for x86_64 Linux;
runtime host results came from macOS. Five disposable x86_64 QEMU guests
passed in sequence: netabi, full threadstress, libuv, TCP readiness and TCP
stress with 12 clients. The guest serial logs confirm both UDP deliveries
across duplicate close and that the replacement pipe retained its original byte.
Local logs and original-source probes are under `build/review/libc-socket-audit/`.

The next audit will exercise `SCM_RIGHTS` with a failing first payload transfer
and a surviving duplicate endpoint, including descriptor cleanup on receive
failure. This queue comes from inspection of the separate rights and payload
operations. It has no guest or fault-injection result yet.

## Unix-stream ancillary transfer scope

Starting from PR252 at `4353eee4` with main at `c9235491`, this pass covers
the boundary between pipe payload and descriptor ownership in sendmsg/recvmsg,
including failed writes, receive copyout, alias survival and control truncation.
It touches the process pipe queue, syscall access validation and libc socket
messages. The checkpoint is a matched x86_64 QEMU run with public API regressions.

### Ancillary transfer result

Before `1ff71432`, a guest probe linked to the `4353eee4` libc and run with
its kernel reproduced three failures. A nonblocking send on a full socketpair
left rights for a later write from a surviving duplicate. A zero-byte receive
took the descriptor. Reading a plain prefix discarded the following rights.
The same three public operations passed on the matched candidate. Two more
guest probes passed for peek followed by discard and for invalid output followed
by successful delivery of the original record.

The host process, syscall and libc fixtures passed queue pressure, descriptor
exhaustion, legacy send/receive, interrupted restart, alias replacement, and
copyout rollback cases. Libc passed 54 socket-call modes under ARM64 ASan/UBSan.
The process and syscall fixtures passed x86_64 ASan/UBSan under Rosetta. All
three fixtures cross-linked for x86_64 Linux. Logs, sanitizer output and the
pre-fix guest probe are in `build/review/ancillary/`.

The first full candidate thread suite failed its `dprintf` pipe readback check.
The original test passed both in isolation and on a full repeat. Its single
64 KiB nonblocking read could legally return short or be deferred during storage
I/O. The recorded assertion did not distinguish a read failure from a content
mismatch. Commit `3cad4dc1` handles short transfers in bounded chunks and
reports transfer and content failures separately. Ports, including posixdemo's
socketpair and pathname Unix socket cases, libuv and TCP readiness also passed.

After rebuilding with the test correction, the full thread suite, focused
`dprintf` run and network ABI guest all passed. The next ownership probe is
to close the last external descriptor while a receiving endpoint is held by
its own queue, directly or through a second socketpair.

## Queued socket reference cycles

Starting at `f6d182e7` on PR252 with main at `c9235491`, this pass tests
whether direct and indirect queued rights can exhaust pipe slots after external
close, and whether live receivers can still redeem those rights. Scope covers
process pipe ownership, legacy and atomic rights queues, and host and guest
lifetime regressions. The matched QEMU guest is the integration checkpoint.

While checking pipe-slot reuse, an isolated probe against `f6d182e7` found
that a blocked ordinary read could consume a byte from a newly allocated pipe.
This pass therefore also covers descriptor and slot identity across ordinary
pipe waits, including partial writes. It uses the existing process pipe and
threadstress fixtures alongside the rights-cycle checks.

### Queue lifetime and blocked pipe I/O result

Commit `1c07163e` covers both failures. On the previous guest image, closing
the last external receiver left an unrelated queued pipe writer open in both
the direct and two-queue cases. A duplicate kept the receiver redeemable as
expected. The matched guest passed 80 iterations of each cycle and the
duplicate-delivery check. A deterministic host probe also read byte `B` from
a replacement pipe on the previous kernel. With the fix it returned `EBADF`
and a fresh read got `B`. The public blocked `writev` probe failed against
the old kernel and passed on the matched image, returning its original one
byte of progress and leaving the replacement pipe empty.

The process host fixture exercised all 4,096 directed graphs and external
reader sets for three queues. Separate tests covered inherited descriptors,
pending accepts, interleaved final-file writeback and close, and blocked pipe
I/O across slot reuse. The complete fixture passed x86_64 ASan/UBSan under
Rosetta and cross-linked for Linux x86_64. Process lifetime, syscall I/O,
scheduler I/O, pipe message, socket call, restart, event-adapter, thread
harness and POSIX poll host targets passed. The x86_64 QEMU network ABI,
full threadstress, focused vector I/O, staged ports and libuv suites passed.
Evidence is in `build/review/rights-cycles/`.

The standalone process-lifetime guest failed its orphan-launcher exit check
on both the previous and candidate images at 512 MiB. The candidate also
failed at 1 GiB. Both images passed the preceding 128-child churn and 16
competing-waiter checks. A diagnostic kernel passed the first orphan iteration
and timed out in the second after ten seconds with both the launcher and its
new child present. The cause of the scheduling delay remains open. The serial
transcripts for these runs are also in `build/review/rights-cycles/`.

## Orphan launcher progress and pipe buffer mappings

Starting at `de44716f` on PR252, with main at `c9235491`, trace progress
while the lifetime monitor waits for its orphan launcher. Test scalar and
vectored pipe I/O across mapping changes during a wait. The checkpoints are
the standalone lifetime guest, deterministic pipe tests and a matched QEMU
threadstress run. PR272 also touches I/O admission for directory and PCM
operations. Keep those paths with their existing owner.

### Launcher and pipe mapping results

The failing lifetime trace showed both the orphan launcher and its child ready
while the monitor continued to poll. Commit `1a6b52f5` parks the monitor on
the process exit event and between retirement checks. It keeps the original
ten-second orphan deadline. Three fresh diagnostic boots completed all four
iterations each. The matched production image also completed all four, with
512 sequential child launches, 64 competing waiter pairs, unrelated-process
survival and the PTY check. The trace establishes the missed progress during
monitor polling. It does not identify a general scheduler fairness defect.

Against the previous kernel, separate guest probes unmapped a blocked scalar
reader's destination and a partially completed writer's source. Both panicked
in kernel mode. The fault addresses resolve to the byte copy in
`process_file_pipe_read_mode` and `process_file_pipe_write_mode`. A blocked
`readv` with two one-byte destinations returned one byte when the second
destination was unmapped, but consumed both pipe bytes.

Commit `e1b8ae7a` checks the active mappings before committing a pipe
transfer. In the new guest both reads returned `EFAULT` and recovered the
two original bytes. The scalar writer returned its completed one-byte prefix.
Focused and full threadstress and netabi passed. The process and syscall
mapping fixtures passed x86_64 ASan/UBSan under Rosetta. The Linux x86_64
host fixtures also passed. GCC 16 needed an exception for a pre-existing
`maybe-uninitialized` warning in the process fixture. The Darwin Make targets
passed with warnings treated as errors. The baseline ISO, serial logs and
symbolized fault sites are under `build/review/pipe-mapping/`. The three
diagnostic launcher boots are under `build/review/rights-cycles/diag-park-*`.

## Repository-wide audit and PTY transfer lifetime

Baseline `dc0a3fef` on PR252 includes main through `c9235491`. Inventory
all tracked paths, including test and build tooling, ports, shared interfaces
and documentation. Review source by subsystem and record verification depth
and external dependencies. Start with PTY transfer mappings and descriptor
reuse on both ends. This checkout owns the emulated guest and host checks.
PR272 covers directory EOF and PCM admission and PR19 covers USB Wi-Fi.


### Whole-tree audit integration result

The combined candidate fixes the remaining reviewed syscall buffer races,
including network receives and transmits, file/PCM access and console copies.
Against the pre-change `dc0a3fef` kernel with the new netabi test disk, unmapping
a blocked UDP destination faults in kernel `copy_bytes` at `net.c:282`.
The rebuilt guest returns a fault and preserves the datagram. Invalid peer
metadata leaves all output untouched, and replacing a descriptor while an alias
remains live preserves both endpoints' queued data. PTY tests cover scalar and
vectored mappings, partial writes and both ends of descriptor replacement.

User faults now terminate the affected process. Sysabi checks an unmapped
write, a worker invalid instruction and a delayed fault after the initial thread
calls pthread_exit. Process teardown reacquires storage admission on every exit
entry. Additional fixes cover PMM tags above 8 GiB, ELF and initramfs bounds,
libc allocation/integer parsing, libuv completion/async ownership, utility error
paths, boot payload verification and FAT image sizing.

A full native ARM64 cross-build passed. Nine sequential disposable x86_64
guests passed sysabi, netabi, full threadstress, libc, the local UV bridge,
upstream libuv, process lifetime, CLI and staged ports. Lifetime completed four iterations with
512 child launches and 64 competing waiter pairs. The final isolated Linux
GCC 14 `test-core` run passed all 173 direct targets, including 385 reported
Python unittest cases in 53 groups. The additional 30-case offline namespace
suite also passed (415 cases across the combined run). The expanded user-copy
fixture is included and also passed x86_64 Darwin ASan/UBSan under Rosetta. The
network queue and UV bounds/lifetime fixtures passed native ARM64 ASan/UBSan.
All six ASL fixtures compiled with iasl. Local documentation checks passed 765 inline links.

The first Linux run exposed missing exfatprogs, test fixtures that needed their
host IRQ shim after the copy changes, a missing fixture MAC, GNU feature-test
declarations and a fixture indentation warning. These were corrected before
the successful strict run. The bitmap fixture records that exfatprogs 1.2.9
can report an oversized bitmap clean, and independently checks geometry and
byte-for-byte repair. Current hosted Actions remain disabled. No physical
hardware, recovery media or firmware settings were changed.

Evidence is under `build/review/whole/` and
`build/review/process-lifetime/`. The [coverage ledger](../audit-coverage-2026-11-02.md)
accounts for every tracked baseline path and retains the distinction between
screening, sampled manual review and runtime coverage. The full manual/native
hardware and external-dependency review remains open.

Continued review fixed tracked uACPI root-scope resolution, physical-table error
propagation (distinguishing direct optional denial from required-child failure),
GAS access encodings and map/unmap spans. The rebuilt ordinary AML resource
fixture and full Q35 SCI/worker runtime suite passed, followed by sysabi and
netabi reruns. The local iasl wrapper initially failed before guest launch
because its container mount resolved the macOS `/var` alias inconsistently;
correcting the wrapper path made the synthetic ASL compile. No host firmware
was accessed.

The final shell arithmetic fix covers checked boundaries and parsing of skipped
logical branches. Native ARM64 and Linux sanitizer fixtures pass, and it is
included in the final full host run. Final source code is `e8491549`; later
documentation-only commits do not change these implementations.

The final CLI rerun passed all 491 commands, including exact signed-boundary,
short-circuit and overflow-status assertions. Its post-run filesystem check
reported zero leaks/FAT/errors. The full host transcript is
`build/review/whole/linux-core-173-final.log`; the CLI transcript is
`build/review/whole/cli-shell-final.log`.

The final staged-port guest also passed after the shell changes, with a clean
post-run filesystem check. Its transcript is
`build/review/whole/ports-shell-final.log`.


## Kernel isolation follow-up — 2026-11-03

Scope: independent VMM address-boundary and process teardown review after PR313,
based on merged main `56e1f950`. Coordinated with the filesystem integration
owner; separate checkout and disposable guest only. The confirmed low-level
noncanonical-address alias defect, actual-source regressions, CR0.WP observation
and remaining teardown coverage are recorded in the
[kernel follow-up](../audit-kernel-isolation-2026-11-03.md).


### Fault/writeback teardown scope

Continuing PR317 from `b6a0feb8`: deterministic full `process_exit` coverage
under foreign dirty-writeback admission, worker-fault/initial-thread continuation,
retained descriptions and clean/sticky flush failures. Only this isolated audit
checkout is used; no namespace/ABI integration edits or shared VM operations.

Result: twelve deterministic full fault/exit schedules pass normally, under
Darwin/Rosetta ASan/UBSan and Linux GCC14; both admission/mask negative controls
fail as intended. Focused host suites, kernel build, sysabi and full threadstress
pass. No new production defect confirmed; the exit IRQ operations reuse existing
primitives so the host can observe masking. Details and remaining work are in
the [kernel audit](../audit-kernel-isolation-2026-11-03.md). Task guests stopped.


### Mapping/protection service scope

Continuing PR317 from `327cb50e`: investigate generic mmap/protection/validation
loops under IRQ exclusion. Scope: process.c owner scopes, bounded checkpoints
and repeated tracking scans, with actual-source service/futex regressions.
Separate checkout; filesystem integration owner notified.

Confirmed gaps: generic protection/validation lacked effective service turns,
and failed mmap rollback repeatedly searched tracking without a checkpoint.
The bounded owner/checkpoint and single-pass/suffix-retirement changes pass
strict host and sanitizer fixtures; see the
[kernel audit](../audit-kernel-isolation-2026-11-03.md) for exact scope and results.

The adjacent copy audit also confirmed that unaligned destination copies could
miss byte-modulo checkpoints. Page-chunk counting fixes this, with an offset-17
256 KiB regression and preserved untouched boundary bytes.

Final implementation `4ce73e79` passes the focused host suite, strict Linux GCC14
and Darwin/Rosetta sanitizer fixture, kernel build, Q35 sysabi and full
threadstress. Main `805519b2` is integrated; newer main userspace was not staged
in these retained-runtime kernel checks. Task guests stopped.


### Free-range and allocator scan scope

Continuing PR317 from `8115e7e4`: virtual free-range candidate search, PMM
contiguous-run hints and heap validation scan costs. Preserve first-fit and
poison/tag/IRQ contracts, avoid heap critical-section service windows, and use
deterministic counters/oracles before optimizations. Filesystem owner notified.

Confirmed missed virtual fits and repeated contiguous PMM refusal scans are fixed
without changing first-fit, poisoning/tags or atomic startup eligibility. The
independent range oracle covers 3,072 cases. PMM's repeated fragmentation case
inspects no further bitmap positions after the first scan until free/eviction.
Heap replay retains full validation, about 600.65 million visits per epoch; no
new heap correctness defect or hardware IRQ-latency guarantee is claimed.

Implementation `9a280d23` passes focused host tests, PMM/service sanitizer and
strict GCC14 checks, kernel compilation, Q35 sysabi and full threadstress.
Main `a8e1fca1` is integrated without kernel/shared changes. Guest runtime files
remain the retained PR313 payload, not newly staged profile userspace. The
freed-prefix negative control is rejected by the first-fit oracle. Guests stopped.

Additional mixed-size validation caught cache churn in the initial size-only
optimization before publication. Final `513199d5` retains a shared frontier plus
size-specific bounds and passes 192 allocations across twelve sizes within the
1,248-position budget, the full first-fit oracle, sanitizers, GCC14 and fresh
sysabi/full-threadstress guest runs. The final freed-prefix negative control
fails as intended; this result supersedes the initial cache implementation.

Main `0cba30a1` is subsequently integrated with no kernel/shared delta. Its new
52-case actual-source workspace writeback matrix passes on this audit branch,
confirming fixture compatibility with the independent filesystem work. This is
a compatibility run, not an independent approval of that PR's entire diff.


### Initial allocator and poisoning scope

Continuing PR317 from `89a088eb`: cold occupied-prefix scan groups and repeated
free-range hint maintenance. The new tests reject old byte-only skip cost and
per-frame hint updates; the fix retains exact first-fit, full poison/tag checks
and IRQ exclusion. No workspace/content/close policy changes; filesystem owner
notified. Large poison writes and caller-masked initialization remain open costs.

Implementation `d9b69e36` passes host PMM/heap/service checks, PMM sanitizers and
GCC14, kernel build, Q35 sysabi and full threadstress. Main `4f5edb0e` adds no
kernel/shared changes. Retained PR313 runtime files were used; guests stopped.


### Caller-masked initialization and storage DMA scope

Continuing PR317 from `4107a6f8`: private exec image zeroing service turns and
AHCI pre-publication DMA allocation rollback. No content/workspace/close edits;
filesystem owner notified. Four AHCI OOM sites, init negative control, storage
quarantine fixtures and host sanitizers/GCC cover the bounded changes.

Implementation `01071cfb` passes the focused host suite, AHCI/service ASan/UBSan
and strict GCC14, kernel build, Q35 sysabi and full threadstress. Retained PR313
runtime files were used; all task guests stopped. Broader driver lifetime and
physical reset/removal acceptance remain open.


### Network/input/display DMA and repeated initialization

Continuing PR317 from `fe8e0b69`: E1000 repeated initialization reproduced live
DMA/ring replacement without quiescence. A boot-attempt guard preserves the
recorded success/failure and all existing backing. Four modeled init scenarios,
RX/link and VirtIO net/input/GPU/transport quarantine suites pass; new init
fixture also passes GCC14 and sanitizers. No libc/workspace policy changes;
filesystem owner notified. Broader hardware reset/removal remains open.

Implementation `8db6e2df` passes kernel compilation, E1000 netabi and sysabi
guests with retained PR313 runtime files. Main `1f177761` is integrated without
kernel changes; both appended Makefile test groups were preserved and their
combined init/salvage run passes. Task guests stopped.


### USB/xHCI and native display teardown

Continuing PR317 from `2e304da2`: repeated xHCI initialization wiped retained
controller/device records. One boot-attempt guard and a seeded DMA/worker-state
regression now preserve those identities. xHCI host/sanitizer/GCC checks and
display presentation/native-owner/VirtIO GPU fixtures pass. Native display
ownership remains diagnostic; no physical reset/removal claim. Filesystem owner
notified; no libc/content/workspace changes.

Implementation `68a74cdd` passes kernel build, sysabi/full threadstress and an
additional xHCI+USB-keyboard+tablet guest with two configured devices and passing
sysabi. No guest input injection or native teardown acceptance is claimed.
Display staging retention passes ASan/UBSan. All task guests stopped.


### Command-ring recovery, saturation and USB removal

Continuing PR317 from `c7e03477`, isolated kernel checkout only. Exact command
completion identity and sticky timeout containment prevent false success and
uncertain ring reuse. Host regressions exercise nested submission, wrap cycles,
known errors, timeout/late completion, saturation refusal and storage retention.
No command abort/reset or general physical hot-removal acceptance is claimed.
Filesystem owner notified; no libc/userspace/workspace policy changes.

Normal, GCC14 and ASan/UBSan command/removal fixtures pass; kernel build, xHCI
keyboard/tablet enumeration plus sysabi, and full threadstress pass with retained
PR313 runtime files. Evidence: `build/review/command-ring/`. All task guests
stopped, existing review VMs preserved. Nine known uninitialized-submodule
license targets remain unavailable to the documentation checker.


### Command reset and USB removal/re-enumeration audit scope

Continue PR317 from `7240b5ce` in the isolated kernel checkout. Inspect command
abort/reset preconditions, EP0 failure reuse, root-port removal/reconnection and
late HID events. Planned shared files: xHCI driver/fixtures and audit/testing docs.
Main `1a5a6dee` inspected (no driver overlap); branch integration base remains
`1f177761`. Coordinate with filesystem fault-proof research; no process, libc or
block-driver injection seam planned. Preserve review VMs and retained boot media.

The bounded continuation also covers failed enumeration record allocation:
address/configure failure must retain its slot/context identity before another
root/hub device is admitted. No AHCI/block fault-injection seam edits; filesystem
owner retains the independent dirty-source salvage proof investigation.

Three independent baseline failures reproduce root-removal HID activity, failed
EP0 producer reuse and failed-enumeration record overwrite. Normal/GCC14 and
ASan/UBSan fixtures and kernel compilation pass. QMP keyboard/tablet removal and
replacement on the same ports preserves unconfigured old slots without new
commands; sysabi passes afterward. Runtime reset/successful re-enumeration stay
unsupported pending endpoint/event and provider retirement. Evidence is in
`build/review/usb-recovery/`; no physical acceptance is claimed.

Final rebuilt-kernel QMP removal/replacement/sysabi and full threadstress pass
with retained PR313 runtime files. All task guests stopped; review VMs preserved.
Nine known nested-submodule license targets remain unavailable to link checking.
No current-userspace rebuild, native reset or hotplug recovery acceptance.


### Endpoint/event and provider retirement scope

Continue PR317 from `cd6ec856`, isolated kernel checkout. Inspect xHCI terminal
endpoint errors, event consumers and USB storage/network provider retirement.
Planned source: xHCI driver/network include and actual-source host fixtures;
use existing block invalidation contract without changing block/process/fsync
policy. Main `c90f3522` inspected; integration base remains `1f177761`.
Filesystem owner notified of potential USB cache invalidation fix; their syscall
fsync work stays independent. Preserve review VMs and run disposable tests only.

Three baseline failures confirm cached USB reads after removal, fatal interrupt
rearm and network callback admission after root replacement. Existing block
invalidation now retires the published storage identity/cache while keeping
claims/DMA pinned; interrupt failure is sticky, and network callbacks observe
root identity before admission. The actual-source xHCI fixture now includes
block/cache/claim code and continuous stale-event drain coverage. Normal/GCC14,
ASan/UBSan, storage/ECM/keyboard suites and kernel compilation pass.

Rebuilt-kernel QMP keyboard/tablet removal/replacement plus sysabi and full
threadstress pass with retained PR313 runtime files. No USB-storage VM removal,
physical fault acceptance or complete userspace rebuild is claimed. All task
guests stopped, existing review VMs preserved. Hardware stop/drain, provider
unregister/reference retirement and reclamation remain open. Evidence:
`build/review/usb-retirement/`. Nine known nested license links remain missing.


### Hardware quiescence and retained provider references

Continue PR317 from `e2457b1b` in the isolated kernel checkout. Review xHCI
pre-publication frees and VirtIO reset/stop reclamation, including retained
network callback references. Planned files are VirtIO host fixtures, lifecycle
header comments and audit/testing docs; production fixes only for reproduced
defects. Main `c90f3522` and PR329/330 scopes inspected. No process/syscall,
filesystem, block contract or installer changes planned. Filesystem integration
owner notified; preserve review VMs and use disposable guest disks.

The bounded source/model review found no additional runtime premature-free or
retained-provider callback defect. New VirtIO-net tests retain callbacks during
DMA free and after nested receive-delivery retirement, with reset success/failure,
foreign CR3 and both IRQ states. Shared PCI tests retain queues when reset succeeds
but PCI disable readback fails. A free-before-stop negative control is rejected.
Normal/GCC14 and ASan/UBSan net/PCI tests pass, as do existing VirtIO input/RNG/
block/GPU and xHCI suites. Corrected header lifecycle overclaims only; runtime
header tokens are unchanged, so no new kernel/VM qualification is claimed.
Evidence: `build/review/dma-reclaim/`; nine known missing nested license links.
No task guests started, existing review VMs untouched. xHCI hardware stop/drain,
generic provider-reference release, reset/hotplug and physical acceptance remain
open. PR329 integration remains separately owned and does not overlap this work.


### Terminal xHCI stop/drain and network registry release

Continue PR317 from `72c3af97`. Add a terminal, no-restart xHCI stop with
synchronous-call admission/ownership, verified controller halt and bounded event
drain; retain all DMA and block/diagnostic identities. Add generic network
registry retirement that blocks new callbacks and reports when in-flight
references have drained, preserving selected identity/metadata without failover.
Planned source: xHCI/network registry, monitor diagnostic, headers, tests/docs.
Main `10890eed` inspected; PR329 merged independently, PR330 installer work is
separate. No process/syscall/block/installer changes. Preserve review VMs.

Implemented terminal `xhci_stop`/`xhcistop`: ownership/CR3 checks, closed admission,
synchronous caller references, USB network callback retirement, validated R/S/HCH
halt and bounded event drain/retry. Confirmed old halt helper falsely accepted
all-ones/stale acknowledgements; its regression fails before the fix. Generic
network retirement detaches each registration's callable context after references
drain, preserving owned metadata and tombstones. Multiple registrations sharing
a context must all retire before owner free. All xHCI DMA/records remain pinned
for block/worker/diagnostic references; no reset/restart/failover added.

Normal/GCC14 and ASan/UBSan registry/xHCI fixtures, related VirtIO/block/USB hosts
and kernel compilation pass. Q35 live keyboard/tablet terminal halt twice,
post-halt QMP replug and sysabi pass; E1000 netabi and full threadstress also pass.
Runtime files are retained PR313 artifacts, not a full userspace rebuild. All
task guests stopped; review VMs preserved. Evidence: `build/review/xhci-stop/`.
Nine known missing nested license targets remain. Per-slot teardown, block and
worker reference release, physical acceptance and safe whole-xHCI reclamation
remain open. No PR329/330/332 filesystem/installer implementation overlap.


## Browser signal/context dependency — November 3, 2026

Dedicated branch `device/apple-silicon/browser-signal-context` consumes main
`89c210db` and PR317 `c9f4f306` through merge `af470fff`. The browser milestone
needs real directed asynchronous delivery and interrupted register roots before
JSC startup/GC can be accepted. The audit owner agreed this separate dependency
branch and retains process/VMM/teardown integration review; browser PR310 should
consume the reviewed dependency. The [design proposal](../signal-context.md)
is for ABI/delivery/return review before implementation. No runtime code,
physical work, kernel/SDK build or VM run is claimed by this design checkpoint.
The separate browser checkout owns the demonstrated app.ld TLS correction and
its utility/runtime proofs. Preserve the existing review VMs and all other
owners' device/runtime scopes.


### PR334 approved helper slice

The process/VMM/teardown owner approved only internal unwired context layouts,
explicit ISR mapping, pure validation/record helpers and host tests at design
`d71c254c`. Implemented private 688-byte aligned snapshots, checked red-zone/frame
planning, four-deep owner-checked LIFO/replay refusal and saturating generation
allocation. Strict native host and ASan/UBSan checks pass, including a protected
page immediately after the CPL0 frame prefix. The actual no-SSE freestanding
x86-64 Makefile object compiles with pinned Zig 0.15.2 and isolated caches.
Evidence: `build/signal-context/`. No live process/SDK/API admission or delivery
hook is enabled; the owner has not approved the next scheduler/FPU/copy slice.
The inner syscall `scheduler_user_enter()` must be resolved before any outer
return-hook admission claim. Continue source-level review and primitive tests,
then matched kernel/SDK and JSC smoke. Existing review VMs remain untouched.


The owner independently reran the first helper tests and approved a second
internal unwired slice: `scheduler_observe_user_return()` reports only opaque
current scheduler identities under already-excluded IRQs, matching actual user
CR3, unsafe/kernel accounting state and no I/O owner. Actual-source scheduler
fixtures pass strict x86-64/Rosetta and ASan/UBSan, preserving all existing suites;
new tests cover every specified refusal, initial/worker positives and no output
or scheduler/IRQ mutation. The freestanding scheduler object compiles with Zig
0.15.2. No production caller or live transition/FPU/copy/API change is enabled.
Send the concrete query/tests for review before wiring; saved-FPU proof and
image-generation/action/restart/nested-wait/lifetime gates remain open.

PR334 transition code `fa69b4dc` preserves audited safe-syscall admission and the
unsafe-call handoff while making common CPL3 entry unsafe and the final user
transition singular/IRQ-excluded. Strict/sanitized actual cancellation and full
scheduler fixtures pass, including nested CPL0 and eligible-service/foreign-owner
progress. Fresh kernel plus selected current userspace compile with GNU Make4/
Zig0.15.2 and pass full matched thread/accounting, sysabi and throttled AHCI/USB
cancellation/relaunch/timeout guests. Receipt and exact scope are in
[signal/context verification](../signal-context.md#matched-transition-verification-at-fa69b4dc).
Task guests stopped; review VMs preserved. The source/test result is with the
owner for review; FPU/image/lifetime/VMM copy and public signal admission remain
unimplemented. New lifetime/executable-query packets are design only.


The owner accepted standalone transition evidence and approved an unwired VMM
executable-entry query. Actual all-level permission/root/capability host fixtures,
sanitizers and the freestanding VMM object pass; no production query caller or
policy mutation exists. A separate matched guest actually executes CPUID (NX=1,
Page1GB=0); same-guest QMP readback shows NXE/WP on and SMAP off. Exact receipt and
scope are in the signal/context guide. Lifecycle uses mandatory association
invalidation as the owner's design preference; no binding epoch or FPU/lifetime
implementation is authorized yet. Task guests stopped; review VMs preserved.


### PR334 preparation and worker binding qualification — November 4

Owner independently accepted unwired `vmm_prepare_user_kernel_mappings` at
`439d274d` after source, strict Rosetta and sanitizer review. No live caller or
creation/setter change yet. Lifecycle audit then reproduced foreground worker
spawn corruption on the accepted baseline (worker never returned, status3).
Owner-approved `bfee424f` refuses all user synchronous foreground spawn forms
before effects and preserves detached spawn; it removes only a redundant
preparation-error setter that selected the wrong parent/main binding.

Fresh corrected kernel guest passes all four foreground syscall refusals,
detached load/action failure and successful detached child/wait, with real
FS:0, volatile TLS, XMM15, RSP/canary and refused-redirection absence checks.
Full unchanged threadstress also passes. Fixtures at `d3986f00` pass strict
Rosetta and ASan/UBSan independently: guard/no-effect checks, and real minimal
ELF load followed by forced vector rejection with complete child cleanup and
unchanged parent/modeled worker binding. Exact receipt and limitations are in
[signal-context qualification](../signal-context.md#worker-foreground-spawn-binding-correction).
Task guests stopped; protected review guests preserved. The owner independently qualified the production, guest and both strict/sanitized
host fixtures, including the forced-vector failure.
Checked image/binding/FPU metadata remains design-only, and the last JavaScript
result remains JSC134 without42. Large JSC allocation remains serialized with the
profile owner's proof; no new JSC build started.


PR334 checked-root code `d7466e1c` now replaces creation's void replay with checked
preparation inside one saved-IRQ registry/publication transaction. Owner source/
host review passed independently. Fresh full kernel and matched worker regression,
full threadstress and sysabi/fault-reaping guests pass; task guests stopped.
[Exact qualification](../signal-context.md#checked-user-root-creation-at-d7466e1c)
records the combined receipt and limits. Owner-approved next slice is metadata
image-generation/association and atomic validated tuple wiring only, after root
evidence publication; no FPU proof, assembly, signal API or JSC success yet.


PR334 `fea6bbb1` implements reviewed image-generation and opaque kernel-FPU
association metadata with atomic validated main/worker bindings. Owner source/
host review accepted all20 independently rerun strict/sanitized profiles. Fresh
kernel passes worker TLS/XMM/stack smoke, full threadstress including fork/exec/
main atexit, sysabi reaping and OVMF AHCI/USB contention/relaunch/quarantine.
[Exact scope and receipt](../signal-context.md#image-metadata-and-atomic-user-bindings-at-fea6bbb1)
include retained packaging failures and host-model limitations. Task guests stopped;
review VMs preserved. Final guest qualification is with the owner. No saved-FPU
proof, assembly frame change, public signal admission or JSC success yet. The
installation proof owns the next large resource window; no large JSC allocation
has started. Duplicate task disks preserve independent paths/bytes through APFS
copy-on-write storage sharing; no unrelated artifact was reclaimed.


### PR334 entered-user FPU proof — implementation under review

Owner approved the bounded common-entry witness and typed snapshot/consume
contract in [the review packet](../fpu-user-trap-proof.md), including actual
read-only CR4.OSFXSR/OSXSAVE and EFER.FFXSR proof gates. Implementation changes
only the common assembly reservation/wrappers, adds the excluded scheduler entry
observation and extends its return observation with exact FPU/FS/stack selection.
Direct IRQ entry remains unchanged. No replacement, signal hook or public ABI is
provided. Denied CPU policy grants no proof; this does not repair legacy FPU
behavior under unsupported inherited policy.

Real-FXSAVE strict Rosetta and ASan/UBSan fixtures pass x87/MXCSR/XMM15,
save-before-query, nesting/short CPL0 guard pages, A→B→A, identity/alias/canonical
refusals, consumption/replay and independent unsupported CPU policy transitions.
Critical save/restore functions omit sanitizer prologues; validated operations
remain instrumented. Actual pinned-Zig full kernel builds, and target disassembly
shows save-before-query, integer-only pre-save work, complete proof fields before
publication, and no calls after final restore. Host scheduler fixtures pass.
Evidence is in `build/signal-context/fpu-*-policy-*.log` and
`fpu-policy-codegen.txt`; stable source/codegen receipt and matched main/worker
register/TLS/preemption plus unchanged thread/sysabi/I/O guests are the next
qualification. Source is not yet independently accepted. JSC's latest required
smoke remains134 without42; delivery/return and WTF integration remain required.
Large JSC allocation remains held for the installation owner's resource window.


The entered-user proof at `2a3b1a89` now has independent owner source/host/codegen
acceptance and matched main/worker all16-XMM/x87/MXCSR/GPR/FS/TLS/RSP preservation,
full threadstress, sysabi and OVMF storage-contention regression passes.
[Exact evidence and limits](../signal-context.md#entered-user-fpu-snapshotconsume-at-2a3b1a89)
include host/codegen receipt `881a9b6d…0794` and combined VM receipt
`202b4ee9…c6f1`. Task guests stopped; protected review VMs preserved. Final guest
qualification is with the owner. No replacement, production consumer or signal
ABI/delivery/return/WTF adapter exists yet. Last JSC smoke remains134 without42.
Resource/window request for eventual8GiB JSC build is pending; no large build has
started. Fetched main `f7ec75e7`; no process/scheduler/VMM/FPU overlap since the
recorded integration base was found, and main was not merged.


The owner independently accepted all final `2a3b1a89` guest receipts, closing
snapshot/consume qualification. They approved the separate
[private restore contract](../fpu-private-restore.md) with explicit successful-
hardware-sample validity and repeated-init failure handling. Its private helper
and initialization/operation fixtures are implemented; strict Rosetta and
ASan/UBSan profiles plus full target kernel/codegen pass. Source is being sent
for independent review before matched regression guests. No production caller,
signal/action/copy/public ABI or WTF change is included. The user target remains
incomplete; large JSC resources/window are still pending.


### PR334 signed thread-ID exhaustion correction

The process owner assigned exclusive process_thread_create_impl ownership for a
reproduced counter defect. Actual-source ordinary/private route negative controls
at the previous process code both publish one active worker and return
-9223372036854775808 when next_thread_id is INT64_MAX+1. Retained baseline source,
fixture and logs are in `build/signal-context/thread-id-negative-control/` and
`process-thread-ids-baseline-*.log`. The bounded correction validates the positive
signed range2–INT64_MAX under saved IRQ exclusion before slot/TLS/allocation,
permitsMAX once, retains exhaustion and returnsEAGAIN unchanged afterward.
No image-reset, signal or unrelated admission change is included. Ordinary and
private actual-source tests cover0/1/MAX/MAX+1/UINT64_MAX, successful real modeled
TLS mapping/publication atMAX, subsequent exhaustion with a free slot, complete
parent/allocation/publication preservation and both inherited IRQ states. Strict
Rosetta and ASan/UBSan pass; existing service suite and target build are being
checked before independent source/host review. No guest boundary-ID claim yet.
Session scope163 is reserved by the separate runtime owner; PR334 allocates no
signal syscall number and does not edit that owner's lifecycle hooks.


Owner accepted final `c27d018f` restore qualification (receipt `377c5a80…ca224`),
including all14 source/host/codegen and24 combined plus4 nested guest hashes.
The private helper is real-FX host-tested and remains unwired. The separate
thread-ID candidate `783c4eb8` now also passes normal main/worker register/TLS,
full threadstress and sysabi guests. Boundary counters remain actual-source
host-tested only. Final thread-ID review/qualification is with the owner.
The frame-copy policy is revised at `1b571126` with strict control/PTE/PAT/
MAXPHYADDR policy, owned current32-frame kernel-stack source, producer/retirement
and physical alias constraints; no copy implementation is authorized yet.


### PR334 owned user-frame copy — internal implementation under review

The owner qualified signed-ID candidate `783c4eb8` after independent4/4 host
profiles, both baseline negative reproductions and normal FPU/main-worker,
thread/sysabi guests (combined receipt `966e54e3…28df1`). Exact16 accepted source/
artifact files are retained under `build/signal-context/accepted-thread-ids-host/`.
The next owner-approved copy contract is limited to an internal unwired helper,
strict CPU/paging policy and current owned32-frame stack source; no signal hook,
ABI/action code or consume/publication transaction is authorized. Implementing
private VMM preflight/scalar copy, main/worker stack ownership observations and
process tracking uniqueness checks in this branch. A read-only current-proof
validator avoids unnecessary FPU snapshot copying; policy is checked before that
validator's existing kernel-mapping preparation. Duplicate virtual and physical
ownership, including aliases from any other tracked VA, refuse before writes.

Strict/sanitized new VMM, process, scheduler, FPU-validator and existing binding
fixtures pass. VMM source/paging/physical aliases use explicit host logical maps;
process fixture mocks final VMM copy/proof and does not claim integration. The
first alias fixture used nonoverlapping physical byte extents; its failed log is
retained, and the corrected overlapping-page case passes. Target build/codegen
and independent review remain pending. The session team owns the current heavy
build/VM window; only bounded source/host checks run here. Host free remains about
3GiB, and the human8GiB/JSC resource question is pending. No new JavaScript smoke,
public signal admission or guest copy-helper coverage is claimed.


Owner independently passed10/10 focused copy-source host profiles at `641e6694`
and verified25 hashes. Maximum65536-record cases now pass strict/sanitized too:
valid targets near the end and late duplicate VA/physical records. The current
worst two-page scan is262144 record visits with IRQs excluded; latency is unmeasured
and must be qualified before any production caller. The optional separate test
kernel is approved only with fixed bounded serial failure output/scalar record
and read-only timing; normal kernel remains separate, no signal integration.
The session team still owns the heavy build/VM window after merging scope163;
its finite graphical proof is running externally. Future integration must retain
qualified image/FPU invalidation and session-detach ordering.


November4 PR334 copy prerequisite: the session owner released the heavy window.
The isolated test-kernel build preserves all129 normal artifacts. Debugging the
first admission proved INT3 #GP (test-only DPL3 gate corrected); the second
refused inherited HHDM upper USER1/supervisor leaf. Owner-approved effective
supervisor checking now passes strict Rosetta/ASan+UBSan permission matrices,
old-gate negative control and real main/worker private copy guest at65536 tracked
pages (911us helper-only max-count sample; earlier small-count1664us, no hard
bound). Normal FPU/thread/sysabi guests pass. Public signal delivery/return and
JSC smoke remain incomplete. The8GiB JSC disk question is still pending; only
an inactive duplicate toolchain accidentally downloaded by a build prerequisite
was reclaimed, preserving the pinned browser Zig toolchain and all other VMs.


PR334 internal signal-state follow-up adds coherent SIGUSR1 descriptors, four
private records per main/worker, strict image/TID/scheduler identity, rollback,
INFO exclusion from cooperative consumption, active-record fork/exec refusal
and retirement before reuse. Pure/process/lifecycle + existing regression
fixtures pass26 strict/sanitized profiles; a target audit found main pthread_exit
needed explicit IRQ save before invalidation/clear, now corrected with affected
four profiles and fresh normal FPU/thread/sysabi guests passing. Target module
has no SIMD/x87. Static process-array cost is1,764,352B including alignment.
Owner review continues; no public signal ABI, async delivery, sigreturn or new
JSC success. Next review must fuse all prevalidation before user copy with an
infallible private/FPU/live-frame commit and complete private-storage aliases.


PR334 fused private-operation follow-up passes host/source/target review and
first/expanded private guests. Timer vector32 delivers to pure main/worker loops;
all GPR/FX/red-zone/FS/TLS/RSP and allocated R15 pointer restore despite destroyed
public snapshots, including DF clear/restore. Main/worker depth4 retains a fifth
pending signal until unwind. Genuine65536 two-page760B prepare/copy/commit sample
is961us (emulated PM interval, no hard/full IRQ-off bound). Independent review
found raw return-mask restoration stranded unblocked defaults; staged generic
default-fatal/ignored/caught handling and explicit prepared exit outcome now pass
main/worker rollback tests. Normal FPU/thread/sysabi and OVMF storage contention
pass; expected injected timeout/quarantine is retained, original ISO/review files
restore. All130 normal artifacts remain isolated. Cumulative audited stack bounds
are12207/10991B vs128KiB, with actual function-body equivalence. Exact first and
expanded guest source/raw evidence survives distclean in workspace .local.
Public ABI/libc/atomic suspend and WTF integration remain incomplete; JSC still
has no new required-success42. Next public flag subset/ABI design under review.

PR334 exec follow-up reproduces retained pending defaults entering a new image:
the old normal kernel reaches a forbidden sentinel (status90), and retains
default-ignored CHLD/WINCH (status91). The corrected final exec boundary evaluates
the committed dispositions/mask under IRQ exclusion through exit or user entry.
Its normal-kernel guest exits138 before the fatal sentinel; the ignored case
exits0 with CHLD/WINCH cleared and blocked USR2 retained. Both old/new guest runs
also pass main/worker register preservation and stop cleanly. Eight strict and
sanitized actual-source lifecycle profiles include failed-exec rollback and an
earlier TERM retaining priority over lower pending defaults; target compile/link
pass. Explicit native exec default/mask attributes remain unqualified. Frozen
receipt `d6f39053008cdbd8183988a860946657fe448c868944ecda0a3e9f1feda67dc6`
is retained outside distclean in the task-owned APFS build volume. Public signal
implementation remains under owner design review: userspace counters cannot close
the confirmed internal polling/retry gap, so kernel-bound logical I/O admission
and atomic temporary-mask waiting must be reviewed before libc/WTF integration.

The separately reviewed GOT-before-TLS linker correction from browser26e9e78f
is now qualified in this dependency checkout. Both legacy negative ELF layouts
describe only8/16 TLS bytes and fail coverage; the corrected layouts cover the
actual2148/2164-byte zero/initialized TLS and place the real8-byte GOT first.
The normal exec-corrected guest passes both main/worker TLS/GOT variants and
register preservation, then stops. Source, link inputs, ELF layouts and raw guest
logs are frozen outside distclean; receipt
`8ce57965d33a6c4ce81682793cda0ea1ed58becea5d250934ea2154f778dd7f4`.
This is linker/fixture qualification, not a newly rebuilt SDK/ICU/JSC claim.

PR334 raw CATCH-to-DEFAULT correction now selects pending defaults process-wide,
including an unblocked peer when the caller blocks that signal. Preparation
chooses eligible local before shared, lowest live owner-matching publicTID, and
preserves an earlier fatal cause. Inactive/all-blocked pending stays; IGNORE and
CHLD/WINCH DEFAULT retain their existing discard semantics. Expanded actual-source
strict/sanitized matrix and12 state/delivery/lifecycle regression profiles pass;
target compile/link pass. The old normal guest reaches sentinel90 in all four
USR1/USR2 × peer-local/shared cases; the fix terminates138/138/140/140 before all
sentinels, with main/worker register preservation0 and both guests stopped.
Frozen95-file receipt:
`47c5a5d9b4039c5d31bbfb444f9a5388c9f23178f4f422add0d8b0a47c96ee54`.
Owner review separately reproduced an unwired private INFO|RESET peer-pending
case that still strands a default after automatic reset. That case remains open;
this raw configuration correction does not close it or enable public signals.


The subsequent private RESET peer correction stages exact first-source
consumption and the handler's prospective self-mask before choosing peer defaults.
A separate internal12-object copier protects all ten affected metadata extents,
while the original3-object limit remains. Private committed-exit138 goes directly
to terminal cleanup before handler/user resume. Six old forbidden-handler90
controls become138 without handler entry; two current-only duplicate controls
retain one handler then private-return138. Main/worker register/FX/redzone,
nesting+pending recovery and genuine65536 mappings still pass; the nonreset
maximum-mapping sample is936us/vector32, not a RESET latency or hard IRQ bound. Forty reachable actual functions match
inspection code/relocations; cumulative delivery/return bounds12351/10991 are
within128KiB. Current normal raw-default/exec/TLS/thread/sysabi/FPU closure passes.
The first normal harness run failed on a partial serial line; its strict-line
rerun passes and both records remain. Frozen317-file receipt outside distclean:
`fa60ae294d585e5c6ebab3ad2e58e71b468e7d37de939a074f0aab3c3e4aa258`.
Public ABI/libc/WTF review and required no-JIT JavaScript0+42 remain incomplete.

SDK source reconciliation carries the existing browser185db570 threaded C++
lifetime, hyperbolic math/linkage declarations and proof tools/fixtures. Ports
`f88f1bd0` starts at current-main pin d760 and adds55 exact browser overlay blobs,
preserving1,230 other tree entries and newer bc/jq/less work. SrvrPorts draft9
owns that source integration. Imported port-manifest runtime claims are historical
browser-checkout evidence; fresh matched SDK/ICU/JSC verification is pending.
The [current browser checkpoint](../browser-port.md) records that distinction.


PR334 public foundation follows owner-cleared staged source review at37cd7382.
The owner reserved164 CONTROL,165 RETURN,166 SUSPEND and167 SIGNAL_IO; normal
public dispatch remains disabled. Shared wire layouts preserve snapshot688 and
add explicit info64/control96/I/O128; selected state is exactly4032 bytes with
four waits, exact request identity/trap/sequence, logical I/O outcomes and local
guard. Wait/I/O/guard/outcome IDs share one nonwrapping namespace. Bit55 marks
an internal outcome reservation; no handler or user return is allowed before
matching capture or terminal retirement. This is pure state, not backend proof.
Strict and ASan/UBSan state matrices cover nested mask-override/late-completion
waits, sticky I/O interruption, malformed associations, replay and exhaustion.
The native ucontext adapter maps real GP/SP/IP/flags and embedded FX with a
four-deep lock-free TLS marker. Unimplemented getcontext/swapcontext/makecontext
honestly report ENOSYS without mutating outputs. Native host nesting/layout and
pinned Zig object compilation pass; public kernel/libc/WTF wiring and fresh
JavaScript exit0/output42 are still required.


PR334 next experimental source slice stages CONTROL/RETURN/SUSPEND and logical
I/O at the common CPL3 seam. Normal dispatch remains off; a separate guest flag
requires PUBLIC_GUEST_TEST at compile time and enforces a console/simple byte-pipe
and zero-FD wait profile before effects. VFS/PTY/positional/lock/message/network
operations are excluded from that first qualification. Rights are rechecked on
every pipe wake/consume/publication. Raw GETFD/GETFL remains bounded metadata for
admitted descriptors. The kernel/source implements same-ticket wait rearming,
late INFO completion association, captured native completion and dynamic epoll
capture without clearing interruption. The selected state stays4032 bytes.

Independent review closed foundation70ca1894 only. Host modeled fixtures cover
public libc/kernel state, nested waits, descriptor/copy rollback, guarded local
updates, timeout capture, pipe rights refusal and waitpid status formatting.
Normal and experimental kernel plus current SDK/native-context probe link with
pinned Zig. Earlier host compile attempts exposed missing new observer/timing
mocks and renamed-main return handling; corrected attempts and failures are kept.
Actual target code confirms unused RETURN registers zero and sem_post's successful
publishing CAS as its last semaphore-storage access. Transaction-only stack proof
passes; context-sensitive blocking/scheduler callback closure remains under review.
No new public/native guest or JavaScript0+42 result is claimed at this checkpoint.

SrvrPorts8d9b9b7 adds the unbuilt WTF context/handshake overlay and protocol model.
It preserves original GP/SP/IP/FX/red-zone roots, uses per-target ticket/semaphore
phases, bounds uncertain acknowledgements terminally and delays thread publication
until target TLS/TID/stack initialization. The broader network prototype is
preserved in ignored task evidence and excluded from the live implementation.
No physical boot, merge or hosted CI is part of this source qualification.

Owner review of bb201307 found that TTY per-byte eligibility revalidated the
entire user buffer/vector with IRQs excluded. The correction resolves only the
current destination byte from the owned bounded iovec metadata, checks one byte,
and caches that address for the atomic commit. Owned kernel sinks perform no user
walk. Initial syscall validation stays separate. The actual-helper negative
control fails against bb201307; corrected strict and ASan/UBSan checks pass,
including later unmapped vectors, current-byte refusal, NUL and address wrap.
Normal and experimental target kernels relink. The first prepared public guest
is superseded without running; a fresh configuration/evidence review is required.

The owner independently verifies the corrected TTY negative/strict/sanitized
results and the build6 linked target graph. Retained synchronous bounds are
20303 bytes for CALL and22575 for completion/SUSPEND; the conditional named-IRQ
supplement adds1311, giving23886 at completion against131072. This is bounded
probe review material, excluding NMI/MCE, unlisted IRQs and terminal teardown;
final callback/configuration clearance is still pending. Review execution was
interrupted before that final decision. No corrected public guest has started.
The exact corrected prepared receipt is retained on task APFS under
`signal-public-3w5tycef/prepare-receipt.json`, SHA256
`9c7af348811b50b2ac025f1b9a8cca99a7f0023bae90ee01a8774c7131ea13d0`.

The task APFS `source` checkout at5c4b6942 freshly builds SDK/init, threaded
libc++, RTTI, scalar math, pinned ICU79.1, libc++ filesystem, the math supplement,
runtime extensions and C++ controls. Runtime/ICU provenance verification passes;
new guest proofs are pending. Large output, caches and TMPDIR stay on that volume.
SrvrPorts1a30fbe adds an unbuilt actual-WTF main/two-worker suspend/register probe
and verified-profile link adapter. Its intended register/red-zone observations
make no GC-only-root or forced-spurious-delivery claim. No JavaScript0+42 result,
main merge, physical boot or hosted CI is claimed.

The owner subsequently completed the bounded configuration review. Harness
1db6652c requires actual full boot lines proving no supported network device and
no network worker, and rejects an unexpected provider before sending the probe.
The one reviewed diskless guest passes native main/worker GP/FX/x87/XMM/DF/TLS/SP/
red-zone preservation despite public context destruction, then nested temporary-
mask suspend/resume, with full exit0 and following prompt. Boot network guards
pass, owned QEMU31408 stops, and protected review VMs remain alive. The owner
independently binds all input/config/ISO/raw-serial hashes and accepts only this
bounded functional scope, excluding SMP, only-root GC and general ABI admission.

Frozen collection: task APFS `evidence/native-public-1db6652c/receipt.json`, SHA256
`9551e9c9a5e6322eda4ad3fdea0dd7cdf4bf05b234dd9c3fd810bff4f49be18e`;
prepared run `signal-public-7215z728`, prepare SHA256
`1d5c393cf85e05664cc379ab55bcc5a23b27fb05843e10573f9a864630312cd9`;
serial SHA256 `76fb617cdb89f685f56736ab70f96f0e5d45bd478850481956600e3f986d9e94`.
Fresh normal-caps0 dependency guest `source/build/browser-runtime/guest-s8yi9nbf`
passes14 cases including expected134 controls; filesystem `guest-3hgmtf0x` passes
both runs. Both guests stop. Fresh no-JIT JSC with the experimental WTF overlay is
building; JavaScript0+42 remains unpassed.

Host pressure interrupted preparation at1.6GiB. The task's stopped historical VM
artifacts (505 entries) were copied byte/type/mode-identically to a separate task
APFS archive, with their original build path preserved by symlink. Receipt lives
under `.local/pr334-archive-volume/relocation-receipt.json`; existing protected
VMs, disks, checkouts and frozen evidence were not changed. Root free space
recovers above the2GiB reserve; the build volume retains its JSC capacity.

### PR334 actual-WTF failure and retirement candidate

Fresh no-JIT JSC and all three WTF/utility/GC-root fixtures compile and link on
the task APFS source ee207df0/ports e404d84. Owner-reviewed prepared suite
`signal-public-qvdnmbic` passes its boot network guards, then the first WTF case
exits134 after only the main-context marker. Remaining utility, four GC modes
and JavaScript cases are NOT RUN. Owned QEMU11532 stops; the unchanged-ELF
diagnostic also reproduces134 but captures no abort location, times out100s and
stops owned QEMU24675. Original evidence remains frozen. Failure receipt SHA256
`56459c4a9e956f3e6779d4c5f7a80a63543553cdbda155986030252184543b7b`.

The runtime owner independently reproduces an ordinary C++ Running-to-Idle
retirement race. After that chat encounters platform system errors, canonical
implementation ownership returns here; its separate uncommitted candidate stays
frozen. The new companion `signal-retirement.patch` preserves the previously
applied overlay and handler, drains only the matching final controller handoff
before releasing TLS/group ownership, and moves the suspend-count update before
final Idle publication. No kernel/libc/header changes or capability expansion.
Actual-source destructor/resume35 cases pass strict and ASan/UBSan; both valid
posted/consumed schedules fail against the old source as expected. Candidate
receipt `evidence/retirement-canonical/review-receipt.json` SHA256
`362124ed2a22dd8b2bb8d8a2cbbca3f1905906b8cca201d85232336a7b66afc3`.
Owner review, a separate resource handoff, target rebuild and a fresh bounded
guest remain required. No JavaScript42, GC-only-root, normal capability flip,
main merge, physical boot or hosted CI acceptance is claimed.

### PR334 corrected WTF and footprint guest passes; GC control unresolved

At unchanged source7c59ab8e/ports224ed6a, the user explicitly assigns this chat
the remaining exact-binary/configuration signoff after the original owner chat
becomes unavailable. Shared-source acceptance remains the owner's. Review passes
509 frozen files/491 current identities,544 retained functions/1949 named
relocation targets, exact two-object archive delta, and streamed ISO/packed-ELF
identity. Signoff SHA256
`55d9c999a5bf8865c96f5390aae5b12df5e04b1cbb7df95220540985168e07c8`.

The coordinator's separate21-minute one1536MiB/1CPU/noNIC/diskless window runs
prepared `signal-public-nif3a3cs` once. Fresh491-input preflight and both observed
network boot guards pass. WTF suspend/register/extra-signal/startup-retirement
checks pass all four full markers with exit0 in5.75s. Utility/memory footprint,
int128 formatting and Unicode pass with exit0 in0.113s. GC control fails134 in
0.904s after three page-quota messages (count/limit65536). Remaining GC modes
and JavaScript are NOT RUN. Owned QEMU81020 stops, total window19.466s, and the
resource slot is explicitly released. No rebuild or debugger operation ran.

Frozen result: task APFS `evidence/retirement-suite-first-run-nif3a3cs/receipt.json`,
SHA256 `9c4341ab17c9593dc891b4ebba62a4cc30d1c9ad735d44bf1ea4f9e318233628`;
raw serial SHA256
`ddc0752046d916cd01af807b2d3affb27d562938509f71e097d8a706ffce6345`.
The original WTF134 and timed-out/unattributed diagnostic remain historical
failures. The new GC abort is not attributed: pinned JSC shrinks failed aligned
structure-heap reservations, so quota messages alone may be expected fallback.
A source-level initialization/terminal-call-site diagnostic is prepared under
ignored build output, awaiting separate finite build/guest windows. No shared
allocator, kernel quota, mapping/I/O contract or GC-disable change is proposed.
Only-root GC, JavaScript42, general ABI/SMP, main merge, physical boot and hosted
CI acceptance remain unclaimed.

### PR334 initialization diagnosis and strict entropy prerequisite

The bounded initialization diagnostic confirms the terminal GC-control abort at
WTF `crashUnableToOpenURandom`, reached from `JSContextGroupCreate` through VM
construction. The 128 MiB structure-heap fallback succeeds before that abort;
the preceding quota refusals are not its cause. The one-case guest exits134 and
stops. Frozen diagnostic receipt SHA256
`5a7900dfe9ccb726afee5478f7ff4a5a9a99533cc7603959e06091f32329aff3`.
The prior WTF and utility passes remain valid; GC controls and JavaScript42
remain incomplete.

The shared integration coordinator designates PR334 as the canonical branch for
the bounded strict-entropy prerequisite, with the WTF adapter in Ports9. Existing
SYS_RANDOM92 flags0 can use clock/PID mixing and is unsuitable for WTF crypto.
The next change adds a named opt-in provider-only flag and unavailable result,
preserves flags0 and POSIX `getrandom` behavior, and uses existing virtio-RNG or
successful bounded RDRAND only. No new syscall, worker, device, IRQ, quota or VFS
authority is proposed. WTF will use the existing native forwarder, handle short
reads, and fail closed on unavailable/old-kernel refusal or nonprogress.

Before a new guest: review the source contract and actual-source negative/partial
provider tests, preserve exact SDK/header provenance, rebuild matched artifacts,
review the changed CPU configuration, and obtain a separate finite resource
window. The proposed positive emulated profile is `qemu64,+rdrand`; plain qemu64
is the absent-provider control. Neither is physical entropy acceptance. Current
main d930ed3c has byte-identical entropy bodies to this qualified base; final
delivery still requires main reconciliation preserving streaming syscall168.
All earlier compiler/guest resource windows have been released.

The strict entropy candidate passes actual kernel-body/mock-provider and actual
patched WTF/class-header tests in strict and ASan/UBSan profiles (four sequential
compile/runs,3.557s, no remaining process-group members). Receipt SHA256
`36019f604d9bc10355246b9632561e93293c261814356dfc0d22b30da7bb7a23`.
The first adapter compile's unused descriptor warning remains a retained failure;
a SrvrOS-only destructor assertion now verifies the unchanged member stays-1.
Unavailable uses existing SRV_ERR_AGAIN(-11). The coordinator accepts a generated
exact ABI-header copy in the WTF patch; mandatory parity/hash checks preserve the
retained SDK's attribution. Target constants, real providers, GC and JavaScript
are still pending; no compiler or VM window remains reserved.

### PR334 GC control and JavaScript smoke accepted in the bounded VM profile

At implementation6b5ebaf7/Ports d99565f the `/dev/urandom` initialization abort is
fixed by strict SYS_RANDOM92 provider-only mode plus a fail-closed WTF adapter.
The SDK native header's missing C++ guards caused a retained final-link failure;
a companion C-linkage include fixes both callers without changing the qualified
SDK. Host tests now use actual SDK native declarations and pass strict/ASanUBSan.
Target constants, normal/experimental kernels, JSC and four fixtures build/link.

Source review passes. Exact signoff covers757 frozen/live identities,839 retained
functions/3460 named relocation targets, exact two-object archive delta and all
four prepared CPU/ISO configurations. Signoff6acb68dc uses the human's explicit
review-authority transfer. All four guests pass in27.864s, boot network guards
pass4/4, every owned process group is empty, and the resource window is released.
Normal absent/positive entropy contracts and experimental native context/nested
wait pass. The full eight-case experimental/+rdrand suite passes entropy, WTF,
utility/footprint, GC control/GP/FX/red-zone and actual JavaScript42 with exit0.
GC control collects; positive roots retain until retirement and then collect.
Quota fallback messages remain visible and did not prevent these bounded passes.

Durable result `.local/pr334-entropy-guest-results/receipt.json` SHA256
`ce0ce2147666002e4deacb1b13b9a5e6a0f8183da54f13a2107b528ebe8aa6be`;
exact packet74470aae/signoff6acb68dc and prior failed/partial runs remain retained.
JSC SHA256 `d7caf7ddc2d144c8ed71618fde76fee73d0b4cff5eb92034c85a5b5de63b25a2`.
Current-main reconciliation and integration review remain before delivery of the
draft PRs. Normal public signal capabilities stay disabled; no main merge,
physical boot, full browser, SMP/general ABI or physical entropy acceptance.

### xHCI block/worker/diagnostic retirement and DMA reclaim

Continue PR317 from `c9f4f306` in the isolated kernel checkout. Add USB-storage
callback retirement through its busy/diagnostic gate, worker acknowledgement,
poll/diagnostic ownership and bounded DMA reclaim after terminal halt plus PCI
bus-master disable readback. Preserve static device records, offline block
geometry/claims and diagnostic tombstones; no slot reuse/reset/restart. Planned
shared sources: USB storage, xHCI, monitor, headers and host/VM fixtures/docs.
No generic block contract, filesystem/process or installer edits. Main and open
PR scopes inspected; filesystem owner notified. Preserve review VMs.

USB retirement now waits for initializer/request/diagnostic owners, blocks new
admission, and installs context-free refusing callbacks with stable offline
geometry/name/claims. Writable tombstone markers preserve global flush/reboot
refusal. Saved raw callbacks reject detached context. Worker acknowledgement and
poll/probe references precede xHCI reclaim; PCI bus mastering is verified disabled
before each batch of at most 16 frames. DMA pointers clear after free; static
records, block identities, MMIO mappings and network metadata remain retained.

Host poison tests account exactly once for 513 scratchpads, two metadata pages
and controller/device/network backing, with reference/PCI refusal, bounded retry
and idempotence. Combined actual USB/block/cache/claim tests preserve healthy
cache/claim release and global failure visibility. Controls removing writable
markers or the diagnostic admission gate fail. Normal/GCC14/ASan/UBSan and related
host suites pass, as does kernel compilation. Final Q35 storage+HID proof frees
23 frames, repeats reclaim without further frees, survives QMP input replug and
passes sysabi; E1000 netabi and full threadstress pass separately. Retained PR313
runtime files were used; no complete userspace or physical/SMP acceptance claim.
All task guests stopped, review VMs preserved. Evidence: `build/review/xhci-reclaim/`.
Nine known nested license links remain missing. Managed-USB fault/salvage proof
is separately owned and does not invoke terminal stop/reclaim; no filesystem,
process, generic block or installer implementation overlap.


### Per-slot retirement and reset/start audit scope

Continue PR317 from `283c097a`; main `a37eb7b2` and open PR scopes inspected.
Audit per-slot teardown, boot reset/start acknowledgement and restart/re-enumeration
refusal. Add explicit leaf-first Disable Slot after provider/synchronous/diagnostic
owner drain, retaining all DMA and published identities until terminal reclaim.
Fix confirmed startup readback defects and test reset/start failure boundaries.
No automatic hotplug, tombstone reuse, filesystem/process or generic block edits.
PR338 managed salvage remains separately owned and does not invoke teardown.
Preserve review VMs; next checkpoint is host fault tests and disposable Q35 proof.

Implemented `xhci_retire_slot`/`xhcislot`: subtree admission closes before provider
drain, one child-first Disable Slot per call, exact pointer/slot completion, sticky
timeout refusal and retained DMA/identity tombstones. Startup now verifies Run
readback and ready/halted state; reset/start refuse retained/terminal DMA state.
Malformed duplicate live slots refuse before DCBAA overwrite. Continuing the hub
audit fixed exhausted route depth aliasing the parent; refuse before child reset.

Normal/Rosetta, GCC14 and ASan/UBSan fixtures, related USB/block/registry hosts and
kernel compilation pass. Controls restoring old startup and route helpers fail.
Final Q35 storage+HID run disables each slot twice, records exactly three Disable
Slot completions, then terminal reclaim frees 23 frames and stays idempotent.
Post-reclaim input replug and sysabi pass; separate E1000 netabi and full threadstress
pass. Retained PR313 runtime files used; no complete userspace/native/SMP claim.
All task VMs stopped; review VMs 61610, 6233, 85869 preserved. Evidence:
`build/review/xhci-slot/`. Docs: 888 local links, nine known missing nested license
targets, no new missing target. Runtime restart/re-enumeration and identity recycling
remain unavailable. Next audit: hub port-change service and endpoint reset/dequeue
recovery; fresh controller generation/worker and immutable provider policy remain
prerequisites for any enabling change. PR338 salvage semantics remain independent.


### Hub changes and endpoint recovery scope

Continue PR317 from `1350a055`; actual main `819956be` and open PR scopes
inspected. Add bounded asynchronous hub port-status monitoring with subtree
quarantine on connection/enable/reset changes or uncertain hub status. Fix EP0
Setup/Data-stage error identity and audit Reset Endpoint/Set TR Dequeue recovery
for acknowledged stalls only, retaining uncertain DMA and storage failure state.
Sources: xHCI/header/monitor and host/VM fixtures/docs. No process/VMM/filesystem
or generic block edits; signal PR334 and managed USB late-flush proof remain
separately owned. Preserve review VMs and do not enable hotplug identity reuse.

Implemented asynchronous USB2 hub status (one submission per poll turn), changed
port subtree quarantine with sibling preservation, whole-hub refusal on short/error/
unanswered status and verified reset/change acknowledgement. EP0 matches exact
Setup/Data/Status pointers across wrap and tracks short data. Explicit root-attached
protocol-STALL recovery verifies Reset Endpoint/Stopped and fresh Set TR Dequeue
readback; failed or old rings stay tracked until terminal reclaim. No published
storage, ambiguous timeout, TT or repeat recovery. Added attended `xhciep0check`
diagnostic and disposable `tools/usb_hub_smoke.py`; no request replay or hotplug reuse.

Final normal/Rosetta, GCC14, ASan/UBSan xHCI and related USB/block/registry hosts,
plus kernel compilation pass. Three negative controls fail intended assertions.
Q35 hub/keyboard/tablet proof passes actual downstream removal/replacement with
sibling survival, induced EP0 STALL/reset/fresh-dequeue/valid descriptor, child-first
hub retirement, 21-frame terminal reclaim, repeat and sysabi. Storage+HID retire/
reclaim/replug, E1000 netabi and full threadstress pass separately. Retained PR313
runtime files used; no complete userspace/native/SMP/TT/USB3 acceptance. All task
guests stopped; review VMs 61610, 6233 and 85869 preserved. Evidence:
`build/review/xhci-hub/`. Docs: 890 local links, nine known nested-license errors.
Next: nested USB2 translator ownership/port inheritance, device-side clear-halt/TT
cleanup and generic endpoint dequeue/cancellation recovery. Signal PR334 and managed
late-flush proof remain separately owned with no process/VMM/block/filesystem edits.


### Nested translator ownership and endpoint recovery scope

Continue PR317 from `35f9e510`; main `7ef140ef` and open PR scopes inspected.
Validate complete USB2 parent ancestry and derive TT owner/port at the high-speed
boundary, preserving single-TT policy and hub think time. Refactor verified fresh
endpoint reset/dequeue into a shared primitive; add explicit acknowledged HID
interrupt-STALL recovery with device-side clear-halt, retaining all old/staged DMA.
Keep storage/BOT and uncertain timeout recovery closed; no process/VMM/filesystem
or generic block edits, no automatic hotplug. PR334 signal and PR345 late-flush
proof remain separately owned. Preserve review VMs and qualify disposable guests.

Implemented complete USB2 ancestry validation and actual HS translator/port
selection across intermediate FS hubs, with no fictitious TT on all-FS chains.
Hub metadata now uses Configure Endpoint and its descriptor TT think time;
alternate-zero single-TT mode stays selected. Shared fresh-ring recovery admits
root EP0/HID STALL (non-control includes device clear-halt), or a command-owned
Stopped HID poll with no toggle reset. Timeout/storage/network/TT/repeat recovery
refuses; all old/staged rings remain tracked until terminal reclaim. Added
`xhcireset` and explicit input stop/rebase diagnostic; extended nested-hub VM proof.

Normal/Rosetta, GCC14, ASan/UBSan xHCI, related USB/block/registry hosts and kernel
compilation pass. Four negative controls fail intended TT owner/hub command/think
time/clear-halt assertions. Final Q35 two-FS-hub test passes real EP0 STALL recovery,
interrupt Stop/fresh dequeue/new input, monitor refusal, child/sibling containment,
retirement, 26-frame terminal reclaim and sysabi. Storage+HID retire/reclaim/replug,
E1000 netabi and full threadstress pass separately. The failed initial QEMU
SET_FEATURE interrupt-halt injector is retained as failed evidence: actual HID
STALL clear-halt is modeled host coverage; no native/HS-TT/SMP qualification.
Retained PR313 runtime files used; no complete current-userspace rebuild. All task
guests stopped and review VMs 61610/6233/85869 preserved. Evidence:
`build/review/xhci-tt/`. Docs: 891 local links, nine known nested-license errors.
Next: shared TT buffer cleanup/error containment, class-specific cancellation,
USB3/multi-TT and restart generations. PR334/345 remain separate with no shared
process/VMM/filesystem/generic block implementation changes.


### Shared TT cleanup and class cancellation scope

Continue PR317 from `17f0348e`; actual main `d791b949` and open PR scopes
inspected. Audit targeted single-TT control-buffer cleanup with stable owner/USB
address/port identity, serialization against hub status and failure containment.
Extend only proven class-specific stop/recovery; retain BOT/storage and uncertain
DMA quarantine, no replay or shared-translator reset. Sources: xHCI/network
service, headers/monitor and host/VM fixtures/docs. PR334 signal and PR345 late
flush remain separately owned; no process/VMM/filesystem/generic block edits.
Preserve review VMs; next checkpoint is deterministic cleanup/cancellation faults
and disposable guest regression.

Confirmed class-cancellation additions: wake yielded bulk waiters from removal
without claiming DMA completion; give each xHCI mouse a stable input source so
removal/endpoint stop/error cancels only its buttons. Mouse input/header/tests
also in scope; actual main has no diff in those files from this branch's base.
No event ABI change; static USB source identities remain boot-lifetime.

Implemented explicit routed EP0/HID recovery with stable hardware TT/address
identity and a single-TT owner-EP0 lease. Control cleanup clears both directions
using USB address and index one; periodic recovery never issues the nonperiodic
request. Failed cleanup or unsafe bulk/network ownership quarantines dependents,
and failed owner EP0 closes the whole subtree. No RESET_TT, write replay or provider
revival. Confirmed bulk readiness/wake and per-USB mouse button cancellation defects
are fixed; mouse sources are separate from PS/2/VirtIO, with unchanged event ABI.

Normal/Rosetta, GCC14, ASan/UBSan xHCI/mouse, pointer/mouse ABI/VirtIO input and
related USB/block/registry hosts pass, plus kernel compilation. Five negative
controls fail intended direction/address/lease/wake/mouse-cancel assertions.
Final Q35 two-FS-hub routed EP0/root input proof passes with new input, removal
containment, child-first retirement, 27-frame reclaim and sysabi. Storage+HID
retire/reclaim/replug, E1000 netabi and full threadstress pass separately. All
final guests use a private read-only fixture disk clone/hash; retained runtime
fixtures are not a complete current-userspace rebuild. HS-TT is modeled host
coverage; no physical/MTT/USB3/SMP acceptance. All task guests stopped, review VMs
61610/6233/85869 preserved. Evidence: `build/review/xhci-shared-tt/`. Docs: 893 local
links, nine known nested-license errors. Main83e5d1ad inspected at publication
(driver/mouse source baseline unchanged); main1f177761 remains unmerged base.
Next: generic class recovery, physical TT scheduling and restart lifetimes.


### Remaining class recovery and restart scope

Continue PR317 from `ddfa4ddb`; actual main `83e5d1ad` and open scopes inspected.
Audit BOT/network/trackpad quarantine versus allowed HID recovery and controller
restart refusal across partial initialization/stop/reclaim. Fix confirmed short
HID parsing (mouse uses packet capacity rather than actual bytes; keyboard short
release leaves repeat state; repeated relative mouse deltas are discarded) with device-local cancellation and valid-report
recovery. Planned sources: xHCI, host/VM regressions and docs; no filesystem,
process/VMM, generic block or public ABI changes. Preserve review VMs. PR334 signal
and read-only uncertain-media inspection remain separately owned.

Final normal/Rosetta, strict GCC14 and ASan/UBSan xHCI fixtures pass, with related
pointer/mouse ABI/VirtIO input, USB storage/block-retirement and network registry
hosts; kernel compilation passes. Rebuilt-kernel Q35 nested/routed EP0 and input
recovery, new input, child-first retirement and 27-frame reclaim pass. Separate
storage+HID retirement/reclaim/replug, E1000 netabi and full threadstress guests
pass. Guests use a private read-only source disk clone with recorded SHA256;
retained runtime fixtures are not a complete current-userspace rebuild. Malformed
HID reports are injected deterministically in the actual-driver host fixture,
not by physical hardware or the QEMU device. Task guests stopped; review VMs
61610/6233/85869 preserved. Documentation check: 894 local links, nine known
missing nested-license targets; no new missing link. Main `5ed7f015` inspected at
publication (new less integration; xHCI/fixture unchanged), not merged into the
existing `1f177761` integration base. Evidence: `build/review/xhci-class-restart/`.

Next: independently review the PR334 foreground-worker spawn fix, then continue
process binding/teardown and driver lifetime coverage. Physical class recovery,
new-generation restart, multi-TT/USB3 and SMP remain unqualified.


### November 4: independent PR334 dependency review

PR317 production remains the qualified class-recovery/restart-refusal candidate;
subsequent checkpoints review separately owned PR334 process/signal dependencies.
Private RESET closure `63984900` and its 317 retained files are independently
qualified in the kernel audit. SDK source review verifies pushed SrvrPorts
`f88f1bd0`, 55 exact overlay modes/blobs, preservation of 1,230 existing entries,
and 27 exact root source files/modes after correction of two missing math fixtures.
Historical browser runtime results are labeled as such. ARM strict, ARM sanitizer
and x86 strict hyperbolic host checks pass; no fresh matched SDK/ICU/JSC acceptance.
No VM, staging or shared build was run for this source-review checkpoint.
Evidence: `build/review/pr334-sdk-carry-review/`; public logical-I/O local commit
guard remains proposed. Next: review the revised protocol and fresh matched
dependency results without duplicating PR334 implementation ownership.


### November 4: immutable signal foundation review

Independent PR334 source review at70ca1894 verifies42 frozen artifacts and16
exact source files, then recompiles a separate commit snapshot for six passing
state/runtime/native strict/sanitizer profiles. Actual state4032B layout assertions
compile; trampoline token/identity saves and syscall165 inspected. No VM/staging
or shared build run by this reviewer. Normal public dispatch remains disabled.
Owner's corrected kernel build log is not a frozen matched ELF/guest acceptance;
standalone adapter instrumentation and increased-state target stack/static cost
need final integrated evidence. Next: guest-gated seam, backend ownership and
WTF context retirement review. Evidence `build/review/pr334-public-foundation-review/`.


### November 4: bounded public signal native probe

One diskless single-CPU TCG/1536MiB/no-NIC guest passes on reviewed PR334 runtime
5c4b6942 and harness1db6652c. Independently verified all24prepared inputs and ISO/
header/runtime hashes, observed idle-network boot guard, complete main/worker
context and nested-suspend markers, full exit0 line and following prompt. QEMU
31408 stopped; review VMs6233/61610/85869 independently remain alive and untouched.
No physical boot/install or normal public capability enabled. Bounded main/worker
GP/FX/DF/redzone/TLS and nested wait only; general network, sole-root GC, WTF/JSC
and complete ABI qualification remain open. Source and raw log hashes are in the
kernel audit and `build/review/pr334-public-stack-review/native-run-review.json`.


### November 4: isolated offline GPT review

PR360/faf760d5 synthetic qualification uses private outputs on external miniTB,
with a reviewer-owned 1GiB sparse APFS image for temporary inputs. The backing
exFAT volume cannot supply tested permission/hard-link semantics; the initial
failed run is retained. Exact-source strict x86_64 macOS and ASan/UBSan builds
each pass27 groups on APFS; macOS LeakSanitizer is unsupported and disabled.
The omitted-backup counterfactual fails its intended regression. No preserved
image reread, VM operation or production change. Evidence is linked from
`build/review/pr360-gpt-review/`; frozen manifests/source copies verified.
### SQLite merge review — November 3, 2026

Candidate `d3b5c321` integrates main `89c210db`, including merged PR252, and
pins SrvrPorts `525f422`. Review fixed a shell-helper rollback-journal collision;
guards now protect journal names before creation, case variants, inode aliases
and streams opened before the database. Independent source review and host VFS
checks pass. Fresh two-boot CLI/guest VFS tests, exact rollback rows after rejected
journal writes, guest fsck and offline allocation pass. Receipts are under
`build/sqlite-cli-smoke/20261103-212748-7tm1f5tf/` and
`build/review/sqlite-merge/`. A clean rebuild matches CLI ELF SHA256
`1107f624eba0a878c4d4440d4ddae9c77af7785de42a0647eeb60999f74d8e51`.
Independent fsck is unavailable. The original acceptance hash above remains
historical; no power-loss, physical-device or full-image reproducibility claim
is added. Integration checkout/review VM remain untouched. PR2 in SrvrPorts must
merge before OS PR306; the user authorized both merges conditional on checks.

### Unexpected app closure investigation — bounded audit completed November 3, 2026

User authorized a bounded app recovery investigation in the independent
`SrvrOS-app-quality` checkout, branch `app/closure-recovery`, from main
`62b0708e`. Earlier unexplained physical app closures remain historical evidence,
not a reproduced VM defect. Own investigation of Text/Files/Preview/Sketch
failed saves, canceled dialogs, closure during accepted file work and process
retirement. Reuse existing lifecycle/Sketch fixtures and fix only reproduced
in-scope defects. Keep native acceptance, PR252 kernel/I/O ownership, the shared
checkout and review VM untouched. Build and disposable VM harnesses run sequentially.

Acceptance: matched source/pins/build; bounded mixed-app lifetime workload;
normal and refused-dialog save/cancel/quit paths; exact saved bytes and retained
edits; Sketch revision isolation/failed replacement; no unintended app retirement,
surviving workers or unbounded heap/frame growth. Report physical closure cause
as unresolved unless evidence actually identifies it. The bounded audit is now
complete; results follow.

Clean source `4f01d9c1` (Apps `3cf32af2`, UI `9eaaa74e`, Ports `525f4229`)
produces byte-identical kernel/initramfs/disk artifacts to baseline `6f277f51`.
Three desktop sessions and 36 application lifetimes pass with no surviving GUI
workers. Post-session heap remains 1,075,712 bytes and physical-frame use is
identical across completed rounds. The directed normal/Open With, refused-dialog,
shutdown-cancellation and deliberate Preview-termination fixtures all pass with
retained edits, exact saved files and process-baseline restoration. Sketch passes
exact pixels, editing during save, saved-revision isolation, failed replacement,
close prompts and Preview import. A rendered failed-save capture confirms Text
retains its unsaved document and displays an error. This is functional/expert
inspection, not representative-user or physical-device evaluation.

No unintended closure or runtime defect was reproduced; no application/kernel
runtime change is justified. Source review likewise found no demonstrated normal
close/worker-retirement fault. The historical physical-device closure cause
remains unresolved. Reopening that investigation requires a new reproducer or
an affected-device exit reason/trace; another unchanged VM pass is not evidence
of a physical fix.

The only implementation change adds optional `--output` to the lifecycle and
Sketch harnesses. Defaults and assertions are preserved; each new run retains its
own evidence. The first directed run failed on missing host Pillow before image
inspection; its failure is retained, and reruns passed using local ignored
`build/tooling/recovery-venv` with Pillow. Generated-image and offline allocation
checks pass; independent exfatprogs fsck was not run. Evidence, hashes, source
identities and limits are in `build/review/app-closure-recovery/receipt.json`.
All task VMs are stopped. Shared checkout and review VM remain untouched. The
bounded target is complete; integration of this evidence/tooling review is a
separate delivery action.


### jq isolated port — active November 3, 2026

User authorized the bounded jq milestone on `ports/jq` in SrvrOS-ports-jq,
based on `5634cd9d`. Owns port adapter/build configuration, image entries and
disposable guest JSON report/CSV-to-SQLite checks. No integration checkout or
review VM access. No kernel/libc changes planned; confirmed gaps are coordinated
with integration. Implementation and scoped guest acceptance pass. The port builds static jq
with upstream decNumber defaults and port-local entropy, dirname and UTC
timezone-name adapters; no shared libc/kernel changes were needed. Oniguruma
regex and optional configure-gated libm/date wrappers are outside this profile.
The first run passed its 11 selected upstream cases but later aborted during
the optional three-thread regression; that test-only feature gate is omitted
for the single-thread CLI. Real pthread keys/once/atexit remain enabled. No
multithreaded jq acceptance or allocator root cause is claimed.

Two-boot JSON report/CSV-to-SQLite, exact Unicode/NUL and numeric literal output,
exit statuses, invalid JSON/filter/files, unsupported regex, actual stdout error
and recovery checks pass. The 11 unchanged upstream cases and remaining
single-state internal tests complete. Guest fsck and offline allocation pass;
independent fsck.exfat is unavailable. Two clean CLI builds match SHA256
`286f8cbe0cd27f983881208981d5f29773197aa00641487d0f6087caf7ef1de8`.
No whole-image reproducibility or physical-device acceptance is claimed.
Evidence: `build/jq-smoke/20261103-214345-kx3nfg74/` and
`build/review/jq/accepted.json`. Existing ports regression and documentation/whitespace checks pass.
Status: implementation complete and ready for review; no merge authorized.


### jq merge review — verified November 3, 2026

User authorized reviewing SrvrPorts PR6, merging it before SrvrOS PR337, and
verifying the combined build. Work uses only `SrvrOS-ports-jq`; integration
checkout and attended review VMs remain untouched. Main `62b0708e` contributes
read-only Haswell audit tooling/docs since the original `5634cd9d` jq baseline;
it changes no jq runtime dependency. Port `22c2660` receives independent source
review, archive identity checking, a clean matched candidate build, the two-boot
jq/SQLite guest workflow, existing ports regression and the added audit tests.
The single-thread/no-regex scope and untraced optional three-thread allocation
failure remain explicit; no shared libc/kernel edits or physical acceptance.

Clean candidate `e5db0a37` passes the full image/probe build, two-boot jq workflow,
existing ports regression, seven Haswell audit tests and documentation checks.
The original CLI hash remains identical. Independent archive verification covers
all 312 tracked entries (311 regular files and one archive hard link). Fresh
source provenance is clean, recorded in `build/review/jq-merge/tested-build.json`
and `build/jq-smoke/20261103-215652-k40favot/receipt.json`. No concrete scoped
review blocker remains. SrvrPorts PR6 merged first as `747cca28`; its merge tree
is identical to reviewed `22c2660`. The OS now pins that merged revision.

Final combined source `fcd79c0a` also preserves installed-state inspection
PR336/main `a37eb7b2`. Its clean build produces byte-identical kernel, initramfs
and disk artifacts to the freshly guest-tested candidate; 902 documentation
links pass. This refresh changes no runtime dependency. SrvrOS PR337 records
the authorized ports-first integration; final merge identities/build receipts
are retained in `build/review/jq-merge/`. All test VMs stopped; the integration
checkout and attended review VM remain untouched. No further work is required
for this bounded jq milestone.

### PR339 integration — verified November 3, 2026

User authorized integrating the bounded recovery audit/tooling PR339 in
`SrvrOS-app-quality`, preserving the shared checkout and review VM. Current main
`f0c88a6d` adds jq and installed-state inspection. Resolve only the appended
host-journal conflict by retaining both records; preserve the new Ports pin.
Verify Python/doc checks and a matched merged build, then exercise both changed
harnesses with explicit evidence directories. Existing recovery assertions and
the unresolved physical-device closure boundary remain unchanged.

PR339 merged as `b78e3ed5`. The exact clean merged source builds with Ports
`747cca28`, Apps `3cf32af2` and UI `9eaaa74e`. Python compilation and documentation
checks pass. Both changed harnesses pass with explicit independent evidence
paths: lifecycle/Open With retains edits after failed saves/canceled quits,
checks exact saved files and process-baseline restoration; Sketch verifies exact
pixels, edits during saves, failed replacement, close prompts and Preview import.
Existing audit acceptance remains valid; no assertions or app runtime changed.
Independent review found no remaining conflict or behavioral regression.

The documentation closeout preserves the tested kernel/initramfs/disk hashes.
Evidence and source identities are in local
`build/review/app-closure-integration/receipt.json`. All task VMs are stopped.
Shared checkout and review VM remain untouched. Integration is delivered and
verified; historical physical-device closures remain unresolved as documented.
No further work is required for this integration target.

### Files cross-folder transfer — verified November 3, 2026

User authorized guarded-contract validation, Copy to / Move to implementation
and acceptance in independent `SrvrOS-app-quality`, branch `app/files-transfer`,
from main `819956be` with pinned Apps/UI/Ports. Own regular-file transfers up to
16 MiB, captured source identity, destination selection, collision refusal,
cancellation and accurate uncertain-outcome feedback. Reuse guarded copy/rename
and shared owned dialog controls. No recursive folder transfer or overwrite.
Guarded rename requires one mounted volume; failed sync/verification can follow
an already completed mutation, so failures must not promise unchanged files.

Validate exact/over-limit, stale identity, collision, busy source and cross-folder
contracts; implement menus/context workflow, preserve navigation/selection on
cancel/refusal, show verified destination on success, retain source on copy,
and verify close/independent-window behavior. Run focused host, matched build,
actual keyboard/pointer, exact persisted bytes and filesystem/allocation checks.
Keep the shared checkout and review VM untouched; no native acceptance or main
merge is implied. Next: focused contract checks and destination journey review.

Apps `c7b09b6` implements File/context Copy to and Move to with Ctrl-Shift-C/M,
an owned absolute destination-folder prompt and retained original name. Capture
source path/inode/size/date before prompting; refuse folders, >16 MiB, invalid or
same-location paths. On verified completion open/select the destination; Back
returns to the source. Known collision/path/stale/busy refusals keep the view;
I/O or worker failures accurately report an unknown outcome. Preserve guarded
metadata, close/drain ownership and independent Files windows.

Acceptance exposed two real shared-model defects. Stable prompt reconfiguration
canceled button capture on every tick; UI `e423f97` cancels only actual geometry/
enabled changes or focus loss. Both the old VM pointer cancel and the added host
press/configure/release test fail before the fix and pass afterwards. Root
navigation also failed because `/usr` aliases `/fat` with the same real inode.
The decoder now allows distinct names sharing an inode and derives collision-
safe, sort-stable presentation keys for those rows. Real inode values remain
unchanged for stat and guarded mutations. Alias selection survives refresh,
sort and history; 256-row bounds/collision tests and OS sanitizer coverage pass.
No kernel, filesystem metadata or guarded-operation wire ABI changed.

Clean runtime `ba3f51f8` passes normal and refused-dialog transfer VMs, exact
128 KiB+17-byte file readback, cancellation, collision/missing-parent refusal,
destination selection, history recovery, two Files documents, accepted-copy
completion before close retirement, sibling auto-focus, worker/process cleanup,
explicit successful userspace sync, guest fsck and offline allocation checks.
The full existing Files VM also passes Rename/Duplicate/Delete, Open With,
root/Places/history/navigation and exact saved data. Full desktop/widget and I/O
host suites pass. Guarded max-size/over-limit, stale/busy/collision cases pass
with ASan/UBSan; real exFAT cross-directory rename/remount and allocation checks
pass on a disposable generated image. Standalone core CTest passes 11 checks,
with 10 sanitizer checks plus a separate plain archive-boundary check. The
OS-only listing model is tested/sanitized through the matched OS fixtures.
Widget-theme preview and successful copy/move desktop captures were inspected.

Retain intermediate failures: expected prompt/alias negatives, corrected exact
INVALID status for missing destination parents, protected `/fat/home` replaced
by an explicit collision fixture, and one post-close launcher query containing
an extra character. The final post-close check directly proves sibling focus
and refresh; other launcher/typing checks remain. No input-layer fix is claimed.
The explicit sync gate invokes `/fat/bin/sync` through the monitor's run command.
Full exfatprogs hardening/independent fsck is unavailable (`mkfs.exfat` absent);
generated-image and guest/allocation checks do not imply power-loss acceptance.

[UI PR4](https://github.com/PaulMDemers/SrvrUI/pull/4),
[Apps PR7](https://github.com/PaulMDemers/SrvrApps/pull/7) and
[OS PR344](https://github.com/PaulMDemers/SrvrOS/pull/344) are the review chain,
in that dependency order. Final documentation builds preserve the tested
kernel/initramfs/disk hashes. Source identities, pins, hashes, failures and final
results are in local `build/review/files-transfer/receipt.json`. All task VMs are
stopped; shared checkout and review VM remain untouched. Implementation and
acceptance are complete and ready for review; no main merge was performed.

Final integration preflight finds main has advanced to `83e5d1ad` with profile
transfer/installed-migration work. A read-only merge-tree check reports appended
host-journal and Apps-gitlink conflicts (`b2220909` versus reviewed `c7b09b6`).
The accepted branch remains based on `819956be`; those newer runtime changes were
not included in this milestone's acceptance. UI4/Apps7/OS344 are reviewable, but
OS integration requires reconciling the newer Apps/main tuple and verifying the
combined result before merge. This is a delivery dependency, not another feature
milestone. No shared checkout or review VM was accessed.

## Managed USB late-flush filesystem proof

Isolated filesystem branch `device/apple-silicon/filesystem-late-flush`, main
`819956be`, qualifies matched `8321de3b`: three managed EFI lifetimes plus 11
canonical/CLI cases pass. PR317 reviewed placement and sticky quarantine first.
Four writes/one flush precede the failed source flush; retained RAM data salvage
to healthy storage survives restart with uncertain USB entirely detached. No
repair, writable remount or production implementation changes. The uncertain
whole disk is cloned/hash-checked/read-only outside build before restart; full
proof/canonical backups (153 files) are also verified. The
[filesystem contract](../filesystem-layout.md) records source attribution,
resource recovery and exact limits. Newer bc main `7ef140ef` is not consumed;
merge review must refresh/reverify it. All task VMs stopped and review VMs
61610/6233/85869 remain untouched. Delivery is a scoped draft PR, no merge.

### bc isolated milestone — active November 3, 2026

User authorized bc-only 7.0.3 on `ports/bc` from main `b78e3ed5`, with signal
recovery resolved before acceptance. Owns port adapter/configuration, image
entries and disposable guest decimal/report/signal checks. Integration checkout
and review VM remain untouched. No libc/kernel edits without concrete-gap
coordination. Implemented and verified: bc 7.0.3 static core arithmetic, scale/sqrt/bases,
functions/loops and file/stdin/pipeline exact reports. The signal gate is
resolved in the port's generated copy: callback records state and returns,
libc restores dispatcher/mask state, and existing bc unwind paths run afterward.
Bytecode loops poll via public sched_yield every 1024 instructions. A single
long arithmetic instruction can delay signal delivery; interactive interrupt
messages differ from upstream. No shared libc/kernel changes were needed.

Guest probes pass same-process syntax/division-error recovery, repeated blocked
input and busy-loop SIGINT with successful calculations afterward, busy-loop
SIGTERM exit and actual stdout failure. Seven unchanged upstream arithmetic
fixtures plus exact report save/reopen across two boots pass. Guest fsck and
offline allocation pass; independent fsck.exfat is unavailable. Full build,
existing ports regression and docs/whitespace checks pass. Two clean CLI builds
match SHA256 `62c0737baafa6b569bd917303600e5aee341c5f09b24776fce49615e5fa6af61`.
Receipts are under `build/bc-smoke/20261103-221517-z7lm_s73/` and
`build/review/bc/accepted.json`. No full-suite, physical-device, full-image
reproducibility or general asynchronous-signal acceptance is claimed.
Status: bounded implementation complete and ready for review; no merge performed.


### bc merge review — November 3, 2026

User authorized ports PR7 followed by OS PR341 if review passes. Clean candidate
`8e59f9d9` integrates main `819956be` and pins port `78fb8184`. Source review
found no signal implementation blocker within the cooperative scope, but
tightened the TERM probe: unique pre-loop marker, live-child check before the
signal, and expected normal exit zero. The fresh two-boot arithmetic/report,
seven unchanged upstream fixtures, actual stdout failure and repeated
blocked-input/busy-loop signal recovery checks pass. Guest fsck/offline
allocation, existing ports regression, nine salvage-scope tests and docs pass.
CLI SHA256 remains `62c0737baafa6b569bd917303600e5aee341c5f09b24776fce49615e5fa6af61`.
Raw receipts: `build/bc-smoke/20261103-222330-wjogff8d/` and
`build/review/bc-merge/`. Inactive owned proof disks were losslessly compressed
and hash-verified to reduce host disk pressure; `proof-archives.json` records
restoration paths/hashes. No evidence was discarded. No libc/kernel changes,
full asynchronous-signal or physical-device acceptance is added. Integration
checkout and review VM remain untouched. The final merge receipts record the
authorized dependency-order delivery; no additional feature work is needed.


### less isolated milestone — verified November 3, 2026

User authorized less 710 under `ports/less` in SrvrOS-ports-less, based on
`7ef140ef`. Owns port adapters/build recipe, image entries and disposable actual
Terminal/PTy qualification. Resolve capability, signal and pipeline-key gates
before acceptance. No shared kernel/libc changes without concrete blocker
coordination. Integration checkout and review VM remain untouched. Acceptance
is complete for the bounded ASCII, secure/no-regex profile; no native boot or
physical-device acceptance.

Port commit `d760e54` on SrvrPorts `port/less` contains pristine upstream 710
(official archive SHA-256 `d1008fb78dcae1323ddab664bcb352a61f022b1b131bd8018548e021d975ec7a`,
137 files independently compared) and generated-copy-only adapters. OS branch
`ports/less` stages `/fat/bin/less` and initramfs `/less`, with reproducible
qualification helpers. No shared libc/kernel changes or concrete shared blockers
were found, so no routine integration-chat message was sent.

Accepted local evidence:

- `build/review/less/20261103-225541-00_67wtr/receipt.json`: PASS real guest PTY
  file/pipeline navigation, literal search, SIGWINCH repaint including newly
  visible line 045, repeated blocked pipe Ctrl-C then quit before writer EOF,
  exact termios/alternate-screen restoration, unknown TERM and non-TTY output.
  A PTY-attached launcher establishes the controlling terminal before the pipe
  child starts. The earlier direct child fixture did not and its failure is
  preserved, not counted as acceptance.
- `build/review/less-terminal/receipt.json`: PASS actual graphical Terminal
  report/search/pipeline workflow, resize, quit and repeated interruption with
  shell continuation. Expert screenshot review confirms the larger viewport
  reveals lines 197/198 and the original shell is restored. Attempts 1–4 retain
  automation failures (pointer targeting and unavailable fork-exec trace marker).
  No user study or physical-hardware acceptance is claimed.
- `build/review/less/build-verification.json`: two clean CLI ELF builds identical
  at SHA-256 `65b16e3ff879ca892f9d9cd45c8f22b8881cc22b31accdae7691f18f619a7f4c`.
  Runtime ELF SHA-256 is `a551955e0d62db669e4a082cf372d967a647fa39aa2ba0ab1b14701fc38d12ee`.
  Whole-image reproducibility is outside this claim.
- Native macOS secure/no-regex LESSTEST runner passes unchanged `seq200.lt`
  (18 steps) and `wordwrap.lt` (88 steps). This is separate host evidence, not
  guest upstream-runner acceptance; configure/build/run logs are under the same
  review directory. Existing `tools/ports_smoke.py` also passes, including guest
  fsck with `leaks=0 fat=0 errors=0`.

These receipts describe the precommit working source and record its dirty
status; final commits package that verified source and continuity documentation.
All disposable less VMs are stopped. Integration checkout and review VM remain
untouched. Outside scope: regex, shell/editor/preprocessor helpers, log writing,
follow/job control and full Unicode-width correctness. Ready for separate draft
port/OS PRs; no PR or merge was requested in this work block.


less draft-PR delivery follow-up: opened [SrvrPorts #8](https://github.com/PaulMDemers/SrvrPorts/pull/8)
and dependent [SrvrOS #346](https://github.com/PaulMDemers/SrvrOS/pull/346), both
as drafts against main. Descriptions include the accepted verification, precommit
receipt provenance, terminal/blocked-read signal limits and dependency order.
This follow-up changes documentation only. Neither PR is merged. No concrete
shared blocker appeared, so integration was not messaged; its checkout and the
review VM remain untouched.

## PR345 current-main merge review

User authorized integration/requalification/merge. bc main `7ef140ef`, profile
main `60618a4c` and diagnostic main `d791b949` are consumed. Matched `22fd9e9a`
passes fresh three-boot late-flush proof and all 11 canonical/CLI cases; subsequent
`fb8549be` ordinary payload hashes are identical. Matched bc ELF is present in
the installed GPT. The interrupted 10-case headroom run is not counted as a pass;
failed/interrupted raw fixtures are losslessly archived with restoration indexes.
Fresh focused/Haswell host checks pass. Full evidence (153 files) and review are
under `.local/filesystem-evidence/pr345-review/`; every uncertain whole disk is
preserved read-only. No production fix, physical trial or hosted Actions. PR317
reports no conflict; all review guests stopped and VMs 61610/6233/85869 remain
untouched. The [filesystem contract](../filesystem-layout.md) records the ready
review and next proposed read-only uncertain-media inspection milestone.

### Files transfer/profile integration — qualified November 4, 2026

User authorized reconciling profile changes and integrating UI4, Apps7 and OS344
in that dependency order, then verifying merged source in independent
`SrvrOS-app-quality`. Main `83e5d1ad` contributes profile transfer and installed
migration; Apps main `2ebaca5` adds the Profiles app without touching desktools.
Retain both appended journals and both app implementations, preserve main's
Ports pin, and use the merged UI dependency. Validate Files guards/alias keys,
profile/session contracts, matched build and actual Files/profile workflows.
Shared checkout and review VM remain untouched; all test guests disposable and
sequential. Historical physical-closure and filesystem acceptance limits remain.

UI4 merged as `586bd002956a7418e619b62fcbd8180d285df452`; Apps7 merged as `2ddea666ee8da3479427e0152518ff0cf0dd33db`.
Both merge trees match their reviewed candidates. Candidate host checks and
matched build passed, including Files, chooser, guarded changes, desktop/session
and profile image/catalog tests. The OS now pins these merged dependencies.
Final Files and profile runtime qualification follows before OS344 merge.

### less current-main merge review — November 3, 2026

User authorized review and dependency-order merge of SrvrPorts #8 and SrvrOS
#346. Current OS main `83e5d1ad` was merged in this separate checkout. Conflict
resolution preserves main's deskprofiles staging and installation diagnostics
alongside less staging and its probe build target. Independent port and resolved
OS diff reviews found no blocker in the bounded profile. Hosted checks are not
configured for these PRs; acceptance uses the recorded local checks.

Clean committed source `1fa90b8c` passes the matched build and a new guest PTY
probe at `build/review/less/20261103-234145-i5g8tfsn/receipt.json`, including
repeated blocked-read Ctrl-C and exact restoration before held writer EOF.
The rerun graphical walkthrough at `build/review/less-terminal/` passes; expert
inspection confirms new report rows after resize and the restored usable shell.
The original graphical evidence is preserved at `build/review/less-terminal-initial/`.
Current build/review details are in `build/review/less-merge/`; the current runtime
ELF hash matches the earlier accepted payload. The original two clean CLI ELF
build proof and host-only upstream fixtures remain historical evidence for the
unchanged port. Fresh ports regression passes, including guest fsck with
`leaks=0 fat=0 errors=0`. Both PRs are accepted for the authorized port-first,
OS-second merge; linked PR state records the delivery result.

No shared libc/kernel change or concrete shared blocker was found. The integration
checkout and review VM remain untouched. This record is documentation only;
implementation acceptance remains tied to clean tested commit `1fa90b8c`.

Files integration also reconciles OS main `5ed7f015` (less), preserving its
Ports pin `d760e541` and both appended journal entries. Requalification uses
this combined source; no shared checkout or review VM is involved.

Files/profile integration candidate `22492b40` is accepted on the merged UI/Apps
pins and main's less/Ports integration. Fresh matched build, focused Files,
chooser, guarded file-change, desktop/session and profile host suites pass.
Current-pin refused-dialog Files transfer and existing Files/Open With regression
pass. Full graphical profile transfer passes (`build/review/profile-transfer/
proof-qadgc5mn/receipt.json`): exact export/readback, 640x480, invalid and duplicate
refusal, five interrupted import/recovery checkpoints, remembered imported
selection and restored document. All 24 offline allocation checks pass; 40
completed-image archives have verified hashes and round-trip restoration records.
Independent review confirms clean source/build/pins and bounded acceptance.

Integration evidence is retained under `build/review/files-transfer-integration/`.
Earlier normal/refused Files transfer and existing Files regression passed on
`06539d27`; the final OS merge receives a matched build and fresh normal transfer
check, with exact merge/hash/provenance in the local integration receipt. Six
historical owned Files proof disks were losslessly compressed and round-trip
verified (`build/review/files-transfer/integration-evidence-archives.json`) to
meet the profile suite's unmodified free-space preflight. Initial firmware and
space preflight failures ran no profile guest and are not counted as acceptance.
No physical-media, power-loss or external fsck.exfat acceptance is added. All
owned guests stop at test completion; shared checkout and review VM are untouched.


### xz isolated milestone — verified November 4, 2026

User authorized bounded XZ Utils 5.8.4 in `SrvrOS-ports-xz`, branch `ports/xz`,
based on actual main `f4ea0ccb`. Owns only port source/adapters, image entries,
qualification helpers and relevant continuity docs. Resolve memory and signal
recovery before accepting the profile in the roadmap. Existing integration and
review VMs are protected; only disposable task-owned guests may run. No shared
libc/kernel change without a reproduced concrete blocker and coordination.
The bounded milestone is complete. No physical boot was performed.

Accepted evidence under this checkout:

- `build/review/xz/source-authentication.json`: official archive SHA-256
  `0014c7886930454fe8bd4228665b51af55eeae560ea135c9c4cd33f55b2591d9`,
  all 655 pristine regular files match, detached primary-key signature verified.
  The verifier and its explicit self-signature/revocation limitations are retained.
- `build/review/xz/20261104-135556-m_qxupp7/receipt.json`: PASS two-boot host/guest
  interoperability, zero/empty/ASCII/binary/multiblock/concat, host preset-6 decode,
  intermediate tar listing, invalid/truncated/CRC/legacy/dictionary/cap/env/in-place
  refusals, exact source preservation, real failed output and closed consumer.
- The same receipt retains actual allocator diagnostics: fail each of 14 encoder
  and 9 decoder allocations, recover, and repeat 64 cycles with private mapped
  bytes returning to the 2,531,328 baseline. Requested peaks 2,833,479 encoder and
  297,744 decoder are codec payloads, not process RSS. Production preset-6 decode
  samples 10,866,688 private mapped bytes; encoding samples 5,283,840, neither a
  true peak/RSS guarantee. Codec ceilings stay 8/32 MiB and cannot be raised by
  CLI/environment overrides. The normal heap and shared allocator are unchanged.
- Repeated blocked input/output SIGINT and SIGTERM pass with restored fd flags;
  separate diagnostic active-stream cancellation after codec progress returns
  130/143. The marker proves progress, not signal arrival inside a codec call or
  an in-call latency bound. Callback flags return through the dispatcher, and
  safe normal I/O/codec-loop checkpoints perform cleanup.
- `build/review/xz-terminal/proof-svpdq5tn/receipt.json`: PASS actual graphical
  report/compress/check/restore/compare, bad-input feedback and two Ctrl-C pipeline
  cancellations followed by the usable shell. Expert screenshots show the exact
  restored report and shell prompt; no user study was performed.
- `build/review/xz/upstream-tests/summary.json`: native-host selected upstream
  programs, 22 passing subcases and two skipped threaded subcases, no errors.
  This is separate from target behavior, not full guest upstream-suite acceptance.
- `build/review/xz/build-verification.json`: two clean CLI ELF builds identical
  at `e0efaa0d2b08361a0c56d58c247cea01704a4e4b1ad30ba9c68a8d5cc4128e1f`;
  runtime ELF `1d5c86a03caa5aa68ba8b7706b20573b37006fcc29f6d3f3393c5e59e770131a`.
  Clean committed implementation `425c87d2` retains all three tested payload
  hashes (`committed-build.json`); later delivery changes are documentation only.
- Existing ports smoke passes with guest fsck `leaks=0 fat=0 errors=0`.

Earlier failures remain retained: the first build missed a probe include; the
first guest diagnostic request violated the inherited-stdio ABI and failed before
cancellation ran. Permissions were already correct. Native host attempts initially
tried unavailable Autotools regeneration because a copy changed source timestamps;
restoring authenticated archive timestamps resolved the build setup. The first
GUI receipt predates the final sparse-output disable and is not final acceptance.

No shared libc/kernel blockers were found, so no integration-chat message was
sent. All task-owned guests are stopped; integration checkout and review VM remain
untouched. Target is complete and ready for draft port/OS PRs; neither PR nor merge
was requested in this work block.

xz draft-PR delivery — November 4, 2026: opened
[SrvrPorts #10](https://github.com/PaulMDemers/SrvrPorts/pull/10) and dependent
[SrvrOS #363](https://github.com/PaulMDemers/SrvrOS/pull/363), both as drafts
against main. Descriptions cross-link the dependency, retain the exact verification
and distinguish codec limits from RSS, sampled mappings from peaks, and
post-codec-progress cancellation from in-call latency guarantees. Source/runtime
and host/guest evidence remain separate. This delivery record is documentation
only. No concrete shared blocker required an integration message; its checkout
and review VM remain untouched. Neither PR is merged.

### November 4: PR317 merge integration in progress

User authorized merging the kernel isolation/driver retirement work. Integrating
main `5f670602` into PR317 head `649e34df` in the isolated kernel-audit checkout.
Resolved appended Makefile/journal and process-service fixture conflicts by
preserving both contracts. Session-scope owner/token, inherited membership,
reservation and exit/exec detach hooks remain from main; current module pins
are retained. No PR334 implementation imported. Next checkpoint is focused
merged-source host tests, kernel build and disposable Q35 regression, followed
by exact-head merge. Signal owner has released compiler/guest slots. No physical
media or protected review VM operation. New JSC payload remains separately open.
### Files destination-folder picker — verified November 4, 2026

User authorizes a browsable destination-folder picker for Files Copy to and Move
to, in isolated `SrvrOS-app-quality` only. Base OS `f4ea0ccb`, Apps `2a8bc2d9`,
UI `586bd002`; preserve merged profile creation and cooperative session switching.
Own allocation-free SrvrUI folder mode, existing asynchronous OS chooser filtering,
SrvrApps Files/presenter wiring, focused checks and disposable-VM acceptance.
Folders activate to browse; Choose folder accepts the currently displayed folder.
Typed location remains available. Capture source identity before browsing; retain
original basename, <=16MiB regular-file bound, guarded source metadata, collision
refusal, same-volume Move and honest unknown-outcome recovery. No recursive
transfer, overwrite, new filesystem mutation or session-policy implementation.

Acceptance: keyboard/pointer nested and empty folder selection, parent/root alias
navigation, canceled/failed/pending reads and reopen, unchanged source guard after
browsing, owned-dialog and embedded fallback, sibling independence and accepted
copy through Close; exact saved bytes, guest fsck/offline allocation, clean worker
retirement, Open/Save regressions, clipped/narrow/theme rendering and matched
source/build. Build/VM harnesses run sequentially. Shared checkout and review VM
remain untouched. Draft/review delivery follows acceptance; merge is separate.

Clean runtime/acceptance source `bac25c8d` pins UI `65ab080a` and Apps `6b2b00a3`.
Full widget and desktop host suites, guarded file-change contracts, folder/picker/
chooser checks and widget-theme preview pass. Portable CTest passes all 11 cases;
ASan/UBSan CTest passes 10 (instrumented symbol-boundary test excluded,
plain boundary passes separately). Focused folder-picker and chooser sanitizer
checks pass. Independent source and evidence reviews find no blocker.

Both normal and dialog-refusal Files transfer VMs pass nested/empty destinations,
root alias browsing, keyboard and pointer cancel/accept, unavailable-folder
recovery, exact copy/move bytes and collision preservation, destination selection,
Back/Forward, sibling independence, accepted copy through Close, two document
retirements, reaped worker pool and restored process baseline. Guest fsck and
offline generator/allocation checks pass. Existing Files/Open With and actual
Text/Preview pointer/lifecycle regressions pass, including failed-save/cancel
retention, exact files and cleanup. Metadata snapshots are asserted by host and
backend guard tests; guest proof establishes real resulting file bytes.

Screenshots received expert inspection: path and primary action fit, folder-only
empty state is accurate, and failed browse disables confirmation. No participant
study or physical-device acceptance is claimed. Three harness-only failures
(pointer trace removal, diagnostic spelling and diagnostic consumption) retain
raw disks/logs/screenshots; none count as acceptance or required a runtime fix.
Evidence/receipt: `build/review/files-folder-picker/`; a verified evidence and
matched-artifact archive is retained under `.local/app-proof/files-folder-picker/`
outside build cleanup. No external fsck.exfat or real power-loss acceptance.

Review delivery: [SrvrUI #5](https://github.com/PaulMDemers/SrvrUI/pull/5),
[SrvrApps #10](https://github.com/PaulMDemers/SrvrApps/pull/10), then
[SrvrOS #359](https://github.com/PaulMDemers/SrvrOS/pull/359). The final journal
commit receives a clean matched build and byte-identity comparison with accepted
runtime; the receipt records exact revisions. Ready for dependency-order
integration; merge is separate. All owned guests are stopped. Shared checkout
and review VM remain untouched. No further feature is needed for this target.

### Files folder-picker integration — November 4, 2026

User authorizes UI5, Apps10, OS359 integration in dependency order and merged
verification in isolated `SrvrOS-app-quality`. UI5 merged `b3fa806a61e2be362bdf9411468d2f44cdcb984b` first;
Apps10 merged `b2b93f65dd0c4ae8d2bafdba465907b02c83ad29` second. Both merge trees exactly match the accepted
UI `65ab080a` / Apps `6b2b00a3` candidates. Reconcile OS main `5f670602`, whose
changes since the feature baseline are documentation and Haswell host tooling
only; preserve those six files and the matched Ports pin. No app/session/kernel
runtime overlap exists. Accepted feature evidence remains tied to `bac25c8d`.

The merged dependencies receive focused host checks, a clean matched build and
runtime artifact comparison before OS359 merge. Actual merged OS source receives
a matched build and normal/refused-dialog Files transfer VMs; exact merge,
provenance, host/VM receipts and byte comparisons are recorded under
`build/review/files-folder-picker-integration/`. The full original Files/Text/
Preview, widget, portable and sanitizer acceptance remains valid for identical
runtime bytes. Shared checkout and review VM remain untouched; owned guests run
sequentially and stop at test completion. No physical or power-loss acceptance.


### November 4: PR317 final merge qualification passes

Integrated main6ee13fb8 into clean candidate4fa518eb with current module pins and
fresh ordinary kernel/userspace build. Focused strict/sanitizer/futex/current
scope/preferences/picker tests pass; corrected exec-scope host allocation stubs
preserve owner-detach checks. Five sequential Q35 guests pass session-scope/init/
orphan retirement, nested/routed endpoint/input/terminal reclaim, storage+HID
retirement/reclaim, full threadstress and E1000 netabi. All task guests stopped;
review VMs6233/61610/85869 remain untouched. Payload and logs survive build cleanup
at `.local/kernel-audit-evidence/pr317-merge/`. Earlier setup failures retained.
No physical media/boot or PR334 public/JSC acceptance. User authorized PR317 merge;
continuing audit starts from the merged baseline.

### November 4: PR334/WTF/JSC audit continuation

PR317 merged as `5f4f6fc6`; its actual tree matches reviewed `d784705a`, with the
recorded audit-document delta from tested `4fa518eb`. The frozen PR334 companion
packet `ee207df0/e404d84` contains 568 files. Independent checks cover 1,661 and
1,288 source blobs, 292 linked function bodies, 1,058 named relocation values and
32 prepared suite inputs.

Only the unchanged-input and storage preflight cleared for the bounded seven-case
single-CPU, no-NIC experiment. Its actual `qvdnmbic` run reached one main-register /
red-zone marker, then the first WTF case exited 134; the six remaining cases did
not run. The raw boot, case and serial identities are recorded in the kernel audit
ledger. At that observation, owned QEMU 11532 was stopped and protected review
QEMUs 6233, 61610 and 85869 were alive and untouched. At later documentation
closeout, those four PIDs are absent; available evidence does not establish when
or why the protected QEMUs exited. The original 134 remains unattributed, and no
WTF/JSC, sole-root GC, full ABI, SMP or public capability acceptance follows.

The canonical WTF retirement correction in Ports `224ed6a`, staged by OS
`7c59ab8e`, independently passes 35 strict and 35 ASan/UBSan actual-source cases,
including four intended old-source failures. At this audit checkpoint, a fresh
target build, linked-code review and guest qualification remained pending. This
records the checkpoint only; it is not a renewed browser or JSC signoff. The
separate QEMU 24675/LLDB diagnostic attempt timed out after 100 seconds without
terminal capture or attribution. Earlier process snapshots reported no active VM; they do not negate
the later confirmed attempt. Tool-reported errors during diagnostic setup and
source-only resume were retained in the audit record; no alternate chat was used
to route the debugger operation. The complete limits and evidence references are
in [the kernel isolation audit](../audit-kernel-isolation-2026-11-03.md).

### xz current-main merge review — November 4, 2026

User authorized readiness review and dependency-order merge of SrvrPorts #10
and SrvrOS #363. Actual main `5f4f6fc6`, including the merged kernel isolation
work, is incorporated in clean tested commit `df34da93`. Resolution preserves
both xz diagnostic targets and main's workspace GPT driver, and retains both
host-record additions. Independent port and resolved OS reviews found no blocker
within the bounded profile. Neither PR has hosted checks configured.

Fresh matched build and two-boot guest receipt
`build/review/xz/20261104-145029-1yu8f806/receipt.json` pass interoperability,
format/memory/output refusals, allocation failure and 64-cycle mapping cleanup,
repeated blocked-I/O SIGINT/SIGTERM and cancellation after observed codec progress.
The fresh production CLI ELF hash remains the original reproducible-build hash.
Current-main memory samples and requested allocation peaks match the earlier
record; they remain codec/requested-byte and sampled-mapping measurements, not
RSS or guaranteed process peaks. The cooperative in-call latency limit remains.

`build/review/xz-terminal/proof-sb7vr3em/receipt.json` passes the actual graphical
workflow. Expert inspection confirms useful bad-input feedback, two Ctrl-C
recoveries and the exact restored report plus usable prompt. Fresh ports smoke
passes with `leaks=0 fat=0 errors=0`. Matched build metadata and the combined
review record are under `build/review/xz-merge/`. This delivery note changes
documentation only; implementation acceptance remains tied to `df34da93`.

No shared libc/kernel blocker was found. Integration requested a concrete shared
resource handoff while profiles awaited the heavy slot; all xz guests were already
stopped and the slot was explicitly released. No more compile/VM work is planned;
any new need must coordinate before launch. Integration checkout and protected
review VMs remain untouched. Both PRs are accepted for the authorized port-first,
OS-second merge; linked PR state records the delivery result.

### GNU diff and automatic CLI queue — active November 4, 2026

User authorized GNU diff 3.12 in separate `SrvrOS-ports-diff` from actual main
`a90bf57e`, with automatic review/merge/proceed through the finite queue in
[cli-port-queue.md](../cli-port-queue.md). Parent owns root build/staging/docs,
independent verification and GitHub delivery; port/test helpers own disjoint
files. The integration checkout and protected review VMs are excluded.

Initial scope is the bounded comparison/review proposal. Source signature and
pristine provenance must be verified; SDK/gnulib compatibility, input/allocation
bounds and cancellation remain gates. No shared libc/kernel edit is planned.
Installation stopped its owned work and explicitly released; profiles
relinquished its next turn pending a kernel range-I/O prerequisite. Integration
granted one bounded GNU diff compatibility/matched-build and 512 MiB guest window
at 15:21 America/New_York (20:21 UTC). The port helper owns the single -j2 build
token; parent launches no competing job. This window must be explicitly released,
and later qualification/queue rows require a separate coordinated handoff.
### Find Files bounded Contents search — verified November 4, 2026

User authorizes bounded content search alongside unchanged filename search in
isolated `SrvrOS-app-quality`. Base OS `a90bf57e`; consume pinned recursive
submodules, including recent kernel/USB retirement and xz integrations. Own
Find app/readonly worker, mode-aware search validation/protocol, focused tests,
disposable generated-disk VM acceptance and documentation. No shared checkout,
review VM, native media, index/regex/snippets or kernel/filesystem service changes.

Name remains the default and preserves v1 replies and existing kind filters.
Contents uses literal UTF-8 matching, ASCII-only case folding and one result per
regular text file. Bound files to 64KiB, aggregate reads to 16MiB and enumerated
paths to 65,536, retaining the app's 60-second timeout and 256-result cap. Skip and
report unreadable, non-text, oversized or observably changed files. v2 replies
separate content results from name validation; preserve canonical path/root,
metadata, duplicate, count and whole-snapshot validation. Stop/restart/close must
retire the read-only worker and immutable run snapshots must resist input edits.

Acceptance: unchanged names/kinds and Open/Reveal/copy-path, positive/negative
literal matches including UTF-8 and chunk boundaries, binary/empty/oversize/read
failure and stat races, exact budgets/caps, malformed/truncated/mismatched-mode
responses, cancellation/restart/close, current-profile root, narrow rendering,
source/pins/build provenance, guest fsck and offline allocation. One build/VM at
a time. Implementation, independent review and checks precede review delivery;
merging is a separate action.

Clean accepted runtime `0336341b` pins UI `5cd6ddb0`, Apps `da891161` and Ports
`fc51ddb4`. Full desktop/widget host suites, focused matcher/decoder/worker/app
and command-job tests pass. Coverage includes original v1 names/kinds, v2 mode
mismatch and atomic malformed-reply refusal, literal Unicode/ASCII matching,
short/EINTR/failed reads, metadata races, all limits and exact-boundary conservative
flags. Partial failed reads consume the 16MiB budget and all opened descriptors
close. Eleven plain portable CTest cases and ten sanitized cases pass; the
instrumented symbol-boundary test is excluded, with plain boundary passing.
Focused matcher, worker and app ASan/UBSan checks pass on the host.

Both matched generated-disk guest proofs pass on the same committed source.
The full Name regression covers Files/global launch, root/kind filters, 256 of
300 results, open/reveal/copy and exact saved data, failures/empty results,
compact Name and Contents, Help and guest/offline integrity. The Contents proof
finds text in unrelated filenames, rejects binary/invalid UTF-8/oversize fixtures,
preserves root boundaries, returns 256 of 300 matches, stops after 16MiB with a
Partial result, cancels/restarts and closes a busy worker, restores the process
baseline and preserves all source bytes. Both guest fsck and independent offline
allocation/generator checks pass. Cancellation is observed after accepted worker
start; the exact in-flight syscall is not traced. The unchanged 60-second timeout
is checked by host command-job tests, not an additional minute-long guest wait.

Expert rendered inspection confirms readable mode labels and usable results at
280x240, and clearly prioritised Partial/read-limit status at normal size. Host
and rendered review corrected compact height, initial query focus and original
query context. Retained harness-only failures (dock assumptions, obsolete resize
targeting and JSON receipt serialization) are excluded from acceptance. Completed
prior proofs remain historical evidence. Host architecture-mismatch linkage was
corrected before app sanitizer execution; it is not a runtime result.

Evidence: `build/review/find-contents/receipt.json`; matched raw images, logs,
screenshots and provenance are retained there, with a verified archive under
`.local/app-proof/find-contents/` outside build cleanup. Final documentation
source receives a clean matched build and byte-identity comparison with accepted
runtime. Review order is [SrvrUI #6](https://github.com/PaulMDemers/SrvrUI/pull/6),
[SrvrApps #12](https://github.com/PaulMDemers/SrvrApps/pull/12), then
[SrvrOS #368](https://github.com/PaulMDemers/SrvrOS/pull/368). Ready for review and
integration; merge is separate. No index, regex, coherent snapshot, native media,
external fsck.exfat or real power-loss acceptance. All owned guests stopped;
shared checkout and review VM are untouched. No further feature is required.

### Find Contents dependency integration — November 4, 2026

User authorizes UI6, Apps12, OS368 integration in that order and merged
verification in isolated `SrvrOS-app-quality`. UI6 merged `3a695ce51e06af0a7ab9c21beedcb8dfe221be9c`;
Apps12 merged `7d72518acd2b4e7c28e2aad4cfce4954261ee2f2`. Both merge trees match accepted UI `5cd6ddb0` and
Apps `da891161` exactly. Preserve current OS main `8c891b20`, including dedicated
Haswell firmware diagnostics, host tooling/tests and portability fixture fixes.
Ordinary desktop capture gates remain unchanged without the explicit diagnostic
token; no Find, session, filesystem or app worker runtime overlaps were found.

The OS pins merged dependencies, runs focused Find/command-job and new firmware
host checks and builds matched artifacts before OS368 merge. The actual merged
source receives a matched build and fresh full Name/Contents VMs. Exact source,
pins, artifact comparison and receipts are recorded in
`build/review/find-contents-integration/`. Both prior full feature proofs remain
historical evidence; fresh proofs qualify the merged kernel. All guests are
owned/disposable and sequential. Shared checkout and review VM remain untouched.

Seven superseded owned Find raw proof disks were removed only after checking
size/SHA256 against the already round-trip-verified archive and rechecking the
archive SHA256. Restore paths/hashes remain under
`.local/app-proof/find-contents/archived-superseded-images.json`; current accepted
raw disks remain. No evidence was discarded. No physical-media/power-loss claim.

### GNU Patch queue source preparation — November 4, 2026

The authorized finite CLI queue permits source preparation while GNU diff waits
for a separately coordinated combined-cap fixture. Separate `SrvrOS-ports-patch`,
branch `ports/patch`, starts at actual main `88a95f9a`; integration/review checkouts
remain untouched. Managed worktree creation rejected the nested source root, so
the isolated worktree was created through Git from the owned diff clone. No
compiler/configure/build/guest runs are authorized for this row before GNU diff
delivery, current-main reconciliation and a fresh resource window.

GNU Patch2.8.1 is pinned to archive SHA256
`3240c7959c5347c8ed347e3c4201c0337bf4240d5cf09d68889e58eeaba30e17`;
its direct signature was independently verified against primary fingerprint
`259B3792B3D6D319212CC4DCD5BF9FEB0313653A`, with PGPy trust/revocation limits
retained. All578 regular imported files match the authenticated archive.
Adapt only a generated copy; preserve all licenses.

Proposed useful profile: `patch -i PATCH -o NEW_OUTPUT SOURCE`, single unified
file section, explicit existing regular source and exclusive distinct new output.
Noninteractive forward-only/fuzz0, no in-place/backups/reject files, Git/rename or
create/delete semantics. Preserve source and clean up owned output/temp on failure
or cancellation; bound actual source/output to256KiB/8192lines/64KiB lines and
patch to1MiB/32768records/128KiB lines, with declared hunk ranges checked before
allocation. Qualify zero-count changes, removed dash-prefixed content, missing
final newline, multi-hunk cases, failed/malformed inputs, caps, allocation/output
errors, cancellation and two clean builds through genuine GNU parser/engine.
Status contracts are GNU patch0success/1unapplied hunks/2trouble, independent of
diff's equal/different contract. Source-only adapter/test helpers own disjoint
files; no fake shared capability or next-port acceptance is claimed.
GNU diff checkpoint: genuine core and gnulib link, and the first isolated guest
passes exact labeled output, statuses, NUL refusal and fsck. Full harness stopped
before QEMU at xorriso error 32 while internal storage was below reserve; the
window was released. All files/links in task-owned diff/xz build/evidence trees
were verified before relocation to dedicated external APFS `SrvrOSCLIQueue`,
backed by `/Volumes/miniTB/SrvrOS-CLI-queue-20261104.sparsebundle`; old paths are
symlinks, and volume-root manifests retain every SHA256/link. `TMPDIR` and build
caches use the owned external volume. Require ≥2 GiB free on internal, output,
temp and backing filesystems before each heavy launch. Current source is merged
with actual main `88a95f9a` and exact merged Apps/UI pins; guest evidence on this
source remains pending. Integration relayed a fresh explicit ≤40-minute window
for a matched incremental -j2 build, two clean diff rebuilds/native tests and at
most six sequential 512 MiB guests, stopping/releasing on failure or expiry. No
standing reservation applies to later queue entries.

### GNU diff bounded qualification — ready for dependency-order delivery

All bounded gates pass on clean source `5796a9cd`, reconciled with main
`70c3ea0f`. The full two-boot proof at
`build/review/diff/20261104-164420-i8c5qkr8` includes a changed input simultaneously
256 KiB, 8192 lines and a 64 KiB line, exact GNU references and host GNU Patch
roundtrips, allocation refusal/recovery, source preservation, saved reboot bytes
and clean guest fsck. Repeated signals after comparison progress and observed
held-output stall return exactly 130/143 with unchanged flags. The stalled pipe
contains 65534 bytes while POLLOUT remains true; the previous failed assertion
and the earlier pre-QEMU ISO failure are retained as historical failures.

Actual Terminal/less/error/readback and expert screenshot walkthrough pass on
the same packed runtime `258775bcfa0102cd1ca1c666e6005fa63f155198eed634569c709ce9ee5811b6`.
The full 491-line CLI and ports regressions each pass with clean fsck. Two clean
GNU core/gnulib and diagnostic builds match against the same SDK objects, with
production ELF `83a5f8a0c7e803cf0c5e716f1e202b4918561dfbc461ed3fa75de41499d7d714`.
Native upstream scripts have three PASS and one expected large-subopt XFAIL;
guest input fixtures are separately labeled. No full guest-suite, independent
SDK/whole-image reproducibility, RSS/true peak, traced syscall wait, in-call
latency, physical-device or representative-user claim. No shared libc/kernel
change or unresolved bounded-profile blocker.

Independent source/evidence review passes. [Portable evidence](../assets/screenshots/diff-manifest.json)
and a readback-verified archive of all 4083 files/links plus source/payload copies
survive outside build cleanup in ignored `.local/cli-port-evidence/diff/`
(archive SHA256 `8dc2bf0a2e75b55ee355d404eb4a7785c68c28c09810fa531976bba14922c5ef`).
Final documentation/gitlinks change no tested runtime source; exact-head/tree
and port-pin checks guard [SrvrPorts #11](https://github.com/PaulMDemers/SrvrPorts/pull/11)
then [SrvrOS #369](https://github.com/PaulMDemers/SrvrOS/pull/369). Linked PR states
record delivery. All owned jobs stopped and each resource slice was released.
GNU Patch source-only preparation is isolated; further builds require its own
finite handoff after diff delivery. Review VMs and integration checkout remain
untouched. No further diff feature is required for this target.

GNU Patch compatibility work now consumes delivered diff: ports `4da8a98b`
and OS `3fcf2630`, with exact merged trees and port pin verified. Its separate
checkout reconciles both mains. The explicit ≤30-minute first window covers
SDK bootstrap, genuine cross-config and port-local compile fixes at ≤2 jobs,
then one 512 MiB initial guest only after both binaries link. Stop/release on
shared blocker, first runtime failure, reserve breach, expiry or completion.
Full qualification is separate. External build/cache/temp and checked reserves
apply; no unrelated shell quoting or shared runtime change is authorized here.

### GNU Patch first full qualification — incomplete

Clean `37139e18` with published ports `de7adcea` passes the matched build,
two clean GNU core/gnulib/diagnostic rebuilds against the same SDK objects,
and selected native tests (two PASS, one expected `dash-o-append` XFAIL).
The two-boot harness at `build/review/patch/20261104-174642-s7p0g0jh`
stopped at its outside-fixture artifact comparison: root gained `.srvros/meta`
and the intended `patch-test`, while Home/tmp entries are unchanged. Both
guest fsck checks completed. Probe observations are retained, but the overall
receipt remains FAIL and no acceptance is inferred from assertions not reached.
The five later guests were not run. All owned jobs stopped and the resource
window was released immediately; diagnosis is source-only until a concrete
correction and fresh finite handoff. Integration checkout and review VMs remain
untouched. No shared libc/kernel blocker has been established.

The later user closeout instruction, relayed by integration, limits this work
to finishing and verifying GNU Patch Ports12→OS370, updating documentation and
status, then stopping. Grep/sha256sum are deferred; their source-only research
creates no implementation or launch authorization. The metadata-sidecar harness
correction at `1ec87276` validates complete records and passes host-only retained
605-row and six malformed-input checks. Fresh guest qualification and remaining
integration gates are still required before merge.

### GNU Patch corrected qualification and remaining miniport caller

Clean `328c2a3a` passes the corrected two-boot Patch, two-boot diff interoperability,
Terminal functional/expert and full 498-command CLI/fsck gates. Exact paths are
in `docs/cli-port-queue.md`; production/diagnostic binaries match prior clean
rebuilds. The original failed artifact receipt remains failed. Six owned guests
stopped and the resource window was released early. Ports regression was not
run because the shipped miniport example retained the old Patch syntax.
`dea65ffc` corrects it to explicit separate output, safe labels, build from the
patched copy and conditional original-source preservation. A fresh finite
data-refresh/ports-guest handoff remains required, after filesystem/profiles
turns. The actual `db95fc9b` main is reconciled; its changes here are docs only.
No shared libc/kernel change, physical claim or next-port implementation.

The final `d32133b3` data refresh passed its build, but failed the strict
initramfs byte-identity predicate before QEMU. The archive embeds the changed
data image; only the intended shipped script differs across 392 logical disk
entries, and all named ELF payloads are unchanged. Old archive member bytes/
inventory were not retained, so no member-equivalence acceptance is claimed.
The failure is preserved and the slot released. Current payloads are frozen
and readback-verified outside build cleanup. Fresh full guest qualification on
the final payload is required; no ports guest or merge occurred in that slice.

Fresh qualification candidate reconciles filesystem PR366 `7b1bfcb8` and
actual main `72fde837` through `a7563231` without conflicts. Incoming changes
are host inspection/test and documentation only; target runtime/ABI and port
pins are unchanged. The new matched payload, archive members and disk manifest
will be frozen outside build before seven fresh sequential guests. Browser
owns the current resource turn; no new build/guest is launched until handoff.

### GNU Patch final bounded qualification — complete

Clean `60baca64` with runtime ports `de7adcea` reconciles actual main `72fde837`,
including filesystem PR366. Before guests, ten actual payload files, 146 tar
members and 392 logical disk entries were frozen/readback-verified outside build.
Seven fresh sequential 512 MiB guests pass: Patch and diff interchange two boots
each, actual Terminal functional/expert, full 498-command CLI and full ports.
The shipped miniport uses separate output, installs the patched program and
confirms its original source remains unchanged. Fsck is clean. The final receipt
is `build/review/patch/final-qualification-receipt.json`; public screenshots and
scope are in `docs/assets/screenshots/patch-manifest.json`. All frozen payload
and earlier SDK-object hashes remain identical after the runs.

Two clean GNU core/gnulib/diagnostic rebuilds use the same SDK objects; native
selected tests have two PASS and one expected XFAIL. No full guest upstream
suite, whole SDK/image reproducibility, RAM/RSS peak, traced in-call cancellation
bound, user-study or physical acceptance claim. Historical failures remain failed.
The missing old-container member proof was resolved through fresh qualification
on the retained final payload. No shared runtime or shell-quoting change.
Independent review finds no bounded-profile blocker. All jobs stopped and the
resource window was released early. Ports12→OS370 ordered delivery and exact
head/tree/pin checks follow; linked PR states record delivery. Then stop: Grep
and sha256sum are deferred under the later closeout instruction. Integration
checkout and review VMs remain untouched.

### GNU Patch delivered and verified — closeout stopped

Ports12 merged `72f3d6fad7423aa06ce4fd4f4ab611b4a4930ac3`, then OS370 merged
`3e3275139d7bac169c2b06816cbca3d3f2623708`. Both merge trees equal their exact
reviewed heads (`6ff5eda`, `0ba39ba3` respectively), and OS pin `6ff5eda` is
reachable from merged port main. Actual remote heads/PR states were verified.
The final documentation/pin changes do not change the qualified runtime.

All seven fresh guests, same-SDK clean GNU rebuilds, selected native tests and
independent source/evidence review retain their bounded claims above. The
outside-build archive verifies 2,199 entries, SHA256
`3a33ed5bd9138781e3e630ec3830c2eba210cac083f2279b51b0744815f3f64e`; source,
frozen payload/inventories, accepted/failed proofs and restore records survive
build cleanup. Final delivery/review receipts are under ignored
`.local/cli-port-evidence/patch/`. Integration received exact merges, trees, pin
and receipt locations for aggregate PR373. All owned jobs stopped and resource
windows released; protected integration checkout/review VMs remain untouched.
No further bounded Patch feature is required. Stop under the later closeout
instruction: Grep and sha256sum are deferred, with no new heavy reservation.


### Final browser integration reconciliation — November 4, 2026

The user now requests final merges, documentation and a fresh main checkout with
recursive pinned submodules after all build/VM artifacts are removed. The
coordinator owns aggregate cleanup; this browser checkout and borrowed toolchain
remain required until integration verification finishes. No new browser feature
or production signal-capability enablement is in scope.

Actual OS main is d930ed3c and Ports main72f3d6fa, verified with explicit fetch,
remote branch refs and the GitHub refs API. Ports cleanly merges main at e3c7067;
its libc++/ICU/libm/WebKit implementation trees stay byte-identical to7d10cb5.
The OS reconciliation combines both sets of test targets and dated records,
keeps session163/stream168 and isolated signal164–167, and retains the session
lifetime accounting alongside signal image/trap retirement in spawn/exec/reap/
exit. The reviewed experimental gate now rejects session/stream calls before
backend effects; normal builds retain both APIs. Actual-prefix admission and
normal lifecycle/stream regressions, matched SDK/dependency/JSC rebuilds and
fresh guest verification are pending in serialized resource windows.

The initial accepted four-guest evidence is now portable under
`docs/assets/evidence/pr334-initial-smoke`: local path spellings are replaced by
named tokens, original and published hashes are explicit, and synthetic serial
bytes remain intact. This is historical6b5ebaf7/d99565f acceptance, not a fresh
main-integrated result. PR310/Ports4 are source predecessors carried by reviewed
blob/recipe reconciliation rather than literal ancestry; their coverage must be
checked before closing them as superseded by the merged replacements.


### Late main browser reconciliation — November 4, 2026

After fresh A–E verification at0a3f5981/af1421b, actual main advanced to
f11ce344 through the Air6,1 read-only cache diagnostic. The coordinator released
the checkout and serialized resource slot for a bounded reconciliation. The
merge980590f7 is conflict-free. Incoming ordinary-kernel changes are the compiled
cache-reader unit and exFAT conditional line layout; the new kmain diagnostic
selection is AP-probe-only. Shared SDK, signal/process/scheduler and port source
are unchanged. No physical-device acceptance is imported.

The earlier normal-build attempts remain failed with no guest launched: the
missing recursive modules, host-compiler argument split and an existing ISO
symlink were setup failures. The exact pinned submodules are now initialized,
the compiler wrapper uses one absolute executable token, and only the ISO
symlink was retired while its external target stays intact. The prior kernels
and original A–E evidence retain their attribution. New matched kernels, focused
cache/admission/lifecycle checks, retained SDK/JSC input verification and fresh
four-guest qualification are pending before the coordinator's normal-OS retry.


### Final normal desktop/session verification — November 4, 2026

At clean a7f71411/af1421b the matched normal build, desktop shutdown and
session guests pass in104.210s. All four shutdown choices, five expected file
payloads, pre/post generator/allocation checks and restored process baseline
pass. The matched/generated fixture has no independent fsck claim. Session
checks include scopeprobe twice, live init, lifetime, PTY and syscall ABI. All
guests stop and groups retire. Host setup failures (uninitialized submodules,
compiler argv, ISO symlink, missing Pillow) remain failed and separately saved.
The successful host test uses disposable Python3.14.6/Pillow13.0.0. Portable
results are in the integrated smoke bundle; final docs/pin changes retain the
runtime attribution above. No physical or broader browser acceptance is added.

Ports9 merged at `89f22a967415297cc6af9229c2bee950932b4aee`; its tree equals reviewed
`eb8468df24044d63626a0c0f76b90f024dffc244`. The OS pin now names that actual
merge commit. Relative to the qualified af1421b port implementation, only
PORT.md documentation changed; this pin promotion adds no runtime code.

### GNU Grep queue resumption, November 22, 2026

The user resumed the bounded CLI queue. Separate `SrvrOS-ports-grep` at OS
`b275e57d` owns the GNU Grep 3.12 source, port-local SDK build and guest fixtures.
`ggrep` preserves existing compact `grep` callers and adds single-file or finite
stdin search with fixed strings, genuine BRE and ERE, C locale, count/quiet
and explicit admission limits. GNU's direct release signature and SHA-256
were verified against the published signer fingerprint. The compiler/guest
window follows the browser owner's release. No protected checkout or VM was
used. The OS pin's Pro checkpoint logging call needs owner coordination before
using a new Ports main pin. This is separate from the Grep port.

GNU Grep qualified on clean `0241ba87` with composite Ports `9fdd187`.
The 19 GNU reference cases, 14 refusals, five disposable guests, Terminal
walkthrough, 498-command CLI and ports regressions pass. Two clean component
rebuilds match the same SDK objects and native tests record five PASS and one
SKIP. The heap, interrupt and evidence scope is recorded in
[the Grep receipt](../assets/evidence/ggrep/receipt.json). Exact tested source,
boot payload and prior failed receipts are retained outside build cleanup.

Ports #15 merged `f96d91c3` with its reviewed tree verified. OS #503 stays
draft on the qualified composite until the Pro checkpoint logging owner
approves its separate landing path. The candidate keeps the OS-main logging
behavior. Current main `28eb6291` is reconciled with host-only incoming changes.
All Grep guests stopped. The integration checkout and review VM were untouched.

### Grep pin reconciliation, November 22, 2026

Ports #16 proposes the checkpoint logging line already deployed in OS pin
`276eb1b`. The exact source file matches the deployed one, and the only other
change relative to the prior qualified composite is Grep port documentation.
Integration agreed with the separate review path. The owner review request is
posted on Pro bringup PR19. Owner disposition is pending.

The rebased OS candidate `b69f84cb` on actual main `b95bc096` with proposed
Ports `9d42e0f` passes the clean matched build, two Grep boots, ports regression,
Terminal functional and expert review, and all 498 CLI commands with clean
filesystem checks. The [pin receipt](../assets/evidence/ggrep/pin-receipt.json)
records artifact hashes and scope. A verified archive outside build retains
403 entries. The four older raw guest disk copies were retired after matching
readback from the earlier qualification archive. All owned guest and build
processes stopped. The integration checkout and review VM are untouched.
Integration approved landing OS #503 with Ports `9d42e0f` on the durable
`pins/srvros-503-ggrep` ref. A fresh independent OS clone initialized the exact
Ports gitlink and fetched the dedicated ref. Ports #16 remains open for owner
review of promotion to Ports main. The archive was retired during cleanup.
Compact evidence and manifests survive. Start sha256sum after OS delivery.
