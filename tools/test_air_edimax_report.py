import unittest

from air_edimax_report import CHANNEL_G20, CHANNEL_IDLE, CHANNEL_REGS, OneCycle, ReconnectedAtExit, analyze, analyze_auto

RELEASE = "1234567890abcdef"
CLOCK = ("wifi-clock: status=0 write_attempted=1 submitted=1 written=1 complete=1 reads=6 "
         "pbf_before=0x80000 pbf_after=0x80c00 mac_before=0 mac_after=0 status_before=0 status_after=0\n")
COLD = """wifi-firmware-progress: prepared=1 reset=1 upload=1
wifi-firmware: result=0 chunks=6 mac_disabled=1 quarantined=0
"""
PULSE = ("air-edimax-wlan: edges=2 pulsed=1 before=0xff000013 released=0xff000013 "
         "clocks=0xe007ff asic=0x76100002 mac_id=0x76502000 mcu_after=1\n")
RF = ("wifi-rf-table: status=0 complete=1 operations=616 submitted=616 reads=528 exchanges=88 acks=44 "
      "observed=44 equal=43 mismatch_mask=0x20\n")
for i, (reg, byte) in enumerate(zip((*range(1, 16), 19, 20, 21, *range(23, 39), *range(64, 74)), bytes.fromhex(
        "0111733000410000000c00000000002022120033000000000000000000000000002f0080010400080840d093"))):
    RF += (f"wifi-rf-table-value: index={i} address={0x80000000+reg:#x} "
           f"expected={byte} observed={0 if i == 5 else byte}\n")
