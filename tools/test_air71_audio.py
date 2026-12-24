import re
import subprocess
import tempfile
import unittest
from pathlib import Path

from air71_audio import audio_result, pch_samples


class AudioTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        root = Path(__file__).resolve().parents[1]
        with tempfile.TemporaryDirectory() as tmp:
            exe = Path(tmp) / "audio"
            subprocess.run(["cc", "-std=c11", "-Wall", "-Wextra", "-Werror", "-O2",
                            "-Ikernel/include", "-Ishared/include", "tools/test_air71_audio.c",
                            "-o", exe], cwd=root, check=True)
            log = subprocess.check_output([exe], text=True)
        cls.cases = re.split(r"mode=[0-9]+\n", log)[1:]

    def test_clean(self):
        result = pch_samples(self.cases[0].splitlines())
        self.assertTrue(result["stable"])
        self.assertTrue(result["bus_master"])
        self.assertFalse(result["samples"][0]["dma_enabled"])
        self.assertFalse(result["d3_authorized"])

    def test_refusals(self):
        for n in (1, 2, 3, 4, 5, 6, 7, 11):
            data = dict.fromkeys(("boot.log", "exit.log"), self.cases[n].encode())
            self.assertFalse(audio_result(data)["complete"])
        self.assertEqual(self.cases[8], "")  # failed unmap must halt

    def test_controls(self):
        reset = pch_samples(self.cases[9].splitlines())
        self.assertIsNone(reset["samples"][1]["dma_enabled"])
        running = pch_samples(self.cases[10].splitlines())
        self.assertTrue(running["samples"][1]["dma_enabled"])
        self.assertFalse(running["d3_authorized"])

    def test_corruption(self):
        for a, b in (("run=0", "run=256"), ("streams=8", "streams=7"),
                     ("9001000", "9000010"), ("ctrl=1", "ctrl=0"),
                     ("retired=1", "retired=0"), ("n=1", "n=0")):
            with self.subTest(a=a), self.assertRaises(ValueError):
                pch_samples(self.cases[0].replace(a, b).splitlines())
        with self.assertRaises(ValueError):
            audio_result({"boot.log": self.cases[0].encode(), "exit.log": b""})
        with self.assertRaises(ValueError):
            audio_result(dict.fromkeys(("boot.log", "exit.log"), self.cases[0].encode()))


class LinkTests(unittest.TestCase):
    def test_link(self):
        from air71_audio import link_result
        root = Path(__file__).resolve().parents[1]
        with tempfile.TemporaryDirectory() as tmp:
            exe = Path(tmp) / "link"
            subprocess.run(["cc", "-std=c11", "-Wall", "-Wextra", "-Werror", "-O2",
                            "-Ikernel/include", "-Ishared/include", "-DSRVROS_AIR71_PCH", "-DTEST_LINK",
                            "tools/test_air71_audio.c", "-o", exe], cwd=root, check=True)
            rows = subprocess.check_output([exe], text=True).splitlines()
        from air71_audio import response_result
        for start in (0, 7, 14, 21):
            group = rows[start:start+7]
            pch = pch_samples([group[0], group[1], group[4]])
            logs = dict.fromkeys(("boot.log", "exit.log"), "\n".join(group).encode())
            link = link_result(logs, pch)
            response = response_result(logs, pch, link)
            self.assertEqual(response["captured"], start == 0)
            self.assertEqual(response["codec_power"], "unknown")
            for r in response["samples"]:
                if start:
                    self.assertEqual((r["command"], r["response"]), (0, 0))
                else:
                    self.assertEqual((r["node"], r["verb12"], r["response"]), (1, 0xf05, 51))
            for old, new in [(b"observed=1", b"observed=0"), (b"response=51", b"response=4294967296"),
                             (b"corbsize=66", b"corbsize=255"), (b"response: n=1", b"response: n=0"),
                             (b"observed=0", b"observed=1")]:
                if old in logs["boot.log"]:
                    with self.assertRaises(ValueError):
                        response_result(dict.fromkeys(logs, logs["boot.log"].replace(old, new)), pch, link)
            if not start:
                changed = logs["boot.log"].replace(b"response=51", b"response=50", 1)
                self.assertFalse(response_result(dict.fromkeys(logs, changed), pch, link)["captured"])
            with self.assertRaises(ValueError):
                response_result({**logs, "exit.log": b""}, pch, link)
        rows = [r for r in rows[:7] if not r.startswith("air71-response:")] + rows[28:]
        self.assertEqual(rows[5:], ["air71-audio: v=1 refused=4 writes=0"] * 2)
        audio = pch_samples([rows[0], rows[1], rows[3]])
        raw = "\n".join(rows[:5]).encode()
        data = dict.fromkeys(("boot.log", "exit.log"), raw)
        result = link_result(data, audio)
        self.assertTrue(result["stable"])
        self.assertFalse(result["d3_authorized"])
        for s in result["samples"]:
            self.assertTrue(s["pme_d3hot"] and s["response_valid"])
            for k in ("enabled_events", "bases", "status", "buffers", "tags", "formats"):
                self.assertEqual(s[k], 1)
        changed = raw.replace(b"state=3", b"state=2", 1)
        self.assertFalse(link_result(dict.fromkeys(data, changed), audio)["stable"])
        with self.assertRaises(ValueError):
            link_result({**data, "exit.log": changed}, audio)
        for old, new in [(b"pmcsr=8", b"pmcsr=11"), (b"tags=1", b"tags=256"),
                         (b"link: n=0", b"link: n=1"), (b"state=3", b"state=65535")]:
            with self.assertRaises(ValueError):
                link_result(dict.fromkeys(data, raw.replace(old, new)), audio)


