"""Malformed or ambiguous observations cannot be counted as a clean survey."""
import unittest
from pro121_efi_agents import decode, IDS


def sample():
    rows = ['pro121-agents: version=1 checked=26 released=26 gops=2 grants=0']
    for i, rid in enumerate((16, 24, 216)):
        rows.append(f'pro121-agent: rid={rid} present=1 id={IDS[i]} command={7 if not i else 6} '
                    'entries=1 opens=1 modes=16 drivers=1 children=0 exclusive=0 shared=0')
        rows.append(f'pro121-interface: rid={rid} protocols=3 entries=0 managing=0 '
                    f'gops={int(not i)} gop_entries=0 gop_managing=0')
    return '\n'.join(rows)


def routes():
    rows = [sample().replace('=26 ', '=4 '),
            'pro121-routes: version=2 efi=4 kernel=3 outputs=2 loaded=30 images=2 links=4 grants=0']
    for stage in ('efi', 'kernel'):
        for rid, ident in zip((16, 24, 216), IDS):
            rows.append(f'pro121-rid: {stage}={rid} id={ident} cr=0' + (' drivers=1' if stage == 'efi' else ''))
        if stage == 'efi':
            rows.append('pro121-rid: efi=0 id=4294967295 cr=4294967295 drivers=0')
    rows.extend([
        'pro121-gop: index=1 flags=42 nodes=3 pci=17 adr=1 path=17 handle=0 entries=1 modes=16 managers=1 query=1 set=1 blt=1',
        'pro121-gop: index=2 flags=1 nodes=0 pci=0 adr=0 path=0 handle=0 entries=0 modes=0 managers=0 query=2 set=2 blt=2',
        'pro121-image: index=1 flags=3 version=16 a=0 b=0 c=0 d=0',
        'pro121-image: index=2 flags=1 version=0 a=0 b=0 c=0 d=0',
        'pro121-link: output=1 kind=2 rid=0 image=2 mode=16'])
    for rid in (17, 25, 217):
        rows.append(f'pro121-link: output=0 kind=1 rid={rid} image=1 mode=16')
    return '\n'.join(rows)


