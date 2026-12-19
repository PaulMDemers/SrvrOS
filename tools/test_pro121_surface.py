from pathlib import Path
import subprocess
import tempfile
import unittest

from pro121_service import surface_service
from test_pro121_service import packed


class SurfaceTest(unittest.TestCase):
    def test_scope(self):
        src = Path(__file__).resolve()
        with tempfile.TemporaryDirectory() as tmp:
            binary = Path(tmp)/'surface'
            subprocess.run(['cc', '-Wall', '-Wextra', '-Werror', '-I', src.parents[1]/'shared/include',
                            src.with_suffix('.c'), '-o', binary], check=True)
            subprocess.run([binary], check=True)

    def test_evidence(self):
        text = '\n'.join(['pro121-ref: 0 10 10 10', 'pro121-ref: 2 5000 5000 5000',
                          'pro121-surface: 1 250 1 0',
                          'pro121-readback: 0 50 500 1 1 108 0 1 108 1 251 251',
                          'pro121-y: 0 '+packed(44,4,301,10,0,0,0)])
        cost = dict(report=dict(tick=dict(tsc=dict(mhz=1))),
                    graphics=dict(surface_copy=dict(points=108,existing=1,pieces=2,
                                                     overlaps=0,max_remaining_us=0)),
                    yields=[dict(graphics='surface_copy',caller='syscall_gui_surface_copy')])
        result = surface_service(text,cost)
        self.assertEqual(result['longest_between_yields_us'],251)
        self.assertEqual(result['yield_us'],10)
        for old,new in [('251 251','249 251'),('0 50 500','0 50 305'),('1 1 108','1 2 108'),
                        ('108 0 1','108 1 1'),('250 1 0','250 1 1'),('108 1 251','107 1 251')]:
            with self.subTest(old=old), self.assertRaises(ValueError):
                surface_service(text.replace(old,new),cost)
        cost['yields'][0]['caller']='syscall_gui_surface_blit'
        with self.assertRaises(ValueError):
            surface_service(text,cost)