class CodecTest(unittest.TestCase):
    def test_live_codec(self):
        from air71_audio import codec_result, link_result, response_result
        root = Path(__file__).resolve().parents[1]
        with tempfile.TemporaryDirectory() as tmp:
            exe = Path(tmp) / "codec"
            subprocess.run(["cc", "-std=c11", "-Wall", "-Wextra", "-Werror", "-O2",
                            "-Ikernel/include", "-Ishared/include", "-DTEST_CODEC", "-DSRVROS_AIR71_PCH",
                            "-DSRVROS_AIR71_CODEC", "tools/test_air71_audio.c", "-o", exe], cwd=root, check=True)
            log = subprocess.check_output([exe]).split(b"case=21")[0]
        data = dict.fromkeys(("boot.log", "exit.log"), log)
        pch = pch_samples([s for s in log.decode().splitlines() if s.startswith("air71-audio:")])
        link = link_result(data, pch)
        response = response_result(data, pch, link)
        result = codec_result(data, link, response)
        self.assertTrue(result["stable"])
        self.assertEqual(result["afg"]["samples"][0]["actual"], 0)
        self.assertEqual(len(result["widgets"]), 23)
        self.assertFalse(result["d3_authorized"])
        for old, new in ((b"gets=90", b"gets=89"), (b"d3=0", b"d3=1"), (b"node=4 ", b"node=5 "),
                         (b"first=51", b"first=256"), (b"first=51", b"first=80")):
            with self.assertRaises(ValueError):
                codec_result(dict.fromkeys(data, log.replace(old, new)), link, response)
        changed = log.replace(b"second=0", b"second=48")
        with self.assertRaises(ValueError):
            codec_result(dict(data, **{"exit.log": changed}), link, response)
        self.assertFalse(codec_result(dict.fromkeys(data, changed), link, response)["stable"])
        with self.assertRaises(ValueError):
            codec_result(data, link, dict(response, captured=False))


