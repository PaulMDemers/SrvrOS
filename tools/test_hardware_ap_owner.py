import unittest
from hardware_ap_owner import ap_owner_result
import hardware_boot as boot
class APTests(unittest.TestCase):
    def fixture(self):
        s='ap-owner: v=1 admitted=1 mode=native cpus=4 bsp=0 mask=15 method=monitor-c1 rounds=32 limit_us=20000 retained=yes\n'
        for i in range(1,4):s+=f'ap-owner-cpu: id={i} seen={i} signature=263761 ready_us=100 rounds=32 max_us=2 retire_us=3 state=2 fault=0 waits=32\n'
        return s+'ap-owner: completed=yes retired=yes memory=retained policy_writes=0\n'
    def test_good(self):
        self.assertEqual(ap_owner_result(self.fixture())['cpus'],4)
    def test_progress_cannot_replace_admission(self):
        full=self.fixture();head=full.splitlines(keepends=True)[0]
        progress=head.replace('ap-owner:','ap-owner-progress:',1)
        self.assertIsNone(ap_owner_result(full.replace(head,progress)))
        self.assertIsNotNone(ap_owner_result(progress+full))
    def test_bad(self):
        for a,b in [('cpus=4','cpus=5'),('mask=15','mask=7'),('seen=1','seen=2'),('signature=263761','signature=263760'),('rounds=32 max','rounds=31 max'),('ready_us=100','ready_us=20001'),('max_us=2 ','max_us=20001 '),('retire_us=3','retire_us=20001'),('state=2','state=1'),('fault=0','fault=1'),('waits=32','waits=0'),('completed=yes','completed=NO'),('policy_writes=0','policy_writes=1'),('method=monitor-c1','method=pause')]:
            with self.subTest(a=a):self.assertIsNone(ap_owner_result(self.fixture().replace(a,b)))
        self.assertIsNone(ap_owner_result(self.fixture()+self.fixture()))
        self.assertIsNone(ap_owner_result(self.fixture().replace('id=2 seen=2','id=1 seen=1')))
        self.assertIsNone(ap_owner_result('\n'.join(self.fixture().splitlines()[1:])))
    def test_air71_ownership(self):
        from hardware_ap_owner import air71_ap_result
        text = self.fixture().replace("263761", str(0x306d4)) + "laptop-capture: completed=yes\n"
        self.assertEqual(len(air71_ap_result(text)["rows"]), 3)
        self.assertIsNone(ap_owner_result(text))
        for old, new in (("native", "vm"), (str(0x306d4), "263761"), ("state=2", "state=1"),
                         ("retire_us=3", "retire_us=20001"), ("seen=2", "seen=3"),
                         ("rounds=32 max", "rounds=31 max"), ("fault=0", "fault=1"),
                         ("laptop-capture: completed=yes", "laptop-capture: completed=NO")):
            with self.subTest(old=old):
                self.assertIsNone(air71_ap_result(text.replace(old, new, 1)))
        self.assertIsNone(air71_ap_result(text + "ap-c3: v=1\n"))
        self.assertIsNone(air71_ap_result(text + text))

    def test_timer_evidence(self):
        from hardware_ap_owner import air71_timer_result
        s = self.fixture().replace("263761", str(0x306d4))
        s += "".join(f"ap-step: {n} check\n" for n in "01 05 10 20 21 22 23 30 40 50 60 70 80".split())
        s += "ap-timer: v=1 mode=native period=62500 delivered=33 irqs=33 restored=1 pass=1\n"
        s += "ap-step: 90 PASS. Starting devices for USB save\nlaptop-capture: completed=yes\n"
        self.assertEqual(air71_timer_result(s)["deliveries"], 33)
        for a,b in (("native","vm"),("period=62500","period=625000"),("33 irqs","32 irqs"),
                    ("irqs=33","irqs=34"),("restored=1","restored=0"),("state=2","state=1"),
                    ("step: 50","step: 40"),("PASS.","REFUSED."),("pass=1","pass=0")):
            self.assertIsNone(air71_timer_result(s.replace(a,b)))
        self.assertIsNone(air71_timer_result(s+s))

    def test_single_evidence(self):
        from hardware_ap_owner import air71_timer_result
        s = self.fixture().replace("263761", str(0x306d4))
        s += "".join(f"ap-step: {n} check\n" for n in "01 05 10 20 21 22 23 30 40 50 60 61 62 63".split())
        s += "ap-single: mode=mwait-c3 proof_us=15995 elapsed_us=9999 guard_us=16000 pending=1 backup=0 drained=1 done=1\n"
        s += "ap-step: 70 restore\nap-timer: v=1 mode=native period=62500 delivered=34 irqs=34 restored=1 pass=1\n"
        s += "ap-step: 80 retire\nap-step: 90 PASS. Starting devices for USB save\nlaptop-capture: completed=yes\n"
        self.assertEqual(air71_timer_result(s,single=True)["wake"]["elapsed_us"],9999)
        self.assertIsNone(air71_timer_result(s))
        for a,b in (("mwait-c3","vm-poll"),("proof_us=15995","proof_us=14000"),("9999","11001"),
                    ("9999","8999"),("16000","18001"),("pending=1","pending=0"),("backup=0","backup=1"),
                    ("drained=1","drained=0"),("done=1","done=0"),("irqs=34","irqs=33"),("62 check","61 check")):
            self.assertIsNone(air71_timer_result(s.replace(a,b),single=True))
        self.assertIsNone(air71_timer_result(s+s,single=True))

    def test_cycles_evidence(self):
        from hardware_ap_owner import air71_timer_result
        s = self.fixture().replace("263761", str(0x306d4))
        s += "".join(f"ap-step: {n} check\n" for n in "01 05 10 20 21 22 23 30 40 50 60 61".split())
        s += "ap-cycles: mode=mwait-c3 proof_us=16000 rounds=32 core=0 guard=2\n"
        for n in range(1, 33):
            if n in (1, 17):
                s += f"ap-step: {62 if n==1 else 63} check\n"
            s += f"ap-wait: round={n} of 32\nap-cycle: n={n} sibling={int(n>16)} elapsed_us=10000 guard_us=16000 "
            s += f"pending=1 backup=0 drained=1 done=1 peer_ok=1 tsc=16000000 c3={12000000 if n>16 else 0} pass=1\n"
        s += "ap-step: 64 done\nap-step: 70 restore\nap-timer: v=1 mode=native period=62500 delivered=65 irqs=65 restored=1 pass=1\n"
        s += "ap-step: 80 retire\nap-step: 90 PASS. Starting devices for USB save\nlaptop-capture: completed=yes\n"
        phases = air71_timer_result(s, cycles=True)["cycles"]["phases"]
        self.assertEqual([phases[k]["percent"] for k in ("sibling_c1","sibling_c3")], [0,75])
        self.assertIsNone(air71_timer_result(s,single=True))
        for a,b in (("sibling=1","sibling=0"),("n=17 ","n=16 "),("round=31 ","round=32 "),
                    ("peer_ok=1","peer_ok=0"),("tsc=16000000","tsc=0"),("12000000","16000001"),
                    ("backup=0","backup=1"),("irqs=65","irqs=64"),("elapsed_us=10000","elapsed_us=8999"),
                    ("guard_us=16000","guard_us=19000"),("mode=mwait-c3","mode=vm-poll")):
            self.assertIsNone(air71_timer_result(s.replace(a,b,1), cycles=True),a)

    def allidle_fixture(self):
        from hardware_ap_owner import air71_timer_result
        s = self.fixture().replace("263761", str(0x306d4))
        s += "".join(f"ap-step: {n} check\n" for n in "01 05 10 20 21 22 23 30 40 50 60 61 62 63 64".split())
        s += "ap-rtc: mode=mwait-c3 edges=3 gap=1000000 post=999999 restored=1 rounds=32 fault=0\n"
        for n in range(1, 33):
            s += f"ap-idle: n={n} age={n*11000} us=10000 timer=1 backup=0 peers=1 tsc=16000000 "
            s += "core0=15800000 tsc2=16200000 core2=16100000 p2=4000000 p3=8000000 pass=1\n"
        s += "ap-step: 70 restore\nap-timer: v=1 mode=native period=62500 delivered=65 irqs=65 restored=1 pass=1\n"
        s += "ap-step: 80 retire\nap-step: 90 PASS. Starting devices for USB save\nlaptop-capture: completed=yes\n"
        return s

    def test_rc6_brackets(self):
        from hardware_ap_owner import air71_rc6_result
        s = self.allidle_fixture() + "ap-rc6: v=1 vcs1=64 stores=0 bound=1 released=1 rounds=32\n"
        for n in range(1, 33):
            a = n*11000
            s += f"ap-rc6: n={n} us={a-2},{a-1},{a+10000},{a+10001} status=0,0 ticks=4,4\n"
        self.assertEqual(air71_rc6_result(s)["rc6"]["ticks"], 0)
        changed = s.replace("v=1 vcs1=64 stores=0 bound=1 released=1", "v=2 vcs1=10 borrowed=1")
        self.assertIsNone(air71_rc6_result(changed))
        self.assertIsNone(air71_rc6_result(s, temporary=True))
        self.assertEqual(air71_rc6_result(changed, temporary=True)["rc6"]["vcs1"], 10)
        wrap = s.replace("ticks=4,4", "ticks=4294967294,4", 1)
        self.assertEqual(air71_rc6_result(wrap)["rc6"]["ticks"], 6)
        for a, b in (("stores=0","stores=1"), ("released=1","released=0"), ("vcs1=64","vcs1=10"),
                     ("10999","11001"), (",21000,",",20999,"), ("status=0","status=4294967295"),
                     ("ticks=4,4","ticks=4,9000"), ("ticks=4,4","ticks=4,5"), ("n=31 us","n=32 us")):
            self.assertIsNone(air71_rc6_result(s.replace(a,b,1)), a)

    def test_rc6_cadence(self):
        from hardware_ap_owner import air71_rc6_result
        s = self.allidle_fixture() + "ap-rc6: v=3 vcs1=10 borrowed=1 burst=8 rounds=32\n"
        tick = 0xffffff00
        for n in range(1,33):
            a = n*11000
            end = (tick + (7858 if n == 15 else 7750)) & 0xffffffff
            s += f"ap-rc6: n={n} us={a-2},{a-1},{a+10051},{a+10053} status=0,0 ticks={tick},{end}\n"
            s += f"ap-cadence: n={n} tsc=16089600 excess={int(n==15)}"
            s += "".join(f" {j},{end+j//4}" for j in range(1,9)) + "\n"
            tick = end+2
        def parse(log):
            return air71_rc6_result(log, temporary=True, cadence=True)
        report = parse(s)
        self.assertEqual(report["rc6"]["cadence"]["excess_rounds"], [15])
        self.assertEqual(report["allidle"]["rows"][14]["rc6"]["excess_ns"], 3240)
        self.assertEqual(report["rc6"]["cadence"]["continuous_ticks"], 7750*31+7858+64)
        self.assertIsNone(air71_rc6_result(s, temporary=True))
        for a,b in (("excess=1","excess=0"),("tsc=16089600","tsc=10000000"),
                    ("ap-cadence: n=2 ","ap-cadence: n=1 "),(" 8,7496"," 101,7496"),
                    (" 8,7496"," 8,4294967295"),(" 7,7495"," 7,7493"),
                    (" 2,7494"," 0,7494"),(f" 8,{tick}\n",f" 8,{tick+50000}\n")):
            self.assertIn(a,s)
            self.assertIsNone(parse(s.replace(a,b,1)),a)

    def test_depth_comparison(self):
        from hardware_ap_owner import air71_timer_result
        def parse(s):
            return air71_timer_result(s, allidle=True, depth=True)
        s = self.allidle_fixture().replace("mwait-c3", "mwait-depth")
        for n in range(1,33):
            deep = 9 <= n <= 24
            s += f"ap-depth: n={n} hint={32 if deep else 16} c6_0={160000 if deep else 0} c6_2=81000 p6=0 p7=0\n"
        self.assertIsNone(air71_timer_result(s, allidle=True))
        phases = parse(s)["allidle"]["phases"]
        self.assertEqual([p["rounds"] for p in phases.values()], [8,16,8])
        self.assertEqual(phases["deeper"]["percent"]["c6_0"], 1)
        self.assertEqual(phases["after"]["percent"]["c6_2"], 0.5)
        for a,b in (("n=9 hint=32","n=9 hint=16"),("n=25 hint=16","n=25 hint=32"),
                    ("c6_2=81000","c6_2=100001"),("c6_0=160000","c6_0=200001"),
                    ("p6=0","p6=4000001"),("p7=0","p7=4000001"),("ap-depth:","missing:"),
                    ("mwait-depth","mwait-c3")):
            self.assertIsNone(parse(s.replace(a,b,1)),a)

    def test_c7s_comparison(self):
        from hardware_ap_owner import air71_timer_result
        def parse(s):
            return air71_timer_result(s, allidle=True, depth=True, c7s=True)
        s = self.allidle_fixture().replace("mwait-c3", "mwait-c7s")
        for n in range(1, 33):
            deep = 9 <= n <= 24
            s += f"ap-depth: n={n} hint={50 if deep else 16} c6_0=20000 c6_2=10000 p6=0 p7=0"
            s += f" c7_0={160000 if deep else 0} c7_2={81000 if deep else 0}\n"
        self.assertIsNone(air71_timer_result(s, allidle=True, depth=True))
        phases = parse(s)["allidle"]["phases"]
        def transfer(log):
            return air71_timer_result(log, allidle=True, depth=True, c7s=True, transfer=True)
        step = "ap-step: 84 Display request transfer. Restart into Ubuntu if halted.\n"
        trace = s.replace("ap-step: 90", step + "ap-step: 90")
        self.assertEqual(transfer(trace)["allidle"]["phases"], phases)
        self.assertIsNone(parse(trace))
        for bad in (s, trace.replace(step, step*2), trace.replace("Display request", "Other"),
                    s.replace("ap-step: 80", step + "ap-step: 80")):
            self.assertIsNone(transfer(bad))
        self.assertEqual([p["hint"] for p in phases.values()], [16, 50, 16])
        self.assertEqual(phases["deeper"]["percent"]["c7_0"], 1)
        self.assertEqual(phases["deeper"]["percent"]["c7_2"], 0.5)
        self.assertEqual(phases["deeper"]["percent"]["p3"], 50)
        for a,b in (("n=9 hint=50","n=9 hint=32"), ("n=25 hint=16","n=25 hint=50"),
                    ("c7_2=81000","c7_2=90001"), ("c7_0=160000","c7_0=180001"),
                    ("c7_2=0",""), ("mwait-c7s","mwait-depth")):
            self.assertIsNone(parse(s.replace(a,b,1)),a)

    def test_allidle_evidence(self):
        from hardware_ap_owner import air71_timer_result
        s = self.allidle_fixture()
        result = air71_timer_result(s, allidle=True)["allidle"]
        self.assertEqual(result["percent"], dict(core0=98.75, core2=99.3827, p2=25, p3=50))
        flat = s.replace("p2=4000000 p3=8000000","p2=0 p3=0")
        self.assertEqual(air71_timer_result(flat,allidle=True)["allidle"]["percent"]["p3"],0)
        self.assertIsNone(air71_timer_result(s,cycles=True))
        for a,b in (("edges=3","edges=2"),("gap=1000000","gap=989999"),("post=999999","post=1010001"),
                    ("restored=1","restored=0"),("age=11000 ","age=800001 "),("age=22000 ","age=11111 "),
                    ("backup=0","backup=1"),("peers=1","peers=0"),("timer=1","timer=0"),
                    ("tsc2=16200000","tsc2=15000000"),("core0=15800000","core0=16000001"),
                    ("p2=4000000","p2=8000001"),("n=17 ","n=16 "),("pass=1","pass=0")):
            self.assertIsNone(air71_timer_result(s.replace(a,b,1),allidle=True),a)

    def test_allidle_profile(self):
        v = 'ram-usb-v1-ap-allidle-laptop-probe-6ada85bb-auto-return'
        line = boot.limine_config('0123456789abcdef', v)
        self.assertIn('srvros.capture=ap-ownership srvros.ap-timer=allidle-v1 srvros.capture-failure=reboot', line)
        self.assertNotIn('poll-v1', line)
        for opts in (dict(ap_ownership_test=True), dict(hold_on_failure=True), dict(ap_coordinated_c3=True),
                     dict(mwait_deep_test=True), dict(cpu_load_capture=True), dict(intel_gt_flush="wake-check-vcs1-c3-air71")):
            with self.assertRaises(ValueError):
                boot.stage(ap_timer_test="allidle", laptop_probe_volume="6ada85bb", **opts)
        with self.assertRaises(ValueError):
            boot.stage(ap_timer_test="allidle", laptop_probe_volume="12345678")

    def test_cycles_profile(self):
        v = 'ram-usb-v1-ap-cycles-laptop-probe-6ada85bb-auto-return'
        line = boot.limine_config('0123456789abcdef', v)
        self.assertIn('srvros.capture=ap-ownership srvros.ap-timer=cycles-v1 srvros.capture-failure=reboot', line)
        self.assertNotIn('poll-v1', line)
        for opts in (dict(ap_ownership_test=True), dict(hold_on_failure=True), dict(ap_coordinated_c3=True),
                     dict(mwait_deep_test=True), dict(cpu_load_capture=True), dict(intel_gt_flush="wake-check-vcs1-c3-air71")):
            with self.assertRaises(ValueError):
                boot.stage(ap_timer_test="cycles", laptop_probe_volume="6ada85bb", **opts)
        with self.assertRaises(ValueError):
            boot.stage(ap_timer_test="cycles", laptop_probe_volume="12345678")

    def test_single_profile(self):
        v = 'ram-usb-v1-ap-single-laptop-probe-6ada85bb-auto-return'
        line = boot.limine_config('0123456789abcdef', v)
        self.assertIn('srvros.capture=ap-ownership srvros.ap-timer=single-v1 srvros.capture-failure=reboot', line)
        self.assertNotIn('poll-v1', line)
        for opts in (dict(ap_ownership_test=True), dict(hold_on_failure=True), dict(ap_coordinated_c3=True),
                     dict(mwait_deep_test=True), dict(cpu_load_capture=True), dict(intel_gt_flush="wake-check-vcs1-c3-air71")):
            with self.assertRaises(ValueError):
                boot.stage(ap_timer_test="single", laptop_probe_volume="6ada85bb", **opts)
        with self.assertRaises(ValueError):
            boot.stage(ap_timer_test="single", laptop_probe_volume="12345678")

    def test_timer_profile(self):
        v = 'ram-usb-v1-ap-timer-laptop-probe-6ada85bb-auto-return'
        line = boot.limine_config('0123456789abcdef', v)
        self.assertIn('srvros.capture=ap-ownership srvros.ap-timer=poll-v1 srvros.capture-failure=reboot', line)
        for opts in (dict(ap_ownership_test=True), dict(hold_on_failure=True), dict(ap_coordinated_c3=True),
                     dict(mwait_deep_test=True), dict(cpu_load_capture=True), dict(intel_gt_flush="wake-check-vcs1-c3-air71")):
            with self.assertRaises(ValueError):
                boot.stage(ap_timer_test=True, laptop_probe_volume="6ada85bb", **opts)
        with self.assertRaises(ValueError):
            boot.stage(ap_timer_test=True, laptop_probe_volume="12345678")

    def test_air72_stage(self):
        from unittest.mock import patch
        config = boot.limine_config("0123456789abcdef",boot.AIR72_PEER)
        for word in ("srvros.ap-peer=air72-c3-v1","srvros.capture=ap-ownership",
                     "srvros.capture-failure=reboot","srvros.workspace-volume=0ef50236"):
            self.assertEqual(config.count(word),1)
        for word in ("srvros.ap=c3-test","srvros.idle=","srvros.ap-inject","srvros.ap-protocol"):
            self.assertNotIn(word,config)
        with self.assertRaises(ValueError):
            boot.limine_config("0"*16,boot.AIR72_PEER.replace("0ef50236","6ada85bb"))
        with patch.object(boot,"air_desktop_host",return_value=boot.AIR_HOME):
            for opts in (dict(ap_ownership_test=True),dict(hold_on_failure=True),dict(repeat=2),
                         dict(ap_coordinated_c3=True),dict(cpu_load_capture=True),dict(ap_timer_test=True)):
                with self.assertRaises(ValueError):
                    boot.stage(air72_peer_idle=True,laptop_probe_volume="0ef50236",**opts)
        with patch.object(boot,"air_desktop_host",return_value=boot.AIR71_HOME):
            with self.assertRaisesRegex(ValueError,"MacBookAir7,2"):
                boot.stage(air72_peer_idle=True,laptop_probe_volume="0ef50236")

    def test_stage(self):
        v='ram-usb-v1-ap-owner-laptop-probe-6ada85bb-auto-return'
        s=boot.limine_config('0123456789abcdef',v)
        self.assertIn('srvros.capture=ap-ownership',s)
        self.assertIn('srvros.capture-failure=reboot',s)
        for word in ('srvros.battery','srvros.aml','srvros.idle=','srvros.audio','srvros.power='):self.assertNotIn(word,s)
        for opts in ({},{'laptop_probe_volume':'6ada85bb','mwait_deep_test':True},{'laptop_probe_volume':'6ada85bb','cpu_load_capture':True},{'laptop_probe_volume':'6ada85bb','desktop_basic':True}):
            with self.assertRaises(ValueError):boot.stage(ap_ownership_test=True,**opts)
if __name__=='__main__':unittest.main()
