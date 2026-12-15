from pathlib import Path
import tempfile
import unittest

from air_http_report import analyze_session

RELEASE = "0123456789abcdef"


def cycle(n):
    requests = ""
    for i in (range(1, 8) if n == 1 else [8]):
        start = i * 5_000_000
        requests += (f"air-http: cycle={n} index={i} start_us={start} end_us={start+50000} "
                     "status=200 written=1 reopened=1 tcp_idle=1\n")
    return f"""air-http-connect: cycle={n} owner={100+n} generation={n}
air-edimax-data: version=1 epoch={n} dhcp=1 gateway_ping=1 dns=1
{requests}wifi-encrypted5: version=2 epoch={n} tx=8 rx=10 keys_erased=1 retired=1
wifi-stream5-keys: auth=1 assoc=1 m1=1 m2=1 m3=1 m4=1 activated=1 erased=1 leave=1 unsafe=0 installs=1
wifi-stack5: restored=1 retired=1 empty=1 dropped=0 faults=0 provider_faults=0 pending=0 enqueued={n}0 submitted={n}0 completed={n}0 borrowed=12 released=12
wifi-desktop5-connection: version=1 generation={n} epoch={n} token={n}0 disconnected=1 retired=1
wifi-desktop5-final: started=1 connected=1 requested_disconnect=1 retired=1 return_safe=1
air-http-disconnect: cycle={n} passed=1
"""


