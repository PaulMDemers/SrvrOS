import fcntl
import json
import os
from pathlib import Path
import struct
import tempfile
import unittest
from unittest import mock
import uuid

import exfat_undo
import installation_image as image
from test_storage_leases import empty_image
import profile_stream_fixture as stream_fixture
from test_installation_profile import sparse_builder
from test_installation_image import exfat_fixture


class Interrupted(Exception):
    pass


def stop_at(wanted):
    def stop(name):
        if name == wanted:
            raise Interrupted(name)
    return stop


class RecoveryTests(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.addCleanup(self.temp.cleanup)
        self.root = Path(self.temp.name).resolve()
        self.target = self.root / 'stage'
        self.kernel, self.init, self.boot = (self.root / n for n in ('kernel', 'init', 'boot'))
        self.kernel.write_bytes(b'\x7fELFkernel')
        self.init.write_bytes(b'\x7fELFinit')
        self.boot.write_bytes(b'MZefi')
        self.exfat = self.root / 'source.exfat'
        exfat_fixture(self.exfat)
        self.driver = self.root / 'driver'
        self.driver.write_text('#!/usr/bin/env python3\nimport sys\nwith open(sys.argv[1], "r+b") as f:\n f.seek(-1,2); f.write(b"X")\n')
        self.driver.chmod(0o755)
        self.bundle = self.root / 'bundle.srvrprofile'
        stream_fixture.write_stream(self.bundle, {'id': str(uuid.uuid4()), 'display_name': 'A'}, {}, [])

    def prepare(self, with_profile=False):
        extra = dict(profile_bundle=self.bundle, profile_home='/fat/home/alice', profile_alias='alice',
                     profile_uid=1001, profile_gid=1001, profile_driver=self.driver) if with_profile else {}
        return image.prepare(self.target, self.kernel, self.boot, self.exfat, self.init, keep_exfat_layout=True,
                             identity_bound=True, **extra)

    def test_auto_journal_reconciles_and_binds_both_sources(self):
        self.exfat.write_bytes(empty_image(4 << 20).data)
        original = image.source(self.exfat)
        plan = image.prepare(self.target, self.kernel, self.boot, self.exfat, self.init, identity_bound=True)
        staged = self.target / 'system.exfat'
        self.assertEqual(plan['sources']['exfat_template'], original)
        self.assertEqual(plan['sources']['exfat'], image.source(staged))
        self.assertEqual(plan['layout']['exfat']['size_bytes'], original['size'] + exfat_undo.LARGE_GAP)
        with staged.open('rb') as stream:
            boot, _, sector, _ = exfat_undo.boot_region(stream, False)
            self.assertEqual(struct.unpack_from('<16sI', boot, 9 * sector), (exfat_undo.UNDO_GUID, 2))
        self.assertEqual(image.inspect(self.target)['state'], 'prepared')
        for path in (self.exfat, staged):
            with path.open('r+b') as f:
                f.seek(-1, 2)
                last = f.read(1)
                f.seek(-1, 2)
                f.write(bytes([last[0] ^ 1]))
            with self.assertRaisesRegex(ValueError, 'source changed'):
                image.apply(self.target)
            self.assertFalse((self.target / 'in-progress.json').exists())
            with path.open('r+b') as f:
                f.seek(-1, 2)
                f.write(last)
        with mock.patch.object(image.usb, 'build_image', side_effect=sparse_builder):
            with self.assertRaises(Interrupted):
                image.apply(self.target, checkpoint=stop_at('verified'))
        self.assertEqual(image.inspect(self.target)['state'], 'verified')
        image.reconcile(self.target)
        self.assertEqual(image.inspect(self.target)['state'], 'ready')
        self.assertEqual(image.data_digest(self.target / 'image.img', plan['layout']), image.digest(staged))
        self.assertEqual(image.source(self.exfat), original)

    def test_existing_journals_preserved_and_invalid_sources_refused(self):
        self.exfat.write_bytes(empty_image(4 << 20).data)
        for large in (False, True):
            source = self.root / f'managed-{large}'
            exfat_undo.transform('provision', self.exfat, source, mountpoint='/fat', large=large)
            target = self.root / f'prepared-{large}'
            plan = image.prepare(target, self.kernel, self.boot, source, self.init)
            self.assertEqual(plan['sources']['exfat'], image.source(source))
            self.assertNotIn('exfat_template', plan['sources'])
            self.assertFalse((target / 'system.exfat').exists())
        for marker, flags in ((b'other', 0), (exfat_undo.UNDO_GUID, 0), (b'', 2)):
            data = bytearray(empty_image(4 << 20).data)
            data[9*512:9*512+len(marker)] = marker
            data[106] = flags
            exfat_undo.write_boot_regions(data)
            self.exfat.write_bytes(data)
            with self.assertRaises(ValueError):
                image.prepare(self.target, self.kernel, self.boot, self.exfat, self.init)
            self.assertFalse(self.target.exists())
            self.assertEqual(self.exfat.read_bytes(), data)
        with self.assertRaisesRegex(ValueError, 'requires --exfat'):
            image.prepare(self.target, self.kernel, self.boot, init=self.init, keep_exfat_layout=True)

    def stage(self, where, profile=False):
        self.prepare(profile)
        with mock.patch.object(image.usb, 'build_image', side_effect=sparse_builder):
            with self.assertRaises(Interrupted):
                image.apply(self.target, checkpoint=stop_at(where))

    def snapshot(self):
        return {p.name: (p.lstat().st_ino, p.lstat().st_size, p.lstat().st_nlink,
                         os.readlink(p) if p.is_symlink() else image.digest(p))
                for p in self.target.iterdir()}

    def test_console_auth_interrupted_publication_reconciles(self):
        plan=image.prepare(self.target,self.kernel,self.boot,self.exfat,self.init, keep_exfat_layout=True,
                           identity_bound=True,console_auth=True)
        with mock.patch.object(image.usb,'build_image',side_effect=sparse_builder):
            with self.assertRaises(Interrupted):
                image.apply(self.target,checkpoint=stop_at('verified'))
            self.assertEqual(image.inspect(self.target)['state'],'verified')
            image.reconcile(self.target)
        self.assertEqual(image.inspect(self.target)['state'],'ready')
        self.assertIn('srvros.auth=local',plan['config'])

    def test_checkpoint_matrix_plain_and_v2_profile(self):
        states = {'provisioning-started': 'incomplete', 'provisioned': 'incomplete',
                  'assembled': 'incomplete', 'verified': 'verified', 'image-linked': 'image-linked',
                  'image-published': 'image-published', 'ready-written': 'ready-written',
                  'ready-linked': 'ready-linked', 'ready-published': 'ready'}
        # Separate test instances are unnecessary: each iteration removes only
        # this test's temporary staging directory.
        import shutil
        for profile in (False, True):
            for point, expected in states.items():
                with self.subTest(profile=profile, point=point):
                    self.stage(point, profile)
                    result = image.inspect(self.target)
                    self.assertEqual(result['state'], expected, result)
                    self.assertEqual(result['can_reconcile'], expected not in ('incomplete',))
                    if expected == 'incomplete':
                        before = self.snapshot()
                        with self.assertRaises(ValueError):
                            image.reconcile(self.target)
                        self.assertEqual(self.snapshot(), before)
                    else:
                        ready = image.reconcile(self.target)
                        self.assertEqual(image.inspect(self.target)['state'], 'ready')
                        self.assertEqual(image.reconcile(self.target), ready)
                    shutil.rmtree(self.target)

    def test_interrupted_reconcile_is_restartable(self):
        self.stage('verified', True)
        for point in ('image-linked', 'image-published', 'ready-written', 'ready-linked', 'ready-published'):
            with self.assertRaises(Interrupted):
                image.reconcile(self.target, checkpoint=stop_at(point))
            self.assertTrue(image.inspect(self.target)['can_reconcile'])
        self.assertEqual(image.inspect(self.target)['state'], 'ready')
        image.reconcile(self.target)

    def test_refuse_corrupt_journal_unknown_symlink_and_external_hardlink(self):
        self.stage('verified')
        journal = self.target / 'publication.json'
        saved = journal.read_bytes()
        journal.write_bytes(b'{')
        before = self.snapshot()
        self.assertEqual(image.inspect(self.target)['state'], 'refused')
        with self.assertRaises(ValueError):
            image.reconcile(self.target)
        self.assertEqual(self.snapshot(), before)
        journal.write_bytes(saved)
        unknown = self.target / 'unknown'; unknown.write_text('preserve')
        before = self.snapshot()
        self.assertEqual(image.inspect(self.target)['state'], 'refused')
        self.assertEqual(self.snapshot(), before)
        unknown.unlink()
        os.link(self.target / 'image.partial', self.root / 'outside')
        self.assertEqual(image.inspect(self.target)['state'], 'refused')
        (self.root / 'outside').unlink()
        (self.target / 'rogue').symlink_to(self.target / 'image.partial')
        self.assertEqual(image.inspect(self.target)['state'], 'refused')

    def test_refuse_changed_source_image_and_ready(self):
        self.stage('ready-published', True)
        source = self.driver.read_bytes(); self.driver.write_bytes(source + b'# changed')
        before = self.snapshot()
        self.assertFalse(image.inspect(self.target)['can_reconcile'])
        with self.assertRaises(ValueError): image.reconcile(self.target)
        self.assertEqual(self.snapshot(), before)
        self.driver.write_bytes(source)
        ready = self.target / 'ready.json'; contents = ready.read_bytes()
        ready.write_text('{}')
        self.assertFalse(image.inspect(self.target)['can_reconcile'])
        ready.write_bytes(contents)
        disk = self.target / 'image.img'
        with open(disk, 'r+b') as f:
            f.seek(-1, 2); f.write(b'X')
        self.assertFalse(image.inspect(self.target)['can_reconcile'])

    def test_early_untrusted_aliases_and_nonprivate_stage_refused(self):
        self.stage('provisioned')
        candidate = self.target / 'image.partial'
        candidate.symlink_to(self.exfat)
        before = self.snapshot()
        self.assertEqual(image.inspect(self.target)['state'], 'refused')
        with self.assertRaises(ValueError):
            image.reconcile(self.target)
        self.assertEqual(self.snapshot(), before)
        candidate.unlink()
        os.link(self.exfat, candidate)
        before = self.snapshot()
        self.assertEqual(image.inspect(self.target)['state'], 'refused')
        with self.assertRaises(ValueError):
            image.reconcile(self.target)
        self.assertEqual(self.snapshot(), before)
        candidate.unlink()
        self.target.chmod(0o755)
        before = self.snapshot()
        self.assertEqual(image.inspect(self.target)['state'], 'refused')
        with self.assertRaises(ValueError):
            image.reconcile(self.target)
        self.assertEqual(self.snapshot(), before)
        self.target.chmod(0o700)

    def test_equivalent_but_edited_ready_marker_is_refused_and_preserved(self):
        self.stage('ready-published', True)
        path = self.target / 'ready.json'
        expected = json.loads(path.read_text())
        expected['profile']['uid'] = float(expected['profile']['uid'])
        edited = (json.dumps(expected, separators=(',', ':')) + '\n').encode()
        path.write_bytes(edited)
        before = self.snapshot()
        self.assertEqual(image.inspect(self.target)['state'], 'refused')
        with self.assertRaises(ValueError):
            image.reconcile(self.target)
        self.assertEqual(self.snapshot(), before)
        self.assertEqual(path.read_bytes(), edited)

    def test_malformed_journal_candidate_refused_without_changes(self):
        self.stage('verified')
        path = self.target / 'publication.json'
        journal = json.loads(path.read_text())
        journal['candidate'] = None
        path.write_text(json.dumps(journal))
        before = self.snapshot()
        result = image.inspect(self.target)
        self.assertEqual(result['state'], 'refused')
        with self.assertRaises(ValueError):
            image.reconcile(self.target)
        self.assertEqual(self.snapshot(), before)

    def test_plan_lock_refuses_concurrent_reconcile(self):
        self.stage('verified')
        with open(self.target / 'plan.json', 'rb') as plan:
            fcntl.flock(plan, fcntl.LOCK_EX | fcntl.LOCK_NB)
            before = self.snapshot()
            with self.assertRaises(BlockingIOError):
                image.reconcile(self.target)
            self.assertEqual(self.snapshot(), before)


if __name__ == '__main__':
    unittest.main()
