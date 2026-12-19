import unittest

from pro81_desktop_smoke import GEOMETRY, serial_match


class GeometryTests(unittest.TestCase):
    line = b"deskd: geometry pid=10 window=1 frame=32,64,722,525\r\n"
    submit = b"desktools: file-submitted role=text op=1 id=1 worker=11\r\n"
    next_line = b"desktools: file-result role=text op=1 status=0 bytes=722\r\n"

    def test_offset_after_interleaved_submit(self):
        for i in range(len(self.line)):
            with self.subTest(split=i):
                data = bytearray(self.line[:i] + self.submit + self.line[i:] + self.next_line)
                match, consumed = serial_match(GEOMETRY, data)
                self.assertEqual(match.groups(), (b"32", b"64", b"722", b"525"))
                self.assertEqual(data[consumed:], self.next_line)

    def test_require_complete_geometry(self):
        self.assertIsNone(serial_match(GEOMETRY, self.line[:-3]))
        self.assertIsNone(serial_match(GEOMETRY, self.line[:17] + self.submit))
        self.assertIsNone(serial_match(GEOMETRY, self.line[:17] + b"unexpected\r\n" + self.line[17:]))
        self.assertEqual(serial_match(GEOMETRY, self.line)[1], len(self.line))


if __name__ == "__main__":
    unittest.main()
