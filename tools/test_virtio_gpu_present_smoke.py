import unittest

from virtio_gpu_present_smoke import stop_receipt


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
