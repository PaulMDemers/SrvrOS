"""Replay a Pro11,2 RAM-only two-surface trial and check its route against a prior boot."""
import argparse
import json
from pathlib import Path
import re

from pro112_binding import require
import pro112_route

RECIPE = (r'srvros\.storage=ram srvros\.workspace-volume=[0-9a-f]{8} srvros\.trackpad=gestures '
          r'srvros\.desktop=retina-trial srvros\.desktop-release=[0-9a-f]{16} '
          r'srvros\.vtd-window=pro112-read-only srvros\.pro112-pair=once')


def check_recipe(boot, final):
    cmd, = [x.removeprefix('cmdline: ') for x in boot.splitlines() if x.startswith('cmdline: ')]
    require(re.fullmatch(RECIPE, cmd) and final.splitlines().count('retina-trial: boot options='+cmd) == 1,
            'pair recipe')
    forbidden = ('pro112-wake', 'pro112-engine', 'pro112-bcs', 'pro112-park', 'pro112-rehearse',
                 'pro112-flip', 'pro112-retain')
    require(not any(x.startswith(forbidden) for x in (boot+'\n'+final).splitlines()), 'unexpected device action')


def verify(folder, prior):
    check_recipe((folder/'boot.log').read_text(), (folder/'exit.log').read_text())
    route = pro112_route.compare(pro112_route.verify(folder), pro112_route.verify(prior))
    return dict(session=route['session'], reference=route['comparison_session'], controls=len(route['controls']),
                pages=10350, slots=['0x14000000', '0x15800000'], released=True, hardware_owned=False)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('folder', type=Path)
    parser.add_argument('prior', type=Path)
    args = parser.parse_args()
    print(json.dumps(verify(args.folder, args.prior), indent=2))
