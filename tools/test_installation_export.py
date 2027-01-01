"""Offline installed-profile export contract tests on disposable images."""
import fcntl
import json
import os
import stat
import tempfile
from pathlib import Path
import struct
import subprocess
import sys
import unittest
from unittest import mock

import installation_export as export
import profile_stream
from profile_desktop_smoke import decode_fixture_bundle
import profile_image
import test_installation_inspection as fixtures
from exfat_test_image import ExfatFixture
from test_installation_inspection import (INSPECT_DRIVER, PROFILE_DRIVER, ROOT,
    add_profile_file, mutate_profile_file, snapshot)
from test_profile_image import bundle, DATA

EXPORT_DRIVER = ROOT / 'build/tests/installation-export-driver'
PROFILE_ID = bundle()['profile']['id']
HOME = '/fat/home/alice'


class InstalledExportTests(unittest.TestCase):
    # Reuse only fixture setup/publication, not the inspection test methods.
    def setUp(self):
        fixtures.InstalledInspectionTests.setUp(self)
        if not EXPORT_DRIVER.is_file():
            self.fail(f'{EXPORT_DRIVER} is required; build the native export driver')
    publish = fixtures.InstalledInspectionTests.publish

    def call(self, output=None, documents=None, **changes):
        self.attempt_count = getattr(self, 'attempt_count', 0) + 1
        args = dict(publication_dir=self.root / f'attempt-{self.attempt_count}', stage=self.stage, output=output or self.root / 'export.json',
                    profile_id=PROFILE_ID, home=HOME,
                    documents=[] if documents is None else documents,
                    inspect_driver=INSPECT_DRIVER, export_driver=EXPORT_DRIVER)
        args.update(changes)
        return export.export_installed(**args)

    def check(self, success, output=None, documents=None, **changes):
        output = output or self.root / 'export.json'
        before = snapshot(self.stage)
        result = self.call(output=output, documents=documents, **changes)
        self.assertEqual(snapshot(self.stage), before)
        self.assertEqual(result['state'], 'exported' if success else 'refused', result)
        if success:
            self.assertTrue(result['read_only_source'])
            value, self.payloads = decode_fixture_bundle(output.read_bytes())
            return value
        self.assertTrue(result.get('reason'), result)
        self.assertFalse(output.exists())
        return result

    def test_pristine_and_used_selected_documents(self):
        self.publish()
        pristine = self.check(True, documents=['Documents/notes.txt'])
        self.assertEqual(pristine, bundle())
        (self.root / 'export.json').unlink()
        mutate_profile_file(self.stage, 'home/alice/Documents/notes.txt', lambda data: data.upper())
        add_profile_file(self.stage, PROFILE_DRIVER, HOME + '/Documents/binary.dat', b'\x00\xff\x80\n')
        add_profile_file(self.stage, PROFILE_DRIVER, HOME + '/Documents/secret.txt', b'not selected')
        for path in (self.kernel, self.boot, self.init, self.exfat, self.bundle):
            path.unlink()
        result = self.check(True, documents=['Documents/notes.txt', 'Documents/binary.dat'])
        self.assertEqual(result['profile'], bundle()['profile'])
        self.assertEqual(result['preferences'], {'text_size': 16})
        payloads = self.payloads
        self.assertEqual(payloads, {'Documents/notes.txt': b'PORTABLE DATA',
                                    'Documents/binary.dat': b'\x00\xff\x80\n'})
        serialized = json.dumps(result)
        for value in ('secret.txt', '/fat/home/alice', 'profile-local', 'uid', 'gid', 'alias'):
            self.assertNotIn(value, serialized)

    def test_no_documents_and_legacy_identity(self):
        validate = profile_image.profile_layout
        def legacy(*args, **kwargs):
            metadata, files, directories = validate(*args, **kwargs)
            del files[metadata['home'] + '/identity.json']
            return metadata, files, directories
        with mock.patch.object(profile_image, 'profile_layout', side_effect=legacy):
            self.publish()
        value = self.check(True)
        self.assertEqual(value['profile'], {'id': PROFILE_ID, 'display_name': 'alice'})
        self.assertEqual(value['documents'], [])

    def test_native_export_accepts_volume_root_one_and_refuses_same_volume_collision(self):
        self.publish()
        spec = json.loads((self.stage / 'plan.json').read_bytes())['layout']['exfat']
        with (self.stage / 'image.img').open('rb') as disk:
            disk.seek(spec['offset_bytes'])
            fs = ExfatFixture(disk.read(spec['size_bytes']))
        rows = [line.split(b'\t') for line in fs.read('.srvros/meta').splitlines()[1:]]
        fat_root = next(row for row in rows if row[0] == b'/fat')
        # The host namespace root owns inode 1 on its own device.
        self.assertFalse(any(row[0] != b'/fat' and row[1] == b'1' for row in rows))
        original_row = b'\t'.join(fat_root) + b'\n'
        guest_row = b'\t'.join([fat_root[0], b'1', *fat_root[2:]]) + b'\n'
        if guest_row != original_row:
            mutate_profile_file(self.stage, '.srvros/meta', lambda data: data.replace(original_row, guest_row, 1))
        value = self.check(True, documents=['Documents/notes.txt'])
        self.assertEqual(value, bundle())
        self.assertEqual(self.payloads, {'Documents/notes.txt': DATA})

        other = next(row[1] for row in rows if row[0] != b'/fat')
        collision = b'\t'.join([fat_root[0], other, *fat_root[2:]]) + b'\n'
        mutate_profile_file(self.stage, '.srvros/meta', lambda data: data.replace(guest_row, collision, 1))
        refusal = self.check(False, output=self.root / 'collision.srvrprofile', documents=['Documents/notes.txt'])
        self.assertIn('installation inspection refused: clean-admission', refusal['reason'])

    def test_tracked_publication_reconciles_without_changing_installation(self):
        import installation_export_publication as publication
        self.publish()
        before = snapshot(self.stage)
        attempt = self.root / 'attempt'
        def interrupted(name):
            if name == 'linked':
                raise OSError('injected post-link interruption')
        result = self.call(documents=['Documents/notes.txt'], publication_dir=attempt, checkpoint=interrupted)
        self.assertEqual(result['state'], 'refused', result)
        self.assertTrue(result['visible_uncertain'])
        self.assertEqual(publication.inspect(attempt)['state'], 'visible-uncertain')
        recovered = publication.reconcile(attempt)
        self.assertEqual(recovered['state'], 'complete', recovered)
        self.assertEqual(recovered['source_snapshot']['image_sha256'], export.image.digest(self.stage / 'image.img'))
        self.assertEqual(decode_fixture_bundle((self.root / 'export.json').read_bytes()), (bundle(), {'Documents/notes.txt': DATA}))
        self.assertEqual(snapshot(self.stage), before)
        for path in (self.stage / 'publication', self.stage, self.root):
            result = self.call(output=self.root / 'other.json', publication_dir=path)
            self.assertEqual(result['state'], 'refused', result)
            self.assertEqual(snapshot(self.stage), before)
            self.assertFalse((self.root / 'other.json').exists())

    def test_invalid_selection_refused_without_stage_changes(self):
        self.publish()
        cases = [dict(profile_id='22345678-1234-4abc-8def-123456789abc'),
                 dict(home='/fat/home/bob'),
                 dict(documents=['Documents/missing']),
                 dict(documents=['Documents']),
                 dict(documents=['Documents/../profile.id']),
                 dict(documents=['Documents/Notes.txt']),
                 dict(documents=['Documents/notes.txt', 'Documents/notes.txt']),
                 dict(documents=['Documents/notes.txt', 'Documents/NOTES.txt']),
                 dict(documents=['Documents/a'] * 65)]
        for changes in cases:
            with self.subTest(changes=changes):
                self.check(False, **changes)

    def test_existing_symlink_and_inside_stage_outputs_refused(self):
        self.publish()
        existing = self.root / 'existing'
        existing.write_bytes(b'preserve')
        link = self.root / 'link'
        link.symlink_to(existing)
        before = snapshot(self.stage)
        for output in (existing, link, self.stage / 'new.json', self.root / 'missing' / 'x'):
            with self.subTest(output=output):
                result = self.call(output=output)
                self.assertEqual(result['state'], 'refused', result)
                self.assertTrue(result.get('reason'))
                self.assertEqual(existing.read_bytes(), b'preserve')
                self.assertEqual(snapshot(self.stage), before)
        self.assertTrue(link.is_symlink())
        self.assertFalse((self.stage / 'new.json').exists())

    def test_pending_journal_and_locked_inputs_refused(self):
        self.publish()
        add_profile_file(self.stage, PROFILE_DRIVER, HOME + '/.profile-import-pending', b'pending')
        self.check(False)
        # A fresh fixture keeps each refusal independent.
        import shutil
        shutil.rmtree(self.stage)
        self.publish()
        record = self.stage / 'publication.json'
        original = record.read_bytes()
        record.write_bytes(b'{}')
        self.check(False)
        record.write_bytes(original)
        for path in (self.stage / 'image.img', self.stage / 'plan.json'):
            with self.subTest(path=path), path.open('rb') as stream:
                fcntl.flock(stream, fcntl.LOCK_EX | fcntl.LOCK_NB)
                self.check(False)

    def test_native_driver_rejects_writable_fd_bad_range_and_paths(self):
        self.publish()
        spec = json.loads((self.stage / 'plan.json').read_bytes())['layout']['exfat']
        before = snapshot(self.stage)
        cases = [(os.O_RDWR, spec['offset_bytes'], spec['size_bytes'], HOME, []),
                 (os.O_RDONLY, -1, spec['size_bytes'], HOME, []),
                 (os.O_RDONLY, spec['offset_bytes'], spec['size_bytes'] + 1, HOME, []),
                 (os.O_RDONLY, spec['offset_bytes'], spec['size_bytes'], '/fat/home/../alice', []),
                 (os.O_RDONLY, spec['offset_bytes'], spec['size_bytes'], HOME, ['Documents/../profile.id'])]
        for flags, offset, length, home, documents in cases:
            with self.subTest(flags=flags, offset=offset, length=length, home=home, documents=documents):
                fd = os.open(self.stage / 'image.img', flags)
                try:
                    proc = subprocess.run([str(EXPORT_DRIVER), '--stream-fd', str(fd), str(offset), str(length),
                                           home, *documents], pass_fds=(fd,), capture_output=True)
                finally:
                    os.close(fd)
                self.assertNotEqual(proc.returncode, 0, proc.stdout)
        fd = os.open(self.stage / 'image.img', os.O_RDONLY)
        try:
            legacy = subprocess.run([str(EXPORT_DRIVER), '--fd', str(fd), str(spec['offset_bytes']),
                                     str(spec['size_bytes']), HOME], pass_fds=(fd,), capture_output=True)
        finally:
            os.close(fd)
        self.assertNotEqual(legacy.returncode, 0)
        self.assertEqual(legacy.stdout, b'')
        self.assertEqual(snapshot(self.stage), before)

    def test_malformed_driver_frames_are_refused(self):
        self.publish()
        fake = self.root / 'fake-driver'
        magic = b'srvros-installed-export-v2\n'
        cases = (b'bad header', magic, magic + struct.pack('<Q', 513) + b'x' * 513,
                 magic + struct.pack('<Q', 2) + b'{',
                 magic + struct.pack('<Q', 2) + b'{}' + b'extra')
        for payload in cases:
            with self.subTest(length=len(payload)):
                fake.write_text('#!/usr/bin/env python3\nimport sys\nsys.stdout.buffer.write(' + repr(payload) + ')\n')
                fake.chmod(0o755)
                self.check(False, export_driver=fake)

    def test_driver_changed_during_read_refused(self):
        self.publish()
        fake = self.root / 'fake-driver'
        fake.write_text('#!/usr/bin/env python3\nimport sys\nsys.stdout.buffer.write(' +
                        repr(b'srvros-installed-export-v2\n' + struct.pack('<Q', 2) + b'{}') + ')\n')
        fake.chmod(0o755)
        real = export.encode_stream
        def changed(*args):
            frames = real(*args)
            fake.write_text(fake.read_text() + '# changed\n')
            return frames
        with mock.patch.object(export, 'encode_stream', side_effect=changed):
            self.check(False, export_driver=fake)

    def test_publication_failures_never_report_success(self):
        self.publish()
        output = self.root / 'export.json'
        before = snapshot(self.stage)
        real_fsync = os.fsync
        def fail_directory(fd):
            import stat
            if stat.S_ISDIR(os.fstat(fd).st_mode):
                raise OSError('directory sync failed')
            return real_fsync(fd)
        for target, effect in (('link', OSError('link failed')),
                               ('fsync', OSError('file sync failed')),
                               ('fsync', fail_directory)):
            with self.subTest(target=target, effect=effect):
                with mock.patch.object(export.os, target, side_effect=effect):
                    result = self.call(output=output)
                self.assertEqual(result['state'], 'refused', result)
                self.assertTrue(result.get('reason'))
                self.assertEqual(snapshot(self.stage), before)
                if output.exists():
                    decode_fixture_bundle(output.read_bytes())
                    output.unlink()
                self.assertFalse(list(self.root.glob('.profile-export-*')))

    def test_native_selected_file_and_aggregate_limits(self):
        from test_storage_leases import empty_image
        with tempfile.TemporaryDirectory(prefix='.profile-image-', dir=self.root) as temp:
            image = Path(temp) / 'image'
            image.write_bytes(empty_image(96 * 1024 * 1024).data)
            for operation, path in (('ensure-home', '/fat/home'), ('mkdir', '/fat/bin'), ('mkdir', '/fat/var')):
                subprocess.run([str(PROFILE_DRIVER), str(image), operation, path], check=True,
                               stdout=subprocess.PIPE, stderr=subprocess.PIPE)
            self.exfat.write_bytes(image.read_bytes())
        self.publish()
        data = b'x' * profile_stream.MAX_FILE
        names = [f'Documents/limit{i}.bin' for i in range(4)]
        spec = json.loads((self.stage / 'plan.json').read_bytes())['layout']['exfat']
        with tempfile.TemporaryDirectory(prefix='.profile-image-', dir=self.root) as temp:
            temp = Path(temp); disk_image = temp / 'image'; source = temp / 'payload'
            with (self.stage / 'image.img').open('rb') as disk:
                disk.seek(spec['offset_bytes']); disk_image.write_bytes(disk.read(spec['size_bytes']))
            source.write_bytes(data); source.chmod(0o600)
            for name in names:
                subprocess.run([str(PROFILE_DRIVER), str(disk_image), 'write-stream', HOME + '/' + name, str(source)],
                               check=True, stdout=subprocess.PIPE, stderr=subprocess.PIPE)
            source.write_bytes(b'x'); source.chmod(0o600)
            subprocess.run([str(PROFILE_DRIVER), str(disk_image), 'write-stream', HOME + '/Documents/extra', str(source)],
                           check=True, stdout=subprocess.PIPE, stderr=subprocess.PIPE)
            with (self.stage / 'image.img').open('r+b') as disk:
                disk.seek(spec['offset_bytes']); disk.write(disk_image.read_bytes())
        self.check(True, documents=names[:1])
        self.assertEqual(self.payloads[names[0]], data)
        (self.root / 'export.json').unlink()
        self.check(True, documents=names)
        self.assertEqual(sum(map(len, self.payloads.values())), profile_stream.MAX_TOTAL)
        (self.root / 'export.json').unlink()
        result = self.check(False, documents=names + ['Documents/extra'])
        self.assertIn('driver', result['reason'].lower())
        fd = os.open(self.stage / 'image.img', os.O_RDONLY)
        try:
            proc = subprocess.run([str(EXPORT_DRIVER), '--stream-fd', str(fd), str(spec['offset_bytes']),
                                   str(spec['size_bytes']), HOME, *names, 'Documents/extra'],
                                  pass_fds=(fd,), capture_output=True)
        finally:
            os.close(fd)
        self.assertNotEqual(proc.returncode, 0)
        self.assertEqual(proc.stdout, b'')

    def test_oversized_native_frame_refused(self):
        self.publish()
        fake = self.root / 'fake-driver'
        # A frame header alone is sufficient to test the advertised per-file cap.
        payload = (b'srvros-installed-export-v2\n' + struct.pack('<Q', 2) + b'{}' +
                   struct.pack('<Q', profile_stream.MAX_FILE + 1))
        fake.write_text('#!/usr/bin/env python3\nimport sys\nsys.stdout.buffer.write(' + repr(payload) + ')\n')
        fake.chmod(0o755)
        result = self.check(False, documents=['Documents/notes.txt'], export_driver=fake)
        self.assertIn('frame', result['reason'].lower())

    def test_source_changes_after_native_read_are_refused(self):
        self.publish()
        image = self.stage / 'image.img'
        before = snapshot(self.stage)
        real = export.encode_stream
        old = None
        def changed(*args):
            nonlocal old
            frames = real(*args)
            with image.open('r+b') as stream:
                stream.seek(100)
                old = stream.read(1)
                stream.seek(100)
                stream.write(bytes([old[0] ^ 1]))
            return frames
        try:
            with mock.patch.object(export, 'encode_stream', side_effect=changed):
                result = self.call(documents=['Documents/notes.txt'])
            self.assertIsNotNone(old, 'native driver was not reached')
            self.assertEqual(result['state'], 'refused', result)
            self.assertIn('image changed', result['reason'].lower())
            self.assertFalse((self.root / 'export.json').exists())
        finally:
            if old is not None:
                with image.open('r+b') as stream:
                    stream.seek(100)
                    stream.write(old)
        self.assertEqual(snapshot(self.stage), before)

    def test_native_long_document_path_reaches_lookup(self):
        self.publish()
        spec = json.loads((self.stage / 'plan.json').read_bytes())['layout']['exfat']
        # The portable codec permits 160 bytes even when HOME makes the full
        # guest path longer than the old 159-byte provisioner limit.
        document = 'Documents/' + 'a' * 64 + '/' + 'b' * 64 + '/' + 'c' * 20
        self.assertEqual(len(document), 160)
        self.assertGreater(len(HOME + '/' + document), 159)
        before = snapshot(self.stage)
        fd = os.open(self.stage / 'image.img', os.O_RDONLY)
        try:
            for path, reason in ((document, b'export-document'),
                                 (document + 'c', b'export-path')):
                with self.subTest(length=len(path)):
                    proc = subprocess.run([str(EXPORT_DRIVER), '--stream-fd', str(fd),
                        str(spec['offset_bytes']), str(spec['size_bytes']), HOME, path],
                        pass_fds=(fd,), capture_output=True)
                    self.assertNotEqual(proc.returncode, 0)
                    self.assertEqual(proc.stdout, b'')
                    self.assertIn(reason, proc.stderr)
        finally:
            os.close(fd)
        self.assertEqual(snapshot(self.stage), before)

    def test_cli_export(self):
        self.publish()
        output = self.root / 'export.json'
        before = snapshot(self.stage)
        proc = subprocess.run([sys.executable, str(ROOT / 'tools/installation_image.py'),
            'export-profile', str(self.stage), str(output), '--profile-id', PROFILE_ID,
            '--home', HOME, '--document', 'Documents/notes.txt',
            '--inspect-driver', str(INSPECT_DRIVER), '--export-driver', str(EXPORT_DRIVER),
            '--publication-dir', str(self.root / 'cli-attempt')],
            cwd=self.root, capture_output=True, text=True)
        self.assertEqual(proc.returncode, 0, proc.stderr)
        self.assertEqual(json.loads(proc.stdout)['state'], 'exported')
        self.assertEqual(decode_fixture_bundle(output.read_bytes()), (bundle(), {'Documents/notes.txt': DATA}))
        self.assertEqual(snapshot(self.stage), before)


if __name__ == '__main__':
    unittest.main()
