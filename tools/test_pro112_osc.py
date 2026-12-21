import unittest

from pro112_osc import addresses, method, ubuntu


class Ownership(unittest.TestCase):
    def test_bridge_evidence(self):
        line = "acpi PNP0A08:00: _OSC: OS assumes control of [AER PCIeCapability]"
        self.assertEqual(ubuntu(line), ["AER", "PCIeCapability"])
        for bad in ("", line.replace("AER", "PME"), line.replace("PCIeCapability", "LTR"),
                    line.replace("PNP0A08:00", "PNP0A08:01"), line + "\n" + line,
                    line.replace("OS assumes control of", "OS supports")):
            with self.assertRaises(ValueError):
                ubuntu(bad)

    def test_method_scope(self):
        body = "    Method (_OSC, 4, Serialized)\n    {\n        If (One)\n        {\n        }\n    }"
        self.assertEqual(method(body, "_OSC"), body.strip())
        for bad in ("", body + "\n" + body):
            with self.assertRaises(ValueError):
                method(bad, "_OSC")

    def test_foreign_mcfg(self):
        with self.assertRaises(ValueError):
            addresses(b"MCFG" + bytes(56))
