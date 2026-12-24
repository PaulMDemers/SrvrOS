# SrvrOS software packages

A `.srvpkg` file distributes prebuilt SrvrOS software. A system package can
carry commands, libraries, headers, shared data, and `.app` directories in the
same payload. A profile package carries one app bundle. A package ID controls
upgrades and removal. A bundle ID controls launch, Search, and Open With.
[Application bundle format](application-bundles.md)

The host tool packs, inspects, and verifies both scopes. SrvrOS installs
profile packages from Packages, Files and Terminal. Terminal also supports a local
[reference repository](#reference-repository) for profile packages. Image
administrators can [install system packages](#system-installation) in a
separate system image on the build host. Administrators can also
[install live add-ons](#live-system-installation) from a provisioned guest.

## Format 1

The package is an uncompressed `ustar` archive containing these regular file
members in this order.

```text
srvpkg-format
manifest.json
signatures.json
payload.tar.gz
```

`srvpkg-format` contains the bytes `31 0a` (hex). `manifest.json` is a UTF-8
JSON object. It contains the source metadata below plus `files` and `payload`,
which `pack` supplies. JSON objects have unique keys. Format 1 uses integer
JSON numbers and rejects unknown fields in the package manifest.

```json
{
  "id": "org.example.sketch-tools",
  "name": "Sketch Tools",
  "version": "1.2.0",
  "revision": 1,
  "platform": "x86_64-srvros",
  "abi": "srvros-static-1",
  "scope": "system",
  "requires": [],
  "applications": [{"id": "srvros.sketch", "path": "apps/Sketch.app"}]
}
```

Package IDs and application IDs use up to 63 characters. Each of at least two
dot-separated labels starts with a lowercase ASCII letter and continues with
lowercase letters, digits, or hyphens. `srvros.*` is reserved for system
packages and their apps. The name is 1–96 printable ASCII characters without
leading or trailing whitespace.

Versions are three decimal integers with up to nine digits each and no leading
zeroes. Compare the three integers, then the positive packaging revision
(maximum 2,147,483,647). Each `requires` entry contains an `id`, `version`, and
`revision`. Those three fields alone pin an exact release. To allow an
interval, add both `before_version` and `before_revision`. The first
release is included and the upper bound excluded. For example, this
requirement accepts Hello from 1.0.0 revision 2 up to, but excluding,
2.0.0 revision 1.

```json
{"id":"example.hello","version":"1.0.0","revision":2,"before_version":"2.0.0","before_revision":1}
```

Both bounds use numeric version and revision order. Empty, reversed or
partial ranges are invalid. Exact-only installations retain the original
receipt format. Receipts with ranges store both bounds in format 2.
Older clients cannot install these manifests or read format 2 receipts.

A manifest carries up to 64 distinct
dependencies and up to 32 distinct application IDs and paths. An application
path names one `.app` directory directly under `apps/`. The package verifier
checks the enclosed bundle and compares its ID with the declaration.

`files` is the complete inventory in ASCII pathname order, with directories
before their descendants. A directory entry has `path`, `type` (`directory`),
and `mode` (493, or octal `0755`). A regular file entry has `path`, `type`
(`file`), `mode` (420 or 493), `size` in bytes, and `sha256` in lowercase hex.
`payload` holds the compressed member's `size` and `sha256`, plus
`unpacked_size`, the sum of the regular file sizes.

The payload is one gzip member containing an uncompressed `ustar` archive.
Headers and file data appear in inventory order. Use regular typeflag `0` and
directory typeflag `5`. Use `ustar\0` magic and `00` version. Outer members
use mode `0644`. Both archives use zero numeric user ID, group ID, and time,
empty owner, group, link, and device fields, and zero-filled unused bytes.
Numeric fields use leading octal zeroes and end with NUL. The checksum uses
six octal digits, NUL, and a space. A directory header adds a trailing slash
to its inventory name. Use the `name` field alone when it fits, or split at
the first slash that fits the `prefix` and `name` fields. Zero padding aligns
members to 512-byte blocks. Both archives end with exactly two zero blocks.
The host packer uses Python's `tarfile.USTAR_FORMAT` for these headers and a
zero gzip timestamp. [Python tar formats](https://docs.python.org/3/library/tarfile.html)

Payload paths are relative, printable ASCII and representable in `ustar`, with
at most 255 characters and 16 components. Empty, `.` and `..` components,
trailing dots and spaces, and the characters `\ : " * ? < > |` are invalid.
Paths that collide under ASCII case folding are invalid. The transport limit
is 268 MiB, with a 2 MiB manifest and 4 KiB signature table. A system payload
can contain 4096 entries and 256 MiB of regular file data. A profile payload
allows the `apps/` and `.app` directories plus up to 256 bundle entries, eight
levels of directories below the bundle root, and 32 MiB of regular file data.
Profile payloads reserve the name `.srvpkg-receipt` for the installed
receipt. The native profile reader accepts archives up to 36 MiB. Native
installation allows up to 16 MiB per regular file and checks installed path
limits. Files review checks available space when the volume reports it.

### Publisher signatures

`signatures.json` is an array of 1–16 records sorted by `key_id`. Each record
contains `key_id`, the lowercase SHA-256 of the DER-encoded Ed25519
SubjectPublicKeyInfo, and `signature`, the 64-byte Ed25519 signature as
lowercase hex. The key signs `SRVPKG-MANIFEST-v1` followed by one NUL byte and
the exact `manifest.json` bytes. The signed manifest binds the compressed
payload and every payload file. A verifier requires a valid signature from a
key authorized for the declared scope and checks the compressed hash before
decompression. It then checks the inventory and passes the enclosed
application tree to the shared bundle validator.
[Ed25519 specification](https://www.rfc-editor.org/rfc/rfc8032.html)

## Host tooling

Use a POSIX development host with Python 3.8 or later and OpenSSL 3 or later.
Packages containing an app require the host build of the shared app validator.
The example uses development keys and the system recipe above. Place the
recipe outside the payload directory.

```sh
make build/tools/srvapp-host
openssl genpkey -algorithm ED25519 -out publisher.pem
openssl pkey -in publisher.pem -pubout -out publisher-public.pem
python3 tools/srvpkg.py pack recipe.json payload -o sketch-tools.srvpkg --sign-key publisher.pem
python3 tools/srvpkg.py inspect sketch-tools.srvpkg
python3 tools/srvpkg.py verify sketch-tools.srvpkg --system-key publisher-public.pem
make test-srvpkg
```

Keep signing keys outside source and payload trees. The payload tree may have
`bin`, `lib`, `include`, `share`, and `apps` directories. Set the host execute
bit on commands and bundle entry points before packing. The packer publishes a
new output using a same-filesystem hard link after writing and syncing the
archive. `inspect` reports unverified metadata without decompressing the
payload. For verification, `--trusted-key` authorizes profile packages and
`--system-key` authorizes both scopes for that invocation. The flags accept PEM
public keys and may be repeated. `--sign-key` may be repeated for multiple PEM
private keys. [OpenSSL key tool](https://docs.openssl.org/3.0/man1/openssl-pkeyutl/)

## Rotate a publisher and revoke a package release

An administrator can replace a package signer without changing the
publisher identity recorded on installations. Use the public policy file
exported by SrvrAppRepo's `publisher.py`. Confirm its SHA-256 with the
operator through a separate trusted channel. The file is itself a
provisioned trust anchor. It is independent of the TUF root.

For each profile, trust the original publisher once. Install or advance
the policy with the confirmed digest.

```sh
srvpkg trust publisher.hex "Example Publisher"
srvpkg publisher-policy publisher.pin SHA256
```

A profile accepts the same bytes or an append-only extension. New
signatures use the active key. Retired keys can authenticate only explicitly
retained archives. Receipts keep the original publisher fingerprint for
ownership, dependency checks and scheduled updates. A revoked release
cannot be verified, installed from cache, selected for profile rollback
or opened by its managed profile ID. Replace it with a newer revision or
remove it. No process is stopped and direct access to executable files
is outside the package manager's control.

For host verification pass the pin as the only trusted key for its scope.
A system policy can also replace the raw boot key at
`initramfs/etc/srvpkg-system.pub`. Rebuild and deploy the trusted boot
image after each manual pin change. Run `srvpkg system check` and replace or remove
affected packages before returning to service. The live installer rejects
revoked packages in proposed selections, including rollback. It can read
old signed archives for repair and crash recovery. Include every installed
archive that must remain readable when preparing a rotation.

The ASCII pin is at most 65,536 bytes with LF-terminated lines. The first
line is `srvpkg-policy-v1 SCOPE OWNER`. SCOPE is `profile` or `system`.
OWNER is the original raw Ed25519 public key as 64 lowercase hex digits.
Each `rotate KEY` selects a previously unused key in the same encoding.
Immediately preceding `keep SHA256` lines retain those exact archive bytes
under the outgoing key. Each `revoke ID VERSION REVISION` bans that
release under every signer in this publisher's history.

### Follow a signed publisher feed

For a publisher using SrvrAppRepo's signed distribution, obtain its
`publisher.feed` and verify the initial SHA-256 independently. The original
owner, repository root and HTTPS CA must also be trusted independently.
For a configured HTTPS source, enroll a profile with the signed file
instead of the manual policy.

```sh
srvpkg publisher-policy publisher.feed SHA256
srvpkg update
srvpkg revoked
```

For a live system, provision the signed system feed as
`initramfs/etc/srvpkg-system.pub` with a matching `srvpkg-system.conf`.
Run `srvpkg system update` and `srvpkg system list`. The newest accepted
signed feed remains in the system repository store across boots. Protect
the store, trusted boot image and profile keys against rollback.

Manual and scheduled refreshes fetch `/publisher.feed` over HTTPS before
catalog metadata. The package manager saves a verified decision even if
the subsequent catalog download fails. A publisher cannot silently change
authority or origin, drop existing decisions or reuse a sequence with
different bytes. Do not delete the saved state. After authority recovery
provision the newer, independently confirmed signed feed again. A raw
manual pin cannot replace an enrolled feed.

Automatic update checks try a newer release for an enrolled revoked
package under normal source, dependency, hold and consent rules. Catalog
refresh alone never grants permission to install software. Check
`srvpkg revoked` or the Revoked entries in `srvpkg system list` after a
failure. Repair manually or remove packages that remain affected.
An expired feed blocks new installations. Refresh it before proceeding.
Existing bans remain effective offline. Installed system commands and
already running programs require separate containment by the operator.

The envelope adds two LF-terminated ASCII lines to the policy above.
`srvpkg-feed-v1 SIGNATURE` carries the lowercase hex Ed25519 signature
over all subsequent bytes, starting with
`srvpkg-update-v1 AUTHORITY SEQUENCE ISSUED EXPIRES ORIGIN`. The authority
is a lowercase hex public key, the sequence is a positive 31-bit decimal
integer, times use UTC `YYYY-MM-DDTHH:MM:SSZ` and the validity window is
at most seven days. The origin is an HTTPS origin without a path.
Refresh accepts the same signed bytes or a higher sequence with a
nondecreasing issue time and an exact extension of the saved policy.

## Installing into a profile

Use a persistent SrvrOS profile. Obtain the publisher's public key and verify
its fingerprint independently before adding it. Convert the publisher's PEM
public key to the 32-byte lowercase hex format on the development host.

```sh
openssl pkey -pubin -in publisher-public.pem -outform DER | tail -c 32 | xxd -p -c 32 > publisher.hex
```

Build the archive with the `profile` scope and a non-reserved package and
application ID. Copy the key and package to SrvrOS. In Terminal, add the
trusted publisher and inspect or verify the file.

```sh
srvpkg trust publisher.hex "Example Publisher"
srvpkg inspect sketch-tools.srvpkg
srvpkg verify sketch-tools.srvpkg
```

In Files, double-click a `.srvpkg` to review the verified publisher, release,
target profile, payload size, and dependency status. Select **Install** to
activate the app. Terminal uses the same transaction through
`srvpkg install sketch-tools.srvpkg`. Use `srvpkg remove org.example.sketch-tools`
to deactivate the package. Search and Open With resolve the active generation.

Install dependencies as separate local packages before installing a package
that requires them. All dependencies must be active in the same
profile. A change that would break an active package's dependency is refused.
Upgrade by installing a higher version or revision of the same package for
the same app ID. A byte-identical active archive can be installed again
without switching generations. The installer refuses downgrades, changes to
an existing release, and taking ownership of an independently installed app.

Trusted keys are stored under `$XDG_CONFIG_HOME/srvros/package-keys`. Package
ownership, the verified signer and archive digest, and dependencies
are recorded in the app generation. The installer verifies the signed snapshot
in memory, stages the bundle and receipt, and replaces the profile's active
record only after staging succeeds. Review checks available space when the
filesystem reports it.

## Managing installed profile packages

```sh
srvpkg list
srvpkg rollback org.example.sketch-tools
srvpkg clean
```

`list` shows the active signed packages in the current profile, ordered by
package ID. Each row includes the package release, application ID, and signer
fingerprint.

`rollback` reactivates the previous retained release of an active package.
It checks the retained bundle, package receipt, and dependencies before
switching. Rollback swaps the current and previous releases, so repeating it
reactivates the release you left. Older profile installs with a one-line
activation record use their newest complete earlier release with a matching
receipt as the initial rollback target. A normal `install` still checks for
downgrades. Activation records written by a new install or rollback require
this runtime or a newer one.

`clean` reclaims superseded package generations and interrupted staging
directories and pending activation records. It keeps each active release, its
rollback target, and any generation with a running executable. After
`srvpkg remove`, the package leaves the inventory and cleanup can reclaim its
files once its applications exit. Complete bundles installed independently
with `srvapp` and profile settings and documents are kept.

### Inspect installed packages and dependencies

```sh
srvpkg show example.postcard
srvpkg why example.hello
srvpkg check
```

These queries use a local snapshot taken under the profile store read lock.
`show` prints the active package, application, signer, original archive digest,
dependency mark and requirements. It also lists the retained release
and its requirements when present.

`why` follows requirements back to the packages that depend on the selected
ID. It labels pins from active and rollback releases separately. Even an
older rollback pin can protect a package from automatic removal. A package
without incoming pins can still be protected by its installation mark,
update enrollment or a running app. Use `srvpkg auto-remove plan` to see
which packages would actually be removed.

`check` validates the readable bundle and receipt records and compares
active requirements with installed releases. It reports missing or mismatched
pins and exits with an error if the snapshot is invalid or a pin is unsatisfied.
A retained rollback release may require different versions. Its pins are
excluded from this comparison. This local check does not rehash payloads,
reverify signatures, fetch packages or perform repairs.

### Inspect recent package history

```sh
srvpkg history
srvpkg history example.hello
srvpkg history --failed
srvpkg history example.hello --failed
```

The current profile keeps up to 128 events, newest first. Each row shows
the UTC time, result, action, package ID, release and detail. The package
filter matches an exact ID. A dash means the field is unavailable or the
event applies to the whole profile. For example, `clean` reports totals
across packages, so inspect the unfiltered history to see those counts.

Installs, upgrades, removals and rollbacks include separate events for
affected dependencies. When an automatic rollback succeeds, `launch`
identifies the failing release, `auto-rollback` shows the restored release,
and `suspend` records the rejected release. A later `resume` shows the
newer release that activated. Use `--failed` to find the original launch
failure or a failed package operation. Omit it to see successful recovery.
Previews, inventory queries and checks with nothing to update add no rows.

History is a best-effort diagnostic stored in the profile's
`$XDG_CONFIG_HOME/srvros/repository/history.tsv`. Writes can be skipped
if the file is busy, damaged or unwritable. Package activation and recovery
work independently of this file. Use `srvpkg list` and `srvpkg auto-update
status PACKAGE-ID` to check current state.

### Hold packages and control dependency removal

```sh
srvpkg hold example.hello
srvpkg holds
srvpkg auto-update plan example.hello
srvpkg unhold example.hello
```

A hold pauses automatic upgrades, first-time automatic dependency
installation and automatic removal for that package ID in this profile.
A hold can be set before installation. It survives removal and a source
change until explicitly cleared. A hold leaves the update enrollment and
rejected-release threshold intact. Unholding a package grants no new
permissions. A coordinated upgrade that needs a held release stays blocked.
The worker rechecks holds after downloads and before group activation.

Manual install, removal and rollback still follow the usual dependency
checks. Launch recovery can still restore a working release of a held
package. Use `srvpkg holds` for the complete list, including absent IDs.
These commands work without a configured catalog.

```sh
srvpkg mark manual example.hello
srvpkg show example.hello
srvpkg mark auto example.hello
srvpkg auto-remove plan
```

Marking a package manual clears its dependency mark without reinstalling
it. Marking it automatic allows future removal only when all other safeguards
permit it. This requires another active package to accept that release,
a current activation record and no retained rollback release. The mark
belongs to the current generation. Neither command runs maintenance or
changes update consent. Holds and mark changes appear in `srvpkg history`.

### Automatically clean inactive generations

Automatic cleanup starts disabled in each profile. Preview the number of
eligible generations and pending markers before enabling it. The preview
also reports how many inactive generations have running executables.

```sh
srvpkg auto-clean status
srvpkg auto-clean plan
srvpkg auto-clean enable
srvpkg auto-clean check
srvpkg auto-clean disable
```

Enabling the setting saves consent without deleting files. A successful
local or repository install, package removal, manual or automatic rollback,
or automatic update check runs the same cleanup as `srvpkg clean`.
An enabled `auto-remove check` also triggers cleanup. When both policies
are enabled, unused dependencies are deactivated before cleanup so their
files can be reclaimed in the same pass. Neither policy enables the other.
Catalog refresh alone leaves package files untouched.

Use `auto-clean check` for an immediate offline pass while enabled. Preview
and manual `clean` work with the setting disabled. The store lock protects
active, rollback and running generations throughout the scan. If a group
activation needs recovery, preview stops without modifying its records.
A real pass first completes activation. A busy repository can defer an
automatic pass. A cleanup error leaves a completed install, removal or
rollback in place. Retry after the conflicting operation or application exits.

Run `make vm-auto-clean` in SrvrAppRepo to exercise desktop cleanup and
uninstall in a disposable profile.

The install store serializes changes and managed bundle launches through Files,
Search, and `srvapp`. These transactions cover process interruption. Physical
power-loss recovery still needs qualification.

## Reference repository

The SrvrAppRepo development mirror publishes immutable archives and signed
[The Update Framework](https://theupdateframework.github.io/specification/latest/)
metadata. Use a persistent profile and a working UTC clock. Transfer the
initial TUF root and publisher public key independently of the mirror.
They authorize the catalog and application code respectively. For a private
mirror, also transfer its public CA certificate to authenticate the server.
Compare the file hashes with the publisher's initialization output. Keep
all private keys off the guest.

The standard cross-build and the self-hosting image both link the pinned
SrvrPorts Mbed TLS client into `srvpkg` and `ca-refresh`. The host tests
build the same profile. HTTPS needs kernel entropy.
Use a virtio RNG device with QEMU. For a local SrvrAppRepo server launched
with `repo.py serve --https`, bring up QEMU user networking and run these
commands in Terminal.

```sh
srvpkg trust /fat/repo/publisher.hex "Reference publisher"
srvpkg update https://10.0.2.2:8443 /fat/repo/root.json /fat/repo/ca.pem
srvpkg source
srvpkg search Hello
srvpkg plan example.hello
srvpkg download example.hello /fat/hello.srvpkg
srvpkg install --repo example.hello
srvapp run example.hello -- --check
```

For a mirror whose certificate chains to the system bundle, omit the last
argument on a new profile. Replace the example hostname with the mirror's.

```sh
srvpkg update https://packages.example.org /fat/repo/root.json
```

The first successful update pins the supplied root and stores the origin,
TLS trust choice and authenticated catalog under `$XDG_CONFIG_HOME/srvros/repository`.
Use `srvpkg source` to see the configured origin, root hash, system CA path
or private CA hash, generation and package count. Subsequent `srvpkg update`
calls reuse those settings. To change mirrors or trust, supply the same
pinned root and new HTTPS settings. Use `--system-ca` in the CA file
position to switch from explicit trust to system trust. Omitting a private
CA by mistake cannot switch trust. Changes require a successful refresh.

### Browse and update apps in Packages

After configuring a source and trusting its publishers in Terminal, open
**Packages** from desktop Search or run `srvpkg browse`. Opening a local
`.srvpkg` file in Files still shows the separate file review screen.

Packages reads the signed catalog for the current persistent profile.
The default source opens first when configured. **Next source** cycles
through the other configured catalogs. **Refresh** or F5 downloads fresh
metadata for the displayed source. The window lists the installed and
available releases side by side. Type a name or package ID in **Search**,
or use **Updates** to show eligible newer releases. A held or suspended
release stays visible in the full list.

Choose a row and **Review**. Pressing Enter in the search field reviews
the first match. The review verifies the requested package and any
downloads needed for installation. Select a row to see its publisher
fingerprint. Use **Back** or Escape to cancel. Choose **Install** or
**Update** to confirm. Confirmation rechecks the catalog, publishers
and download plan. A changed plan requires another review. Installed
apps appear in desktop Search.

Use Terminal for publisher and source configuration, coordinated group
upgrades, management of holds, and administrative system packages.

### Choose a source

An existing profile keeps its original catalog as `default`. Use a name
of up to 31 lowercase ASCII letters, digits or hyphens starting with a
letter. A profile supports 16 sources. Each has its own root, origin, TLS
choice, generation floor, cache and automatic refresh permission.

```sh
srvpkg --source extras update https://extras.example.org /fat/extras/root.json
srvpkg sources
srvpkg update --all
srvpkg search --all Hello
srvpkg --source extras plan example.hello
srvpkg --source extras install --repo example.hello
srvpkg --source extras auto-refresh enable
srvpkg --source extras auto-update enable example.hello
srvpkg auto-update check --all
```

Use the same prefix for `source`, `download`, `list --upgradable`, `upgrade`
and their planning commands. Without a prefix these commands use `default`.
All-source output labels each catalog in name order. A failed source gives a
nonzero exit after processing the others. A plan uses one catalog for all
downloads. Existing profile packages can satisfy dependencies. There is no
implicit fallback or preference for a newer release on a different mirror.

Installed packages, trusted app publishers, holds and recovery settings
belong to the profile. Enabling automatic updates for a package explicitly
selects one source and replaces its previous enrollment, even if the origins
match. Disable the enrollment from that source. The desktop worker and
`auto-update check --all` visit sources with automatic refresh configured,
recheck consent for each and run maintenance once after a successful check.
Use `--source extras auto-refresh disable` to stop scheduled checks without
discarding the pin or the rollback floor.

### Choose a preferred package source

Use `priority` to read a source's profile setting. Supply a number from 0
to 999 to change it. The initial value is 500. To prefer the extras
catalog for a manual install, run

```sh
srvpkg --source extras priority 650
srvpkg candidates example.hello
srvpkg --preferred plan example.hello
srvpkg --preferred install --repo example.hello
```

`candidates` verifies the cached catalogs and reports the preferred
source for one ID. Higher priority wins before release version and
revision. Equal releases with different archive hashes at the winning
priority require an explicit source. Identical archives use the first
source in name order. Priority 0 excludes a catalog from preference
while keeping it available by name.

Use `--preferred` with `download`, `plan`, `install --repo`, `upgrade ID`
or `upgrade --plan ID`. The client checks the eligible catalogs for
each command. An invalid or expired catalog blocks selection. A failed
download or publisher check stops the command. The chosen source supplies
all downloads for that plan. Existing holds still apply. Commands without
a source prefix continue to use `default`. Priorities do not change
automatic update enrollment.

### Cache a profile installation for offline use

With a verified catalog and trusted app publishers, cache the requested
release and its missing dependencies while connected. For a named source
use the same `--source NAME` prefix on each command.

```sh
srvpkg cache example.postcard
srvpkg cache --list
srvpkg plan --offline example.postcard
srvpkg install --offline example.postcard
srvpkg cache --clean
```

The cache is separate for every profile and source. It holds up to 96 MiB
of content-addressed archives per source. `cache` runs the installation
planner without activating packages. Compatible dependencies already
installed in the profile are reused. An interrupted or rejected plan can
leave individually verified archives available for another attempt.

Offline commands never fetch a missing file. They require a current signed
catalog, a working clock, matching target length, hash and identity, and a
valid publisher signature for every cached package. A changed catalog can
require a new download. Refresh and cache again before disconnecting.
`cache --list` shows stored hashes and sizes. `cache --clean` drops these
downloads, preserving catalog pins and installed and rollback generations.

### Rotate application repository signing keys

Bootstrap with the current root from an independent trusted channel. For
an existing source, obtain the intended version from the operator. For
example, to move from version 1 to 3, run the following commands.

```sh
srvpkg --source extras source
srvpkg --source extras rotate-root 3
srvpkg --source extras source
```

The command fetches each consecutive `metadata/N.root.json` from the
configured origin, with a limit of 64 steps. In this restricted
[TUF root update](https://theupdateframework.github.io/specification/latest/#update-root)
profile both the previous and replacement root keys must authorize each
transition. Each accepted root replaces the active cache with a pending
record retaining the origin, CA setting and catalog generation floor.
An interrupted rotation cannot revert to a retired key. Retry the command
to finish. The final root and signed catalog must be current, with a
strictly newer catalog generation. A bad first step leaves the existing
cache intact.

Rotation is explicit. A normal update never switches roots. Review the
new fingerprint and re-enable automatic refresh and per-package updates
if desired. The application publisher key and the independent system CA
update authority are unchanged.

### Catalog validation

The client refuses a downgrade to HTTP after accepting HTTPS. It verifies
the root, timestamp, snapshot and targets signatures, metadata expiry and
linked lengths, hashes and versions.
It rejects an older generation or different bytes at the same generation.
One replacement record publishes the complete refresh. A failed refresh
leaves the previous catalog in place. Search uses that local catalog while
it is current, matching package ID and name without regard to ASCII case.

Download requires a new output file. Installation by ID downloads directly
and passes the verified archive to the normal profile installer. Both
operations check length and SHA-256, publisher signature, bundle and
package identity. Local file installation and download still handle a single
archive. To upgrade, refresh the catalog and repeat `srvpkg install --repo PACKAGE-ID`. The existing
list, rollback, remove and clean commands apply.

### Recover from a clock correction

Each profile source keeps a UTC checkpoint alongside its catalog. Refresh,
rotation and package operations advance the checkpoint, including an
unchanged background refresh. Successful searches and previews only read
it. If a signed catalog has expired, even a failed search records the
observation so setting the clock back cannot revive that catalog.

When UTC goes backwards past the checkpoint, the source stops accepting
catalogs and serving cached packages. This includes offline installs,
Packages confirmations and automatic checks. You can still disable
automatic checks. Correct the system clock first. If it reaches the
checkpoint, retry the original command.

If the recorded time was ahead of the correct UTC time, verify the time
independently before using one of these commands. The second example
also completes a publisher's root rotation for a named source.

```sh
srvpkg update --recover-clock
srvpkg --source extras rotate-root 3 --recover-clock
```

Recovery contacts the pinned origin with its saved trust settings. It
requires a strictly newer signed catalog that passes all expiry checks
at the corrected time. If the generation has not advanced, ask the
publisher for a fresh release. Accepted root steps remain pinned even
if a later step fails. Only after saving the new catalog can recovery
replace the checkpoint. Automatic checks never do this.

Older catalogs remain readable. Their next successful refresh marks
the checkpoint as required. Keep the whole repository directory together
when backing it up. A missing or damaged required checkpoint also needs
explicit recovery. This guards against local clock rollback. It cannot
establish trusted time, detect a stopped clock, or protect against
someone who can restore or edit the profile files.

### Upgrade selected packages in the foreground

```sh
srvpkg update
srvpkg list --upgradable
srvpkg upgrade example.hello
```

The list compares installed releases with the current verified cached
catalog, including packages outside automatic updates. It labels holds and
releases rejected by automatic rollback. It makes no network requests.
A candidate still needs archive, publisher and dependency checks.

If Postcard pins Hello and both need to change at once, use a single group
instead of upgrading Hello by itself.

```sh
srvpkg upgrade --plan example.hello example.postcard
srvpkg upgrade --group example.hello example.postcard
srvpkg check
srvpkg rollback --group example.hello example.postcard
```

Use `--plan` with one or more IDs to download and verify the selected
archives and check their proposed dependency graph under a store read
lock. This writes no package history, creates no staged generations and
runs no cleanup. It reserves no disk space. The actual upgrade downloads
and validates again, so a later change can still prevent activation.

The last command is optional and returns both packages to their earlier
releases. A foreground upgrade selects only the named installed packages.
Each must have a newer release in the same catalog, with the same publisher
and application ID. Upgrades respect holds and rejected-release thresholds.
The client checks the catalog and holds again after each download, then
checks the original activations and dependencies under the store
lock. Groups of up to 16 packages and 64 MiB of expanded archives activate
together. Explicitly install any missing dependencies before retrying.

These manual operations do not require background update consent. As with
a manual replacement, the new activation is outside the old automatic
update enrollment. Re-enable automatic updates for it if desired.

### Automatic catalog refresh

After a successful HTTPS update, opt in from the persistent profile that
owns the repository. The default is off.

```sh
srvpkg auto-refresh enable
srvpkg auto-refresh status
srvpkg auto-refresh check
```

The optional `check` runs one refresh immediately and requires opt-in.
At the next graphical login, the desktop starts a worker in that profile's
session. It checks as soon as the network is ready and every six hours
after success. Failures retry after 15 seconds, doubling up to one hour.
Logout or profile switching retires the worker. Each login starts a fresh
schedule. The system CA service runs independently.

The setting applies to the saved HTTPS origin, pinned root and TLS trust
choice. Run `enable` again to authorize a different mirror or CA choice.
`srvpkg auto-refresh disable` prevents future checks and blocks publication
of an in-flight result. Manual `srvpkg update` remains available.

The worker reads the current CA store for system-trusted sources. It
refreshes signed metadata and applies the same verification and
rollback checks as a manual update. Searches can use the previous
unexpired catalog during downloads. If the cache changes during the
check, the worker discards its result. A failed check leaves the existing
catalog intact. `srvpkg auto-refresh check` always stops after metadata
verification. The desktop worker also checks for app upgrades if you
have enabled them separately.

### Automatic app updates

Start with an installed package and an HTTPS source with automatic
catalog refresh enabled. Each package defaults to manual upgrades.

```sh
srvpkg auto-update enable example.hello
srvpkg auto-update status example.hello
srvpkg auto-update check
srvpkg list
```

The desktop checks enrolled packages after each successful scheduled
refresh. The optional `auto-update check` runs the same sequence immediately
for all enrolled packages in the current profile. It requires a successful
online refresh. Use `srvpkg auto-update disable example.hello` to opt out
of that package. Disabling automatic catalog refresh pauses all automatic
app updates for that source.

Each opt-in covers the current HTTPS source and trust settings, package,
application ID, signing key and installed generation. The client downloads
only newer releases. It verifies the archive against the signed catalog
and requires the installed publisher's key to remain trusted. It checks
consent and catalog freshness again after download. The store rechecks
the activation and dependencies under its writer lock. Changes
that would break another app require compatible updates for all affected
apps. Installing a missing package requires separate consent.

Independent upgrades commit separately and keep the previous release available
for `srvpkg rollback`. A failed upgrade leaves that app's active release
in place. A manual replacement, removal or rollback during download takes
precedence. A manual rollback requires explicit re-enrollment. The worker
never starts an upgraded app.

Run `make vm-app-updates` in SrvrAppRepo to exercise desktop activation,
launch and rollback on a disposable guest disk.

### Preview automatic update candidates

```sh
srvpkg auto-update plan
srvpkg auto-update plan example.hello
```

The plan compares installed packages with the last verified catalog in
the current profile. It checks signatures and expiry locally, without
refreshing metadata, contacting the mirror, changing consent, installing
packages or writing history. Use `srvpkg auto-refresh check` first to
fetch fresh metadata for an enrolled source.

Each row shows the installed and available releases, permission to install
missing dependencies, and the decision. A hold, paused source, missing enrollment,
absent catalog entry or rejected release explains why a package is skipped.
`Resume` means the cached version exceeds the rejection threshold. Use
`srvpkg auto-update check` to refresh and try all eligible packages. That
step verifies the publisher, application ID and dependencies in the
downloaded archives and rechecks consent before activation. The package
filter applies only to the preview.

### Restore a failed automatic update at launch

Launch rollback is off by default. The setting applies to the current profile
and can be changed offline.

```sh
srvpkg auto-rollback status
srvpkg auto-rollback enable
srvpkg auto-rollback disable
```

The updater records the application, package, signing key and exact pair of
generations after a successful independent upgrade. Enabling rollback also
covers an already installed upgrade with a matching record. No test program
runs in the background.

When launching by application ID, the desktop and `srvapp` can restore the
previous generation if bundle validation fails or the executable loader
rejects the program format. An invalid manifest or a missing entry point can
trigger recovery. With this setting, recovery ends once the program starts.
Manual installs are excluded. Coordinated updates require a separate opt-in.

Recovery checks the retained executable, both receipts, publisher identity,
release order and dependency constraints. A busy store or repository, a pending
group activation, or invalid recovery data prevents the switch. Retry the
launch after contention clears. The failed request still returns an error.
Launch the app again to use the restored release. Arguments and document
requests are never replayed automatically.

The failed generation becomes eligible for cleanup and cannot be selected
with `srvpkg rollback`. Automatic updates for the restored app are suspended
until a newer release is available. Recovery only switches package files.
It does not revert application data or preferences.

Run `make vm-auto-rollback` in SrvrAppRepo for a disposable login, failed
launch, recovery and cleanup test.

### Roll back an app that crashes after launch

To include fatal signals in the profile's rollback policy, run the following
before launching the updated app.

```sh
srvpkg auto-rollback enable --on-crash
srvpkg auto-rollback status
```

This includes launch-time rollback. Use `srvpkg auto-rollback enable` without
the flag to keep only launch-time handling, or `disable` to turn both off.

For an eligible automatic upgrade, the desktop records which generation
it launches. When running that app by ID, `srvapp run` stays as a parent to
collect the child's wait status. Other command-line launches continue to
use direct execution. A fatal SIGABRT, SIGSEGV, SIGILL or SIGFPE can restore
the previous release when the child is reaped. A normal exit with code 134
or 139, a user interrupt or a forced termination does not trigger recovery.
The command still reports failure. It never replays the app or its arguments.

Recovery is local. It checks consent again and requires the same active and
previous generations seen at launch. A newer update, opt-out, incompatible
dependency or busy lock leaves the current activation alone. Successful
recovery suspends automatic updates for the app and makes the rejected
generation eligible for cleanup. Use `srvpkg list` to confirm the restored
release and start it again when ready.

Run `make vm-crash-rollback` in SrvrAppRepo to compare a normal exit with
a fatal abort in a disposable guest profile.

### Resume updates after automatic recovery

An enrolled app that automatically returns from revision 2 to revision 1
skips revision 2 on later checks, even after cleanup deletes its files.
The desktop worker or `srvpkg auto-update check` can install revision 3
without another enable command. The updater compares the three version
components first, then the packaging revision. A newer catalog alone
does not qualify.

```sh
srvpkg auto-update status example.hello
srvpkg auto-update check
srvpkg list
```

Status reports the rejected release while updates are suspended. The
profile records the rejected and restored generations separately from
the package files. The updater matches this record against the original
enrollment, HTTPS source, trust settings, application and publisher.
The usual verification and dependency checks still apply. A failed
download leaves the suspension in place. A successful upgrade renews the
original policy, including any permission to install missing dependencies.

Use `srvpkg auto-update disable example.hello` to cancel resumption.
Explicitly enabling the package again replaces the suspension and can
retry the rejected release. A manual rollback, manual replacement or
missing recovery record requires re-enrollment. Older enrollments without
a recorded version support normal updates and gain resumption on their
next successful automatic upgrade. Run `make vm-auto-resume` in SrvrAppRepo
to exercise the crash, cleanup, skipped release and subsequent upgrade.

### Automatic dependency updates

An app with an exact dependency may need to move together with that
dependency. For example, Postcard revision 1 requires Hello revision 1.
Install both, enable automatic catalog refresh and opt in to each package.

```sh
srvpkg auto-update enable example.hello
srvpkg auto-update enable example.postcard
srvpkg auto-update check
```

If the catalog offers Hello revision 2 and a new Postcard requiring it,
the updater verifies both archives, checks the proposed releases against
all installed packages and stages the pair under the store lock. It
rejects cycles and conflicting pins. A third app that still requires
Hello revision 1 blocks the upgrade. Already installed packages need their
own update opt-in to change releases.

One activation record publishes each coordinated set. Readers follow it
until the individual app markers agree. If the worker exits during that
step, the next store writer finishes it. The updater can hold up to 16
deferred packages and 64 MiB of expanded archives per check.

To restore a compatible set, specify every package to roll back together.
The store checks the previous releases as a group before switching them.

```sh
srvpkg rollback --group example.hello example.postcard
srvpkg list
```

Check the opt-in state after rollback. Run `make vm-dependency-updates`
in SrvrAppRepo to exercise this sequence on a disposable guest.

### Automatically restore a coordinated update

Use `srvpkg auto-rollback enable --coordinated` to extend launch failure
recovery to packages that upgraded together. To also recover from a crash
after launch, include both options. Each enable command replaces the
profile's previous selection.

```sh
srvpkg auto-rollback enable --coordinated --on-crash
srvpkg auto-rollback status
```

The updater records every member of the transaction, its signing key,
active generation and previous generation if present. An independent
update in the same catalog check stays outside the group.

If any upgraded app fails, the store rechecks consent, all copies of the group
record, the installed and retained receipts, and dependencies across
the profile. A changed member, a damaged fallback or a new incompatible
pin blocks recovery for the entire group. No network access is needed.

One activation record restores the set. Readers see the restored versions
even if the process exits while writing individual markers. The next writer
finishes the operation. The failed versions become eligible for cleanup
and cannot be selected by another rollback. Each restored package waits
for a release newer than its own rejected version. The proposed set must
still satisfy every constraint.
Run `make vm-coordinated-rollback` in SrvrAppRepo to test this with Hello
and Postcard.

### Install missing dependencies during an automatic update

By default, automatic updates can use installed packages only. To allow
an enrolled app to bring in new dependencies, enable the option for that
app in its persistent profile.

```sh
srvpkg auto-update enable example.postcard --install-missing
srvpkg auto-update status example.postcard
srvpkg auto-update check
```

This permission follows successful automatic upgrades of the selected app.
Use `srvpkg auto-update enable example.postcard` without the flag to keep
upgrading Postcard while turning off new installations. Use
`srvpkg auto-update disable example.postcard` to stop both.

The updater follows requirements in verified package manifests,
including transitive requirements. Each missing package must be available
at the pinned release in the same HTTPS catalog and signed by the same
trusted key as its requesting package. The 16-package and 64 MiB limits
include new dependencies. An installed package at the wrong release
still requires its own update authorization.

New dependencies activate with their requesting app. If verification,
consent or staging fails, that group stays on its previous releases.
Newly installed dependencies start with automatic updates disabled.
Rolling back the requesting app leaves those packages installed. Use
`srvpkg remove PACKAGE-ID` to remove an unused dependency. The store
rejects removal while any active app requires it.

Run `make vm-missing-dependencies` in SrvrAppRepo to upgrade a standalone
Postcard to a release that needs Hello and exercise rollback.

### Recover an update that installed dependencies

For a standalone Postcard installation with automatic catalog refresh
enabled, opt in to both installing missing packages and coordinated recovery.

```sh
srvpkg auto-update enable example.postcard --install-missing
srvpkg auto-rollback enable --coordinated --on-crash
```

If the update brings in Hello and Postcard later fails to launch or
crashes, recovery restores standalone Postcard and suspends its updates.
All upgraded apps in the transaction switch together. A first installation
has no earlier release and cannot trigger recovery.
The store still verifies its recorded activation and receipt. A changed
dependency or a pin that requires a rejected release blocks the switch.

After a successful restore, the rejected release no longer pins Hello.
With `srvpkg auto-remove enable` already set, recovery immediately checks
whether it can deactivate Hello. Otherwise Hello stays installed. Use
`srvpkg auto-remove plan` to preview unused dependencies before opting in.
Run `make vm-new-dependency-rollback` in SrvrAppRepo to try a separate
removal pass or `make vm-rollback-auto-remove` to test immediate removal.

### Remove unused dependencies automatically

Removal is off by default and applies to one profile. Preview the current
candidates before opting in. Enabling the policy alone leaves all apps in place.

```sh
srvpkg auto-remove status
srvpkg auto-remove plan
srvpkg auto-remove enable
srvpkg auto-remove check
srvpkg auto-remove disable
```

While enabled, a successful removal, automatic update check, manual
rollback (including `--group`) or automatic recovery triggers a local
check of the entire profile. Manual rollback retains the displaced
release as a fallback, so its dependencies remain protected. Automatic
recovery after a launch failure or crash discards the failed release's
fallback slot, which can free its dependencies immediately.

Launch recovery checks each maintenance setting under the repository lock
and reuses the store writer lock. With `auto-clean` enabled, recovery
reclaims inactive generations across the profile, even when `auto-remove`
is off. If both are enabled, removal runs first so the same cleanup pass
can reclaim the newly deactivated dependencies. Active, retained rollback
and running generations remain protected.

An incomplete group activation defers both passes. A removal failure
defers cleanup. Neither failure undoes the restore. Retry offline with
`srvpkg auto-remove check` if removal is enabled, or `srvpkg auto-clean check`
for cleanup alone. Manual catalog refresh stays metadata-only.

The store marks a new dependency installed by `install --repo` or
`--install-missing` with its generation, package ID, signer and archive
digest. An explicit install of that package, even at the identical release,
makes it permanent until manually removed. Older and unmarked installations
stay in place. Any update enrollment record, even a stale one, protects the
package until cleared with `srvpkg auto-update disable PACKAGE-ID`.

A pass checks active and rollback receipts under the store lock. It skips
running dependencies and packages with a rollback generation. Removing a
dependent first can free its own dependencies in the same pass. Shared
dependencies remain until their last pin disappears. Each removal deactivates
one package, so an interrupted pass can be retried. Profile data stays in
place. Inactive generations remain until `srvpkg clean` or an opted-in
automatic cleanup pass reclaims them.

Run `make vm-auto-remove` in SrvrAppRepo to verify that rolling back Postcard
keeps Hello available until Postcard itself is removed. Run
`make vm-rollback-auto-clean` to check immediate removal and cleanup
after a Postcard crash.

### Plan a repository install

`srvpkg plan PACKAGE-ID` downloads and verifies the requested archive and
reads requirements from its signed manifest. It prefers a matching active
release. If any new parent needs a different release, the selected source's
catalog must provide one satisfying every new parent. Existing packages
also constrain upgrades. The command shows dependencies first, with
`Keep` for satisfied dependencies and `Install` for verified candidates.
A preview does not activate anything or keep the downloaded files.

With both reference apps available, try the following in a fresh profile.

```sh
srvpkg plan example.postcard
srvpkg install --repo example.postcard
srvapp run example.postcard -- --check
```

The install command performs its own verification and keeps each verified
payload in memory until activation. It refuses cycles, conflicting requirements,
unavailable releases, and duplicate application ownership before
installing any packages. Shared requirements are processed once. Each plan
allows up to 16 downloads and 64 MiB of expanded tar archives.

Each activation uses the existing store transaction and rechecks the complete
receipt under the install lock. The group has no shared transaction. If an
activation fails, run `srvpkg list` to see which dependencies are already
active. Removing Postcard leaves Hello installed. Remove dependent packages
before upgrading a pinned dependency to a different release.

### Reference protocol limits

The reference profile accepts compact canonical TUF 1.0.31 JSON, four
distinct top-level Ed25519 role keys with threshold one, a provisioned
initial root and a shared positive version for timestamp, snapshot and
targets. Consistent snapshots are disabled. Each target is
`pool/<sha256>.srvpkg` with custom fields `id`, `name`, `revision` and
`version`. A catalog supports 128 unique package IDs across all roles,
with a 64 KiB limit per targets document.

A profile mirror can delegate exact archive paths to one terminating role
called `extras`. The parent lists the paths in sorted order and authorizes
a separate Ed25519 key. The child must cover exactly that list, carry the
same generation, and pass its own expiry and signature checks. The snapshot
binds both documents by hash, length and version. The client rejects duplicate
IDs and paths, wildcards, nested roles and missing delegated metadata. Once a
source uses `extras`, keep publishing the role even when its list is empty.

The client caches both indexes together and resolves packages and dependencies
from their combined catalog. `srvpkg source` reports an active delegation.
Publisher trust still applies to every archive. Live system and CA catalogs
do not accept delegated roles.

Use `https://HOST[:PORT]` with an ASCII DNS name or an IPv4 address. The
default port is 443. The TLS 1.2/1.3 client checks the chain, validity dates
and hostname or IP before sending the request. The client does not follow
redirects, fall back to another trust store or accept path prefixes.
Responses need a bounded Content-Length. The older transition image
without the self-hosting SDK still refuses HTTPS requests. The
[GitHub source build](git-https.md#building-srvros-from-github) uses
the rebuilt TinyCC to compile the TLS libraries inside SrvrOS.

For existing local fixtures, `srvpkg update http://IPv4:PORT ROOT-FILE`
still works in a profile that has never accepted HTTPS. Plain HTTP exposes
requests and can be disrupted.

From a sibling SrvrAppRepo checkout, follow its README to initialize the
Python environment. Run `make test` there for host interoperability and
`make vm` for the disposable guest install, upgrade and rollback test.
Run `make vm-system-ca` for the same flow using a disposable system bundle.

### System CA trust

The standard SrvrOS image supplies a read-only PEM bundle at
`/etc/ssl/certs/ca-certificates.crt` for all profiles. System-trusted
repositories start with this bundle, with a 512 KiB limit. Images without
a CA update policy use it directly for each network command.
The host test client also accepts `SSL_CERT_FILE` for isolated tests.
The guest always uses the fixed path. An explicit public PEM CA file
(up to 8 KiB) is cached in the profile and replaces system trust for
that repository. Offline search does not require the bundle.

The [snapshot notice](../initramfs/etc/ssl/NOTICE) records the Mozilla
roots' source, package version, reproduction steps and SHA-256. To refresh,
review additions and removals in the new distribution package, replace
the PEM and notice together, and rebuild the image. The build checks the
staged digest and CA count. It never imports local roots from the build
host. The separate self-hosted Git profile still uses its SDK bundle.

### Automatic CA updates for srvpkg

The default image has no update service configured. An image maintainer
can provision `initramfs/etc/ssl/ca-update.conf` before building. Use the
public file generated by SrvrAppRepo's `ca-config` command and verify its
SHA-256 independently. The three fields are the HTTPS origin, a minimum
positive generation and the compact public version-one TUF root, separated
by LF with no final newline. Use separate keys for the CA and application
repositories. The initial HTTPS certificate must chain to the image bundle.

With this policy, each system-trusted `srvpkg update` checks the image's
CA origin first. The client verifies the signed timestamp, snapshot and
targets under `trust/metadata/` and accepts exactly one
`pool/<sha256>.pem` target under `trust/`. It checks expiry, generation,
length, SHA-256 and CA certificates. A changed bundle must also authenticate
the update server and return the same timestamp before activation. Plan a
CA rollover with overlapping roots. Renew the one-day timestamp before it
expires, even if the PEM is unchanged.

The writer locks `/fat/var/srvpkg-ca` and replaces `active` with one record
containing the three signed documents and the PEM. All system-trusted
profiles share this state. The client verifies it again on each network
command. Failed CA checks stop the refresh and leave the previous record
in place. A successful CA update remains active even if the application
catalog fails later. Explicit CA profiles and offline searches skip this
channel. The boot bundle and other programs' trust files remain unchanged.

Expired metadata can establish the last generation during refresh.
Package downloads require
a current record. Loss or restoration of the writable volume can lose the
local rollback history. The minimum in the image remains in force. A
damaged record or expired signing root requires administrator recovery.
Provision a fresh image with a current policy and minimum generation before
reinitializing damaged state. This path has no hardware rollback counter or
online TUF root rotation.

The CA store keeps a separate UTC checkpoint in
`/fat/var/srvpkg-ca/clock`. Foreground and background CA refreshes advance
it under the same writer lock. Read-only users of the shared bundle check
it without modifying the trust store. Earlier records acquire a required
checkpoint at the next successful CA refresh. Like the profile and live
repository checkpoints, it cannot supply trusted time or survive a
rollback of the entire store.

A clock behind the CA checkpoint blocks use of the shared bundle.
Correct UTC first. If the checkpoint itself was ahead of the correct
time, verify UTC independently and run

```sh
srvpkg ca-update --recover-clock
```

Use this command before recovering a profile or live repository that
needs system trust. It requires an existing CA update, the image policy
and a strictly newer signed CA generation valid at the corrected time.
The normal HTTPS and replacement-bundle checks still apply. Recovery
cannot substitute a different origin, supply an alternate CA file or
refresh an application catalog. If the signing root has expired or the
installed trust can no longer reach its update server, follow the image
recovery procedure above.

Run `make vm-auto-ca` in the paired SrvrAppRepo checkout to exercise two
generations with disposable policy and signing keys.

### Background trust refresh

On a fresh standard or self-hosted system disk, the build enables `ca-refresh` when
`initramfs/etc/ssl/ca-update.conf` is present. Otherwise the service starts
disabled. Existing disks retain their service configuration. After provisioning
the image policy, use the following Terminal commands to inspect or change it.

```sh
service ca-refresh check-config
service enable ca-refresh
service ca-refresh status
service ca-refresh tail 20
service disable ca-refresh
```

The boot supervisor `svscan` runs `/fat/bin/ca-refresh` independently of
login. The worker checks for an initialized interface, an IPv4 address
and no known link outage every 15 seconds while offline. It can use
outbound-only links. Once online it checks the pinned CA origin immediately.
After success it sleeps for six hours. Failures, including contention for
the shared writer lock, retry after 15 seconds, doubling to a one-hour
maximum. A successful check resets the delay. Restarting the service
or rebooting starts a new schedule. The supervisor rotates
`/fat/var/log/ca-refresh.log` at 16 KiB.

The worker only refreshes the shared CA record. It has no profile or app
catalog to update. Disabling it leaves foreground `srvpkg update` checks
in place. The scheduler cannot renew expired publisher metadata. The
publisher must continue issuing signed snapshots on time.

Run `make test-srvpkg` to simulate link changes, interrupted sleep and
retry timing. Run `make vm-background-ca` in SrvrAppRepo for the boot,
temporary outage, recovery and disable flow.

## System installation

An image administrator selects a dedicated offline store and explicitly
supplies the trusted **system publisher** public key in PEM form. Profile
trust and profile updates cannot install system packages. The image
builder stages add-ons for every user of the resulting volume. It leaves the
running host, live guest, base development image and boot slots alone.

Build the verifier, install a signed archive, inspect the selected
generation, then generate a separate full exFAT volume.

```sh
make build/tools/srvapp-host
python3 tools/srvpkg_system.py --store build/addons --system-key keys/system.pub install packages/tools.srvpkg
python3 tools/srvpkg_system.py --store build/addons --system-key keys/system.pub list
make -j4 system-package-image SYSTEM_PACKAGE_STORE=build/addons SYSTEM_PACKAGE_KEYS=keys/system.pub
```

Use multiple input archives to update interdependent packages together.
Repeat `--system-key` for more trusted publishers. Pass the same set of
space-separated paths as `SYSTEM_PACKAGE_KEYS`. For remote installation
use SrvrAppRepo's `system_install.py` to populate the same store.

The output is `build/srvros-addons.exfat`. Test it as a disposable system
volume with the matched SrvrOS ISO. Commands appear under `/usr/bin` and
`/bin`. Headers, static archives, data and apps appear under `/usr/include`,
`/usr/lib`, `/usr/share` and `/usr/apps`. Read
`/usr/share/srvpkg-system.json` for the embedded generation and signed
archive identities. Runtime shared libraries need a qualified dynamic ABI.

Each transaction checks the signed inventory, application bundles, file
ownership, publisher continuity and the complete dependency graph. Up to
128 packages and 256 MiB of expanded payloads may be selected, subject to
image capacity. Exact and ranged dependencies must be satisfied in this
system generation. The builder rechecks every selected archive and refuses
collisions with built-in commands, apps or reserved data. An unsuccessful
image build leaves the previous output in place.

```sh
python3 tools/srvpkg_system.py --store build/addons --system-key keys/system.pub remove org.example.tools
python3 tools/srvpkg_system.py --store build/addons --system-key keys/system.pub rollback
```

Removal takes one or more IDs. Rollback verifies and swaps the last two
selections. Rebuild the image to apply either change. The private build
directory retains content-addressed archives and the highest accepted
release per ID, including after removal. Protect this directory like the
rest of the image build inputs. Boot-critical updates belong to the
boot-slot flow.

[Filesystem namespace](filesystem-layout.md#namespace-proof-interface-and-migration-boundary)
· [System-disk recovery direction](disk-installation.md#upgrade-and-recovery-direction)

## Live system installation

Provision a dedicated Ed25519 system publisher public key through the trusted
boot image. Place its 64 lowercase hexadecimal characters and an optional
newline, or the verified system policy above, in
`initramfs/etc/srvpkg-system.pub` before building the ISO. The
image builder makes the copy read-only. Keep the signing key off the guest.
A stock boot without a pin cannot use these commands. Only real and effective
UID 0 can change the live selection. Profile publisher trust has no effect.

For a local source boot, `make selfhost-sources` carries the same optional
publisher pin into the guest-built initramfs. The key alone enables local
archives. Add `initramfs/etc/srvpkg-system.conf` for the
[live system repository](#live-system-repository). Both files must be
regular files. The local staging steps check their public formats, reject
a policy without a key and stop if the copies disagree. The image writer
installs them read-only. The live client verifies signatures and freshness
when opening the repository. Provisioning these files leaves automatic
updates disabled.

A native build from a Git checkout stops for explicit review if it finds
either pin or the optional CA update policy. Keep machine-specific trust
inputs out of the clone. Run `python3 tools/test_system_pins.py` for the
local staging checks.

Use the administrative shell on a backed-up volume with sufficient free
space. Close affected apps and keep other installers and launches stopped
throughout the transaction. For a coordinated update supply all changed
archives together.

```sh
srvpkg system verify /fat/repo/tools.srvpkg
srvpkg system plan /fat/repo/tools.srvpkg /fat/repo/sdk.srvpkg
srvpkg system install /fat/repo/tools.srvpkg /fat/repo/sdk.srvpkg
srvpkg system list
srvpkg system check
srvpkg system rollback
srvpkg system clean
```

`verify` checks individual signed archives. `plan` checks ownership, file
contents, modes, dependencies and versions against the current selection
without activating anything. `install` repeats those checks. `remove ID ...`
refuses to break a dependency. Existing image files stay outside live
ownership. Packages may add commands under `bin`, data under `share`,
headers under `include`, libraries under `lib` and up to one app under
`apps`. Use the same public paths as for an offline image. Replacements
keep the app ID and bundle location. A running app blocks its replacement
or removal. Shared directories can remain after removal.

The private store under `/fat/var/srvpkg` holds signed archives and a
catalog. `rollback` swaps the last two whole selections, including the
empty selection before the first install. It retains the highest release
and digest seen for each ID. Ordinary installs reject downgrades and
changed bytes at the same release even after removal. `clean` discards
archives outside the active and rollback selections.

The installer locks the store and saves signed archives before changing
live files. A checksummed `pending` journal retains both catalogs, including
the rollback selection and release floors. The installer replaces files
individually, publishes app manifests last and checks the installed files.
It then publishes a separate checksummed `active` catalog and retires the
journal. Changes across paths are visible in stages. Older catalogs and
pending transactions remain readable. Use the updated installer for recovery.

On a normal system boot, init checks for a pending journal before running
`/fat/etc/init.sh`. If present, init runs `/usr/bin/srvpkg system recover`
and waits for success and journal removal. No network or mirror policy is
needed. A missing publisher key or failed recovery holds services and
leaves the monitor available. Preserve the disk, resolve the reported
problem and boot with the original trusted image. Never delete the journal
to force startup.

If an installer stops while the system is running, run `srvpkg system recover`
before launching software, then `srvpkg system check`. A valid journal with
the old, missing or torn active catalog restores the old selection,
including an empty first install.
An exact match with the new catalog retains the new release after checking
its signed archives and installed files. Recovery can itself be interrupted
and retried. Conflicting catalogs, damaged journals, unreadable records or
unexpected file contents block recovery. Preserve the volume for investigation
if this happens.

This covers abrupt shutdown between completed filesystem operations on a
writable, consistent volume with a trusted boot image. It cannot repair a
dirty or quarantined exFAT volume, lost device writes or boot slots. The
checksums detect damage. They do not replace publisher authentication.

Live limits are 16 active packages, 64 historical IDs, 258 entries per
archive, 16 MiB per archive and file, 32 MiB unpacked per package, 64 MiB
of expanded tar data across current and incoming packages, and 64 MiB of
incoming archive data. Use the offline image builder for larger sets.

### Live system repository

To install by ID, provision `initramfs/etc/srvpkg-system.conf` alongside
the system publisher pin. Use SrvrAppRepo's `system-config` command on a
verified system mirror. Its output contains one HTTPS origin, one positive
minimum generation and the compact signed TUF root, separated by newlines.
Use a certificate trusted by the system CA bundle. Set the guest clock and
bring up networking before the first update.

```sh
srvpkg system update
srvpkg system search Hello
srvpkg system plan --repo example.system-hello
srvpkg system install --repo example.system-hello
srvpkg system upgrade --plan
srvpkg system upgrade
```

`update` authenticates and caches metadata only. `search` rechecks the
saved catalog locally. Both repository installation commands download
signed archives, reuse compatible installed dependencies and fetch missing
or incompatible prerequisites from the same catalog. The plan leaves the
selection and archive cache unchanged. `upgrade` considers all live IDs
offered by the system catalog and skips absent or older releases. Review
the plan before upgrading, including after a manual rollback.

The boot policy, cached metadata and root history are independent of all
profile sources. Only explicitly system-scoped targets are eligible. HTTPS,
signed metadata, target length, hash, identity and the separate publisher
signature must all validate. Use `srvpkg system rotate-root 2` to accept a
publisher rotation from root 1 to root 2. Each consecutive root must pass
both signature checks. Each retained step immediately prevents installation
from the old catalog. Retry `system update` if the last catalog fetch failed,
or repeat `rotate-root` for an unfinished sequence. A boot pin supports up
to 64 steps. Keep the policy unchanged across boots of the same volume.
Use a fresh store on a new volume for a different policy. Local archive
management and rollback work independently of network availability.

The live store keeps its own UTC checkpoint in
`/fat/var/srvpkg/repository/clock`. The [clock correction rules](#recover-from-a-clock-correction)
apply here independently of every profile. A backwards clock blocks
repository installs and automatic updates. You can still check local
packages, disable updates and complete interrupted transactions. If the
checkpoint has the wrong owner or allows writes by group or others, ask
an administrator to repair the permissions.

After verifying UTC independently, use the first command below if the
stored checkpoint is ahead of the correct time. Use the second if the
publisher also rotated the root to version 2. Both commands require a
fresh catalog above the stored generation and preserve the boot policy
and root history. Neither command installs packages.

```sh
srvpkg system update --recover-clock
srvpkg system rotate-root 2 --recover-clock
```

### System packages in the desktop browser

Open **Packages** in an administrative session with the boot publisher
pin and repository policy installed. Select **System** to switch away
from the profile catalog. The system catalog is labeled **All users**.
Use **Refresh** to fetch it for the first time. Search by name or ID
and choose **Review** to verify the package and its dependencies.
Check the list of releases, publisher fingerprints and installed sizes
before choosing **Install** or **Update**. Use Escape to cancel.
Select **Profile** to return to the original profile source.

The browser honors system holds. A change to the system selection,
catalog, trust policy or reviewed plan requires a new review. Each
action checks administrator access without requesting elevation.
Use the administrative CLI for holds, source rotation, recovery,
rollback, removal and scheduled update enrollment.

### Automatic live system updates

A new volume starts with automatic updates off and the `system-update`
service disabled. Only an administrator can enroll the system. Verify the
boot policy, publisher pin and first catalog before choosing an update scope.

```sh
srvpkg system update
srvpkg system auto-update status
srvpkg system auto-update refresh-only
srvpkg system auto-update check
srvpkg system upgrade --plan
```

`refresh-only` allows signed catalog updates without installing packages.
Each `check` must fetch and verify fresh metadata. A failed refresh stops
the check even if the previous catalog is still valid. To allow upgrades
of installed packages, including already installed dependencies, run

```sh
srvpkg system auto-update enable
srvpkg system auto-update plan
srvpkg system auto-update check
```

`plan` previews the enrolled scope using the current cached catalog. For
upgrades it downloads, verifies and preflights the entire proposed selection
without retaining archives or activating files. A later check may see a newer
release. If any upgrade needs an additional package, the whole check stops.
To authorize new dependencies from the same catalog, use
`srvpkg system auto-update enable --with-dependencies`. This still skips
unrelated new packages. No automatic operation removes packages or rotates
the repository root.

The enrollment in `/fat/var/srvpkg/auto-update` binds the selected scope
to the boot policy, current signed root and system publisher. A damaged
record or changed identity blocks automatic updates. A manual `rollback`
or `rotate-root` clears enrollment before it changes state, even if the
operation later fails. Review the result and enroll again explicitly.
Automatic upgrades share the live writer lock, running application and
file checks, release floors, and transaction journal. A pending transaction
blocks the next check until recovery. Close affected applications and
resolve local file changes before retrying.

#### Holding individual system packages

To exclude selected IDs from automatic upgrades while keeping the rest
of the enrollment active, use the administrative hold commands.

```sh
srvpkg system hold example.system-hello
srvpkg system holds
srvpkg system auto-update plan
srvpkg system unhold example.system-hello
```

System holds are independent of profile holds. A hold can precede installation
and survives package removal, manual upgrades, rollback and reenrollment.
Only `system unhold` clears it. A hold grants no update permissions.
Explicit `system install`, `system upgrade`, removal and recovery remain
available to the administrator.

Automatic plans and checks skip held packages. A compatible installed
dependency can still satisfy a requirement. If an upgrade requires a
held dependency to be installed or replaced, the whole selection stays
unchanged. Administrators can add holds during downloads. The updater
rechecks every changed ID before preview or commit. A hold requested
after commit starts waits until that transaction finishes.

#### Scheduling system checks

To schedule checks, enroll first and then enable the independent boot
service on a volume that includes the worker and its service file.

```sh
service system-update check-config
service enable system-update
service system-update status
service system-update tail 20
```

The supervisor `svscan` runs `/fat/bin/system-update` without a desktop
login. The worker waits for network readiness, polling every 15 seconds.
It runs the same check immediately when online and six hours after each
success. After an error it retries after 15 seconds, doubling up to one hour.
A restart resets the timer. Service output goes to
`/fat/var/log/system-update.log` with a 16 KiB rotation limit.

To stop updates, revoke the enrollment before stopping the worker.

```sh
srvpkg system auto-update disable
service disable system-update
```

Revocation can proceed during downloads or with a pending journal.
An in-flight refresh may still save verified metadata. The installer
rechecks consent before starting a commit. Revocation waits for an
already started commit to finish. Disabling the service alone preserves
the enrollment for manual checks.