class AirHttpTest(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.directory = Path(tmp.name)
        for i in range(1, 9):
            data = bytes((31*j + j//256 + 17*i) % 256 for j in range(4096))
            (self.directory / f"edimax-{i}.bin").write_bytes(data)
        self.first = f"""desktop-home: options=srvros.storage=ram srvros.desktop-release={RELEASE} srvros.usb-network=edimax5-replug
{cycle(1)}wifi-root-reattach: waiting for Wi-Fi unplug and reinsert; workspace stays mounted
UNPLUG EDIMAX NOW
wifi-root-reattach: removed=1 port=1 slot=1
wifi-root-reattach: disabled=1 port=1 slot=1
wifi-root-reattach: enumerated=1 port=1 old_slot=1 slot=1
wifi-root-reattach-final: version=1 complete=1 phase=3 old_retired=1 new_identity=1 firmware_ep=1 network_reconnected=0
"""
        self.last = f"""workspace-log: Wi-Fi replug continuation session-a.log bytes={len(self.first)}
wifi-desktop-replug5-owner: version=1 acquired=1
wifi-desktop-replug5-firmware: version=1 slot=1 ready=1
{cycle(2)}wifi-desktop-replug5-final: version=1 complete=1 replaced=1 connections=2 disconnects=2 data_after=1 provider_retired=1 return_safe=1
air-http-final: entered=1 prepared=1 radio=1 child=1 safe=1
"""

    def analyze(self, first, last):
        (self.directory / "session-a.log").write_text(first)
        (self.directory / "exit.log").write_text(last)
        return analyze_session(self.directory, RELEASE)

    def removal_fixture(self):
        first = self.first.splitlines()[0].replace("edimax5-replug","edimax5-surprise") + """
air-http-connect: cycle=1 owner=101 generation=1
air-edimax-data: version=1 epoch=1 dhcp=1 gateway_ping=1 dns=1
UNPLUG EDIMAX NOW
air-loss-traffic: sent=12 replies=12 invited=10 elapsed_ticks=247
wifi-desktop-active-remove5-loss: version=1 slot=1 pending_tx=0 pending_rx=1 worker_stopped=1
wifi-stream5-keys: auth=1 assoc=1 m1=1 m2=1 m3=1 m4=1 activated=1 erased=1 leave=0 unsafe=1 installs=1
air-loss-detach: port=1 slot=1 disabled=1 erased=1 detached=1 owner=101 token=17 completed=17 dropped=0 faults=0
wifi-desktop5-final: started=1 connected=1 requested_disconnect=0 retired=1 return_safe=1
wifi-root-reattach: enumerated=1 port=1 old_slot=1 slot=1
"""
        last = self.last.replace(str(len(self.first)),str(len(first)),1).replace("token=20", "token=37")
        last = last.replace("air-http-connect:", "air-loss-resume: owner=102 generation=2 queued=1\nair-http-connect:")
        last = last.replace(next(line for line in last.splitlines() if line.startswith("wifi-desktop-replug5-final:")),
                            "air-loss-final: replaced=1 connected=1 data=1 disconnected=1 retired=1 safe=1 complete=1")
        return first, last

    def home_fixture(self):
        first, last = self.removal_fixture()
        first = first.replace("edimax5-surprise", "edimax5").replace(
            "air-http-connect: cycle=1 owner=101 generation=1",
            "desktop-home: starting deskd; Ctrl+Alt+Esc returns to monitor\n"
            "wifi-ui-command: role=settings action=connect result=0 generation=1")
        first = "".join(line for line in first.splitlines(keepends=True)
                        if not line.startswith(("air-loss-traffic:", "UNPLUG")))
        last = f"workspace-log: Wi-Fi replug continuation session-a.log bytes={len(first)}\n" + "".join(
            line for line in last.splitlines(keepends=True)[1:] if not line.startswith("air-http"))
        last = last.replace("wifi-encrypted5:", "wifi-ui-command: role=settings action=disconnect result=0 generation=2\nwifi-encrypted5:")
        last += """air-edimax: prepared=1 launched=1 two_cycles=1 return_safe=1
intel-desktop-pace: fast=51 fallback=0 imr=0xffffffff
intel-desktop: v=1 step=9 sessions=1 frames=50 retired=51 fault=0 bound=0 active=0 released=1
desktop-home: returned complete=yes; Home remains mounted
"""
        return first, last

    def test_home_recovery(self):
        first, last = self.home_fixture()
        def run(a,b):
            (self.directory / "session-a.log").write_text(a)
            (self.directory / "exit.log").write_text(b)
            return analyze_session(self.directory, RELEASE, home=True)
        self.assertIn("Home hot-plug", run(first, last))
        for old,new in (("owner=102","owner=101"), ("queued=1","queued=0"), ("generation=2","generation=1"),
                        ("fallback=0","fallback=1"), ("frames=50","frames=51"), ("action=disconnect","action=connect"),
                        ("complete=yes","complete=no"), ("safe=1","safe=0")):
            with self.subTest(old=old), self.assertRaises(ValueError):
                run(first, last.replace(old,new))
        with self.assertRaisesRegex(ValueError, "Settings"):
            run(first, last + "wifi-ui-command: role=settings action=connect result=0 generation=2\n")

    def test_home_unplug_after_reconnect(self):
        first, last = self.home_fixture()
        initial = "".join(line for line in cycle(1).splitlines(keepends=True)
                          if not line.startswith(("air-http", "wifi-desktop5-final")))
        initial = initial.replace("wifi-encrypted5:", "wifi-ui-command: role=settings action=disconnect result=0 generation=1\nwifi-encrypted5:")
        initial += "wifi-ui-command: role=settings action=connect result=0 generation=2\n"
        first = first.replace("air-edimax-data: version=1 epoch=1", initial+"air-edimax-data: version=1 epoch=2")
        last = last.replace("generation=2", "generation=3").replace("epoch=2", "epoch=3")

        def run(a, b):
            (self.directory / "session-a.log").write_text(a)
            (self.directory / "exit.log").write_text(f"workspace-log: Wi-Fi replug continuation session-a.log bytes={len(a)}\n"
                                                   + b.split("\n", 1)[1])
            return analyze_session(self.directory, RELEASE, home=True)

        self.assertIn("connection 2", run(first, last))
        for old,new in (("token=17","token=10"),("completed=10","completed=9"),("leave=1","leave=0"),
                        ("epoch=2","epoch=1"),("generation=3","generation=2"),("epoch=3","epoch=2"),
                        ("action=disconnect","action=connect"),("queued=1","queued=0")):
            with self.subTest(old=old), self.assertRaises(ValueError):
                run(first.replace(old,new), last.replace(old,new))

    def test_retired_without_replacement(self):
        (self.directory / "exit.log").write_text("air-edimax-data: epoch=1\nair-edimax-data: epoch=2\n"
            "wifi-desktop-active-remove5-close: version=1 disabled=1 keys_erased=1 provider_retired=1 dma_retained=1\n")
        with self.assertRaisesRegex(ValueError, "USB loss on connection 2"):
            analyze_session(self.directory, RELEASE, home=True)

    def test_live_removal(self):
        first, last = self.removal_fixture()
        def run(a,b):
            (self.directory / "session-a.log").write_text(a)
            (self.directory / "exit.log").write_text(b)
            return analyze_session(self.directory, RELEASE, surprise=True)
        self.assertIn("active unplug", run(first,last))
        resume = next(line for line in last.splitlines(keepends=True) if line.startswith("air-loss-resume:"))
        with self.assertRaisesRegex(ValueError, "Out-of-order"):
            run(first, last.replace(resume, "") + resume)
        for old,new in (("invited=10","invited=12"),("worker_stopped=1","worker_stopped=0"),
                        ("leave=0","leave=1"),("disabled=1","disabled=0"),("detached=1","detached=0"),
                        ("queued=1","queued=0"),("owner=102","owner=101"),("token=37","token=38"),
                        ("requested_disconnect=0","requested_disconnect=1"),("port=1","port=2")):
            with self.subTest(old=old),self.assertRaises(ValueError):
                run(first.replace(old,new), last.replace(old,new))

    def test_ok(self):
        self.assertIn("8 verified files", self.analyze(self.first, self.last))

    def test_new_slot(self):
        first = self.first.replace("old_slot=1 slot=1", "old_slot=1 slot=9")
        with self.assertRaisesRegex(ValueError, "firmware slot"):
            self.analyze(first, self.last)
        self.analyze(first, self.last.replace("slot=1 ready", "slot=9 ready"))

    def test_bad_order(self):
        lines = self.first.splitlines(keepends=True)
        prompt = lines.index("UNPLUG EDIMAX NOW\n")
        lines[prompt], lines[prompt+1] = lines[prompt+1], lines[prompt]
        with self.assertRaisesRegex(ValueError, "out-of-order"):
            self.analyze("".join(lines), self.last)

    def test_reject(self):
        for old, new in (("bytes=", "bytes=8"), ("edimax5-replug", "edimax5-wrongx"),
                         ("status=200", "status=404"), ("end_us=35050000", "end_us=34050000"),
                         ("start_us=35000000 end_us=35050000", "start_us=34000000 end_us=34050000"),
                         ("index=5", "index=6"), ("owner=102", "owner=101"),
                         ("disabled=1 port=1 slot=1", "disabled=1 port=1 slot=2"),
                         ("enumerated=1 port=1", "enumerated=1 port=2"),
                         ("old_slot=1", "old_slot=2"),
                         ("acquired=1", "acquired=0"), ("reopened=1", "reopened=0"),
                         ("released=12", "released=11"), ("safe=1", "safe=0"),
                         ("old_retired=1", "old_retired=0"), ("tcp_idle=1", "tcp_idle=0"),
                         ("completed=20", "completed=10"), ("erased=1", "erased=0"),
                         ("gateway_ping=1", "gateway_ping=0"), ("child=1", "child=1 child=1")):
            with self.subTest(old=old), self.assertRaises(ValueError):
                self.analyze(self.first.replace(old, new), self.last.replace(old, new))

    def test_bad_sample(self):
        sample = self.directory / "edimax-8.bin"
        sample.write_bytes(bytes(4096))
        with self.assertRaisesRegex(ValueError, "edimax-8"):
            self.analyze(self.first, self.last)
        sample.unlink()
        with self.assertRaisesRegex(ValueError, "edimax-8"):
            self.analyze(self.first, self.last)

    def test_before_connect(self):
        (self.directory / "exit.log").write_text("""wifi-rf-table-value: index=4 address=0x80000005 expected=0 observed=72
wifi-rf-table-value: index=5 address=0x80000006 expected=65 observed=57
wifi-rf-table-value: index=6 address=0x80000007 expected=0 observed=0
air-edimax-idle: attempted=0 writes=0 verified=0 complete=0
""")
        with self.assertRaisesRegex(ValueError, "before Connect after 0 idle writes, RF0:5..7=48 39 00"):
            analyze_session(self.directory, RELEASE, surprise=True)

    def test_before_replug(self):
        (self.directory / "exit.log").write_text(self.first.replace("status=200", "status=503"))
        with self.assertRaisesRegex(ValueError, "Request 1 status=503"):
            analyze_session(self.directory, RELEASE)


if __name__ == "__main__":
    unittest.main()
