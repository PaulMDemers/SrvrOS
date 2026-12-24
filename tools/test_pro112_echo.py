import unittest
from unittest.mock import patch

from pro112_echo import (check_boundary, check_cuts, check_resource_losses,
                         check_run, ht_trace, resource_effects)


def fixture(empty=False, chip=0):
    words = [0] * 76
    words[3], words[6], words[11], words[12] = 0x18000005, 0x181000c5, 0x18001005, 0x181010c5
    rows = [f"BAR 2 96 26 18000000 18100000 R4 28 {chip:x}"]
    image = [0] * 234
    image[:4] = [1, 0, 0x112, 0x106b]
    image[64:66] = [0x634, 0x2420]
    if not empty:
        image[72:75] = [0x200, 0, 1]
    image[-1] = 0xd50b if empty else 0x430b

    def select(n, bar, bank):
        rows.append(f"CFG 2 {bar} {n} 80 {0x18000000+bank:x}")
        rows.append(f"CFG 2 {bar} {n+1} 70 {0x18100000+bank:x}")

    select(27, 96, 4096)
    for i, value in enumerate(image):
        rows.append(f"BAR 2 {97+i} 28 18001000 18101000 R2 {0x3800+2*i:x} {value:x}")
    select(29, 330, 0)
    rows.append(f"BAR 2 331 30 18000000 18100000 W4 28 {chip:x}")
    select(31, 331, 4096)
    rows.append("PCI 2 331 25 2c 134106b")
    select(33, 331, 0)
    rows.extend(["BAR 2 332 34 18000000 18100000 W4 58 0", "BAR 2 333 34 18000000 18100000 W4 5c 0"])
    select(35, 333, 4096)
    select(37, 333, 0)
    rows.extend(["BAR 2 334 38 18000000 18100000 R4 600 0", "BAR 2 335 38 18000000 18100000 W4 600 200"])
    for n in range(39, 53, 2):
        select(n, 335, 4096 if n in (39, 43, 47, 49) else 0)
    rows.append("BAR 2 336 52 18000000 18100000 R4 608 0")
    select(53, 336, 4096)
    select(55, 336, 0)
    select(57, 336, 0)
    rows.extend(["BAR 2 337 58 18000000 18100000 R4 1e0 0", "BAR 2 338 58 18000000 18100000 R4 3660 0"])
    return rows, words


class EchoTrace(unittest.TestCase):
    def test_resource_targets(self):
        # With the second PLL select missing both data writes target 6.
        cases = {0: "6 40 e 4040 1", 1: "0 1 e 4040 1", 2: "6 0 e 4040 1",
                 4: "6 40 e 4001 1", 8: "6 40 e 4000 1", 16: "6 40 6 40 1",
                 32: "6 40 e 40 1", 64: "6 40 e 4040 0", 127: "0 0 0 0 0"}
        for loss, effects in cases.items():
            with self.subTest(loss=loss):
                self.assertEqual(resource_effects(loss), "EFFECTS " + effects)
        for invalid in (-1, 128):
            with self.assertRaises(ValueError):
                resource_effects(invalid)

    def test_resource_trace_drift(self):
        ops = ["W4 620 6", "W4 628 200001", "W4 660 6", "W4 664 9048562",
               "W4 660 e", "W4 664 9048562", "R4 3600 1770381",
               "W4 3600 1770781", "R4 3600 1770781", "R4 61c 0"]
        rows = [f"BAR 2 {i} 62 18000000 18100000 {op}" for i, op in enumerate(ops, 338)]
        rows.append("END 805 131 34 538 208 0 0 10 42 17")
        args = (0x01770381, 0x01770781)
        with patch("pro112_echo.run") as run:
            for i in range(len(rows)):
                bad = rows.copy()
                bad[i] = "invalid"
                with self.subTest(index=i), self.assertRaises(ValueError):
                    check_resource_losses([], [], bad, *args)
            run.assert_not_called()
            for i in range(len(rows)+1):
                bad = [*rows, "EFFECTS 6 40 e 4040 1"]
                bad[i] += "0"
                run.return_value = bad
                with self.subTest(index=i), self.assertRaisesRegex(ValueError, "mask=0x0"):
                    check_resource_losses([], [], rows, *args)

    def test_ht_omits_only_first_update(self):
        bank = "18000000 18100000"
        ops = ["R4 1e0 0", "R4 3660 0", "W4 3660 2", "R4 3660 0",
               "R4 3664 0", "W4 3664 c31", "R4 3664 0", "R4 3660 0",
               "W4 3660 3", "R4 3660 0", "R4 3664 0", "W4 3664 100e", "R4 3664 0",
               "R4 3600 1770381", "W4 3600 1770781", "R4 3600 1770781"]
        rows = [f"BAR 2 {i} 58 {bank} {op}" for i, op in enumerate(ops, 337)]
        rows.extend(["CFG 2 352 59 80 18001000", f"BAR 2 353 62 {bank} W4 620 6",
                     f"BAR 2 359 62 {bank} R4 3600 1770781", f"BAR 2 360 62 {bank} W4 3600 1770781",
                     "END 820 131 34 548 212 1 0 10 42 17"])
        self.assertEqual(ht_trace(rows, 0x01770381), [
            f"BAR 2 337 58 {bank} R4 1e0 20000", "CFG 2 337 59 80 18001000",
            f"BAR 2 338 62 {bank} W4 620 6", f"BAR 2 344 62 {bank} R4 3600 1770381",
            f"BAR 2 345 62 {bank} W4 3600 1770781", "END 805 131 34 538 207 1 0 10 42 17"])
        for index in (*range(1, 13), 16):
            changed = rows.copy()
            changed[index] += "0"
            with self.subTest(index=index), self.assertRaises(ValueError):
                ht_trace(changed, 0x01770381)

    def test_both_inputs_and_stations(self):
        for empty in (True, False):
            for chip in (0, 0x12340000):
                rows, words = fixture(empty, chip)
                check_boundary(rows, words, empty, chip)
                for station, value in ((not empty, chip), (empty, chip ^ 1)):
                    with self.assertRaises(ValueError):
                        check_boundary(rows, words, station, value)

    def test_event_integrity(self):
        rows, words = fixture()
        for i, row in enumerate(rows):
            with self.subTest(event=i):
                for change in ([], [row, row], [row + "0"]):
                    with self.assertRaises(ValueError):
                        check_boundary(rows[:i] + change + rows[i+1:], words, False, 0)

    def test_descriptor_bits(self):
        rows, words = fixture()
        for i in (3, 6, 11, 12):
            for bit in range(32):
                altered = words.copy()
                altered[i] ^= 1 << bit
                with self.assertRaises(ValueError):
                    check_boundary(rows, altered, False, 0)

    def test_subsystem_vendor_and_product(self):
        rows, words = fixture()
        i = rows.index("PCI 2 331 25 2c 134106b")
        for value in (0x0112106b, 0x013414e4, 0x106b0134, 0, 0xffffffff):
            rows[i] = f"PCI 2 331 25 2c {value:x}"
            with self.assertRaises(ValueError):
                check_boundary(rows, words, False, 0)

    def test_truncated_or_mislabeled_trace(self):
        rows, words = fixture(True)
        for result in ("END 785 127 28 524 202 0 22 9 42 17", "END 785 127 28 524 201 1 22 9 42 17"):
            with self.assertRaises(ValueError):
                check_run(rows + [result], words, True, 0, True)
        with self.assertRaises(ValueError):
            check_cuts([], b"", rows)
