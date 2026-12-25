"""Negative controls for the independent guest observer. No VM or host disk."""
import unittest

import vtd_q35_supervisor as monitor


class MemoryDisk:
    def __init__(self, usb, flushed):
        self.name = "USB" if usb else "SATA"
        self.data = bytearray((8 if usb else 16)*1024*1024)
        for i in range(512):
            self.data[2048+i] = (17*i+(74 if usb else 23)) % 256
            for phase in range(3 if usb else flushed):
                value = 31*i+113 if usb else 73*i+17
                self.data[4096+512*phase+i] = (phase+value) % 256

    def read_bytes(self):
        return self.data


class Recovery(unittest.TestCase):
    def test_entire_disk_and_flush_boundary(self):
        sata, usb = MemoryDisk(False, 2), MemoryDisk(True, 0)
        monitor.disks(sata, usb, 2)
        with self.assertRaises(RuntimeError):
            monitor.disks(sata, usb, 0)
        for disk, byte in ((sata, 4096), (sata, 5120), (usb, 2048), (usb, -1)):
            disk.data[byte] ^= 1
            with self.assertRaises(RuntimeError):
                monitor.disks(sata, usb, 2)
            disk.data[byte] ^= 1

    def test_guest_must_stop_at_expected_boundary(self):
        for flushed, message in monitor.HALTS.values():
            rows = ["cold remapper verified twice", "adjacent root and IRTA", "nine PCI functions reserved"]
            if flushed:
                rows += ["fresh global read and write drain", "released predecessor replaced once",
                         "four-level translation", "storage phase 0"]
                if message != monitor.SILENT:
                    rows.append(monitor.SILENT)
            if flushed == 2:
                rows += ["accepted write retired", "storage phase 1"]
            rows.append(message)
            log = "".join("vtd-guest: "+row+"\n" for row in rows)
            monitor.halted(log, flushed, message)
            for bad in (log+log, log.replace(rows[1], ""), log.replace(rows[0], rows[1]),
                        log+"vtd-guest: result=pass\n", log+"vtd-guest: storage phase 2\n",
                        "vtd-guest: refused\n"+log, log.replace(message, "stopped")):
                with self.assertRaises(RuntimeError):
                    monitor.halted(bad, flushed, message)

    def test_silent_work_requires_both_legs_before_deadline(self):
        class Device:
            def __init__(self, change=-1):
                self.calls = 0
                self.change = change

            def command(self, op, address):
                self.calls += 1
                if op != "readq":
                    raise AssertionError("observer wrote to device")
                src, dst, cmd = (0x400008, 0x40000, 1) if self.calls <= 5 else (0x40000, 0x401008, 7)
                value = {0x80: src, 0x88: dst, 0x90: 8, 0x98: cmd}[address]
                return value ^ int(self.change == self.calls)

        monitor.silent_submission(Device(), 0, monitor.time.monotonic())
        for n in (2, 3, 4, 5, 7, 8, 9, 10):
            with self.subTest(change=n), self.assertRaises(RuntimeError):
                monitor.silent_submission(Device(n), 0, monitor.time.monotonic())
        with self.assertRaises(RuntimeError):
            monitor.silent_submission(Device(), 0, monitor.time.monotonic()-1)

    def test_inactive_hardware(self):
        base = 0x100000
        regs = {0x1c: 0x41000000, 0x20: base+4096, 0xb8: base+7, 0x2c: 0x28000000,
                0xfc: 0x12030000, 0x34: 0, 0x80: 0, 0x88: 0, 0x90: 0}

        class Reader:
            image = 0

            def command(self, op, address, *size):
                if op == "read" and (address, size) == (base, (8192,)):
                    return self.image
                if op not in ("readl", "readq"):
                    raise AssertionError("unexpected observer operation")
                return regs[address-monitor.VTD]

        reader = Reader()
        self.assertEqual(monitor.observe(reader, False), (base, bytes(8192)))
        for reg in regs:
            regs[reg] ^= 1
            with self.assertRaises(RuntimeError):
                monitor.observe(reader, False)
            regs[reg] ^= 1
        reader.image = 1
        with self.assertRaises(RuntimeError):
            monitor.observe(reader, False)

    def test_revoked_context_wait_and_peer(self):
        import struct
        base, page = 0x100000, monitor.PAGE
        image = bytearray(21*page)

        def put(offset, *values):
            struct.pack_into("<"+"Q"*len(values), image, offset, *values)

        put(0, base+0x4001)
        put(0x1010, 0x620001, 0x40038)
        put(0x2000, 0x11, 0, 0xd2, 0, 4, 0, 0x5149444e00000065, base+0x3000,
            0x3000010031, 0, 0x100e2, 0, 0x14, 0, 0x5149445200000065, base+0x3040)
        put(0x3000, 0x5149444e)
        put(0x3040, 0x51494452)
        for context, domain, start, pages in ((0x4380, 2, 9, 2), (0x4fa0, 3, 13, 4), (0x4a00, 4, 17, 64)):
            top = start*page
            put(context, base+top+1, domain*256+2)
            for i, offset in enumerate((0, 0x1000, 0x2010)):
                put(top+offset, base+top+(i+1)*page+3)
            for i in range(pages):
                put(top+3*page+i*8, domain*0x100000+i*page+(i+1 if domain == 2 else 3))
        monitor.tables(image, base, True)
        for offset in (0, 0x1000, 0x1010, 0x2050, 0x3040, 0x4300, 0x4380, 0x8000, 0xc000, 0x14000):
            image[offset] ^= 1
            with self.assertRaises(RuntimeError):
                monitor.tables(image, base, True)
            image[offset] ^= 1
        put(0x14000, 0x200003)
        with self.assertRaises(RuntimeError):
            monitor.tables(image, base, True)


