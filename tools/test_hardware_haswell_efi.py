"""Check receipt identity, integrity and graphics handle relationships."""

import io
import struct
import unittest
import uuid
import zlib

import hardware_haswell_efi as efi
import hardware_air61_bios as bios


RELEASE = "0123456789abcdef"
NONCE = "0123456789abcdef" * 2
PRIVATE = "a4f10000-0000-0000-0000-000000000005"
BODY = f"""igd a0000000
gop 2 a0100000 420000 1408 1
protocol 1 {efi.PCI_IO}
open {efi.PCI_IO} 3 2 8 1
open {efi.PCI_IO} 3 1 10 1
protocol 1 {PRIVATE}
protocol 2 {efi.GOP}
protocol 3 {PRIVATE}
image 3 {PRIVATE}
complete 3 1
"""


def packet(body, *, version=2):
    data = body.encode()
    footer = f"end {zlib.crc32(data):08x}\n".encode()
    header = efi.seed(RELEASE, NONCE, version=version).rstrip(b"\0")
    return (header + data + footer).ljust(efi.CAPACITY, b"\0")


def compact_packet(body, *, version=3):
    header = efi.seed(RELEASE, NONCE, version=version).rstrip(b"\0")
    framed = struct.pack("<H", len(body)) + body
    return (header + framed + struct.pack("<I", zlib.crc32(framed))).ljust(efi.CAPACITY, b"\0")


def guid_record(guid):
    return b"\x10" + uuid.UUID(guid).bytes_le


COMPACT = (struct.pack("<BQ", 2, 0xa0000000) +
           struct.pack("<BBQIHB", 0x13, 2, 0xa0100000, 0x420000, 1408, 1) +
           guid_record(efi.PCI_IO) + b"\x11\x01\x00" +
           struct.pack("<BBBBBI", 0x12, 0, 3, 2, 8, 1) +
           struct.pack("<BBBBBI", 0x12, 0, 3, 1, 16, 1) +
           guid_record(PRIVATE) + b"\x11\x01\x01" +
           guid_record(efi.GOP) + b"\x11\x02\x02\x11\x03\x01\x14\x03\x01\x15\x03\x01")

CORE_INVENTORY = (COMPACT[:-6] + guid_record(efi.EG2_PRIVATE) + b"\x11\x01\x03" +
                  struct.pack("<BBBBBI", 0x12, 3, 3, 1, 16, 1) +
                  guid_record(efi.DRIVER_BINDING) + b"\x11\x03\x04" +
                  guid_record(efi.COREEG2_FILE) + b"\x14\x03\x05")
CORE_BINDING = struct.pack("<BBBBBIIIII", 0x16, 3, 3, 3, 4, 0x10, 0x9000, 0x1000, 0x1100, 0x1200)


