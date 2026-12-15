import base64
import struct
import unittest

import hardware_boot as boot
from hardware_haswell_backing import backing_result
from test_hardware_haswell_tilectl import fixture_v2


def fixture_v3(maximum=False):
    text=fixture_v2(maximum).replace('v=2','v=3').replace('fences=16 upper=unknown','fences=32 upper=linux-model-32')
    for line in text.splitlines():
        if not line.startswith('hsw-backing-meta:'):continue
        values=list(struct.unpack('<50Q16Q3Q5I',base64.b64decode(line.split('data=')[1])))
        values=values[:66]+[0]*16+values[66:];values[85]+=96
        text=text.replace(line,line.split('data=')[0]+'data='+base64.b64encode(struct.pack('<50Q32Q3Q5I',*values)).decode())
    return text


def change_v3(text,index,value,phase=0):
    line=next(x for x in text.splitlines() if x.startswith(f'hsw-backing-meta: v=3 phase={phase}'))
    values=list(struct.unpack('<50Q32Q3Q5I',base64.b64decode(line.split('data=')[1])))
    values[index]=value
    return text.replace(line,line.split('data=')[0]+'data='+base64.b64encode(struct.pack('<50Q32Q3Q5I',*values)).decode())


class LinuxFenceReceiptTests(unittest.TestCase):
    def test_32_rows_are_model_coverage_not_authority(self):
        for maximum,count in ((False,1056),(True,1536)):
            r=backing_result(fixture_v3(maximum));self.assertEqual(r['count'],count)
            self.assertEqual(r['source_version'],3);self.assertEqual(len(r['samples'][0]['fences']),32)
            self.assertEqual(r['samples'][0]['window_reads'],count+193)
            self.assertEqual(r['linux_model_unique_candidate'],not maximum) # Max fixture intentionally has mismatched fence pitch/extent.
            self.assertFalse(r['reference_count_discrepancy_resolved'])
            self.assertFalse(r['unique_fence_proven']);self.assertFalse(r['ownership']);self.assertFalse(r['hardware_authority'])
            self.assertEqual(r['maps'],10)
    def test_upper_change_all_ones_and_missing_rows_refuse(self):
        text=fixture_v3()
        for bad in (change_v3(text,81,1,1),change_v3(text,66,0xffffffff),change_v3(text,85,1153),
                    text.replace('upper=linux-model-32','upper=unknown'),text.replace('fences=32','fences=16'),
                    text.replace('meta: v=3 phase=1','meta: v=2 phase=1'),text.replace('v=3','v=2')):
            self.assertIsNone(backing_result(bad))
    def test_upper_overlap_removes_model_candidate_uniqueness(self):
        text=fixture_v3();duplicate=(0x41f02b<<32)|1
        for phase in (0,1):text=change_v3(text,81,duplicate,phase)
        r=backing_result(text)
        self.assertEqual(r['lower_fence_candidates'],[0]);self.assertEqual(r['linux_model_fence_candidates'],[0,31])
        self.assertFalse(r['linux_model_unique_candidate']);self.assertFalse(r['unique_fence_proven'])
    def test_config_is_separate_and_requires_cpu_modifier(self):
        conf=boot.limine_config('x','ram-usb-v3-hsw-laptop-probe-1234abcd-auto-return')
        for token in ('srvros.hsw-fences=linux-model-32','srvros.hsw-cpu-control=read-only','srvros.capture=haswell-backing'):self.assertIn(token,conf)
        for version in (1,2):self.assertNotIn('srvros.hsw-fences=',boot.limine_config('x',f'ram-usb-v{version}-hsw-laptop-probe-1234abcd-auto-return'))
        for extra in ({},{'haswell_backing_capture':True},{'haswell_tilectl':True}):
            with self.assertRaises(ValueError):boot.stage(haswell_linux_fences=True,laptop_probe_volume='1234abcd',**extra)
        with self.assertRaises(ValueError):boot.stage(haswell_linux_fences=True,haswell_tilectl=True,haswell_backing_capture=True,laptop_probe_volume='1234abcd',power_telemetry=True)
        for token in ('srvros.power=','srvros.aml=','srvros.battery=','srvros.ap=','srvros.idle='):self.assertNotIn(token,conf)


