"""Verify the RAM lease against an independently reconstructed native GGTT."""
import argparse
import json
from pathlib import Path
import struct

from pro112_binding import APERTURE, FULL, PAGES, digest, reconstruct, require
import pro112_sample

FIRST = 0x14000000 // 4096
WORDS = ((PAGES+1023)//1024)*1024


def plan(text, *, surfaces=1):
    original, base = reconstruct(text, pages=surfaces*PAGES)
    live = struct.pack('<I', 0x7ba00001)
    require(original[:8704*4] == b''.join(struct.pack('<I', 0x7ba00001+4096*i)
                                          for i in range(8704)), 'fenced range')
    require(all(word & 1 for word, in struct.iter_unpack('<I', original)), 'presence')
    require(original[APERTURE*4:] == live*(FULL-APERTURE), 'upper aliases')
    before = original[(FIRST-1)*4:(FIRST+surfaces*WORDS+1)*4]
    after = bytearray(before)
    for slot in range(surfaces):
        for i in range(PAGES):
            struct.pack_into('<I', after, 4*(1+slot*WORDS+i), base+4096*(slot*PAGES+i)+1)
    return dict(base=base, bound=digest(after), restored=digest(before),
                upper_live_aliases=FULL-APERTURE, hardware_owned=False)


def verify(boot, exit_log, *, automatic=False, retained=False, pair=False):
    def row(tag, text=exit_log):
        prefix = 'pro112-'+tag+': '
        line, = [x for x in text.splitlines() if x.startswith(prefix)]
        fields = line[len(prefix):].split()
        values = dict(item.split('=', 1) for item in fields)
        require(len(fields) == len(values), tag)
        return values

    surfaces = 2 if pair else 1
    pages = surfaces*PAGES
    require(not pair or (automatic and not retained), 'pair profile')
    proof = plan(boot, surfaces=surfaces)
    if pair:
        require(int(row('hold')['before'])-int(row('hold')['during']) == pages, 'pair reservation')
    base = proof['base']
    begin = row('bind')
    require(begin == row('bind', boot) and row('hold') == row('hold', boot), 'boot continuity')
    ticket = int(begin['ticket'])
    require(ticket > 0 and begin == dict(v='1', mode='ram', first=str(FIRST), pages=str(pages),
            base=f'{base:#018x}', ticket=str(ticket), partial=str(pages-PAGES+PAGES//2),
            bound=f"{proof['bound']:#018x}", ownership='0', gpu_writes='0'), 'bind')
    require(row('unbind') == dict(mode='ram', ticket=str(ticket), restored=str(pages),
            checked=str(WORDS*surfaces+2), hash=f"{proof['restored']:#018x}", gpu_writes='0'), 'restore')
    if automatic:
        phases = ('hold', 'bind', 'gt-auto', 'unbind', 'retain' if retained else 'release')
        require(row('gt-auto') == dict(desktop='0', saving='1') and
                'pro112-shadow:' not in exit_log and 'pro112-input:' not in exit_log, 'automatic')
    else:
        phases = ('hold', 'bind', 'input', 'shadow-end', 'unbind', 'release')
        require(row('input') == dict(topcase_ready='1', launch='1'), 'launch')
        end = row('shadow-end')
        require(end['faults'] == '0' and end['idle'] == '1' and int(end['frames']) > 0, 'shadow')
    order = [exit_log.index('pro112-'+tag+': ') for tag in phases]
    require(order == sorted(order), 'lease order')
    if retained:
        require(automatic and 'pro112-release:' not in exit_log and
                row('retain') == dict(base=f'{base:#018x}', pages=str(PAGES), intact='1',
                                      released='0', until_reset='1'), 'pin retention')
        return proof
    require('pro112-retain:' not in exit_log, 'unexpected retention')
    released = row('release')
    require(int(released['base'], 0) == base and int(released['after'])-int(released['before']) == pages
            and released['returned'] == ('0' if automatic else '1')
            and all(released[k] == '1' for k in ('intact', 'released', 'clean')), 'release')
    return proof


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('folder', type=Path)
    folder = parser.parse_args().folder
    pro112_sample.verify(folder, qualification=True)
    print(json.dumps(verify((folder/'boot.log').read_text(), (folder/'exit.log').read_text()), indent=2))
