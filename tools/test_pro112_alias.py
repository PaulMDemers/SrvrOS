"""Post-PCI Pro root census and independent target-path checks."""
import subprocess
import unittest
from unittest.mock import patch

import pro112_alias as pro
from test_hardware_haswell_alias import fixture_alias
from test_pro112_cache import pro_fixture


class ProAlias(unittest.TestCase):
    def test_pro_pin_and_exact_passes(self):
        text, pin = pro_fixture()
        air, _ = fixture_alias(dense=True)
        data = air[air.index('hsw-alias:'):].replace('data_cap=4096','data_cap=16384')
        prep = ('hsw-alias-preparation: v=1 reads=2048 pages=4 begin=5100 end=5200 '
                'table_cap=64 entry_cap=32768 limit_us=100000 shared_deadline=1 pte_writes=0 retries=0\n')
        full = text+prep+data+pro.DONE+'\n'
        with patch('pro112_binding.PIN', pin):
            proof = pro.census(full)
            self.assertGreater(proof['raw_encoded_bytes_per_pass'], 13*1024)
            self.assertIsNone(pro.alias.alias_result(air))
            cpu = pro.cache_proof(full)['cpu_samples'][0]
            hits = pro.inspect_graph(proof, cpu)['drhd_aliases']
            self.assertEqual(hits['0xfed90000'][0]['virtual'], '0xffff8000fed90000')
            self.assertFalse(hits['0xfed91000'])
            self.assertFalse(proof['native_mapping_authorized'])
            for bad in (air+prep+pro.DONE+'\n', full.replace(prep, ''), full+pro.DONE+'\n',
                        full.replace('phase=1 chunk=0','phase=0 chunk=0'),
                        full.replace('chunk=26 ', 'chunk=32 '),
                        full.replace('chunk=26 ', 'chunk=026 '),
                        full.replace('data_cap=16384','data_cap=4096'),
                        full.replace('complete=1','complete=0'), full.replace('vt_d_reads=0','vt_d_reads=1')):
                with self.assertRaises(ValueError):
                    pro.census(bad)

    def test_shared_large_leaf_covers_both_units(self):
        text, pin = pro_fixture()
        with patch('pro112_binding.PIN', pin):
            cpu = pro.cache_proof(text)['cpu_samples'][0]
        root = [0]*512
        root[0] = root[256] = 0x2003
        pdpt = [0]*512
        pdpt[3] = 0xc0000083
        graph = dict(root=4096, raw_pages=[dict(physical=4096, level=0, raw=root),
                    dict(physical=8192, level=1, raw=pdpt)], target_leaves=[dict(table=8192, index=3)])
        hits = pro.inspect_graph(graph, cpu)['drhd_aliases']
        for unit, paths in hits.items():
            self.assertEqual({p['virtual'] for p in paths}, {unit,'0xffff8000'+unit[2:]})
        graph['target_leaves'] = []
        with self.assertRaises(ValueError):
            pro.inspect_graph(graph, cpu)

    def test_ecam_adoption_only_accessed_may_change(self):
        root, pdpt, pd = ([0]*512 for _ in range(3))
        root[384] = 8195
        pdpt[12] = 12291
        for i in range(78):
            pd[i] = 0x80000000e0000093 + (i << 21)
        early = dict(root=4096, pdpt=8192, frame=12288, end=200, root_before=root[:], pd=pd[:])
        proof = dict(root=4096, begin_us=201, raw_pages=[
            dict(physical=4096*(i+1), level=i, raw=v) for i,v in enumerate((root,pdpt,pd))])
        root[384] |= 32
        pdpt[12] |= 32
        pd[77] |= 32
        pro.continuity(proof, early)
        for row, index, bit in ((root,384,4096),(pdpt,12,4),(pd,0,64),(pd,78,32)):
            row[index] ^= bit
            with self.assertRaises(ValueError):
                pro.continuity(proof, early)
            row[index] ^= bit

    def test_actual_adapter_rejects_unpinned_machine(self):
        out = subprocess.check_output(['build/tests/pro112-alias'], text=True)
        self.assertIn('pro112-preflight: cache=0', out)
        self.assertNotIn('hsw-alias-data:', out)


if __name__ == '__main__':
    unittest.main()
