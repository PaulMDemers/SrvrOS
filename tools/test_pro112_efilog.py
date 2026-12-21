import unittest

from pro112_efilog import paired

PAGE = "0x0000000018001000"
WORDS = "".join(f" dw{i}=0x{v:016x}" for i, v in enumerate((0x40000001, 3, 0xa060043c, 0)))
ROWS = ["pro112-handoff: phase=0 ok=1",
        f"pro112-efilog: complete=1 before={PAGE} between={PAGE} after={PAGE} writes=0 attach=0",
        "pro112-efilog: copy=0" + WORDS, "pro112-efilog: copy=1" + WORDS,
        "pro112-efipci: release=test", "pro112-tlp: copy=0" + WORDS]
LOG = "\n".join(ROWS)


class Checkpoint(unittest.TestCase):
    def test_compare(self):
        result = paired(LOG, LOG)
        self.assertTrue(result["matches_fenced"] and result["d11_at_checkpoint"])
        self.assertFalse(result["freshness_proven"])
        changed = LOG[:-1] + "1"
        self.assertFalse(paired(changed, changed)["matches_fenced"])
        self.assertFalse(paired(LOG.replace(PAGE, PAGE[:-4]+"0000"),
                                LOG.replace(PAGE, PAGE[:-4]+"0000"))["d11_at_checkpoint"])
        with self.assertRaises(ValueError):
            paired(LOG, changed)

    def test_reject(self):
        for bad in ("", LOG + "\n" + ROWS[1], LOG.replace("complete=1", "complete=0"),
                    LOG.replace(PAGE, PAGE[:-1]+"1"), LOG.replace(PAGE, PAGE[:-4]+"0000", 1),
                    LOG.replace("copy=1", "copy=0"), LOG.replace("043c", "043d", 1),
                    LOG.replace(ROWS[3], ""), LOG.replace("writes=0", "writes=1")):
            with self.assertRaises(ValueError):
                paired(bad, bad)
