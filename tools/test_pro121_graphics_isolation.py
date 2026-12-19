import unittest

from pro121_graphics_isolation import analyze


class GraphicsIsolationTests(unittest.TestCase):
    def setUp(self):
        self.init = dict(state='preserve_disabled', reserved_gpu_pages=[16111, 16127],
                         reserved_stolen_pages=[16112, 16128], protected_bytes=65536, firmware_excluded=False, peers_excluded=False,
                         mapping_allowed=False, retirement_allowed=False)
        self.display = dict(
            initialization=self.init,
            rows=dict(framebuffer=[dict(physical=0xb0000000)],
                      identity=[dict(bar3=0, bar2=0xb000000c, command=7) for _ in range(2)]),
            fence_observation=dict(windows={0: dict(first=0, end=8704, pitch=10240, y=0)},
                                   span_pages=4160, entries=1048576),
            inherited_layout=dict(tiling='X', required_translations=4128),
            psr_observation=dict(run_stolen_pages=[8705, 16128], span_stolen_pages=[8705, 12865],
                                 run_gpu_pages=[8704, 16127], span_gpu_pages=[8704, 12864]),
            shared_page=dict(aperture_ranges=[[0, 1], [16383, 65536]], guard_match=True,
                             total_references=1032194, aperture_matches=49154, reuse_allowed=False))
        self.audit = dict(session='simulation', release='fixture', state=self.init['state'],
                          software_sealed=True, native_retirement_allowed=False,
                          peer_config=dict(changed=[], command_changes=[]),
                          peers=dict(unit='0xfed91000', translation=False,
                                     bridges=range(11), other_functions=range(12)))
        self.ssd = dict(list_running=1, receive_running=1)
        self.dma = dict(requesters=dict(functions=range(26)), ssd=dict(pinned_pages=2),
                        audit=dict(inherited=dict(ahci=dict(samples=[self.ssd]))))

    def test_half_open_ranges_and_no_grants(self):
        for state in ('preserve_disabled', 'preserve_firmware'):
            self.audit['state'] = self.init['state'] = state
            result = analyze(self.display, self.audit, self.dma)
            self.assertEqual(result['possible_linear_writes'], dict(
                spare=['0xb2200000', '0xb3240000'], protected_blitter=['0xb3eef000', '0xb3eff000'],
                first_image_page_aliases=['0xb3fff000', '0xc0000000']))
            self.assertEqual(result['linear_alias_pages'], 49153)
            self.assertEqual(result['linear_spare_choices'], 51)
            self.assertEqual(result['last_start_page'], 11904)
            self.assertEqual(result['two_surface_shortfall_pages'], 913)
            self.assertEqual(result['existing_mappings'], dict(
                air_slot_pitch_pages=1536, air71_margin_pages=352, air72_margin_pages=52,
                pro_overlap_at_air_pitch_pages=2624, external_pages=7407,
                external_surfaces=1, minimum_pair_shortfall_pages=881,
                original_required_for_rotation=True, existing_flip_allowed=False))
            self.assertEqual(result['private_gpu_pages'], [[65536, 69696], [69760, 73920]])
            for key in ('graphics_only_sufficient', 'native_vtd_allowed', 'mapping_allowed',
                        'native_retirement_allowed', 'private_ram_peer_exclusion_proven',
                        'prior_peer_writes_drained'):
                self.assertIs(result[key], False)

    def test_destination_rounding(self):
        result = analyze(self.display, self.audit, self.dma)
        self.assertEqual(result['destination_ranges'], dict(
            selected=dict(stolen_pages=[8704, 13056], extra_before=1, extra_after=191),
            sizes_mib={17: 39, 18: 12},
            exceeds_run_at_gpu=[8704, 8768, 8832, 8896],
            covers_ring_at_gpu=[11712, 11776, 11840, 11904],
            peer_only_pmr=False, native_protection_allowed=False))

    def test_reject_drift(self):
        for record, key, value in (
                (self.ssd, 'receive_running', 0), (self.dma['ssd'], 'pinned_pages', 1),
                (self.audit['peers'], 'translation', True),
                (self.audit['peer_config'], 'changed', ['04:00.0']),
                (self.audit, 'software_sealed', False), (self.init, 'mapping_allowed', True),
                (self.init, 'reserved_stolen_pages', [16111, 16127]),
                (self.display['psr_observation'], 'run_stolen_pages', [8704, 16127]),
                (self.display['psr_observation'], 'span_stolen_pages', [8704, 12864]),
                (self.init, 'reserved_gpu_pages', [16112, 16128]),
                (self.display['rows']['identity'][1], 'bar3', 1),
                (self.display['fence_observation']['windows'][0], 'end', 8705),
                (self.display['shared_page'], 'guard_match', False),
                (self.display['shared_page'], 'aperture_ranges', [[1, 2], [16383, 65536]])):
            with self.subTest(key=key):
                old = record[key]
                record[key] = value
                with self.assertRaises(ValueError):
                    analyze(self.display, self.audit, self.dma)
                record[key] = old