RF += "wifi-rf-bank5: status=0 complete=1 submitted=952\n"
MAC = "".join(
    f"wifi-mac-{name}: status=0 attempted=1 submitted=1 complete=1 reads={count} "
    "batches_attempted=1 batches_completed=1 ack_mask=1 "
    "mac_before=0 mac_after=0 core_before=0xf000f200 core_after=0xf000f200\n"
    for name, count in zip("route policy protect contention txsw beacon vht buffer fce ampdu".split(),
                           (8, 12, 12, 12, 12, 8, 12, 12, 8, 8))
) + """wifi-mac-route-value: index=0 before=0x03ff0223 after=0x03ff0223
wifi-mac-route-value: index=1 before=0x41201 after=0x41201
wifi-mac-policy-value: index=0 before=0x7f1020 after=0x7f1020
wifi-mac-policy-value: index=1 before=0xa2490 after=0xa2090
wifi-mac-policy-value: index=2 before=0x47d01f0f after=0x47d01f0f
wifi-mac-policy-value: index=3 before=0x3 after=0x13
wifi-mac-protect-value: index=0 before=0x7f40003 after=0x7f40003
wifi-mac-protect-value: index=1 before=0x7f42004 after=0x7f42004
wifi-mac-protect-value: index=2 before=0x1742004 after=0x1742004
wifi-mac-protect-value: index=3 before=0x3f42084 after=0x3f42084
wifi-mac-contention-value: index=0 before=0x1742004 after=0x1742004
wifi-mac-contention-value: index=1 before=0x3f42084 after=0x3f42084
wifi-mac-contention-value: index=2 before=0x583f after=0x583f
wifi-mac-contention-value: index=3 before=0xffff20 after=0xffff20
wifi-mac-txsw-value: index=0 before=0x601 after=0x601
wifi-mac-txsw-value: index=1 before=0x40000 after=0x40000
wifi-mac-txsw-value: index=2 before=0x0 after=0x0
wifi-mac-txsw-value: index=3 before=0x0 after=0x0
wifi-mac-beacon-value: index=0 before=0xf8f0e8e0 after=0xf8f0e8e0
wifi-mac-beacon-value: index=1 before=0x6f77d0c8 after=0x6f77d0c8
wifi-mac-vht-value: index=0 before=0xe3f42004 after=0xe3f42004
wifi-mac-vht-value: index=1 before=0xe3f42084 after=0xe3f42084
wifi-mac-vht-value: index=2 before=0xe3f42104 after=0xe3f42104
wifi-mac-vht-value: index=3 before=0xedcba980 after=0xedcba980
wifi-mac-buffer-value: index=0 before=0x1fbf1f1f after=0x1fbf1f1f
wifi-mac-buffer-value: index=1 before=0xfe9f after=0xfe9f
wifi-mac-buffer-value: index=2 before=0x77723c1f after=0x77723c1f
wifi-mac-buffer-value: index=3 before=0x0 after=0x0
wifi-mac-fce-value: index=0 before=0x5 after=0x5
wifi-mac-fce-value: index=1 before=0x3ff0223 after=0x3ff0223
wifi-mac-ampdu-value: index=0 before=0xaaa99887 after=0xaaa99887
wifi-mac-ampdu-value: index=1 before=0x3ff0223 after=0x3ff0223
wifi-mac-fixed: status=0 complete=1 verified=4 writes=4 submitted=32 reads=28
wifi-mac-board: status=0 complete=1 verified=4 writes=4 submitted=32 reads=28
wifi-ant-snapshot: status=0 complete=1 reads=11 submitted=11 writes=0
wifi-ant-snapshot-value: index=0 value=0xff000013
wifi-ant-snapshot-value: index=1 value=0xe007c9
wifi-ant-snapshot-value: index=2 value=0x33ffef
wifi-ant-snapshot-value: index=3 value=0x6f008843
wifi-ant-snapshot-value: index=4 value=0x19
wifi-ant-fields: status=0 complete=1 valid=1 blocks=2 failed=0 guard_errors=0 submitted=26
wifi-ant-init: status=0 complete=1 verified=5 writes=5 submitted=40 reads=35 guard_errors=0
wifi-ant-init-value: index=0 before=0xff000013 after=0xff000013
wifi-ant-init-value: index=1 before=0xe007c9 after=0xe007ff
wifi-ant-init-value: index=2 before=0x33ffef after=0x33ffef
wifi-ant-init-value: index=3 before=0x6f008843 after=0x6f008843
wifi-ant-init-value: index=4 before=0x19 after=0x19
wifi-rf-probe: status=0 complete=1 reply_valid=1 received=16 bank=0 reg=22 value=68 writes=0
wifi-frontend-value: index=41 address=0x80000016 value=0x44
wifi-trim5-fields: status=0 valid=1 blocks=2 failed=0
wifi-trim5-takeover: initial=68 normalized=1 final=0
wifi-trim5: status=0 complete=1 valid=1 restored=0 operations=3767 submitted=3767 trim=68
"""
LOG = f"""desktop-home: starting deskd; Ctrl+Alt+Esc returns to monitor
air-edimax: starting radio and surveying the network
{COLD}{CLOCK}{MAC}{RF}wifi-ui-command: role=settings action=connect result=0 generation=1
air-edimax-data: version=1 epoch=1 dhcp=1 gateway_ping=1 dns=1
wifi-ui-command: role=settings action=disconnect result=0 generation=1
wifi-encrypted5: version=2 epoch=1 keys_erased=1 retired=1
wifi-stream5-keys: auth=1 assoc=1 m1=1 m2=1 m3=1 m4=1 activated=1 erased=1 leave=1 unsafe=0 installs=1
wifi-stack5: restored=1 retired=1 empty=1 faults=0 provider_faults=0 pending=0 dropped=0 enqueued=3 submitted=3 completed=3
wifi-desktop5-connection: version=1 generation=1 epoch=1 token=3 disconnected=1 retired=1
wifi-ui-command: role=settings action=connect result=0 generation=2
air-edimax-data: version=1 epoch=2 dhcp=1 gateway_ping=1 dns=1
wifi-ui-command: role=settings action=disconnect result=0 generation=2
wifi-encrypted5: version=2 epoch=2 keys_erased=1 retired=1
wifi-stream5-keys: auth=1 assoc=1 m1=1 m2=1 m3=1 m4=1 activated=1 erased=1 leave=1 unsafe=0 installs=1
wifi-stack5: restored=1 retired=1 empty=1 faults=0 provider_faults=0 pending=0 dropped=0 enqueued=7 submitted=7 completed=7
wifi-desktop5-connection: version=1 generation=2 epoch=2 token=7 disconnected=1 retired=1
wifi-desktop-reconnect5-final: version=1 complete=1 connections=2 disconnects=2 provider_retired=1 return_safe=1
wifi-desktop5-final: started=1 connected=1 requested_disconnect=1 retired=1 return_safe=1
air-edimax: prepared=1 launched=1 two_cycles=1 return_safe=1
desktop-home: options=srvros.storage=ram srvros.desktop-release={RELEASE} srvros.usb-network=edimax5
intel-desktop-pace: fast=222 slow=1 fallback=0
intel-desktop: v=1 step=9 sessions=1 frames=222 retired=223 bound=0 active=0 fault=0 released=1
desktop-home: returned complete=yes; Home remains mounted
"""


