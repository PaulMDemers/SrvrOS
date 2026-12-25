import struct
import unittest
from pathlib import Path
from unittest.mock import patch

from pro112_owner import (after_echo_image, chipcommon, chipcontrol_image, erom_image, return_words, pi_image,
                          run_case, shadow_board_image, shadow_identity_image, shadow_product_image, srom_control)
from pro112_d11clock import receipt
from test_pro112_d11clock import clock


class OwnerInputs(unittest.TestCase):
    def test_after_echo_subsystem(self):
        data = bytearray(878)
        board = bytes.fromhex("12016b1034062024")
        struct.pack_into("<I", data, 256 + 0x2c, 0x0134106b)
        self.assertEqual(after_echo_image(bytes(data), board), bytes(data) + board)
        for value in (0x0112106b, 0x013414e4, 0x106b0134, 0, 0xffffffff):
            wrong = bytearray(data)
            struct.pack_into("<I", wrong, 256 + 0x2c, value)
            with self.assertRaises(ValueError):
                after_echo_image(wrong, board)
        for raw, fields in ((data[:-1], board), (data + b"x", board), (data, board[2:]),
                            (data, b"\x34\x01" + board[2:])):
            with self.assertRaises(ValueError):
                after_echo_image(raw, fields)

    @patch("pro112_owner.subprocess.run")
    def test_shadow_batch_timeout(self, run):
        owner, cuts = Path("test-owner"), Path("test-owner-cuts")
        for binary, mode, seconds in ((owner, "--synthetic-word13", 30),
                                      (cuts, "--synthetic-word13", 60),
                                      (owner, "--synthetic-words25-63", 30),
                                      (cuts, "--synthetic-words25-63", 180),
                                      (owner, "--r11-before-mac", 30),
                                      (cuts, "--r11-before-mac", 210),
                                      (owner, "--r11-synthetic-mac", 30),
                                      (owner, "--r11-empty-mac", 30),
                                      (cuts, "--r11-synthetic-mac", 300),
                                      (cuts, "--r11-empty-mac", 300),
                                      (owner, "--r11-synthetic-footer", 30),
                                      (owner, "--r11-empty-footer", 30),
                                      (cuts, "--r11-synthetic-footer", 300),
                                      (cuts, "--r11-empty-footer", 300),
                                      (owner, "--chipwrite-synthetic", 30),
                                      (owner, "--chipwrite-empty", 30),
                                      (owner, "--after-echo-synthetic", 30),
                                      (owner, "--after-echo-empty", 30),
                                      (cuts, "--chipwrite-synthetic", 300),
                                      (cuts, "--chipwrite-empty", 300),
                                      (cuts, "--chipcontrol-stop", 30)):
            with self.subTest(binary=binary, mode=mode):
                run_case(binary, mode, b"fixture", cuts=cuts)
                run.assert_called_once_with([binary.resolve(), mode], input=b"fixture",
                                            timeout=seconds, check=True)
                run.reset_mock()

    def test_chipcommon(self):
        final = clock()
        boot = "\n".join(final.splitlines()[:16])
        self.assertEqual(struct.unpack("<II", chipcommon(boot, final)), (0x15034360, 0x1810a000))

    def test_chipcommon_refusals(self):
        text = clock()
        row = next(s for s in text.splitlines() if s.startswith("pro112-cc:"))
        for bad in ("", row + "\n" + row, row.replace("fixed=12288", "fixed=0"),
                    row.replace("15034360", "15034361"), row.replace("1810a000", "1810b000"),
                    row.replace("writes=0", "writes=1"), row.replace("loads=12", "loads=2")):
            changed = text.replace(row, bad)
            for pair in ((text, changed), (changed, text), (changed, changed)):
                with self.subTest(row=bad), self.assertRaises(ValueError):
                    chipcommon(*pair)

    def test_return_order(self):
        info = receipt(clock(), True)["ccinfo"]
        self.assertEqual(struct.unpack("<4I", return_words(info)), (0xa4d, 0x58680001, 3, 0x10a22b11))

    def test_return_refusals(self):
        info = receipt(clock(), True)["ccinfo"]
        for k in ("status", "cap", "ext", "pmu"):
            for value in (None, hex(int(info[k], 16) ^ 1)):
                with self.subTest(key=k, value=value), self.assertRaises(ValueError):
                    return_words({**info, k: value})
        for change in (dict(windows={"70": "0x18100000"}), dict(writes=1), dict(attach=True),
                       dict(passes=1), dict(board_reads=1)):
            with self.subTest(change=change), self.assertRaises(ValueError):
                return_words({**info, **change})

    def test_srom_control(self):
        info = receipt(clock(), True)["ccinfo"]
        self.assertEqual(srom_control(info), bytes.fromhex("23 00 00 00"))
        self.assertEqual(srom_control(receipt("\n".join(clock().splitlines()[:16]), False)["ccinfo"]),
                         srom_control(info))

    def test_srom_refusals(self):
        info = receipt(clock(), True)["ccinfo"]
        for change in (dict(srom="0x22"), dict(srom="0x80000023"), dict(srom=None),
                       dict(cap="0x18680001"), dict(passes=1), dict(loads=10),
                       dict(writes=1), dict(board_reads=1), dict(attach=True)):
            with self.subTest(change=change), self.assertRaises(ValueError):
                srom_control({**info, **change})

    def test_pi_capture(self):
        pi = dict(page="0x18003000", offset="0x800", word="0x3801", index=3, matches_model=True,
                  loads=2, mmio_writes=0, selector_writes=2, restored=True, attach=False)
        fence = dict(held_until_exit_check=True, attach=False)
        with patch("pro112_owner.pro112_pciepi.verify", return_value=dict(pciepi=pi, fence=fence)):
            self.assertEqual(pi_image(None), bytes.fromhex("01 38"))
        for change in (dict(page="0x18103000"), dict(offset="0x802"), dict(word="0x3800"),
                       dict(word="0x2801"), dict(index=2), dict(matches_model=False), dict(loads=1),
                       dict(mmio_writes=1), dict(selector_writes=1), dict(restored=False), dict(attach=True)):
            with self.subTest(change=change), patch("pro112_owner.pro112_pciepi.verify",
                    return_value=dict(pciepi={**pi, **change}, fence=fence)), self.assertRaises(ValueError):
                pi_image(None)
        for change in (dict(held_until_exit_check=False), dict(attach=True)):
            with self.subTest(change=change), patch("pro112_owner.pro112_pciepi.verify",
                    return_value=dict(pciepi=pi, fence={**fence, **change})), self.assertRaises(ValueError):
                pi_image(None)

    @patch("pro112_owner.pro112_chipword.verify")
    def test_chipcontrol_capture(self, verify):
        word = dict(bar0="0x3028", width=4, value="0x00000000", passes=2, loads=10,
                    mmio_writes=0, selector_writes=0, attach=False)
        for port in (0x10000e, 0x11000e):
            pci = bytes(0x48) + struct.pack("<I", port)
            evidence = dict(chipword=word, fence=dict(held_until_exit_check=True, attach=False),
                            boundaries={"00:1c.2": dict(before=dict(device=hex(port)))},
                            comparison=dict(ubuntu_runtime=dict(match=True)))
            verify.return_value = evidence
            self.assertEqual(chipcontrol_image(None, pci), bytes(4))
            with self.assertRaises(ValueError):
                chipcontrol_image(None, bytes(0x48) + struct.pack("<I", port ^ 0x10000))
            for change in (dict(value="0x12340000"), dict(value="0x00000001"), dict(width=2),
                           dict(bar0="0x28"), dict(passes=1), dict(loads=9), dict(mmio_writes=1),
                           dict(selector_writes=1), dict(attach=True)):
                verify.return_value = dict(evidence, chipword={**word, **change})
                with self.subTest(change=change), self.assertRaises(ValueError):
                    chipcontrol_image(None, pci)
            for change in (dict(fence=dict(held_until_exit_check=False, attach=False)),
                           dict(fence=dict(held_until_exit_check=True, attach=True)),
                           dict(comparison=dict(ubuntu_runtime=dict(match=False)))):
                verify.return_value = {**evidence, **change}
                with self.subTest(change=change), self.assertRaises(ValueError):
                    chipcontrol_image(None, pci)

    @patch("pro112_owner.pro112_fullrom.verify")
    @patch("pro112_owner.pro112_shadowid.verify")
    def test_shadow_identity(self, identity, fullrom):
        fence = dict(held_until_exit_check=True, attach=False)
        common = dict(shadow_subsystem="106b:0112", revision="0x2420", passes=2,
                      attach=False, mmio_writes=0)
        sample = dict(common, format=11, signature="0x0634", pci_subsystem="106b:0134",
                      matches_pci=False, ids_populated=True, shadow_loads=10, controller_guards=4)
        board = dict(common, words_per_pass=234, identical=True, crc_verified=True, wiped=True)
        identity.return_value = dict(shadowid=sample, fence=fence)
        fullrom.return_value = dict(fullrom=board, fence=fence)
        self.assertEqual(shadow_product_image("identity", "full"), bytes.fromhex("12 01"))
        identity.assert_called_once_with("identity")
        fullrom.assert_called_once_with("full")
        self.assertEqual(shadow_identity_image("identity", "full"), bytes.fromhex("12 01 6b 10"))
        self.assertEqual(shadow_board_image("identity", "full"), bytes.fromhex("12 01 6b 10 34 06 20 24"))
        shared = [dict(shadow_subsystem="106b:0134"), dict(shadow_subsystem="106b:1201"),
                  dict(shadow_subsystem="6b10:0112"), dict(shadow_subsystem="0112:106b"),
                  dict(shadow_subsystem="0000:0112"), dict(shadow_subsystem="ffff:0112"),
                  dict(shadow_subsystem="14e4:0112"), dict(revision="0x2421"), dict(passes=1),
                  dict(revision="0x2024"), dict(revision="0x0634"), dict(attach=True), dict(mmio_writes=1)]
        for source, key, changes in (
                (identity, "shadowid", [dict(format=10), dict(signature="0x0635"),
                  dict(signature="0x3406"), dict(signature="0x2420"),
                  dict(pci_subsystem="106b:0112"), dict(matches_pci=True), dict(ids_populated=False),
                  dict(shadow_loads=9), dict(controller_guards=3)]),
                (fullrom, "fullrom", [dict(words_per_pass=233), dict(identical=False),
                  dict(crc_verified=False), dict(wiped=False)])):
            original = source.return_value
            for change in shared + changes:
                source.return_value = {**original, key: {**original[key], **change}}
                with self.subTest(source=key, change=change), self.assertRaises(ValueError):
                    shadow_identity_image("identity", "full")
            for change in (dict(held_until_exit_check=False), dict(attach=True)):
                source.return_value = dict(original, fence={**fence, **change})
                with self.subTest(source=key, fence=change), self.assertRaises(ValueError):
                    shadow_identity_image("identity", "full")
            source.return_value = original

    def test_erom_refusals(self):
        evidence = dict(erom=dict(passes=2), winswitch=dict(saved="0x18001000", restored="0x18001000"),
                        fence=dict(held_until_exit_check=True, attach=False))
        for change, count in (({}, 75), ({}, 77), ({}, 76), (dict(erom=dict(passes=1)), 76),
                              (dict(winswitch=dict(saved="0x18001000", restored="0x1810a000")), 76),
                              (dict(fence=dict(held_until_exit_check=False, attach=False)), 76),
                              (dict(fence=dict(held_until_exit_check=True, attach=True)), 76)):
            with self.subTest(change=change, count=count), patch(
                    "pro112_owner.pro112_erom.verified_capture",
                    return_value=(dict(evidence, **change), [0]*count)):
                reason = "contents changed" if count == 76 and not change else "unexpected EROM evidence"
                with self.assertRaisesRegex(ValueError, reason):
                    erom_image(None)
