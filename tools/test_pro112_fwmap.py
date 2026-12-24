import unittest
from copy import deepcopy

import pro112_fwmap as fw

MAP = """pro112-fwmap: exited=1 crc=0x0000000001234567 count=87 stride=48 authority=none
pro112-fwmap: page=0x000000007af7a000 start=0x000000007af79000 pages=108 kind=0 attrs=0x0000000000000008
pro112-fwmap: page=0x000000007af7b000 start=0x000000007af79000 pages=108 kind=0 attrs=0x0000000000000008"""
BOOT = f"""pro112-fwmap: phase=0 cpu=0 smi=50 us=40
{MAP}
pro112-census: phase=0 begin=50
pro112-census: phase=1 begin=70
pro112-fwmap: phase=1 cpu=0 smi=50 us=90
pro112-fence-state: phase=0 command=6
pro112-draincheck: ok=1 reads=66
pro112-fwmap: phase=2 cpu=0 smi=50 us=180
xhci: firmware handoff=OS-owned
pro112-usbowner: stage=2 us=250
pro112-fwmap: phase=3 cpu=0 smi=50 us=280"""
FINAL = BOOT + f"""
pro112-usbowner: stage=3 us=300
pro112-usbdma: planned=1 after_halt=1 pages=63 release=0
pro112-fwmap: phase=4 cpu=0 smi=50 us=500
{MAP}"""
OBS = dict(census=dict(phases=[dict(begin=50, masters=[fw.CARD]), dict(end=80, masters=[fw.CARD]),
                               dict(masters=[]), dict(end=450, masters=[])]),
           interrupts=dict(cpu=0), sample=dict(raw_samples=[[[28, 0x41000000], [28, 0x41000000]]]*2,
                                              passes=[dict(slot_begin=60, slot_end=65),
                                                      dict(slot_begin=70, slot_end=75)]),
           fence=dict(checked_us=[100, 110, 120, 440]), drain_check=dict(begin_us=150, end_us=170),
           usb_owner=dict(samples=[dict(us=200), {}, dict(us=250), dict(us=300)]))


class FirmwareMap(unittest.TestCase):
    def test_exit_is_not_exclusion(self):
        for end, delta in [(50, 0), (55, 5), (2, 2**32-48)]:
            report = fw.receipts(BOOT, FINAL.replace("50 us=500", f"{end} us=500"), OBS)
            self.assertEqual(report["smi_deltas_mod32"], [0, 0, 0, delta])
            self.assertEqual(report["smi_counter_changed"], bool(delta))
            self.assertTrue(report["boot_services_exited"])
            self.assertFalse(report["root"]["runtime"])
            for key in ("firmware_exclusion_proven", "native_takeover_authorized",
                        "continuous_dma_proven", "continuous_irq_proven", "independent_recovery_proven"):
                self.assertIs(report[key], False)

    def test_initial_sample_joined_to_pci_status(self):
        status = "Pro11,2: checking large PCI configuration pages before enumeration"
        self.assertEqual(fw.receipts(status + BOOT, status + FINAL, OBS),
                         fw.receipts(BOOT, FINAL, OBS))
        for boot, final in [(status + BOOT, FINAL), (BOOT, status + FINAL),
                            ("noise" + BOOT, "noise" + FINAL),
                            (status*2 + BOOT, status*2 + FINAL),
                            (status + BOOT.replace("phase=0", "phase=1"),
                             status + FINAL.replace("phase=0", "phase=1")),
                            (BOOT.replace(fw.PREFIX, status + fw.PREFIX),
                             FINAL.replace(fw.PREFIX, status + fw.PREFIX))]:
            with self.subTest(first=boot.splitlines()[0]), self.assertRaises(ValueError):
                fw.receipts(boot, final, OBS)

    def test_disabled_windows(self):
        report = fw.isolation_gaps(OBS)
        self.assertEqual(report["between_pre_and_post_fence_windows_us"], 75)
        self.assertEqual(report["after_inventory_to_exit_check_us"], 270)
        for key in ("masters", "status", "clock"):
            obs = deepcopy(OBS)
            if key == "masters":
                obs["census"]["phases"][3]["masters"].append(fw.CARD)
            elif key == "status":
                obs["sample"]["raw_samples"][1][-1][1] |= 1 << 25
            else:
                obs["sample"]["passes"][1]["slot_end"] = 105
            with self.assertRaises(ValueError):
                fw.isolation_gaps(obs)

    def test_split_runtime(self):
        split = MAP.replace("7af79000 pages=108", "7af7a000 pages=1", 1).replace(
            "7af79000 pages=108 kind=0 attrs=0x0", "7af7b000 pages=1 kind=6 attrs=0x8")
        report = fw.receipts(BOOT.replace(MAP, split), FINAL.replace(MAP, split), OBS)
        self.assertTrue(report["root"]["runtime"])
        self.assertFalse(report["irta"]["runtime"])

    def test_ambiguous_or_malformed(self):
        for old, new in [("phase=2 cpu=0", "phase=2 cpu=1"), ("phase=4", "phase=3"),
                         ("50 us=500", "4294967296 us=500"), ("exited=1", "exited=0"),
                         ("stride=48", "stride=44"), ("count=87", "count=4097"),
                         ("7af79000", "7af79001"), ("7af7b000", "7af7a000"),
                         ("us=180", "us=169"), ("us=280", "us=320"),
                         ("pages=108", "pages=1"), ("pages=108", "pages=18446744073709551615"),
                         ("kind=0", "kind=4294967296"), ("stage=2", "stage=3"),
                         ("phase=1 cpu=0", "refused=9 phase=1")]:
            with self.subTest(old=old), self.assertRaises(ValueError):
                fw.receipts(BOOT.replace(old, new), FINAL.replace(old, new), OBS)

    def test_terminal_cpu_and_counter(self):
        from test_pro112_usb_dma import DMA_SCREEN, DmaTest
        fixture = DmaTest()
        fixture.setUp()
        record = dict(fixture.record, firmware_map=fw.receipts(BOOT, FINAL, OBS))
        screen = DMA_SCREEN + "\nEFI exit=1 cpu=0 smi=52 delta=2 us=160000"
        result = fw.witness(record, screen)
        self.assertEqual(result["terminal_smi"]["since_last_log_us"], 159500)
        self.assertFalse(result["terminal_smi"]["firmware_exclusion_proven"])
        for old, new in [("exit=1", "exit=0"), ("cpu=0", "cpu=1"), ("smi=52", "smi=50"),
                         ("delta=2", "delta=0"), ("160000", "99999"), ("-00", "-01")]:
            with self.subTest(old=old), self.assertRaises(ValueError):
                fw.witness(record, screen.replace(old, new))
        with self.assertRaises(ValueError):
            fw.witness(record, DMA_SCREEN)

    def test_changed_or_duplicate(self):
        for log in [FINAL.replace("count=87", "count=88", 1), FINAL + "\n" + MAP,
                    FINAL.replace("us=90", "us=91"), FINAL.replace(MAP, "", 1),
                    FINAL.replace("phase=4", "phase=4\nnoise"), BOOT]:
            with self.assertRaises(ValueError):
                fw.receipts(BOOT, log, OBS)
        conflict = MAP.replace("kind=0", "kind=6", 1)
        with self.assertRaises(ValueError):
            fw.receipts(BOOT.replace(MAP, conflict), FINAL.replace(MAP, conflict), OBS)