class ChipsetRecovery(unittest.TestCase):
    def test_inhibited_never_grants_or_arms(self):
        import vtd_q35_trace as trace
        log = ("vtd-guest: cold remapper verified twice\n"
               "vtd-guest: TCO reboot inhibited, no arm or DMA grant\n"
               "vtd-guest: result=pass\n")
        rows = [*trace.fence(), *self.profile(), "tco_io_read addr=0x0 val=0x0"]
        trace.timer(log, "\n".join(rows), True)
        for extra in ("tco_io_write addr=0x0 val=0x4", trace.pci(3, 4, 0x406), trace.reg(0x88, 64)):
            with self.assertRaises(RuntimeError):
                trace.timer(log, "\n".join(rows+[extra]), True)

    @staticmethod
    def profile():
        return ["tco_io_read addr=0x8 val=0x0", "tco_io_read addr=0x4 val=0x0",
                "tco_io_read addr=0x6 val=0x0", "tco_io_read addr=0x12 val=0x4"]

    def test_require_both_expirations_and_single_arm(self):
        import vtd_q35_trace as trace
        messages = ["cold remapper verified twice", "ICH9 TCO armed before handoff, no refresh",
                    "adjacent root and IRTA", "storage phase 0", "distinct DMA payloads"]
        log = "".join("vtd-guest: "+message+"\n" for message in messages)
        profile = self.profile()
        reload = "tco_timer_reload ticks=4 (2400 ms)"
        remaining = "tco_io_read addr=0x0 val="
        trigger = "tco_io_write addr=0x0 val=0x4"
        arm = [*trace.fence(), *profile, remaining+"0x0", trigger, reload, remaining+"0x3", *profile]
        grant = trace.pci(7, 4, 0x406)
        work = ["read", "write", *trace.msi(0)]
        body = [*profile, remaining+"0x2", grant, *profile, remaining+"0x1", *work]
        expiry = ["tco_timer_expired timeouts_no=0 no_reboot=0/0", reload,
                  "tco_timer_expired timeouts_no=1 no_reboot=0/0", "watchdog_perform_action action=2"]
        rows = arm+body+expiry
        self.assertEqual(trace.timer(log, "\n".join(rows), False).splitlines(), trace.fence()+[grant]+work)
        for pos in range(len(rows)+1):
            with self.assertRaises(RuntimeError):
                trace.timer(log, "\n".join(rows[:pos]+[trigger]+rows[pos:]), False)
        events = "\n".join(rows)
        for before, after in (("action=2", "action=0"), ("no_reboot=0/0", "no_reboot=1/1"),
                              ("timeouts_no=0", "timeouts_no=1"), (remaining+"0x1", remaining+"0x3"),
                              (remaining+"0x1", remaining+"0x0"), (trigger, ""), (reload, "")):
            with self.assertRaises(RuntimeError):
                trace.timer(log, events.replace(before, after), False)


class SmcController(unittest.TestCase):
    # Supply a complete scripted guest without a serial device. Independently
    # specify framing, widths, byte order and the only allowed action.
    read = (b"\x13NATJ\x06\x13NATi\x06"
            b"\x10NATJ\x01\x10NATi\x02\x10NATJ\x01")
    stage = b"D\x00\x06"
    select = b"S\x01"

    @staticmethod
    def controller(case, stream):
        from unittest.mock import Mock
        import io
        model = monitor.smc.Controller("storage-smc-"+case)
        model.guest = Mock()
        model.port = Mock()
        model.port.recv = io.BytesIO(stream).read
        return model

    def test_wrong_duration_width_order_or_job(self):
        for op in (b"S\x01", b"D\x06\x00", b"D\x00\x00", self.stage+self.read+b"S\x02",
                   self.stage+self.read+self.stage):
            model = self.controller("silent", self.read+op)
            with self.assertRaises(RuntimeError):
                model.serve(None)
            self.assertIsNone(model.clock)

    def test_no_followup_operation_after_refusal(self):
        for case, script in (("held", self.read), ("foreign", self.read),
                             ("stage", self.read+self.stage),
                             ("stale", self.read+self.stage+self.read)):
            model = self.controller(case, script+self.select)
            model.serve(None)
            with self.assertRaises(RuntimeError):
                model.verify(33)

    def test_count_from_earliest_event_and_expire_without_reply(self):
        from unittest.mock import Mock, patch
        import signal
        for case in ("silent", "lost", "ack"):
            script = self.read+self.stage+self.read+self.select
            if case != "ack":
                script += 4*self.read
            model = self.controller(case, script)
            vm = Mock()
            vm.poll.return_value = None
            now = [10.0]
            # A 250 ms staging gap distinguishes the two timer origins.
            def sample_time():
                return now[0]

            def on_byte(data):
                if data == b"D":
                    now[0] += 0.25

            model.port.sendall.side_effect = on_byte
            with patch.object(monitor.smc.time, "monotonic", sample_time), \
                    patch.object(monitor.smc.threading, "Timer") as timer:
                model.serve(vm)
                delay, expire = timer.call_args.args
                self.assertEqual(delay, 5.75 if case == "lost" else 6)
                timer.return_value.start.assert_called_once()
                if case == "ack":
                    self.assertEqual(model.readings, [(0, 0), (0, 6)])
                    self.assertNotIn(b"S", [args[0][0] for args in model.port.sendall.call_args_list])
                with self.assertRaises(RuntimeError):
                    model.verify(-signal.SIGKILL)
                now[0] += delay
                expire()
                vm.kill.assert_called_once()
                with self.assertRaises(RuntimeError):
                    model.verify(33)
                self.assertEqual(model.fired-model.origin, 6)
