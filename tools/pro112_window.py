"""Join the Pro11,2 zero-load window to the same boot's two earlier receipts."""
import json
from pathlib import Path
import sys

import hardware_air61_window as window
import pro112_alias
from pro112_binding import CACHE_DONE, cache_proof, firmware, require

DONE = 'pro112-window: attempted=1 retired=1 target_reads=0 target_writes=0'


def verify(folder):
    baseline = pro112_alias.verify(folder)
    require(not baseline['drhd_aliases'][hex(window.PA)], 'prior graphics alias')
    boot = (folder/'boot.log').read_text()
    require([x for x in boot.splitlines() if x.startswith('pro112-window:')] == [DONE]
            and boot.index(pro112_alias.DONE) < boot.index(DONE), 'window ordering')
    alias = pro112_alias.census(boot)
    proof = window.envelope((folder/'window.log').read_text(), (folder/'exit.log').read_text(),
                            folder.name, pro112=True)
    require(proof['source_completed'] and proof['root'] == alias['root'], 'window root or status')
    return window.continuity(proof, alias, cache_proof(boot), firmware(boot, completion=CACHE_DONE))


if __name__ == '__main__':
    print(json.dumps(verify(Path(sys.argv[1])), indent=2))
