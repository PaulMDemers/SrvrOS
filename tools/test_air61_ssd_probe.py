import hashlib
import struct
import subprocess
import tempfile
import unittest
import uuid
import zlib
from pathlib import Path
from unittest.mock import patch

import air61_ssd_probe as probe
import air62_ssd_probe as air62
import hardware_boot as boot
from mk_usb_image import gpt_entry, gpt_header

RELEASE = "0123456789abcdef"
VOLUME = "6ada85bb"


def fixture(overlap=False):
    mbr = bytearray(probe.SECTOR)
    mbr[450] = 0xee
    struct.pack_into("<II", mbr, 454, 1, probe.SECTORS - 1)
    mbr[510:512] = b"\x55\xaa"
    last = probe.SECTORS - 34
    entries = bytearray(128 * 128)
    entries[:128] = gpt_entry(uuid.UUID(bytes_le=probe.EFI), uuid.UUID(int=1), 2048, 8191, "ESP")
    entries[128:256] = gpt_entry(uuid.UUID(int=3), uuid.UUID(int=2),
                                 8191 if overlap else 8192, last, "Data")
    crc, guid = zlib.crc32(entries), uuid.UUID(int=4)
    primary = gpt_header(1, probe.SECTORS - 1, 34, last, 2, 128, crc, guid)
    backup = gpt_header(probe.SECTORS - 1, 1, 34, last, probe.SECTORS - 33, 128, crc, guid)
    return bytes(mbr) + primary + entries, bytes(entries) + backup, bytes(mbr)


def reset_trace(release, volume, ready=True):
    rows = [probe.probe_profile(release, volume, True, True),
            "air61-ssd-controller: firmware_ghc=0x0000000080000000 firmware_port=1",
            "air61-ssd-reset: result=ready attempts=1 hold_us=1000 wait_us=321" if ready else
            "air61-ssd-reset: result=timeout attempts=1 hold_us=1000 wait_us=2000000"]
    phases = ["firmware", "before-stop", "after-stop", "buffers-programmed", "fis-enabled",
              "reset-asserted", "reset-released", "reset-return"]
    if ready:
        phases.extend(("engine-started", "identify-return"))
    phases.append("retire-return")
    for index, phase in enumerate(phases):
        registers = dict.fromkeys("ghc cmd tfd sig ssts sctl serr is ci sact clb fb".split(), 0)
        registers.update(ghc=1 << 31, tfd=0x50 if ready and index >= 7 else 0x80,
                         sig=0x101, ssts=0x133, sctl=0x301 if phase == "reset-asserted" else 0x300,
                         fb=0x2000 if index >= 3 else 0x1000)
        values = " ".join(f"{key}=0x{value:016x}" for key, value in registers.items())
        d2h = 0x00504034 if ready and index >= 7 else 0
        rows.append(f"air61-ssd-port: phase={phase} port=0 us={index} {values} fis_valid={int(index >= 3)} "
                    f"pio=0x0000000000000000 d2h=0x{d2h:016x} sdb=0x0000000000000000")
    return rows


