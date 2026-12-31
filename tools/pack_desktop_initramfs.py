"""Pack only the all-zero suffix of the desktop ISO's embedded exFAT disk."""
import argparse
import mmap
from pathlib import Path
import tarfile

PAGE = 4096
DISK = 256 << 20


def octal(value):
    return f'{value:011o}\0'.encode('ascii')


def pack(source, destination):
    # Keep every other ustar record intact. The standalone initramfs and
    # installer still use the original, fully allocated image.
    with tarfile.open(source, 'r:') as archive:
        image = archive.getmember('./srvros.exfat')
        if image.type != tarfile.REGTYPE or image.offset_data != image.offset + 512:
            raise ValueError('Expected a regular ustar desktop image')
    with source.open('rb') as file, mmap.mmap(file.fileno(), 0, access=mmap.ACCESS_READ) as data:
        start = image.offset_data
        end = start + image.size
        if end > len(data):
            raise ValueError('Truncated desktop image')
        cut = end
        if image.size == DISK:
            # End the prefix on an archive page boundary. The last page
            # containing real bytes must never expose the following header.
            while cut > start + PAGE:
                prev = (cut - 1) & -PAGE
                if data[prev:cut].strip(b'\0'):
                    break
                cut = prev
        with destination.open('wb') as out:
            if end - cut < 1 << 20:
                out.write(memoryview(data))
                return
            # Old GNU sparse tar with one prefix and the EOF marker.
            size = cut - start
            header = bytearray(data[image.offset:start])
            header[124:136] = octal(size)
            header[148:156] = b' ' * 8
            header[156] = ord('S')
            header[257:265] = tarfile.GNU_MAGIC
            header[345:] = bytes(512 - 345)
            header[386:434] = octal(0) + octal(size) + octal(DISK) + octal(0)
            header[483:495] = octal(DISK)
            header[148:156] = f'{sum(header):06o}\0 '.encode('ascii')
            out.write(memoryview(data)[:image.offset])
            out.write(header)
            out.write(memoryview(data)[start:cut])
            out.write(memoryview(data)[end:])
            print(f'Desktop ISO omitted {end - cut} zero bytes from srvros.exfat')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('source', type=Path)
    parser.add_argument('destination', type=Path)
    args = parser.parse_args()
    pack(args.source, args.destination)
