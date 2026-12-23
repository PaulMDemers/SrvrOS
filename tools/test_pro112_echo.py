import unittest

from pro112_echo import check_boundary, check_cuts, check_run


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
    return rows, words


class EchoTrace(unittest.TestCase):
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