class Agents(unittest.TestCase):
    def test_replay(self):
        self.assertFalse(decode(sample())['ownership_granted'])
        self.assertEqual(len(decode(sample())['functions']), 3)

    def test_provider_and_client(self):
        r = decode(routes())['routes']
        self.assertEqual(r['efi_only'], ['00:00.0'])
        self.assertEqual(r['kernel_only'] + r['changed'], [])
        a, b = r['outputs']
        self.assertEqual((a['parent'], a['method_image']), ('00:02.0', 1))
        self.assertEqual(r['links'][0]['image'], 2)
        self.assertIsNone(r['inventory']['efi']['00:00.0']['vendor_device'])
        self.assertEqual(r['inventory']['efi']['00:02.0']['vendor_device'], '8086:162b')
        self.assertEqual((a['controller_drivers'], a['gop_clients']), ([1], [2]))
        self.assertTrue(b['console'])
        self.assertEqual((b['parent'], b['method_image']), (None, 2))
        mixed = routes().replace('blt=1', 'blt=2').replace('path=17', 'path=65537')
        a = decode(mixed)['routes']['outputs'][0]
        self.assertEqual((a['parent'], a['method_image']), ('ambiguous', None))
        drift = routes().replace(f'kernel=16 id={IDS[0]}', 'kernel=16 id=1')
        self.assertEqual(decode(drift)['routes']['changed'], ['00:02.0'])

    def test_no_attribution_after_refusal(self):
        log = routes().split('pro121-gop:')[0].replace('loaded=30 images=2 links=4', 'loaded=0 images=0 links=0')
        full = log + 'pro121-route-refused: stage=4 item=1 reason=3 grants=0'
        r = decode(full)['routes']
        self.assertEqual(r['efi_only'], ['00:00.0'])
        self.assertEqual(r['refusal']['code'], [4, 1, 3])
        self.assertFalse(r['outputs'] or r['links'] or r['images'])
        for bad in [log, full.replace('item=1', 'item=3'), full.replace('reason=3', 'reason=0'),
                    full.replace('links=0', 'links=1'), full + '\npro121-gop: index=1',
                    routes() + '\npro121-route-refused: stage=4 item=1 reason=3 grants=0']:
            with self.assertRaises(ValueError):
                decode(bad)

    def test_dedicated_inventory(self):
        prefix = routes().split('pro121-gop:')[0].replace('loaded=30 images=2 links=4', 'loaded=0 images=0 links=0')
        marker = 'pro121-pci-only: version=1 attribution=0 grants=0'
        log = prefix + marker
        r = decode(log)['routes']
        self.assertTrue(r['pci_only'])
        self.assertEqual(r['efi_only'], ['00:00.0'])
        self.assertIsNone(r['inventory']['efi']['00:00.0']['vendor_device'])
        self.assertFalse(r['outputs'] or r['links'] or r['images'] or r.get('refusal'))
        known = decode(log.replace('id=4294967295', 'id=369918086'))['routes']
        self.assertEqual(known['inventory']['efi']['00:00.0']['vendor_device'], '8086:160c')
        for bad in [prefix, log + '\n' + marker, routes() + '\n' + marker, log.replace('attribution=0', 'attribution=1'),
                    log.replace('grants=0', 'grants=1'), log.replace('images=0', 'images=1'),
                    log + '\npro121-gop: index=1', log.replace('efi=0 ', 'efi=16 ')]:
            with self.assertRaises(ValueError):
                decode(bad)

    def test_provider_profile(self):
        marker = 'pro121-providers: version=1 device_paths=0 eg2=0 grants=0 errors0=0 errors1=0 errors2=0 errors3=0'
        tagged = routes().replace('pro121-gop: index=1', marker + '\npro121-gop: index=1')
        log = tagged.replace('flags=42 nodes=3 pci=17 adr=1 path=17', 'flags=32 nodes=0 pci=0 adr=0 path=0')
        r = decode(log)['routes']
        self.assertTrue(r['providers_only'])
        self.assertFalse(r['inventory']['efi']['00:00.0']['id_read_failed'])
        failed = decode(log.replace('errors0=0', 'errors0=8'))['routes']
        self.assertTrue(failed['inventory']['efi']['00:00.0']['id_read_failed'])
        self.assertEqual([o['method_image'] for o in r['outputs']], [1, 2])
        self.assertEqual(r['outputs'][0]['gop_clients'], [2])
        self.assertIsNone(decode(log.replace('blt=2', 'blt=0'))['routes']['outputs'][1]['method_image'])
        for bad in [tagged, log.replace('errors0=0', 'errors0=1'), log.replace('errors3=0', 'errors3=1'),
                    log.replace('eg2=0', 'eg2=1'), log.replace('kind=2', 'kind=4'),
                    log.replace('image=2 mode=16', 'image=3 mode=16'), log + '\n' + marker]:
            with self.assertRaises(ValueError):
                decode(bad)

    def test_provider_file_paths(self):
        import struct
        import uuid
        from pro121_efi_routes import KNOWN
        marker = 'pro121-providers: version=2 device_paths=0 eg2=0 grants=0 errors0=0 errors1=0 errors2=0 errors3=0'
        log = routes().replace('pro121-gop: index=1', marker + '\npro121-gop: index=1')
        log = log.replace('flags=42 nodes=3 pci=17 adr=1 path=17', 'flags=32 nodes=0 pci=0 adr=0 path=0')
        log = log.replace('flags=3 version=16', f'flags={0x0c0103} version=16')
        log = log.replace('flags=1 version=0', f'flags={0x040201} version=0')
        with self.assertRaises(ValueError):
            decode(log)
        for key, name in KNOWN.items():
            words = struct.unpack('<4I', uuid.UUID(key).bytes_le)
            row = 'version=0 ' + ' '.join(f'{k}={v}' for k, v in zip('abcd', words))
            text = log.replace('version=0 a=0 b=0 c=0 d=0', row)
            result = decode(text)['routes']
            self.assertTrue(result['image_paths'])
            a, b = result['images'].values()
            self.assertEqual((a['relative_path'], a['full_path']), ('null', 'protocol-absent'))
            self.assertEqual((b['relative_path'], b['full_path'], b['air_reference']), ('empty', 'fv-file', name))
            annotated = text.replace(marker, marker.replace('version=2', 'version=3'))
            annotated = annotated.replace(str(0x040201), str(0x44e401))
            result = decode(annotated)['routes']
            self.assertTrue(result['node_markers'])
            image = result['images']['2']
            self.assertEqual(image['relative_markers'], ['file', 'end', 'other'])
            self.assertEqual(image['full_markers'], ['end'])
            self.assertEqual(image['air_reference'], name)
            for flags in (0x2c0103, 0x0c2203, 0x0c2303, 0x0c1003):
                with self.assertRaises(ValueError):
                    decode(annotated.replace(str(0x0c0103), str(flags)))
            with self.assertRaises(ValueError):
                decode(text.replace(str(0x040201), str(0x44e401)))
            for flags in (1, 0x0c0101, 0x040c01, 0x110401, 0x040181, 0x01040401):
                with self.assertRaises(ValueError):
                    decode(text.replace(str(0x040201), str(flags)))
            with self.assertRaises(ValueError):
                decode(text.replace(marker, marker.replace('version=2', 'version=1')))

    def test_panel_evidence(self):
        marker = 'pro121-providers: version=4 device_paths=1 eg2=1 grants=0 errors0=0 errors1=0 errors2=0 errors3=0'
        text = routes().replace('pro121-gop: index=1', marker + '\npro121-gop: index=1')
        text = text.replace('flags=42 nodes=3 pci=17 adr=1 path=17', 'flags=37 nodes=0 pci=0 adr=0 path=0')
        text = text.replace('flags=1 nodes=0', 'flags=36 nodes=0')
        text = text.replace('flags=3 version=16 a=0 b=0 c=0 d=0',
                            'flags=803843 version=16 a=213181723 b=1258202058 c=952874677 d=3819884926')
        text = text.replace('flags=1 version=0 a=0 b=0 c=0 d=0',
                            'flags=803841 version=0 a=1306439588 b=1268642944 c=975084424 d=3596312806')
        text += ('\npro121-eg2: synthetic=0 gpu=1 core=2 output=2 entries=8 drivers=1 children=6 child=3 same_agent=1'
                 '\npro121-panel: instances=2 instance=1 gpu_nodes=2 child_nodes=3 output_nodes=4 backlight=1 connector=1 passes=2 grants=0')
        r = decode(text)['routes']
        self.assertEqual(r['eg2']['child'], 3)
        self.assertEqual(r['panel']['instance'], 1)
        v5 = text.replace('version=4 device_paths', 'version=5 device_paths').replace('same_agent=1','same_agent=0')
        with self.assertRaises(ValueError):
            decode(v5)
        v5 += ('\npro121-connector: entries=2 drivers=1 children=1 output_child=1 output_same_agent=1'
               ' child_binding=1 child_image=2 driver_image=2 same_private=0 same_child=1 grants=0')
        self.assertEqual(decode(v5)['routes']['connector']['driver_image'], 2)
        v6 = v5.replace('version=5 device_paths','version=6 device_paths').replace(
            'child_image=2','child_image=1').replace('same_child=1','same_child=0')
        with self.assertRaises(ValueError):
            decode(v6)
        v6 += (f'\npro121-exit-profile: platform={0x162b0002} panel_gate=1 aux_gate=1 event_set=1'
               ' suppressed=0 stops=3 passes=2 grants=0')
        self.assertEqual(decode(v6)['routes']['exit_profile']['platform'], 0x162b0002)
        v7 = v6.replace('version=6 device_paths', 'version=7 device_paths')
        with self.assertRaises(ValueError):
            decode(v7)
        v7 += ('\npro121-wake-pair: efi_command=7 efi_request=65536 efi_ack=0 efi_passes=2'
               ' kernel_command=7 kernel_request=65537 kernel_ack=1 kernel_passes=2 grants=0')
        self.assertEqual(decode(v7)['routes']['wake_pair']['kernel_request'], 65537)
        v8 = v7.replace('version=7 device_paths', 'version=8 device_paths')
        with self.assertRaises(ValueError):
            decode(v8)
        absent = '\npro121-platform: matched=0 marker=0 guarded=0 gate=0 bar=0 slot=0 passes=0 grants=0'
        self.assertFalse(decode(v8+absent)['routes']['platform_driver']['matched'])
        v8 += '\npro121-platform: matched=1 marker=0 guarded=0 gate=0 bar=1 slot=1 passes=2 grants=0'
        self.assertEqual(decode(v8)['routes']['platform_driver']['bar'],1)
        for a,b in [('matched=1','matched=0'),('marker=0','marker=10'),('guarded=0','guarded=2'),
                    ('gate=0 bar','gate=2 bar'),('bar=1','bar=3'),('slot=1','slot=2'),
                    ('slot=1 passes=2','slot=1 passes=1'),('version=8 device_paths','version=7 device_paths')]:
            with self.subTest(field=a), self.assertRaises(ValueError):
                decode(v8.replace(a,b))
        for a,b in [('kernel_request=65537','kernel_request=4294967295'), ('efi_command=7','efi_command=3'),
                    ('efi_passes=2','efi_passes=0'), ('kernel_passes=2','kernel_passes=1'),
                    ('version=7 device_paths','version=6 device_paths'), ('kernel_ack=1','kernel_ack=4294967295'),
                    ('kernel_passes=2 grants=0','kernel_passes=2 grants=1')]:
            with self.subTest(field=a), self.assertRaises(ValueError):
                decode(v7.replace(a,b))
        for a,b in [('stops=3','stops=0'),('aux_gate=1','aux_gate=0'),('event_set=1','event_set=2'),
                    ('child_image=1','child_image=2'),('suppressed=0','suppressed=10'),
                    ('version=6 device_paths','version=5 device_paths')]:
            with self.subTest(field=a), self.assertRaises(ValueError):
                decode(v6.replace(a,b))
        separate = v5.replace('driver_image=2', 'driver_image=1').replace('same_child=1', 'same_child=0')
        self.assertEqual(decode(separate)['routes']['connector']['driver_image'], 1)
        for a, b in [('same_private=0','same_private=1'), ('same_child=1','same_child=2'),
                     ('driver_image=2','driver_image=1'), ('child_image=2','child_image=0'),
                     ('output_child=1','output_child=0'), ('child_binding=1','child_binding=0'),
                     ('version=5 device_paths','version=4 device_paths'), ('connector=1','connector=0')]:
            with self.subTest(field=a), self.assertRaises(ValueError):
                decode(v5.replace(a,b))
        for a,b in [('synthetic=0','synthetic=1'), ('core=2','core=1'), ('gpu=1','gpu=2'),
                    ('child=3','child=7'), ('child_nodes=3','child_nodes=4'), ('passes=2','passes=1'),
                    ('instance=1','instance=0'), ('a=1306439588','a=1'), ('eg2=1','eg2=0')]:
            with self.subTest(a=a), self.assertRaises(ValueError):
                decode(text.replace(a,b))
        with self.assertRaises(ValueError):
            decode(text.split('pro121-panel:')[0])

    def test_route_rejection(self):
        for old, new in [('efi=0 ', 'efi=16 '), ('kernel=3 ', 'kernel=2 '), ('links=4', 'links=3'),
                         ('blt=1', 'blt=3'), ('path=17', 'path=999'), ('kind=2', 'kind=4'),
                         ('index=2 flags=1 version', 'index=2 flags=0 version'), ('rid=217', 'rid=25')]:
            with self.subTest(old=old), self.assertRaises(ValueError):
                decode(routes().replace(old, new, 1))

    def test_drift(self):
        for old, new in [('released=26', 'released=25'), ('grants=0', 'grants=1'),
                         ('rid=16', 'rid=24'), ('shared=0', 'shared=2'), ('modes=16', 'modes=32'),
                         ('opens=1', 'opens=0'), ('gop_managing=0', 'gop_managing=1'),
                         ('present=1', 'present=0'), (str(IDS[1]), '0')]:
            with self.subTest(old=old), self.assertRaises(ValueError):
                decode(sample().replace(old, new, 1))
        for log in [sample()+'\n'+sample(), sample().rsplit('\n', 1)[0]]:
            with self.assertRaises(ValueError):
                decode(log)


if __name__ == '__main__':
    unittest.main()
