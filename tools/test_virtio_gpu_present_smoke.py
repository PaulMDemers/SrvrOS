import unittest

from virtio_gpu_present_smoke import stop_receipt, supervisor_pid


class StartReceiptTest(unittest.TestCase):
    def test_interleaved_entry(self):
        receipt = b"bg: started pid=19 /fat/bin/deskd\r\n"
        entry = b"bg: entering pid=19 /fat/bin/deskd entry=0x0000000000500000 stack=0x0000000000ffffd0\r\n"
        self.assertEqual(supervisor_pid(receipt), b"19")
        for i in range(1, len(receipt)):
            with self.subTest(offset=i):
                self.assertEqual(supervisor_pid(receipt[:i] + entry + receipt[i:]), b"19")
        for bad in (entry.replace(b"pid=19", b"pid=13"), entry.replace(b"deskd", b"other"),
                    entry[:-3], entry + b"unexpected"):
            with self.assertRaises(AssertionError):
                supervisor_pid(receipt[:3] + bad + receipt[3:])
        with self.assertRaises(AssertionError):
            supervisor_pid(entry)


class StopReceiptTest(unittest.TestCase):
    def test_interleaved_retirement(self):
        output = (b"kill: requbg: pid=19 exited status=143\r\n"
                  b"virtio-gpu-present: frames=2 skipped=0 copied_bytes=8192000 "
                  b"transferred_bytes=8192000 reset=ok\r\nested process stop\r\n")
        self.assertTrue(stop_receipt(output, b"19"))
        self.assertFalse(stop_receipt(output, b"18"))
        for old, new in [(b"ok", b"failed"), (b"requ", b""), (b"stop", b"")]:
            self.assertFalse(stop_receipt(output.replace(old, new), b"19"))


if __name__ == "__main__":
    unittest.main()
