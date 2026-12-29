#!/usr/bin/env python3
from audio_fixture import channel_test_wav
from pathlib import Path
import mmap
import struct
import tempfile
import sys
from pack_runtime_elf import runtime_elf

SECTOR_SIZE = 512
# Full ICU and WebAssembly exceed the base 128 MiB image. Keep the
# allocation bitmap within one cluster, including on the compiler disks
# which need room for Clang, headers and npm build products alongside Node.
PROFILE = sys.argv[2] if __name__ == "__main__" and len(sys.argv) > 2 else ""
# The standard live disk uses 8 KiB clusters so its 256 MiB volume still
# fits the single allocation bitmap and existing 256-sector FAT.
LIVE_IMAGE = PROFILE == "--live"
CACHE_IMAGE = PROFILE == "--node-cache"
NODE_IMAGE = PROFILE in ("--node-cxx", "--node-npm") or (
    PROFILE and any(arg.startswith(("node=", "v8probe=")) for arg in sys.argv[2:]))
# The native build disk also holds an entire output ISO. Keep its FAT
# and allocation bitmap within the existing single-bitmap layout.
SYSTEM_BUILD = __name__ == "__main__" and any(a.startswith(("--system-src=", "--work-disk")) for a in sys.argv)
# Scale the FAT with the volume, retaining 16 KiB clusters and one bitmap.
# The single checkout also holds the USB export, release cache and installs.
WORK_SCALE = 1
if SYSTEM_BUILD:
    if "--work-disk-1536m" in sys.argv[2:]:
        WORK_SCALE = 3
    elif "--work-disk-1g" in sys.argv[2:]:
        WORK_SCALE = 2
SECTORS_PER_CLUSTER = 32 if SYSTEM_BUILD else 128 if CACHE_IMAGE else 16 if NODE_IMAGE or LIVE_IMAGE else 8
CLUSTER_SIZE = SECTOR_SIZE * SECTORS_PER_CLUSTER
# Keep enough room for the growing base userspace and early ports. The builder
# validates cluster usage below so future growth fails loudly instead of writing
# data past the declared exFAT volume.
TOTAL_SECTORS = WORK_SCALE * 1048576 if SYSTEM_BUILD else 524288 if NODE_IMAGE or LIVE_IMAGE else 262144
FAT_OFFSET = 24
FAT_LENGTH = 512 if CACHE_IMAGE or PROFILE == "--node-cxx" else WORK_SCALE * 256
CLUSTER_HEAP_OFFSET = FAT_OFFSET + FAT_LENGTH
CLUSTER_COUNT = (TOTAL_SECTORS - CLUSTER_HEAP_OFFSET) // SECTORS_PER_CLUSTER
ROOT_DIRECTORY_CLUSTER = 4
ROOT_DIRECTORY_CLUSTERS = 16
BIN_DIRECTORY_CLUSTERS = 5
SMALL_DIRECTORY_CLUSTERS = 1
ROOT_DIRECTORY_SIZE = CLUSTER_SIZE * ROOT_DIRECTORY_CLUSTERS
BIN_DIRECTORY_SIZE = CLUSTER_SIZE * BIN_DIRECTORY_CLUSTERS
SMALL_DIRECTORY_SIZE = CLUSTER_SIZE * SMALL_DIRECTORY_CLUSTERS


def checksum32(data):
    total = 0
    for byte in data:
        total = ((total >> 1) | ((total & 1) << 31)) + byte
        total &= 0xffffffff
    return total


def ascii_upcase_table():
    # Full-range table: mandatory ASCII case mappings, identity elsewhere.
    return struct.pack('<30H', 0xffff, 97, *range(65, 91), 0xffff, 65536-123)


def write_boot_regions(image):
    sector = 1 << image[108]
    for number in range(1, 9):
        struct.pack_into('<I', image, (number+1)*sector-4, 0xaa550000)
    checksum = checksum32(image[i] for i in range(11*sector) if i not in (106, 107, 112))
    for offset in range(11*sector, 12*sector, 4):
        struct.pack_into('<I', image, offset, checksum)
    image[12*sector:24*sector] = image[:12*sector]


def put_utf16_name(entry, text):
    encoded = text.encode("utf-16le")
    entry[0] = 0xC1
    entry[1] = 0
    entry[2:2 + len(encoded)] = encoded


def file_entry(name, first_cluster, data, attributes=0x20, data_length=None):
    if data_length is None:
        data_length = len(data)
    if (not 1 <= len(name) <= 255 or name in (".", "..") or
            any(ord(c) < 32 or ord(c) >= 127 or c in '\"*/:<>?\\|' for c in name)):
        raise ValueError("exFAT image names must be supported ASCII basenames")
    name_entries = (len(name) + 14) // 15
    entries = []

    primary = bytearray(32)
    primary[0] = 0x85
    primary[1] = 1 + name_entries
    struct.pack_into("<H", primary, 4, attributes)
    entries.append(primary)

    stream = bytearray(32)
    stream[0] = 0xC0
    stream[1] = 0x03 if data_length else 0x01
    stream[3] = len(name)
    struct.pack_into("<Q", stream, 8, data_length)
    struct.pack_into("<I", stream, 20, first_cluster if data_length else 0)
    struct.pack_into("<Q", stream, 24, data_length)
    entries.append(stream)

    for i in range(name_entries):
        name_entry = bytearray(32)
        put_utf16_name(name_entry, name[i * 15:(i + 1) * 15])
        entries.append(name_entry)

    name_hash = 0
    for byte in name.upper().encode("utf-16le"):
        name_hash = (((name_hash >> 1) | ((name_hash & 1) << 15)) + byte) & 0xffff
    struct.pack_into("<H", stream, 4, name_hash)
    result = bytearray(b"".join(entries))
    checksum = 0
    for i, byte in enumerate(result):
        if i not in (2, 3):
            checksum = (((checksum >> 1) | ((checksum & 1) << 15)) + byte) & 0xffff
    struct.pack_into("<H", result, 2, checksum)
    return bytes(result)


def cluster_offset(cluster):
    return (CLUSTER_HEAP_OFFSET * SECTOR_SIZE) + (cluster - 2) * CLUSTER_SIZE


def append_directory_entry(directory, offset, entry_set, label):
    remaining_in_cluster = CLUSTER_SIZE - (offset % CLUSTER_SIZE)
    if len(entry_set) > remaining_in_cluster:
        while offset % CLUSTER_SIZE != 0:
            directory[offset] = 0x01
            offset += 32
    if offset + len(entry_set) > len(directory):
        raise ValueError(f"{label} directory is too small for generated entries")
    directory[offset:offset + len(entry_set)] = entry_set
    return offset + len(entry_set)


def bundle_directory(children, allocate, files, label):
    """Allocate a deterministic set of regular files and directory entries."""
    names = set()
    directory = bytearray(CLUSTER_SIZE)
    offset = 0
    for name, data in sorted(children):
        if name.upper() in names:
            raise ValueError(f"case collision in {label}: {name}")
        names.add(name.upper())
        if isinstance(data, list):
            cluster, length = bundle_directory(data, allocate, files, f"{label}/{name}")
            entry = file_entry(name, cluster, b"", attributes=0x10, data_length=length)
        else:
            cluster = allocate(len(data))
            files.append((cluster, data))
            entry = file_entry(name, cluster, data)
        # The guest scans entry sets one cluster at a time. Use the same
        # padding as /bin and reserve an end marker after the last entry.
        if offset + len(entry) + 32 > len(directory):
            directory.extend(bytes(CLUSTER_SIZE))
        offset = append_directory_entry(directory, offset, entry, label)
    length = len(directory)
    cluster = allocate(length)
    files.append((cluster, directory))
    return cluster, length