class AirEdimaxReport(unittest.TestCase):
    def test_retired(self):
        self.assertEqual(analyze(LOG, RELEASE), 222)

    def test_full_pass_requires_ordered_teardown(self):
        first = next(line for line in LOG.splitlines(True) if line.startswith("wifi-desktop5-connection:"))
        second = next(line for line in LOG.splitlines(True) if "action=connect result=0 generation=2" in line)
        with self.assertRaisesRegex(ValueError, "out of order"):
            analyze(LOG.replace(first + second, second + first), RELEASE)
        for old, new in (("wifi-desktop5-final:", "missing:"), ("requested_disconnect=1", "requested_disconnect=0"),
                         ("retired=1 return_safe=1\nair-edimax:", "retired=0 return_safe=1\nair-edimax:")):
            with self.subTest(field=old), self.assertRaises(ValueError):
                analyze(LOG.replace(old, new), RELEASE)

    def test_one_cycle_requires_complete_evidence(self):
        one = LOG[:LOG.index("wifi-ui-command: role=settings action=connect result=0 generation=2")]
        one += LOG[LOG.index("wifi-desktop-reconnect5-final:"):].replace(
            "complete=1 connections=2 disconnects=2", "complete=0 connections=1 disconnects=1").replace(
            "two_cycles=1", "two_cycles=0")
        with self.assertRaises(OneCycle):
            analyze(one, RELEASE)
        for bad in (one.replace("dns=1", "dns=0"), one.replace("retired=1", "retired=0"),
                    one + "wifi-ui-command: role=settings action=connect result=0 generation=2\n"):
            with self.assertRaises(ValueError) as error:
                analyze(bad, RELEASE)
            self.assertNotIsInstance(error.exception, OneCycle)

    def test_retirement_at_exit_does_not_count_as_disconnect(self):
        log = LOG.replace("wifi-ui-command: role=settings action=disconnect result=0 generation=2",
                          "deskd: exited frames=221 fb_bytes=100").replace(
            "token=7 disconnected=1", "token=7 disconnected=0").replace(
            "complete=1 connections=2 disconnects=2", "complete=0 connections=2 disconnects=1").replace(
            "air-edimax: prepared=1 launched=1 two_cycles=1",
            "air-edimax: prepared=1 launched=1 two_cycles=0").replace(
            "requested_disconnect=1 retired=1", "requested_disconnect=0 retired=0")
        with self.assertRaises(ReconnectedAtExit):
            analyze(log, RELEASE)
        for field in ("deskd: exited", "disconnected=0", "requested_disconnect=0", "activated=1", "m3=1",
                      "keys_erased=1", "provider_faults=0", "completed=7", "provider_retired=1", "fault=0"):
            with self.subTest(field=field), self.assertRaises(ValueError) as error:
                analyze(log.replace(field, "invalid"), RELEASE)
            self.assertIs(type(error.exception), ValueError)

    def test_rejected_is_not_one_cycle(self):
        failed = LOG[:LOG.index("air-edimax-data:")] + (
            "air-edimax-rejected: generation=1 auth=1 assoc=1 m1=1 m2=1 m3=0 status=0 dma_retired=1\n"
            "air-edimax-abort: parent=1 previous=0 return_safe=1\n"
        ) + LOG[LOG.index("desktop-home: options="):]
        with self.assertRaisesRegex(ValueError, "stopped at WPA2 message 3") as error:
            analyze(failed, RELEASE)
        self.assertNotIsInstance(error.exception, OneCycle)
        with self.assertRaisesRegex(ValueError, "expected return_safe=1"):
            analyze(failed.replace("return_safe=1", "return_safe=0"), RELEASE)

    def test_dhcp_abort_is_never_a_partial_pass(self):
        failed = LOG[:LOG.index("air-edimax-data:")] + (
            "air-edimax-dhcp-abort: generation=1 reason=3 retries=1 dma_retired=1\n"
            "wifi-desktop-reconnect5-final: complete=0 provider_retired=1 return_safe=1\n"
        ) + LOG[LOG.index("desktop-home: options="):]
        for code, message in ((3, "timed out"), (4, "polling limit"), (9, "received a NAK")):
            with self.assertRaisesRegex(ValueError, message) as error:
                analyze(failed.replace("reason=3", f"reason={code}"), RELEASE)
            self.assertIs(type(error.exception), ValueError)
        with self.assertRaisesRegex(ValueError, "expected provider_retired=1"):
            analyze(failed.replace("provider_retired=1", "provider_retired=0"), RELEASE)

    def test_auto_discovery(self):
        text = f"""desktop-home: options=srvros.storage=ram srvros.desktop-release={RELEASE} srvros.usb-network=edimax5-auto
{PULSE}air-edimax-mac-reset: sampled=1 before=0x7003 attempted=1 disabled=0x20 mcu_sampled=1
air-edimax-start: mode=resident step=8 mcu=1
wifi-firmware-progress: prepared=0 reset=0 upload=0
wifi-firmware: result=0 chunks=0 mac_disabled=1 quarantined=0
{CLOCK}{MAC}{RF}wifi-eapol5: complete=1 eapol_tx=0 keys=0 authenticated=0
wifi-join5: ok=1 exchange=1 assoc=1 leave=1 unsafe=0 restored=1 authenticated=0 ip_data=0
wifi-desktop-reconnect5-final: version=1 complete=0 connections=0 disconnects=0 provider_retired=0 return_safe=1
wifi-desktop5-final: started=1 connected=0 requested_disconnect=0 retired=0 return_safe=1
air-edimax-auto-result: available=1 parked=1 prepared=1 published=1 visible=1 return_safe=1
"""
        self.assertEqual(analyze_auto(text, RELEASE), "resident")
        with self.assertRaisesRegex(ValueError, "MCU reply failed before clock setup.*received -1"):
            analyze_auto(text + "wifi-mcu-capture: sent=16 received=-1 cc=0 validated=0\n", RELEASE)
        reuse = """air-edimax-reuse: version=1 wlan_reset=0 rf_reset=0 loader_reset=0
air-edimax-start: mode=resident step=8 mcu=1 mac=0 usb=0xc00000 wpdma=0x30 status=0
wifi-radio-reset: result=0 released=1 prepared=1
wifi-mcu-capture: sent=16 received=16 decoded=1 sequence=1 event=0 reported_length=8 mac_disabled=1 failed=0 validated=1
wifi-mac-tail-value: address=0x208 value=0x30
"""
        power = (0x2f2f0505, 0x3d3d3f3f, 0x3d3d3c3f, 0x3f3f3c3f, 0x3d3d3f3f, 0x3c3f, 0x3c003c, 0x3c3c003f, 0x3c3c003c)
        addresses = (0x13b0, 0x1314, 0x1318, 0x131c, 0x1320, 0x1324, 0x13d4, 0x13d8, 0x13dc)
        reuse += "".join(f"wifi-mac-tail-value: address={a:#x} value={v:#x}\n" for a,v in zip(addresses,power))
        rf = RF.replace("equal=43 mismatch_mask=0x20", "equal=41 mismatch_mask=0x70")
        for i, v in enumerate((71, 57, 1), 5):
            tag = f"address={0x80000000+i:#x} expected={65 if i==6 else 0} observed="
            rf = rf.replace(tag+"0", tag+str(v))
        rf = rf.replace("wifi-rf-bank5:", "air-edimax-idle: attempted=1 writes=11 verified=11 complete=1\nwifi-rf-bank5:")
        live = text[:text.index(PULSE)] + reuse + text[text.index("wifi-firmware-progress:"):].replace(RF, rf)
        self.assertEqual(analyze_auto(live, RELEASE), "resident")
        swapped = live.replace("observed=71", "observed=72", 1)
        low = "address=0x80000007 expected=0 observed="
        def clear_low_bit(source):
            return source.replace(low+"1", low+"0").replace("equal=41 mismatch_mask=0x70",
                                                           "equal=42 mismatch_mask=0x30")
        second = clear_low_bit(swapped)
        self.assertEqual(analyze_auto(second, RELEASE), "resident")
        for profile in (live, second):
            for value in range(0x31, 0x40, 2):
                changed = profile.replace("expected=65 observed=57", f"expected=65 observed={value}")
                self.assertEqual(analyze_auto(changed, RELEASE), "resident")
            for value in (0, 0x19, 0x30, 0x38, 0x3a, 0x41, 0x79, 0xb9, 0x13b):
                with self.subTest(r6=value), self.assertRaises(ValueError):
                    analyze_auto(profile.replace("expected=65 observed=57", f"expected=65 observed={value}"), RELEASE)
        for bad in (swapped, clear_low_bit(live), second.replace("mismatch_mask=0x30", "mismatch_mask=0x70"),
                    second.replace("equal=42", "equal=41")):
            with self.assertRaises(ValueError):
                analyze_auto(bad, RELEASE)
        channel = live.replace("air-edimax-reuse: version=1", "air-edimax-reuse: version=2")
        band = "wifi-5ghz-band: status=0 complete=1 restored=1 phase=7 operations=2507 network_out=0\n"
        with self.assertRaisesRegex(ValueError, "phase 1 after 49"):
            analyze_auto(live + "wifi-5ghz-band: status=4 complete=0 phase=1 operations=49\n", RELEASE)
        for high, pa, writes in ((True, True, 34), (True, False, 23), (False, True, 30), (False, False, 19)):
            values = list(CHANNEL_G20)
            if not high:
                values[19:24] = [0]*5
            if not pa:
                values[31:] = [0]*11
            log = channel + "".join(
                f"air-edimax-channel-value: index={i} address={a:#x} before={values[i]:#x} idle={CHANNEL_IDLE[i]:#x}\n"
                for i, a in enumerate(CHANNEL_REGS))
            log += (f"air-edimax-channel: sampled=42 writes={writes} verified=42 "
                    f"commands={74+3*(writes-4)} complete=1\n" + band)
            self.assertEqual(analyze_auto(log, RELEASE), "resident")
        for token in ("air-edimax-channel:", "verified=42", "sampled=42", "writes=19", "commands=119",
                      "before=0x63707400", "idle=0xc9540000", "address=0x8006003b", "operations=2507",
                      "air-edimax-channel-value: index=11", "air-edimax-reuse: version=2", "wifi-5ghz-band:"):
            with self.subTest(token=token), self.assertRaises(ValueError):
                analyze_auto(log.replace(token, "invalid"), RELEASE)
        for token in ("air-edimax-reuse:", "rf_reset=0", "validated=1", "received=16", "0x2f2f0505",
                      "wpdma=0x30", "0x3c3c003c", "verified=11", "writes=11", "air-edimax-idle:"):
            with self.subTest(token=token), self.assertRaises(ValueError):
                analyze_auto(live.replace(token, "invalid"), RELEASE)
        with self.assertRaises(ValueError):
            analyze_auto(live + PULSE, RELEASE)
        for mac in ("0", "0x20"):
            unchanged = text.replace("before=0x7003 attempted=1 disabled=0x20",
                                     f"before={mac} attempted=0 disabled={mac}")
            self.assertEqual(analyze_auto(unchanged, RELEASE), "resident")
        refused = text.replace("mode=resident step=8", "mode=refused step=55").replace(
            "wifi-firmware-progress:", "wifi-firmware-progress: last_register=0x1004 last_value=0x7003").replace(
            "parked=1 prepared=1", "parked=1 prepared=0")
        with self.assertRaisesRegex(ValueError, "step 55.*0x1004=0x7003.*MCU not sampled"):
            analyze_auto(refused, RELEASE)
        for token in ("before=0x7003", "attempted=1 disabled", "disabled=0x20", "mcu_sampled=1",
                      "air-edimax-mac-reset:", RELEASE, "-auto", "published=1", "visible=1", "available=1", "return_safe=1",
                      "eapol_tx=0", "connections=0", "keys=0", "leave=1", "pulsed=1"):
            with self.subTest(token=token), self.assertRaises(ValueError):
                analyze_auto(text.replace(token, "invalid"), RELEASE)
        for extra in ("wifi-ui-command: action=connect", "wifi-stream5-keys: auth=1", "Password: ",
                      "air-edimax-auto-result: visible=1", "wifi-rf-bank5: status=5 complete=0"):
            with self.assertRaises(ValueError):
                analyze_auto(text + extra, RELEASE)
        with self.assertRaises(ValueError):
            analyze(text, RELEASE)
        with self.assertRaises(ValueError):
            analyze_auto(LOG, RELEASE)

    def test_firmware_modes(self):
        prefix = """air-edimax-start: mode=resident step=8 mcu=0x0000000000000001
wifi-firmware-progress: prepared=0 reset=0 upload=0
wifi-firmware: result=0 chunks=0 mac_disabled=1 quarantined=0
"""
        def check(start):
            return analyze(LOG.replace(COLD, start), RELEASE)
        self.assertEqual(check(PULSE + prefix), 222)
        with self.assertRaisesRegex(ValueError, "missing resident WLAN"):
            check(prefix)
        reload = PULSE.replace("mcu_after=1", "mcu_after=0") + "air-edimax-start: mode=reload step=9 mcu=1\n" + COLD
        self.assertEqual(check(reload), 222)
        for token in ("edges=2", "pulsed=1", "released=0xff000013", "asic=0x76100002", "mac_id=0x76502000",
                      "clocks=0xe007ff", "mcu_after=0", "chunks=6", "step=9"):
            with self.subTest(token=token), self.assertRaises(ValueError):
                check(reload.replace(token, token.split("=")[0]+"=3"))
        for missing in ("", prefix.split("\n", 1)[1], COLD.replace("chunks=6", "chunks=5")):
            with self.assertRaises(ValueError):
                check(missing)
        self.assertEqual(check(prefix.replace("resident step=8 mcu=0x0000000000000001", "cold step=1 mcu=0")
                                     .replace("prepared=0 reset=0 upload=0", "prepared=1 reset=1 upload=1")
                                     .replace("chunks=0", "chunks=6")), 222)
        for token in ("upload=0", "reset=0", "quarantined=0", "chunks=0", "step=8"):
            with self.assertRaises(ValueError):
                check(PULSE + prefix.replace(token, token[:-1] + "1"))

    def test_retained_clock(self):
        retained = CLOCK.replace("write_attempted=1 submitted=1 written=1", "write_attempted=0 submitted=0 written=0")
        retained = retained.replace("0x80000", "0x80c00")
        resident = ("air-edimax-start: mode=resident step=8 mcu=1\n"
                    "wifi-firmware-progress: prepared=0 reset=0 upload=0\n"
                    "wifi-firmware: result=0 chunks=0 mac_disabled=1 quarantined=0\n")
        warm = LOG.replace(COLD, PULSE + resident).replace(CLOCK, retained)
        self.assertEqual(analyze(warm, RELEASE), 222)
        power = "".join(f"wifi-mac-tail-value: address={a:#x} value={0x2f2f1b1b if i==0 else 0:#x}\n"
                        for i,a in enumerate((0x13b0, 0x1314, 0x1318, 0x131c, 0x1320, 0x1324, 0x13d4, 0x13d8, 0x13dc)))
        rf = RF.replace("equal=43 mismatch_mask=0x20", "equal=41 mismatch_mask=0x70")
        for i, v in enumerate((71, 57, 1), 5):
            tag = f"address={0x80000000+i:#x} expected={65 if i==6 else 0} observed="
            rf = rf.replace(tag+"0", tag+str(v))
        calibrated = warm.replace(RF, power + rf)
        self.assertEqual(analyze(calibrated, RELEASE), 222)
        with self.assertRaises(ValueError):
            analyze(calibrated.replace("expected=65 observed=57", "expected=65 observed=59"), RELEASE)
        for token in ("observed=71", "0x2f2f1b1b", "mismatch_mask=0x70", "acks=44", "observed=57", "observed=147"):
            with self.subTest(token=token), self.assertRaises(ValueError):
                analyze(calibrated.replace(token, token+"1"), RELEASE)
        baseline = warm.replace("reg=22 value=68", "reg=22 value=0").replace("restored=0 operations=3767",
                                                                          "restored=1 operations=3767")
        with self.assertRaisesRegex(ValueError, "unexpected trim takeover"):
            analyze(baseline, RELEASE)
        self.assertEqual(analyze(baseline.replace("wifi-trim5-takeover:", "unused:"), RELEASE), 222)
        with self.assertRaisesRegex(ValueError, "snapshot=0xff000013,0xe007c9"):
            analyze(warm.replace("wifi-ant-fields: status=0 complete=1", "wifi-ant-fields: status=5 complete=0"), RELEASE)
        for old, new in (("after=0xff000013", "after=0xff000003"), ("after=0xe007ff", "after=0xc007ff"),
                         ("before=0xe007c9", "before=0xe007ff"), ("0xff000013", "0xff000017"),
                         ("reg=22 value=68", "reg=22 value=69"), ("normalized=1", "normalized=0"),
                         ("value=0x44", "value=0x45"), ("final=0", "final=68")):
            with self.subTest(old=old), self.assertRaises(ValueError):
                analyze(warm.replace(old, new), RELEASE)
        reset = warm.replace("before=0x03ff0223", "before=0x03ff0233").replace("before=0x41201", "before=0x41040")
        self.assertEqual(analyze(reset, RELEASE), 222)
        for bad in (warm.replace("before=0x41201", "before=0x41040"), warm.replace("after=0x41201", "after=0x41040"),
                    warm.replace("ack_mask=1", "ack_mask=0", 1), warm.replace("verified=5", "verified=4"),
                    warm.replace("core_after=0xf000f200", "core_after=0"),
                    warm.replace("ack_mask=1 mac_before=0", "ack_mask=1 mac_before=4"),
                    warm.replace("before=0xa2490", "before=0xffffffff"),
                    warm.replace("after=0xa2090", "after=0xa2490"),
                    warm.replace("after=0x13\n", "after=0x3\n"),
                    warm.replace("wifi-mac-policy-value: index=3", "wifi-mac-policy-value: index=2"),
                    warm.replace("wifi-mac-beacon-value:", "missing:"),
                    warm.replace("wifi-mac-ampdu:", "missing:")):
            with self.assertRaises(ValueError):
                analyze(bad, RELEASE)
        with self.assertRaisesRegex(ValueError, "Resident wifi-mac-policy stopped.*0xa2490,0x47d01f0f,0x3"):
            analyze(warm.replace("submitted=1 complete=1 reads=12", "submitted=0 complete=0 reads=6", 1), RELEASE)
        with self.assertRaisesRegex(ValueError, "Resident wifi-mac-route stopped"):
            analyze(warm.replace("submitted=1 complete=1 reads=8", "submitted=0 complete=0 reads=4", 1), RELEASE)
        with self.assertRaisesRegex(ValueError, "clock check stopped"):
            analyze(warm.replace("complete=1 reads=6", "complete=0 reads=3"), RELEASE)
        for bad in (warm.replace(resident, COLD), warm.replace("submitted=0", "submitted=1"),
                    warm.replace("reads=6", "reads=5"), warm.replace("mac_after=0", "mac_after=4"),
                    warm.replace("status_before=0", "status_before=2"), warm.replace("pbf_after=0x80c00", "pbf_after=0x80000")):
            with self.assertRaises(ValueError):
                analyze(bad, RELEASE)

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