class FirmwareInventoryTests(unittest.TestCase):
    def test_observation_never_supplies_firmware_authority(self):
        result = efi.decode(packet(BODY), RELEASE, NONCE)
        self.assertEqual(result["status"], "observed")
        self.assertEqual(result["firmware_exclusion"], "unverified")
        self.assertEqual(result["protocols"][1], [efi.PCI_IO, PRIVATE])
        self.assertEqual(result["modes"][2]["base"], 0xa0100000)
        self.assertEqual(result["opens"][0]["agent"], 3)
        self.assertEqual(result["images"][3], PRIVATE)

    def test_absence_and_capacity_refusal(self):
        for body, status in (("absent\n", "absent"), ("unavailable 0a 06 0000000000000000\n", "unavailable")):
            result = efi.decode(packet(body), RELEASE, NONCE)
            self.assertEqual(result["status"], status)
            self.assertEqual(result["firmware_exclusion"], "unverified")

    def test_stable_failure_codes_and_raw_efi_status(self):
        result = efi.decode(packet("unavailable 0b 01 8000000000000007\n"), RELEASE, NONCE)
        self.assertEqual(result["phase_id"], 11)
        self.assertEqual(result["phase"], "protocol-opens")
        self.assertEqual(result["error_code"], 1)
        self.assertEqual(result["reason"], "efi-service")
        self.assertEqual(result["efi_status"], 0x8000000000000007)

    def test_rejects_malformed_or_inconsistent_failure_codes(self):
        for row in ("unavailable ", "unavailable 00 01 8000000000000007",
                    "unavailable 01 ff 0000000000000000", "unavailable 01 01 0000000000000000",
                    "unavailable 01 06 8000000000000007", "unavailable 1 1 7"):
            with self.subTest(row=row), self.assertRaises(ValueError):
                efi.decode(packet(row + "\n"), RELEASE, NONCE)

    def test_v1_inventory_still_decodes_without_accepting_the_blank_reason(self):
        archive = packet("unavailable WriteFailed\n", version=1)
        result = efi.decode(archive, RELEASE, NONCE)
        self.assertEqual(result["version"], 1)
        self.assertEqual(result["reason"], "WriteFailed")
        with self.assertRaises(ValueError):
            efi.decode(archive, RELEASE, NONCE, version=2)
        with self.assertRaises(ValueError):
            efi.decode(packet("unavailable \n", version=1), RELEASE, NONCE)

    def test_compact_inventory_matches_text_inventory(self):
        result = efi.decode(compact_packet(COMPACT), RELEASE, NONCE)
        self.assertEqual(result.pop("version"), 3)
        self.assertLess(result.pop("encoded_bytes"), 250)
        expected = efi.decode(packet(BODY), RELEASE, NONCE)
        self.assertEqual(expected.pop("version"), 2)
        self.assertEqual(result, expected)

    def test_compact_absence_and_failure(self):
        absent = efi.decode(compact_packet(b"\0"), RELEASE, NONCE, version=3)
        self.assertEqual(absent["status"], "absent")
        failure = efi.decode(compact_packet(struct.pack("<BBBQ", 1, 10, 6, 0)), RELEASE, NONCE)
        self.assertEqual(failure["phase"], "protocol-inventory")
        self.assertEqual(failure["reason"], "receipt-full")
        self.assertEqual(failure["firmware_exclusion"], "unverified")

    def test_compact_rejects_partial_unknown_and_unreferenced_records(self):
        for body in (COMPACT[:-1], COMPACT + b"\0", COMPACT[:-3],
                     COMPACT[:-3] + b"\xff" + COMPACT[-3:],
                     COMPACT.replace(b"\x11\x02\x02", b"\x11\x02\x05"),
                     COMPACT[:-3] + guid_record(efi.PCI_IO) + COMPACT[-3:],
                     COMPACT[:-3] + guid_record("a0000000-0000-0000-0000-000000000000") + COMPACT[-3:]):
            with self.subTest(body=body), self.assertRaises(ValueError):
                efi.decode(compact_packet(body), RELEASE, NONCE)

    def test_compact_integrity_and_trial_identity(self):
        valid = compact_packet(COMPACT)
        header_size = len(efi.seed(RELEASE, NONCE).rstrip(b"\0"))
        flipped = bytearray(valid)
        flipped[header_size + 5] ^= 1
        for data in (valid[:-1], valid[:-1] + b"\xff", flipped,
                     valid[:header_size] + b"\xff\xff" + valid[header_size + 2:]):
            with self.assertRaises(ValueError):
                efi.decode(data, RELEASE, NONCE)
        with self.assertRaises(ValueError):
            efi.decode(valid, RELEASE, "a" * 32)

    def test_coreeg2_metadata_requires_matching_live_relationship(self):
        complete = COMPACT[-3:]
        result = efi.decode(compact_packet(CORE_INVENTORY + CORE_BINDING + complete, version=4), RELEASE, NONCE)
        self.assertEqual(result["coreeg2"]["stop_rva"], 0x1200)
        self.assertEqual(result["coreeg2"]["handoff"], "unverified")
        for row in (b"", b"\x16\x00", b"\x16\x01", b"\x16\x02\x04",
                    CORE_BINDING[:-4] + struct.pack("<I", 0x9000)):
            with self.subTest(row=row), self.assertRaises(ValueError):
                efi.decode(compact_packet(CORE_INVENTORY + row + complete, version=4), RELEASE, NONCE)
        missing = efi.decode(compact_packet(CORE_INVENTORY + b"\x16\x02\x03" + complete, version=4), RELEASE, NONCE)
        self.assertEqual(missing["coreeg2"]["status"], "metadata-unavailable")

    def test_panel_bracket_compares_scanout_without_exclusion_authority(self):
        words = struct.pack("<6I", *efi.PANEL_BASELINE)
        before = (CORE_INVENTORY.replace(struct.pack("<Q", 0xa0100000), struct.pack("<Q", 0xa0000000)) +
                  CORE_BINDING)
        packet = compact_packet(before + b"\x17\x03" + words * 2 + COMPACT[-3:], version=5)
        captured = efi.decode(packet, RELEASE, NONCE)
        after = dict(captured["panel"]["samples"][0], ap_hi=0, ap_lo=0xa000000c,
                     width=1366, height=768, pitch=5632, span=0x420000, pa=0xa0000000)
        backing = dict(status="OBSERVED", samples=[dict(endpoint=dict(after)), dict(endpoint=after)])
        wake = dict(status="VERIFIED", frame_delta=2)
        self.assertEqual(efi.compare_panel(captured, backing, wake),
                         dict(status="matched", post_exit_frame_delta=2, firmware_exclusion="unverified"))
        after["surf"] = 0x1000
        self.assertEqual(efi.compare_panel(captured, backing, wake)["status"], "changed")
        wake["frame_delta"] = 0
        self.assertEqual(efi.compare_panel(captured, backing, wake)["status"], "unavailable")
        changed = struct.pack("<6I", 0, *efi.PANEL_BASELINE[1:])
        for row in (b"", b"\x17\x03" + words + changed, b"\x17\x02" + words * 2,
                    b"\x17\x00\x17\x00"):
            with self.subTest(row=row), self.assertRaises(ValueError):
                efi.decode(compact_packet(before + row + COMPACT[-3:], version=5), RELEASE, NONCE)
        mismatch = efi.decode(compact_packet(before + b"\x17\x02" + words + changed + COMPACT[-3:], version=5),
                              RELEASE, NONCE)
        self.assertEqual(mismatch["panel"]["status"], "display-unqualified")

    def test_bios_reader_accepts_only_exact_snapshot_size(self):
        data = b"a" * bios.BIOS_SIZE
        self.assertEqual(bios.read_exact(io.BytesIO(data)), data)
        for invalid in (data[:-1], data + b"x"):
            with self.assertRaises(ValueError):
                bios.read_exact(io.BytesIO(invalid))

    def test_exit_module_inventory_requires_ordered_complete_evidence(self):
        before = CORE_INVENTORY + CORE_BINDING
        panel = b"\x17\x00"
        complete = COMPACT[-3:]
        modules = b"\x18\x01\x01\x02\x03\x00"
        for row, expected in ((modules, dict(status="observed", images={
                "SaInitDxe": "matched", "PchInitDxe": "metadata-mismatch",
                "SmmControl": "ambiguous", "SmmBaseRuntime": "not-seen",
        })), (b"\x18\x00", dict(status="unavailable"))):
            result = efi.decode(compact_packet(before + panel + row + complete, version=6), RELEASE, NONCE)
            self.assertEqual(result["exit_modules"], expected)
            self.assertEqual(result["firmware_exclusion"], "unverified")
        for invalid in (panel, modules + panel, panel + modules + modules,
                        panel + modules[:-1] + b"\x04", panel + modules[:-1], panel + b"\x18\x02"):
            with self.subTest(invalid=invalid), self.assertRaises(ValueError):
                efi.decode(compact_packet(before + invalid + complete, version=6), RELEASE, NONCE)
        with self.assertRaises(ValueError):
            efi.decode(compact_packet(before + panel + modules + complete, version=5), RELEASE, NONCE)

    def test_refuses_stale_truncated_and_partial_receipts(self):
        with self.assertRaises(ValueError):
            efi.decode(packet(BODY), RELEASE, "0" * 32)
        for data in (efi.seed(RELEASE, NONCE), packet(BODY)[:-1],
                     packet(BODY).replace(b"a0100000", b"a0200000"),
                     packet(BODY + "authority verified\n")):
            with self.subTest(data=data[:100]), self.assertRaises(ValueError):
                efi.decode(data, RELEASE, NONCE)

    def test_rejects_inconsistent_driver_or_gop_relations(self):
        for bad in (BODY.replace("3 2 8 1", "4 2 8 1"),
                    BODY.replace("3 2 8 1", "3 2 1 1"),
                    BODY.replace("3 2 8 1", "3 2 8 0"),
                    BODY.replace("a0100000", "b0100000"),
                    BODY.replace("complete 3 1", "complete 3 2"),
                    BODY.replace(f"protocol 2 {efi.GOP}", f"protocol 2 {PRIVATE}"),
                    BODY.replace(f"protocol 1 {PRIVATE}", f"protocol 1 {efi.PCI_IO}")):
            with self.subTest(body=bad), self.assertRaises(ValueError):
                efi.decode(packet(bad), RELEASE, NONCE)