def bundle_files(root):
    if root.is_symlink() or not root.is_dir():
        raise ValueError(f"bundle directory required: {root}")
    children = []
    for entry in root.iterdir():
        if entry.is_symlink():
            raise ValueError(f"links are unsupported in bundles: {entry}")
        if entry.is_dir():
            data = bundle_files(entry)
        elif entry.is_file():
            data = entry.read_bytes()
        else:
            raise ValueError(f"regular bundle file required: {entry}")
        children.append((entry.name, data))
    return children


def ca_refresh_service(schedule_ca):
    enabled = "true" if schedule_ca else "false"
    return ("command=/fat/bin/ca-refresh\n"
            "process=ca-refresh\n"
            "log=/fat/var/log/ca-refresh.log\n"
            f"enabled={enabled}\n"
            "restart=always\n"
            "max_log=16384\n").encode("ascii")


def system_update_service():
    return (b"command=/fat/bin/system-update\n"
            b"process=system-update\n"
            b"log=/fat/var/log/system-update.log\n"
            b"enabled=false\n"
            b"restart=always\n"
            b"max_log=16384\n")


def system_files(store, keys, commands, bundles):
    """Verify the selected generation and exclude ownership of built-in files."""
    import srvpkg
    import srvpkg_system

    with tempfile.TemporaryDirectory() as work:
        root = Path(work)
        catalog, manifests = srvpkg_system.load(store, keys, root)
        extra = dict(bundle_files(root))
    reserved = {name.lower() for name in commands} | {"node-http-demo.js"}
    for name, data in extra.get("bin", []):
        if name.lower() in reserved or not isinstance(data, bytes) or not data:
            raise ValueError(f"system command conflicts with image or is empty: {name}")
    ids = {app["id"] for manifest in manifests.values() for app in manifest["applications"]}
    for name, files in bundles:
        contents = dict(dict(files)["Contents"])
        if srvpkg.read_json(contents["manifest.json"])["id"] in ids:
            raise ValueError(f"duplicate built-in application in {name}")
    reserved = {"help", "examples", "wallpapers", "srvpkg-system.json"}
    for name, _ in extra.get("share", []):
        if name.lower() in reserved:
            raise ValueError(f"reserved system data path: share/{name}")
    receipt = {"generation": catalog["generation"], "packages": catalog["active"]}
    extra.setdefault("share", []).append(("srvpkg-system.json", srvpkg.json_bytes(receipt)))
    return extra


def extra_entries(children, allocate, payloads, label):
    entries = []
    for name, data in sorted(children):
        if isinstance(data, list):
            first, size = bundle_directory(data, allocate, payloads, label + "/" + name)
            entries.append(file_entry(name, first, b"", attributes=0x10, data_length=size))
        else:
            first = allocate(len(data))
            payloads.append((first, data))
            entries.append(file_entry(name, first, data))
    return entries