class Probe(unittest.TestCase):
    def test_air62_repeat_receipts(self):
        base = f"ram-usb-v14-air62-ssd-{VOLUME}"
        self.assertEqual(boot.air62_ssd_version(14, VOLUME), base)
        releases = set()
        for run in (None, 2, 3, 99):
            version = boot.air62_ssd_version(14, VOLUME, run)
            self.assertEqual(boot.AIR62_SSD_RE.fullmatch(version)[1], VOLUME)
            release = boot.release_id({}, version)
            self.assertNotIn(release, releases)
            releases.add(release)
            self.assertEqual(boot.limine_config(release, version), boot.limine_config(release, base))
        for bad in (0, 1, 100, "2", True, -1):
            with self.assertRaises(ValueError):
                boot.air62_ssd_version(14, VOLUME, bad)
        for rev in (1, 12, 13):
            with self.assertRaises(ValueError):
                boot.air62_ssd_version(rev, VOLUME, 2)
            self.assertIsNone(boot.AIR62_SSD_RE.fullmatch(f"ram-usb-v{rev}-air62-ssd-run-2-{VOLUME}"))
        with self.assertRaises(ValueError):
            boot.air62_ssd_version(14, "run-2-" + VOLUME)
        with self.assertRaises(ValueError):
            boot.stage(air62_ssd_probe_volume=VOLUME, air62_ssd_run=2)


    def test_air62_home(self):
        for revision, mode in ((19, "trial"), (20, "daily"), (21, "scanout"), (22, "backing"), (23, "ggtt"), (24, "map"), (25, "flip"), (26, "motion"), (27, "present"), (28, "wifi"), (29, "saved")):
            version = boot.air62_ssd_version(revision, VOLUME)
            cfg = boot.limine_config(RELEASE, version)
            self.assertIn(f"srvros.storage=ram srvros.desktop=session srvros.ssd=read-only "
                          f"srvros.workspace-volume={VOLUME} srvros.desktop-release={RELEASE} "
                          f"srvros.ssd-health=read srvros.air62-home={mode}\n", cfg)
        for bad in (dict(air62_home_trial=True),
                    dict(air62_scanout=True), dict(air62_backing=True), dict(air62_ggtt=True), dict(air62_map=True),
                    dict(air62_saved=True), dict(air62_saved=True, air62_desktop_volume=VOLUME, air62_wifi=True),
                    dict(air62_wifi=True), dict(air62_wifi=True, air62_desktop_volume=VOLUME, air62_motion=True),
                    dict(air62_wifi=True, air62_desktop_volume=VOLUME, air62_ssd_first=True),
                    dict(air62_present=True), dict(air62_present=True, air62_motion=True, air62_desktop_volume=VOLUME),
                    dict(air62_motion=True), dict(air62_motion=True, air62_flip=True, air62_desktop_volume=VOLUME),
                    dict(air62_flip=True), dict(air62_flip=True, air62_map=True, air62_desktop_volume=VOLUME),
                    dict(air62_ggtt=True, air62_map=True, air62_desktop_volume=VOLUME),
                    dict(air62_ggtt=True, air62_backing=True, air62_desktop_volume=VOLUME),
                    dict(air62_scanout=True, air62_backing=True, air62_desktop_volume=VOLUME),
                    dict(air62_scanout=True, air62_desktop_volume=VOLUME, air62_ssd_first=True),
                    dict(air62_ssd_first=True),
                    dict(air62_home_volume=VOLUME, air62_ssd_first=True),
                    dict(air62_desktop_volume=VOLUME, air62_home_trial=True),
                    dict(air62_home_volume=VOLUME, air62_desktop_volume=VOLUME),
                    dict(air62_home_volume=VOLUME, air62_ssd_auto=True)):
            with self.assertRaises(ValueError):
                boot.stage(**bad)

    def test_air62_desktop_profile_selection(self):
        for revision, options in (
                (29, dict(air62_desktop_volume=VOLUME, air62_saved=True)),
                (28, dict(air62_desktop_volume=VOLUME, air62_wifi=True)),
                (27, dict(air62_desktop_volume=VOLUME)),
                (27, dict(air62_desktop_volume=VOLUME, air62_present=True)),
                (26, dict(air62_desktop_volume=VOLUME, air62_motion=True)),
                (25, dict(air62_desktop_volume=VOLUME, air62_flip=True)),
                (24, dict(air62_desktop_volume=VOLUME, air62_map=True)),
                (23, dict(air62_desktop_volume=VOLUME, air62_ggtt=True)),
                (22, dict(air62_desktop_volume=VOLUME, air62_backing=True)),
                (21, dict(air62_desktop_volume=VOLUME, air62_scanout=True)),
                (20, dict(air62_home_volume=VOLUME)),
                (19, dict(air62_home_volume=VOLUME, air62_home_trial=True)),
                (18, dict(air62_desktop_volume=VOLUME, air62_ssd_first=True))):
            # Stop before staging files on the host.
            with self.subTest(options=options), patch.object(
                    boot, "air62_ssd_version", side_effect=StopIteration) as select:
                with self.assertRaises(StopIteration):
                    boot.stage(**options)
                select.assert_called_once_with(revision, VOLUME, None)

    def test_air62_standard_desktop(self):
        cfg = boot.limine_config(RELEASE, boot.air62_ssd_version(17, VOLUME))
        cmd = next(line.split("cmdline: ")[1] for line in cfg.splitlines() if "cmdline: " in line)
        self.assertEqual(cmd, f"srvros.storage=ram srvros.desktop=session srvros.ssd=read-only "
                              f"srvros.workspace-volume={VOLUME} srvros.desktop-release={RELEASE}")
        health = boot.limine_config(RELEASE, boot.air62_ssd_version(18, VOLUME))
        self.assertEqual(health, cfg.replace(cmd, cmd+" srvros.ssd-health=read"))
        for options in (dict(air62_ssd_auto=True), dict(air62_ssd_probe_volume=VOLUME),
                        dict(air62_ssd_run=2), dict(air62_ssd_session=True), dict(air62_ssd_partition_read=True)):
            with self.assertRaises(ValueError):
                boot.stage(air62_desktop_volume=VOLUME, **options)
        with self.assertRaises(ValueError):
            boot.air62_ssd_version(17, VOLUME, 2)

    def test_air62_session_requires_desktop(self):
        for rev, token in ((15, "desktop"), (16, "files")):
            cfg = boot.limine_config(RELEASE, boot.air62_ssd_version(rev, VOLUME))
            self.assertIn(f"srvros.storage=ram srvros.desktop=session srvros.ssd=read-only "
                          f"srvros.workspace-volume={VOLUME} srvros.ssd-release={RELEASE} srvros.ssd-browse={token}", cfg)
            self.assertNotIn("srvros.capture=", cfg)
            self.assertNotIn("ram-writable", cfg)
        with self.assertRaises(ValueError):
            boot.stage(air62_ssd_session=True, air62_ssd_probe_volume=VOLUME, air62_ssd_auto=True)
        with self.assertRaises(ValueError):
            boot.air62_ssd_version(15, VOLUME, 2)
        self.assertEqual(boot.limine_config(RELEASE, boot.air62_ssd_version(16, VOLUME, 2)), cfg)

    def test_air62_raw_and_partition_profiles(self):
        mbr = fixture()[2]
        last = probe.SECTORS - 34
        entries = bytearray(128 * 128)
        entries[:128] = gpt_entry(uuid.UUID(bytes_le=probe.EFI), uuid.UUID(int=1), 4096, 618495, "ESP")
        entries[128:256] = gpt_entry(uuid.UUID("0fc63daf-8483-4772-8e79-3d69d8477de4"),
                                     uuid.UUID(int=2), 618496, 236978109, "Linux")
        crc, guid = zlib.crc32(entries), uuid.UUID(int=4)
        primary = mbr + gpt_header(1, probe.SECTORS - 1, 34, last, 2, 128, crc, guid) + entries
        backup = entries + gpt_header(probe.SECTORS - 1, 1, 34, last, probe.SECTORS - 33, 128, crc, guid)
        with self.assertRaises(ValueError):
            probe.verify_gpt(primary, backup)
        with self.assertRaises(ValueError):
            probe._gpt_layout(*fixture()[:2], air62=True)
        with patch.object(probe.os, "pread", side_effect=[primary, backup, mbr]) as read:
            baseline, _ = probe._read_samples(7, air62=True)
            read.assert_called_with(7, 512, 4096 * 512)
        cfg = boot.limine_config(RELEASE, f"ram-usb-v1-air62-ssd-{VOLUME}")
        cmdline = next(s.split("cmdline: ")[1] for s in cfg.splitlines() if "cmdline: " in s)
        self.assertEqual(cmdline, "srvros.storage=ram srvros.capture=air62-ssd-read-only "
                         f"srvros.workspace-volume={VOLUME} srvros.ssd-release={RELEASE}")
        rows = ["air62-ssd: profile " + cmdline, probe.IDENTITY.replace("air61", "air62")]
        rows.extend("air62-ssd-sample: lba={lba} sectors={sectors} sha256={sha256}".format(**s)
                    for s in baseline["samples"])
        rows.extend(row.replace("air61", "air62") for row in reset_trace(RELEASE, VOLUME)[1:])
        rows.append(probe.PASS.replace("air61", "air62"))
        text = "\n".join(rows)
        self.assertEqual(air62.compare_receipt(text, RELEASE, VOLUME, baseline)["status"], "PASS")
        ready = "\n".join(row.replace("tfd=0x0000000000000080", "tfd=0x0000000000000050")
                          for row in rows if "reset" not in row)
        self.assertEqual(air62.compare_receipt(ready, RELEASE, VOLUME, baseline)["status"], "PASS")
        for bad in (text.replace("4096", "2048"), text.replace(RELEASE, "f" * 16),
                    text.replace("ata_writes=0", "ata_writes=1"), text.replace("retire-return", "lost"),
                    text.replace("sha256=", "sha256=a"), text.replace("air62", "air61"), text + "\n" + rows[-1]):
            with self.assertRaises(ValueError):
                air62.compare_receipt(bad, RELEASE, VOLUME, baseline)
        with self.assertRaises(ValueError):
            boot.stage(air62_ssd_probe_volume=VOLUME, air61_ssd_probe_volume=VOLUME)

        cfg2 = boot.limine_config(RELEASE, f"ram-usb-v2-air62-ssd-{VOLUME}")
        self.assertEqual(cfg2, cfg.replace(cmdline, cmdline + " srvros.ssd-partition-read=1"))
        with self.assertRaises(ValueError):
            boot.stage(air62_ssd_partition_read=True)
        with patch.object(probe.os, "pread", side_effect=[
                primary, backup, mbr, mbr + bytes(3584), bytes(8192), b"a" * 4096]) as read:
            ref, _ = probe._read_samples(7, air62=True, partition=True)
            self.assertEqual([c.args[1:] for c in read.call_args_list[-3:]],
                             [(4096, 4096 * 512), (8192, 4128 * 512), (4096, 618488 * 512)])
        proof = [rows[0] + " srvros.ssd-partition-read=1", *rows[1:5]]
        proof.extend("air62-ssd-gpt: lba={lba} sectors={sectors} efi={efi} read_only=yes".format(**p)
                     for p in ref["partition_layout"])
        proof.extend("air62-ssd-partition: offset={offset} sectors={sectors} commands={commands} sha256={sha256}".format(**s)
                     for s in ref["partition_samples"])
        proof.extend(rows[5:])
        good = "\n".join(proof)
        result = air62.compare_receipt(good, RELEASE, VOLUME, ref, partition=True)
        self.assertEqual(result["partition_read_commands"], 4)
        for bad in (text, good.replace("commands=2", "commands=1"), good.replace("offset=614392", "offset=614393"),
                    good.replace("read_only=yes", "read_only=no"), good.replace("lba=618496", "lba=618497"),
                    good.replace(proof[7], ""), good.replace(proof[8], proof[9]),
                    good.replace(ref["partition_samples"][2]["sha256"], "0" * 64)):
            with self.assertRaises(ValueError):
                air62.compare_receipt(bad, RELEASE, VOLUME, ref, partition=True)
        with self.assertRaises(ValueError):
            air62.compare_receipt(good, RELEASE, VOLUME, baseline, partition=True)
        with self.assertRaises(ValueError):
            air62.compare_receipt(good, RELEASE, VOLUME, ref)

        cfg3 = boot.limine_config(RELEASE, f"ram-usb-v3-air62-ssd-{VOLUME}")
        self.assertEqual(cfg3, cfg2.replace("partition-read=1", "partition-read=1 srvros.ssd-efi-fat32=1"))
        with self.assertRaises(ValueError):
            boot.stage(air62_ssd_probe_volume=VOLUME, air62_ssd_efi_fat32=True)
        with tempfile.TemporaryDirectory() as folder:
            for name in air62.EFI_NAMES:
                (Path(folder) / name).write_bytes(name.encode())
            ref["efi_files"] = air62.efi_reference(Path(folder))
            (Path(folder) / "extra").touch()
            with self.assertRaises(ValueError):
                air62.efi_reference(Path(folder))
        fat = [proof[0] + " srvros.ssd-efi-fat32=1", *proof[1:10],
               "air62-ssd-mount: type=fat32 read_only=yes", "air62-ssd-dir: path=/EFI/ubuntu files=5"]
        fat.extend(f"air62-ssd-file: name={n} bytes={len(n)} sha256={hashlib.sha256(n.encode()).hexdigest()}"
                   for n in air62.EFI_NAMES)
        fat.extend(["air62-ssd-unmount: released=yes", *proof[10:]])
        receipt = "\n".join(fat)
        self.assertTrue(air62.compare_receipt(receipt, RELEASE, VOLUME, ref, partition=True,
                                              fat=True)["fat32_unmounted"])
        for bad in (good, receipt.replace("released=yes", "released=no"), receipt.replace("files=5", "files=4"),
                    receipt.replace("grub.cfg", "grub.CFG"), receipt.replace(fat[12], fat[12] + "0"),
                    receipt.replace(fat[12], fat[13]), receipt.replace("read_only=yes", "read_only=no")):
            with self.assertRaises(ValueError):
                air62.compare_receipt(bad, RELEASE, VOLUME, ref, partition=True, fat=True)

        cfg4 = boot.limine_config(RELEASE, f"ram-usb-v4-air62-ssd-{VOLUME}")
        self.assertEqual(cfg4, cfg2.replace("partition-read=1", "partition-read=1 srvros.ssd-ext4-super=1"))
        for partition, fat32 in ((False, False), (True, True)):
            with self.assertRaises(ValueError):
                boot.stage(air62_ssd_probe_volume=VOLUME, air62_ssd_partition_read=partition,
                           air62_ssd_efi_fat32=fat32, air62_ssd_ext4_super=True)
        identity = "a" * 64
        ref["ext4"] = dict(air62.EXT4, identity=identity)
        ext = [proof[0] + " srvros.ssd-ext4-super=1", *proof[1:10],
               f"air62-ssd-ext4: identity={identity} blocks=29544951 block_size=4096 inodes=7389184 inode_size=256",
               "air62-ssd-groups: blocks_per_group=32768 inodes_per_group=8192 descriptor=64 journal=8 orphan_file=12",
               "air62-ssd-features: compat=4156 incompat=8898 ro_compat=1131 state=1 last_orphan=0",
               "air62-ssd-ext4: superblock=compatible crc32c=valid mounted=no replay=no",
               "air62-ssd-super: lba=618498 sectors=2 commands=1", *proof[10:]]
        text = "\n".join(ext)
        self.assertTrue(air62.compare_receipt(text, RELEASE, VOLUME, ref, partition=True,
                                              ext4=True)["superblock_compatible"])
        for bad in (good, receipt, text.replace(identity, "b"*64), text.replace("8898", "8902"),
                    text.replace("mounted=no", "mounted=yes"), text.replace("replay=no", "replay=yes"),
                    text.replace("crc32c=valid", "crc32c=invalid"), text.replace("618498", "618499"),
                    text.replace(ext[14], ""), text.replace(ext[13], ext[12])):
            with self.assertRaises(ValueError):
                air62.compare_receipt(bad, RELEASE, VOLUME, ref, partition=True, ext4=True)

        cfg5 = boot.limine_config(RELEASE, f"ram-usb-v5-air62-ssd-{VOLUME}")
        self.assertEqual(cfg5, cfg4.replace("ext4-super=1", "ext4-super=1 srvros.ssd-ext4-walk=1"))
        with self.assertRaises(ValueError):
            boot.stage(air62_ssd_probe_volume=VOLUME, air62_ssd_partition_read=True, air62_ssd_ext4_walk=True)
        dirs = [dict(inode=ino, mode=16877, size=4096, block=b, links=2, entries=0, sha256="d"*64)
                for ino, b in zip(air62.WALK_INODES, air62.WALK_BLOCKS)]
        ref["directories"] = dirs
        walk = [ext[0] + " srvros.ssd-ext4-walk=1", *ext[1:14], "air62-ssd-descriptors: groups=902 validated=yes"]
        for i, item in enumerate(dirs):
            walk.append(("air62-ssd-directory: depth={depth} inode={inode} mode={mode} links={links} "
                         "size={size} block={block} entries={entries} sha256={sha256}").format(depth=i, **item))
        walk.extend(["air62-ssd-walk: released=yes mounted=no replay=no",
                     "air62-ssd-walk-io: super=1 metadata=1234", *ext[15:]])
        report = "\n".join(walk)
        def check_walk(report):
            return air62.compare_receipt(report, RELEASE, VOLUME, ref, partition=True, ext4=True, walk=True)
        self.assertEqual(check_walk(report)["metadata_commands"], 1234)
        for bad in (text, report.replace("groups=902", "groups=901"), report.replace("released=yes", "released=no"),
                    report.replace("depth=2", "depth=3"), report.replace("metadata=1234", "metadata=3001"),
                    report.replace("d"*64, "e"*64), report.replace("inode=2 ", "inode=3 ")):
            with self.assertRaises(ValueError):
                check_walk(bad)

        cfg6 = boot.limine_config(RELEASE, f"ram-usb-v6-air62-ssd-{VOLUME}")
        self.assertEqual(cfg6, cfg5.replace("ext4-walk=1", "ext4-walk=1 srvros.ssd-ext4-files=1"))
        with self.assertRaises(ValueError):
            boot.stage(air62_ssd_probe_volume=VOLUME, air62_ssd_partition_read=True,
                       air62_ssd_ext4_super=True, air62_ssd_ext4_files=True)
        proof = [walk[0]+" srvros.ssd-ext4-files=1", *walk[1:15]]
        for i, item in enumerate(dirs):
            item.update(inode=air62.FILE_INODES[i], block=air62.FILE_BLOCKS[i], size=air62.FILE_SIZES[i])
            proof.append(("air62-ssd-directory: depth={depth} inode={inode} mode={mode} links={links} "
                          "size={size} block={block} entries={entries} sha256={sha256}").format(depth=i, **item))
        ref["regular_files"] = air62.FILES
        for item in air62.FILES:
            proof.append(("air62-ssd-regular: name={name} inode={inode} bytes={size} first={first} "
                          "blocks={blocks} sha256={sha256}").format(**item))
        proof.extend(["air62-ssd-files: verified=3 released=yes mounted=no replay=no",
                      "air62-ssd-file-io: commands=16 completed=3", *walk[20:]])
        def check_files(text):
            return air62.compare_receipt(text, RELEASE, VOLUME, ref, partition=True,
                                         ext4=True, walk=True, regular=True)
        text = "\n".join(proof)
        self.assertEqual(check_files(text)["file_commands"], 16)
        for bad in (report, text.replace("name=BSD", "name=bsd"), text.replace("completed=3", "completed=2"),
                    text.replace(air62.FILES[1]["sha256"], "a"*64), text.replace("bytes=1499", "bytes=1500"),
                    text.replace("first=16842080", "first=16842081"), text.replace("commands=16", "commands=96"),
                    text.replace("metadata=1234", "metadata=2999"), text.replace(proof[20], "")):
            with self.assertRaises(ValueError):
                check_files(bad)

        cfg7 = boot.limine_config(RELEASE, f"ram-usb-v7-air62-ssd-{VOLUME}")
        self.assertEqual(cfg7, cfg6.replace("ext4-files=1", "ext4-files=1 srvros.ssd-ext4-ranges=1"))
        with self.assertRaises(ValueError):
            boot.stage(air62_ssd_probe_volume=VOLUME, air62_ssd_ext4_ranges=True)
        trial = [proof[0]+" srvros.ssd-ext4-ranges=1", *proof[1:15]]
        for i, item in enumerate(dirs):
            item.update(inode=air62.RANGE_INODES[i], block=air62.RANGE_BLOCKS[i], size=4096)
            if i == 2:
                trial.append(("air62-ssd-parent: depth=2 inode={inode} mode={mode} size={size} "
                              "block={block}").format(**item))
            else:
                trial.append(("air62-ssd-directory: depth={i} inode={inode} mode={mode} links={links} "
                              "size={size} block={block} entries={entries} sha256={sha256}").format(i=i, **item))
        ref["regular_files"] = air62.RANGE_FILES
        for item, counts in zip(air62.RANGE_FILES, [(2, 1025, 0), (2, 225, 0), (3, 7, 2042)]):
            trial.append("air62-ssd-map: runs=%d mapped=%d holes=%d" % counts)
            trial.append(("air62-ssd-regular: name={name} inode={inode} bytes={size} first={first} "
                          "blocks={blocks} sha256={sha256}").format(**item))
        trial.extend([proof[22], "air62-ssd-file-io: commands=1257 completed=3", *walk[20:]])
        def check_ranges(text):
            return air62.compare_receipt(text, RELEASE, VOLUME, ref, partition=True,
                                         ext4=True, walk=True, regular=True, ranges=True)
        text = "\n".join(trial)
        self.assertEqual(check_ranges(text)["file_commands"], 1257)
        for bad in (text.replace("holes=2042", "holes=0"), text.replace("runs=2", "runs=1"),
                    text.replace("commands=1257", "commands=1256"), text.replace("metadata=1234", "metadata=1750"),
                    text.replace("ext4-ranges=1", "ext4-ranges=0"), text.replace(trial[17], ""),
                    text.replace(air62.RANGE_FILES[-1]["sha256"], "0"*64)):
            with self.assertRaises(ValueError):
                check_ranges(bad)

        cfg8 = boot.limine_config(RELEASE, f"ram-usb-v8-air62-ssd-{VOLUME}")
        cfg9 = boot.limine_config(RELEASE, f"ram-usb-v9-air62-ssd-{VOLUME}")
        profile = ext[0].split(" srvros.ssd-partition-read=")[0] + " srvros.ssd-browse=1"
        self.assertIn(profile.split("profile ")[1], cfg9)
        self.assertNotIn("ram-writable", cfg9)
        self.assertEqual(cfg8, cfg9.replace("ssd-browse=1", "ssd-browse=1 srvros.ram-writable=on"))
        with self.assertRaises(ValueError):
            boot.stage(air62_ssd_probe_volume=VOLUME, air62_ssd_browse=True, air62_ssd_partition_read=True)
        ref["licenses"] = air62.FILES
        trial = [profile, *ext[1:14], "air62-ssd-walk-io: super=1 metadata=405"]
        for directory, targets in [(air62.FILE_PATHS[-1], air62.FILES), (air62.RANGE_PATHS[-1], air62.RANGE_FILES)]:
            for f in targets:
                trial.append(f"air62-ssd-vfs: path=/ssd{directory}/{f['name']} bytes={f['size']} sha256={f['sha256']}")
        trial.extend(["air62-ssd-mounted: path=/ssd type=ext4 files=6 writable=no replay=no",
                      *ext[15:-1], "air62-ssd-session: console_bytes=1499 desktop_bytes=1499 desktop_exit=yes commands=1300",
                      ext[-1]])
        def check_browse(text):
            return air62.compare_receipt(text, RELEASE, VOLUME, ref, partition=True, ext4=True, browse=True)
        text = "\n".join(trial)
        self.assertEqual(check_browse(text)["desktop_bytes"], 1499)
        self.assertFalse(check_browse(text)["idle_notification"])
        final = next(line for line in trial if "phase=retire-return" in line)
        idle = final.replace("ssts=0x0000000000000133", "ssts=0x0000000000000630").replace(
            "serr=0x0000000000000000", "serr=0x0000000000050000")
        self.assertTrue(check_browse(text.replace(final, idle))["idle_notification"])
        prcs = idle.replace("is=0x0000000000000000", "is=0x0000000000400000")
        observed = text.replace(final, prcs)
        self.assertTrue(check_browse(observed)["idle_notification"])
        cfg10 = boot.limine_config(RELEASE, f"ram-usb-v10-air62-ssd-{VOLUME}")
        self.assertEqual(cfg10, cfg9.replace("ssd-browse=1", "ssd-browse=auto"))
        with self.assertRaises(ValueError):
            boot.stage(air62_ssd_probe_volume=VOLUME, air62_ssd_auto=True, air62_ssd_browse=True)
        row = "air62-ssd-auto: listed=6 desktop_us=67000000\n"
        auto = observed.replace("ssd-browse=1", "ssd-browse=auto").replace("air62-ssd-session:", row + "air62-ssd-session:")
        def check_auto(text):
            return air62.compare_receipt(text, RELEASE, VOLUME, ref, partition=True, ext4=True, browse=True, automatic=True)
        self.assertEqual(check_auto(auto)["desktop_us"], 67000000)
        for version, token in ((11, "general"), (12, "explore")):
            self.assertEqual(boot.limine_config(RELEASE, f"ram-usb-v{version}-air62-ssd-{VOLUME}"),
                             cfg9.replace("ssd-browse=1", "ssd-browse=" + token))
        with self.assertRaises(ValueError):
            boot.stage(air62_ssd_probe_volume=VOLUME, air62_ssd_general=True)
        samples = [dict(path=p, size=n, sha256="e"*64) for p, n in zip(air62.DEMAND_PATHS, (10, 468, 6111))]
        def check_general(receipt):
            return air62.compare_receipt(receipt, RELEASE, VOLUME, dict(ref, demand=samples),
                                         partition=True, ext4=True, browse=True, automatic=True, general=True)
        marker = "air62-ssd-mounted: path=/ssd type=ext4 files=6 writable=no replay=no"
        new = ["air62-ssd-demand: path=/ssd{path} bytes={size} sha256={sha256}".format(**s) for s in samples]
        general = auto.replace(marker, "\n".join([marker, *new, "air62-ssd-general: public=yes writable=no links=no replay=no"]))
        general = general.replace("browse=auto", "browse=explore").replace("listed=6", "listed=18").replace(
            "console_bytes=1499", "console_bytes=468").replace("desktop_bytes=1499", "desktop_bytes=6111")
        self.assertEqual(check_general(general)["listed"], 18)
        for version, token in ((13, "desktop"), (14, "files")):
            self.assertEqual(boot.limine_config(RELEASE, f"ram-usb-v{version}-air62-ssd-{VOLUME}"),
                             cfg9.replace("ssd-browse=1", "ssd-browse=" + token))
        links = [dict(path=p, size=n, sha256="b"*64) for p, _, n in air62.DESKTOP_LINKS]
        def check_desktop(receipt, timing=False, snapshot=False, completion=False, baseline=False, session=False, standard=False):
            return air62.compare_receipt(receipt, RELEASE, VOLUME, dict(ref, demand=samples, links=links, doc_entries=1761),
                                         partition=True, ext4=True, browse=True, automatic=not standard, general=True, desktop_trial=True,
                                         require_readiness=timing, require_snapshot=snapshot, require_completion=completion,
                                         require_baseline=baseline, session=session, standard=standard)
        names = ["air62-ssd-demand: path=/ssd{path} bytes={size} sha256={sha256}".format(**f) for f in links]
        desktop = general.replace("air62-ssd-general:", "\n".join([*names,"air62-ssd-general:"])).replace(
            "links=no", "links=confined").replace("browse=explore", "browse=files").replace(
            "console_bytes=468", "console_bytes=410").replace("desktop_bytes=6111", "desktop_bytes=7652").replace(
            "air62-ssd-session:", "air62-ssd-desktop: doc_entries=1761\nair62-ssd-session:")
        self.assertEqual(check_desktop(desktop)["doc_entries"], 1761)
        timing = ("air62-ssd-ready: result=ready elapsed_us=499999 polls=3 before_tfd=128 "
                  "before_ssts=307 stopped_tfd=80 stopped_ssts=1584")
        timed = desktop.replace("air62-ssd-auto:", timing + "\nair62-ssd-auto:")
        self.assertEqual(check_desktop(timed, True)["readiness"]["elapsed_us"], 499999)
        def sample(phase, poll, decision, tfd, link):
            regs = dict.fromkeys("cmd tfd sig ssts sctl serr is ci sact clb fb ie sntf fbs".split(), 0)
            regs.update(cmd=0xc011 if poll == 1 else 0x4010, tfd=tfd, ssts=link, sig=0x101, serr=0x50000)
            extra = dict.fromkeys("pio d2h sdb cap ghc global_is pi vs ccc_ctl ccc_pts em_loc em_ctl cap2 bohc".split(), 0)
            def fmt(values):
                return " ".join(f"{key}=0x{value:016x}" for key, value in values.items())
            return (f"air62-ssd-snapshot: phase={phase} poll={poll} decision={decision} us={poll} port=0 "
                    f"{fmt(regs)} fis_valid=1 {fmt(extra)}")
        first = sample("before-st", 1, "wait", 128, 307)
        second = sample("after-st", 3, "ready", 80, 1584)
        gate = "air62-ssd-gate: reason=ready"
        captured = timed.replace(timing, "\n".join((first, second, gate, timing)))
        self.assertEqual(check_desktop(captured, snapshot=True)["readiness"]["samples"][0]["tfd"], 128)
        failed = captured.replace(gate, "air62-ssd-gate: reason=interrupt-status").replace(
            "decision=wait", "decision=interrupt-status").replace(second, "")
        recovery = ("air62-ssd-recovery: result=response hold_us=1003 wait_us=4200 polls=222 "
                    "asserted_tfd=0x000000000000007f asserted_ssts=0x0000000000000100 "
                    "tfd=0x0000000000000150 ssts=0x0000000000000133 serr=0x0000000004050002 "
                    "is=0x0000000000400040 d2h=0x0000000001500034")
        deadline = captured.replace(gate, "air62-ssd-gate: reason=deadline\n" + recovery)
        self.assertEqual(air62.shutdown_samples(deadline)["recovery"]["result"], "response")
        with self.assertRaisesRegex(ValueError, "deadline"):
            check_desktop(deadline, snapshot=True)
        for bad in (deadline.replace("hold_us=1003", "hold_us=999"),
                    deadline.replace("0001500034", "0000504034"),
                    deadline.replace("wait_us=4200", "wait_us=500000"),
                    deadline.replace("0000400040", "0040400040"),
                    deadline + "\n" + recovery, captured + "\n" + recovery):
            with self.assertRaises(ValueError):
                air62.shutdown_samples(bad)
        self.assertEqual(air62.shutdown_samples(failed)["reason"], "interrupt-status")
        with self.assertRaisesRegex(ValueError, "interrupt-status"):
            check_desktop(failed, snapshot=True)
        for bad in (timed, captured.replace(first, ""), captured.replace(first, second),
                    captured.replace("cap2=", "cap="), captured.replace("decision=wait", "decision=ready"),
                    captured.replace(first, first.replace("ci=0x0000000000000000", "ci=0x0000000000000001")),
                    captured.replace("poll=3", "poll=2"), captured.replace("before_tfd=128", "before_tfd=80")):
            with self.assertRaises(ValueError):
                check_desktop(bad, snapshot=True)
        def field(name, value):
            return f"{name}=0x{value:016x}"

        def from_read(row):
            for name, value in (("clb", 4096), ("fb", 8192), ("d2h", 0x504034), ("is", 0x400021)):
                row = row.replace(" " + field(name, 0), " " + field(name, value))
            return row.replace("decision=", "decision=read-")

        registers = {"before_is": 0, "is": 0x21, "tfd": 0x50, "serr": 0, "ci": 0, "sact": 0,
                     "d2h": 0x504034, "clb": 4096, "fb": 8192}
        proof = ("air62-ssd-read: complete=1 sequence=1300 command=2100 latest=2100 us=1 lba=618496 "
                 "sectors=8 prdbc=4096 " + " ".join(field(k, v) for k, v in registers.items()))
        correlated = captured.replace(first, proof + "\n" + from_read(first)).replace(
            second, from_read(second)).replace(field("clb", 0), field("clb", 4096))
        checked = check_desktop(correlated, completion=True)["readiness"]
        self.assertEqual(checked["last_read"]["sequence"], 1300)
        self.assertEqual(checked["samples"][0]["is"], 0x400021)
        for old, new in (("sequence=1300", "sequence=1299"), ("latest=2100", "latest=2101"),
                         ("lba=618496", "lba=618497"), ("prdbc=4096", "prdbc=4095"),
                         ("complete=1", "complete=0"), (field("before_is", 0), field("before_is", 1)),
                         (field("serr", 0), field("serr", 1)), (field("is", 33), field("is", 1)),
                         (field("fb", 8192), field("fb", 4096)), (field("d2h", 0x504034), field("d2h", 0))):
            with self.assertRaises(ValueError, msg=old):
                check_desktop(correlated.replace(proof, proof.replace(old, new)), completion=True)
        for bad in (captured, correlated.replace(proof, ""), correlated.replace(proof, proof + "\n" + proof),
                    correlated.replace("read-wait", "wait"), correlated.replace("00400021", "00400023"),
                    correlated.replace("00400000 ", "00400021 ")):
            with self.assertRaises(ValueError):
                check_desktop(bad, completion=True)
        def baseline_trial(phy, errors):
            regs = dict(registers, before_is=phy, serr=errors, prior_is=phy | 0x21, prior_serr=errors,
                        before_serr=errors, before_ssts=0x133, before_tfd=0x50, before_sig=0x101,
                        before_cmd=0x11c017, before_ci=0, before_sact=0, ssts=0x133, sig=0x101)
            regs["is"] = phy | 0x21
            line = proof.split(" before_is=")[0] + " " + " ".join(field(k, v) for k, v in regs.items())
            history = ("air62-ssd-busy: phase=before-st polls=2 busy=1 first_us=1 last_us=1 cleared_us=2 "
                       "transitions=1 end_tfd=0x0000000000000050 end_ssts=0x0000000000000630\n"
                       "air62-ssd-busy: phase=after-st polls=1 busy=0 first_us=0 last_us=0 cleared_us=0 "
                       "transitions=0 end_tfd=0x0000000000000050 end_ssts=0x0000000000000630\n")
            return correlated.replace(proof, line).replace(gate, history + gate)

        sticky = baseline_trial(0x400000, 0x50000)
        volume_row = "air62-ssd-volume: desktop=session path=/ssd mode=ro places=yes"
        session = sticky.replace("srvros.capture=air62-ssd-read-only", "srvros.desktop=session srvros.ssd=read-only")
        session = session.replace("links=confined replay=no", "links=confined replay=no\n" + volume_row)
        self.assertEqual(check_desktop(session, session=True)["status"], "PASS")
        standard = session.replace("ssd-release=", "desktop-release=").replace(" srvros.ssd-browse=files", "")
        standard = "".join(line for line in standard.splitlines(True)
                           if not line.startswith(("air62-ssd-auto:", "air62-ssd-desktop:")))
        visits = "air62-ssd-standard: launches=2 exits=2 desktop_us=95000000"
        standard = standard.replace("air62-ssd-session:", visits + "\nair62-ssd-session:")
        self.assertEqual(check_desktop(standard, standard=True)["exits"], 2)
        rows = standard.splitlines(True)
        smart = ("air62-ssd-smart: snapshot=boot status=ok attributes=1\n"
                 "air62-ssd-attr: id=194 current=95 worst=82 raw=32\n"
                 "air62-ssd-perf: reads=1300 bytes=1331200 total_us=19000 max_us=123 errors=0\n")
        lazy = "".join(line for line in rows if not line.startswith(("air62-ssd-vfs:", "air62-ssd-demand:")))
        lazy = lazy.replace("files=6 writable=no","lazy=yes writable=no").replace(visits,smart+visits)
        lazy = lazy.replace("2100 latest=2100","1781 latest=1781").replace("desktop-release="+RELEASE,
                        "desktop-release="+RELEASE+" srvros.ssd-health=read")
        def verify_lazy(data, home=None):
            return air62.compare_receipt(data, RELEASE, VOLUME, ref, partition=True, ext4=True, browse=True,
                                         general=True, desktop_trial=True, standard=True, health=True, home=home)
        self.assertEqual(verify_lazy(lazy)["smart"]["temperature_c"], 32)
        for mode in ("trial", "daily", "scanout", "backing", "ggtt", "map", "flip", "motion", "present"):
            record = lazy.replace("srvros.ssd-health=read", "srvros.ssd-health=read srvros.air62-home="+mode)
            self.assertEqual(verify_lazy(record, mode)["exits"], 2)
            with self.assertRaises(ValueError):
                verify_lazy(record)
            with self.assertRaises(ValueError):
                verify_lazy(record.replace("ata_writes=0", "ata_writes=1"), mode)
        warning = lazy.replace("status=ok", "status=threshold-exceeded")
        self.assertEqual(verify_lazy(warning)["smart"]["status"], "threshold-exceeded")
        disabled = lazy.replace(smart, "air62-ssd-smart: snapshot=boot status=disabled attributes=0\n" +
                                smart.splitlines(True)[-1]).replace("1781 latest=1781", "1779 latest=1779")
        self.assertEqual(verify_lazy(disabled)["smart"], dict(status="disabled", attributes={}))
        for bad in ("errors=1", "reads=1299", "max_us=19001", "id=256", "status=disabled", "attributes=2"):
            key, _ = bad.split("=")
            value = next(tok for tok in smart.split() if tok.startswith(key+"="))
            with self.assertRaises(ValueError):
                verify_lazy(lazy.replace(value,bad))
        for invalid in (session, standard.replace("exits=2", "exits=1"), standard.replace(visits, ""),
                        standard.replace("desktop-release=", "ssd-release="), standard.replace("result=PASS", "result=CLOSED"),
                        standard.replace("prior_is=", "missing="), standard.replace("ata_writes=0", "ata_writes=1")):
            with self.assertRaises(ValueError):
                check_desktop(invalid, standard=True)
        for invalid in (sticky, session.replace("mode=ro", "mode=rw"), session.replace(volume_row, ""),
                        session.replace("cleared_us=2", "cleared_us=0"), session.replace("prdbc=4096", "prdbc=1")):
            with self.assertRaises(ValueError):
                check_desktop(invalid, session=True)
        with self.assertRaises(ValueError):
            check_desktop(session, baseline=True)
        for valid in (baseline_trial(0, 0), sticky):
            result = check_desktop(valid, baseline=True)["readiness"]
            self.assertEqual(result["busy_history"][0]["cleared_us"], 2)
        for bad in (correlated, baseline_trial(0x400001, 0x50000), baseline_trial(0x400000, 0x50001),
                    baseline_trial(0, 0x50000), baseline_trial(0x400000, 0),
                    sticky.replace(field("prior_is", 0x400021), field("prior_is", 0x404021)),
                    sticky.replace(field("before_serr", 0x50000), field("before_serr", 0)),
                    sticky.replace(field("before_ci", 0), field("before_ci", 1)),
                    sticky.replace(field("before_ssts", 0x133), field("before_ssts", 0x630)),
                    sticky.replace("cleared_us=2", "cleared_us=0"), sticky.replace("busy=1", "busy=2"),
                    sticky.replace("transitions=1", "transitions=0"), sticky.replace("polls=2", "polls=3"),
                    sticky.replace("end_tfd=0x0000000000000050", "end_tfd=0x0000000000000080")):
            with self.assertRaises(ValueError):
                check_desktop(bad, baseline=True)
        # The failed physical retirement must still fail even with a
        # successful readiness record and a purported PASS footer.
        busy = prcs.replace("ssts=0x0000000000000630", "ssts=0x0000000000000133").replace(
            "tfd=0x0000000000000050", "tfd=0x0000000000000080")
        self.assertIn("tfd=0x0000000000000080", busy)
        self.assertIn(prcs, timed)
        for bad in (desktop, timed.replace(prcs, busy), timed.replace(timing, timing + "\n" + timing),
                    timed.replace("result=ready elapsed", "result=failed elapsed"),
                    timed.replace("499999", "500000"), timed.replace("polls=3", "polls=2"),
                    timed.replace("polls=3", "polls=250001"), timed.replace("before_tfd=128", "before_tfd=129"),
                    timed.replace("result=PASS", "result=FAIL")):
            with self.assertRaises(ValueError):
                check_desktop(bad, True)
        for bad in (general, desktop.replace(names[0], ""), desktop.replace("doc_entries=1761","doc_entries=256"),
                    desktop.replace("links=confined", "links=no"), desktop.replace("desktop_bytes=7652", "desktop_bytes=6111")):
            with self.assertRaises(ValueError):
                check_desktop(bad)
        for bad in (auto, general.replace(new[1], ""), general.replace("e"*64, "a"*64),
                    general.replace("listed=18", "listed=6"), general.replace("desktop_bytes=6111", "desktop_bytes=1499"),
                    general.replace("ata_writes=0", "ata_writes=1"), general.replace("links=no", "links=yes")):
            with self.assertRaises(ValueError):
                check_general(bad)
        for bad in (observed, auto.replace(row, ""), auto.replace(row, row * 2), auto.replace("listed=6", "listed=5"),
                    auto.replace("67000000", "59999999"), auto.replace("desktop_bytes=1499", "desktop_bytes=1"),
                    auto.replace("console_bytes=1499", "console_bytes=1"), auto.replace("desktop_exit=yes", "desktop_exit=no")):
            with self.assertRaises(ValueError):
                check_auto(bad)
        with self.assertRaises(ValueError):
            check_browse(auto)
        with self.assertRaises(ValueError):
            check_browse(observed.replace("result=PASS", "result=FAIL"))
        for invalid in (prcs.replace("400000 ", "400001 "), prcs.replace("0630 ", "0133 "),
                        idle.replace("50000 ", "50001 "), idle.replace("0630 ", "0133 "),
                        idle.replace("0050 ", "0051 "), idle.replace("ci=0x0000000000000000", "ci=0x0000000000000001")):
            with self.assertRaises(ValueError):
                check_browse(text.replace(final, invalid))
        for bad in (text.replace(profile, profile + " srvros.ram-writable=on"),
                    text.replace("desktop_bytes=1499", "desktop_bytes=0"), text.replace("desktop_exit=yes", "desktop_exit=no"),
                    text.replace("console_bytes=1499", "console_bytes=0"), text.replace("writable=no", "writable=yes"),
                    text.replace(air62.FILES[0]["sha256"], "0"*64), text.replace("commands=1300", "commands=1")):
            with self.assertRaises(ValueError):
                check_browse(bad)

    def test_browse_rejects_terminal_archive(self):
        import tempfile
        from pathlib import Path
        with tempfile.TemporaryDirectory() as folder:
            image = Path(folder) / "initramfs.tar"
            image.write_bytes(boot.EMPTY_INITRAMFS)
            with self.assertRaises(ValueError):
                boot.verify_air62_browse_archive(image)

    def test_air62_range_inventory(self):
        sections = []
        layout = [(p, 4096, [[0, b, 1]]) for p, b in zip(air62.RANGE_PATHS, air62.RANGE_BLOCKS)]
        for item in air62.RANGE_FILES:
            layout.append((air62.RANGE_PATHS[-1]+"/"+item["name"], item["size"], item["runs"]))
        for path, size, runs in layout:
            blocks = (size+4095)//4096
            sections.append(f"File size of {path} is {size} ({blocks} blocks of 4096 bytes)")
            for i, (start, first, count) in enumerate(runs):
                flags = ("last,eof" if start+count == blocks else "last") if i == len(runs)-1 else ""
                sections.append(f" {i}: {start}.. {start+count-1}: {first}.. {first+count-1}: {count}: {flags}")
        text = "\n".join(sections)
        with patch.object(air62, "check_groups"):
            air62.check_file_layout("groups", text, True)
            for bad in (text.replace("32.. 33", "0.. 1"), text.replace("last", "unwritten,last"),
                        text.replace("29458016", "29457984"), text.rsplit("\n", 1)[0]):
                with self.assertRaises(ValueError):
                    air62.check_file_layout("groups", bad, True)

    def test_air62_extent_inventory(self):
        sections = []
        layout = list(zip(air62.FILE_PATHS, air62.FILE_SIZES, air62.FILE_MAPS))
        for item in air62.FILES:
            layout.append((air62.FILE_PATHS[-1]+"/"+item["name"], item["size"],
                           range(item["first"], item["first"]+item["blocks"])))
        for path, size, blocks in layout:
            sections.append(f"File size of {path} is {size} ({len(blocks)} blocks of 4096 bytes)")
            for i, block in enumerate(blocks):
                flags = "last,eof" if i == len(blocks)-1 else ""
                sections.append(f" {i}: {i}.. {i}: {block}.. {block}: 1: {flags}")
        text = "\n".join(sections)
        with patch.object(air62, "check_groups") as groups:
            air62.check_file_layout("groups", text)
            groups.assert_called_once_with("groups")
            for bad in (text.replace("last,eof", "unwritten,last,eof"), text.replace("1499", "1500"),
                        text.replace("15912959", "15912960"), text.replace("16842111", "16842112"),
                        text.rsplit("\n", 1)[0]):
                with self.assertRaises(ValueError):
                    air62.check_file_layout("groups", bad)

    def test_air62_clean_reference_restores_masks_on_failure(self):
        disk, esp = Path("/dev/test"), Path("/dev/test1")
        mounted = (esp, frozenset(("rw", "dmask=0022", "fmask=0022")))
        with (patch.object(probe, "_efi_mount", return_value=mounted),
              patch.object(probe, "_find_efi", return_value=[]),
              patch.object(probe, "_ubuntu_capture", side_effect=[({}, bytes(512)), OSError("read fault")]),
              patch.object(probe.subprocess, "run") as run):
            with self.assertRaisesRegex(OSError, "read fault"):
                probe.clean_ubuntu_reference(disk, air62=True, partition=True)
            self.assertEqual(run.call_args.args[0], ("mount", "-o", "dmask=0022,fmask=0022", "--", "/boot/efi"))

    def test_direct_read_hashes_only_the_requested_slice(self):
        chunk = bytes(range(256)) * 32

        def preadv(fd, buffers, offset):
            self.assertEqual((fd, offset, len(buffers[0])), (7, 8192, len(chunk)))
            buffers[0][:] = chunk
            return len(chunk)

        with patch.object(probe.os, "preadv", side_effect=preadv, create=True):
            offset, length = 8192 + 7 * 512, 2 * 512
            self.assertEqual(probe._direct_read(7, length, offset), chunk[3584:4608])
        with patch.object(probe.os, "preadv", return_value=511, create=True):
            with self.assertRaisesRegex(ValueError, "Short direct"):
                probe._direct_read(7, 512, 0)

    def test_clean_efi_reference_restores_mount_and_keeps_complete_sector(self):
        disk, partition, target = Path("/dev/test"), Path("/dev/test1"), Path("/boot/efi")
        _, _, clean_sector = fixture()
        mounted_sector = bytearray(clean_sector)
        mounted_sector[65] = 1
        clean = {"samples": ["gpt1", "gpt2", "clean"]}
        mounted = {"samples": ["gpt1", "gpt2", "mounted"]}
        options = frozenset(("rw", "relatime"))
        for mode in ("passed", "read-error", "umount-error", "alias"):
            attached = True
            events = []

            def mounted_efi(actual, mount):
                self.assertEqual((actual, mount), (disk, target))
                self.assertTrue(attached)
                return partition, options

            def find(*args):
                if mode == "alias" and args[0] == "-S" and not attached:
                    return ["/alternate"]
                return ["mounted"] if attached else []

            def run(args, *, check, timeout):
                nonlocal attached
                self.assertTrue(check)
                self.assertEqual((args[1:], timeout), (("--", str(target)), 20))
                events.append(args[0])
                if mode == "umount-error":
                    raise subprocess.CalledProcessError(1, args)
                attached = args[0] == "mount"

            def capture(actual, *, direct, partition=False):
                self.assertEqual(actual, disk)
                self.assertTrue(direct)
                self.assertEqual(partition, not attached)
                events.append("mounted-read" if attached else "clean-read")
                if attached:
                    return mounted, bytes(mounted_sector)
                if mode == "read-error":
                    raise OSError("fixture read fault")
                return clean, clean_sector

            with (patch.object(probe, "_efi_mount", side_effect=mounted_efi),
                  patch.object(probe, "_find_efi", side_effect=find),
                  patch.object(probe, "_ubuntu_capture", side_effect=capture),
                  patch.object(probe.subprocess, "run", side_effect=run)):
                if mode == "passed":
                    self.assertEqual(probe.clean_ubuntu_reference(disk, partition=True),
                                     (clean, clean_sector, bytes(mounted_sector)))
                else:
                    with self.assertRaises((OSError, subprocess.CalledProcessError, ValueError)):
                        probe.clean_ubuntu_reference(disk, partition=True)
            expected = ["mounted-read", "umount"]
            if mode in ("passed", "read-error"):
                expected += ["clean-read", "mount"]
            self.assertEqual(events, expected)
            self.assertEqual(attached, mode != "alias")

    def test_reset_receipts(self):
        v2 = boot.limine_config(RELEASE, f"ram-usb-v2-air61-ssd-{VOLUME}")
        v3 = boot.limine_config(RELEASE, f"ram-usb-v3-air61-ssd-{VOLUME}")
        self.assertEqual(v3.replace(" srvros.ssd-reset=port0", ""), v2)
        good = "\n".join(reset_trace(RELEASE, VOLUME))
        timeout = "\n".join(reset_trace(RELEASE, VOLUME, ready=False))
        for receipt, status in ((good, "ready"), (timeout, "timeout")):
            result = probe.read_port_trace(receipt, RELEASE, VOLUME, reset=True)
            self.assertEqual(result["reset"]["status"], status)
        for bad in (good.replace("attempts=1", "attempts=2"),
                    good.replace("hold_us=1000", "hold_us=999"),
                    good.replace("sctl=0x0000000000000301", "sctl=0x0000000000000300"),
                    good.replace("d2h=0x0000000000504034", "d2h=0x0000000000000000"),
                    good.replace("tfd=0x0000000000000050", "tfd=0x0000000000000080")):
            with self.assertRaises(ValueError):
                probe.read_port_trace(bad, RELEASE, VOLUME, reset=True)

    def test_port_trace_accepts_complete_busy_probe(self):
        version = f"ram-usb-v2-air61-ssd-{VOLUME}"
        config = boot.limine_config(RELEASE, version)
        v1 = boot.limine_config(RELEASE, f"ram-usb-v1-air61-ssd-{VOLUME}")
        self.assertEqual(config.replace(" srvros.ssd-port-state=1", ""), v1)
        header = [probe.probe_profile(RELEASE, VOLUME, True),
                  "air61-ssd-controller: firmware_ghc=0x0000000080000000 firmware_port=1"]
        phases = ("firmware", "before-stop", "after-stop", "buffers-programmed",
                  "fis-enabled", "engine-started", "identify-return", "retire-return")
        rows = []
        registers = dict.fromkeys("ghc cmd tfd sig ssts sctl serr is ci sact clb fb".split(), 0)
        registers.update(ghc=1 << 31, tfd=0x80, sig=0x101, ssts=0x133)
        hexfields = " ".join(f"{key}=0x{value:016x}" for key, value in registers.items())
        for index, phase in enumerate(phases):
            rows.append(f"air61-ssd-port: phase={phase} port=0 us={index} {hexfields} fis_valid={int(index >= 3)} "
                        "pio=0x0000000000000000 d2h=0x0000000000000000 sdb=0x0000000000000000")
        failure = "air61-ssd: result=FAIL internal_mounted=no ata_writes=0"
        result = probe.read_port_trace("\n".join([*header, *rows, failure]), RELEASE, VOLUME)
        self.assertEqual(result["status"], "COMPLETE")
        self.assertEqual([row["tfd"] for row in result["snapshots"]], [0x80] * 8)
        with_ae_clear = [header[0], "air61-ssd-controller: firmware_ghc=0x0000000000000000 firmware_port=0"]
        self.assertEqual(len(probe.read_port_trace("\n".join([*with_ae_clear, *rows[1:]]),
                                                   RELEASE, VOLUME)["snapshots"]), 7)
        for bad in (rows[1:], rows[:-1], rows[::-1], rows + [rows[-1]],
                    [rows[0].replace("fis_valid=0", "fis_valid=1"), *rows[1:]],
                    [*rows[:-1], rows[-1].replace(" us=7", " us=1")]):
            with self.assertRaises(ValueError):
                probe.read_port_trace("\n".join([*header, *bad]), RELEASE, VOLUME)

    def test_gpt_and_native_receipt(self):
        with tempfile.TemporaryFile() as disk:
            disk.truncate(probe.SECTORS * probe.SECTOR)
            for (lba, _), data in zip(probe.SAMPLES, fixture()):
                disk.seek(lba * probe.SECTOR)
                disk.write(data)
            disk.flush()
            baseline = probe.read_samples(disk.fileno())
            self.assertEqual(probe._read_samples(disk.fileno()), (baseline, fixture()[2]))
        cmdline = next(line.strip().removeprefix("cmdline: ")
                       for line in boot.limine_config(RELEASE, f"ram-usb-v1-air61-ssd-{VOLUME}").splitlines()
                       if "cmdline:" in line)
        rows = [f"air61-ssd: profile {cmdline}", probe.IDENTITY]
        rows += ["air61-ssd-sample: lba={lba} sectors={sectors} sha256={sha256}".format(**sample)
                 for sample in baseline["samples"]]
        rows.append(probe.PASS)
        result = probe.compare_receipt("\n".join(rows), RELEASE, VOLUME, baseline)
        self.assertEqual((result["status"], result["partitions"]), ("PASS", 2))
        for bad in (rows[::-1], rows[:-1], rows + [rows[-1]], rows[:2] + [rows[3]] + rows[3:],
                    rows[:4] + [rows[4][:-1] + ("0" if rows[4][-1] != "0" else "1"), rows[-1]]):
            with self.assertRaises(ValueError):
                probe.compare_receipt("\n".join(bad), RELEASE, VOLUME, baseline)
        with self.assertRaisesRegex(ValueError, "completion"):
            probe.compare_receipt("\n".join(rows), "1" * 16, VOLUME, baseline)

    def test_refusals(self):
        primary, backup, _ = fixture()
        for bad_index in (510, 512 + 16, 1025):
            bad = bytearray(primary)
            bad[bad_index] ^= 1
            with self.assertRaises(ValueError):
                probe.verify_gpt(bad, backup)
        bad = bytearray(backup)
        bad[-probe.SECTOR + 16] ^= 1
        with self.assertRaisesRegex(ValueError, "CRC"):
            probe.verify_gpt(primary, bad)
        with self.assertRaises(ValueError):
            probe.verify_gpt(primary, backup[:-1])
        with self.assertRaisesRegex(ValueError, "Overlapping"):
            probe.verify_gpt(*fixture(overlap=True)[:2])

    def test_partition_profile_and_exact_receipt(self):
        v3 = boot.limine_config(RELEASE, f"ram-usb-v3-air61-ssd-{VOLUME}")
        v4 = boot.limine_config(RELEASE, f"ram-usb-v4-air61-ssd-{VOLUME}")
        flag = " srvros.ssd-partition-read=1"
        self.assertEqual(v4.replace(flag, ""), v3)
        with self.assertRaisesRegex(ValueError, "require the port 0 SATA reset"):
            boot.stage(air61_ssd_probe_volume=VOLUME, air61_ssd_partition_read=True)
        with tempfile.TemporaryFile() as disk:
            disk.truncate(probe.SECTORS * probe.SECTOR)
            for (lba, _), data in zip(probe.SAMPLES, fixture()):
                disk.seek(lba * probe.SECTOR)
                disk.write(data)
            disk.seek((2048 + 32) * probe.SECTOR)
            content = b"3" * (16 * probe.SECTOR)
            disk.write(content)
            disk.flush()
            baseline, _ = probe._read_samples(disk.fileno(), partition=True)
        self.assertEqual(baseline["partition_samples"][1],
                         dict(offset=32, sectors=16, commands=2, sha256=hashlib.sha256(content).hexdigest()))
        self.assertEqual(baseline["partition_samples"][-1]["offset"], 6136)

        trace = reset_trace(RELEASE, VOLUME)
        profile, *port = trace
        gpt = ["air61-ssd-gpt: lba={lba} sectors={sectors} efi={efi}".format(**p)
               for p in baseline["partition_layout"]]
        samples = ["air61-ssd-sample: lba={lba} sectors={sectors} sha256={sha256}".format(**s)
                   for s in baseline["samples"]]
        parts = ["air61-ssd-partition: offset={offset} sectors={sectors} commands={commands} sha256={sha256}".format(**s)
                 for s in baseline["partition_samples"]]
        rows = [profile + flag, probe.IDENTITY, *samples, *gpt, *parts, *port, probe.PASS]
        receipt = "\n".join(rows)
        result = probe.compare_receipt(receipt, RELEASE, VOLUME, baseline, reset=True, partition=True)
        self.assertEqual(result["partition_read_commands"], 4)
        mutations = (
            receipt.replace(gpt[0], gpt[0].replace("2048", "2049")),
            receipt.replace(parts[1], parts[1].replace("commands=2", "commands=16")),
            receipt.replace(parts[2], parts[0]),
            receipt.replace(parts[1], ""),
            receipt.replace(parts[1], parts[1].replace(hashlib.sha256(content).hexdigest(), "0" * 64)),
            receipt.replace(port[-1], port[-1].replace("cmd=0x0000000000000000", "cmd=0x0000000000000010")),
        )
        for bad in mutations:
            with self.assertRaises(ValueError):
                probe.compare_receipt(bad, RELEASE, VOLUME, baseline, reset=True, partition=True)

        discovery_flag = " srvros.ssd-discovery=normal"
        v5 = boot.limine_config(RELEASE, f"ram-usb-v5-air61-ssd-{VOLUME}")
        self.assertEqual(v5.replace(discovery_flag, ""), v4)
        with self.assertRaisesRegex(ValueError, "requires the partition-read profile"):
            boot.stage(air61_ssd_probe_volume=VOLUME, air61_ssd_discovery=True)
        discovery = "\n".join([rows[0] + discovery_flag, probe.DISCOVERY_PROOF, *rows[1:]])
        result = probe.compare_receipt(discovery, RELEASE, VOLUME, baseline,
                                       reset=True, partition=True, discovery=True)
        self.assertEqual(result["initializer"], "normal")
        for bad in (receipt, discovery.replace(probe.DISCOVERY_PROOF, ""),
                    discovery.replace("read_only=yes", "read_only=no"),
                    discovery + "\n" + probe.DISCOVERY_PROOF):
            with self.assertRaises(ValueError):
                probe.compare_receipt(bad, RELEASE, VOLUME, baseline, reset=True, partition=True, discovery=True)