class SlotSurveyTests(unittest.TestCase):
    def test_slot_receipt(self):
        from hardware_haswell_backing import slot_observation
        from test_haswell_layout_proposal import captured_fixture
        summary = ("hsw-slots: v=1 pages=1184 passes=2 reads=4736 maps=8 retained=0 elapsed_us=1200 "
                   "occupied0=1 present0=0 occupied1=1 present1=1 writes=0 ownership=0")
        rows = "".join(f"hsw-slots-progress: read-only pass={i}/2 no input required\n" for i in (1,2))
        text = captured_fixture().replace("laptop-capture:", rows + summary + "\nlaptop-capture:")
        self.assertFalse(slot_observation(text)["both_zero"])
        for bad in (text.replace("elapsed_us=1200", "elapsed_us=100001"), text+"\n"+summary,
                    text.replace("present1=1", "present1=2"), text.replace("pass=1", "pass=2"),
                    text.replace("retained=0", "retained=1"), text.replace("occupied0=1", "occupied0=1185")):
            with self.assertRaises(ValueError):
                slot_observation(bad)

    def test_slots_are_opt_in(self):
        version = "ram-usb-v4-hsw-laptop-probe-1234abcd-auto-return"
        config = boot.limine_config("a"*16, version)
        self.assertIn("srvros.hsw-slots=observe", config)
        self.assertNotIn("srvros.hsw-slots=", boot.limine_config("a"*16, version.replace("v4-", "v3-")))
        with self.assertRaises(ValueError):
            boot.stage(laptop_probe_volume="1234abcd", haswell_slots=True)

    def test_table_profile(self):
        version = "ram-usb-v5-hsw-laptop-probe-1234abcd-auto-return"
        config = boot.limine_config("a"*16, version)
        for token in ("srvros.hsw-table=observe", "srvros.hsw-slots=observe", "srvros.hsw-fences=linux-model-32"):
            self.assertIn(token, config)
        self.assertNotIn("srvros.hsw-table=", boot.limine_config("a"*16, version.replace("v5-", "v4-")))
        with self.assertRaises(ValueError):
            boot.stage(laptop_probe_volume="1234abcd", haswell_table=True)

    def test_opregion(self):
        import subprocess
        from hardware_haswell_backing import opregion_observation
        version = "ram-usb-v12-hsw-laptop-probe-1234abcd-auto-return"
        self.assertIn("srvros.hsw-opregion=observe",boot.limine_config("a"*16,version))
        self.assertNotIn("hsw-opregion",boot.limine_config("a"*16,version.replace("v12-", "v11-")))
        with self.assertRaises(ValueError):
            boot.stage(laptop_probe_volume="1234abcd",haswell_opregion=True)
        adapter = boot.ROOT / "build/tests/hsw-backing-adapter"
        if not adapter.is_file():
            self.skipTest("make test-haswell-backing builds the adapter")
        text = subprocess.check_output([adapter,"opregion"],text=True)
        result = opregion_observation(text)
        self.assertEqual(result["fields"]["drdy"],1)
        self.assertFalse(result["hardware_authority"])
        absent = opregion_observation(subprocess.check_output([adapter,"opregion","6"],text=True))
        self.assertEqual(absent["reads_per_pass"],7)
        self.assertTrue(all(v is None for v in absent["fields"].values()))
        for before,after in (("boxes=7 reads=13","boxes=0 reads=7"),("checks=3","checks=2"),
                             ("length=258048","length=4096"),("swsci=32768","swsci=0")):
            self.assertIn(before,text)
            with self.assertRaises(ValueError):
                opregion_observation(text.replace(before,after))
        for fault in ("1","2","3","4","5"):
            refused = subprocess.check_output([adapter,"opregion",fault],text=True)
            self.assertIn("hsw-opregion: REFUSED",refused)
            self.assertNotIn("completed=yes",refused)
            if fault=="4":
                self.assertIn("retained=1 checks=",refused)

    def test_gt(self):
        import subprocess
        from hardware_haswell_backing import gt_observation
        version = "ram-usb-v11-hsw-laptop-probe-1234abcd-auto-return"
        self.assertIn("srvros.hsw-gt=observe",boot.limine_config("a"*16,version))
        self.assertNotIn("hsw-gt",boot.limine_config("a"*16,version.replace("v11-", "v10-")))
        with self.assertRaises(ValueError):
            boot.stage(laptop_probe_volume="1234abcd",haswell_gt=True)
        adapter = boot.ROOT / "build/tests/hsw-backing-adapter"
        if not adapter.is_file():
            self.skipTest("make test-haswell-backing builds the adapter")
        text = subprocess.check_output([adapter,"gt"],text=True)
        result = gt_observation(text)
        self.assertTrue(result["both_zero"])
        self.assertFalse(result["hardware_authority"])
        busy = gt_observation(subprocess.check_output([adapter,"gt","5"],text=True))
        self.assertFalse(busy["both_zero"])
        self.assertFalse(busy["ownership"])
        for before,after in (("phase=1 request=0","phase=1 request=1"),("ack=0 asls","ack=4294967295 asls"),
                             ("maps=4 retained=0","maps=3 retained=0"),("phase=0 request","phase=1 request")):
            self.assertIn(before,text)
            with self.assertRaises(ValueError):
                gt_observation(text.replace(before,after))
        for fault in ("1","2","3","4"):
            refused = subprocess.check_output([adapter,"gt",fault],text=True)
            self.assertNotIn("completed=yes",refused)
            if fault=="4":
                self.assertIn("retained=1 writes=0 ownership=0",refused)

    def test_flush(self):
        import subprocess
        from hardware_haswell_backing import flush_observation
        version = "ram-usb-v10-hsw-laptop-probe-1234abcd-auto-return"
        self.assertIn("srvros.hsw-flush=cpu-only",boot.limine_config("a"*16,version))
        self.assertNotIn("hsw-flush",boot.limine_config("a"*16,version.replace("v10-", "v9-")))
        with self.assertRaises(ValueError):
            boot.stage(laptop_probe_volume="1234abcd",haswell_flush=True)
        adapter = boot.ROOT / "build/tests/hsw-backing-adapter"
        if not adapter.is_file():
            self.skipTest("make test-haswell-backing builds the adapter")
        text = subprocess.check_output([adapter,"flush"],text=True)
        result = flush_observation(text)
        self.assertEqual(result["frame_delta"],11)
        self.assertEqual(result["crossed"],0)
        self.assertEqual(result["samples_us"],[2151]*12)
        self.assertFalse(result["hardware_authority"])
        for before,after in (("crossed=0","crossed=13"),("delta=11","delta=10"),
                             ("wb=3","wb=1"),("i=11 us=","i=9 us="),("lines=67584","lines=1")):
            self.assertIn(before,text)
            with self.assertRaises(ValueError):
                flush_observation(text.replace(before,after))
        for fault,reason in enumerate(("cache-before","timeout","guard","cache-after"),1):
            refused = subprocess.check_output([adapter,"flush",str(fault)],text=True)
            self.assertIn("hsw-flush: REFUSED reason="+reason,refused)
            self.assertIn("hsw-copy: REFUSED stage=flush held=3",refused)
            self.assertNotIn("completed=yes",refused)

    def test_copy(self):
        import subprocess
        from hardware_haswell_backing import copy_observation
        version = "ram-usb-v9-hsw-laptop-probe-1234abcd-auto-return"
        self.assertIn("srvros.hsw-copy=cpu-only",boot.limine_config("a"*16,version))
        self.assertNotIn("hsw-copy",boot.limine_config("a"*16,version.replace("v9-", "v8-")))
        with self.assertRaises(ValueError):
            boot.stage(laptop_probe_volume="1234abcd",haswell_copy=True)
        adapter = boot.ROOT / "build/tests/hsw-backing-adapter"
        if not adapter.is_file():
            self.skipTest("make test-haswell-backing builds the adapter")
        text = subprocess.check_output([adapter,"copy"],text=True)
        from hardware_haswell_backing import ram_observation
        retry = subprocess.check_output([adapter,"retry"],text=True)
        self.assertEqual(ram_observation(retry)["external_range"],[0x801b1000,0x805b2000])
        self.assertEqual(copy_observation(retry)["released"],3)
        limit = subprocess.check_output([adapter,"retry","8"],text=True)
        self.assertEqual(ram_observation(limit)["external_pages"],4096)
        self.assertEqual(copy_observation(limit)["released"],3)
        for fault in ("5","6","7"):
            rejected = subprocess.check_output([adapter,"retry",fault],text=True)
            self.assertNotIn("hsw-ram:",rejected)
            self.assertNotIn("hsw-copy:",rejected)
        for bad in (retry.replace("pages=1025 kind=", "pages=1026 kind="),
                    retry.replace("reserved=1025 general=0", "reserved=1024 general=1")):
            with self.assertRaises(ValueError):
                copy_observation(bad)
        result = copy_observation(text)
        self.assertEqual(result["buffers"],[0x10000000,0x10800000])
        self.assertEqual(result["source"],0x11000000)
        self.assertFalse(result["hardware_authority"])
        for before,after in (("released=3","released=2"),("matched=2","matched=1"),
                             ("src=285212672","src=268435456"),("guards=3","guards=2"),
                             ("gpu_writes=0","gpu_writes=1")):
            self.assertIn(before,text)
            with self.assertRaises(ValueError):
                copy_observation(text.replace(before,after))
        for fault,stage in enumerate(("allocation","before","after","preflight"),1):
            refused = subprocess.check_output([adapter,"copy",str(fault)],text=True)
            self.assertIn("hsw-copy: REFUSED stage="+stage,refused)
            self.assertNotIn("completed=yes",refused)

    def test_ram(self):
        import subprocess
        from hardware_haswell_backing import ram_observation
        version = "ram-usb-v8-hsw-laptop-probe-1234abcd-auto-return"
        self.assertIn("srvros.hsw-ram=observe",boot.limine_config("a"*16,version))
        self.assertNotIn("hsw-ram",boot.limine_config("a"*16,version.replace("v8-", "v7-")))
        with self.assertRaises(ValueError):
            boot.stage(laptop_probe_volume="1234abcd",haswell_ram=True)
        adapter = boot.ROOT / "build/tests/hsw-backing-adapter"
        if not adapter.is_file():
            self.skipTest("make test-haswell-backing builds the adapter")
        text = subprocess.check_output([adapter,"ram"],text=True)
        result = ram_observation(text)
        self.assertEqual(result["free_candidates"],[0x11000000,0x12000000])
        self.assertEqual(result["tags"]["dma"],1)
        self.assertEqual(result["tags"]["free"],1025)
        self.assertFalse(result["allocated"])
        for before,after in (("free=1025","free=1026"),("allocated=0","allocated=1"),
                             ("external=272891904","external=272896000"),
                             ("a=285212672","a=268435456"),("a=285212672","a=276824064"),
                             ("b=301989888","b=285212672")):
            self.assertIn(before,text)
            with self.assertRaises(ValueError):
                ram_observation(text.replace(before,after))

    def test_physical(self):
        import subprocess
        from hardware_haswell_backing import physical_observation
        version = "ram-usb-v7-hsw-laptop-probe-1234abcd-auto-return"
        self.assertIn("srvros.hsw-physical=observe",boot.limine_config("a"*16,version))
        self.assertNotIn("hsw-physical",boot.limine_config("a"*16,version.replace("v7-", "v6-")))
        with self.assertRaises(ValueError):
            boot.stage(laptop_probe_volume="1234abcd",haswell_physical=True)
        adapter = boot.ROOT / "build/tests/hsw-backing-adapter"
        if not adapter.is_file():
            self.skipTest("make test-haswell-backing builds the adapter")
        text = subprocess.check_output([adapter,"physical"],text=True)
        bounded = physical_observation(subprocess.check_output([adapter,"fragmented"],text=True))
        self.assertFalse(bounded["reconstructed"])
        self.assertEqual(len(bounded["spans"]),48)
        self.assertGreater(bounded["runs"],48)
        result = physical_observation(text)
        self.assertTrue(result["reconstructed"])
        self.assertEqual(result["linear_pages"],1057)
        self.assertEqual(result["first_outside"],1057)
        self.assertEqual(result["outside_stolen"],2)
        self.assertFalse(result["hardware_authority"])
        for before,after in (("linear=1057","linear=1056"),("outside=2","outside=1"),
                             ("start=0 end=1056","start=1 end=1056"),("end=524288 raw","end=524287 raw")):
            with self.assertRaises(ValueError):
                physical_observation(text.replace(before,after))

    def test_route(self):
        import subprocess
        from hardware_haswell_backing import route_observation
        version = "ram-usb-v6-hsw-laptop-probe-1234abcd-auto-return"
        self.assertIn("srvros.hsw-route=observe",boot.limine_config("a"*16,version))
        self.assertNotIn("hsw-route",boot.limine_config("a"*16,version.replace("v6-", "v5-")))
        with self.assertRaises(ValueError):
            boot.stage(laptop_probe_volume="1234abcd",haswell_route=True)
        adapter = boot.ROOT / "build/tests/hsw-backing-adapter"
        if not adapter.is_file():
            self.skipTest("make test-haswell-backing builds the adapter")
        text = subprocess.check_output([adapter,"route"],text=True)
        result = route_observation(text)
        self.assertEqual(result["delta"],13)
        self.assertAlmostEqual(result["estimated_hz"],60,delta=1)
        self.assertTrue(result["sole_sampled_path"])
        self.assertFalse(result["hardware_authority"])
        self.assertFalse(route_observation(text.replace("i=14 a=0","i=14 a=1"))["sole_sampled_path"])
        for before,after in (("matched=26","matched=25"),("i=24 a=","i=22 a="),
                             ("frame1=12","frame1=4294967296"),("i=8 a=","i=8 a=1")):
            with self.assertRaises(ValueError):
                route_observation(text.replace(before,after))

    def test_full_table_adapter(self):
        import subprocess
        from hardware_haswell_backing import table_observation
        adapter = boot.ROOT / "build/tests/hsw-backing-adapter"
        if not adapter.is_file():
            self.skipTest("make test-haswell-backing builds the adapter")
        text = subprocess.check_output([adapter,"table"],text=True)
        result = table_observation(text)
        self.assertEqual(result["suffix_start"],85152)
        self.assertEqual(result["first_pte"],result["last_pte"])
        self.assertEqual(result["ranges"][0]["zero"],2366)
        self.assertEqual(result["ranges"][1]["same_as_first"],262144)
        self.assertEqual(result["ranges"][2]["invalid"],1)
        self.assertEqual(result["ranges"][3]["invalid"],0)
        self.assertFalse(result["hardware_authority"])
        for before, after in (("maps=1024", "maps=1023"),("suffix=85152","suffix=85151"),
                              ("start=81920","start=81921"),("zero=2366","zero=236600"),
                              ("longest=1183","longest=1184 fit0=1"),("passes=2","passes=1"),
                              ("pass=2/2 read-only GGTT","pass=1/2 read-only GGTT")):
            self.assertIn(before,text)
            with self.assertRaises(ValueError):
                table_observation(text.replace(before,after))


if __name__ == "__main__":
    unittest.main()
