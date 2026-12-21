import tempfile
import unittest
from pathlib import Path
from air61_home_report import report, review, verify_reload


START = """air-bcm4360: board=air61 mode=profiles
air-bcm4360-checkpoint: phase=detached clean=1 retired=1
air61-wifi: attached=1 armed=1
deskd: screenshot saved status=0 path=/work/srvros-work/Screenshots/fixture.bmp
workspace-log: snapshot=session-a.log monotonic_us=19000 total_before=1000
"""
END = """workspace-log: durable snapshot=session-a.log monotonic_us=19000
desktop-battery-source: reads=100 first_ac=1 last_ac=1 changes=2
desktop-battery-dim: dims=1 shortest_us=60000001 input_restores=1
air61-runtime: samples=12 last_minutes=137 last_mw=11000 active=0
air61-home-save: committed=1 finished=1 discarded=0 dirty=0 gateway_started=1 gateway_passed=1
air61-keys: down=1 lower=1 raise=1 baseline=1 match=1 stopped=1 peak=255 errors=0 final=0
air61-keyboard: slider=1 off=1
air61-panel: dims=1 restores=1 restored=1 errors=0
air-bcm4360: exit_connected=1 epoch=1 stopped=1 cleared=1 retired=1
air-bcm4360: profiles=1 saves=0 forgets=0 scans=0 auto=1 losses=0 error=0
air-bcm4360-result: match=1 phase=home-complete retired=1 ready=1
hsw-session: latches=100 late=0
laptop-capture: completed=yes
"""


class HomeReport(unittest.TestCase):
    def test_lost_startup_and_unexercised_keyboard(self):
        with tempfile.TemporaryDirectory() as tmp:
            folder = Path(tmp)
            (folder / "boot.log").write_text("srvros.air61-wifi=profiles\n")
            (folder / "session-a.log").write_text(START[START.index("deskd:"):])
            (folder / "exit.log").write_text(END.replace("baseline=1", "baseline=0"))
            result, issues = review(folder, True)
            self.assertEqual(issues, ["Missing Wi-Fi startup", "Review keyboard handback"])
            self.assertEqual(result["latches"], 100)
            with self.assertRaises(ValueError):
                report(folder, True)

    def test_appearance_requires_reload_before_edits(self):
        with tempfile.TemporaryDirectory() as tmp:
            first, second = Path(tmp) / "a", Path(tmp) / "b"
            first.mkdir()
            second.mkdir()
            boot = "srvros.workspace-volume=12345678 srvros.desktop-release=1234567890abcdef"
            for folder in (first, second):
                (folder / "boot.log").write_text(boot)
            row = "air61-appearance: loaded=1 initial_accent=1 initial_wallpaper=1 accent=1 wallpaper=1"
            (first / "exit.log").write_text(END + row.replace("initial_accent=1", "initial_accent=0"))
            (second / "exit.log").write_text(END + row)
            verify_reload(first, second)
            with self.assertRaises(ValueError):
                verify_reload(first, first)
            (second / "boot.log").write_text(boot.replace("abcdef", "fedcba"))
            with self.assertRaises(ValueError):
                verify_reload(first, second)
            (second / "boot.log").write_text(boot)
            for field in ("loaded", "initial_accent", "initial_wallpaper", "finished"):
                with self.subTest(field=field), self.assertRaises(ValueError):
                    (second / "exit.log").write_text((END + row).replace(field + "=1", field + "=0"))
                    verify_reload(first, second)

    def test_rolled_log(self):
        with tempfile.TemporaryDirectory() as tmp:
            folder = Path(tmp)
            (folder / "boot.log").write_text("srvros.air61-wifi=profiles\n")
            (folder / "session-a.log").write_text(START)
            end = folder / "exit.log"
            end.write_text(END)
            result = report(folder, True)
            self.assertEqual(result["last_minutes"], 137)
            self.assertNotIn("fixture.bmp", str(result))
            for ok, bad in [("19000", "19001"), ("completed=yes", "completed=no"),
                            ("finished=1", "finished=0"), ("discarded=0", "discarded=1"),
                            ("restores=1 restored", "restores=0 restored"),
                            ("60000001", "59999999"), ("gateway_passed=1", "gateway_passed=0"),
                            ("active=0", "active=1"), ("auto=1", "auto=0"), ("lower=1", "lower=0")]:
                with self.subTest(change=bad), self.assertRaises(ValueError):
                    end.write_text(END.replace(ok,bad))
                    report(folder, True)
