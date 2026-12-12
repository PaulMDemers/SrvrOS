import struct
import tempfile
import unittest
from pathlib import Path

import air_efi_trace as trace
from hardware_boot import EDP_CONFIGS, limine_config
from intel_edp_peer_dma import (BARS_DRAIN_PROFILE, FRESH_RANGE_PROFILE, IO_DECODE_PROFILE, HEX, KEYS, ROW,
                               UPPER_DRAIN_PROFILE, XHCI_HEX, XHCI_KEYS, XHCI_ROW, checkpoint, recipe, result)
from workflow.runner import PROFILES, trial_parsers


def receipt(**changes):
    values = dict.fromkeys(KEYS, 0)
    values.update(v=1, stage=10, complete=1, acquired=1, released=1, pci_state=3, pci_writes=4,
                  stopped=0x204, remap_state=3, remap_stage=5, remap_writes=13, proof_checks=4,
                  root=0x8afa8000, table=0x809000, begin=1000, end=8500, before=0xb583d3ad,
                  after=0xb583d3ad, xhci_status=1, xhci_legacy=1)
    values.update(changes)
    return ROW + ' ' + ' '.join(f'{k}={hex(v) if k in HEX else v}' for k, v in values.items())


def xhci_receipt(**changes):
    values = dict.fromkeys(XHCI_KEYS, 0) | dict(v=1) | changes
    return XHCI_ROW + ' ' + ' '.join(f'{k}={hex(v) if k in XHCI_HEX else v}' for k, v in values.items())


def scanout_checkpoint(mode, end):
    config = limine_config('a' * 16, EDP_CONFIGS[-1] + mode + '-laptop-probe-37d8c5d0-auto-return')
    command = next(line.split('cmdline:', 1)[1].strip() for line in config.splitlines() if 'cmdline:' in line)
    records = '\n'.join((
        'intel-peer-inventory: v=1 stable=1 bus_masters=0x03ffbffc',
        'intel-peer-table: v=1 step=0 page=0x0 released=0',
        'intel-peer-identity: v=1 step=5 arena=0x401000 private=0x411000 pages=9 digest=0x1234 released=1',
        'intel-peer-switch: v=1 step=5 inventory=3 active_status=0xc1000000 active_root=0x401000 '
        'irta_before=0x123000 irta_active=0x123000 irta_after=0x123000',
        xhci_receipt(step=7, id=0x9cb18086, bar_lo=0xc1600004, pci_command=6),
        receipt(stage=13, pci_state=0, pci_writes=0, stopped=0, proof_checks=0, table=0, end=end),
        'laptop-capture: boot options=' + command,
    )) + '\n'
    sweep = ('intel-peer-scanout: v=1 pages=1484 complete=1 begin=1300 end=46400 entries=65536 maps=128 '
             'retired=128 hash=0xaaa frame0=4294967295 frame1=2 reserved=1\n')
    return command, records, sweep


def graphics_checkpoint(mode):
    command, records, sweep = scanout_checkpoint(mode, 68000)
    scope = 'intel-peer-graphics-scope: v=1 admitted=1536 verified=1536 guard=3 returned=1\n'
    drain = ('intel-peer-graphics-drain: v=1 stop=0 begin=47500 end=65000 open=0x00900007 held=0x00900003 '
             'restored=0x00900007 pci_writes=2 frame0=41 frame1=42 vtd_begin=48000 vtd_end=49000 '
             'initial=0x0200000000000000 final=0x1203000000000000 polls=1 reads=50 guards=53 '
             'attempts=1 writes=1 uncertain=0 reason=0 complete=1 retired=1 retained=0\n')
    return command, records + sweep, scope, drain


