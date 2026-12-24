#!/usr/bin/env python3
"""Check serial framing without booting a guest."""
import unittest
from unittest.mock import patch

import node_runtime_smoke as smoke


class NodeResultReader(unittest.TestCase):
    launch = b"run: entering pid=3 /fat/bin/node entry=0x500000\r\n"

    def read(self, chunks, wait=True):
        with patch.object(smoke, "read_for", side_effect=chunks):
            result = smoke.read_until_all_after_launch(
                object(), ["v24.16.0"], 5, wait_for_exit=wait)
        self.assertEqual(result, b"".join(chunks))
        return result[result.index(self.launch):]

    def test_wait_for_complete_receipt(self):
        output = self.read([self.launch, b"v24.16.0\r\nprocess: exited status=0\r\n",
                            b"run: pid=31 exited status=0\r\nrun: p",
                            b"id=3 exited status=0", b"\r\n"])
        self.assertEqual(smoke.run_status(output), 0)

    def test_abort_without_newline_waits_for_monitor(self):
        output = self.read([self.launch, b"diagnostic without newline",
                            b"run: pid=3 exited status=134\r\n", b"srv> "])
        self.assertEqual(smoke.run_status(output), 134)

    def test_failed_process_ends_wait_even_without_marker(self):
        output = self.read([self.launch, b"process: exited status=0\r\n",
                            b"run: pid=3 exited status=9\r\n"])
        self.assertEqual(smoke.run_status(output), 9)

    def test_live_probe_ignores_echo_and_stops_at_marker(self):
        output = self.read([b"srv> echo v24.16.0\r\n", self.launch,
                            b"v24.16.0\r\n"], wait=False)
        self.assertIsNone(smoke.run_status(output))


if __name__ == "__main__":
    unittest.main()
