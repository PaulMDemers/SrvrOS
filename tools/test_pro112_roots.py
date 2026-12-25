import unittest

from pro112_roots import inventory

PREFIX = "pro112-tlp: stable=1 guards=3 reads=8 writes=0 attach=0\n"
END = "pro112-fence-state: phase=3 command=0x0000000008100402\n"


def receipt(child="HEST"):
    tables = [("RSD ", 0x7ad8e014, 36), ("XSDT", 0x7ad8d000, 52), ("FACP", 0x7ad80000, 244),
              (child, 0x7ad81000, 40), ("FACS", 0x7ad1c000, 64), ("DSDT", 0x7ad82000, 400)]
    rows = [f"pro112-roots: pass={i} error=0 tables=6 slots=2 bytes=836" for i in range(2)]
    for i, (sig, pa, length) in enumerate(tables):
        raw = int.from_bytes(sig.encode(), "little")
        rows.append(f"pro112-root-table: index={i} sig={raw:#018x} pa={pa:#018x} length={length}")
    rows.append(f"pro112-roots: matched=1 hest={int(child=='HEST')} writes=0 attach=0")
    return PREFIX + "\n".join(rows) + "\n"


class Receipts(unittest.TestCase):
    def test_both_outcomes(self):
        for name in ("HEST", "SSDT"):
            s = receipt(name)
            data = inventory(s, s+END)
            self.assertEqual(data["hest_present"], name == "HEST")
            self.assertFalse(data["firmware_first_excluded"] or data["native_clear_qualified"])

    def test_refusal(self):
        s = receipt()
        for old, new in (("error=0", "error=8"), ("pass=1", "pass=0"), ("hest=1", "hest=0"),
                         ("index=1", "index=2"), ("bytes=836", "bytes=835"), ("slots=2", "slots=1"),
                         ("7ad81000", "7ad80000"), ("7ad81000", "e0200000"), ("matched=1", "matched=0")):
            bad = s.replace(old, new)
            with self.assertRaises(ValueError):
                inventory(bad, bad+END)
        for bad in (s+s, END+s, receipt("SSDT")+END, s):
            with self.assertRaises(ValueError):
                inventory(s, bad)