class PeerBootTest(unittest.TestCase):
    def test_efi_trace_distinguishes_refusal_from_publication(self):
        release = '0123456789abcdef'
        seed = trace.seed(release)
        env = seed[trace.GRUB]
        probe = bytearray(seed[trace.PROBE])
        self.assertEqual(trace.decode(env, probe, release, peer=True)['probe'], {})
        probe[64:128] = b'entered ok\n'.ljust(64, b'\0')
        self.assertEqual(trace.decode(env, probe, release, peer=True)['probe'], dict(entered=True))
        for stage, outcome in (('incumbent', 'NoRootBridge'), ('publish', 'ok')):
            probe[128:192] = f'{stage} {outcome}\n'.encode().ljust(64, b'\0')
            self.assertEqual(trace.decode(env, probe, release, peer=True)['probe'],
                             dict(entered=True, stage=stage, outcome=outcome))
        with self.assertRaisesRegex(ValueError, 'identity'):
            trace.decode(env, probe, release, 'different-boot', peer=True)
        probe[64:128] = bytes(64)
        with self.assertRaisesRegex(ValueError, 'outcome'):
            trace.decode(env, probe, release, peer=True)

    def test_efi_register_trace_keeps_read_zeros_and_omits_unread_fields(self):
        release = '0123456789abcdef'
        seed = trace.seed(release)
        probe = bytearray(seed[trace.PROBE])
        probe[64:128] = b'entered ok\n'.ljust(64, b'\0')
        probe[128:192] = b'incumbent PeerMmioRead\n'.ljust(64, b'\0')
        wire = '<4sIIIQQIIQQII'
        regs = (0xc1000000, 0x10, 0x00d2008c20660462, 0x00f010da, 0, 0,
                0x8afa8000, 0x8afe8000, 0xc1000000)
        for count in (5, 9):
            values = regs[:count] + (0,) * (9 - count)
            probe[192:256] = struct.pack(wire, b'PVT1', count, *values, 0)
            parsed = trace.decode(seed[trace.GRUB], probe, release, peer=True)['peer_registers']
            self.assertEqual(parsed, dict(initial=dict(zip(trace.PEER_REGISTERS, regs[:count]))))
        probe[192:256] = struct.pack(wire, b'PVT1', 1, *regs, 0)
        with self.assertRaisesRegex(ValueError, 'register sample'):
            trace.decode(seed[trace.GRUB], probe, release, peer=True)

    def test_efi_table_audit_is_bound_to_the_sampled_incumbent(self):
        release = '0123456789abcdef'
        seed = trace.seed(release)
        probe = bytearray(seed[trace.PROBE])
        probe[64:128] = b'entered ok\n'.ljust(64, b'\0')
        probe[128:192] = b'publish ok\n'.ljust(64, b'\0')
        root = 0x8afa8000
        probe[192:256] = struct.pack('<4sIIIQQIIQQII', b'PVT1', 9, 0xc3000000, 0x10,
                                    0x00d2008c20660462, 0x00f010da, 0, 0, root, 0x8afa7007, 0xc3000000, 0)
        wire = '<4s7I3Q2I'
        probe[320:384] = struct.pack(wire, b'PVA1', 2, 5, 2, 1, 1, 0, 5, 0x1234, root, 0, 0xa1, 0xfb)
        result = trace.decode(seed[trace.GRUB], probe, release, peer=True)['peer_audit']['initial']
        self.assertEqual((result['state'], result['targets'], result['first_writer'], result['first_passthrough']),
                         ('complete', 5, 0xa0, 0xfa))
        for kind, count, status in ((5, 128, 'budget'), (6, 5, 'changed')):
            probe[320:384] = struct.pack(wire, b'PVA2', kind, count, 2, 1, 1, 0, 5, 0x1234,
                                        root, 0x7877f000, 0xa1, 0xfb)
            result = trace.decode(seed[trace.GRUB], probe, release, peer=True)['peer_audit']['initial']
            self.assertEqual((result['version'], result['state'], result['stopped_page']),
                             (2, status, 0x7877f000))
            probe[320:324] = b'PVA1'
            with self.assertRaisesRegex(ValueError, 'table audit'):
                trace.decode(seed[trace.GRUB], probe, release, peer=True)
        probe[320:384] = struct.pack(wire, b'PVA1', 2, 5, 2, 1, 1, 0, 5, 0x1234, 0x8afa9000, 0, 0xa1, 0xfb)
        with self.assertRaisesRegex(ValueError, 'table audit'):
            trace.decode(seed[trace.GRUB], probe, release, peer=True)

    def test_efi_refused_page_descriptor_must_match_its_own_sample(self):
        release = '0123456789abcdef'
        seed = trace.seed(release)
        probe = bytearray(seed[trace.PROBE])
        probe[64:128] = b'entered ok\n'.ljust(64, b'\0')
        root = 0x8afa8000
        stopped = 0x7877f000
        probe[192:256] = struct.pack('<4sIIIQQIIQQII', b'PVT1', 9, 0xc3000000, 0x10,
                                    0x00d2008c20660462, 0x00f010da, 0, 0, root, 0x8afa7007, 0xc3000000, 0)
        sample = struct.pack('<4s7I3Q2I', b'PVA1', 3, 1, 0, 0, 0, 0, 0, 0x1234, root, stopped, 0, 0)
        probe[320:384] = probe[384:448] = sample
        wire = '<4sI3Q'
        probe[448:480] = struct.pack(wire, b'PVD1', 4, stopped - 4096, stopped + 4096, 8)
        probe[480:512] = struct.pack(wire, b'PVD1', 0xffffffff, 0, 0, 0)
        audits = trace.decode(seed[trace.GRUB], probe, release, peer=True)['peer_audit']
        self.assertEqual(audits['initial']['descriptor'], dict(state='observed', type=4,
                         begin=stopped - 4096, end=stopped + 4096, attributes=8))
        self.assertEqual(audits['closing']['descriptor'], dict(state='missing'))
        probe[480:512] = struct.pack(wire, b'PVD1', 4, stopped + 4096, stopped + 8192, 8)
        with self.assertRaisesRegex(ValueError, 'does not cover'):
            trace.decode(seed[trace.GRUB], probe, release, peer=True)
        probe[384:448] = bytes(64)
        with self.assertRaisesRegex(ValueError, 'no refused table page'):
            trace.decode(seed[trace.GRUB], probe, release, peer=True)

    def test_efi_writer_attribution_matches_each_audit(self):
        release = '0123456789abcdef'
        seed = trace.seed(release)
        probe = bytearray(seed[trace.PROBE] + bytes(2 * trace.PEER_WRITERS.size))
        probe[64:128] = b'entered ok\n'.ljust(64, b'\0')
        root = 0x8afa8000
        probe[192:256] = struct.pack('<4sIIIQQIIQQII', b'PVT1', 9, 0xc3000000, 0x10,
                                    0x00d2008c20660462, 0x00f010da, 0, 0, root, 0x8afa7007, 0xc3000000, 0)
        sample = struct.pack('<4s7I3Q2I', b'PVA3', 2, 7, 3, 3, 0, 0, 7, 0x1234, root, 0, 0xa1, 0)
        probe[320:384] = probe[384:448] = sample
        entries = (0x500a0, 0x500a1, 0x200a2) + (0,) * (trace.PEER_WRITER_LIMIT - 3)
        extension = trace.PEER_WRITERS.pack(b'PVW1', 3, 0x1234, *entries)
        probe[512:] = extension * 2
        audits = trace.decode(seed[trace.GRUB], probe, release, peer=True)['peer_audit']
        self.assertEqual(audits['initial'], audits['closing'])
        self.assertEqual(audits['initial']['writers'], [dict(requester=0xa0, targets=5),
                         dict(requester=0xa1, targets=5), dict(requester=0xa2, targets=2)])
        with tempfile.TemporaryDirectory() as directory:
            for name, data in ((trace.GRUB, seed[trace.GRUB]), (trace.PROBE, probe)):
                (Path(directory) / name).write_bytes(data)
            trace.check_reseed(Path(directory))
        with self.assertRaisesRegex(ValueError, 'Missing EFI peer writer'):
            trace.decode(seed[trace.GRUB], probe[:512], release, peer=True)
        last = 512 + trace.PEER_WRITERS.size
        probe[last:] = trace.PEER_WRITERS.pack(b'PVW1', 3, 0x1235, *entries)
        with self.assertRaisesRegex(ValueError, 'Invalid EFI peer writer'):
            trace.decode(seed[trace.GRUB], probe, release, peer=True)
        probe[last:] = trace.PEER_WRITERS.pack(b'PVW1', 3, 0x1234, entries[0], entries[0], *entries[2:])
        with self.assertRaisesRegex(ValueError, 'Inconsistent EFI peer writer'):
            trace.decode(seed[trace.GRUB], probe, release, peer=True)
        probe[last:] = extension
        pci_ids = (0x16268086,) + (0xffffffff,) * 7
        context = (0x773a6001, 1) * 8
        route = trace.PEER_ROUTES.pack(b'PVR1', 2, 0xff, 0, trace.AIR_DMAR_HASH, 0x1234,
                                       0x10, 0, 0, 1, 0, 0, *pci_ids, *context, *([0] * 16))
        probe.extend(route * 2)
        parsed = trace.decode(seed[trace.GRUB], probe, release, peer=True)['peer_routes']
        self.assertEqual(parsed['initial'], parsed['closing'])
        self.assertEqual(parsed['initial']['pci_ids'], list(pci_ids))
        self.assertEqual(parsed['initial']['peer_context'], [[0x773a6001, 1]] * 8)
        self.assertEqual(parsed['initial']['graphics_scope'], 0x10)
        self.assertEqual(parsed['initial']['state'], 'disabled')
        self.assertIsNone(parsed['initial']['graphics_slot'])
        struct.pack_into('<Q', probe, trace.PEER_ROUTE_OFFSET + 24, 0x1235)
        with self.assertRaisesRegex(ValueError, 'Invalid EFI requester routing'):
            trace.decode(seed[trace.GRUB], probe, release, peer=True)
        struct.pack_into('<Q', probe, trace.PEER_ROUTE_OFFSET + 24, 0x1234)
        probe[256:320] = probe[192:256]
        lifetime = trace.PEER_LIFETIME.pack(b'AIRLIF01', 0x30000000, 0x70000000, 0x8afa7000,
                                            0x8afa8000, 0xf, 0x1234, 0, 3, 7)
        probe.extend(lifetime * 2)
        samples = trace.decode(seed[trace.GRUB], probe, release, peer=True)['peer_lifetime']
        self.assertEqual(samples['initial'], samples['closing'])
        self.assertEqual((samples['initial']['writable'], samples['initial']['pages']), (3, 7))
        clone = trace.PEER_CLONE.pack(b'AIRCLN01', 0x30000000, 0x4567, 0x1234, 7, 0)
        with self.assertRaisesRegex(ValueError, 'Invalid EFI unpublished clone receipt'):
            trace.decode(seed[trace.GRUB], probe + clone, release, peer=True)
        struct.pack_into('<I', probe, trace.PEER_LIFETIME_OFFSET + 60, 0)
        struct.pack_into('<I', probe, trace.PEER_LIFETIME_OFFSET + trace.PEER_LIFETIME.size + 60, 0)
        self.assertEqual(trace.decode(seed[trace.GRUB], probe + clone, release, peer=True)['peer_clone'],
                         dict(root=0x30000000, digest=0x4567, source_digest=0x1234, pages=7))
        struct.pack_into('<Q', probe, trace.PEER_LIFETIME_OFFSET + 16, 0x30001000)
        with self.assertRaisesRegex(ValueError, 'Invalid EFI table lifetime ranges'):
            trace.decode(seed[trace.GRUB], probe, release, peer=True)

    def upper_fixture(self, mode):
        command, base, scope, drain = graphics_checkpoint(mode)
        for old, new in (('end=68000', 'end=868000'), ('end=46400', 'end=846400'),
                         ('entries=65536 maps=128 retired=128', 'entries=1048576 maps=2048 retired=2048')):
            base = base.replace(old, new)
        for old, new in (('47500', '847500'), ('65000', '865000'), ('48000', '848000'),
                         ('49000', '849000'), ('held=0x00900003', 'held=0x00900002')):
            drain = drain.replace(old, new)
        samples = ''.join(
            f'intel-peer-rc6: v=1 phase={phase} begin={begin} end={begin + 10} '
            'core0=0x10800303 core1=0x10800303 residency=0x10 '
            'request0=0x10000 ack0=0x0 request1=0x10000 ack1=0x0 pte=0x8c001001\n'
            for phase, begin in enumerate((847700, 849100, 864000))
        )
        pre = (base + scope + drain + samples +
               'intel-peer-display-bars: v=1 inventories=3 mmio=0xc0000000 aperture=0xb0000000 authority=none\n'
               'intel-peer-fresh-range: v=1 first=1047040 matches=1484 fallback=0x8c001001 returned=1 authority=none\n'
               'intel-peer-joined: v=1 restore_begin=866000\n'
               'intel-peer-io-decode: v=1 iobar=0x3001 held_checks=57\n')
        return command, pre, samples

    def fenced_fixture(self, mode):
        from intel_edp_peer_dma import fenced_identity
        command, pre, samples = self.upper_fixture(mode)
        pages, digest = fenced_identity(0x401000, 0x411000, proxy=mode == 'peer-proxy', mailbox=mode == 'peer-mailbox')
        pre = pre.replace('pages=9 digest=0x1234', f'pages={pages} digest={digest:#x}')
        pre += ('intel-peer-tiled-range: v=1 first=4224 pages=1484 physical=0x8d081000 '
                'matches=1484 aliases=0 verified=1 authority=none\n')
        row = 'intel-peer-fenced: v=1 root=0x401000 passes=3 entries=4452 authority=none\n'
        return command, pre, row, samples

    def test_cpu_only_split(self):
        from intel_edp_peer_dma import SPLIT_PROFILE, fenced_identity
        parse, decode, check = trial_parsers(SPLIT_PROFILE)
        command = self.fenced_fixture('peer-split')[0]
        self.assertEqual(parse(command)['volume'], '37d8c5d0')
        pages, digest = fenced_identity(0x401000, 0x411000, mailbox=True)
        row = ('intel-peer-split: v=1 done=1 retained=0 step=7 table=0x410000 original=0x8ac000a3 '
               'restored=0x8ac000a3 invlpg=1030 neighbors=509 absent=2 returned=512 guard=3 epoch=1 '
               'reason=0 nvs=1 routes=5 stable=1 wireless=2 before=0x101 after=0x101 arena=0x401000 '
               f'private=0x411000 pages={pages} digest={digest:#x} released=1 pci=0 remap=0 switch=0 '
               'ggtt=0 authority=none\n')
        pre = 'laptop-capture: boot options=' + command + '\n' + row
        end = pre + 'laptop-capture: completed=yes\n'
        self.assertTrue(check(pre, end, native=True))
        self.assertFalse(decode(end)['native_complete'])
        self.assertTrue(decode(end.replace('restored=0x8ac000a3','restored=0x8ac000e3'))['diagnostic_complete'])
        for old,new in (('table=0x410000','table=0x40e000'), ('original=0x8ac000a3','original=0x8ac00083'),
                        ('restored=0x8ac000a3','restored=0x8ac010a3'), ('neighbors=509','neighbors=508'),
                        ('returned=512','returned=511'), ('absent=2','absent=1'), ('invlpg=1030','invlpg=6'),
                        ('epoch=1','epoch=0'), ('guard=3','guard=1'), ('after=0x101','after=0x100'),
                        ('routes=5','routes=4'), ('remap=0','remap=1'), ('ggtt=0','ggtt=1'),
                        ('retained=0','retained=1'), ('authority=none','authority=write'), (row,row*2)):
            with self.subTest(field=old), self.assertRaises(ValueError):
                decode(end.replace(old,new))
        with self.assertRaises(ValueError):
            check(pre.replace('epoch=1','epoch=2'), end, native=True)
        with self.assertRaises(ValueError):
            decode(end,native=False)

    def test_mailbox_alias_observations(self):
        from intel_edp_peer_dma import alias_diagnosis
        offsets = ['hhdm offset: 0xffff800000000000']
        rows = [f'intel-peer-alias: v=1 slot={i} valid=1 hits={int(i != 0)} level=3 '
                'va=0xffff80008ac00000 pa=0x8ac00000 bytes=2097152 entry=0x8ac01083 '
                'rw=0 user=0 nx=1 authority=none' for i in range(7)]
        report = alias_diagnosis(rows, offsets)
        self.assertTrue(report['scans_complete'] and report['same_first_leaves'] and report['overlaps_mailbox'])
        self.assertEqual(report['before'][2]['page_va'], 0xffff80008ad05000)
        self.assertEqual(report['after'][0]['pat_index'], 4)
        self.assertTrue(report['refusal']['direct_map'])
        for old, new in (('slot=1','slot=0'), ('valid=1','valid=0'), ('hits=1','hits=0'),
                         ('level=3','level=2'), ('bytes=2097152','bytes=4096'), ('user=0','user=1'),
                         ('0x8ac01083','0x8ac01003'), ('authority=none','authority=write'),
                         ('0xffff80008ac00000','0x80008ac00000'), ('8ac0','8ae0')):
            with self.subTest(field=old), self.assertRaises(ValueError):
                alias_diagnosis(rows[:1] + [rows[1].replace(old, new)] + rows[2:], offsets)
        with self.assertRaises(ValueError):
            alias_diagnosis(rows[:-1], offsets)
        changed = rows[:6] + [rows[6].replace('hits=1','hits=2')]
        self.assertFalse(alias_diagnosis(changed, offsets)['same_first_leaves'])
        rows[6] = ('intel-peer-alias: v=1 slot=6 valid=0 hits=0 level=0 va=0 pa=0 bytes=0 entry=0 '
                   'rw=0 user=0 nx=0 authority=none')
        self.assertFalse(alias_diagnosis(rows, offsets)['scans_complete'])

    def test_mailbox_exclusion(self):
        from intel_edp_peer_dma import MAILBOX_PROFILE
        command, pre, fenced, _ = self.fenced_fixture('peer-mailbox')
        row = ('intel-peer-mailbox: v=1 nvs=1 pages=3 checks=11 asls=0x8ad03190 swsci=0x8000 '
               'stable=1 authority=none\n')
        pch = ('pmcon=0x12e4 enable=0x33 status=0x100 trap_status=0x0 '
               'trap0=0xf000fc2001 trap1=0x0 trap2=0x0 trap3=0x0 authority=0\n')
        after = 'intel-peer-pch-smi: v=1 phase=1 begin=868100 end=868400 ' + pch
        end = (fenced + row + 'intel-peer-proxy: v=1 samples=2 checks=12 command=0x6 strap=0x20100042 video=0x0 '
               'codec=0x80862808 audio=0x0 well=0x40000000 smi=7 authority=none\n'
               'intel-peer-surface: v=1 epoch=2 aperture=0xb1080000 physical=0x8d081000 pages=1484 '
               'pins=4 routes=6 strap=0x20100042 blockers=0 fault=0 authority=none\n'
               'intel-peer-pch-smi: v=1 phase=0 begin=900 end=950 ' + pch + after + 'laptop-capture: completed=yes\n')
        recipe, result, checkpoint = trial_parsers(MAILBOX_PROFILE)
        self.assertEqual(recipe(command)['volume'], '37d8c5d0')
        self.assertTrue(checkpoint(pre + end.split('laptop-capture:')[0], pre + end, native=True))
        for old, new in (('nvs=1','nvs=0'), ('checks=11','checks=10'), ('pages=3','pages=2'),
                         ('0x8ad03190','0x8ad03194'), ('0x8000','0x8001'), ('stable=1','stable=0'),
                         ('authority=none','authority=write'), (row,''), (row,row*2)):
            with self.subTest(field=old), self.assertRaises(ValueError):
                result(pre + end.replace(row, row.replace(old,new)))
        for drift in ('', after.replace('0x33','0x31'), after.replace('0xf000fc2001','0x0')):
            with self.assertRaises(ValueError):
                result(pre + end.replace(after, drift))
        with self.assertRaises(ValueError):
            result(self.fenced_fixture('peer-proxy')[1] + end)

        from intel_edp_peer_dma import ISOLATE_PROFILE
        parse, decode, check = trial_parsers(ISOLATE_PROFILE)
        cmd = command.replace('peer-mailbox','peer-isolate')
        self.assertEqual(parse(cmd)['volume'], '37d8c5d0')
        with self.assertRaises(ValueError):
            parse(command)
        joint = ('intel-peer-isolate: v=1 passed=1 step=7 table=0x410000 original=0x8ac000a3 '
                 'restored=0x8ac000a3 invlpg=1030 neighbors=509 absent=2 returned=512 guard=3 epoch=2 authority=none\n')
        combined = pre.replace(command,cmd) + end.replace(row, row.replace('v=1','v=2') + joint)
        before = combined.split('laptop-capture: completed=')[0]
        self.assertTrue(check(before, combined, native=True))
        with self.assertRaises(ValueError):
            result(combined)
        for old,new in [('passed=1','passed=0'),('step=7','step=2'),('0x410000','0x40f000'),
                        ('restored=0x8ac000a3','restored=0x8ac000a1'),('1030','1029'),('509','508'),
                        ('absent=2','absent=1'),('512','511'),('guard=3','guard=2'),('epoch=2','epoch=3'),
                        ('authority=none','authority=write'),(joint,''),(joint,joint*2)]:
            altered = combined.replace(joint,joint.replace(old,new))
            with self.subTest(field=old), self.assertRaises(ValueError):
                decode(altered)
            with self.assertRaises(ValueError):
                check(before,altered,native=True)

        from intel_edp_peer_dma import RETIRE_PROFILE
        parse, decode, check = trial_parsers(RETIRE_PROFILE)
        self.assertEqual(parse(cmd.replace('peer-isolate','peer-retire'))['volume'], '37d8c5d0')
        memory = ('intel-peer-memory: v=1 complete=1 begin=847720 end=847910 ack=0x12030000 checks=45 '
                  'pins=3 passes=3 matches=4452 destination=0 engines=0 l3=0 authority=none\n')
        text = combined.replace('peer-isolate srvros.', 'peer-retire srvros.').replace(
            'remap_writes=13','remap_writes=14').replace(joint,memory+joint)
        first = text.split('laptop-capture: completed=')[0]
        self.assertTrue(check(first,text,native=True))
        self.assertFalse(decode(text)['native_complete'])
        for old,new in [('complete=1','complete=0'),('847720','847700'),('847910','848001'),
                        ('0x12030000','0x12010000'),('checks=45','checks=0'),('pins=3','pins=2'),
                        ('checks=45','checks=35'),('checks=45','checks=38'),('checks=45','checks=549'),
                        ('matches=4452','matches=4451'),('passes=3','passes=2'),('l3=0','l3=1'),
                        ('destination=0','destination=1'),('engines=0','engines=1'),
                        ('authority=none','authority=write'),(memory,''),(memory,memory*2)]:
            with self.subTest(field=old), self.assertRaises(ValueError):
                decode(text.replace(memory,memory.replace(old,new)))
        with self.assertRaises(ValueError):
            check(first,text.replace('checks=45 ','checks=46 '),native=True)
        with self.assertRaises(ValueError):
            decode(text.replace('remap_writes=14','remap_writes=13'))

        from intel_edp_peer_dma import ROUTE_PROFILE
        parse, decode, check = trial_parsers(ROUTE_PROFILE)
        self.assertEqual(parse(cmd.replace('peer-isolate','peer-route'))['volume'], '37d8c5d0')
        row = ('intel-peer-route: v=1 complete=1 samples=6 first=1048576 second=1048576 '
               'begin=865010 end=865990 maps=2041 retired=2041 pinned=7 hash=0xc9a9606e1812d325 '
               'phase=0 mismatch=0 actual=0x0 posted=0 authority=none\n')
        layout = text.replace('peer-retire srvros.', 'peer-route srvros.').replace(
            'hash=0xaaa ', 'hash=0xc9a9606e1812d325 ').replace(memory,row+memory)
        pre = layout.split('laptop-capture: completed=')[0]
        self.assertTrue(check(pre,layout,native=True))
        self.assertFalse(decode(layout)['native_complete'])
        for old,new in [('complete=1','complete=0'),('samples=6','samples=5'),('865010','864999'),
                        ('865990','866001'),('1048576','1048575'),('maps=2041','maps=2040'),
                        ('retired=2041','retired=2040'),('pinned=7','pinned=6'),('d325','d326'),
                        ('mismatch=0','mismatch=1'),('posted=0','posted=1'),('phase=0','phase=1'),
                        ('authority=none','authority=write'),(row,''),(row,row*2)]:
            with self.subTest(field=old), self.assertRaises(ValueError):
                decode(layout.replace(row,row.replace(old,new)))
        with self.assertRaises(ValueError):
            check(pre,layout.replace('865990','865991'),native=True)

        from intel_edp_peer_dma import SHADOW_PROFILE
        parse, decode, check = trial_parsers(SHADOW_PROFILE)
        frame = ('intel-peer-frame: v=1 physical=0x411000 begin=760000 end=846400 copied=1484 '
                 'flushed=1484 verified=1484 digest=0xf71421456a483ba5 complete=1 authority=none\n')
        shadow = ('intel-peer-shadow: v=1 trees=4 begin=865991 end=865999 verified=1484 '
                  'digest=0xf71421456a483ba5 authority=none\n')
        final = layout.replace('peer-route srvros.', 'peer-shadow srvros.').replace(row,row+shadow+frame)
        pre = final.split('laptop-capture: completed=')[0]
        self.assertTrue(check(pre,final,native=True))
        self.assertFalse(decode(final)['native_complete'])
        for old, new in [('trees=4','trees=3'), ('865991','865989'), ('865999','866001'),
                         ('1484','1483'), ('3ba5','3ba4'), ('authority=none','authority=write'),
                         (shadow,''), (shadow,shadow*2)]:
            with self.subTest(field=old), self.assertRaises(ValueError):
                decode(final.replace(shadow,shadow.replace(old,new)))
        with self.assertRaises(ValueError):
            check(pre,final.replace('865991','865992'),native=True)
        with self.assertRaises(ValueError):
            decode(final.replace(frame,''))

        from intel_edp_peer_dma import PLAN_PROFILE
        parse, decode, check = trial_parsers(PLAN_PROFILE)
        plan = ('intel-peer-plan: v=1 samples=6 fault=0 base=0x1ff000000 mask=0x7fff000c00 '
                'remap=0x1ff000001 limit=0x26ef00001 image=0x411000 planned=1484 restored=1484 '
                'hash=0x587901ced03ce401 stores=0 authority=none\n')
        full = final.replace('peer-shadow srvros.', 'peer-plan srvros.').replace(shadow,shadow+plan)
        pre = full.split('laptop-capture: completed=')[0]
        self.assertTrue(check(pre, full, native=True))
        self.assertFalse(decode(full)['native_complete'])
        for old, new in [('samples=6','samples=5'), ('fault=0','fault=1'), ('c00 ','800 '),
                         ('0x1ff000000','0x2ff000000'), ('0x1ff000001','0x1ff000000'),
                         ('0x26ef00001','0x26ef00000'), ('411000','412000'), ('e401','e400'),
                         ('planned=1484','planned=1483'), ('restored=1484','restored=1483'),
                         ('stores=0','stores=1'), ('authority=none','authority=write'),
                         (plan,''), (plan,plan*2)]:
            bad = full.replace(plan, plan.replace(old,new))
            with self.subTest(field=old), self.assertRaises(ValueError):
                decode(bad)
            with self.assertRaises(ValueError):
                check(pre,bad,native=True)

        from intel_edp_peer_dma import BAR_PROFILE
        parse, decode, check = trial_parsers(BAR_PROFILE)
        bar = ('intel-peer-bar: v=1 passes=2 reads=3 fault=0 page=0x0 frame0=4294967294 '
               'frame1=87 peer=0 engines=0 l3=0 authority=none\n')
        packet = full.replace('peer-plan srvros.', 'peer-bar srvros.').replace(plan,plan+bar)
        pre = packet.split('laptop-capture: completed=')[0]
        self.assertTrue(check(pre,packet,native=True))
        self.assertFalse(decode(packet)['native_complete'])
        for old,new in [('passes=2','passes=1'), ('reads=3','reads=2'), ('fault=0','fault=1'),
                        ('page=0x0','page=0xc0000'), ('4294967294','4294967290'), ('87','40'),
                        ('peer=0','peer=1'), ('engines=0','engines=1'), ('l3=0','l3=1'),
                        ('authority=none','authority=write'), (bar,''), (bar,bar*2)]:
            bad = packet.replace(bar,bar.replace(old,new))
            with self.subTest(field=old), self.assertRaises(ValueError):
                decode(bad)
            with self.assertRaises(ValueError):
                check(pre,bad,native=True)

        from intel_edp_peer_dma import OWNER_PROFILE
        parse, decode, check = trial_parsers(OWNER_PROFILE)
        lease = ('intel-peer-owner: v=1 phase=5 failed=0 checks=702 begin=864020 planned=864800 '
                 'end=864900 limit=942500 display=1 guard=2 cpu=0x1000 dma=0x401000 upper=2 lower=3 '
                 'image=0x411000 peer_end=847910 graphics_end=849000 hardware=0 authority=none\n')
        held_frame = frame.replace('760000','864030').replace('846400','864710')
        owned = packet.replace('peer-bar srvros.', 'peer-owner srvros.').replace(frame,lease+held_frame)
        pre = owned.split('laptop-capture: completed=')[0]
        self.assertTrue(check(pre,owned,native=True))
        self.assertFalse(decode(owned)['native_complete'])
        for old,new in [('phase=5','phase=6'), ('checks=702','checks=0'), ('failed=0','failed=1'),
                        ('864020','864009'), ('864800','864700'), ('864900','865001'), ('942500','942501'),
                        ('display=1','display=0'), ('guard=2','guard=3'), ('0x1000','0x1001'),
                        ('0x401000','0x402000'), ('lower=3','lower=2'), ('0x411000','0x412000'),
                        ('847910','847909'), ('849000','849001'), ('hardware=0','hardware=1'),
                        ('authority=none','authority=write'), (lease,''), (lease,lease*2)]:
            bad = owned.replace(lease,lease.replace(old,new))
            with self.subTest(field=old), self.assertRaises(ValueError):
                decode(bad)
            with self.assertRaises(ValueError):
                check(pre,bad,native=True)
        with self.assertRaises(ValueError):
            decode(owned.replace(held_frame,frame))
        with self.assertRaises(ValueError):
            decode(owned.replace('864710','865001'))

        from intel_edp_peer_dma import WATCH_PROFILE
        parse, decode, check = trial_parsers(WATCH_PROFILE)
        monitor = ('intel-peer-watch: v=1 checks=703 rounds=17 context=0x28000000 phases=15 '
                   'pairs=1484 fault=0 begin=864021 end=864850 destination=0 engines=0 l3=0 authority=none\n')
        watched = owned.replace('peer-owner srvros.', 'peer-watch srvros.').replace(lease,lease+monitor)
        watched = watched.replace('0x10800303','0x40800000')
        pre = watched.split('laptop-capture: completed=')[0]
        self.assertTrue(check(pre,watched,native=True))
        for old,new in [('checks=703','checks=702'),('rounds=17','rounds=10'),('phases=15','phases=7'),
                        ('0x28000000','0xa0000000'),('pairs=1484','pairs=1483'),('fault=0','fault=2'),
                        ('864021','864031'),('864850','864800'),('864850','864901'),
                        ('destination=0','destination=1'),('engines=0','engines=1'),('l3=0','l3=1'),
                        (monitor,''),(monitor,monitor*2)]:
            bad = watched.replace(monitor,monitor.replace(old,new))
            with self.subTest(field=old), self.assertRaises(ValueError):
                decode(bad)
        with self.assertRaises(ValueError):
            check(pre,watched.replace('rounds=17','rounds=16'),native=True)

        from intel_edp_peer_dma import TRACE_PROFILE
        parse, decode, check = trial_parsers(TRACE_PROFILE)
        empty = ('intel-peer-trace: v=1 phase=0 sample=0 step=0 reg=0x0 valid=0 '
                 'expected=0x0 observed=0x0 at=0 authority=none\n')
        traced = watched.replace('peer-watch srvros.', 'peer-trace srvros.').replace(monitor, empty+monitor)
        self.assertTrue(check(traced.split('laptop-capture: completed=')[0], traced, native=True))
        for bad in ('', empty*2, empty.replace('sample=0','sample=1')):
            with self.assertRaises(ValueError):
                decode(traced.replace(empty,bad))

        from intel_edp_peer_dma import SIGNALS_PROFILE
        parse, decode, check = trial_parsers(SIGNALS_PROFILE)
        row = ('intel-peer-signals: v=1 neither=3 wake=400 active=200 both=100 '
               'engines=0 destination=0 authority=none\n')
        live = traced.replace('peer-trace srvros.', 'peer-signals srvros.').replace(empty,row+empty)
        live = live.replace('core0=0x40800000 core1=0x40800000','core0=0xc0800000 core1=0x80800000')
        self.assertTrue(check(live.split('laptop-capture: completed=')[0],live,native=True))
        for bad in ('', row*2, row.replace('wake=400','wake=399'), row.replace('active=200','active=201'),
                    row.replace('engines=0','engines=1'), row.replace('destination=0','destination=1')):
            with self.assertRaises(ValueError):
                decode(live.replace(row,bad))
        for bit in range(30):
            with self.subTest(bit=bit), self.assertRaises(ValueError):
                decode(live.replace('core1=0x80800000',f'core1={0x80800000 ^ (1 << bit):#x}'))

        from intel_edp_peer_dma import MASK_PROFILE
        cleared = live.replace('request0=0x10000','request0=0x0').replace('request1=0x10000','request1=0x0')
        with self.assertRaises(ValueError):
            decode(cleared)
        parse, decode, check = trial_parsers(MASK_PROFILE)
        masks = 'intel-peer-mask: v=1 zero=702 nonzero=1 seen=0x1 authority=none\n'
        packet = cleared.replace('peer-signals srvros.', 'peer-mask srvros.').replace(row,masks+row)
        self.assertTrue(check(packet.split('laptop-capture: completed=')[0],packet,native=True))
        decode(packet.replace('request1=0x0','request1=0xffff0000'))
        for field in ('request0','request1','ack0','ack1'):
            for bit in range(16 if field.startswith('request') else 32):
                with self.subTest(field=field,bit=bit), self.assertRaises(ValueError):
                    decode(packet.replace(f'{field}=0x0',f'{field}={1<<bit:#x}'))
        for bad in ('', masks*2, masks.replace('zero=702','zero=701'),
                    masks.replace('seen=0x1','seen=0x0'), masks.replace('seen=0x1','seen=0x10000')):
            with self.assertRaises(ValueError):
                decode(packet.replace(masks,bad))

        from intel_edp_peer_dma import ORDER_PROFILE
        parse, decode, check = trial_parsers(ORDER_PROFILE)
        order = ('intel-peer-order: v=1 rounds=2 fault=0 before=847715 after=864950 relaxed=0x100 '
                 'no_snoop=0x20000 ido=0x0 pending=0x10000 destination=0 engines=0 authority=none\n')
        ordered = packet.replace('peer-mask srvros.', 'peer-order srvros.').replace(masks, order+masks)
        self.assertTrue(check(ordered.split('laptop-capture: completed=')[0],ordered,native=True))
        result = decode(ordered)
        self.assertEqual(result['peer_boot']['ordering']['integrated_masters'], 0xa0fc)
        self.assertFalse(result['native_complete'])
        for bad in ('', order*2, order.replace('847715','847721'), order.replace('864950','864899'),
                    order.replace('ido=0x0','ido=0x4'), order.replace('fault=0','fault=1'),
                    order.replace('engines=0','engines=1'), order.replace('destination=0','destination=1'),
                    order.replace('rounds=2','rounds=1'), order.replace('authority=none','authority=yes')):
            with self.assertRaises(ValueError):
                decode(ordered.replace(order,bad))

        from intel_edp_peer_dma import COLOR_PROFILE
        parse, decode, check = trial_parsers(COLOR_PROFILE)
        before = ordered.replace('peer-order srvros.', 'peer-color srvros.').split('laptop-capture: completed=')[0]
        windows = ''.join(f'intel-peer-color-window: v=1 index={i} first={10*i} last={10*i+3} '
                          f'crc2=0x{1+i%2} crc3=0x{1+i%2} backing=0xb583d3ad\n' for i in range(5))
        summary = 'intel-peer-color: v=1 windows=5 rgb=0x306090 complete=1 retained=0 alternate_writes=0 ggtt_writes=0\n'
        terminal = before + windows + summary + 'laptop-capture: completed=yes\n'
        self.assertTrue(check(before, terminal, native=True))
        self.assertEqual(decode(terminal)['peer_boot']['color']['reference_crc'], 2)
        for bad in ('', windows * 2, windows.replace('first=10', 'first=3'),
                    windows.replace('backing=0xb583d3ad', 'backing=0x123'),
                    windows.replace('crc2=0x2', 'crc2=0x1'), windows.replace('0x2', '0x1'),
                    windows.replace('first=40 last=43 crc2=0x1 crc3=0x1', 'first=40 last=43 crc2=0x3 crc3=0x3')):
            with self.assertRaises(ValueError):
                decode(terminal.replace(windows, bad))
        for bad in ('', summary * 2, summary.replace('retained=0','retained=1'),
                    summary.replace('rgb=0x306090','rgb=0x123'), summary.replace('writes=0','writes=1')):
            with self.assertRaises(ValueError):
                decode(terminal.replace(summary, bad))
        with self.assertRaises(ValueError):
            check(before + windows, terminal, native=True)

    def test_first_monitor_failure(self):
        from intel_edp_peer_dma import first_failure
        def parse(line, mask=False):
            return first_failure(line, dict(fault=16, checks=4, rounds=2, begin=941152),
                                 dict(phase=6, failed=2, begin=941100),
                                 [{},{},dict(core1=0x40800000, residency=0x17d5c4)],
                                 dict(smi=12), dict(end=944217), mask=mask)
        active = ('intel-peer-trace: v=1 phase=2 sample=5 step=1 reg=0xa188 valid=1 '
                  'expected=0x0 observed=0x10001 at=943000 authority=none')
        self.assertEqual(parse(active,True)['observed'],0x10001)
        with self.assertRaises(ValueError):
            parse(active.replace('0x10001','0x10000'),True)
        for i,(reg,value) in enumerate(((0xa188,0x10000),(0x130044,0),(0x138060,0x40800000),
                                        (0x138108,0x17d5c4),(0x34,12)),1):
            line = (f'intel-peer-trace: v=1 phase=2 sample=5 step={i} reg={reg:#x} valid=1 '
                    f'expected={value:#x} observed={value+1:#x} at=943000 authority=none')
            self.assertEqual(parse(line)['reason'],'mismatch')
            missing = line.replace('valid=1','valid=0').replace(f'observed={value+1:#x}','observed=0x0')
            if i == 5:
                with self.assertRaises(ValueError):
                    parse(missing)
            else:
                self.assertEqual(parse(missing)['reason'],'read unavailable')
            for old,new in [('sample=5','sample=4'),('phase=2','phase=1'),('valid=1','valid=0'),
                            ('943000','944218'),('943000','941151'),(f'reg={reg:#x}','reg=0x0'),
                            (f'expected={value:#x}','expected=0x77'),
                            (f'observed={value+1:#x}',f'observed={value:#x}')]:
                with self.subTest(step=i,field=old), self.assertRaises(ValueError):
                    parse(line.replace(old,new))

    def test_display_audio_exclusion(self):
        from intel_edp_peer_dma import PROXY_PROFILE
        command, pre, fenced, _ = self.fenced_fixture('peer-proxy')
        row = ('intel-peer-proxy: v=1 samples=2 checks=12 command=0x6 strap=0x20100042 video=0x0 '
               'codec=0x80862808 audio=0x0 well=0x40000000 smi=7 authority=none\n')
        end = (fenced + row + 'intel-peer-surface: v=1 epoch=2 aperture=0xb1080000 physical=0x8d081000 pages=1484 '
               'pins=4 routes=6 strap=0x20100042 blockers=0 fault=0 authority=none\nlaptop-capture: completed=yes\n')
        recipe, result, checkpoint = trial_parsers(PROXY_PROFILE)
        self.assertEqual(recipe(command)['volume'], '37d8c5d0')
        self.assertTrue(checkpoint(pre + end.split('laptop-capture:')[0], pre + end, native=True))
        for old, new in (('samples=2','samples=1'), ('checks=12','checks=6'), ('command=0x6','command=0x2'),
                         ('video=0x0','video=0x80000000'), ('audio=0x0','audio=0x40000000'),
                         ('0x80862808','0x0'), ('0x20100042','0x20100040'), ('well=0x40000000','well=0x0'),
                         ('authority=none','authority=write'), (row,''), (row,row*2)):
            with self.subTest(field=old), self.assertRaises(ValueError):
                result(pre + end.replace(row, row.replace(old,new)))
        with self.assertRaises(ValueError):
            result(self.fenced_fixture('peer-surface')[1] + end)

    def test_surface_guard_matches_candidate_and_brackets_every_pass(self):
        from intel_edp_peer_dma import SURFACE_PROFILE
        command, pre, fenced, _ = self.fenced_fixture('peer-surface')
        pre += fenced
        row = ('intel-peer-surface: v=1 epoch=2 aperture=0xb1080000 physical=0x8d081000 pages=1484 '
               'pins=4 routes=6 strap=0x20100042 blockers=0 fault=0 authority=none\n')
        terminal = pre + row + 'laptop-capture: completed=yes\n'
        recipe, result, checkpoint = trial_parsers(SURFACE_PROFILE)
        self.assertEqual(recipe(command)['volume'], '37d8c5d0')
        self.assertTrue(checkpoint(pre + row, terminal, native=True))
        self.assertFalse(result(terminal)['native_complete'])
        for old, new in (('epoch=2', 'epoch=0'), ('0xb1080000', '0xb3040000'),
                         ('0x8d081000','0x8d082000'), ('pages=1484','pages=1356'),
                         ('pins=4','pins=3'), ('routes=6','routes=5'), ('0x20100042','0x20000042'),
                         ('0x20100042','0x24100042'), ('blockers=0','blockers=1'),
                         ('fault=0','fault=1'), ('authority=none','authority=write')):
            with self.subTest(field=old), self.assertRaises(ValueError):
                result(terminal.replace(row, row.replace(old, new)))
        for replacement in ('',row * 2):
            with self.assertRaises(ValueError):
                result(terminal.replace(row, replacement))
        with self.assertRaises(ValueError):
            checkpoint(pre, terminal, native=True)

    def test_fenced_drain_binds_three_vectors_to_the_restrictive_root(self):
        from intel_edp_peer_dma import FENCED_PROFILE
        command, pre, row, samples = self.fenced_fixture('peer-fenced-drain')
        digest = int(pre.split('digest=')[1].split()[0], 16)
        terminal = pre + row + 'laptop-capture: completed=yes\n'
        recipe, result, checkpoint = trial_parsers(FENCED_PROFILE)
        self.assertEqual(recipe(command)['volume'], '37d8c5d0')
        self.assertTrue(checkpoint(pre + row, terminal, native=True))
        self.assertFalse(result(terminal)['native_complete'])
        for old, new in ((row, ''), (row, row * 2), (row, row.replace('none', 'write')),
                         ('passes=3', 'passes=2'), ('entries=4452', 'entries=4451'),
                         ('aliases=0', 'aliases=1'), ('verified=1', 'verified=0'),
                         ('root=0x401000 passes', 'root=0x411000 passes'), (samples, ''),
                         (f'digest={digest:#x}', 'digest=0xbbd5a42fae22d9e0')):
            with self.subTest(field=old), self.assertRaises(ValueError):
                result(terminal.replace(old, new))
        with self.assertRaises(ValueError):
            checkpoint(pre, terminal, native=True)

    def test_upper_drain_joins_three_pte_samples_to_the_census_and_restore(self):
        command, pre, samples = self.upper_fixture('peer-upper-drain')
        terminal = pre + 'laptop-capture: completed=yes\n'
        parse_recipe, parse_result, parse_checkpoint = trial_parsers(UPPER_DRAIN_PROFILE)
        self.assertEqual(parse_recipe(command)['volume'], '37d8c5d0')
        self.assertTrue(parse_checkpoint(pre, terminal, native=True))
        report = parse_result(terminal)
        self.assertTrue(report['peer_boot']['graphics_drain']['remapper_drained'])
        self.assertFalse(report['native_complete'])
        for old, new in (('fallback=0x8c001001', 'fallback=0x8c002001'), (samples, ''),
                         ('begin=849100', 'begin=848999'), ('end=864010', 'end=865001'),
                         ('restore_begin=866000', 'restore_begin=864999'),
                         ('held=0x00900002', 'held=0x00900003')):
            with self.subTest(field=old), self.assertRaises(ValueError):
                parse_result(terminal.replace(old, new))

        tiled = ('intel-peer-tiled-range: v=1 first=4224 pages=1484 physical=0x8d081000 '
                 'matches=1484 aliases=0 verified=1 authority=none\n')
        self.assertTrue(parse_checkpoint(pre + tiled, pre + tiled + 'laptop-capture: completed=yes\n', native=True))
        self.assertTrue(parse_result(terminal + tiled)['peer_boot']['tiled_range']['unique'])
        for old, new in (('aliases=0', 'aliases=1'), ('matches=1484', 'matches=1483'), ('verified=1', 'verified=0')):
            with self.subTest(field=old):
                self.assertFalse(parse_result(terminal + tiled.replace(old, new))['peer_boot']['tiled_range']['unique'])
        for old, new in (('physical=0x8d081000', 'physical=0x8d082000'), ('authority=none', 'authority=write'),
                         ('first=4224', 'first=4225'), ('aliases=0', 'aliases=1048576')):
            with self.subTest(field=old), self.assertRaises(ValueError):
                parse_result(terminal + tiled.replace(old, new))
        with self.assertRaises(ValueError):
            parse_checkpoint(pre, terminal + tiled, native=True)

    def test_private_frame_binds_image_to_the_protected_sweep(self):
        command, base, sweep = scanout_checkpoint('peer-frame', 880000)
        sweep = sweep.replace('end=46400 entries=65536 maps=128 retired=128',
                              'end=840000 entries=1048576 maps=2048 retired=2048')
        pre = (base + sweep +
               'intel-peer-display-bars: v=1 inventories=3 mmio=0xc0000000 aperture=0xb0000000 authority=none\n'
               'intel-peer-fresh-range: v=1 first=1047040 matches=1484 fallback=0x8c001001 returned=1 authority=none\n')
        from intel_edp_peer_dma import FRAME_PROFILE
        row = ('intel-peer-frame: v=1 physical=0x411000 begin=760000 end=840000 copied=1484 '
               'flushed=1484 verified=1484 digest=0xf71421456a483ba5 complete=1 authority=none\n')
        terminal = pre + row + 'laptop-capture: completed=yes\n'
        parse_recipe, parse_result, parse_checkpoint = trial_parsers(FRAME_PROFILE)
        self.assertEqual(parse_recipe(command)['volume'], '37d8c5d0')
        self.assertTrue(parse_checkpoint(pre + row, terminal, native=True))
        self.assertTrue(parse_result(terminal)['peer_boot']['private_frame']['complete'])
        for field in ('physical', 'begin', 'end', 'copied', 'flushed', 'verified', 'digest', 'complete', 'authority'):
            with self.subTest(field=field), self.assertRaises(ValueError):
                token = next(t for t in row.split() if t.startswith(field + '='))
                parse_result(terminal.replace(row, row.replace(token, field + '=0')))
        for bad in ('', row * 2, row.replace('840000', '839999'), row.replace('760000', '840000')):
            with self.assertRaises(ValueError):
                parse_result(terminal.replace(row, bad))
        with self.assertRaises(ValueError):
            parse_checkpoint(pre, terminal, native=True)
        with self.assertRaises(ValueError):
            parse_result(terminal, native=False)

    def test_fresh_range_requires_the_complete_upper_table_and_no_authority(self):
        command, base, sweep = scanout_checkpoint('peer-fresh-range', 880000)
        sweep = sweep.replace('end=46400 entries=65536 maps=128 retired=128',
                              'end=840000 entries=1048576 maps=2048 retired=2048')
        pre = (base + sweep +
               'intel-peer-display-bars: v=1 inventories=3 mmio=0xc0000000 aperture=0xb0000000 authority=none\n'
               'intel-peer-fresh-range: v=1 first=1047040 matches=1484 fallback=0x8c001001 returned=1 authority=none\n')
        terminal = pre + 'laptop-capture: completed=yes\n'
        parse_recipe, parse_result, parse_checkpoint = trial_parsers(FRESH_RANGE_PROFILE)
        self.assertEqual(parse_recipe(command)['volume'], '37d8c5d0')
        self.assertTrue(parse_checkpoint(pre, terminal, native=True))
        self.assertFalse(parse_result(terminal)['native_complete'])
        for old, new in (('entries=1048576', 'entries=65536'), ('retired=2048', 'retired=2047'),
                         ('first=1047040', 'first=65536'), ('matches=1484', 'matches=1483'),
                         ('fallback=0x8c001001', 'fallback=0x0'), ('returned=1', 'returned=0'),
                         ('returned=1 authority=none', 'returned=1 authority=write'),
                         ('ggtt_writes=0', 'ggtt_writes=1')):
            with self.subTest(field=old), self.assertRaises(ValueError):
                parse_result(terminal.replace(old, new))
        with self.assertRaises(ValueError):
            parse_checkpoint(pre, terminal.replace('fallback=0x8c001001', 'fallback=0x8c002001'), native=True)

    def test_io_decode_trial_requires_io_disabled_during_the_graphics_drain(self):
        command, base, scope, drain = graphics_checkpoint('peer-io-decode')
        drain = drain.replace('held=0x00900003', 'held=0x00900002')
        pre = (base + scope + drain +
               'intel-peer-display-bars: v=1 inventories=3 mmio=0xc0000000 aperture=0xb0000000 authority=none\n'
               'intel-peer-joined: v=1 restore_begin=66000\n'
               'intel-peer-io-decode: v=1 iobar=0x3001 held_checks=57\n')
        terminal = pre + 'laptop-capture: completed=yes\n'
        parse_recipe, parse_result, parse_checkpoint = trial_parsers(IO_DECODE_PROFILE)
        self.assertEqual(parse_recipe(command)['volume'], '37d8c5d0')
        self.assertTrue(parse_checkpoint(pre, terminal, native=True))
        qualified = parse_result(terminal)
        self.assertTrue(qualified['diagnostic_complete'])
        self.assertFalse(qualified['native_complete'])
        self.assertEqual(qualified['peer_boot']['io_decode']['iobar'], 0x3001)
        for old, new in (('held=0x00900002', 'held=0x00900003'), ('held=0x00900002', 'held=0x00900000'),
                         ('restored=0x00900007', 'restored=0x00900006'), ('iobar=0x3001', 'iobar=0x0'),
                         ('iobar=0x3001', 'iobar=0x3002'), ('iobar=0x3001', 'iobar=0x10003001'),
                         ('held_checks=57', 'held_checks=52')):
            with self.subTest(field=old, replacement=new), self.assertRaises(ValueError):
                parse_result(terminal.replace(old, new))
        with self.assertRaises(ValueError):
            parse_checkpoint(pre, terminal.replace('iobar=0x3001', 'iobar=0x3041'), native=True)
        with self.assertRaises(ValueError):
            recipe(command, graphics=True, display_bars=True)

    def test_pch_smi_samples_bracket_the_restore_without_authority(self):
        _, base, scope, drain = graphics_checkpoint('peer-io-decode')
        pre = (base + scope + drain.replace('held=0x00900003', 'held=0x00900002') +
               'intel-peer-display-bars: v=1 inventories=3 mmio=0xc0000000 aperture=0xb0000000 authority=none\n'
               'intel-peer-joined: v=1 restore_begin=66000\n'
               'intel-peer-io-decode: v=1 iobar=0x3001 held_checks=57\n')
        fields = ('pmcon=0x12e4 enable=0x33 status=0x4900 trap_status=0x0 '
                  'trap0=0xf000fc2001 trap1=0x0 trap2=0x0 trap3=0x0 authority=0\n')
        before = 'intel-peer-pch-smi: v=1 phase=0 begin=900 end=950 ' + fields
        after = 'intel-peer-pch-smi: v=1 phase=1 begin=68100 end=68400 ' + fields
        pre += before + after
        terminal = pre + 'laptop-capture: completed=yes\n'
        _, parse_result, parse_checkpoint = trial_parsers(IO_DECODE_PROFILE)
        samples = parse_result(terminal)['peer_boot']['pch_smi']
        self.assertEqual([sample['armed_traps'] for sample in samples], [1, 1])
        self.assertTrue(parse_checkpoint(pre, terminal, native=True))
        for altered in (terminal.replace(before, ''), terminal.replace(before, before + before),
                        terminal.replace('end=950', 'end=1300'), terminal.replace('begin=68100', 'begin=67999'),
                        terminal.replace('authority=0', 'authority=1'),
                        terminal.replace('enable=0x33', 'enable=0xffffffff')):
            with self.subTest(altered=altered), self.assertRaises(ValueError):
                parse_result(altered)
        with self.assertRaises(ValueError):
            parse_checkpoint(pre, terminal.replace('status=0x4900', 'status=0x0'), native=True)

    def test_bars_stay_excluded_until_after_graphics_drain_and_pci_restore(self):
        command, base, scope, drain = graphics_checkpoint('peer-bars-drain')
        bars = 'intel-peer-display-bars: v=1 inventories=3 mmio=0xc0000000 aperture=0xb0000000 authority=none\n'
        joined = 'intel-peer-joined: v=1 restore_begin=66000\n'
        pre = base + bars + scope + drain + joined
        terminal = pre + 'laptop-capture: completed=yes\n'
        parse_recipe, parse_result, parse_checkpoint = trial_parsers(BARS_DRAIN_PROFILE)
        self.assertEqual(PROFILES[BARS_DRAIN_PROFILE], '--intel-edp-span-handoff=peer-bars-drain')
        self.assertEqual(parse_recipe(command)['volume'], '37d8c5d0')
        self.assertTrue(parse_checkpoint(pre, terminal, native=True))
        qualified = parse_result(terminal)
        self.assertTrue(qualified['diagnostic_complete'])
        self.assertFalse(qualified['native_complete'])
        self.assertEqual(qualified['peer_boot']['joined_restore']['restore_begin'], 66000)
        for old, new in ((bars, ''), (joined, ''), (drain, ''), (joined, joined * 2),
                         ('restore_begin=66000', 'restore_begin=0'),
                         ('restore_begin=66000', 'restore_begin=64000'),
                         ('restore_begin=66000', 'restore_begin=68000')):
            with self.subTest(field=old, replacement=new), self.assertRaises(ValueError):
                parse_result(terminal.replace(old, new))
        with self.assertRaises(ValueError):
            parse_checkpoint(pre, terminal.replace('restore_begin=66000', 'restore_begin=67000'), native=True)
        for legacy in ({'display_bars': True}, {'graphics': True}):
            with self.subTest(legacy=legacy), self.assertRaises(ValueError):
                recipe(command, **legacy)

    def test_display_bars_require_exact_profile_and_three_matching_inventories(self):
        command, base, sweep = scanout_checkpoint('peer-display-bars', 68000)
        bars = 'intel-peer-display-bars: v=1 inventories=3 mmio=0xc0000000 aperture=0xb0000000 authority=none\n'
        preflight = base + sweep + bars
        terminal = preflight + 'laptop-capture: completed=yes\n'
        self.assertTrue(checkpoint(preflight, terminal, native=True, display_bars=True))
        qualified = result(terminal, display_bars=True)
        self.assertTrue(qualified['diagnostic_complete'])
        self.assertFalse(qualified['native_complete'])
        self.assertEqual(qualified['peer_boot']['display_bars']['inventories'], 3)
        for broken in (bars + bars, '', bars.replace('inventories=3', 'inventories=2'),
                       bars.replace('mmio=0xc0000000', 'mmio=0xc0800000'),
                       bars.replace('authority=none', 'authority=granted')):
            with self.subTest(bars=broken), self.assertRaises(ValueError):
                result(base + sweep + broken + 'laptop-capture: completed=yes\n', display_bars=True)
        with self.assertRaises(ValueError):
            result(terminal, scanout=True)
        with self.assertRaises(ValueError):
            recipe(command, scanout=True)

    def test_complete_only_with_exact_state_and_no_ggtt_store(self):
        terminal = 'laptop-capture: completed=yes\n'
        record = result(receipt() + '\n' + terminal)
        self.assertTrue(record['diagnostic_complete'])
        self.assertFalse(record['native_complete'])
        for changes in (
            dict(pci_state=5), dict(pci_writes=3), dict(stopped=0x205), dict(remap_state=5),
            dict(remap_writes=12), dict(proof_checks=3), dict(after=0x123), dict(ggtt_writes=1),
            dict(table=0x809001), dict(xhci_status=0x801), dict(xhci_legacy=0x10001),
            dict(begin=8500), dict(end=101001), dict(released=0), dict(alias_reason=1),
        ):
            with self.subTest(changes=changes), self.assertRaises(ValueError):
                result(receipt(**changes) + '\n' + terminal)

    def test_vm_refusal_and_pre_driver_receipt_in_both_snapshots(self):
        config = limine_config('a' * 16, EDP_CONFIGS[-1] + 'peer-dma-laptop-probe-37d8c5d0-auto-return')
        command = next(line.split('cmdline:', 1)[1].strip() for line in config.splitlines() if 'cmdline:' in line)
        committed = recipe(command)
        self.assertEqual(committed, {'volume': '37d8c5d0', 'release': 'a' * 16})
        with self.assertRaises(ValueError):
            recipe(command + ' srvros.intel-edp-cycle=on')
        row = receipt(**(dict.fromkeys(KEYS, 0) | dict(v=1, stage=1)))
        xhci = xhci_receipt()
        pre = xhci + '\n' + row + '\nlaptop-capture: boot options=' + command + '\n'
        terminal = pre + 'laptop-capture: completed=NO\n'
        self.assertTrue(checkpoint(pre, terminal, native=False))
        self.assertFalse(result(terminal, native=False)['diagnostic_complete'])
        for broken in (terminal.replace('stage=1', 'stage=2'), terminal + row, terminal.replace(row, ''),
                       terminal.replace('step=0', 'step=1'), terminal.replace(xhci, ''), terminal + xhci):
            with self.subTest(broken=broken), self.assertRaises(ValueError):
                checkpoint(pre, broken, native=False)

    def test_native_refusal_preserves_config_before_mmio(self):
        row = receipt(**(dict.fromkeys(KEYS, 0) | dict(v=1, stage=3, acquired=1, released=1, before=1)))
        config = dict(step=2, id=0x9cb18086, bar_lo=0xc1600004, pci_command=0x400)
        terminal = row + '\nlaptop-capture: completed=NO\n'
        self.assertEqual(result(xhci_receipt(**config) + '\n' + terminal)['peer_boot']['xhci']['pci_command'], 0x400)
        with self.assertRaises(ValueError):
            result(xhci_receipt(**(config | dict(step=3))) + '\n' + terminal)

    def test_fixed_lpc_refusal_keeps_the_display_unchanged_and_is_in_both_snapshots(self):
        command = ('srvros.storage=ram srvros.workspace-volume=37d8c5d0 srvros.desktop-release=aaaaaaaaaaaaaaaa '
                   'srvros.capture=intel-display srvros.intel-backing=read-only srvros.intel-cache=read-only '
                   'srvros.intel-edp-baseline=on srvros.intel-edp-handoff=peer-dma srvros.capture-failure=reboot')
        lpc = 'intel-peer-pci: v=1 requester=0x00f8 lpc_exclusion_missing=1\n'
        row = receipt(stage=6, complete=0, pci_state=4, pci_writes=0, stopped=0, remap_state=0, remap_stage=0,
                      remap_writes=0, proof_checks=0, end=0)
        pre = lpc + row + '\nlaptop-capture: boot options=' + command + '\n'
        terminal = pre + 'laptop-capture: completed=NO\n'
        self.assertTrue(checkpoint(pre, terminal, native=True))
        report = result(terminal)
        self.assertFalse(report['diagnostic_complete'])
        self.assertEqual(report['peer_boot']['pci_exclusion']['requester'], 0xf8)
        with self.assertRaises(ValueError):
            checkpoint(pre, terminal.replace(lpc, ''), native=True)
        for broken in (terminal.replace('0x00f8', '0x00fb'), terminal.replace('pci_state=4', 'pci_state=3'),
                       terminal.replace('after=0xb583d3ad', 'after=0x123')):
            with self.assertRaises(ValueError):
                result(broken)

    def test_preflight_requires_exact_recipe_and_all_write_counters_zero(self):
        config = limine_config('a' * 16, EDP_CONFIGS[-1] + 'peer-preflight-laptop-probe-37d8c5d0-auto-return')
        command = next(line.split('cmdline:', 1)[1].strip() for line in config.splitlines() if 'cmdline:' in line)
        self.assertEqual(recipe(command, preflight=True)['release'], 'a' * 16)
        with self.assertRaises(ValueError):
            recipe(command)
        records = dict.fromkeys(KEYS, 0) | dict(v=1, stage=11, complete=1, acquired=1, released=1,
                                               before=1, after=1, root=0x8afa8000, xhci_status=1, xhci_legacy=1)
        xhci = xhci_receipt(step=7, id=0x9cb18086, bar_lo=0xc1600004, pci_command=6)
        terminal = xhci + '\n' + receipt(**records) + '\nlaptop-capture: completed=yes\n'
        self.assertTrue(result(terminal, preflight=True)['diagnostic_complete'])
        inventory = 'intel-peer-inventory: v=1 stable=1 bus_masters=0x03fffffc\n'
        table = 'intel-peer-table: v=1 step=5 page=0x809000 released=1\n'
        report = result(inventory + table + terminal, preflight=True)['peer_boot']
        self.assertEqual(report['inventory']['bus_masters'], 0x03fffffc)
        self.assertEqual(report['table_lifetime']['page'], 0x809000)
        for bad_table in (table.replace('step=5', 'step=4'), table.replace('released=1', 'released=0'),
                          table.replace('0x809000', '0x8afa8000')):
            with self.assertRaises(ValueError):
                result(inventory + bad_table + terminal, preflight=True)
        for invalid in (inventory.replace('stable=1', 'stable=0'), inventory + inventory,
                        inventory.replace('0x03fffffc', '0x03fffffd')):
            with self.assertRaises(ValueError):
                result(invalid + terminal, preflight=True)
        for name in ('pci_writes', 'remap_writes', 'ggtt_writes', 'table'):
            with self.subTest(name=name), self.assertRaises(ValueError):
                broken = xhci + '\n' + receipt(**(records | {name: 1})) + '\nlaptop-capture: completed=yes\n'
                result(broken, preflight=True)
        with self.assertRaises(ValueError):
            result(terminal, preflight=False)

    def test_identity_preflight_requires_distinct_ram_and_a_retired_unpublished_root(self):
        config = limine_config('a' * 16, EDP_CONFIGS[-1] + 'peer-preflight-laptop-probe-37d8c5d0-auto-return')
        command = next(line.split('cmdline:', 1)[1].strip() for line in config.splitlines() if 'cmdline:' in line)
        summary = receipt(**(dict.fromkeys(KEYS, 0) | dict(v=1, stage=12, complete=1, acquired=1, released=1,
                           before=1, after=1, root=0x8afa8000, xhci_status=1, xhci_legacy=1)))
        inventory = 'intel-peer-inventory: v=1 stable=1 bus_masters=0x03ffbffc\n'
        table = 'intel-peer-table: v=1 step=0 page=0x0 released=0\n'
        identity = 'intel-peer-identity: v=1 step=5 arena=0x401000 private=0x411000 pages=9 digest=0x1234 released=1\n'
        xhci = xhci_receipt(step=7, id=0x9cb18086, bar_lo=0xc1600004, pci_command=6)
        pre = inventory + table + identity + xhci + '\n' + summary + '\nlaptop-capture: boot options=' + command + '\n'
        terminal = pre + 'laptop-capture: completed=yes\n'
        self.assertTrue(checkpoint(pre, terminal, native=True, preflight=True))
        self.assertEqual(result(terminal, preflight=True)['peer_boot']['identity']['pages'], 9)
        efi = 'intel-peer-efi-preparation: v=1 root=0xffee000 digest=0x4321 matched=1 authority=0\n'
        self.assertTrue(checkpoint(pre + efi, terminal + efi, native=True, preflight=True))
        self.assertEqual(result(terminal + efi, preflight=True)['peer_boot']['efi_preparation']['matched'], 1)
        transition = ('intel-peer-efi-transition: v=1 efi_status=0xc3000000 kernel_status=0x41000000 '
                      'efi_irta=0x8afa7007 kernel_irta=0x8afa7007\n')
        self.assertTrue(checkpoint(pre + efi + transition, terminal + efi + transition,
                                   native=True, preflight=True))
        graphics = ('intel-peer-efi-graphics: v=1 samples=3 backing=0x8c001000 efi_command=0x7 '
                    'efi_request=0x10000 efi_ack=0x1 efi_mmio=1 kernel_command=0x3 '
                    'kernel_request=0x10000 kernel_ack=0x0 kernel_mmio=1 authority=0\n')
        comparison = efi + transition + graphics
        self.assertTrue(checkpoint(pre + comparison, terminal + comparison, native=True, preflight=True))
        evidence = result(terminal + comparison, preflight=True)['peer_boot']['efi_graphics']
        self.assertEqual((evidence['efi_command'], evidence['kernel_command'], evidence['kernel_ack']), (7, 3, 0))
        lifetime = ('intel-peer-efi-lifetime: v=1 low=0x3f800000 high=0x7f800000 writable=3 reserved=3 '
                    'pages=87 digest=0x1234 irta_begin=0x8afa7000 irta_end=0x8afdf000 irta_attrs=0xf '
                    'efi_type=0 limine_type=0x1\n')
        self.assertTrue(checkpoint(pre + comparison + lifetime, terminal + comparison + lifetime,
                                   native=True, preflight=True))
        evidence = result(terminal + comparison + lifetime, preflight=True)['peer_boot']['efi_lifetime']
        self.assertEqual((evidence['writable'], evidence['reserved'], evidence['limine_type']), (3, 3, 1))
        with self.assertRaisesRegex(ValueError, 'checkpoint changed'):
            checkpoint(pre + comparison + lifetime, terminal + comparison, native=True, preflight=True)
        with self.assertRaisesRegex(ValueError, 'reservation'):
            result(terminal + comparison + lifetime.replace('reserved=3', 'reserved=7'), preflight=True)
        unavailable = graphics.replace('kernel_mmio=1', 'kernel_mmio=0').replace('kernel_request=0x10000',
                                                                                'kernel_request=0x0')
        self.assertEqual(result(terminal + efi + transition + unavailable,
                                preflight=True)['peer_boot']['efi_graphics']['kernel_mmio'], 0)
        for bad_graphics in (graphics + graphics, graphics.replace('samples=3', 'samples=1'),
                             graphics.replace('backing=0x8c001000', 'backing=0x8c002000'),
                             graphics.replace('authority=0', 'authority=1'),
                             graphics.replace('kernel_ack=0x0', 'kernel_ack=0xffffffff'),
                             graphics.replace('kernel_command=0x3', 'kernel_command=0x1')):
            with self.assertRaisesRegex(ValueError, 'graphics'):
                result(terminal + efi + transition + bad_graphics, preflight=True)
        with self.assertRaises(ValueError):
            checkpoint(pre + comparison, terminal + efi + transition + unavailable, native=True, preflight=True)
        for bad in (transition.replace('efi_status=0xc3000000', 'efi_status=0xc1000000'),
                    transition.replace('kernel_status=0x41000000', 'kernel_status=0xc3000000'),
                    transition.replace('kernel_irta=0x8afa7007', 'kernel_irta=0x8afa6007')):
            with self.assertRaisesRegex(ValueError, 'transition'):
                result(terminal + efi + bad, preflight=True)
        for bad in (efi.replace('authority=0', 'authority=1'), efi.replace('0xffee000', '0x8afa8000'),
                    efi.replace('digest=0x4321', 'digest=0x0'), efi + efi):
            with self.assertRaises(ValueError):
                result(terminal + bad, preflight=True)
        with self.assertRaises(ValueError):
            checkpoint(pre + efi, terminal, native=True, preflight=True)
        for line in (identity, inventory, table):
            with self.assertRaises(ValueError):
                result(terminal.replace(line, ''), preflight=True)
        for original, bad in (('private=0x411000', 'private=0x410000'),
                              ('private=0x411000', 'private=0x8afa8000'),
                              ('pages=9', 'pages=17'), ('digest=0x1234', 'digest=0x0'),
                              ('stage=12', 'stage=11'), ('pci_writes=0', 'pci_writes=1')):
            with self.subTest(field=original), self.assertRaises(ValueError):
                result(terminal.replace(original, bad), preflight=True)
        with self.assertRaises(ValueError):
            checkpoint(pre, terminal.replace('digest=0x1234', 'digest=0x1235'), native=True, preflight=True)

    def test_live_identity_requires_a_fresh_active_root_and_unchanged_interrupt_table(self):
        config = limine_config('a' * 16, EDP_CONFIGS[-1] + 'peer-identity-laptop-probe-37d8c5d0-auto-return')
        command = next(line.split('cmdline:', 1)[1].strip() for line in config.splitlines() if 'cmdline:' in line)
        self.assertEqual(recipe(command, identity_live=True)['release'], 'a' * 16)
        with self.assertRaises(ValueError):
            recipe(command)
        summary = receipt(stage=13, pci_state=0, pci_writes=0, stopped=0, proof_checks=0, table=0)
        inventory = 'intel-peer-inventory: v=1 stable=1 bus_masters=0x03ffbffc\n'
        table = 'intel-peer-table: v=1 step=0 page=0x0 released=0\n'
        identity = 'intel-peer-identity: v=1 step=5 arena=0x401000 private=0x411000 pages=9 digest=0x1234 released=1\n'
        switch = ('intel-peer-switch: v=1 step=5 inventory=3 active_status=0xc1000000 active_root=0x401000 '
                  'irta_before=0x123000 irta_active=0x123000 irta_after=0x123000\n')
        xhci = xhci_receipt(step=7, id=0x9cb18086, bar_lo=0xc1600004, pci_command=6)
        pre = inventory + table + identity + switch + xhci + '\n' + summary + '\nlaptop-capture: boot options=' + command + '\n'
        terminal = pre + 'laptop-capture: completed=yes\n'
        self.assertTrue(checkpoint(pre, terminal, native=True, identity_live=True))
        self.assertTrue(result(terminal, identity_live=True)['diagnostic_complete'])
        for original, bad in ((switch, ''), ('active_status=0xc1000000', 'active_status=0x41000000'),
                              ('active_root=0x401000', 'active_root=0x411000'),
                              ('irta_after=0x123000', 'irta_after=0x1000'), ('inventory=3', 'inventory=2'),
                              ('remap_writes=13', 'remap_writes=12'), ('ggtt_writes=0', 'ggtt_writes=1'),
                              ('pci_writes=0', 'pci_writes=1'), ('remap_state=3', 'remap_state=5')):
            with self.subTest(field=original), self.assertRaises(ValueError):
                result(terminal.replace(original, bad), identity_live=True)

    def test_full_scanout_requires_the_complete_census_inside_the_active_window(self):
        command, records, sweep = scanout_checkpoint('peer-scanout', 49000)
        terminal = records + sweep + 'laptop-capture: completed=yes\n'
        self.assertTrue(checkpoint(records + sweep, terminal, native=True, scanout=True))
        self.assertEqual(result(terminal, scanout=True)['peer_boot']['scanout']['entries'], 65536)
        with self.assertRaises(ValueError):
            recipe(command, identity_live=True)
        for original, bad in ((sweep, ''), ('pages=1484', 'pages=1356'), ('reserved=1', 'reserved=0'),
                              ('entries=65536', 'entries=65535'), ('retired=128', 'retired=127'),
                              ('begin=1300', 'begin=999'), ('end=46400', 'end=49000'),
                              ('frame1=2', 'frame1=8'), ('private=0x411000', 'private=0x8af00000')):
            with self.subTest(field=original), self.assertRaises(ValueError):
                result(terminal.replace(original, bad), scanout=True)
        with self.assertRaises(ValueError):
            checkpoint(records + sweep, terminal.replace('hash=0xaaa', 'hash=0xaab'), native=True, scanout=True)

        partial = (terminal.replace('stage=13 complete=1', 'stage=9 complete=0')
                   .replace('pages=1484 complete=1', 'pages=1484 complete=0')
                   .replace('entries=65536', 'entries=65535')
                   .replace('completed=yes', 'completed=NO'))
        self.assertFalse(result(partial, scanout=True)['diagnostic_complete'])

    def test_joined_drain_requires_one_graphics_request_and_both_verified_returns(self):
        command, records, scope, drain = graphics_checkpoint('peer-gfx-drain')
        pre = records + scope + drain
        terminal = pre + 'laptop-capture: completed=yes\n'
        self.assertTrue(checkpoint(pre, terminal, native=True, graphics=True))
        self.assertTrue(result(terminal, graphics=True)['peer_boot']['graphics_drain']['remapper_drained'])
        with self.assertRaises(ValueError):
            recipe(command, scanout=True)
        for old, new in ((scope, ''), (drain, ''), ('admitted=1536', 'admitted=1535'),
                         ('verified=1536', 'verified=1535'), ('guard=3', 'guard=2'),
                         ('begin=47500', 'begin=46300'), ('end=65000', 'end=68100'),
                         ('held=0x00900003', 'held=0x00900001'), ('restored=0x00900007', 'restored=0x00900003'),
                         ('final=0x1203000000000000', 'final=0x9003000000000000'), ('guards=53', 'guards=52')):
            with self.subTest(field=old), self.assertRaises(ValueError):
                result(terminal.replace(old, new), graphics=True)
        with self.assertRaises(ValueError):
            checkpoint(pre, terminal.replace('frame1=42', 'frame1=43'), native=True, graphics=True)

    def test_cold_and_awake_samples_are_bound_to_the_drain_and_upper_pte(self):
        command, records, scope, drain = graphics_checkpoint('peer-rc6')
        samples = ''.join(
            f'intel-peer-rc6: v=1 phase={phase} begin={begin} end={begin + 10} '
            f'core0=0x10800303 core1=0x10800303 residency={ticks:#x} '
            'request0=0x10000 ack0=0x0 request1=0x10000 ack1=0x0 pte=0x8c001001\n'
            for phase, (begin, ticks) in enumerate(((47700, 100), (49100, 1100), (64000, 11100)))
        )
        pre = records + scope + drain + samples
        terminal = pre + 'laptop-capture: completed=yes\n'
        self.assertTrue(checkpoint(pre, terminal, native=True, rc6=True))
        cold = result(terminal, rc6=True)['peer_boot']['rc6_observation']
        self.assertTrue(cold['all_samples_rc6'])
        self.assertEqual(cold['residency_ticks_delta'], 11000)
        for word, changed in (('core1=0x10800303', 'core1=0x10800300'), ('ack1=0x0', 'ack1=0x1')):
            awake = result(terminal.replace(word, changed, 1), rc6=True)['peer_boot']['rc6_observation']
            self.assertFalse(awake['all_samples_rc6'])
        for word, changed in ((samples, ''), ('phase=2', 'phase=1'), ('end=47710', 'end=48001'),
                              ('begin=49100', 'begin=48999'), ('end=64010', 'end=65001'),
                              ('pte=0x8c001001', 'pte=0x8c002001')):
            with self.subTest(field=word), self.assertRaises(ValueError):
                result(terminal.replace(word, changed, 1), rc6=True)
        with self.assertRaises(ValueError):
            recipe(command, graphics=True)
        with self.assertRaises(ValueError):
            checkpoint(pre, terminal.replace('core1=0x10800303', 'core1=0x10800300', 1), native=True, rc6=True)


if __name__ == '__main__':
    unittest.main()
