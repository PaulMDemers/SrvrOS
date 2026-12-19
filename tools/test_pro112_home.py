import unittest
from pro112_broker import verify_home
from test_pro112_interactive import SESSION

HOME = """workspace: ready at /work/srvros-work
pro112-home: v=1 mounted=1 held=1
pro112-home-apps: v=1 scale=2 workspace=1
""" + SESSION + """workspace: flushed
pro112-home-end: v=1 idle=1 synced=1 released=1
init: started pid=6
"""
ABSENT = """pro112-home: refused before display entry
retina-trial: workspace unavailable; desktop skipped
"""


class Home(unittest.TestCase):
    def test_retire(self):
        self.assertTrue(verify_home(HOME, vm=False)['synced'])
        for bad in ('held=1','released=1','synced=1','workspace: flushed','retired=1','remaining=0'):
            with self.assertRaises(ValueError):
                verify_home(HOME.replace(bad,'bad'), vm=False)
        with self.assertRaises(ValueError):
            verify_home(HOME.replace('workspace: flushed','workspace: unmounted\nworkspace: flushed'),vm=False)

    def test_refusal(self):
        self.assertTrue(verify_home(ABSENT, missing=True)['refused'])
        for bad in ('workspace: ready', 'deskd: gfx-present begin', 'pro112-tree:', HOME):
            with self.assertRaises(ValueError):
                verify_home(ABSENT+bad, missing=True)
