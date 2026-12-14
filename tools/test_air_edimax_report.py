import unittest

from air_edimax_report import analyze

RELEASE = "1234567890abcdef"
LOG = f"""desktop-home: starting deskd; Ctrl+Alt+Esc returns to monitor
air-edimax: starting radio and surveying the network
air-edimax-data: version=1 epoch=1 dhcp=1 gateway_ping=1 dns=1
wifi-desktop5-connection: version=1 generation=1 epoch=1 token=3 disconnected=1 retired=1
air-edimax-data: version=1 epoch=2 dhcp=1 gateway_ping=1 dns=1
wifi-desktop5-connection: version=1 generation=2 epoch=2 token=7 disconnected=1 retired=1
wifi-desktop-reconnect5-final: version=1 complete=1 connections=2 disconnects=2 provider_retired=1 return_safe=1
air-edimax: prepared=1 launched=1 two_cycles=1 return_safe=1
desktop-home: options=srvros.storage=ram srvros.desktop-release={RELEASE} srvros.usb-network=edimax5
intel-desktop-pace: fast=222 slow=1 fallback=0
intel-desktop: v=1 step=9 sessions=1 frames=222 retired=223 bound=0 active=0 fault=0 released=1
desktop-home: returned complete=yes; Home remains mounted
"""


class AirEdimaxReport(unittest.TestCase):
    def test_retired(self):
        self.assertEqual(analyze(LOG, RELEASE), 222)

    def test_incomplete_or_stale(self):
        for before, after in ((RELEASE, "0"*16), ("edimax5", "ecm"), ("dns=1", "dns=0"),
                              ("gateway_ping=1", "gateway_ping=0"), ("dhcp=1", "dhcp=0"),
                              ("epoch=2", "epoch=1"), ("token=7", "token=1"), ("retired=223", "retired=222"),
                              ("return_safe=1", "return_safe=0"), ("fallback=0", "fallback=1"),
                              ("released=1", "released=0"), ("complete=yes", "complete=NO")):
            with self.subTest(before=before), self.assertRaises(ValueError):
                analyze(LOG + LOG.replace(before, after, 1), RELEASE)
        with self.assertRaises(ValueError):
            analyze(LOG + "desktop-home: starting deskd;\ndesktop-home: returned complete=yes", RELEASE)
