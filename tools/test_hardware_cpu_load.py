import unittest
import hardware_boot as boot
from hardware_cpu_load import load_result

class LoadCaptureTests(unittest.TestCase):
    def fixture(self):
        lines=['cpu-load-capture: returned=yes process_ok=yes']
        for i,name in enumerate(('idle','load','recovery')):
            start=i*30000000
            lines.append(f'cpu-load: phase={name} completed=yes elapsed_us=30000000 start_us={start} end_us={start+30000000} chunks={100 if i==1 else 0} checksum=42')
            for offset in (5000000,15000000,25000000):
                t=start+offset;n=t//1000000
                lines.append(f'workspace-devices: power_state=2 flags=3 energy_shift=14 nominal_mhz=2500 sample_us={t} interval_us=1000000 samples={n} rejected=0 energy={n*16384} aperf={n*1000} mperf={n*1000} monotonic_us={t+100}')
        return '\n'.join(lines)+'\ncpu-load: completed=yes\n'
    def test_complete_and_phase_power(self):
        result=load_result(self.fixture());self.assertTrue(result['completed'])
        for p in result['phases']:
            self.assertEqual(p['power']['average_package_mw'],1000)
            self.assertEqual(p['power']['covered_us'],20000000)
    def test_incomplete_failed_and_invalid(self):
        text=self.fixture()
        for broken in (text.replace('cpu-load: completed=yes\n',''),text+'cpu-load: completed=NO reason=temperature-stop\n',text.replace('chunks=100','chunks=0'),text.replace('start_us=30000000','start_us=30000001'),text.replace('elapsed_us=30000000','elapsed_us=29000000')):
            self.assertFalse(load_result(broken)['completed'])
    def test_bad_power_does_not_become_measurement(self):
        for broken in (self.fixture().replace('flags=3','flags=0'),self.fixture().replace('rejected=0','rejected=1'),self.fixture().replace('energy_shift=14','energy_shift=13')):
            r=load_result(broken);self.assertTrue(r['completed']);self.assertTrue(all(p['power'] is None for p in r['phases']))
    def test_native_idle_shortfall_and_retained_coverage(self):
        # Real failing phase bounds/checkpoint times; the post-idle logger
        # snapshot cannot be used to round 9.999841s up to the 10s requirement.
        from hardware_cpu_load import phase_power
        def row(at, logged, prefix='workspace-devices:'):
            n=at//1000000
            return f'{prefix} power_state=2 flags=3 energy_shift=14 nominal_mhz=2000 sample_us={at} interval_us=999984 samples={n} rejected=0 energy={n*16384} aperf={n*1000} mperf={n*1000} monotonic_us={logged}'
        old='\n'.join((row(11349926,12073449),row(21349767,22179818),row(31349608,32289646)))
        self.assertIsNone(phase_power(old,2073586,32079598))
        extra='\n'.join(row(at,at,'cpu-load-power:') for at in (7349990,13349894,19349798,25349702))
        fixed=old+'\ncpu-load-power: retained=4 overflow=0\n'+extra
        self.assertGreaterEqual(phase_power(fixed,2073586,32079598)['covered_us'],10000000)
        for broken in (fixed.replace('retained=4','retained=3'),fixed.replace('overflow=0','overflow=1'),fixed.replace('retained=4 overflow=0','retained=4 overflow=0\ncpu-load-power: retained=4 overflow=0'),old+'\n'+extra):
            self.assertIsNone(phase_power(broken,2073586,32079598))

    def test_deferred_records_all_phases_and_stale_refusal(self):
        text=self.fixture().replace('workspace-devices:', 'cpu-load-power:')+'cpu-load-power: retained=9 overflow=0\n'
        result=load_result(text)
        self.assertTrue(result['completed'])
        self.assertTrue(all(p['power'] and p['power']['covered_us']==20000000 for p in result['phases']))
        for broken in (text.replace('flags=3','flags=bad',1),text.replace('flags=3','flags=4'),text.replace('energy_shift=14','energy_shift=13'),text.replace('rejected=0','rejected=1')):
            self.assertTrue(all(p['power'] is None for p in load_result(broken)['phases']))

    def residency_fixture(self):
        text=self.fixture().replace('workspace-devices:', 'cpu-load-power:')+'cpu-load-power: retained=9 overflow=0\n'
        for n in (5,15,25,35,45,55,65,75,85):
            fields=f'cpu-load-idle: supported=1023 valid=1023 rejected=0 sample_us={n*1000000} interval_us=1000000 interval_tsc=2000000000 tsc_begin={n*2000000000} tsc_end={n*2000000000}'
            fields+=''.join(f' c{i}_raw={n*200000000 if i==0 else 0} c{i}_bp={1000 if i==0 else 0}' for i in range(10))
            text+=fields+'\n'
        return text

    def test_air71_baseline(self):
        from hardware_cpu_load import air71_baseline_complete
        text = self.residency_fixture().replace("supported=1023 valid=1023", "supported=127 valid=127")
        self.assertTrue(air71_baseline_complete(load_result(text)))
        for broken in (self.residency_fixture(), self.fixture(), text.replace("flags=3", "flags=0"),
                       text.replace("phase=recovery", "phase=idle"), "cpu-load: completed=NO reason=temperature-stop"):
            self.assertFalse(air71_baseline_complete(load_result(broken)))

    def test_broadwell_partial_residency(self):
        from hardware_cpu_load import phase_idle
        text=self.residency_fixture().replace('supported=1023 valid=1023','supported=127 valid=127')
        result=phase_idle(text,0,30000000)
        self.assertEqual(result['supported'],127)
        self.assertEqual(len(result['basis_points']),7)
        self.assertNotIn('package_c10',result['basis_points'])
        for broken in (text.replace('c7_raw=0','c7_raw=1',1),
                       text.replace('c8_bp=0','c8_bp=1',1),
                       text.replace('supported=127 valid=127','supported=1023 valid=1023',1),
                       text.replace('valid=127','valid=1023',1)):
            self.assertIsNone(phase_idle(broken,0,30000000))

    def test_residency_coverage_and_zero(self):
        from hardware_cpu_load import phase_idle
        result=load_result(self.residency_fixture())
        for p in result['phases']:
            self.assertEqual(p['idle_residency']['covered_us'],20000000)
            self.assertEqual(p['idle_residency']['basis_points']['core_c3'],1000)
            self.assertEqual(p['idle_residency']['basis_points']['package_c10'],0)
        self.assertIsNone(phase_idle(self.residency_fixture(),0,14999999))
        self.assertIsNone(phase_idle(self.fixture(),0,30000000))

    def test_residency_invalid_is_not_zero(self):
        from hardware_cpu_load import phase_idle
        text=self.residency_fixture()
        for old,new in [('valid=1023','valid=0'),('supported=1023','supported=7'),
                        ('valid=1023 rejected=0','valid=1023 rejected=1'),('retained=9','retained=8'),('overflow=0','overflow=1'),
                        ('c0_bp=1000','c0_bp=10001'),('c9_raw=0',f'c9_raw={2**60}'),
                        ('c0_raw=1000000000','c0_raw=999999999999999'),
                        ('c0_raw=3000000000','c0_raw=0'),
                        ('tsc_begin=30000000000','tsc_begin=1'),
                        ('sample_us=15000000 interval_us=1000000 interval_tsc','sample_us=15000001 interval_us=1000000 interval_tsc'),
                        ('c0_bp=1000','c0_bp=1000 c0_bp=1000'),('c0_bp=1000','c0_bp=bad')]:
            with self.subTest(old=old,new=new): self.assertIsNone(phase_idle(text.replace(old,new,1),0,30000000))
        self.assertIsNone(phase_idle(text+'cpu-load-idle: truncated\n',0,30000000))

    def audit_fixture(self):
        text=self.residency_fixture()
        text+='cpu-idle-audit: version=1 entry=sti-hlt-cli policy_writes=0 managed_cpus=1 other_cpus_known=0 monitor=1 leaf1_b=262144 leaf5_a=64 leaf5_b=64 leaf5_c=3 leaf5_d=286531872 e2_start=1032 e2_end=1032 epoch=1 enters=9001 returns=9000 ready=100\n'
        for n in (5,15,25,35,45,55,65,75,85):
            text+=f'cpu-idle-entry: sample_us={n*1000000} epoch=1 enters={n*100+1} returns={n*100} ready={n}\n'
        return text

    def test_air71_delivery(self):
        from hardware_cpu_load import air71_delivery_result as parse
        program = "cpu-program: v=1 lead_us=200 budget_us=50 counts=62500,2,8,8,16,2,195,201,0,1,1\n"
        row = "cpu-delivery: v=1 counts=48750,8000,1,1,7800,1,1,3,10001,10000,0\n"
        self.assertTrue(parse(program+row)["passed"])
        for bad in (program, row, program+row+row, program+row.replace("48750", str(2**64)),
                    program+row.replace("48750", "-1")):
            self.assertIsNone(parse(bad))
        for old, new in (("62500","62000"), ("195","40"), ("7800","7951"), ("7800","7749"),
                         ("8000,1","8000,51"), ("7800,1","7800,51"), (",3,",",2,"),
                         ("10001","8999"), ("10000","11001"), ("10000,0","10000,8")):
            self.assertFalse(parse((program+row).replace(old,new))["passed"])
        refused = parse(program+"cpu-delivery: v=1 counts=0,0,0,0,0,0,0,0,0,0,1")
        self.assertFalse(refused["passed"])
        self.assertEqual(refused["fault"],1)

    def test_air71_halt(self):
        from hardware_cpu_load import air71_halt_result as parse
        base = ("cpu-program: v=1 lead_us=200 budget_us=50 counts=62500,2,8,8,16,2,195,201,0,1,1\n"
                "cpu-delivery: v=1 counts=48750,8000,1,1,7800,1,1,3,10001,10000,0\n")
        row = "cpu-halt: v=1 counts=2,1000000,5100,1,32,1,7802,0,1,0\n"
        self.assertTrue(parse(base+row)["passed"])
        for bad in (base, row, base+row+row, base+row.replace("5100", str(2**64))):
            self.assertIsNone(parse(bad))
        for old, new in (("7800","7999"), ("1000000","989999"), ("5100","15001"),
                         ("1,32","0,32"), ("32,1","32,0"), ("32","40"), ("7802","7799"),
                         ("7802","8301"), ("7802,0,1","7802,0,0"), ("counts=2,","counts=3,")):
            self.assertFalse(parse((base+row).replace(old,new))["passed"])
        refused = parse(base+"cpu-halt: v=1 counts=0,0,0,0,0,0,0,0,0,1")
        self.assertFalse(refused["passed"])
        self.assertEqual(refused["fault"],1)

    def test_air71_pair(self):
        from hardware_cpu_load import air71_pair_result as parse, air71_halt_result
        base = ("cpu-program: v=1 lead_us=200 budget_us=50 counts=62500,2,8,8,16,2,195,201,0,1,1\n"
                "cpu-delivery: v=1 counts=123750,20000,1,1,19801,2,1,3,10001,10000,0\n"
                "cpu-halt: v=1 counts=2,1000000,18900,1,32,1,20090,0,1,0\n")
        row = "cpu-pair: v=1 counts=110,112,1,20001,112,1,1,1,115\n"
        self.assertTrue(parse(base+row)["passed"])
        self.assertFalse(air71_halt_result(base)["passed"])
        for bad in (base, row, base+row+row, base+row.replace("110", str(2**64))):
            self.assertIsNone(parse(bad))
        for old, new in (("110","109"), ("112,1,20001","112,0,20001"), ("20001","19999"),
                         ("20001","20051"), ("112,1,1,1","113,1,1,1"), ("112,1,1,1","112,2,1,1"),
                         ("1,1,1,115","1,0,1,115"), ("1,115","0,115"), ("115","116"),
                         ("20090","20002"), ("123750","123749"), ("32,1","40,1")):
            self.assertFalse(parse((base+row).replace(old,new))["passed"])

    def test_air71_repeat(self):
        from hardware_cpu_load import air71_repeat_result as parse
        cpu = dict(pair=dict(passed=True), phases=[dict(name="recovery", start_us=63000000,
                   end_us=94000000, power=dict(average_package_mw=6000))])
        rows = ["cpu-repeat: v=1 counts=5,200,200,200,30,2,3,1,1,0"]
        for i, saved in enumerate((0,0,100,200,200)):
            irq = i*600-saved
            energy = (2**32-1000+i*6*6*16384) % 2**32
            rows.append(f"cpu-window: i={i} counts={67000000+i*6000000},{energy},{6700+i*600},"
                        f"{irq},{irq-4*i},{irq-8*i},{saved},{saved},{3+6*i}")
        text = "\n".join(rows)
        result = parse(text, cpu)
        self.assertTrue(result["passed"])
        self.assertEqual(result["paired"]["package_mw"], 6000)
        self.assertEqual(result["periodic"]["irq_hz"], 100)
        self.assertLess(result["paired"]["wakes_hz"], result["periodic"]["wakes_hz"])
        for old,new in (("1,1,0\n","1,1,8\n"), ("30,2,3","30,51,3"), ("7900,1100","7900,1099"),
                        ("100,100,15","100,99,15"), ("67000000","62000000")):
            self.assertFalse(parse(text.replace(old,new), cpu)["passed"])
        self.assertIsNone(parse(text+"\n"+rows[-1], cpu))
        self.assertIsNone(parse(text.replace("i=2","i=1"), cpu))
        self.assertFalse(parse("cpu-repeat: v=1 counts=0,0,0,0,0,0,0,0,0,1",cpu)["passed"])

    def test_air71_wake(self):
        from hardware_cpu_load import air71_wake_result
        text = self.audit_fixture().replace('supported=1023 valid=1023','supported=127 valid=127')
        text += 'cpu-inventory: v=1 valid=1 enabled_mask=15 disabled_slots=4 managed=1 mp_request=0 other_states=unknown\n'
        for i in range(9):
            text += f'cpu-wake: i={i} lines={500+i*999},{i}' + ',0'*15 + '\n'
        cpu = load_result(text)
        from hardware_cpu_load import air71_baseline_complete
        cpu["baseline_complete"] = air71_baseline_complete(cpu)
        result = air71_wake_result(text, cpu)
        self.assertEqual(result['phases']['idle']['irq0_timer'], 1998)
        from hardware_cpu_load import air71_tick_result
        cpu["wake"] = result
        ticks = text + ''.join(f'cpu-tick: v=1 i={i} counts={500+999*i},0,0,0,0,0,0,{i},0\n'
                               for i in range(9))
        idle = air71_tick_result(ticks, cpu)["phases"]["idle"]
        self.assertEqual((idle["clear"], idle["clear_long"]), (1998,2))
        from hardware_cpu_load import air71_forecast_result
        mixed = text + ''.join(f'cpu-tick: v=1 i={i} counts={i},0,{500+998*i},0,0,0,0,0,0\n'
                               for i in range(9))
        cpu["ticks"] = air71_tick_result(mixed, cpu)
        forecast = mixed + ''.join(f'cpu-forecast: v=1 i={i} counts={i},0,0,0,0,0,0,{int(i>0)},'
                                   f'{i},{i},0,0,0,0,{i},{3*i},{3 if i else 0},0,0\n' for i in range(9))
        prediction = air71_forecast_result(forecast, cpu)
        self.assertTrue(prediction["timed_comparison"])
        self.assertEqual(prediction["phases"]["recovery"]["gap1"], 2)
        self.assertEqual(prediction["totals"]["max_early_us"], 3)
        from hardware_cpu_load import air71_preidle_result
        cpu["forecast"] = prediction
        prestep = forecast + ''.join(
            f'cpu-preidle: v=1 i={i} counts={i},{i},{i},{i},0,0,0,0,0,{i},{2*i},{2 if i else 0},'
            f'{19800*i},{19800 if i else 0},{19800 if i else 0},{i},0\n' for i in range(9))
        timing = air71_preidle_result(prestep, cpu)
        self.assertTrue(timing["timed_comparison"])
        self.assertEqual(timing["phases"]["recovery"]["remaining_sum_us"], 39600)
        self.assertEqual(timing["totals"]["under_20ms"], 8)
        from hardware_cpu_load import air71_plan_result
        cpu["preidle"] = timing
        plan = prestep + 'cpu-program: v=1 lead_us=200 budget_us=50 counts=62500,2,8,8,16,2,195,201,0,1,1\n'
        plan += ''.join(f'cpu-plan: v=1 i={i} counts={i},0,{i},0,{148 if i else 0},{151 if i else 0}\n'
                        for i in range(9))
        self.assertTrue(air71_plan_result(plan, cpu)["passed"])
        for bad in (prestep, plan+plan, plan.replace("8,0,8,0,148", "8,0,9,0,148"),
                    plan.replace("8,0,8,0,148", "8,0,8,0,152"),
                    plan.replace("16,2,195", "17,2,195")):
            self.assertIsNone(air71_plan_result(bad, cpu))
        for failed in (plan.replace("195,201,0,1,1", "195,201,0,1,0"),
                       plan.replace("8,0,8,0,148", "8,0,8,1,148"),
                       plan.replace("16,2,195", "62,51,195"),
                       plan.replace("195,201,0", "15,201,9")):
            self.assertFalse(air71_plan_result(failed, cpu)["passed"])
        for bad in (forecast, prestep+prestep, prestep.replace("8,8,8,8,0", "8,8,7,8,0"),
                    prestep.replace("8,8,8,8,0", "8,8,8,8,1"),
                    prestep.replace("158400,19800", "158401,19800"),
                    prestep.replace("19800,19800,8,0", "19800,19800,8,2")):
            self.assertIsNone(air71_preidle_result(bad, cpu))
        for bad in (mixed, forecast+forecast, forecast.replace("8,24,3,0,0", "8,25,3,0,0"),
                    forecast.replace("8,24,3,0,0", "8,24,3,0,1"),
                    forecast.replace("8,8,0,0,0,0,8,24", "8,9,0,0,0,0,8,24"),
                    forecast.replace("i=8 counts=8,0,0,0", "i=8 counts=7,0,0,0")):
            self.assertIsNone(air71_forecast_result(bad, cpu))
        from hardware_cpu_load import air71_usb_result
        busy = text + ''.join(f'cpu-tick: v=1 i={i} counts=0,0,{500+999*i},0,0,0,0,0,0\n'
                              for i in range(9))
        cpu["ticks"] = air71_tick_result(busy, cpu)
        usb = busy + ''.join(f'cpu-usb: v=1 i={i} counts={i},{i},0,{4*i},{2*i},{i},{i},0,0,{i},0,0,0,{i},{i},0\n'
                             for i in range(9))
        sample = air71_usb_result(usb, cpu)["phases"]["idle"]
        self.assertEqual((sample["alone"], sample["quiet"], sample["storage"]), (2,4,2))
        for bad in (busy, usb + usb, usb.replace('counts=1,1,0,4', 'counts=1,2,0,4'),
                    usb.replace('counts=1,1,0,4', 'counts=1,1,0,1'),
                    usb.replace('counts=1,1,0,4,2,1,1', 'counts=1,1,0,4,2,1,0')):
            self.assertIsNone(air71_usb_result(bad, cpu))
        from hardware_cpu_load import air71_hub_result
        cpu["usb"] = air71_usb_result(usb, cpu)
        hub = usb + ''.join(f'cpu-hub: v=1 i={i} counts={i+3},{max(0,i-5)},{max(0,i-5)*4},'
                            f'{i+3},0,0,0,0,0 ports=7,3,0,3\n' for i in range(9))
        self.assertFalse(air71_hub_result(hub, cpu)["comparison_complete"])
        hub = hub.replace("counts=5,0,0,5,", "counts=6,0,0,6,")
        self.assertTrue(air71_hub_result(hub, cpu)["comparison_complete"])
        from hardware_cpu_load import air71_wait_result
        cpu["hub"] = air71_hub_result(hub, cpu)
        waits = hub + "cpu-sleeps: v=1 idle_ticks=1 recovery_ticks=5 calls=2990,0,599\n"
        waits += "".join(f"cpu-waits: v=1 i={i} counts={i},{i},{max(0,i-5)},{max(0,i-5)},0,0\n"
                         for i in range(9))
        self.assertTrue(air71_wait_result(waits, cpu)["comparison_complete"])
        for bad in (hub, waits+waits, waits.replace("recovery_ticks=5", "recovery_ticks=1"),
                    waits.replace("counts=8,8,3,3", "counts=8,8,3,4"),
                    waits.replace("counts=8,8,3,3", "counts=8,9,3,3")):
            self.assertIsNone(air71_wait_result(bad, cpu))
        fallback = hub.replace('11,0,0,0,0,0 ports=7,3,0,3', '11,1,1,1,0,0 ports=7,65538,0,3')
        self.assertFalse(air71_hub_result(fallback, cpu)["comparison_complete"])
        for bad in (usb, hub+hub, hub.replace("ports=7,", "ports=1,"),
                    hub.replace("11,3,12,", "11,5,12,"), hub.replace("11,0,0,0,0,0 ports", "11,0,1,0,0,0 ports"),
                    hub.replace("11,0,0,0,0,0 ports=7,3", "11,0,0,0,0,0 ports=7,2")):
            self.assertIsNone(air71_hub_result(bad, cpu))
        for invalid in (text, ticks.replace('i=1 counts=', 'i=2 counts='),
                        ticks.replace('counts=500,','counts=501,'),
                        ticks.replace('counts=500,0,0,0,','counts=499,0,0,1,'),
                        ticks.replace('counts=500,0,0,0,0,0,0,0,0','counts=500,0,0,0,0,0,0,501,0')):
            self.assertIsNone(air71_tick_result(invalid,cpu))
        self.assertEqual(result['phases']['idle']['other_irq_lines'][0], 2)
        for old,new in [('i=1 ', 'i=2 '), ('enabled_mask=15', 'enabled_mask=7'),
                        ('500,0,', '499,0,'), ('500,0,', '502,0,'),
                        ('i=2 lines=2498,2','i=2 lines=2500,0'), ('cpu-wake: i=0','missing: i=0')]:
            self.assertIsNone(air71_wake_result(text.replace(old,new), cpu), old)
        with self.assertRaises(ValueError):
            boot.stage(air71_cpu_wake=True)
        with self.assertRaises(ValueError):
            boot.stage(air71_cpu_wake=True, laptop_probe_volume='6ADA-85BB', cpu_load_capture=True, mwait_wakeup_test=True)

    def test_idle_entry_and_firmware(self):
        from hardware_cpu_load import phase_idle_entry
        for p in load_result(self.audit_fixture())['phases']:
            d=p['idle_entry'];self.assertEqual(d['covered_us'],20000000);self.assertEqual(d['enters'],2000)
            self.assertEqual(d['returns'],2000);self.assertEqual(d['firmware_start']['limit'],'C10')
            self.assertEqual(d['firmware_start']['io_mwait_redirection'],1)
            self.assertFalse(d['firmware_changed']);self.assertEqual(d['cpuid_logical_capacity'],4)
        changed=self.audit_fixture().replace('e2_end=1032','e2_end=32768')
        d=phase_idle_entry(changed,0,30000000);self.assertTrue(d['firmware_changed'])
        self.assertEqual(d['firmware_end']['limit'],'C0/C1');self.assertEqual(d['firmware_end']['cfg_lock'],1)
        d=phase_idle_entry(changed.replace('e2_end=32768','e2_end=15'),0,30000000)
        self.assertEqual(d['firmware_end']['limit'],'unknown')
        self.assertIsNone(phase_idle_entry(self.residency_fixture(),0,30000000))

    def test_idle_entry_refusals(self):
        from hardware_cpu_load import phase_idle_entry
        text=self.audit_fixture()
        for old,new in [('epoch=1 enters=501','epoch=2 enters=501'),('enters=501','enters=499'),
                        ('returns=500','returns=499'),('enters=1501','enters=500'),
                        ('sample_us=15000000 epoch','sample_us=15000001 epoch'),
                        ('policy_writes=0','policy_writes=1'),('entry=sti-hlt-cli','entry=mwait'),
                        ('monitor=1','monitor=0'),('other_cpus_known=0','other_cpus_known=1'),
                        ('enters=9001','enters=0'),('epoch=1 enters=9001','epoch=0 enters=9001'),
                        ('ready=100','ready=100 ready=100'),('ready=100','ready=bad')]:
            with self.subTest(old=old):self.assertIsNone(phase_idle_entry(text.replace(old,new,1),0,30000000))
        self.assertIsNone(phase_idle_entry(text+'cpu-idle-entry: truncated\n',0,30000000))
        self.assertIsNone(phase_idle_entry(text+'cpu-idle-audit: truncated\n',0,30000000))

    def prereq_fixture(self):
        return self.audit_fixture()+'cpu-idle-prereq: v=1 epoch=1 max=20 b0=1,2,256,0 b1=4,4,513,0 b2=0,0,2,0 apic=4276095232,4276095232 misc=8716425,8716425\n'

    def test_prerequisites(self):
        from hardware_cpu_load import idle_prerequisites
        p=idle_prerequisites(self.prereq_fixture())
        self.assertEqual(p['topology']['logical_per_core'],2)
        self.assertEqual(p['topology']['logical_per_package'],4)
        self.assertEqual(p['topology']['cores_per_package'],2)
        self.assertEqual(p['config_start']['bsp'],1)
        self.assertEqual(p['config_start']['x2apic_enabled'],0)
        self.assertTrue(p['monitor_fsm_consistent']);self.assertFalse(p['configuration_changed'])
        self.assertTrue(p['mwait_extensions'] and p['masked_interrupt_break'])
        self.assertEqual(p['other_cpus_state'],'unknown');self.assertFalse(p['remote_observation'])
        self.assertEqual(load_result(self.prereq_fixture())['idle_prerequisites'],p)
        changed=self.prereq_fixture().replace('misc=8716425,8716425','misc=8716425,0')
        self.assertTrue(idle_prerequisites(changed)['configuration_changed'])
        self.assertFalse(idle_prerequisites(changed)['monitor_fsm_consistent'])
        for old,new in [('b1=4,4,513,0','b1=4,4,769,0'),('b2=0,0,2,0','b2=5,8,1026,0'),('b1=4,4,513,0','b1=4,4,513,1')]:
            self.assertIsNone(idle_prerequisites(self.prereq_fixture().replace(old,new))['topology'])
        absent=self.prereq_fixture().replace('max=20','max=6').replace('b0=1,2,256,0','b0=0,0,0,0').replace('b1=4,4,513,0','b1=0,0,0,0').replace('b2=0,0,2,0','b2=0,0,0,0')
        self.assertIsNone(idle_prerequisites(absent)['topology'])

    def test_prerequisite_refusals(self):
        from hardware_cpu_load import idle_prerequisites
        text=self.prereq_fixture()
        for old,new in [('v=1','v=2'),('v=1 epoch=1','v=1 epoch=2'),('max=20','max=6'),
                        ('b0=1,2,256,0','b0=1,2,256'),('b0=1,2,256,0','b0=1,2,256,-1'),
                        ('b0=1,2,256,0',f'b0=1,2,256,{2**32}'),('misc=8716425,8716425',f'misc=8716425,{2**64}'),
                        ('max=20','max=20 max=20'),('max=20','unknown=20'),('b0=1,2,256,0','b0=bad')]:
            with self.subTest(old=old):self.assertIsNone(idle_prerequisites(text.replace(old,new,1)))
        self.assertIsNone(idle_prerequisites(self.audit_fixture()))
        self.assertIsNone(idle_prerequisites(text+'cpu-idle-prereq: truncated\n'))
        self.assertIsNone(idle_prerequisites(text.replace('cpu-idle-audit:','missing-audit:')))

    def test_mwait_receipt(self):
        from hardware_cpu_load import mwait_result
        receipt='cpu-mwait: v=1 admitted=1 epoch=1 hint=0 ext=1 cap=32 limit_us=20000 tries=32 returns=32 max_us=10000 fault=0 hlt=32 rechecks=0 tick_begin=20 tick_end=51\n'
        text=self.prereq_fixture()+receipt
        self.assertEqual(mwait_result(text)['status'],'PASS')
        self.assertEqual(load_result(text)['mwait']['status'],'PASS')
        for old,new in [('max_us=10000','max_us=20001'),('fault=0','fault=1'),('hlt=32','hlt=31'),('tick_end=51','tick_end=20'),('max_us=10000','max_us=0')]:
            self.assertEqual(mwait_result(text.replace(old,new))['status'],'FAILED_OR_INCOMPLETE')
        for old,new in [('leaf5_a=64','leaf5_a=128'),('leaf5_b=64','leaf5_b=128'),('hint=0','hint=16'),('ext=1','ext=0'),('cap=32','cap=64'),('limit_us=20000','limit_us=500000'),('tries=32','tries=33'),('returns=32','returns=31'),('admitted=1 epoch=1','admitted=1 epoch=2'),('max_us=10000','max_us=10000 max_us=10000')]:
            self.assertIsNone(mwait_result(text.replace(old,new)))
        self.assertIsNone(mwait_result(text+receipt))
        self.assertIsNone(mwait_result(self.audit_fixture()+receipt))
        self.assertEqual(mwait_result('cpu-mwait: v=1 admitted=0 fallback=hlt\n'),{'status':'refused','fallback':'hlt'})
        self.assertIsNone(mwait_result(self.prereq_fixture()))

    def test_deeper_mwait_receipt(self):
        from hardware_cpu_load import mwait_result
        receipt='cpu-mwait: v=2 admitted=1 epoch=1 hint=16 ext=1 cap=32 limit_us=20000 tries=32 returns=32 max_us=10000 fault=0 hlt=32 rechecks=0 tick_begin=20 tick_end=51\n'
        deep='cpu-mwait-deep: v=1 epoch=1 arat=1 timer=1 tsc=640000000 core_c3=320000000 package_c3=0\n'
        text=self.prereq_fixture()+receipt+deep
        r=mwait_result(text);self.assertEqual(r['status'],'PASS')
        self.assertTrue(r['residency']['core_c3_observed']);self.assertFalse(r['residency']['package_c3_observed'])
        self.assertFalse(mwait_result(text.replace('core_c3=320000000','core_c3=0'))['residency']['core_c3_observed'])
        for old,new in [('max_us=10000','max_us=20001'),('fault=0','fault=3'),('timer=1','timer=0')]:
            r=mwait_result(text.replace(old,new));self.assertEqual(r['status'],'FAILED_OR_INCOMPLETE');self.assertFalse(r['residency']['valid'])
        for old,new in [('arat=1','arat=0'),('hint=16','hint=32'),('core_c3=320000000','core_c3=640000001'),('e2_end=1032','e2_end=1033'),('timer=1','timer=1 timer=1'),('leaf5_d=286531872','leaf5_d=286531616')]:
            self.assertIsNone(mwait_result(text.replace(old,new)),(old,new))
        self.assertIsNone(mwait_result(text+deep));self.assertIsNone(mwait_result(text.replace(deep,'')))
        self.assertEqual(mwait_result('cpu-mwait: v=2 admitted=0 fallback=hlt\n'),{'status':'refused','fallback':'hlt'})

    def test_air71_mwait(self):
        from hardware_cpu_load import air71_mwait_result as parse, mwait_result
        text = self.prereq_fixture()+(
            "cpu-mwait: v=2 admitted=1 epoch=1 hint=16 ext=1 cap=32 limit_us=20000 tries=32 returns=32 max_us=10000 fault=0 hlt=32 rechecks=0 tick_begin=520 tick_end=551\n"
            "cpu-mwait-deep: v=1 epoch=1 arat=1 timer=1 tsc=640000000 core_c3=320000000 package_c3=0\n")
        row = "cpu-air71-mwait: v=1 counts=4,0,7,1,32,32,32,9999,320,351,0\n"
        cpu = dict(mwait=mwait_result(text),pair=dict(passed=True),wake=dict(managed_cpu=0))
        r = parse(row,cpu)
        self.assertTrue(r["passed"])
        self.assertEqual((r["core_c3_bp"],r["package_c3_bp"],r["remote_state"]),(5000,0,"unknown"))
        for old,new in (("4,0","4,3"), ("0,7","0,1"), ("32,32","31,31"),
                        ("9999","20001"), ("351","521")):
            self.assertFalse(parse(row.replace(old,new),cpu)["passed"])
        self.assertIsNone(parse(row+row,cpu))
        self.assertFalse(parse(row,dict(cpu,pair=None))["passed"])
        self.assertFalse(parse(row,dict(cpu,mwait=None))["passed"])

    def test_profile_is_distinct(self):
        dp='ram-usb-v1-mwait-c3-laptop-probe-12345678'
        self.assertTrue(boot.LAPTOP_PROBE_RE.fullmatch(dp))
        c=boot.limine_config('a'*16,dp)
        self.assertIn('srvros.idle=mwait-c3-test',c);self.assertNotIn('srvros.idle=mwait-wakeup-test',c)
        self.assertIn('srvros.capture=cpu-load',c)
        with self.assertRaises(ValueError):boot.stage(mwait_deep_test=True)
        with self.assertRaises(ValueError):boot.stage(cpu_load_capture=True,mwait_deep_test=True,mwait_wakeup_test=True)
        mw='ram-usb-v1-mwait-laptop-probe-12345678'
        self.assertTrue(boot.LAPTOP_PROBE_RE.fullmatch(mw))
        self.assertIn('srvros.idle=mwait-wakeup-test',boot.limine_config('a'*16,mw))
        with self.assertRaises(ValueError):boot.stage(mwait_wakeup_test=True)
        v='ram-usb-v35-laptop-probe-12345678'
        self.assertTrue(boot.LAPTOP_PROBE_RE.fullmatch(v))
        c=boot.limine_config('a'*16,v)
        for token in ('srvros.capture=cpu-load','srvros.power=read-only','srvros.smc=read-only'):
            self.assertIn(token,c)
        for token in ('srvros.idle=mwait-wakeup-test','srvros.aml','srvros.capture=desktop-idle','srvros.desktop=trial'):
            self.assertNotIn(token,c)

if __name__=='__main__':unittest.main()
