"""Cross-check the ext4 journal with e2fsprogs on disposable images."""
import struct
import subprocess
from test_ext4 import clean, crc32c, debugfs


def interoperability(driver, folder, image, block, baseline, root, table, inode):
    def attempt(mode, op="unlink", at=0, status=0):
        result = subprocess.run([driver, image, mode, str(at), op, "ext4"], stdout=subprocess.PIPE)
        assert result.returncode == status, (block, mode, op, result.returncode)
        if not status:
            return tuple(map(int, result.stdout.split()))

    # Generate the renamed directory and its real checksum with libext2fs.
    image.write_bytes(baseline)
    debugfs(image, "ln /hello /other", True)
    debugfs(image, "unlink /hello", True)
    directory = image.read_bytes()[root:root+block]
    assert b"other" in directory
    (folder/"directory").write_bytes(directory)
    image.write_bytes(baseline)
    commands = f"journal_open\njournal_write -b {root//block} directory\njournal_close\n"
    subprocess.run(["debugfs", "-w", image.resolve()], input=commands.encode(),
                   cwd=folder, check=True, capture_output=True)
    foreign = image.read_bytes()
    assert attempt("read") == (2, 0, 0)
    assert attempt("replay-ok")[0] == 1
    assert debugfs(image, "cat /other") == b"lower"
    clean(image)
    journal = struct.unpack_from("<I", baseline, table+7*inode+60)[0]*block
    descriptor = journal+block
    for offset in (journal+24, descriptor, descriptor+8, descriptor+12, descriptor+20,
                   journal+2*block+block-1):
        broken = bytearray(foreign)
        broken[offset] ^= 128
        image.write_bytes(broken)
        assert attempt("reject") == (0, 0)
        assert image.read_bytes() == broken
    # Even a valid image may not target the journal or regular file data.
    image.write_bytes(baseline)
    for target in (journal//block, int(debugfs(image, "bmap /data 0"))):
        broken = bytearray(foreign)
        struct.pack_into(">I", broken, descriptor+12, target)
        image.write_bytes(broken)
        assert attempt("reject") == (0, 0)
        assert image.read_bytes() == broken

    # A later committed wide revoke suppresses the older directory image.
    # A nonzero upper word must never be truncated into a valid address.
    revoked = bytearray(foreign)
    seq = struct.unpack_from(">I", foreign, descriptor+8)[0]+1
    revoke = journal+4*block
    struct.pack_into(">I", revoked, journal+40, 3)
    struct.pack_into(">IIIIQ", revoked, revoke, 0xc03b3998, 5, seq, 24, root//block)
    struct.pack_into(">III", revoked, revoke+block, 0xc03b3998, 2, seq)
    image.write_bytes(revoked)
    assert attempt("replay-ok")[0] == 0
    clean(image)
    revoked[revoke+16] = 1
    image.write_bytes(revoked)
    assert attempt("reject") == (0, 0)
    assert image.read_bytes() == revoked
    print(f"ext4 {block} debugfs replay, wide revoke and malformed journal refusal PASS", flush=True)

    for version in (0, 2, 3):
        # Wide descriptors, revokes enabled and optional JBD2 CRC32C.
        data = bytearray(baseline)
        struct.pack_into(">I", data, journal+40, 3 | {0: 0, 2: 8, 3: 16}[version])
        if version:
            data[journal+80] = 4
            struct.pack_into(">I", data, journal+252, crc32c(data[journal:journal+1024]))
        image.write_bytes(data)
        attempt("flush-cut", "replace", 4, 78)
        pending = image.read_bytes()
        assert attempt("replay-ok", "replace")[0] == 1
        clean(image)
        if version:
            damaged = bytearray(pending)
            damaged[journal+2*block+20] ^= 1
            image.write_bytes(damaged)
            assert attempt("reject") == (0, 0)
            assert image.read_bytes() == damaged
        image.write_bytes(pending)
        result = subprocess.run(["e2fsck", "-fy", "-E", "journal_only", image], capture_output=True)
        assert result.returncode in (0, 1), result
        assert debugfs(image, "cat /data") == b"lower"
        clean(image)
    print(f"ext4 {block} wide JBD2 tags and independent checksum replay PASS", flush=True)

    # Preserve immutable and append-only attributes, including valid inode CRCs.
    for flags in ("0x80010", "0x80020"):
        image.write_bytes(baseline)
        debugfs(image, f"set_inode_field /data flags {flags}", True)
        original = image.read_bytes()
        assert attempt("protected") == (0, 0)
        assert image.read_bytes() == original

    image.write_bytes(baseline)
    subprocess.run(["tune2fs", "-o", "journal_data", image], capture_output=True, check=True)
    original = image.read_bytes()
    assert attempt("reject") == (0, 0)
    assert image.read_bytes() == original
    for opts in ("^64bit,^metadata_csum_seed,metadata_csum", "^metadata_csum,^metadata_csum_seed"):
        image.unlink()
        subprocess.run(["mke2fs", "-q", "-F", "-t", "ext4", "-b", str(block), "-O", opts,
                        "-d", folder/"tree", image, "32M"], check=True)
        attempt("exercise")
        clean(image)
        assert debugfs(image, "cat /nested/link") == b"replacement payload"
    print(f"ext4 {block} protected files, full-data refusal and alternative layouts PASS", flush=True)
