"""Read-only Air7,2 inventory and offline comparison of external SPI captures.

This tool cannot access a programmer, write flash or authorize a boot.
Use an independent SHA-256 record when rechecking the recovery copy.
"""
import argparse
from hashlib import sha256
import json
import os
from pathlib import Path
import stat
from struct import unpack_from, iter_unpack

SIZE = 8 << 20
BOARD = "Mac-937CB26E2E02BB01"
MODEL = "MacBookAir7,2"
REGIONS = ("descriptor", "bios", "me", "gbe", "platform")


def inventory():
    sys = Path("/sys")
    dmi = sys/"class/dmi/id"
    mtd = sys/"class/mtd/mtd0"
    nor = sys/"bus/spi/devices/spi0.0/spi-nor"

    def get(path):
        return path.read_text().strip()

    report = dict(model=get(dmi/"product_name"), board=get(dmi/"board_name"),
                  version=get(dmi/"bios_version"), jedec=get(nor/"jedec_id"),
                  kernel_part=get(nor/"partname"), kernel_vendor=get(nor/"manufacturer"),
                  partition=get(mtd/"name"), size=int(get(mtd/"size")),
                  erase=int(get(mtd/"erasesize")), offset=int(get(mtd/"offset")),
                  recovery="external restore unverified")
    if (report["model"], report["board"], report["jedec"], report["offset"],
            report["size"]) != (MODEL, BOARD, "ef4017", 0, SIZE):
        raise ValueError("different platform or flash geometry, inspect manually")
    return report


def capture(path):
    # Do not consume a device, pipe or link in place of a finished capture.
    info = path.lstat()
    if not stat.S_ISREG(info.st_mode) or info.st_size != SIZE:
        raise ValueError(f"{path}: expected a regular 8 MiB file")
    with os.fdopen(os.open(path, os.O_RDONLY | os.O_NOFOLLOW | os.O_NONBLOCK), "rb") as f:
        before = os.fstat(f.fileno())
        data = f.read(SIZE+1)
        after = os.fstat(f.fileno())
        if (not os.path.samestat(info, before) or not stat.S_ISREG(before.st_mode)
                or len(data) != SIZE or before.st_ctime_ns != after.st_ctime_ns):
            raise ValueError(f"{path}: capture changed during read")
    return (before.st_dev, before.st_ino), data


def volume_present(bios):
    # PI firmware volume header: signature at 40, length at 32 and checksum
    # over the entire header. A plausible volume alone cannot prove provenance.
    pos = 40
    while (pos := bios.find(b"_FVH", pos)) >= 0:
        base = pos-40
        pos += 4
        if base % 8 or base+64 > len(bios):
            continue
        length, = unpack_from("<Q", bios, base+32)
        header, = unpack_from("<H", bios, base+48)
        if (64 <= header <= length <= len(bios)-base and header % 2 == 0 and
                bios[base+55] in (1, 2) and
                sum(v for v, in iter_unpack("<H", bios[base:base+header])) % 65536 == 0):
            return True
    return False


def inspect(image):
    if len(image) != SIZE or image[16:20] != bytes.fromhex("5aa5f00f"):
        raise ValueError("expected a full Intel descriptor image")
    # Broadwell IFD v1. Region limits are inclusive in 4 KiB units.
    flmap, = unpack_from("<I", image, 20)
    component = (flmap & 255)*16
    table = ((flmap >> 16) & 255)*16
    if (min(component, table) < 0x20 or table+20 > 4096 or
            not (component+16 <= table or table+20 <= component) or
            flmap & 0x300 or image[component] & 7 != 4):
        raise ValueError("expected a single 8 MiB flash component")
    regions = {}
    for index, name in enumerate(REGIONS):
        raw, = unpack_from("<I", image, table+4*index)
        start, end = (raw & 0xfff)*4096, (((raw >> 16) & 0xfff)+1)*4096
        if end <= start:
            continue
        if end > SIZE or any(start < hi and end > lo for lo, hi in regions.values()):
            raise ValueError(f"invalid or overlapping {name} region")
        regions[name] = (start, end)
    if (regions.get("descriptor") != (0, 4096) or "me" not in regions or
            "bios" not in regions or regions["bios"][1] != SIZE):
        raise ValueError("missing descriptor, ME or top-of-flash BIOS")
    lo, hi = regions["me"]
    if image[lo+16:lo+20] != b"$FPT" or image.find(b"$MN2", lo, hi) == -1:
        raise ValueError("missing ME partition table or manifest")
    bios = image[regions["bios"][0]:]
    if not volume_present(bios) or len(set(bios[-16:])) < 2:
        raise ValueError("missing plausible EFI volume or reset vector")
    markers = [text for text in (MODEL, BOARD) if any(
        text.encode(encoding) in bios for encoding in ("ascii", "utf-16-le"))]
    return dict(sha256=sha256(image).hexdigest(), bytes=SIZE, regions=regions,
                visible_markers=markers, scope="structural checks only, origin and boot unverified")


def compare(paths, digest=None):
    seen = set()
    original = None
    for path in paths:
        key, data = capture(path)
        if key in seen:
            raise ValueError("same file reused, supply independent readings")
        seen.add(key)
        if original is None:
            original = data
        elif data != original:
            raise ValueError(f"{path}: full-chip comparison failed")
    result = inspect(original)
    if digest is not None and result["sha256"] != digest.lower():
        raise ValueError("does not match independently recorded digest")
    return original, result


def archive(paths, target):
    if len(paths) != 3:
        raise ValueError("three independent files required")
    image, result = compare(paths)
    if not result["visible_markers"]:
        raise ValueError("no visible Air7,2 model or board identifier, manual review required")
    # A new directory prevents overwriting a prior recovery set. Do not store
    # recovery material in a checkout or disposable build tree.
    if any((p/".git").exists() for p in target.resolve().parents):
        raise ValueError("choose a private location outside version control")
    target.mkdir(mode=0o700)
    if target.stat().st_mode & 0o077:
        raise ValueError("use a private filesystem with POSIX permissions")
    for name, data in (("original.bin", image),
                       ("inspection.json", (json.dumps(result, indent=2)+"\n").encode())):
        with os.fdopen(os.open(target/name, os.O_WRONLY | os.O_CREAT | os.O_EXCL, 0o600), "wb") as f:
            f.write(data)
            f.flush()
            os.fsync(f.fileno())
        if (target/name).read_bytes() != data:
            raise ValueError("archive readback failed")
    for directory in (target, target.parent):
        fd = os.open(directory, os.O_RDONLY | os.O_DIRECTORY)
        try:
            os.fsync(fd)
        finally:
            os.close(fd)
    return result


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    commands = parser.add_subparsers(dest="command", required=True)
    commands.add_parser("inventory", help="query public Linux sysfs metadata only")
    save = commands.add_parser("archive", help="compare three captures and create a private copy")
    save.add_argument("target", type=Path)
    save.add_argument("reads", type=Path, nargs=3)
    verify = commands.add_parser("compare", help="check an archive and an independent readback")
    verify.add_argument("sha256")
    verify.add_argument("files", type=Path, nargs=2)
    args = parser.parse_args()
    try:
        if args.command == "inventory":
            result = inventory()
        elif args.command == "archive":
            result = archive(args.reads, args.target)
        else:
            _, result = compare(args.files, args.sha256)
    except (OSError, ValueError) as err:
        parser.error(str(err))
    print(json.dumps(result, indent=2))


if __name__ == "__main__":
    main()
