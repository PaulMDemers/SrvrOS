"""Disposable FAT16/ext trial fixtures. Operates on regular files only."""
import hashlib
from pathlib import Path
import secrets
import struct
import subprocess
import tempfile

from hardware_boot import usb_four_request

FORMATS = ("fat16", "ext2", "ext3", "ext4")
MIB = 1024*1024
LENGTH = 32*MIB
PREFIX = MIB + 4*LENGTH


def prepare(folder, sectors, name=None):
    """Create a 129 MiB prefix. Keep the rest of the disk outside the layout."""
    if name is None:
        name = b"SR"+secrets.token_hex(3).upper().encode()+b".TXT"
    mbr = bytearray(512)
    mbr[440:444] = secrets.token_bytes(4)
    mbr[510:] = b"\x55\xaa"
    ids = []
    with (folder/"four.img").open("xb") as out:
        for k, kind in enumerate(FORMATS):
            image = folder/(kind+".part")
            with image.open("xb") as f:
                f.truncate(LENGTH)
            if k:
                cmd = ["mke2fs","-q","-F","-t",kind,"-b","4096","-L","SR"+kind.upper()]
            else:
                cmd = ["mkfs.fat","-F","16","-s","2","-n","SRFAT16"]
            subprocess.run([*cmd,image],check=True)
            data = image.read_bytes()
            ids.append(data[1128:1144] if k else data[39:43])
            offset = MIB+k*LENGTH
            struct.pack_into("<B3sB3sII",mbr,446+16*k,0,b"\xfe\xff\xff",0x83 if k else 6,
                             b"\xfe\xff\xff",offset//512,LENGTH//512)
            out.seek(offset)
            out.write(data)
            image.unlink()
        out.seek(0)
        out.write(mbr)
    return usb_four_request(name, sectors, ids)


def verify(path, request, *, written, reference=None):
    """Check geometry, ID, integrity and exact contents without mounting."""
    if not path.is_file() or path.stat().st_size<PREFIX:
        raise ValueError("Expected a complete trial image")
    name = request[:12].decode("ascii")
    with tempfile.TemporaryDirectory() as tmp, path.open("rb") as disk:
        header = disk.read(MIB)
        if reference:
            with reference.open("rb") as src:
                if src.read(MIB)!=header:
                    raise ValueError("Partition table or gap changed")
        ids = []
        for i, kind in enumerate(FORMATS):
            entry = 446+16*i
            if (header[510:512]!=b"\x55\xaa" or header[entry+4]!=(0x83 if i else 6)
                    or struct.unpack_from("<II",header,entry+8)!=(2048+65536*i,65536)):
                raise ValueError("Wrong partition layout")
            part = Path(tmp)/(kind+".img")
            data = disk.read(LENGTH)
            ids.append(data[1128:1144] if i else data[39:43])
            part.write_bytes(data)
            subprocess.run(["e2fsck" if i else "fsck.fat","-fn" if i else "-n",part],check=True)
            if written:
                cmd = ["debugfs","-R","cat /"+name,part] if i else ["mtype","-i",part,"::"+name]
                payload = subprocess.check_output(cmd)
                if payload!=f"SrvrOS USB write check {kind} {name}\n".encode():
                    raise ValueError("Wrong proof on "+kind)
                print("Verified",kind,name,hashlib.sha256(payload).hexdigest())
        if usb_four_request(request[:12],struct.unpack_from("<I",request,16)[0],ids)!=request:
            raise ValueError("Unexpected trial volume identity")
