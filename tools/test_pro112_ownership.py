from dataclasses import replace
import struct
import unittest

from pro112_ownership import (Boot, Context, Reply, BRIDGE, CONTROL, MCFG,
                              STORES, SUPPORT, synthetic_context, validate_store)


def reply(b, query):
    return Reply(b.epoch, struct.pack("<III", int(query), SUPPORT, CONTROL), completed=True)


def ready(rp=0x10, steps=2):
    b = Boot(rp)
    ctx = synthetic_context(b)
    for query in (True, False)[:steps]:
        b.negotiate(ctx, reply(b, query))
    return b, ctx


class Ownership(unittest.TestCase):
    def refuse(self, b, method, *args):
        before = bytes(b.page), b.attempts.copy()
        with self.assertRaises(ValueError):
            method(*args)
        self.assertEqual(b.phase, "stopped")
        self.assertEqual((b.page, b.attempts), before)
        with self.assertRaises(ValueError):
            b.negotiate(synthetic_context(b), reply(b, True))

    def test_success_and_no_reuse(self):
        for rp in (0x10, 0x11):
            b, ctx = ready(rp)
            expected = b.page.copy()
            for op in STORES:
                b.store(ctx, op)
                struct.pack_into("<I", expected, op.offset, 0)
                self.assertEqual(b.page, expected)
            self.assertEqual(b.attempts, [("0xe0200110", 32, "0x2000"), ("0xe0200104", 32, "0x8000")])
            b.observe(ctx, "hold")
            b.observe(ctx, "exit")
            self.assertEqual(b.phase, "done")
            self.refuse(b, b.store, ctx, STORES[0])

    def test_no_implicit_grant(self):
        b, ctx = ready(steps=0)
        self.refuse(b, b.negotiate, Context(b.epoch), reply(b, True))
        for stage in (0, 1):
            b, ctx = ready(steps=stage)
            self.refuse(b, b.store, ctx, STORES[0])
            b, ctx = ready(steps=stage)
            self.refuse(b, b.negotiate, ctx, reply(b, stage == 1))
            b, ctx = ready(steps=stage)
            self.refuse(b, b.negotiate, ctx, "OS assumes control of [AER PCIeCapability]")
            b, ctx = ready(steps=stage)
            self.refuse(b, b.negotiate, ctx, reply(Boot(0x10), stage == 0))

    def test_wire_errors(self):
        for stage in (0, 1):
            for bit in range(96):
                b, ctx = ready(steps=stage)
                r = reply(b, stage == 0)
                data = bytearray(r.buffer)
                data[bit//8] ^= 1 << (bit % 8)
                self.refuse(b, b.negotiate, ctx, replace(r, buffer=bytes(data)))
            for edit in (dict(buffer=b""), dict(buffer=bytes(13)), dict(completed=False),
                         dict(oscc_changed=True), dict(bridge=("PCI1", *BRIDGE[1:])),
                         dict(bridge=(BRIDGE[0], "wrong", 1, 3)), dict(bridge=(*BRIDGE[:2], 2, 3)),
                         dict(bridge=(*BRIDGE[:3], 2))):
                b, ctx = ready(steps=stage)
                self.refuse(b, b.negotiate, ctx, replace(reply(b, stage == 0), **edit))

    def test_ownership_and_mapping_at_each_boundary(self):
        for edit in (dict(epoch=object()), dict(firmware_first=True), dict(exclusive=False),
                     dict(saved=False), dict(fenced=False), dict(adopted=False), dict(windows=()),
                     dict(windows=(MCFG, MCFG)), dict(windows=((0xe0100000, 0, 0, 155),)),
                     dict(windows=((MCFG[0], 1, 0, 155),)), dict(windows=((MCFG[0], 0, 0, 1),)),
                     *(dict(support=SUPPORT ^ (1 << i)) for i in range(32))):
            for stage in range(6):
                b, ctx = ready(steps=min(stage, 2))
                bad = replace(ctx, **edit)
                if stage < 2:
                    self.refuse(b, b.negotiate, bad, reply(b, stage == 0))
                    continue
                for op in STORES[:stage-2]:
                    b.store(ctx, op)
                if stage < 4:
                    self.refuse(b, b.store, bad, STORES[stage-2])
                else:
                    if stage == 5:
                        b.observe(ctx, "hold")
                    self.refuse(b, b.observe, bad, "exit" if stage == 5 else "hold")

    def test_all_offsets(self):
        for index, op in enumerate(STORES):
            accepted = []
            for offset in range(65536):
                try:
                    validate_store(replace(op, offset=offset), index)
                except ValueError:
                    continue
                accepted.append(offset)
            self.assertEqual(accepted, [0x104 if index else 0x110])

    def test_wrong_operation(self):
        for index, op in enumerate(STORES):
            for bad in (STORES[1-index], replace(op, width=16), replace(op, width=8),
                        replace(op, offset=op.offset & 255), replace(op, offset=op.offset+1),
                        replace(op, mask=0xffffffff), replace(op, mask=op.mask | 1),
                        replace(op, mask=0), replace(op, bdf=(0, 0, 28, 2)),
                        replace(op, bdf=(1, 2, 0, 0)), replace(op, bdf=(0, 2, 0, 1))):
                b, ctx = ready()
                if index:
                    b.store(ctx, STORES[0])
                self.refuse(b, b.store, ctx, bad)

    def test_lost_completion(self):
        for index, op in enumerate(STORES):
            for mode in ("unknown_before", "unknown_after", "dropped"):
                b, ctx = ready()
                if index:
                    b.store(ctx, STORES[0])
                with self.assertRaises(ValueError):
                    b.store(ctx, op, mode)
                self.assertEqual(len(b.attempts), index + 1)
                self.assertEqual(struct.unpack_from("<I", b.page, op.offset)[0],
                                 0 if mode == "unknown_after" else op.mask)
                self.refuse(b, b.store, ctx, op)

    def test_fence_loss_and_reassertion(self):
        for offset, value in ((4, 0x08100006), (0xb4, 0x323c10), (0x110, 0x2000),
                              (0x104, 0x8010), (0x118, 0xff), (0x11c, 0)):
            b, ctx = ready()
            b.store(ctx, STORES[0])
            struct.pack_into("<I", b.page, offset, value)
            self.refuse(b, b.store, ctx, STORES[1])
        b, ctx = ready()
        for op in STORES:
            b.store(ctx, op)
        b.observe(ctx, "hold")
        struct.pack_into("<I", b.page, 0x104, 0x8000)
        self.refuse(b, b.observe, ctx, "exit")
