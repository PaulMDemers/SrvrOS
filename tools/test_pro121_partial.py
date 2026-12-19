"""Run the RAM presenter. Optionally bind its timing inputs to a native collection."""
import argparse
import os
from pathlib import Path
import subprocess
import tempfile
import unittest

from pro121_copy import native

ROOT = Path(__file__).resolve().parents[1]


def exercise():
    with tempfile.TemporaryDirectory() as tmp:
        binary = Path(tmp) / 'partial'
        subprocess.run([os.environ.get('CC', 'cc'), '-std=c11', '-Wall', '-Wextra', '-Werror',
                        '-ffunction-sections', '-fdata-sections', '-Wl,--gc-sections',
                        '-Ishared/include', '-Iuserspace/widgets/include',
                        '-idirafter', 'userspace/lib/include', 'tools/test_pro121_partial.c',
                        'userspace/deskd/scene.c', 'userspace/widgets/render/desk_render.c',
                        '-o', binary], cwd=ROOT, check=True)
        return subprocess.check_output([binary], text=True).splitlines()


class PartialTests(unittest.TestCase):
    def test_geometry_and_schedule(self):
        lines = exercise()
        self.assertEqual(lines[0], 'profile 29 1928 245')
        self.assertEqual(lines[-1], 'RAM presentation passed')
        self.assertEqual([line.split(' cost_us=')[0] for line in lines[1:-1]], [
            'near_cursor rects=1 bytes=8640 band=800..856',
            'long_cursor rects=2 bytes=7104 band=0..1600',
            'window rects=1 bytes=3379200 band=320..1120',
            'overflow_full rects=1 bytes=16384000 band=0..1600'])
        self.assertEqual([line.split(' fits=')[1] for line in lines[1:-1]],
                         ['1542 retry=100', '0 retry=0', '652 retry=100', '0 retry=0'])


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('session', type=Path)
    args = parser.parse_args()
    if args.session.name != 'session-000662dc6573df99-00':
        parser.error('expected original Pro copy trial')
    report = native(args.session, '0cc2f84da7f3ba2a')
    cases = report['cases']
    small = max(cases[name]['ordered']['max'] for name in ('cursor', 'long_jump'))
    window = cases['window_move']['ordered']['max']
    lines = exercise()
    if (report['wait_samples_with_dispatch'] != 24 or
            lines[0] != f"profile {small} {window} {report['longest_ready_us']}" or
            cases['full']['ordered']['max'] * 6291456 > window * 16384000):
        raise ValueError('profile no longer matches captured CPU timing')
    print(*lines, sep='\n')
