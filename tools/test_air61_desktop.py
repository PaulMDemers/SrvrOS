import re
import subprocess
import unittest

import hardware_boot as boot
from hardware_haswell_backing import desktop_home_observation, desktop_service_observation, desktop_window_observation, desktop_trackpad_observation, desktop_drag_timing, wake_observation


class DesktopTests(unittest.TestCase):
    def test_home_register_windows(self):
        # The VM lacks this chipset and refuses before mapping HPTC.
        def page(source, name):
            match = re.search(r"^#define " + name + r" (0x[0-9a-fA-F]+)ull$",
                              (boot.ROOT / source).read_text(), re.M)
            self.assertIsNotNone(match, name)
            address = int(match[1], 16)
            self.assertEqual(address % 4096, 0)
            return address

        hptc = page("ports/srvros/uacpi/runtime/battery_native_platform.c", "HPTC_VA")
        graphics = [page("kernel/diagnostics/platform_audit.c", name)
                    for name in ("GFX_VA", "WELL_VA")]
        self.assertNotEqual(*graphics)
        for address in graphics:
            self.assertFalse(hptc - 0x3000 <= address <= hptc)

    def capture(self, fault):
        return subprocess.check_output([boot.ROOT / "build/tests/air61-desktop-adapter",
                                        "opregion", str(fault)], text=True)

    def test_interactive_session(self):
        adapter = boot.ROOT / "build/tests/air61-desktop-adapter"
        log = subprocess.check_output([adapter, "opregion", "0", "session"], text=True)
        self.assertIn("frames=2003 exited=1 clean=1", log)
        self.assertIn("released=1 restored=1", log)
        self.assertIn("display_writes=2004 ggtt_writes=4224", log)
        self.assertEqual(log.count("hsw-flip: n="), 8)
        self.assertIn("hsw-flip: n=2003 ", log)

    def test_profile(self):
        version = "ram-usb-v18-hsw-laptop-probe-1234abcd-auto-return"
        config = boot.limine_config("a"*16, version)
        self.assertIn("srvros.hsw-bind=two-private srvros.hsw-flip=desktop-and-return",config)
        self.assertNotIn("pattern-and-return", config)
        drag = boot.limine_config("a"*16,version.replace("v18-", "v19-"))
        self.assertIn("srvros.hsw-client=drag srvros.trackpad=gestures",drag)
        self.assertNotIn("srvros.hsw-client=drag",config)
        with self.assertRaises(ValueError):
            boot.stage(laptop_probe_volume="1234abcd",haswell_drag=True)
        for single in (True, False):
            with self.assertRaises(ValueError):
                boot.stage(laptop_probe_volume="1234abcd",haswell_desktop=True,haswell_flip_once=single)

    def test_sustained(self):
        version = "ram-usb-v20-hsw-laptop-probe-1234abcd-auto-return"
        self.assertIn("srvros.hsw-services=system", boot.limine_config("a"*16, version))
        self.assertNotIn("hsw-services", boot.limine_config("a"*16, version.replace("v20-", "v19-")))
        with self.assertRaises(ValueError):
            boot.stage(laptop_probe_volume="1234abcd", haswell_sustained=True)
        text = subprocess.check_output([boot.ROOT / "build/tests/air61-desktop-adapter",
                                        "opregion", "0", "sustained"], text=True)
        text = text.replace("watch the moving Type study window, no input needed",
                            "click the title bar, drag left and right, release")
        text = text.replace("one temporary kernel wake request, no input required",
                            "wait for the window before dragging")
        system = """air61-system: pid=1 services=3 ready=1 start_us=1000000
workspace-cost: version=3 name=session-a.log start_us=10000000 end_us=10062000 bytes=30000 write_us=60000 failures=0 ok=1 valid=1
air61-auto: moves=760 first_us=3000000 last_us=16000000 slow=1 max_us=82000 gap_end_us=10070000
air61-system-end: services=3 retired=1 end_us=16500000
"""
        self.assertEqual(wake_observation(system+text)["display_writes"],901)
        self.assertEqual(desktop_service_observation(system)["saves"],[[10000000,10062000]])
        with self.assertRaises(ValueError):
            wake_observation(text)
        for old,new in (("retired=1","retired=0"),("services=3","services=1"),("valid=1","valid=0"),
                        ("first_us=3000000","first_us=11000000"),("slow=1","slow=0"),
                        ("end_us=10062000","end_us=20000000"),("name=session-a","name=boot")):
            with self.assertRaises(ValueError):
                desktop_service_observation(system.replace(old,new))

    def test_home(self):
        version = "ram-usb-v21-hsw-laptop-probe-1234abcd-auto-return"
        self.assertIn("srvros.hsw-session=home",boot.limine_config("a"*16,version))
        self.assertNotIn("hsw-session",boot.limine_config("a"*16,version.replace("v21-","v20-")))
        with self.assertRaises(ValueError):
            boot.stage(laptop_probe_volume="1234abcd",haswell_home=True)
        text = subprocess.check_output([boot.ROOT / "build/tests/air61-desktop-adapter",
                                        "opregion","0","home"],text=True)
        text = text.replace("watch the moving Type study window, no input needed",
                            "click the title bar, drag left and right, release")
        text = text.replace("one temporary kernel wake request, no input required",
                            "wait for the window before dragging")
        home = """air61-system: pid=1 services=3 ready=1 start_us=1000000
deskd: opened pid=7 window=0 id=1 parent=0
air61-home-ready: x=20 y=50 width=640 height=480
workspace-present: retries=10 forced=0
workspace-cost: version=3 name=session-a.log start_us=10000000 end_us=10062000 bytes=30000 write_us=60000 failures=0 ok=1 valid=1
desktop-drag-range: first=12 last=109 moves=98 first_us=3000000 last_us=9000000
air61-home: frames=127 moves=98 drops=1 buttons=0 elapsed_us=14525000
deskd: child-exit pid=7 status=0 tick=1552
deskd: exited frames=127 fb_bytes=93000000
air61-system-end: services=3 retired=1 end_us=16500000
"""
        self.assertEqual(desktop_home_observation(home)["retries"], [10])
        self.assertFalse(desktop_home_observation(home)["save_overlaps_drag"])
        self.assertTrue(desktop_home_observation(home.replace("last_us=9000000","last_us=10500000"))["save_overlaps_drag"])
        native = ("air61-input: ready=1 slot=7\n"+home+
                  "air61-input-end: ready=1 slot=7 motion=100 buttons=2 errors=0 malformed=0 overflows=0")
        self.assertEqual(desktop_trackpad_observation(native)["drops"],1)
        with self.assertRaises(ValueError):
            desktop_trackpad_observation(native.replace("buttons=2","buttons=1"))
        self.assertEqual(wake_observation(home+text)["display_writes"],128)
        for before,after in (("retries=10","retries=41"),("forced=0","forced=1"),
                             ("status=0","status=143"),("drops=1","drops=0"),("buttons=0","buttons=1"),
                             ("exited frames=127","exited frames=126")):
            with self.assertRaises(ValueError):
                desktop_home_observation(home.replace(before,after))

    def test_desktop(self):
        text = self.capture(0)
        result = wake_observation(text)
        self.assertTrue(result["motion"]["desktop"])
        self.assertTrue(result["motion"]["window_trial"])
        drag = text.replace("watch the moving Type study window, no input needed",
                            "click the title bar, drag left and right, release")
        with self.assertRaises(ValueError):
            wake_observation(drag)
        drag = drag.replace("one temporary kernel wake request, no input required",
                            "wait for the window before dragging")
        self.assertTrue(wake_observation(drag)["motion"]["drag_trial"])
        cursor = text.replace("watch the moving Type study window","watch the desktop pointer sweep")
        self.assertNotIn("window_trial",wake_observation(cursor)["motion"])
        self.assertTrue(result["motion"]["consecutive"])
        self.assertEqual(result["display_writes"],181)
        self.assertEqual(result["ggtt_writes"],4224)
        self.assertEqual(result["motion"]["missed_refreshes"],0)
        self.assertFalse(result["hardware_authority"])
        late = text.replace("first=280 latch=281 last=284","first=281 latch=282 last=285")
        self.assertEqual(wake_observation(late)["motion"]["missed_refreshes"],1)
        for before,after in (("n=90 first=190","n=90 first=189"),("n=91 ","n=90 "),
                             ("clean=1","clean=0"),("exited=1","exited=0"),("v=7 stage","v=6 stage"),("retained=3","retained=1"),
                             ("second=343932928","second=335544320"),("guards=1","guards=0"),
                             ("released=0 gpu_writes","released=1 gpu_writes")):
            self.assertIn(before,text)
            with self.assertRaises(ValueError):
                wake_observation(text.replace(before,after))

    def test_window_client(self):
        text = """deskd: opened pid=3 window=0 id=1 parent=0
deskd: child-exit pid=3 status=0 tick=606
air61-window: frames=180 moves=179 reaped=1 errors=0
deskd: exited frames=180 fb_bytes=168000000"""
        self.assertEqual(desktop_window_observation(text)["moves"],179)
        for before,after in (("pid=3 status=0","pid=4 status=0"), ("moves=179","moves=178"),
                             ("reaped=1","reaped=0"), ("168000000","4522848"),
                             ("status=0","status=1")):
            with self.assertRaises(ValueError):
                desktop_window_observation(text.replace(before,after))
        with self.assertRaises(ValueError):
            desktop_window_observation(text+"\n"+text)

    def test_native_drag(self):
        text = """air61-input: ready=1 slot=6
deskd: opened pid=3 window=0 id=1 parent=0
air61-drag-ready: click, drag left and right, then release
deskd: child-exit pid=3 status=0 tick=606
air61-drag: frames=180 moves=23 releases=1 reaped=1 errors=0
deskd: exited frames=180 fb_bytes=27337472
air61-input-end: ready=1 slot=6 motion=30 buttons=2 errors=0 malformed=0 overflows=0"""
        self.assertEqual(desktop_trackpad_observation(text)["moves"],23)
        cue = "air61-cue: prompt_frame=19 release_frame=70 buttons=0"
        prompted = text.replace("air61-drag: ", cue+"\nair61-drag: ")
        observation = desktop_trackpad_observation(prompted)
        self.assertEqual((observation["prompt_frame"], observation["release_frame"]), (19,70))
        for before, after in (("prompt_frame=19","prompt_frame=0"),("release_frame=70","release_frame=19"),
                              ("release_frame=70","release_frame=181"),("buttons=0","buttons=1"),
                              (cue,cue+"\n"+cue), ("moves=23","moves=7")):
            with self.assertRaises(ValueError):
                desktop_trackpad_observation(prompted.replace(before,after))
        for old,new in (("motion=30","motion=0"),("buttons=2","buttons=1"),("moves=23","moves=0"),
                        ("releases=1","releases=0"),("slot=6 motion","slot=5 motion"),
                        ("overflows=0","overflows=1"),("malformed=0","malformed=1")):
            with self.assertRaises(ValueError):
                desktop_trackpad_observation(text.replace(old,new))
        with self.assertRaises(ValueError):
            desktop_trackpad_observation("air61-fixture: RAM only\n"+text)

    def test_partial_drag_timing(self):
        text = """desktop-drag-trace: requests=180 ranges=1 stalls=42 dropped=0
air61-drag: frames=180 moves=85 releases=0 reaped=1 errors=0
air61-service: checkpoints=360
input-timing: queue-oldest count=0 mean_us=0 max_us=0
air61-input-end: ready=1 slot=7 motion=148 buttons=1 errors=0 malformed=0 overflows=0
"""
        for key in ("queue-oldest", "queue-latest", "contact-dispatch-gap", "dispatch-to-rearm"):
            text += f"input-timing: {key} count=85 mean_us=700 max_us=1300\n"
        timing = desktop_drag_timing(text)
        self.assertEqual(timing["releases"],0)
        self.assertEqual(timing["movement_gaps_over_25ms"],42)
        self.assertEqual(timing["queue-oldest"]["count"],85)
        for old,new in (("checkpoints=360","checkpoints=359"),("mean_us=700","mean_us=1400"),
                        ("requests=180","requests=179"),("stalls=42","stalls=90")):
            with self.assertRaises(ValueError):
                desktop_drag_timing(text.replace(old,new))

    def test_early_exit(self):
        text = self.capture(11)
        self.assertIn("frames=0 exited=0 clean=1",text)
        self.assertIn("stage=client-incomplete maps=16 retired=16 uncertain=0",text)
        self.assertIn("restored=2112 invalidations=2 checked=1 retained=3 display_writes=0",text)
        self.assertNotIn("completed=yes",text)
        text = self.capture(10)
        self.assertIn("stage=client-incomplete",text)
        self.assertIn("frames=3 exited=1 clean=1",text)
        self.assertIn("bound=2112 restored=2112 invalidations=2",text)
        self.assertNotIn("completed=yes",text)
        with self.assertRaises(ValueError):
            wake_observation(text)

    def test_no_unbind_on_fault(self):
        for fault in (*range(1,10),12,13):
            text = self.capture(fault)
            self.assertNotIn("completed=yes",text)
            self.assertIn("bound=2112 restored=0 invalidations=1",text)
            self.assertIn("retired=0 uncertain=1 writes=1",text)
