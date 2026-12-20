import unittest
from pathlib import Path
import tempfile

from air62_diagnostics import OBSERVATIONS, decode, summarize


class Diagnostics(unittest.TestCase):
    def setUp(self):
        self.data = ("""Air62 Desktop Diagnostics v1
seconds=65
samples=60
missing=0
cpu_updates=59
fan_updates=58
cpu_c=52
peak_c=61
fan_rpm=1230
warnings=0
ac_cycle=3
frames=181
resized=1
left=11
right=12
up=7
down=10
ssd=read-only
""" + "".join(f"operator.{key}=pass\n" for key in OBSERVATIONS)).encode()

    def test_complete(self):
        self.assertFalse(decode(self.data)["review"])

    def test_observations_do_not_mask_gaps(self):
        for old, new in [(b"left=11", b"left=0"), (b"ac_cycle=3", b"ac_cycle=1"),
                         (b"missing=0", b"missing=1"), (b"warnings=0", b"warnings=1"),
                         (b"fan_updates=58", b"fan_updates=1"), (b"seconds=65", b"seconds=12"),
                         (b"resized=1", b"resized=0"), (b"fan_rpm=1230", b"fan_rpm=-1")]:
            with self.subTest(new=new):
                self.assertTrue(decode(self.data.replace(old, new))["review"])

    def test_skip_fail_pending(self):
        for result in (b"skip", b"fail", b"pending"):
            self.assertEqual(decode(self.data.replace(b"pass", result, 1))["review"], ["operator.scroll"])

    def test_malformed(self):
        for data in (self.data[:-1], self.data+b"frames=1\n", b"x"*2049,
                     self.data.replace(b"read-only", b"writable"), self.data.replace(b"ac_cycle=3", b"ac_cycle=4"),
                     self.data.replace(b"pass", b"ok"), self.data.replace(b"left=", b"right="),
                     self.data.replace(b"cpu_updates=59", b"cpu_updates=61")):
            with self.assertRaises(ValueError):
                decode(data)

    def test_session(self):
        ssd = dict(status="PASS", mounted=False, replay=False, launches=2, exits=2,
                   desktop_bytes=10, console_bytes=10, release="f"*16, smart=dict(status="ok"),
                   performance=dict(reads=2))
        receipt = f"srvros-work/air62-ssd-browse-{ssd['release']}.log"
        report = "srvros-work/Air62-1-234.txt"
        after = {receipt: {}, report: {}, "srvros-work/Documents/M3.txt": {"size": 10}}
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            (root/"srvros-work").mkdir()
            (root/report).write_bytes(self.data)
            self.assertFalse(summarize({}, after, root, ssd, receipt)["review"])
            self.assertTrue(summarize({report: {}}, after, root, ssd, receipt)["review"])
            self.assertTrue(summarize({"other": {}}, after, root, ssd, receipt)["unexpected"])
            for bad in [dict(mounted=True), dict(replay=True), dict(exits=1), dict(status="CLOSED"),
                        dict(console_bytes=0), dict(release="a"*16)]:
                with self.assertRaises(ValueError):
                    summarize({}, after, root, dict(ssd, **bad), receipt)
            with self.assertRaises(ValueError):
                summarize({receipt: {}}, after, root, ssd, receipt)