def main():
    if len(sys.argv) < 2:
        print("usage: mk_exfat_image.py output.img [--live|--capture-only|--node-npm|--node-cxx|--node-cache|--compact-desktop|--pro121-home|--air61-home|--air62-home|--trackpad-desktop|--probe-userspace] [--work-disk|--work-disk-1g|--work-disk-1536m] [--local=DIR] [--sdk=DIR [--kernel-src=DIR] [--system-src=DIR]] [--wallpapers=DIR] [--toolkit-fonts] [--schedule-ca] [--bundle=DIR ...] [--system-store=DIR --system-key=PEM ...] [name=app.elf ...]", file=sys.stderr)
        return 2

    if LIVE_IMAGE and (SYSTEM_BUILD or NODE_IMAGE):
        raise ValueError("--live is a separate profile from work and Node images")
    # Kernel-only diagnostic boots need a RAM log volume, no userspace.
    capture_only = sys.argv[2:] == ["--capture-only"]
    sizes = {"--node-cache": 3072 * 2048, "--node-cxx": 384 * 2048, "--node-npm": TOTAL_SECTORS, "--probe-userspace": 28 * 2048, "--trackpad-desktop": 32 * 2048, "--compact-desktop": 40 * 2048, "--pro121-home": 44 * 2048, "--air61-home": 56 * 2048, "--air62-home": 36 * 2048}
    profile = sys.argv[2] if len(sys.argv) > 2 else ""
    compact = profile in sizes
    total_sectors = 6144 if capture_only else sizes.get(profile, TOTAL_SECTORS)
    cluster_count = (total_sectors - CLUSTER_HEAP_OFFSET) // SECTORS_PER_CLUSTER
    if (cluster_count + 2) * 4 > FAT_LENGTH * SECTOR_SIZE or cluster_count > CLUSTER_SIZE * 8:
        raise ValueError("volume exceeds FAT or single-cluster bitmap capacity")
    if CACHE_IMAGE:
        # Leave the unused portion of the 3 GiB test disk sparse.
        with open(sys.argv[1], "w+b") as output:
            output.truncate(total_sectors * SECTOR_SIZE)
            image = mmap.mmap(output.fileno(), 0)
    else:
        image = bytearray(total_sectors * SECTOR_SIZE)

    boot = bytearray(SECTOR_SIZE)
    boot[0:3] = b"\xeb\x76\x90"
    boot[3:11] = b"EXFAT   "
    struct.pack_into("<Q", boot, 64, 0)
    struct.pack_into("<Q", boot, 72, total_sectors)
    struct.pack_into("<I", boot, 80, FAT_OFFSET)
    struct.pack_into("<I", boot, 84, FAT_LENGTH)
    struct.pack_into("<I", boot, 88, CLUSTER_HEAP_OFFSET)
    struct.pack_into("<I", boot, 92, cluster_count)
    struct.pack_into("<I", boot, 96, ROOT_DIRECTORY_CLUSTER)
    struct.pack_into("<I", boot, 100, 0x53525652)
    struct.pack_into("<H", boot, 104, 0x0100)
    boot[108] = 9
    boot[109] = SECTORS_PER_CLUSTER.bit_length() - 1
    boot[110] = 1
    boot[111] = 0x80
    boot[112] = 1
    struct.pack_into("<H", boot, 510, 0xAA55)
    image[0:SECTOR_SIZE] = boot
    write_boot_regions(image)

    fat_base = FAT_OFFSET * SECTOR_SIZE
    default_names = ["hello", "cat", "webd", "httpget", "udpdns", "udpecho", "netstat", "ifconfig", "route",
                     "arp", "ping", "host", "netcheck", "netabi", "tcpstress", "sysabi", "spin", "ui", "desktop", "displayd", "gui", "surfacedemo", "gui2demo", "calc", "notes", "textedit",
                     "paint"]
    schedule_ca = False
    app_names = []
    app_data = {}
    local = None
    sdk = None
    bundles = []
    system_store, system_keys = None, []
    wallpapers = []
    toolkit_fonts = False
    air62_checklist = False
    ssd_checklist = False
    for arg in ([] if capture_only else sys.argv[3:] if compact or LIVE_IMAGE else sys.argv[2:]):
        if arg.startswith("--system-store="):
            if system_store is not None or not arg.split("=", 1)[1]:
                raise ValueError("provide one system package store")
            system_store = Path(arg.split("=", 1)[1])
            continue
        if arg.startswith("--system-key="):
            system_keys.append(Path(arg.split("=", 1)[1]))
            continue
        if arg == "--schedule-ca":
            schedule_ca = True
            continue
        if arg=="--air62-ssd-checklist" and profile=="--compact-desktop":
            ssd_checklist=True
            continue
        if arg=="--air62-checklist" and profile=="--compact-desktop":
            air62_checklist=True
            continue
        if arg in ("--work-disk", "--work-disk-1g", "--work-disk-1536m"):
            continue
        if arg.startswith("--local="):
            if local is not None or not SYSTEM_BUILD:
                raise ValueError("--local requires one work disk")
            local = bundle_files(Path(arg.split("=", 1)[1]))
            continue
        if arg.startswith("--sdk="):
            sdk = bundle_files(Path(arg.split("=", 1)[1]))
            continue
        if arg.startswith(("--kernel-src=", "--system-src=")):
            name = arg[2:].split("-", 1)[0]
            if sdk is None:
                raise ValueError(f"--{name}-src requires --sdk first")
            sdk.append((name, bundle_files(Path(arg.split("=", 1)[1]))))
            continue
        if arg == "--toolkit-fonts":
            toolkit_fonts = True
            continue
        if arg.startswith("--wallpapers="):
            wallpapers = bundle_files(Path(arg.split("=", 1)[1]))
            continue
        if arg.startswith("--bundle="):
            bundle = Path(arg.split("=", 1)[1])
            if len(bundle.name) <= 4 or not bundle.name.endswith(".app"):
                raise ValueError(f"bundles must have an .app directory name: {bundle}")
            bundles.append((bundle.name, bundle_files(bundle)))
            continue
        index = len(app_names)
        if "=" in arg:
            name, path = arg.split("=", 1)
        else:
            if index >= len(default_names):
                print("too many positional apps; use name=path", file=sys.stderr)
                return 2
            name, path = default_names[index], arg
        if not name or "/" in name:
            print(f"invalid app name: {name}", file=sys.stderr)
            return 2
        app_names.append(name)
        with open(path, "rb") as app:
            try:
                app_data[name] = runtime_elf(app.read())
            except ValueError as error:
                print(f"{path}: {error}", file=sys.stderr)
                return 2

    if bool(system_store) != bool(system_keys):
        raise ValueError("specify --system-store and --system-key together")
    extra = system_files(system_store, system_keys, app_names, bundles) if system_store else {}
    if toolkit_fonts:
        share = extra.setdefault("share", [])
        if any(name.lower() == "fonts" for name, _ in share):
            raise ValueError("system data conflicts with desktop share/fonts")
        source = Path(__file__).resolve().parents[1] / "userspace/lib/assets/fonts"
        names = ("DejaVuSans.ttf", "DejaVuSansMono.ttf", "LICENSE-DejaVu.txt")
        share.append(("fonts", [(name, (source / name).read_bytes()) for name in names]))
    bundles.extend(extra.pop("apps", []))
    for name, data in extra.pop("bin", []):
        app_names.append(name)
        app_data[name] = data

    allocated_clusters = set([2, 3])
    allocated_clusters.update(range(ROOT_DIRECTORY_CLUSTER, ROOT_DIRECTORY_CLUSTER + ROOT_DIRECTORY_CLUSTERS))
    next_cluster = ROOT_DIRECTORY_CLUSTER + ROOT_DIRECTORY_CLUSTERS

    def allocate_clusters(data_length):
        nonlocal next_cluster
        if data_length == 0:
            return 0
        cluster = next_cluster
        count = (data_length + CLUSTER_SIZE - 1) // CLUSTER_SIZE
        allocated_clusters.update(range(cluster, cluster + count))
        next_cluster += count
        return cluster

    static_files = [
        ("hello", b"Hello from the srvros exFAT volume.\n"),
        ("notes", b"This image is mounted read-only at /fat.\n"),
        ("index.html",
            b"<!doctype html>\n"
            b"<html><head><meta charset=\"utf-8\"><title>srvros</title></head>\n"
            b"<body><h1>srvros</h1><p>This page is served by a ring-3 web server reading files from exFAT.</p>\n"
            b"<p><a href=\"/hello.html\">hello page</a> <a href=\"/status.txt\">status</a></p></body></html>\n"),
        ("hello.html",
            b"<!doctype html>\n"
            b"<html><head><meta charset=\"utf-8\"><title>Hello from srvros</title></head>\n"
            b"<body><h1>Hello from srvros</h1><p>The HTTP response body came from /fat/hello.html.</p></body></html>\n"),
        ("status.txt",
            b"srvros webd: static file serving from exFAT is online.\n"),
    ]
    www_files = [
        ("index.html",
            b"<!doctype html>\n"
            b"<html><head><meta charset=\"utf-8\"><title>srvros</title>\n"
            b"<link rel=\"stylesheet\" href=\"/assets/site.css\"></head>\n"
            b"<body><h1>srvros</h1><p>This page is served by a ring-3 web server reading files from /fat/www.</p>\n"
            b"<p><a href=\"/hello.html\">hello page</a> <a href=\"/status.txt\">status</a></p></body></html>\n"),
        ("hello.html",
            b"<!doctype html>\n"
            b"<html><head><meta charset=\"utf-8\"><title>Hello from srvros</title></head>\n"
            b"<body><h1>Hello from srvros</h1><p>The HTTP response body came from /fat/www/hello.html.</p></body></html>\n"),
        ("status.txt",
            b"srvros webd: static file serving from /fat/www is online.\n"),
        ("large.txt",
            b"srvros large tcp payload begins\n" +
            (b"0123456789abcdefghijklmnopqrstuvwxyz\n" * 160) +
            b"srvros large tcp payload ends\n"),
    ]
    www_asset_files = [
        ("site.css",
            b"body{font-family:sans-serif;max-width:48rem;margin:3rem auto;line-height:1.5}"
            b"h1{color:#2f7d78}a{color:#4f6bed}\n"),
    ]
    etc_files = [
        ("profile",
            b"# srvros login shell profile\n"
            b"export PATH=/fat/bin:/:/fat\n"
            b"export TMPDIR=/fat/tmp\n"
            b"export HOME=/fat/home\n"
            b"export PS1='\\w $ '\n"
            b"alias ll='ls /fat/bin'\n"),
        ("init.sh",
            b"# srvros service startup\n"
            b"echo init-script-ok\n"
            b"svscan &\n"),
        ("resolv.conf",
            b"# srvros resolver fallback\n"
            b"nameserver 10.0.2.3\n"),
    ]
    profile_d_files = [
        ("00-defaults.sh",
            b"# sourced by sh --login after /fat/etc/profile\n"
            b"export EDITOR=textedit\n"
            b"export PAGER=more\n"
            b"export PROFILE_D=ready\n"),
    ]
    displayd_files = [
        ("apps.conf",
            b"# id|label|title|category|path|icon|color|width|height|flags|order\n"
            b"# flags: none, hidden, disabled, or a numeric bitmask where hidden=1 disabled=2\n"
            b"notes|NOTES|NOTES|Productivity|/fat/bin/notes|N|0x2f6f68|720|430|none|10\n"
            b"fileman|FILES|FILE MANAGER|System|/fat/bin/fileman|F|0x5a7b8c|720|430|none|20\n"
            b"textedit|EDIT|TEXT EDIT|Productivity|/fat/bin/textedit|E|0x3f6c8f|620|430|none|30\n"
            b"paint|PAINT|PAINT|Creative|/fat/bin/paint|P|0x84643d|720|520|none|40\n"
            b"gui2demo|GUI2|GUI2 DEMO|Demos|/fat/bin/gui2demo|G2|0x335b7a|300|180|none|50\n"
            b"surfacedemo|SURFACE|SURFACE DEMO|Demos|/fat/bin/surfacedemo|S|0x60548d|240|140|none|60\n"
            b"calc|CALC|CALCULATOR|Utilities|/fat/bin/calc|C|0x70485f|280|220|none|70\n"),
    ]
    service_files = [
        ("webd.svc",
            b"# srvros web server service\n"
            b"command=/fat/bin/webd\n"
            b"args=/fat/www\n"
            b"process=webd\n"
            b"log=/fat/var/log/webd.log\n"
            b"requires=network\n"
            b"health=listen:80\n"
            b"enabled=true\n"
            b"restart=always\n"
            b"max_log=16384\n"),
    ]
    if "ca-refresh" in app_data:
        service_files.append(("ca-refresh.svc", ca_refresh_service(schedule_ca)))
    if "system-update" in app_data:
        service_files.append(("system-update.svc", system_update_service()))
    help_files = [
        ("daily112.txt", b"Ten-minute desktop trial - RAM only. Keep AC and USB.\n"
         b"Speed 3, acceleration on. Use disposable notes. No sleep.\n\n"
         b"Command-Space opens apps. Try Help, Files and Calculator.\n"
         b"Type and edit in Text. Scroll Help. Switch between apps.\n"
         b"Drag, resize, close and reopen windows. Try small targets.\n"
         b"Leave it idle for a minute, then move and drag again.\n"
         b"Watch for jumps, lag, trails and missed clicks.\n\n"
         b"At 10 min done, use SrvrOS > Return to console.\n"
         b"Ctrl-Alt-Esc exits early. Discard any edits.\n"
         b"If halted, photograph the screen and power off without retry.\n"),
        ("retina.txt", b"Retina desktop trial - about 15 seconds\n\n"
         b"Drag Text aside, then click and drag Help.\n"
         b"Release each window. Resize Text if time permits.\n"
         b"Watch for trails, flicker or a split image.\n\n"
         b"Leave both windows open. Avoid editing or saving.\n"
         b"Keep USB connected until Ubuntu returns automatically.\n"
         b"If halted, photograph the screen and power off without retrying.\n"),
        ("shell.txt",
            b"srvsh shell\n"
            b"\n"
            b"Usage: sh [--login] [-c command|script] [args]\n"
            b"Builtins cover cd, pwd, export, unset, alias, jobs, fg, bg, wait,\n"
            b"service, dhcp, net, dns, read, tests, functions, loops, case, and source.\n"
            b"Command search uses PATH, defaulting to /fat/bin, /, and /fat.\n"
            b"Use pipelines, redirection, command substitution, globs, and background jobs.\n"
            b"Discovery commands: help -l, help <topic>, man <topic>, and apropos <word>.\n"),
        ("builtins.txt",
            b"shell builtins\n"
            b"\n"
            b"help man apropos exit exec return shift set source . path cd pwd clear\n"
            b"echo env export unset alias history type which command test [ break\n"
            b"continue jobs wait fg bg kill service dhcp net dns rmdir read :\n"
            b"\n"
            b"Use help shell for the shell overview and help syntax for control flow.\n"),
        ("commands.txt",
            b"bundled commands\n"
            b"\n"
            b"ls cat more write cp rm mkdir mv tap wc grep head tail tee find du df\n"
            b"sort uniq cut xargs seq realpath id whoami readlink cmp yes install diff\n"
            b"tar gzip gunzip minizip miniunz patch make byacc sed expr printf tr dd ed\n"
            b"ln sync test [ cksum sum comm paste join split od hexdump strings file tty\n"
            b"stty time timeout nohup nice stat chmod ps kill which env pwd true false\n"
            b"sleep date touch mktemp basename dirname uname hostname uptime hello svscan\n"
            b"webd httpget udpdns udpecho netstat ifconfig route arp ping host netcheck playwav\n"
            b"netabi tcpstress sysabi spin fpdemo desktop displayd gui surfacedemo\n"
            b"gui2demo calc notes textedit paint posixdemo threadstress ttydemo jsondemo\n"
            b"inidemo linedemo sqlitedemo zlibdemo lua uvdemo libuvdemo\n"),
        ("syntax.txt",
            b"shell syntax\n"
            b"\n"
            b"command [args]\n"
            b"{ commands; }\n"
            b"name() { commands; }\n"
            b"if command; then commands; else commands; fi\n"
            b"for name in words; do commands; done\n"
            b"while command; do commands; done\n"
            b"case word in pattern) commands ;; esac\n"
            b"Separate commands with ;, chain with && or ||, append & for background.\n"
            b"Single quotes preserve every character, including backslashes.\n"
            b"Double quotes expand variables; backslash escapes only $, backtick,\n"
            b"double quote, backslash and newline. Other backslashes are literal.\n"
            b"Use single quotes around inline awk programs containing $ or backslashes.\n"),
        ("expansion.txt",
            b"shell expansion\n"
            b"\n"
            b"$VAR ${VAR} $? $$ $! $0 $1 $# $@\n"
            b"$(command) for command substitution\n"
            b"$((expr)) for arithmetic expansion\n"
            b"NAME=value command for command-local environment values\n"
            b"Unquoted * and ? perform pathname glob expansion.\n"),
        ("redirection.txt",
            b"redirection and pipelines\n"
            b"\n"
            b"command < file\n"
            b"command > file\n"
            b"command >> file\n"
            b"command 2> file\n"
            b"command 2>> file\n"
            b"command 2>&1\n"
            b"command | command [...]\n"
            b"Use tap to split a stream to stdout and a secondary output.\n"),
        ("service.txt",
            b"srvros services\n"
            b"\n"
            b"Service files live in /fat/etc/services/*.svc and are supervised by svscan.\n"
            b"Useful commands:\n"
            b"  service list\n"
            b"  service status <name>\n"
            b"  service start <name>\n"
            b"  service stop <name>\n"
            b"  service restart [--wait] <name>\n"
            b"  service set <name> <key> <value>\n"
            b"  service unset <name> <key>\n"),
        ("webd.txt",
            b"webd\n"
            b"\n"
            b"webd is the srvros static web server and serves files over TCP port 80.\n"
            b"The default service runs\n"
            b"/fat/bin/webd /fat/www and logs through svscan to /fat/var/log/webd.log.\n"
            b"Try: service start webd, httpget 10.0.2.15 /, or cat /fat/www/index.html.\n"),
        ("network.txt",
            b"network\n"
            b"\n"
            b"Use dhcp to request an address, net to print interface state, dns to resolve\n"
            b"a hostname, and ping/httpget/udpdns/udpecho for basic traffic tests.\n"
            b"Configuration currently favors QEMU user networking with DNS at 10.0.2.3.\n"),
        ("gui.txt",
            b"gui\n"
            b"\n"
            b"Run gui from the shell, or run /fat/bin/gui from the monitor, to start the\n"
            b"supported displayd desktop. displayd owns the framebuffer compositor, dock,\n"
            b"taskbar, window frames, resize/minimize/close controls, and app launchers.\n"
            b"GUI2 clients include calc, notes, fileman, textedit, paint, gui2demo, and surfacedemo.\n"
            b"Launcher metadata lives in /fat/etc/displayd/apps.conf.\n"
            b"ui and desktop remain available as legacy GUI regression tools.\n"),
        ("files.txt",
            b"files\n"
            b"\n"
            b"The exFAT volume is mounted at /fat. Core directories include /fat/bin,\n"
            b"/fat/etc, /fat/etc/services, /fat/share/help, /fat/var/log, and /fat/www.\n"
            b"Common tools include ls, cat, more, cp, rm, mkdir, rmdir, mv, find, du, df,\n"
            b"stat, chmod, head, tail, grep, sort, uniq, cut, sed, tee, tap, and wc.\n"
            b"Most CLI tools accept -h or --help for a short usage line.\n"),
        ("more.txt",
            b"more [-n lines] [file ...]\n"
            b"\n"
            b"more displays text a page at a time. Press space to continue, enter for one\n"
            b"line, or q to quit. Use --plain to print without prompts in scripts.\n"
            b"Examples: more /fat/share/help/shell.txt; more --plain /fat/status.txt.\n"),
        ("cli.txt",
            b"cli daily driver\n"
            b"\n"
            b"Most core tools accept -h/--help. File and text tools that parse options\n"
            b"also accept -- to stop option processing. Several filters read stdin when\n"
            b"no file is provided, and cat/grep/head/tail/wc accept - as stdin.\n"
            b"env can run commands with modified environments. seq, realpath,\n"
            b"readlink, id, whoami, cmp, yes, install, diff, tar, gzip, gunzip, minizip, miniunz, patch, make, byacc,\n"
            b"cksum, sum, comm, paste, join, split, od, hexdump, strings, file, timeout, nohup, and nice provide small\n"
            b"script-porting helpers.\n"
            b"Examples live under /fat/share/examples.\n"),
        ("profile.txt",
            b"profile\n"
            b"\n"
            b"Login shells run /fat/etc/profile, then every immediate *.sh file in\n"
            b"/fat/etc/profile.d. The generated profile sets PATH, TMPDIR, HOME, PS1,\n"
            b"EDITOR, PAGER, and a small ll alias.\n"),
    ]
    example_files = [] if capture_only else [("stereo.wav", channel_test_wav()),
        # Keep room for both Home releases and the pinned EFI recovery
        # during upgrades. Only the battery workload uses the two-minute clip.
        *([] if profile in ("--air62-home", "--node-npm", "--node-cxx", "--node-cache") else [("workload.wav", channel_test_wav(repeats=20))]),
        ("device-checks.sh", (Path(__file__).resolve().parents[1]/"userspace/examples/device-checks.sh").read_bytes()),
        ("tap-diagnostics.sh", (Path(__file__).resolve().parents[1]/"userspace/examples/tap-diagnostics.sh").read_bytes()),
        ("tap-checks.sh", (Path(__file__).resolve().parents[1]/"userspace/examples/tap-checks.sh").read_bytes()),
        ("trackpad-checks.sh", (Path(__file__).resolve().parents[1]/"userspace/examples/trackpad-checks.sh").read_bytes()),
        ("network-trial.sh", (Path(__file__).resolve().parents[1]/"userspace/examples/network-trial.sh").read_bytes()),
        ("network-check.sh",
            b"#!/fat/bin/sh\n"
            b"echo Network check starting\n"
            b"date\n"
            b"dhcp\n"
            b"echo dhcp-status=$?\n"
            b"ifconfig\n"
            b"host ${1:-example.com}\n"
            b"echo dns-status=$?\n"
            b"httpget ${2:-example.com} / ${3:-80}\n"
            b"echo http-status=$?\n"
            b"echo Network check complete\n"),
        ("hello.sh",
            b"#!/fat/bin/sh\n"
            b"echo hello from srvros\n"
            b"echo cwd=$PWD\n"),
        ("pipeline.sh",
            b"#!/fat/bin/sh\n"
            b"cat /fat/status.txt | grep exFAT | wc\n"),
        ("service-webd.sh",
            b"#!/fat/bin/sh\n"
            b"service webd check-config\n"
            b"service webd start\n"
            b"service webd status\n"),
        ("ed-script",
            b"a\n"
            b"alpha\n"
            b"beta\n"
            b".\n"
            b"1,2p\n"
            b"1d\n"
            b"$a\n"
            b"gamma\n"
            b".\n"
            b"/beta/s/be[[:alpha:]]a/ta-be/\n"
            b"w /fat/ed-output.txt\n"
            b"q\n"),
        ("ed-expected",
            b"ta-be\n"
            b"gamma\n"),
        ("ports-smoke-ed.sh",
            b"#!/fat/bin/sh\n"
            b"rm -f /fat/ed-output.txt\n"
            b"ed -s < /fat/share/examples/ed-script\n"
            b"cmp /fat/ed-output.txt /fat/share/examples/ed-expected && echo ed-smoke-ok\n"),
        ("ports-smoke-miniport.sh",
            b"#!/fat/bin/sh\n"
            b"rm -r /fat/miniport-src\n"
            b"rm -r /fat/work\n"
            b"rm -r /fat/local\n"
            b"mkdir -p /fat/miniport-src/src\n"
            b"write /fat/miniport-src/src/miniport.sh 'echo miniport-v1'\n"
            b"write /fat/miniport-src/Makefile 'PREFIX = /fat/local'\n"
            b"write -a /fat/miniport-src/Makefile 'all: build/miniport'\n"
            b"write -a /fat/miniport-src/Makefile 'build/miniport: src/miniport.patched'\n"
            b"write -a /fat/miniport-src/Makefile 'mkdir -p build'\n"
            b"write -a /fat/miniport-src/Makefile 'cp $< $@'\n"
            b"write -a /fat/miniport-src/Makefile '.PHONY: install clean'\n"
            b"write -a /fat/miniport-src/Makefile 'install: all'\n"
            b"write -a /fat/miniport-src/Makefile 'install -D build/miniport $(PREFIX)/bin/miniport'\n"
            b"write -a /fat/miniport-src/Makefile 'clean:'\n"
            b"write -a /fat/miniport-src/Makefile 'rm -r build'\n"
            b"write /fat/miniport.patch '--- before'\n"
            b"write -a /fat/miniport.patch '+++ after'\n"
            b"write -a /fat/miniport.patch '@@ -1 +1 @@'\n"
            b"write -a /fat/miniport.patch '-echo miniport-v1'\n"
            b"write -a /fat/miniport.patch '+echo miniport-patched'\n"
            b"tar -cf /fat/miniport.tar /fat/miniport-src\n"
            b"gzip -c /fat/miniport.tar > /fat/miniport.tar.gz\n"
            b"rm -r /fat/miniport-src\n"
            b"mkdir -p /fat/work\n"
            b"gunzip -c /fat/miniport.tar.gz > /fat/work/miniport.tar\n"
            b"tar -xf /fat/work/miniport.tar -C /fat/work\n"
            b"cd /fat/work/fat/miniport-src\n"
            b"cp src/miniport.sh src/miniport.original\n"
            b"patch -i /fat/miniport.patch -o src/miniport.patched src/miniport.sh\n"
            b"make install\n"
            b"sh /fat/local/bin/miniport\n"
            b"make clean\n"
            b"cmp -s src/miniport.sh src/miniport.original && echo miniport-source-preserved\n"
            b"stat build/miniport\n"),
    ]
    files = []
    for name, data in static_files:
        files.append((name, allocate_clusters(len(data)), data))
    node_http_demo = (
        b"const http = require('http');\n"
        b"const fs = require('fs');\n"
        b"const root = '/fat/www';\n"
        b"process.on('uncaughtException', () => {});\n"
        b"process.on('unhandledRejection', () => {});\n"
        b"const mime = {\n"
        b"  '.html': 'text/html; charset=utf-8',\n"
        b"  '.txt': 'text/plain; charset=utf-8',\n"
        b"  '.css': 'text/css; charset=utf-8'\n"
        b"};\n"
        b"function clean(url) {\n"
        b"  url = String(url || '/');\n"
        b"  const q = url.indexOf('?');\n"
        b"  if (q >= 0) url = url.slice(0, q);\n"
        b"  if (url === '/' || url === '') return '/index.html';\n"
        b"  if (url.indexOf('..') >= 0 || url.indexOf('\\\\') >= 0) return null;\n"
        b"  if (url[0] !== '/') url = '/' + url;\n"
        b"  return url;\n"
        b"}\n"
        b"function extname(path) {\n"
        b"  const slash = path.lastIndexOf('/');\n"
        b"  const dot = path.lastIndexOf('.');\n"
        b"  return dot > slash ? path.slice(dot) : '';\n"
        b"}\n"
        b"const server = http.createServer((req, res) => {\n"
        b"  req.on('error', () => {});\n"
        b"  res.on('error', () => {});\n"
        b"  const rel = clean(req.url);\n"
        b"  if (rel === null) {\n"
        b"    res.statusCode = 400;\n"
        b"    res.setHeader('Content-Type', 'text/plain; charset=utf-8');\n"
        b"    res.end('bad request\\n');\n"
        b"    return;\n"
        b"  }\n"
        b"  try {\n"
        b"    const body = fs.readFileSync(root + rel);\n"
        b"    res.statusCode = 200;\n"
        b"    res.setHeader('Content-Type', mime[extname(rel)] || 'application/octet-stream');\n"
        b"    res.setHeader('Content-Length', String(body.length));\n"
        b"    res.end(body);\n"
        b"  } catch (err) {\n"
        b"    res.statusCode = 404;\n"
        b"    res.setHeader('Content-Type', 'text/plain; charset=utf-8');\n"
        b"    res.end('not found\\n');\n"
        b"  }\n"
        b"});\n"
        b"server.on('clientError', (err, socket) => {\n"
        b"  try { socket.end('HTTP/1.1 400 Bad Request\\r\\nConnection: close\\r\\n\\r\\n'); } catch (e) {}\n"
        b"});\n"
        b"server.listen(8080, '0.0.0.0', () => console.log('NODEHTTP-LISTEN 8080'));\n"
    )
    bin_files = [] if capture_only else [("node-http-demo.js", allocate_clusters(len(node_http_demo)), node_http_demo)]

    bin_dir_cluster = allocate_clusters(BIN_DIRECTORY_SIZE)
    etc_dir_cluster = allocate_clusters(SMALL_DIRECTORY_SIZE)
    services_dir_cluster = allocate_clusters(SMALL_DIRECTORY_SIZE)
    profile_d_dir_cluster = allocate_clusters(SMALL_DIRECTORY_SIZE)
    displayd_dir_cluster = allocate_clusters(SMALL_DIRECTORY_SIZE)
    var_dir_cluster = allocate_clusters(SMALL_DIRECTORY_SIZE)
    run_dir_cluster = allocate_clusters(SMALL_DIRECTORY_SIZE)
    log_dir_cluster = allocate_clusters(SMALL_DIRECTORY_SIZE)
    tmp_dir_cluster = allocate_clusters(SMALL_DIRECTORY_SIZE)
    home_dir_cluster = allocate_clusters(SMALL_DIRECTORY_SIZE)
    www_dir_cluster = allocate_clusters(SMALL_DIRECTORY_SIZE)
    www_assets_dir_cluster = allocate_clusters(SMALL_DIRECTORY_SIZE)
    share_dir_cluster = allocate_clusters(SMALL_DIRECTORY_SIZE)
    help_dir_cluster = allocate_clusters(SMALL_DIRECTORY_SIZE)
    examples_dir_cluster = allocate_clusters(SMALL_DIRECTORY_SIZE)
    etc_entries_data = []
    for name, data in etc_files:
        etc_entries_data.append((name, allocate_clusters(len(data)), data))
    profile_d_entries_data = []
    for name, data in profile_d_files:
        profile_d_entries_data.append((name, allocate_clusters(len(data)), data))
    displayd_entries_data = []
    for name, data in displayd_files:
        displayd_entries_data.append((name, allocate_clusters(len(data)), data))
    service_entries_data = []
    for name, data in service_files:
        service_entries_data.append((name, allocate_clusters(len(data)), data))
    www_entries_data = []
    for name, data in www_files:
        www_entries_data.append((name, allocate_clusters(len(data)), data))
    www_assets_entries_data = []
    for name, data in www_asset_files:
        www_assets_entries_data.append((name, allocate_clusters(len(data)), data))
    if profile=="--air62-home":
        help_files.append(("home62.txt",Path(__file__).with_name("air62-home.txt").read_bytes()))
    elif ssd_checklist:
        help_files.append(("air62.txt",Path(__file__).with_name("air62-ssd.txt").read_bytes()))
    elif air62_checklist:
        help_files.append(("air62.txt",Path(__file__).with_name("air62-desktop.txt").read_bytes()))
        help_files.append(("audio62.txt",Path(__file__).with_name("air62-audio.txt").read_bytes()))
        help_files.append(("range62.txt",Path(__file__).with_name("air62-range.txt").read_bytes()))
        help_files.append(("keys62.txt",Path(__file__).with_name("air62-keys.txt").read_bytes()))
        help_files.append(("sense62.txt",Path(__file__).with_name("air62-sensors.txt").read_bytes()))
        help_files.append(("power62.txt",Path(__file__).with_name("air62-power.txt").read_bytes()))
        help_files.append(("light62.txt",Path(__file__).with_name("air62-brightness.txt").read_bytes()))
    help_entries_data = []
    for name, data in help_files:
        help_entries_data.append((name, allocate_clusters(len(data)), data))
    example_entries_data = []
    for name, data in example_files:
        example_entries_data.append((name, allocate_clusters(len(data)), data))
    for name in app_names:
        data = app_data[name]
        if data:
            bin_files.append((name, allocate_clusters(len(data)), data))
    bundle_payloads = []
    if local:
        local_cluster, local_size = bundle_directory(local, allocate_clusters, bundle_payloads, "local")
    if sdk:
        sdk_cluster, sdk_size = bundle_directory(sdk, allocate_clusters, bundle_payloads, "sdk")
    wallpapers_cluster, wallpapers_size = (0, 0)
    if wallpapers:
        wallpapers_cluster, wallpapers_size = bundle_directory(wallpapers, allocate_clusters, bundle_payloads, "wallpapers")
    if bundles:
        apps_dir_cluster, apps_dir_size = bundle_directory(bundles, allocate_clusters, bundle_payloads, "apps")
    extra_share = extra_entries(extra.pop("share", []), allocate_clusters, bundle_payloads, "share")
    extra_root = extra_entries(extra.items(), allocate_clusters, bundle_payloads, "usr")
    used_clusters = next_cluster - 2
    if used_clusters > cluster_count:
        print(
            f"image is too small: need {used_clusters} clusters, have {cluster_count}",
            file=sys.stderr,
        )
        return 1
    struct.pack_into("<I", image, fat_base + 0 * 4, 0xFFFFFFF8)
    struct.pack_into("<I", image, fat_base + 1 * 4, 0xFFFFFFFF)
    for cluster in allocated_clusters:
        struct.pack_into("<I", image, fat_base + cluster * 4, 0xFFFFFFFF)
    for cluster in range(ROOT_DIRECTORY_CLUSTER, ROOT_DIRECTORY_CLUSTER + ROOT_DIRECTORY_CLUSTERS - 1):
        struct.pack_into("<I", image, fat_base + cluster * 4, cluster + 1)

    bitmap = bytearray(CLUSTER_SIZE)
    for cluster in allocated_clusters:
        index = cluster - 2
        bitmap[index // 8] |= 1 << (index % 8)
    image[cluster_offset(2):cluster_offset(2) + len(bitmap)] = bitmap

    upcase = ascii_upcase_table()
    image[cluster_offset(3):cluster_offset(3) + len(upcase)] = upcase

    root = bytearray(ROOT_DIRECTORY_SIZE)
    offset = 0
    root[offset] = 0x81
    struct.pack_into("<I", root, offset + 20, 2)
    struct.pack_into("<Q", root, offset + 24, (cluster_count + 7) // 8)
    offset += 32

    root[offset] = 0x82
    struct.pack_into("<I", root, offset + 20, 3)
    struct.pack_into("<Q", root, offset + 24, len(upcase))
    struct.pack_into("<I", root, offset + 4, checksum32(upcase))
    offset += 32

    for entry in extra_root:
        offset = append_directory_entry(root, offset, entry, "root")
    bin_entries = bytearray(BIN_DIRECTORY_SIZE)
    bin_offset = 0
    etc_entries = bytearray(SMALL_DIRECTORY_SIZE)
    etc_offset = 0
    offset = append_directory_entry(
        root,
        offset,
        file_entry("bin", bin_dir_cluster, b"", attributes=0x10, data_length=BIN_DIRECTORY_SIZE),
        "root",
    )
    if local:
        offset = append_directory_entry(
            root, offset, file_entry("local", local_cluster, b"", attributes=0x10, data_length=local_size), "root"
        )
    if sdk:
        offset = append_directory_entry(
            root, offset, file_entry("sdk", sdk_cluster, b"", attributes=0x10, data_length=sdk_size), "root"
        )
    if bundles:
        offset = append_directory_entry(
            root, offset, file_entry("apps", apps_dir_cluster, b"", attributes=0x10, data_length=apps_dir_size), "root"
        )
    offset = append_directory_entry(
        root,
        offset,
        file_entry("etc", etc_dir_cluster, b"", attributes=0x10, data_length=SMALL_DIRECTORY_SIZE),
        "root",
    )
    offset = append_directory_entry(
        root,
        offset,
        file_entry("var", var_dir_cluster, b"", attributes=0x10, data_length=SMALL_DIRECTORY_SIZE),
        "root",
    )
    offset = append_directory_entry(
        root,
        offset,
        file_entry("run", run_dir_cluster, b"", attributes=0x10, data_length=SMALL_DIRECTORY_SIZE),
        "root",
    )
    offset = append_directory_entry(
        root,
        offset,
        file_entry("tmp", tmp_dir_cluster, b"", attributes=0x10, data_length=SMALL_DIRECTORY_SIZE),
        "root",
    )
    offset = append_directory_entry(
        root,
        offset,
        file_entry("home", home_dir_cluster, b"", attributes=0x10, data_length=SMALL_DIRECTORY_SIZE),
        "root",
    )
    offset = append_directory_entry(
        root,
        offset,
        file_entry("www", www_dir_cluster, b"", attributes=0x10, data_length=SMALL_DIRECTORY_SIZE),
        "root",
    )
    offset = append_directory_entry(
        root,
        offset,
        file_entry("share", share_dir_cluster, b"", attributes=0x10, data_length=SMALL_DIRECTORY_SIZE),
        "root",
    )

    for name, cluster, data in files:
        offset = append_directory_entry(root, offset, file_entry(name, cluster, data), "root")
        for i in range(0, len(data), CLUSTER_SIZE):
            chunk_cluster = cluster + (i // CLUSTER_SIZE)
            file_data = bytearray(CLUSTER_SIZE)
            file_data[:min(CLUSTER_SIZE, len(data) - i)] = data[i:i + CLUSTER_SIZE]
            image[cluster_offset(chunk_cluster):cluster_offset(chunk_cluster) + CLUSTER_SIZE] = file_data

    for name, cluster, data in bin_files:
        bin_offset = append_directory_entry(bin_entries, bin_offset, file_entry(name, cluster, data), "bin")
        start = cluster_offset(cluster)
        image[start:start + len(data)] = data
    for cluster, data in bundle_payloads:
        if data:
            offset_bytes = cluster_offset(cluster)
            image[offset_bytes:offset_bytes + len(data)] = data

    services_entry_set = file_entry("services", services_dir_cluster, b"", attributes=0x10, data_length=SMALL_DIRECTORY_SIZE)
    etc_offset = append_directory_entry(etc_entries, etc_offset, services_entry_set, "etc")
    profile_d_entry_set = file_entry("profile.d", profile_d_dir_cluster, b"", attributes=0x10, data_length=SMALL_DIRECTORY_SIZE)
    etc_offset = append_directory_entry(etc_entries, etc_offset, profile_d_entry_set, "etc")
    displayd_entry_set = file_entry("displayd", displayd_dir_cluster, b"", attributes=0x10, data_length=SMALL_DIRECTORY_SIZE)
    etc_offset = append_directory_entry(etc_entries, etc_offset, displayd_entry_set, "etc")
    for name, cluster, data in etc_entries_data:
        entry_set = file_entry(name, cluster, data)
        etc_offset = append_directory_entry(etc_entries, etc_offset, entry_set, "etc")
        for i in range(0, len(data), CLUSTER_SIZE):
            chunk_cluster = cluster + (i // CLUSTER_SIZE)
            file_data = bytearray(CLUSTER_SIZE)
            file_data[:min(CLUSTER_SIZE, len(data) - i)] = data[i:i + CLUSTER_SIZE]
            image[cluster_offset(chunk_cluster):cluster_offset(chunk_cluster) + CLUSTER_SIZE] = file_data

    profile_d_entries = bytearray(SMALL_DIRECTORY_SIZE)
    profile_d_offset = 0
    for name, cluster, data in profile_d_entries_data:
        entry_set = file_entry(name, cluster, data)
        profile_d_offset = append_directory_entry(profile_d_entries, profile_d_offset, entry_set, "etc/profile.d")
        for i in range(0, len(data), CLUSTER_SIZE):
            chunk_cluster = cluster + (i // CLUSTER_SIZE)
            file_data = bytearray(CLUSTER_SIZE)
            file_data[:min(CLUSTER_SIZE, len(data) - i)] = data[i:i + CLUSTER_SIZE]
            image[cluster_offset(chunk_cluster):cluster_offset(chunk_cluster) + CLUSTER_SIZE] = file_data

    displayd_entries = bytearray(SMALL_DIRECTORY_SIZE)
    displayd_offset = 0
    for name, cluster, data in displayd_entries_data:
        entry_set = file_entry(name, cluster, data)
        displayd_offset = append_directory_entry(displayd_entries, displayd_offset, entry_set, "etc/displayd")
        for i in range(0, len(data), CLUSTER_SIZE):
            chunk_cluster = cluster + (i // CLUSTER_SIZE)
            file_data = bytearray(CLUSTER_SIZE)
            file_data[:min(CLUSTER_SIZE, len(data) - i)] = data[i:i + CLUSTER_SIZE]
            image[cluster_offset(chunk_cluster):cluster_offset(chunk_cluster) + CLUSTER_SIZE] = file_data

    services_entries = bytearray(SMALL_DIRECTORY_SIZE)
    services_offset = 0
    for name, cluster, data in service_entries_data:
        entry_set = file_entry(name, cluster, data)
        services_offset = append_directory_entry(services_entries, services_offset, entry_set, "etc/services")
        for i in range(0, len(data), CLUSTER_SIZE):
            chunk_cluster = cluster + (i // CLUSTER_SIZE)
            file_data = bytearray(CLUSTER_SIZE)
            file_data[:min(CLUSTER_SIZE, len(data) - i)] = data[i:i + CLUSTER_SIZE]
            image[cluster_offset(chunk_cluster):cluster_offset(chunk_cluster) + CLUSTER_SIZE] = file_data

    var_entries = bytearray(SMALL_DIRECTORY_SIZE)
    var_offset = 0
    log_entry_set = file_entry("log", log_dir_cluster, b"", attributes=0x10, data_length=SMALL_DIRECTORY_SIZE)
    var_offset = append_directory_entry(var_entries, var_offset, log_entry_set, "var")
    log_entries = bytearray(SMALL_DIRECTORY_SIZE)
    run_entries = bytearray(SMALL_DIRECTORY_SIZE)
    tmp_entries = bytearray(SMALL_DIRECTORY_SIZE)
    home_entries = bytearray(SMALL_DIRECTORY_SIZE)

    www_entries = bytearray(SMALL_DIRECTORY_SIZE)
    www_offset = 0
    assets_entry_set = file_entry("assets", www_assets_dir_cluster, b"", attributes=0x10, data_length=SMALL_DIRECTORY_SIZE)
    www_offset = append_directory_entry(www_entries, www_offset, assets_entry_set, "www")
    for name, cluster, data in www_entries_data:
        entry_set = file_entry(name, cluster, data)
        www_offset = append_directory_entry(www_entries, www_offset, entry_set, "www")
        for i in range(0, len(data), CLUSTER_SIZE):
            chunk_cluster = cluster + (i // CLUSTER_SIZE)
            file_data = bytearray(CLUSTER_SIZE)
            file_data[:min(CLUSTER_SIZE, len(data) - i)] = data[i:i + CLUSTER_SIZE]
            image[cluster_offset(chunk_cluster):cluster_offset(chunk_cluster) + CLUSTER_SIZE] = file_data

    www_assets_entries = bytearray(SMALL_DIRECTORY_SIZE)
    www_assets_offset = 0
    for name, cluster, data in www_assets_entries_data:
        entry_set = file_entry(name, cluster, data)
        www_assets_offset = append_directory_entry(www_assets_entries, www_assets_offset, entry_set, "www/assets")
        for i in range(0, len(data), CLUSTER_SIZE):
            chunk_cluster = cluster + (i // CLUSTER_SIZE)
            file_data = bytearray(CLUSTER_SIZE)
            file_data[:min(CLUSTER_SIZE, len(data) - i)] = data[i:i + CLUSTER_SIZE]
            image[cluster_offset(chunk_cluster):cluster_offset(chunk_cluster) + CLUSTER_SIZE] = file_data

    share_entries = bytearray(SMALL_DIRECTORY_SIZE)
    share_offset = 0
    for entry in extra_share:
        share_offset = append_directory_entry(share_entries, share_offset, entry, "share")
    help_entry_set = file_entry("help", help_dir_cluster, b"", attributes=0x10, data_length=SMALL_DIRECTORY_SIZE)
    share_offset = append_directory_entry(share_entries, share_offset, help_entry_set, "share")
    examples_entry_set = file_entry("examples", examples_dir_cluster, b"", attributes=0x10, data_length=SMALL_DIRECTORY_SIZE)
    share_offset = append_directory_entry(share_entries, share_offset, examples_entry_set, "share")
    if wallpapers_cluster:
        entry = file_entry("wallpapers", wallpapers_cluster, b"", attributes=0x10, data_length=wallpapers_size)
        share_offset = append_directory_entry(share_entries, share_offset, entry, "share")
    help_entries = bytearray(SMALL_DIRECTORY_SIZE)
    help_offset = 0
    for name, cluster, data in help_entries_data:
        entry_set = file_entry(name, cluster, data)
        help_offset = append_directory_entry(help_entries, help_offset, entry_set, "share/help")
        for i in range(0, len(data), CLUSTER_SIZE):
            chunk_cluster = cluster + (i // CLUSTER_SIZE)
            file_data = bytearray(CLUSTER_SIZE)
            file_data[:min(CLUSTER_SIZE, len(data) - i)] = data[i:i + CLUSTER_SIZE]
            image[cluster_offset(chunk_cluster):cluster_offset(chunk_cluster) + CLUSTER_SIZE] = file_data

    example_entries = bytearray(SMALL_DIRECTORY_SIZE)
    example_offset = 0
    for name, cluster, data in example_entries_data:
        entry_set = file_entry(name, cluster, data)
        example_offset = append_directory_entry(example_entries, example_offset, entry_set, "share/examples")
        for i in range(0, len(data), CLUSTER_SIZE):
            chunk_cluster = cluster + (i // CLUSTER_SIZE)
            file_data = bytearray(CLUSTER_SIZE)
            file_data[:min(CLUSTER_SIZE, len(data) - i)] = data[i:i + CLUSTER_SIZE]
            image[cluster_offset(chunk_cluster):cluster_offset(chunk_cluster) + CLUSTER_SIZE] = file_data

    image[cluster_offset(ROOT_DIRECTORY_CLUSTER):cluster_offset(ROOT_DIRECTORY_CLUSTER) + ROOT_DIRECTORY_SIZE] = root
    image[cluster_offset(bin_dir_cluster):cluster_offset(bin_dir_cluster) + BIN_DIRECTORY_SIZE] = bin_entries
    image[cluster_offset(etc_dir_cluster):cluster_offset(etc_dir_cluster) + SMALL_DIRECTORY_SIZE] = etc_entries
    image[cluster_offset(services_dir_cluster):cluster_offset(services_dir_cluster) + SMALL_DIRECTORY_SIZE] = services_entries
    image[cluster_offset(profile_d_dir_cluster):cluster_offset(profile_d_dir_cluster) + SMALL_DIRECTORY_SIZE] = profile_d_entries
    image[cluster_offset(displayd_dir_cluster):cluster_offset(displayd_dir_cluster) + SMALL_DIRECTORY_SIZE] = displayd_entries
    image[cluster_offset(var_dir_cluster):cluster_offset(var_dir_cluster) + SMALL_DIRECTORY_SIZE] = var_entries
    image[cluster_offset(log_dir_cluster):cluster_offset(log_dir_cluster) + SMALL_DIRECTORY_SIZE] = log_entries
    image[cluster_offset(run_dir_cluster):cluster_offset(run_dir_cluster) + SMALL_DIRECTORY_SIZE] = run_entries
    image[cluster_offset(tmp_dir_cluster):cluster_offset(tmp_dir_cluster) + SMALL_DIRECTORY_SIZE] = tmp_entries
    image[cluster_offset(home_dir_cluster):cluster_offset(home_dir_cluster) + SMALL_DIRECTORY_SIZE] = home_entries
    image[cluster_offset(www_dir_cluster):cluster_offset(www_dir_cluster) + SMALL_DIRECTORY_SIZE] = www_entries
    image[cluster_offset(www_assets_dir_cluster):cluster_offset(www_assets_dir_cluster) + SMALL_DIRECTORY_SIZE] = www_assets_entries
    image[cluster_offset(share_dir_cluster):cluster_offset(share_dir_cluster) + SMALL_DIRECTORY_SIZE] = share_entries
    image[cluster_offset(help_dir_cluster):cluster_offset(help_dir_cluster) + SMALL_DIRECTORY_SIZE] = help_entries
    image[cluster_offset(examples_dir_cluster):cluster_offset(examples_dir_cluster) + SMALL_DIRECTORY_SIZE] = example_entries

    if CACHE_IMAGE:
        image.close()
    elif system_store:
        # Publish only a complete regular image. Never open an existing disk
        # device or write through a symlink for a system package build.
        destination = Path(sys.argv[1])
        if destination.is_symlink() or (destination.exists() and not destination.is_file()):
            raise ValueError("expected a regular image output")
        if destination.resolve().is_relative_to(system_store.resolve()):
            raise ValueError("choose an image outside the system store")
        with tempfile.TemporaryDirectory(dir=destination.parent) as work:
            staged = Path(work) / "system.exfat"
            staged.write_bytes(image)
            staged.replace(destination)
    else:
        with open(sys.argv[1], "wb") as output:
            output.write(image)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
