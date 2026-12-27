# SrvrOS application bundles

SrvrOS applications can ship as native commands or as application directories.
Normal executable paths, PATH lookup, and the existing `/bin`, `/usr/bin`, and
`/fat/bin` namespace continue to work. A bundle adds desktop identity, an entry
point, and resources to a regular executable.

Publish bundles alongside commands or libraries using the
[software package format](software-packages.md).

A bundle directory follows the packaging pattern used by
[macOS](https://developer.apple.com/library/archive/documentation/CoreFoundation/Conceptual/CFBundles/BundleTypes/BundleTypes.html).
Discovery and document routing belong to the desktop, as in
[Launch Services](https://developer.apple.com/documentation/coreservices/launch_services)
and the [Desktop Entry specification](https://specifications.freedesktop.org/desktop-entry/latest-single/).
[AppDir](https://docs.appimage.org/reference/appdir.html) demonstrates relocatable
application directories. [Haiku](https://i18n.haiku-os.org/userguide/data/export/docs/userguide/en/applications.html)
ships graphical apps and command-line programs in separate directories.

## Format 1

```text
Sketch.app/
└── Contents/
    ├── manifest.json
    ├── bin/
    │   └── sketch
    └── resources/
        └── welcome.txt
```

`Contents/manifest.json` is one JSON object (maximum 4096 bytes). It has required
fields `format` (1), `id`, `name`, `version`, `entry`, `platform`
(`x86_64-srvros`), and `sdk` (1), with optional `icon` and `documents` fields.
The validator rejects unknown and duplicate fields. SDK 1 identifies the
native static executable convention used by this pilot. The format and SDK
versions are separate from the version of the packaged application. Future
compatibility promises require their own SDK qualification.

IDs have at least two dot-separated lowercase ASCII labels. Each starts with a
letter and contains letters, digits or hyphens. `srvros.*` is reserved for
release-managed identity. Names and versions use printable ASCII in format 1.
The entry is a relative path below `bin/`, and the optional icon is a relative
path below `resources/`. Paths resolve below `Contents`; empty components,
dot components, symlinks, and nonregular executable or icon files fail
validation. Desktop launch paths, including the executable and terminating NUL,
must fit the existing 160-byte request limit. The entry is a static x86-64 ELF
executable. The native process loader still enforces its normal admission checks.

`documents` is an array of up to eight distinct lowercase ASCII filename
extensions. Each has one to fifteen letters or digits without a leading dot.
`"documents": ["bmp"]` declares support for BMP files, including uppercase
suffixes such as `Drawing.BMP`. An application validates the actual file on open.

## Launch and storage

System bundles live under `/usr/apps`, backed by `/fat/apps`. The system image
stages the bundle as a directory. POSIX host builds validate it using the
runtime parser, and SrvrOS validates it on launch. The shell command
`srvapp inspect ID-or-PATH` validates a bundle.
`srvapp run ID-or-PATH -- ARG...` executes its entry with the supplied
arguments in the caller's working directory and with the caller's standard
streams. Run `srvapp open ID-or-PATH` from the Desktop Terminal to open a
graphical bundle through the desktop launch owner. That command acknowledges
that the desktop queued the request. The native loader requires execute
permission on the entry. System
bundle `Contents/bin` files get the same default as `/fat/bin` on the release
image. If copying a bundle with SrvrOS `cp -R`, restore the entry's mode with
`chmod 755` before running the copy. The launcher supplies
`SRVROS_BUNDLE_ROOT` for locating resources.
Native apps can call `srv_bundle_resource_path` from `<srvros/app_bundle.h>`
with a relative resource name such as `welcome.txt`. The environment value
is a path hint. Application identity and permissions come from the desktop
and process loader.

The release image ships all 14 built-in desktop apps under `/usr/apps`.
Files, Text, Calculator, System, and Settings have separate bundles with
entries into the shared `desktools` executable. The other bundles are
Terminal, Preview, Help, Clock, Sketch, Network Utility (`Network.app`),
Find Files (`Find.app`), Profiles, and Packages.

The desktop binds existing built-in identities through the released paths
and matching manifest IDs. Search, the Dock, and Files launch the bundles.
Files provides **Show Contents** for browsing. A relocated copy launches as
an ordinary desktop process.

Bundle entries receive the initial document or launch argument directly.
Text handles Open With requests and serves as the default editor for paths
without another handler. Preview keeps its image associations, and Files
opens `.srvpkg` archives with the Packages bundle. Legacy commands such as
`/bin/desktools text [PATH]`, `/bin/desksketch`, and `/bin/srvpkg` are
available alongside the bundles.

An app should keep mutable settings, data, and cache in its active profile's
XDG directories, under its ID. The bundle holds code and shipped resources.
The release directory is a packaging convention. Enforced system-bundle
immutability and per-app sandbox policy are future work.

`srvapp install PATH` installs a third-party bundle into the active persistent
profile. Managed copies live in separate generations under
`$XDG_DATA_HOME/srvros/apps/<id>`. The installer validates the copied manifest
and executable, sets execute permission, and publishes a synced regular-file
`active` record. The desktop refreshes the active profile's catalogue when
search opens. Each launch resolves the current generation by ID. Existing
versions remain on disk so live processes retain their resources. An interrupted copy stays
inactive. For signed packages, `srvpkg clean` reclaims abandoned and superseded
generations after checking for running executables. The active and rollback
generations are kept. Physical power-loss recovery remains open.
[Software packages](software-packages.md#managing-installed-profile-packages)

Installation allows at most 256 entries, eight levels of subdirectories, and
32 MiB of file payload. The launcher lists up to 16 installed apps from the
active profile and leaves existing application and window identities in place.

## Implementation sequence

1. Land the manifest contract, shared validator, and SDK resource lookup.
2. Ship and exercise Sketch from Files, search, the Dock, and Terminal. Test
   launch and resource reads after relocation, legacy execution, malformed
   input, missing assets, and ordinary close and reaping.
3. Add a profile install store with separate version directories. Validate a
   staged version before publishing a small regular-file activation record.
   Test disk-full and interrupted publication before claiming recovery. Keep
   resources for a running version available until its process exits. SrvrOS
   exFAT supports regular-file replacement, which is sufficient for live
   publication. [Filesystem limits](filesystem-layout.md)
4. Discover installed third-party apps by stable ID. Add document declarations,
   profile defaults and existing Open With integration. Migrate built-ins
   gradually, including roles sharing `desktools`. Distribution archives,
   signatures, and sandbox policy are separate contracts.

SrvrOS owns validation, image assembly, launch transport, and registry policy.
SrvrApps owns packaged application content and the Files interaction. Use
[desktop launch ownership](desktop-launch-owner.md) and
[document routing](desktop-application-lifecycle.md) when extending the pilot.

## Document associations

In a persistent profile, Files' **Open With** lists applicable built-in apps,
the shipped Sketch bundle for BMP, and installed bundles that declare the
extension. Select an app under **Open once** for a single invocation. Choose
**Always use** to save that app for the extension and open the file. **Use
System Default** restores the built-in route. When installed, [GTK Editor and Qt Editor](wayland.md#desktop-image)
appear alongside Text for their declared extensions. They use the released
system bundle roots, independent of the profile catalog.

In a session without a persistent profile, the built-in chooser offers
**More apps…** for those extensions. It opens the desktop chooser for a
single invocation. The system leaves the default unchanged.

Each record in `$XDG_CONFIG_HOME/srvros/handlers` uses the lowercase extension
as its filename and contains the stable app ID followed by a newline. The
desktop resolves the active generation when opening a file. Missing, invalid, or incompatible handlers fall back to the
built-in route, which can deliver the path to an existing Text or Preview
window. Bundles receive the absolute document path as an argument through the
launch owner. The worker reads and publishes preferences outside the desktop
input loop.

## Verification

Run `tools/host-env.sh make test-app-bundle test-files test-desk-launch-owner`
for manifest, installation, Files, and launch transport checks. Build the ISO
and runtime disk with `tools/host-env.sh make all build/srvros.exfat`, then run
`tools/host-env.sh python3 tools/desktop_app_bundle_smoke.py` to exercise the
all released desktop bundles, relocated Sketch and Text copies, Text editing,
profile installs and upgrades, and document handler selection in QEMU.