class RoutesTest(unittest.TestCase):
    def test_coordinated_d3hot(self):
        from air71_audio import d3_result
        root = Path(__file__).resolve().parents[1]
        with tempfile.TemporaryDirectory() as tmp:
            exe = Path(tmp) / "audio"
            def run(source, *flags):
                subprocess.run(["cc", "-std=c11", "-Wall", "-Wextra", "-Werror", "-O2",
                                "-Ikernel/include", "-Ishared/include", *flags, source,
                                "-o", exe], cwd=root, check=True)
                return subprocess.check_output([exe])
            sequence = run("tools/test_air71_d3idle.c").splitlines()[:4]
            power = run("tools/test_air71_audio.c", "-DTEST_CODEC", "-DSRVROS_AIR71_PCH",
                        "-DSRVROS_AIR71_D3IDLE", "-DSRVROS_AIR71_D3HOT", "-DSRVROS_AIR71_PREACK",
                        "-DSRVROS_AIR71_CRST", "-DSRVROS_AIR71_RESTART", "-DSRVROS_AIR71_CODEC",
                        "-DSRVROS_AIR71_ROUTES").split(b"case=62")[0]
        log = power.replace(b" c2=0 c3=0", b" c2=15000000 c3=0") + b"\n".join(sequence) + b"\n"

        def check(first, second):
            return d3_result({"boot.log": first, "exit.log": second}, 1100, coordinated=True)
        result = check(log, log)
        self.assertFalse(result["bsp_awake"])
        self.assertEqual([w["c2_percent"] for w in result["coordinated"]["waits"]], [93.75]*3)
        for old, new in [(b"seq=34", b"seq=33"), (b"hint=50", b"hint=16"),
                         (b"backup=0", b"backup=1"), (b"peers=1", b"peers=0"),
                         (b"p3=0", b"p3=100"), (b"age=27000", b"age=10000"),
                         (b"edges=3", b"edges=2"), (b"clean=1", b"clean=0")]:
            bad = log.replace(old, new)
            with self.assertRaises(ValueError):
                check(bad, bad)
            with self.assertRaises(ValueError):
                check(log, bad)

    def test_isolated_d3hot(self):
        from air71_audio import crst_result, preack_result, d3_result
        root = Path(__file__).resolve().parents[1]
        with tempfile.TemporaryDirectory() as tmp:
            exe = Path(tmp) / "routes"
            subprocess.run(["cc", "-std=c11", "-Wall", "-Wextra", "-Werror", "-O2",
                            "-Ikernel/include", "-Ishared/include", "-DTEST_CODEC", "-DSRVROS_AIR71_PCH",
                            "-DSRVROS_AIR71_D3HOT", "-DSRVROS_AIR71_PREACK", "-DSRVROS_AIR71_CRST", "-DSRVROS_AIR71_RESTART", "-DSRVROS_AIR71_CODEC", "-DSRVROS_AIR71_ROUTES", "tools/test_air71_audio.c",
                            "-o", exe], cwd=root, check=True)
            logs = re.split(rb"case=[0-9]+\n", subprocess.check_output([exe]))[1:]

        def check(log, other=None):
            pair = {"boot.log": log, "exit.log": log if other is None else other}
            low = crst_result(pair, timed=True)["low_us"]
            preack_result(pair, low, bounded=True)
            return d3_result(pair, low)

        for i, log in enumerate(logs):
            if i in (0, 7, 22, 28):
                self.assertEqual(check(log)["reset_hold_us"], 55100)
            else:
                with self.assertRaises(ValueError):
                    check(log)
        for old, new in [(b"pm=11", b"pm=8"), (b"stores=2", b"stores=3"),
                         (b"held=55100", b"held=55099"), (b"in=12000", b"in=11999"),
                         (b"out=12000", b"out=20000"), (b"c3=0", b"c3=16000001")]:
            bad = logs[0].replace(old, new)
            with self.assertRaises(ValueError):
                check(bad)
            with self.assertRaises(ValueError):
                check(logs[0], bad)

    def test_pre_reset_ack(self):
        from air71_audio import crst_result, preack_result
        root = Path(__file__).resolve().parents[1]
        with tempfile.TemporaryDirectory() as tmp:
            exe = Path(tmp) / "routes"
            subprocess.run(["cc", "-std=c11", "-Wall", "-Wextra", "-Werror", "-O2",
                            "-Ikernel/include", "-Ishared/include", "-DTEST_CODEC", "-DSRVROS_AIR71_PCH",
                            "-DSRVROS_AIR71_PREACK", "-DSRVROS_AIR71_CRST", "-DSRVROS_AIR71_RESTART", "-DSRVROS_AIR71_CODEC", "-DSRVROS_AIR71_ROUTES", "tools/test_air71_audio.c",
                            "-o", exe], cwd=root, check=True)
            logs = re.split(rb"case=[0-9]+\n", subprocess.check_output([exe]))[1:]

        def check(log, other=None):
            pair = {"boot.log": log, "exit.log": log if other is None else other}
            return preack_result(pair, crst_result(pair, timed=True)["low_us"], bounded=True)

        settled = logs[28]
        self.assertEqual(check(settled)["clear_intervals_us"][0], [160, 160])
        self.assertEqual(check(logs[0])["clear_intervals_us"], [])
        for old, new in [(b"160..160", b"160..501"), (b"250..250", b"250..510"),
                         (b"4000..4000", b"4000..5001"), (b"us  STATESTS=0", b"us  STATESTS=1"),
                         (b"samples=6", b"samples=5"), (b"after=1 release", b"after=0 release")]:
            damaged = settled.replace(old, new)
            with self.assertRaises(ValueError):
                check(damaged)
            with self.assertRaises(ValueError):
                check(settled, damaged)
        delayed = logs[22]
        timing = crst_result({"boot.log": delayed, "exit.log": delayed}, timed=True)["widget_timing"]
        self.assertEqual(timing["confirmed_us"], 7180)
        self.assertEqual(timing["recovery"][6], dict(last_d3=[3040, 3050], first_d0=[4070, 4080]))
        for old, new in [(b"3030,3040,0", b"3029,3040,0"), (b"5090,5100,0", b"5090,5100,48"),
                         (b"commands=526", b"commands=525"), (b"i=5 ", b"i=6 ")]:
            damaged = delayed.replace(old, new)
            with self.assertRaises(ValueError):
                check(damaged)
            with self.assertRaises(ValueError):
                check(delayed, damaged)
        for i, log in enumerate(logs):
            if i in (0, 7, 22, 28):
                self.assertEqual(check(log)["during_reset"], 0)
            else:
                with self.assertRaises(ValueError):
                    check(log)
        good = logs[0]
        for old, new in [(b"high=0", b"high=1"), (b"held=0", b"held=unread"),
                         (b"air71-preack:", b"old:"), (b"ack=1 after", b"ack=0 after")]:
            bad = good.replace(old, new)
            with self.assertRaises(ValueError):
                check(bad)
            with self.assertRaises(ValueError):
                check(good, bad)

    def test_link_reset(self):
        from air71_audio import crst_result
        root = Path(__file__).resolve().parents[1]
        with tempfile.TemporaryDirectory() as tmp:
            exe = Path(tmp) / "routes"
            subprocess.run(["cc", "-std=c11", "-Wall", "-Wextra", "-Werror", "-O2",
                            "-Ikernel/include", "-Ishared/include", "-DTEST_CODEC", "-DSRVROS_AIR71_PCH",
                            "-DSRVROS_AIR71_CRST", "-DSRVROS_AIR71_RESTART", "-DSRVROS_AIR71_CODEC", "-DSRVROS_AIR71_ROUTES", "tools/test_air71_audio.c",
                            "-o", exe], cwd=root, check=True)
            logs = re.split(rb"case=[0-9]+\n", subprocess.check_output([exe]))[1:]

        def check(log, other=None):
            return crst_result({"boot.log": log, "exit.log": log if other is None else other})

        good = logs[0]
        from air71_audio import audio_progress, reset_stage2
        pair = {"boot.log": good, "exit.log": good}
        self.assertTrue(reset_stage2(pair, check(good)["low_us"])["acknowledged"])
        for old, new in [(b"check=0", b"check=208"), (b"before=1 ack", b"before=0 ack"),
                         (b"ack=1 after", b"ack=0 after"), (b"after=0 release", b"after=1 release"),
                         (b"release=0", b"release=unread"), (b"low_us=1100", b"low_us=1101")]:
            bad = good.replace(old, new)
            with self.assertRaises(ValueError):
                reset_stage2({"boot.log": good, "exit.log": bad}, 1100)
        self.assertIn(b"STATESTS before=3 ack=0 after=unread release=unread", logs[2])
        self.assertIn(b"STATESTS before=1 ack=1 after=1 release=unread", logs[3])
        self.assertIn(b"SDIN0 samples after readback: complete", logs[3])
        self.assertEqual(logs[3].count(b" us  STATESTS=1"), 6)
        self.assertNotIn(b"SDIN0 samples", good)
        self.assertIn(b"+4000..4000 us  STATESTS=0", logs[-10])
        self.assertIn(b"+4000..4000 us  STATESTS=1", logs[-9])
        self.assertIn(b"SDIN0 samples after readback: other-bits", logs[-8])
        self.assertEqual(audio_progress({"boot.log": good, "exit.log": good}), [*range(80, 88), 89])
        for broken in (good.replace(b"Audio 82", b"Audio 83"), good.replace(b"Audio 85", b"")):
            with self.assertRaises(ValueError):
                audio_progress({"boot.log": broken, "exit.log": broken})
        self.assertEqual(check(good)["format_writes"], 1)
        self.assertEqual(check(logs[7])["format_writes"], 0)
        for i, log in enumerate(logs):
            if i not in (0, 7):
                with self.assertRaises(ValueError):
                    check(log)
        for old, new in [(b"state=1,0,1", b"state=1,1,1"), (b"low=1100", b"low=1099"),
                         (b"settle=2000", b"settle=1999"), (b"cmd=2 ", b"cmd=6 "),
                         (b"field=10", b"field=11"), (b"final=51", b"final=0"),
                         (b"commands=514", b"commands=513"), (b"after=0", b"after=1")]:
            self.assertIn(old, good)
            with self.assertRaises(ValueError):
                check(good.replace(old, new))
        with self.assertRaises(ValueError):
            check(good, good.replace(b"low=1100", b"low=1101"))

    def test_restart(self):
        from air71_audio import restart_result
        root = Path(__file__).resolve().parents[1]
        with tempfile.TemporaryDirectory() as tmp:
            exe = Path(tmp) / "routes"
            subprocess.run(["cc", "-std=c11", "-Wall", "-Wextra", "-Werror", "-O2",
                            "-Ikernel/include", "-Ishared/include", "-DTEST_CODEC", "-DSRVROS_AIR71_PCH",
                            "-DSRVROS_AIR71_RESTART", "-DSRVROS_AIR71_CODEC", "-DSRVROS_AIR71_ROUTES", "tools/test_air71_audio.c",
                            "-o", exe], cwd=root, check=True)
            logs = re.split(rb"case=[0-9]+\n", subprocess.check_output([exe]))[1:]

        def check(log, other=None):
            return restart_result({"boot.log": log, "exit.log": log if other is None else other})

        good = logs[0]
        self.assertTrue(check(good)["restored"])
        for old, new in [(b"checks=5", b"checks=4"), (b"us=1100", b"us=1099"),
                         (b"retained=62", b"retained=63"), (b"6,2,0,2,6", b"6,2,0,6,6"),
                         (b"verified=1", b"verified=0")]:
            with self.assertRaises(ValueError):
                check(good.replace(old, new))
        with self.assertRaises(ValueError):
            check(good, good.replace(b"us=1100", b"us=1101"))
        for log in logs[49-20:]:
            with self.assertRaises(ValueError):
                check(log)

    def test_route_restore(self):
        from air71_audio import route_result
        root = Path(__file__).resolve().parents[1]
        with tempfile.TemporaryDirectory() as tmp:
            exe = Path(tmp) / "routes"
            subprocess.run(["cc", "-std=c11", "-Wall", "-Wextra", "-Werror", "-O2",
                            "-Ikernel/include", "-Ishared/include", "-DTEST_CODEC", "-DSRVROS_AIR71_PCH",
                            "-DSRVROS_AIR71_CODEC", "-DSRVROS_AIR71_ROUTES", "tools/test_air71_audio.c",
                            "-o", exe], cwd=root, check=True)
            logs = re.split(rb"case=[0-9]+\n", subprocess.check_output([exe]))[1:]

        def parse(log, other=None):
            return route_result({"boot.log": log, "exit.log": log if other is None else other})

        good = logs[0]
        self.assertTrue(parse(good)["restored"])
        self.assertFalse(parse(good)["d3_authorized"])
        self.assertEqual(parse(good)["baseline"]["nodes"][4]["selected"], 23)
        for i in (32, 33, 34, 35, 37, 39):
            self.assertFalse(parse(logs[i-20])["restored"])
        native = parse(good)
        self.assertEqual(native["baseline"]["nodes"][0x11-2]["config"], 0x400000f0)
        self.assertEqual(native["baseline"]["nodes"][0x12-2]["config"], 0x90100110)
        self.assertEqual((native["rechecks"], native["sets"]), (29, 2))
        self.assertTrue(native["stable"] and native["native_match"])
        for i in range(40, 49):
            refused = parse(logs[i-20])
            self.assertFalse(refused["restored"])
            self.assertEqual(refused["sets"], 0)
            self.assertEqual(refused["native_match"], i >= 45)
        # Old fixed-pin policy must not reinterpret the archived zero-SET run.
        old = logs[41-20].replace(b"v=2 rechecks=0", b"v=1")
        self.assertNotIn("rechecks", parse(old))
        self.assertFalse(parse(old)["restored"])
        for i in (36, 38):
            with self.assertRaises(ValueError):
                parse(logs[i-20])
        for old, new in [(b"rechecks=29", b"rechecks=28"), (b"1073742064", b"2416967696"),
                         (b"2416967952", b"2416967953"), (b"tag=62", b"tag=0"), (b"returned=0", b"returned=1"),
                         (b"n=4 d=", b"n=5 d="), (b"ctrl=8,1,0", b"ctrl=8,1,1"),
                         (b"batches=10", b"batches=9"), (b"sets=2", b"sets=0"),
                         (b"d3=0", b"d3=1"), (b"same=1", b"same=0")]:
            bad = good.replace(old, new)
            with self.assertRaises(ValueError):
                parse(bad)
            with self.assertRaises(ValueError):
                parse(good, bad)
